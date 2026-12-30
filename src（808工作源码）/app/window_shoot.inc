// ================================================================ shooting
void PCamWindow::shutter()
{
    if (!m_fg || m_surf != SMain) return;
    if (m_count > 0) {
        m_countT->stop(); m_count = 0;
        if (m_af==1 && m_recovery.focusOwner==PcamCaptureRecovery::Countdown &&
                !m_shootAfterAf && !m_afShotPending) {
            if (!m_afRetargetPending) camSend(m_cam, CamEngine::CmdCancelAf);
            if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
            m_afRetargetT->stop();
            m_af = 0; m_afRetry = 0; m_afFallback = m_afFallbackOk = false;
            m_afRetargetPending = m_afRearmPending = false;
            if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }
        }
        setMsg(U("已取消定时")); update(vfRect()); return;
    }
    if (m_camState != CamEngine::Ready || m_devBusy || m_devPending || m_openPending || m_captureCmdPending) return;   // 冲洗/待进冲洗/打开切换/拍摄在途期间禁止重入
    cancelPendingRetry();
    // A user shot still owns the shutter during AF and its 100 ms settling time.
    // Do not restart the countdown or fire early on the second key stage.
    if (m_shootAfterAf || m_afShotPending) return;
    if (m_timer > 0 && storageBlocked()) { GLOG("SHOT BLOCKED: storage occupied by other device"); setMsg(U("储存正在其他设备占用")); update(vfRect()); return; }   // r31：USB大容量存储占用时直接禁拍
    if (m_timer > 0) {
        m_count = m_timer; m_countT->start();
        m_shootAfterAf = false;              // 倒计时期间完成的对焦不触发拍摄（到点由 shootNow 统一拍）
        m_afRetry = 0;
        // 延时等待过程中自动对焦：倒计时开始立即发起 AF，等完若还在对焦则拍时静默等待完成
        if (m_af != 1) {
            startAf(m_afPt.isNull() ? vfRect().center() : m_afPt);
            if (m_af==1) m_recovery.focusOwner=PcamCaptureRecovery::Countdown;
        }
        update(vfRect()); return;
    }
    shootNow();
}

void PCamWindow::onCountdown()
{
    if (!m_fg || m_count <= 0) { m_countT->stop(); m_count = 0; return; }
    if (--m_count <= 0) { m_countT->stop(); m_count = 0; shootNow(); }
    update(vfRect());
}

void PCamWindow::shootNow()
{
    // 冲洗界面读秒删除与新拍摄互斥：立即终止读秒，防止倒计时回调误删新照片
    if (!m_fg || m_surf != SMain) return;
    if (m_openPending || m_captureCmdPending) return;   // v74：异步open/capture在途，不重复起拍
    if (m_camState != CamEngine::Ready || m_devBusy || m_devPending) {
        // v38 稳定性：倒计时结束可能恰逢相机 Failed/Capturing；旧代码会在这里置 m_shootAfterAf 后
        // startAf 静默 return，承诺悬挂到恢复 Ready 又被 afRelock 清掉 → 快门凭空丢失。
        m_countT->stop(); m_count = 0; m_shootAfterAf = false; m_afShotPending = false;
        GLOG(QString("SHOOT ABORTED: camera not ready state=%1 devBusy=%2 devPending=%3").arg((int)m_camState).arg(m_devBusy ? 1 : 0).arg(m_devPending ? 1 : 0));
        setMsg(U("相机未就绪，已取消拍摄")); update(vfRect());
        return;
    }
    if (m_devCancel) { m_cancelT->stop(); m_devCancel = false; }
    // The locked and failed-AF branches call captureOne synchronously.
    // It always checks the current volumes again, including after AF or a timer.
    if (m_af != 2 && m_af != 3 && storageBlocked()) {
        m_shootAfterAf = false; setMsg(U("储存正在其他设备占用")); update(vfRect()); return;
    }
    m_afRetry = 0;
    if (m_af == 2 || m_af == 3) { captureOne(); return; } // Locked or terminal failure. Do not refocus.
    if (m_af == 1) { m_shootAfterAf = true; return; }               // 静默对焦进行中：等待完成直接拍，绝不打断重启拉风箱
    if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }   // 快门触发对焦：触摸对焦的临时亮灯结束（夜景常开则保持）
    m_shootAfterAf = true;
    startAf(m_afPt.isNull() ? vfRect().center() : m_afPt, true);
}

