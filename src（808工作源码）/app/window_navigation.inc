// ================================================================ surfaces and taps
void PCamWindow::setMode(int m)
{
    if (m == m_mode) { if (m_surf != SSettings) openSurface(SMain); return; }
    m_count = 0; m_countT->stop();
    const bool fromSettings = (m_surf == SSettings);   // 设置页内切换模式：切换后留在设置页
    m_mode = m;
    GLOG(QString("MODE %1").arg(U(kModeName[m])));
    saveSettings();
    m_pages.enter(fromSettings ? SSettings : SMain);
    openEngine();
    dirtyAll();
}

void PCamWindow::openSurface(Surface s)
{
    typedef PcamPagePolicy Route;
    const Route::Decision decision=Route::visit(
        Route::screen(m_surf==SMain,m_surf==SLut,m_surf==SDev,m_surf==SGallery),
        Route::screen(s==SMain,s==SLut,s==SDev,s==SGallery),m_lutPickSaving,
        m_lutFromGallery,m_discardRequested,m_devPending,
        m_camState==CamEngine::Capturing || m_captureCmdPending,m_devFinalizing);
    if (decision!=Route::Allow) {
        if (decision==Route::DiscardBusy) {
            if (!m_devDiscardPending) setMsg(U("清理文件失败，请重试"));
            dirtyAll();
        } else if (decision==Route::WriterBusy) {
            setMsg(U("正在保存，请稍候")); update(vfRect());
        }
        GLOG(QString("SURF retained %1 request=%2 reason=%3").arg(int(m_surf)).arg(int(s)).arg(int(decision)));
        return;
    }
    if (m_startup) {
        // The latest tap wins. Only pages that depend on recovered files
        // or the LUT snapshot wait. Never replay an old shutter or pointer.
        m_startupTarget=s;
        m_startupRevision=m_pages.revision();
        if (s==SLut || s==SGallery) return;
    }
    if (!leaveLutQuick(s)) return;
    if (m_surf != s && (m_surf == SDev || s == SDev)) clearDevZoom();
    if (s != SMain) cancelPendingRetry();
    if (s != SMain && s != SOpt) m_openWheel = QImage();
    flushPendingSave();
    GLOG(QString("SURF %1 -> %2").arg((int)m_surf).arg((int)s));
    m_openSizeAfterReady = false;
    if (m_surf == SDev && s != SDev) {
        if (m_devDiscardT) m_devDiscardT->stop();
        m_devDiscardPending = false; m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock();
    }
    m_optReopen = false;
    m_ui.contacts.reset();
    m_pageGuard.start(QDateTime::currentMSecsSinceEpoch(),600);
    m_touchTapHandled = true; m_touchScr = false; m_touchScrolledList = false; m_galPinching = false; m_galReanchor = false; m_galPinchTail = false; m_drag = false;   // 切页冷却防误触

    // 2026-12-23：离开LUT页/换图先中止并清理选LUT即时预执行temp（确认成功已改名提交的走finalize，不在此误删）
    if (m_surf == SLut && s != SLut) { if (m_lutPickPrepDebounceT) m_lutPickPrepDebounceT->stop(); cancelLutPickPrep(); }
    // beta：从素材库单图「择色套图」进入LUT库后，未开始保存就按返回/划返 → 取消本次套LUT并回素材库同一张单图（不是主界面）
    if (m_surf == SLut && s == SMain && m_lutFromGallery && !m_lutPickSaving) {
        const QString backPath = m_lutPickPath;
        if (m_galDec && !m_galDec->wasStopped() &&
            (m_galDec->path()!=backPath || !matchesPickedFile(backPath))) m_galDec.cancel();
        cancelLutPickHiRes();   // beta：取消本次套LUT，同时停掉未完成的竖图高分辨率预览底图解码
        m_lutPickGallery = false;
        if (m_lutPickNoteT) m_lutPickNoteT->stop();
        m_lutPickNote.clear(); m_lutPickDst.clear(); m_lutPickBase = QImage(); m_lutPickPath.clear();
        m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear();
        if (m_lutPickSnapValid) restoreLutForPick();   // U9：取消择色套图恢复进入前的LUT
        else if (m_lutOn && m_lut.isValid() && !m_carBase.isNull()) { m_lutGraded = lutGradedCard(m_carBase, m_lut); } else m_lutGraded = QImage();
        m_lutFromGallery = false;
        if (m_msgT) m_msgT->stop(); m_msg.clear();
        if (!backPath.isEmpty()) { m_galReopenPath = backPath; s = SGallery; GLOG(QString("LUTCOLOR cancel -> back to gallery single path=%1").arg(backPath)); }
        else GLOG("LUTCOLOR cancel with empty pick path -> stay SMain");
    }
    if (m_surf == SOpt && s == SMain && m_optKind != 6) prepareOptCloseTransition();   // 2026-12-25：现有界面/交互不变，仅先拍快照，返回后做 192ms 反向转场
    // The in-flight entrance decode already builds the first grid card.
    // Let only that read finish. Never carry an external-open action across.
    if (s==SGallery && m_surf==SMain && m_railDec && !m_railDec->wasStopped() &&
        !m_railIndex && !m_railLatestWantPath.isEmpty() && m_railLatestWantPath==m_railLatestHint) {
        m_railOpenPending=0;
        GLOG("RAIL keep grid read");
    } else if (s!=SMain) suspendRailWork();
    const bool wasGal = (m_surf == SGallery);
    const bool wasLut = (m_surf == SLut);
    if (wasLut && s!=SLut) { m_catalogTimer->stop(); m_catalog.cancel(); m_lutBackdrop.release(); }
    // U9 审计修复：进素材库择图后直接取消返回 LUT、尚未选图时，结束临时快照；否则后续正常选 LUT 会在离页时被回滚。
    if (wasGal && s == SLut && m_lutPickPath.isEmpty() && !m_lutPickSaving && m_lutPickSnapValid) restoreLutForPick();
    if (wasLut && s != SLut && !m_lutPickSaving && !(s == SGallery && (m_lutPickGallery || m_lutFromGallery)) && m_lutPickSnapValid) restoreLutForPick();   // U9：真正离开择图流程→恢复原LUT
    const bool wasDev = (m_surf == SDev);
    const bool wasVfPausedPage = (m_surf == SLut || m_surf == SSettings || m_surf == SDev || m_surf == SGallery
#ifdef PCAM_TARGET_N8
        || m_surf == SOpt
#endif
    );
    if (s != SMain) m_afShotPending = false;   // 明确离开主界面：取消AF后排队抓拍
    if (s != SMain) {   // 离开主界面：清旧锁/待拍 flag；对焦中则取消（回主界面 afRelock 会重新锁）
        if (m_af == 1) camSend(m_cam, CamEngine::CmdCancelAf);
        if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);   // v2 关键修复：取消/切页不能把 0x20 超焦档留在硬件里
        if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }   // cancel 抑制 onAfDone → 手动灭辅助灯
        m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_shootAfterAf = false; m_afShotPending = false; m_afRetargetPending = false;   // v47
    }
    if (s != SMain) { m_zoomUi = false; m_zoomSwPending = false; m_zoomSwApp = false; }   // r72：离开主界面 → 变焦模块状态复位
    if (s!=SMain || m_surf!=SMain) m_vfHist.clear();
    if (m_surf == SOpt && s != SOpt) m_histBins.clear();   // 离开选项页（含离开 EV 页）清直方图
    const bool animateEntry = (s==SSettings || s==SGallery) && m_surf!=s;
    stopUiSlide();
    m_panelDownUntil=0;
    m_panelTapTimer->stop(); m_panelContact=PanelContact();
    m_listTapTimer->stop();
    m_pages.enter(s);
    // 暂停取景的页面无需保留上一帧派生图，给大图任务让出空间。
    if (s == SDev || s == SGallery || s == SLut || s == SSettings) {
        m_lutLiveKey.clear(); m_lutPrevBuf = QImage();
    }
    if (animateEntry) startUiSlide();
    m_gridGesture=GridGesture(); m_gridPointer=GridPointer();
    m_pressId = 0;
    m_pickNeedMousePress = m_pickNeedTouchBegin = true;   // 旧页的触摸尾部、合成鼠标移动和松手不跨页
    if (wasLut && s != SLut) { m_lutWorker->clearPickBaseCache(); }   // 2026-12-23：离开LUT页释放择图全尺寸源图缓存（~48MB）
    if (wasLut && s != SLut && s != SGallery && m_lutPrevValid && !m_lutPickSaving && !m_lutPickSnapValid) {
        if (m_lutNativeChosen && !m_lutOn) {
            // 原生按钮主动选择：退出保持原生（setLut(-1,true)已记住为上次选择）；清掉循环记忆即可
            m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear(); m_lutNativeChosen = false;
            GLOG("LUT native chosen -> keep native on leave (remembered last choice)");
        } else {   // 双击原片临时对比：退出恢复之前LUT
            m_lut = m_lutPrev; m_lutOn = true; m_lutSel = m_lutPrevSel; m_lutPath = m_lutPrevPath; m_lutGraded = m_lutPrevGraded;
            saveSettings();
            GLOG("LUT temporary original compare -> restored previous LUT before leaving LUT page");
        }
    }
    if (wasLut && s != SLut && s != SGallery) { m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear(); m_lutNativeChosen = false; m_lutFromGallery = false; }   // beta：离开LUT页清临时记忆/素材库返回标记
    if (wasLut && s != SLut && s != SGallery) { m_lutPickNote.clear(); if (m_lutPickNoteT) m_lutPickNoteT->stop(); }   // beta：离开LUT页清5秒提示/计时，避免下次进页面看到旧“已保存”
    if (wasLut && s != SLut) cancelLutPickHiRes();   // U27：离开LUT页（含去素材库择图）都停止高清预览底图解码
    if (wasLut && s != SLut) {
        if (m_lutWarmT) m_lutWarmT->stop();
        m_lutPickHiBgPaused=false;
        if (s!=SGallery || m_galReopenPath.isEmpty()) {
            m_galDec.cancel(); m_photo.forgetPrevious();
        }
    }
    if (m_lutWorker && wasLut && s != SLut) m_lutWorker->setPriority(QThread::LowPriority);   // 审计修复：含 fromGallery 取消转 SGallery；否则优先级永久 Idle   // 审计修复：这里原先误用已赋值的 m_surf（恒 false）→ 离 LUT 后 priority 永留 Idle
    // beta：离开LUT页（去拍照/设置等，非去素材库择图）→ 清自选预览，回默认示例图；保存成功在回调中单独清。
    if (wasLut && s != SLut && s != SGallery && !m_lutPickPath.isEmpty()) {
        m_lutPickPath.clear(); m_lutPickBase = QImage(); m_lutPickNote.clear(); if (m_lutPickNoteT) m_lutPickNoteT->stop();
        if (m_lutOn && m_lut.isValid() && !m_carBase.isNull()) { m_lutGraded = lutGradedCard(m_carBase, m_lut); } else m_lutGraded = QImage();
        GLOG("LUTPICK cleared on leaving LUT page");
    }
    // v83：从任何曾暂停取景器的页面回主界面，立即清旧取景帧/缩放缓存，等相机线程送新帧；否则暂停前最后一帧会继续显示到首帧到来
    if (s == SMain && wasVfPausedPage) { m_scaledFrame = -1; m_vfDisp = QImage(); m_frameSnap = QImage(); m_framesSnap = 0; m_lutLiveKey.clear(); }
    if (s == SMain && (wasLut || wasGal) && (m_bright || m_contrast || m_sat)) {
        const bool sw = lutSoftwareAdjust();
        camSend(m_cam, CamEngine::CmdSetImageAdjust, sw ? 0 : m_bright * 2,
                sw ? 0 : m_contrast * 2, sw ? 0 : m_sat * 2);
    }
    if (s != SMain && s != SDev) { m_halfDown = false; m_afterShotHalf = false; }   // v83：越页不保留半按状态，防释放事件丢失后粘滞
    m_touchTapHandled = false;   // v1.22 r120 修订：切页清去重标记
    if (s != SMain) m_adjOpen = false;              // 离开主界面：收起画面调节面板
    if (s != SMain && m_count > 0) { m_countT->stop(); m_count = 0; }   // 离开主界面：取消延时倒计时（防在别的页面突然拍）
    m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0;                       // 切页：停止惯性滚动
    m_optSnap = false;
    if (s == SLut) {
        if (wasGal && m_lutPickHiPendingPath.isEmpty()) checkLutPickRevision();
        m_lutLastTapT = 0;                  // 进入LUT库：清预览区双击首击，防跨页误判
        m_lutFoldScroll=0; m_lutScroll=0;
        refreshLutCatalog();
        camSend(m_cam, CamEngine::CmdSetVfPaused, true);           // r14：LUT 库是静态页 → 暂停取景器，CPU 全让给列表滑动
        if (m_lutPickPath.isEmpty() && !m_lutPickSaving && m_lutWarmT && !m_lutWarmT->isActive()) m_lutWarmT->start();   // beta：取消择图回LUT恢复常规预热
        if (wasGal && !m_lutPickPath.isEmpty() && !m_lutPickSaving && m_lutPickHiPendingPath.isEmpty()) startLutPickHiRes(m_lutPickPath, -1);   // U27：从素材库取消择图回LUT后恢复被取消的高清预览底图
    }
    if (s == SSettings) { m_setSel = -1; m_setNote.clear(); camSend(m_cam, CamEngine::CmdSetVfPaused, true); }   // r97：进入设置页不默认选中第 0 项（模式）→ 左侧无高亮，右侧留空等用户点选；静态页同样暂停取景器
    if (s == SSettings) m_setScroll = 0;   // v18：每次进设置从顶项开始
    if (s == SGallery) {
        if (!wasLut) { m_lutPickGallery = false; m_lutFromGallery = false; m_galReopenPath.clear(); }   // beta：正常进入素材库清择图/来源/待重开标记；从LUT返回保存时保留
        if (m_galleryIndex) m_galleryIndex->requestStop();
        m_galScanPending = true;            // 延后扫描：先把图库页画出来（保留上次列表时立即显示骨架）
        m_galScroll = 0;
        m_galView=m_galReopenPath.isEmpty() ? -1 : GalleryIndex::row(m_galFiles,m_galReopenPath);
        selectGalleryPhoto();
        // A committed photo already has full-size pixels. Let the list
        // worker restore controls during the slide before the CPU-heavy
        // JPEG read. Other entrances keep their first-paint priority.
        const bool committed=m_fg && m_galView>=0 && !m_photo.rendered().image.isNull() &&
            m_photo.rendered().path==m_galReopenPath;
        if (committed) finishGalleryOpen();
        repaint();
        if (!committed) QTimer::singleShot(0, this, SLOT(finishGalleryOpen()));
    }
    if (wasGal && s != SGallery) {
        if (m_msgT) m_msgT->stop(); m_msg.clear();   // beta：素材库内的已保存/失败提示离页即清，不在主界面补弹旧提示
        closeGallery();                     // 返回拍摄界面：彻底关闭素材库，释放内存/回收已完成解码线程
        if (s==SLut) {
            // Keep at most the selected stamped card for Cancel. The next
            // selection checks its edge sample again, even before the scan.
            const QString path=m_lutFromGallery ? m_lutPickPath : QString();
            const QImage card=m_galThumbs.value(path);
            const QString stamp=m_galThumbStamps.value(path);
            m_galThumbs.clear(); m_galThumbStamps.clear();
            // This exact card already exists. Count the in-flight source
            // once, with at least 16 MiB beyond claims and 112 MiB total.
            if (!path.isEmpty() && !card.isNull() && card.byteCount()<=2*1048576 &&
                !stamp.isEmpty() && PcamPhotoPixels::room(16*1048576,112*1048576)) {
                m_galThumbs.insert(path,card); m_galThumbStamps.insert(path,stamp);
            }
        }
    }
    // 离开冲洗界面：延迟恢复取景器（防撕裂）；静态页（素材库/LUT 库/设置）保持暂停
    if (s != SDev && s != SGallery && s != SLut && s != SSettings) m_resumeT->start();
    if (wasDev && s != SDev) {
        cancelTexturePreview();                       // r88：离开冲洗页 → 中止在途 job，清掉 .nr0 与所有临时文件（最终成片按选项已保留/已删）
        if (m_msgT) m_msgT->stop(); m_msg.clear();   // 2026-12-25：冲洗页的“正在删除/保存失败”等提示离页即清，不带到主取景界面
        // 性能：返回主界面前记住本次保留的最新 jpg，rail 刷新不用再全目录 Time 排序扫描（旧路径在慢卡上阻塞 UI 2–3 秒）
        if (s == SMain) {
            QString h;
            const bool outExists = !m_devOut.isEmpty() && m_devOut != m_devPath && QFileInfo(m_devOut).exists();
            if (m_devChoice == 1) { if (outExists) h = m_devOut; }
            else if (m_devChoice == 2) { if (QFileInfo(m_devPath).exists()) h = m_devPath; }
            else { if (outExists) h = m_devOut; else if (QFileInfo(m_devPath).exists()) h = m_devPath; }
            if (h.isEmpty() && !m_railLatestPrevHint.isEmpty() && QFileInfo(m_railLatestPrevHint).exists()) h = m_railLatestPrevHint;
            if (!h.isEmpty()) { m_railLatestPrevHint = m_railLatestHint; m_railLatestHint = h; }
            else m_railLatestHint.clear();
        }
        m_devLastTapT = 0; m_devNrZeroActive = false; m_devBaseCached = false; m_devConfirmAfterBg = false;   // r102：离开冲洗页 → 清双击首击/上次档恢复缓存；P1后台确认意图作废
        m_lutWorker->abortJob();                     // r88：在途定稿/预览一律作废（置 g_jobAbort + 撤销提交闸门）
        m_lutWorker->setSkipNr0(false);              // 2026-12-23：离开冲洗页复位确认跳过标记，下一张/下次调整正常允许nr0
        m_devJobId++;                                // r88：迟到回调一律作废（以前只清状态 → 成片状态可能在离开后被写回）
        m_devZeroStamp.clear();
        m_waitFrame.image=QImage();
        m_devFinalizing = false;                     // r88：中止即不再算「定稿中」
        if (m_devFinalWatchT) m_devFinalWatchT->stop();
        m_lutWorker->clearDevBaseCache();             // 离开冲洗页：释放worker里的全尺寸LUT底图缓存
        const bool devCleanupOkOnLeave = devCleanupFiles(m_devPath, false);           // r88：*.nr0 + *.tmp<jobId>（含 worker 生成但窗口没登记的 .nr0）
        if (!devCleanupOkOnLeave) GLOG(QString("DEV leave aux cleanup FAILED -> keep last output path for later retry: %1").arg(m_devOutPath));
        m_devGraded0 = QImage();
        m_devRaster.forget();
        m_fadePair.clear();
        m_devBase = QImage(); m_devNeg = QImage(); m_devGraded = QImage(); m_devFadeBuf = QImage(); m_devVFBase = QImage(); m_devSnap = QImage();   // v83：同N8，离开冲洗页释放~2.6MB常驻图
        m_restore0Pending = false;
        m_devConfirmWait = false;                    // r28
        m_early.clear();
        m_devPending = false; m_devFileReady = false; m_devPreviewStarted = false;   // 离开冲洗页 → 清当前拍摄会话标志，迟到回调不可再拉起冲洗页
        if (m_devFinalT) m_devFinalT->stop();
        m_devFinalBgPending = false;   // 离开冲洗页：后台延后的定稿待办作废（新会话不继承）
        // r67：离开冲洗页 → 读秒作废 + 清忙标志（否则边缘划走 / 读秒中离开会永久卡住快门）
        if (m_cancelT->isActive()) m_cancelT->stop();
        m_devCancel = false; m_cancelSec = 0;
        m_devBusy = false; m_anim->stop();
        m_nrReprocessAfter = false;
        m_restore0AfterFinal = false;
        m_devFinalWantsNr0 = false;
        if (devCleanupOkOnLeave) m_devOutPath.clear();   // 审计修复：清理失败保留实际名，后续 captureOne/析构/启动 sweep 才能继续清 _LUT2+ 的 aux
        m_devOutNr = -1; m_devNrZeroAtPress = false;   // U15：会话结束后清有效档位
        // r77 + v80：回主界面 → 立即清掉拍照前/冲洗页的旧取景帧及缩放缓存，等相机线程真正送来新帧再显示；
        // 否则 SURF 3→0 到 VF 恢复的首帧之间，取景框会继续显示刚冲洗/拍照前的静态画面1秒左右。
        m_scaledFrame = -1; m_vfDisp = QImage(); m_frameSnap = QImage(); m_framesSnap = 0; m_lutLiveKey.clear();
        if (s == SMain) update(vfRect());
    }
    // 2026-12-23视觉优先：从素材库取消择图回到LUT页，先视觉就绪；静置1600ms后才Low后台预执行
    if (s == SLut && m_surf == SLut && !m_lutPickPath.isEmpty() && m_lutOn && m_lut.isValid() && !m_lutPickSaving && m_lutPickPrepId == 0) scheduleLutPickPrep();
    if (s==SMain && m_railLatestNeedScan && !m_railLatestRefreshPending) m_railDirty=true;
    update();   // r55：切页只重绘，不让 buildBar/buildRail 白重建（状态变化处已 dirtyAll）
    if (m_optTransPrepared) startPreparedOptCloseTransition();
}

