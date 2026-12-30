// 占位只显示取景帧的灰阶缩略图。快门 EXIF 与 UI 锁向相互独立，转屏时不再读传感器。
void PCamWindow::makeDevPlaceholder(int shotO)
{
    m_devVFBase = QImage();
    m_devPlaceholderSize = QSize();
    const QImage &src = (m_scaledFrame == m_framesSnap && !m_vfDisp.isNull()) || m_frameSnap.isNull()
                        ? m_vfDisp : m_frameSnap;
    if (src.isNull()) return;
    const qint64 t0 = glogEnabled() ? QDateTime::currentMSecsSinceEpoch() : 0;
    // 与 pcamPreviewDecode 及 worker 取整相同，避免预览到达时边框位移。
    QSize size = !m_capSizeSnap.isEmpty() ? m_capSizeSnap : (!m_resChoice.isEmpty() ? m_resChoice : src.size());
    const int targetW = kDevPreviewFit.width();
    if (size.width() > targetW + 4)
        size = QSize(targetW, qMax(1, int(qint64(targetW) * size.height() / size.width())));
    QSize rawFit = size;
    rawFit.scale(kDevPreviewFit, Qt::KeepAspectRatio);
    if (shotO >= 5 && shotO <= 8) size.transpose();
    size.scale(kDevPreviewFit, Qt::KeepAspectRatio);
    if (size.isEmpty() || rawFit.isEmpty()) return;
    const QSize grid(qMax(8, rawFit.width() / 24), qMax(6, rawFit.height() / 24));
    // 只在小格上计算灰阶，忽略取景与出片比例的细微舍入误差，较大差异按中心裁切。
    const qint64 delta = qint64(src.width()) * rawFit.height() - qint64(src.height()) * rawFit.width();
    const bool crop = qAbs(delta) * 100 > qint64(src.height()) * rawFit.width();
    QImage q = src.scaled(grid, crop ? Qt::KeepAspectRatioByExpanding : Qt::IgnoreAspectRatio,
                          Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    if (q.isNull()) return;
    if (q.size() != grid) {
        q = q.copy((q.width() - grid.width()) / 2, (q.height() - grid.height()) / 2, grid.width(), grid.height());
        if (q.isNull()) return;
    }
    for (int y = 0; y < q.height(); ++y) {
        QRgb *line = (QRgb *)q.scanLine(y);
        for (int x = 0; x < q.width(); ++x) {
            const QRgb px = line[x];
            const int l = (77 * qRed(px) + 150 * qGreen(px) + 29 * qBlue(px)) >> 8;
            const int v = l * 46 / 100;
            line[x] = qRgb(v, v, v);
        }
    }
    m_devVFBase = jpegOrientImage(q, shotO);
    m_devPlaceholderSize = size;
    if (t0) GLOG(QString("DEV placeholder exif=%1 grid=%2x%3 preview=%4x%5 ms=%6")
        .arg(shotO).arg(m_devVFBase.width()).arg(m_devVFBase.height()).arg(size.width()).arg(size.height())
        .arg(QDateTime::currentMSecsSinceEpoch() - t0));
}

// 闪光灯闪完后立即进入冲洗界面（负片/渐显视觉流程提前运转；成片任务仍等存盘完成后提交）
void PCamWindow::enterDevNow()
{
    if (!m_devPending) return;                      // 已进入或已取消
    if (!m_fg) { GLOG("enterDevNow skipped while background (pending close/capture guard; onCaptured will clean)"); return; }   // 后台不切冲洗页/不启动渐显动画；回前台且拍摄仍在途时由 onCaptured 正常进入
    if (m_camState != CamEngine::Capturing && m_camState != CamEngine::Ready) { m_devPending = false; return; }
    m_devBusy = true; m_devFinalizing = false; m_devConfirmWait = false; m_devShowLut = true; m_devStage = 0;
    m_devBase = QImage(); m_devGraded = QImage(); m_devGraded0 = QImage(); m_devNeg = QImage(); m_devSnap = QImage();
    m_devFade = false; m_devFadeS = 0; m_devFadeDur = kDevFadeMs; m_devFadeFrom = QImage();
        m_devRefine = false;
    m_adjOpen = false;
    m_zoomUi = false; m_zoomSwPending = false; m_zoomSwApp = false; m_zoomT->stop();   // r85：进冲洗页 → 变焦手势状态复位
    m_devLastTapT = 0; m_devNrZeroActive = false; m_devBaseCached = false;
    if (m_lutWorker) m_lutWorker->clearDevBaseCache();
    m_pages.enter(SDev);
    m_devAnimClock.start();
    m_anim->start();
    camSend(m_cam, CamEngine::CmdSetVfPaused, true);
    dirtyAll();
}

// r33：相机缓冲一到（还没写盘）就立刻用内存里的 JPEG 开始 800 宽预览 —— 不等 4MB 写 SD 卡（约 5 秒）
void PCamWindow::onImageBuffer(const QString &path, const QByteArray &data)
{
    // Keep writing the original without starting a background preview.
    // A quick return lets onCaptured submit one preview from the file.
    if (!m_fg || m_closeAfterCapturePending) return;
    if (m_surf != SDev || !m_devBusy || m_devPreviewStarted || m_devFileReady || path != m_devPath) return;
    if (!m_lut.isValid() || data.isEmpty()) return;
    const QString gpath = devOutputPath();
    if (gpath.isEmpty()) { GLOG("LUT preview skipped: no session output name"); return; }
    m_early.preview(path,m_devJobId);
    m_devJobId++;
    m_lutWorker->clearQueue();   // new capture preview
    m_devJobNr = m_nr;
    m_devPreviewStarted = m_lutWorker->submit(m_lut, path, gpath, false, m_jpegQ, m_nr, false, m_devJobId, data, false, false, false, m_bright, m_contrast, m_sat, m_grainEnabled);
    if (!m_devPreviewStarted) {
        // onCaptured will retry from disk only after a successful original write.
        GLOG(QString("LUT buffer preview REJECTED id=%1; wait for capture result").arg(m_devJobId));
        return;
    }
    GLOG(QString("LUT preview job submitted (from buffer) %1 id=%2 bytes=%3").arg(path).arg(m_devJobId).arg(data.size()));
}

// 相机拍摄瞬间快照（CCameraSnapshot）：实际拍摄像素的小图；先于高清预览上屏，避免用取景帧冒充成片。
void PCamWindow::onDevSnapshot(const QByteArray &jpeg, int orient, const QString &path)
{
    if (!m_fg || m_closeAfterCapturePending) return;
    if (jpeg.isEmpty()) return;
    if (path.isEmpty() || path != m_devPath) { GLOG("DEV camera snapshot ignored (stale path)"); return; }
    if (!m_devPending && !(m_surf == SDev && (m_devBusy || m_devFinalizing || m_devConfirmWait))) { GLOG("DEV camera snapshot ignored (outside capture session)"); return; }
    QImage im = QImage::fromData(jpeg);
    if (im.isNull()) { GLOG("DEV camera snapshot decode FAILED bytes=" + QString::number(jpeg.size())); return; }
    if (orient >= 1 && orient <= 8 && orient != 1) im = jpegOrientImage(im, orient);
    m_devSnap = im.convertToFormat(QImage::Format_RGB32);
    GLOG(QString("DEV real camera snapshot ready %1x%2 orient=%3 bytes=%4").arg(m_devSnap.width()).arg(m_devSnap.height()).arg(orient).arg(jpeg.size()));
    if (!m_devRefine && m_devGraded.isNull() && !m_devFade && m_devFadeS == 0) {
        // 仪式感：用相机拍下的真实小图做1.2秒「真实负片→真实正片」渐显；正片目标必须套当前LUT+画面调节，才是成片所见即所得
        QImage rawSnap = m_devSnap;
        QImage pos = rawSnap;
        if (m_lutOn && m_lut.isValid()) m_lut.apply(pos);
        applyImageAdjustOnly(pos, m_sat, m_contrast, m_bright);
        QImage neg = rawSnap.copy();
        for (int y = 0; y < neg.height(); ++y) {
            QRgb *ln = (QRgb *)neg.scanLine(y);
            for (int x = 0; x < neg.width(); ++x) { const QRgb px = ln[x]; ln[x] = qRgb(255 - qRed(px), 255 - qGreen(px), 255 - qBlue(px)) | (px & 0xff000000); }
        }
        m_devSnap = pos; m_devNeg = neg; m_devFadeFrom = neg; m_devGraded = pos;
        if (!pos.isNull()) m_devVFBase = QImage();
        m_devFade = true; m_devFadeS = QDateTime::currentMSecsSinceEpoch(); m_devFadeStart.start(); m_devFadeDur = kDevFadeMs;
        if (m_anim && !m_anim->isActive()) m_anim->start();
        GLOG("DEV camera snapshot -> start 1.2s negative->positive fade (actual captured pixels, LUT+adjust applied to target)");
        if (m_surf == SDev) update(vfRect());   // 立刻以负片刷新第一帧，不等下一个动画节拍
    }
    if (m_surf == SDev && m_devGraded.isNull() && !m_devFade) update(vfRect());
}

void PCamWindow::onCaptured(const QString &path, int bytes, int err, int ms, const QByteArray &rawSample)
{
    if (!m_recovery.acceptResult(path)) {
        GLOG(QString("CAPTURE stale terminal ignored err=%1 bytes=%2 path=%3").arg(err).arg(bytes).arg(path));
        return;
    }
    if (err || !m_fg || m_closeAfterCapturePending || !m_devPending) m_early.clear();
    // Check eligibility before leaving the develop page resets its flags.
    const bool mayRetry=m_recovery.consume(path,err,bytes,m_fg && !m_closeAfterCapturePending &&
        (m_surf==SMain || (m_surf==SDev && m_devPath==path && !m_devFileReady && !m_devPreviewStarted &&
                           !m_devCancel && !m_discardRequested)));
    m_captureCmdPending = false;   // v74
    if (m_closeAfterCapturePending || !m_fg) {
        m_recovery.finish();
        // 后台期间拍摄到终态（buffer/CapWriter 已走完）：保留原片，跳过 dev/LUT 处理，随后立即关相机。
        // 这样既不会让固件缓冲因后台强关而丢，也不会在后台继续跑预览/定稿。
        m_closeAfterCapturePending = false;
        GLOG(QString("BG_CAPTURE terminal while background err=%1 path=%2 bytes=%3 -> %4").arg(err).arg(path).arg(bytes).arg(err == 0 ? "keep original, skip LUT/dev, close camera" : "failed/cancelled while background, close camera"));
        if (err == 0) {
            m_shots++; m_lastBytes = bytes; m_railDirty = true; m_railLatestNeedScan = true;
            if (!m_railLatestHint.isEmpty() && m_railLatestHint != path) m_railLatestPrevHint = m_railLatestHint;
            m_railLatestHint = path;
            GLOG(QString("SHOT_BG %1 %2 B %3 ms (LUT/dev skipped in background; original kept)").arg(path).arg(bytes).arg(ms));
        }
        if (err != 0) m_bgCaptureError = U("拍照失败, ") + errName(err);
        m_devPending = false; m_devFileReady = false; m_devPreviewStarted = false;
        if (m_surf == SDev) {
            openSurface(SMain);   // wasDev：abortJob/jobId++/清理派生临时/图像/标志；原片保留（removeFinal=false）
        } else {
            // U14：相机缓冲区写盘与 LUT 择图预执行/保存可同时在途；后者未完成时不可撤其提交闸门。
            const bool protectPickPrep = (m_surf == SLut && ((m_lutPickPrepId > 0 && !m_lutPickPrepReady) || m_lutPickSaving));
            if (!protectPickPrep) { m_lutWorker->abortJob(); ++m_devJobId; }
            else GLOG("BG_CAPTURE terminal: protect in-flight LUT pick prep/save (skip worker abort/jobId)");
            m_devFinalT->stop(); m_devFinalizing = false; m_devConfirmWait = false;
            m_devBusy = false; m_anim->stop(); m_devFade = false; m_devStage = 0;
            if (m_cancelT->isActive()) m_cancelT->stop();
            m_devCancel = false; m_cancelSec = 0;
        }
        m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_shootAfterAf = false;
        m_afRetargetPending = false; m_afterShotHalf = false; m_afLightTmp = false;
        closeEngines();
        dirtyAll();
        return;
    }
    if (err != 0) {
        m_devPending = false;                                   // 拍摄失败：取消待进入冲洗界面的标记
        const bool protectPickPrep = (m_surf == SLut && ((m_lutPickPrepId > 0 && !m_lutPickPrepReady) || m_lutPickSaving));
        if (!protectPickPrep) { m_lutWorker->abortJob(); ++m_devJobId; }   // v83：写盘失败/拒拍/超时 → 作废在途预览job；2026-12-23 P2：LUT页pickPrep在途时不可撤gate
        else GLOG("onCaptured err: protect in-flight LUT pick prep (skip worker abort/jobId)");
        m_devFinalT->stop(); m_devFinalizing = false; m_devConfirmWait = false; m_devPreviewStarted = false;
        m_devFade = false; m_devStage = 0;
        if (m_halfDown) m_afterShotHalf = true;                 // v4：半按保持时拍/写失败，松键后仍须重确认旧锁，不能残留到下一张
        // r85：写入失败（盘满/拒访问）→ 不管预览是否已解锁/有没有成片，都完整清理回主界面（以前预览已解锁时会卡在冲洗页，确定/返回都没反应）
        if (m_surf == SDev) { m_devFinalT->stop(); m_devFinalizing = false; m_devConfirmWait = false; m_devPreviewStarted = false; m_devBusy = false; m_anim->stop(); openSurface(SMain); }
        else { m_devBusy = false; m_anim->stop(); }
        if (err == -26 || err == -43) {                         // KErrDiskFull / KErrDirFull：写盘时盘满了
            setMsg(path.startsWith(m_sdDrive + ":", Qt::CaseInsensitive) ? U("SD卡已满！请及时清理！") : U("内存已满！请及时清理！"));
        } else if (err == KErrAccessDenied || storageBlocked()) setMsg(U("储存正在其他设备占用"));
        else setMsg(U("拍照失败, ") + errName(err));
        GLOG(QString("CAPTURE error notice err=%1 surf=%2").arg(err).arg((int)m_surf));
        // v83：失败/超时/拒拍同样做拍后AF复位（原成功路径才做）；否则 m_af==2 旧锁/兜底状态残留，下一张快门直接用旧焦平面不重新对焦
        if (!m_halfDown) {
            if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
            m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_shootAfterAf = false; m_afRetargetPending = false;
            camSend(m_cam, CamEngine::CmdCancelAf);
            QTimer::singleShot(900, this, SLOT(afRelock()));
            m_afterShotHalf = false;
        } else m_afterShotHalf = true;
        if (err == -18 && m_fg) {   // KErrNotReady：重启后相机处于坏capture态；自动关/重开一次（与改尺寸恢复同理）
            const bool autoRetry = mayRetry && m_surf==SMain && !m_adjOpen;
            m_retryT->stop();
            m_recovery.reopen(autoRetry);
            GLOG("CAPTURE err=-18 (KErrNotReady): auto close+reopen camera to recover capture pipeline");
            GLOG(autoRetry ? "CAPTURE retry armed: auto shoot once after camera Ready"
                           : "CAPTURE retry skipped: no eligible foreground request");
            if (autoRetry) setMsg(U("相机未就绪，正在重启并自动重试…"));
            closeEngines();
            QTimer::singleShot(250, this, SLOT(openEngine()));
        } else if (err == -18) {
            m_recovery.finish();
            GLOG("CAPTURE retry canceled: not foreground");
        } else m_recovery.finish();
        dirtyAll();
        return;
    }
    m_shots++; m_lastBytes = bytes; m_railDirty = true; m_railLatestNeedScan = true;   // 最新拍摄缩略图需在回主界面时更新
    m_recovery.finish();   // 2026-12-25：拍成功清掉-18自动重试状态（含用户手动拍成功覆盖已排重试）
    if (!m_railLatestHint.isEmpty() && m_railLatestHint != path) m_railLatestPrevHint = m_railLatestHint;
    m_railLatestHint = path;   // 返回主界面rail优先用本次已知最新路径，避免全目录Time排序
    GLOG(QString("SHOT %1 %2 B %3 ms mode=%4").arg(path).arg(bytes).arg(ms).arg(U(kModeName[m_mode])));
    if (m_devPending) {
        // 存盘完成：若闪光灯闪完时已提前进入冲洗界面则保持现状，否则现在进入；随后提交冲洗任务
        m_devPending = false;
        if (m_surf != SDev) {
            m_devPath = path; m_devOut.clear(); m_devOutNr = -1; if (m_devOutPath.isEmpty()) m_devOutPath = uniqueLutPickPath(path, m_sdDrive); m_devBusy = true; m_devFinalizing = false; m_devConfirmWait = false; m_devShowLut = true; m_devStage = 0;
            m_devBase = QImage(); m_devGraded = QImage(); m_devGraded0 = QImage(); m_devNeg = QImage(); m_devSnap = QImage();
            m_devFade = false; m_devFadeS = 0; m_devFadeDur = kDevFadeMs; m_devFadeFrom = QImage();
        m_devRefine = false;
            m_adjOpen = false;
            m_zoomUi = false; m_zoomSwPending = false; m_zoomSwApp = false; m_zoomT->stop();   // r85：进冲洗页 → 变焦手势状态复位
            m_devLastTapT = 0; m_devNrZeroActive = false; m_devBaseCached = false;
            if (m_lutWorker) m_lutWorker->clearDevBaseCache();
            m_pages.enter(SDev);
            m_devAnimClock.start();
            m_anim->start();
            camSend(m_cam, CamEngine::CmdSetVfPaused, true);
        }
        dirtyAll();
        m_devFileReady = true;                          // r33：原片已落盘
        m_devRawStamp = path + "|" + lutInputStamp(path);
        m_devRawSample = rawSample;
        devCommit.begin(m_devOutPath);
        m_devOutStamp.clear();
        const bool pendingChoice = m_early.active();
        const bool sameOriginal=m_fg && m_surf==SDev && path==m_devPath &&
            !m_devDiscardPending && m_lastBytes>0 && (!(pendingChoice || m_devCancel) ||
            (m_devRawStamp!=path+"|" && QFileInfo(path).size()==m_lastBytes));
        const int intent=m_early.take(path,m_devJobId,sameOriginal);
        if ((pendingChoice && !intent) || (m_devCancel && !sameOriginal)) {
            m_devConfirmWait=false; m_devCancel=false; m_cancelSec=0; m_cancelT->stop();
            GLOG("DEV early action invalidated; keep original");
        }
        bool deleting=false;
        if (intent==DevCaptureIntent::Drop && m_devCancel && m_cancelSec<0) {
            // On Stop, continue the ordinary disk preview/final path below.
            deleting=!(m_dz.mode==DevZoomGesture::Legacy && m_dz.button.key==8 && m_dz.button.valid);
            m_cancelSec=1;
            onCancelTick();
        }
        if (deleting) {
            GLOG("DEV discard received matching original");
        } else if (intent==DevCaptureIntent::Save && m_devConfirmWait && !m_devCancel) {
            m_devConfirmWait=false;
            confirmDev();
        } else if (m_devPreviewStarted) {                      // r33：缓冲预览已提前提交 → 不重复提交；若预览已到 stage2（先前因无文件 deferred）→ 现在补交全尺寸定稿
            if (m_devStage >= 2 && !m_devFinalizing && m_surf == SDev) { m_devFinalT->stop(); submitDevFinal(); }   // r100：先停已排队的 650ms 定时器（否则首轮定稿完还会再交一整轮）
        } else {
            QMetaObject::invokeMethod(this, "applyLutTo", Qt::QueuedConnection, Q_ARG(QString, path));
        }
        // 拍后复位对焦状态（808 拍照后镜头位置不可假设，必须重新确认），随后 0.9s 静默重锁：
        // 下一张快门要么直接拍（锁已恢复），要么等正在进行的静默对焦——绝不在快门时拉风箱
        if (!m_halfDown) {
            if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);   // v2：清状态前先恢复焦段
            m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_shootAfterAf = false; camSend(m_cam, CamEngine::CmdCancelAf);
            QTimer::singleShot(900, this, SLOT(afRelock()));
            m_afterShotHalf = false;
        } else m_afterShotHalf = true;   // v4：半按仍按住拍到 → 松键后补做拍后重确认
        saveSettings();
        dirtyAll();
        return;
    }
    if (m_lutOn && m_lut.isValid() && lutApplies() && m_surf == SMain) {
        // 冲洗任务提交兜底（正常路径在 m_devPending 分支提交）；仅主界面提交，别在LUT库/图库页撤销pickPrep gate
        QMetaObject::invokeMethod(this, "applyLutTo", Qt::QueuedConnection, Q_ARG(QString, path));
    } else if (m_lutOn && m_lut.isValid() && lutApplies() && m_surf != SMain) {
        GLOG(QString("CAPTURE fallback LUT apply skipped on surf=%1 (keep active LUT pick prep intact)").arg((int)m_surf));
    } else if (m_lutOn && m_lut.isValid()) setMsg(U("分辨率过高，未套 LUT"));
    if (!m_halfDown) {
        if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);   // v2：清状态前先恢复焦段
        m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_shootAfterAf = false; camSend(m_cam, CamEngine::CmdCancelAf);
        QTimer::singleShot(900, this, SLOT(afRelock()));
        m_afterShotHalf = false;
    } else m_afterShotHalf = true;   // v4：半按仍按住拍到 → 松键后补做拍后重确认
    saveSettings();
    dirtyAll();
}