void PCamWindow::captureOne()
{
    m_afShotPending = false;
    if (m_openPending || m_captureCmdPending) return;   // v74：已有open/capture在途
    // v3 修复：若在「红框等待重试」的 150ms 内按快门，会走 shootNow 的 m_af==3 直拍；此处先把仍亮的 AF 临时灯关掉
    if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }
    // Read each volume at most once in this dispatch. Never reuse a reading
    // from the earlier autofocus or countdown check.
    GosClock storage; storage.start();
    const qint64 sdFree=sdFreeBytes();
    const qint64 phoneFree=sdFree<0 ? camFreeBytes('E') : -1;
    if (sdFree<0 && phoneFree<0) { m_shootAfterAf = false; setMsg(U("储存正在其他设备占用")); update(vfRect()); return; }   // r31：占用中禁拍（含 AF 完成时刚好被 USB 占用的情形）
    // ---- 存储盘选择：储存卡(默认 F:)优先；卡满/不可写 → 提示并自动回退 E:；无卡 → E:；E: 也满 → 提示且不拍 ----
    const qint64 kMinFree = 20LL * 1024 * 1024;            // 预留余量：8MP 原片 + LUT 成片约需 ≤20MB
    const QString eRoot = HP("E:/DCIM/Pcam");
    const QString cardRoot = m_sdDrive + QString(":/DCIM/Pcam");
    QString dir = eRoot;
    bool cardFallback = false;
    if (m_saveLoc == 1) {                                 // v13：固定手机内存
        dir = eRoot;
    } else if (m_saveLoc == 2) {                           // v13：固定储存卡
        if (sdFree < 0) { setMsg(U("未检测到储存卡，请插入或改用自动/手机内存")); return; }
        if (sdFree < kMinFree || !QDir().mkpath(cardRoot)) { setMsg(U("储存卡已满或不可写！")); return; }
        dir = cardRoot;
    } else if (sdFree >= 0) {                              // 自动：卡片优先
        if (sdFree < kMinFree) cardFallback = true;
        else if (!QDir().mkpath(cardRoot)) cardFallback = true;
        else dir = cardRoot;
    }
    if (dir == eRoot) {
        const qint64 eFree = sdFree<0 ? phoneFree : camFreeBytes('E');
        if (eFree < 0 || eFree < kMinFree || !QDir().mkpath(eRoot)) {
            GLOG(QString("STORE E unavailable free=%1").arg(eFree));
            setMsg(eFree >= 0 && eFree < kMinFree ? U("内存已满！请及时清理！")
                   : U("手机内存不可用，请检查 E 盘"));
            return;
        }
        if (cardFallback) setMsg(U("SD卡已满！请及时清理！已选E盘储存！"));
    }
    GLOG(QString("STORE dir=%1 (sdFree=%2 fallback=%3 saveLoc=%4) storageMs=%5").arg(dir).arg((qint64)sdFree).arg(cardFallback ? 1 : 0).arg(m_saveLoc).arg(storage.elapsed()));

    QString path;
    GosClock lookup; lookup.start();
    PcamShotNames names(dir, dir == eRoot ? cardRoot : eRoot);
    path = names.raw(m_fileNo);
    if (path.isEmpty()) {
        GLOG(QString("CAPTURE name rejected rc=%1 probes=%2 ms=%3").arg(names.error()).arg(names.probes()).arg(lookup.elapsed()));
        setMsg(names.error() ? U("保存失败，请重试") : U("文件号已满！请清理照片"));
        return;
    }
    const qint64 rawNameMs=lookup.elapsed();
    GLOG(QString("CAPTURE %1 af=%2 range=0x%3").arg(path).arg(m_af == 2 ? "locked" : (m_af == 3 ? "FAILED" : (m_af == 1 ? "running" : "none"))).arg(m_focus, 0, 16));
    const int shotO = m_orient ? m_orient->orientation() : 1;
    if (m_orient) GLOG(QString("SHOT ORIENT exif=%1 angle=%2 raw=%3,%4,%5").arg(shotO).arg(m_orient->angle()).arg(m_orient->rawX()).arg(m_orient->rawY()).arg(m_orient->rawZ()));
    if (m_camState != CamEngine::Ready) { GLOG("capture refused"); return; }
    const bool lutWillApply = m_lutOn && m_lut.isValid() && lutApplies();
    QString capOutPath;
    if (lutWillApply) {   // 第二轮：发送快门命令前就确认能拿到唯一成片名，避免拍完才发现无输出名
        capOutPath = names.output(path);
        if (names.error()) {
            GLOG(QString("CAPTURE LUT name rejected rc=%1 probes=%2 ms=%3").arg(names.error()).arg(names.probes()).arg(lookup.elapsed()));
            setMsg(U("保存失败，请重试")); return;
        }
        if (capOutPath.isEmpty()) { GLOG("CAPTURE refused: no unique LUT output name"); setMsg(U("保存失败：没有可用文件名")); return; }
    }
    // Queue the last requested zoom ahead of exposure, without waiting
    // for a round trip or disturbing a successful focus lock.
    const int zoom=m_maxZoomSnap*m_zoomStep/100;
    const int step=m_zoomTransfer.beforeCapture(zoom,m_zoomT->isActive());
    m_zoomT->stop();
    if (step) {
        bool queued=false;
        m_zoomSendMS=QDateTime::currentMSecsSinceEpoch();
        ++m_zoomSendCount;
        camSend(m_cam,CamEngine::CmdSetZoom,zoom,step,0,0,QString(),&queued);
        if (!queued) {
            m_zoomTransfer.rejected(step);
            m_zoomT->start();
            setMsg(U("相机未就绪，已取消拍摄"));
            return;
        }
    }
    if (m_recovery.registerShot(path,m_fg && m_surf==SMain)) {
        m_retryT->stop();
        GLOG("CAPTURE retry superseded by a new capture");
    }
    m_captureCmdPending = true;   // v74：先锁再发
    suspendRailWork();
    bool posted=false;
    camSend(m_cam, CamEngine::CmdCapture, shotO, 0, 0, 0, path, &posted);
    if (!posted) {
        m_captureCmdPending=false; m_shootAfterAf=false; m_recovery.notPosted();
        cancelPendingRetry();
        m_railLatestNeedScan=true; m_railDirty=true;
        setMsg(U("相机未就绪，已取消拍摄")); update();
        GLOG("CAPTURE command not queued: unlock shutter, no develop session");
        return;
    }
    GLOG(QString("SHOT names rawMs=%1 throughDispatchMs=%2 probes=%3 peerOffline=%4")
         .arg(rawNameMs).arg(lookup.elapsed()).arg(names.probes()).arg(int(names.offline())));
    if (m_sound && g_tone) g_tone->play();
    // 单张 + LUT：闪光灯亮起时仍留在取景，闪完（无闪 0.3s / 有闪 1.1s）立即进冲洗界面运转流程——
    // 负片→渐显成片就是为这段等待时间准备的趣味视觉
    if (lutWillApply) {
        if (m_surf == SGallery) closeGallery();         // 素材库内按相机键：先释放素材库
        // r88：新照片开始前：作废上一张可能残留的在途 job，清掉上一张的 .nr0 / 临时文件（原片与已提交成片不动）。
        m_lutWorker->abortJob();
        m_devJobId++;
        devCleanupFiles(m_devPath, false);
        m_devFinalizing = false; m_devConfirmWait = false; m_devFinalT->stop();
        if (m_devFinalWatchT) m_devFinalWatchT->stop();
        m_devFinalWantsNr0 = false; m_devFinalNr = 0;
        m_nrReprocessAfter = false; m_restore0AfterFinal = false;
        m_early.clear(); m_devRawStamp.clear(); m_devRawSample.clear();
        m_devPath = path; m_devOut.clear(); m_devOutNr = -1; m_devOutPath = capOutPath; m_devPending = true;   // U15：本会话唯一成片名
        m_discardRawDone = false; m_discardRequested = false;
        m_devFileReady = false; m_devPreviewStarted = false;   // r33：这张新照片的缓冲预览/写盘状态
        m_devChoice = 0;               // r99：选项按张重置（原来沿用上一张的「仅存成片/仅存原片」→ 新照片会被误删原片/成片）
        m_devBase = QImage(); m_devGraded = QImage();
        m_nr = 0; m_devDragNr = 0; m_nrAtPress = 0; m_nrBeforeZeroSwipe = 0; m_devNrZeroAtPress = false;                     // r17：每张新图降噪归 0（不动 → 不运算）
        m_devGraded0 = QImage();
        m_restore0Pending = false;
        makeDevPlaceholder(shotO);
    enterDevNow();                                  // 2026-12-26：拍完马上进入冲图界面；正片预览就绪后完整1.2秒渐显，不再等闪光/300ms静止画面
    }
    update(vfRect());
}