// 释放素材库：列表/缓存清空、停止解码定时器、回收已完成的解码线程（运行中的留给下次进入或析构收尾，绝不覆盖指针）
static void clearGalleryCards();


// The source may finish for either picker. Only a gallery return needs
// a back frame. Prep and explicit save own their source once submitted.
bool PCamWindow::canJoinPickedSource() const
{
    return m_fg && m_surf==SLut && !m_lutPickSaving && !m_lutPickPrepId &&
        !m_lutPickPath.isEmpty() && !m_lutPickInputStamp.isEmpty() &&
        !m_lutPickInputSample.isEmpty();
}

void PCamWindow::closeGallery()
{
#ifdef Q_OS_SYMBIAN
    m_gridDelivery.lastPulse.invalidate();
#endif
    m_pinch.due.stop(); m_zoomPath.kind=0; m_galPinching=false;
    if (m_galleryIndex) m_galleryIndex->requestStop();
    m_galScanPending=false;
    m_galPendingDel.clear();
    if (m_galZoomAnimT) m_galZoomAnimT->stop();   // P1：离页也停缩放动画
    // An untouched colour picker can return to this exact display frame.
    // Reuse the bounded back slot only, never an older or partial picture.
    const bool picker=canJoinPickedSource();
    // No new job. A card is already visible, so only the current reader
    // can finish. Its claim is counted by room() until it closes the file.
    const bool finish=picker && !m_photo.ready() && !m_lutPickBase.isNull() &&
        m_galDec && !m_galDec->wasStopped() && m_galDec->index()==m_galView &&
        m_galDec->path()==m_lutPickPath && PcamPhotoPixels::room(16*1048576);
    if (picker && m_lutFromGallery && m_photo.ready() && m_photo.base().path==m_lutPickPath &&
        !m_photo.base().sample.isEmpty() && PcamPhotoPixels::room(112*1048576)) m_photo.leave(true);
    else m_photo.clear();
    m_galQuickTiles.clear();
    m_galLastScrollMs = 0; clearGalleryCards(); m_galSweepPending=false;
    // 2026-12-23：缩略图内存/磁盘缓存保留（下次进入直接命中，不重解）；只清全图索引缓存和临时状态
    m_gridRetried.clear(); m_retriedPhoto.clear();
    m_galBad.clear(); m_galFullBad.clear();

    m_galView = -1;
    m_galFling = false; m_galFlingVX = 0; m_galFlingVY = 0;   // 审计修复：离库清自管惯性，重进不续跑
    if (m_galT && m_galT->interval() != 50) m_galT->setInterval(50);
    m_lutPickGallery = false;          // beta：离开素材库清择图模式
    m_galZoom = 1.0; m_galPan = QPointF(); m_galPinching = false; m_galZoomIdx = -1;
    if (!finish) { m_galDec.cancel(); m_galDec.retire(); }
    if (m_thumbDec) {
        if (m_thumbDec.ready()) {   // 2026-12-23：离页瞬间已解完的有效缩略图先入缓存，不因退出白渲染一次
            const bool tstop = m_thumbDec->wasStopped() || m_thumbDec->draft(); const QImage im = m_thumbDec->result(); const QString tp = m_thumbDec->thumbPath();
            const QString stamp = m_thumbDec->thumbStamp();
            m_thumbDec.retire();
            if (!tstop && !im.isNull() && GalleryIndex::row(m_galFiles,tp)>=0 && !stamp.isEmpty() && PcamPhoto::Frame::tileAt(tp,stamp)) {
                m_galThumbs.insert(tp, im); m_galThumbStamps.insert(tp, stamp);
                trimGalleryCards();
            }
        } else m_thumbDec->requestStop();
    }   // v84：离页也取消缩略图解码；正在读的那一张读完丢弃
    // v43：若仍有在跑线程，暂留 m_galT 作“回收器”；onGalTick 的离页分支在它们结束后 delete/置0 再停定时器。
    if (!m_galDec && !m_thumbDec) m_galT->stop();
}

QString PCamWindow::barValue(int slot) const
{
    if (slot == 0) return m_lutOn ? m_lut.name() : U("关");
    if (slot == 1) return m_flash == 0 ? U("关") : (m_flash == 1 ? U("自动") : U("开"));
    if (slot == 2) {
        return m_timer ? QString(U("%1 s")).arg(m_timer) : U("关");
    }
    if (slot == 3) {
        QSize s = m_capSizeSnap;
        QString mp = s.isValid() ? QString(U("%1M")).arg((s.width() * (qint64)s.height() + 500000) / 1000000) : QString("…");
        return QString("%1 %2").arg(mp).arg(m_aspect == 1 ? "16:9" : "4:3");
    }
    return QString();
}

void PCamWindow::barTap(int slot)
{
    if (slot == 3) {
        openOpt(6);                     // 尺寸 → 二级选择页
    }
    saveSettings(); dirtyAll();
}
