static qint64 g_rspT0 = 0;   // r55：输入→下一帧绘制的响应时间量测
static qint64 s_galTapT = 0;  // 素材库全屏双击计时（pinch/pan 一发生就清）
static QPoint s_galTapPt;

void PCamWindow::setForeground(bool fg)
{
    if (fg == m_fg) return;
    m_fg = fg;
    m_fgCloseRetries = 0;
    if (!fg && g_rspT0) {
        // Count an interrupted response separately. A later resume paint
        // would otherwise include minutes during which the app was hidden.
        GLOG(QString("RSP interrupted surf=%1 elapsedMs=%2").arg(int(m_surf))
             .arg(QDateTime::currentMSecsSinceEpoch()-g_rspT0));
        g_rspT0=0;
    }
    if (!fg) captureKeys(false);   // Release global keys even during the sensor's 800 ms grace.
    if (m_lutWorker) m_lutWorker->originalForeground(fg);
    if (!fg) m_fadePair.clear();
    if (!fg && m_startup) { m_startupTarget=SMain; m_startupOpen=false; }
    if (!fg) { m_catalogTimer->stop(); m_catalog.cancel(); m_lutBackdrop.release(); }
    else if (m_surf==SLut) {
        // Do not reset the user's scroll position on resume.
        if (m_catalog.settled()) m_catalog.begin(HP("E:/Pcam/luts"),m_pages.revision());
        else m_catalog.revision=0;
        m_catalogTimer->start(80);
    }
    if (!fg && m_surf==SDev) cancelTexturePreview();
    if (!fg) {
        suspendRailWork(); suspendGalleryReads();
        // The old file can still exist when a newer one is added over USB.
        // A capture finishing while hidden will supply its own fresh hint.
        m_railLatestHint.clear();
        m_railLatestPrevHint.clear();
    }
    if (!fg) m_recovery.retireSource(); // A quick return to foreground must not re-arm an old shutter.
    if (!fg) {
        m_ui.contacts.reset();
        // A late release must not focus, change a setting or commit a button
        // after resuming. Only a fresh press may re-arm its own input stream.
        m_pickNeedTouchBegin=m_pickNeedMousePress=true;
        m_panelTapTimer->stop(); m_panelContact=PanelContact(); m_panelDownUntil=0;
        m_listTapTimer->stop();
        if (m_surf==SLut || m_surf==SGallery) {
            m_gridGesture=GridGesture(); m_gridPointer=GridPointer(); s_galTapT=0;
            m_touchScrolledList=m_touchScr=m_drag=false;
        }
        if (m_surf==SGallery && m_galView>=0) {
            m_galFling=m_galPinchTail=false;
            m_galPinching=m_galReanchor=false;
            m_pinch.due.stop(); m_zoomPath.kind=0;
            if (m_galZoomAnimT) m_galZoomAnimT->stop();
        }
        m_ui.touch=m_ui.mouse=false; m_ui.touchOffset=m_ui.mouseOffset=QPoint(); stopUiSlide();
        // Foreground loss may be the final release of a failed zoom gesture.
        m_zoomTransfer.release(m_maxZoomSnap,m_zoomStep,m_zoomT->isActive());
    }
    if (fg && m_surf==SLut) checkLutPickRevision();
    if (m_lq.pending()) {
        if (!fg) cancelLutQuick(true);   // 取消未提交的保存、择图或返回意图
        else if (m_surf == SLut) { m_lq.age.start(); launchLutQuick(); }
        else cancelLutQuick();
    }
    if (!fg && m_surf == SDev) { m_waitFrame.image=QImage(); m_devRaster.forget(); m_devFadeBuf=QImage(); clearDevZoom(); }
    GLOG(QString("FOREGROUND %1").arg(fg));
    if (!fg) m_openWheel = QImage();
    if (!fg) m_optTransSwallowTouch = false;   // 系统中断触摸可能没有 TouchEnd
    if (!fg && m_optTrans) finishOptTransition();   // 2026-12-25：切后台立即结束选项页转场
    if (fg && m_fgCloseT && m_fgCloseT->isActive()) { m_fgCloseT->stop(); GLOG("FG1 within 800ms grace -> cancel deferred close; keep camera alive (no sensor reload)"); }
#ifdef Q_OS_SYMBIAN
    TInt fgDisp = -1, fgBack = -1, fgBright = -1, fgAuto = -999, fgGu = -999, fgInact = -1;
    TInt fgDispErr = HAL::Get(HALData::EDisplayState, fgDisp);
    TInt fgBackErr = HAL::Get(HALData::EBacklightState, fgBack);
    TInt fgBrightErr = HAL::Get(HALData::EDisplayBrightness, fgBright);
    TInt fgAutoErr = RProperty::Get(TUid::Uid(0x101F8767), 0x00000501, fgAuto);   // KCoreAppUIsAutolockStatus
    TInt fgGuErr = RProperty::Get(TUid::Uid(0x101F8767), 0x00000102, fgGu);       // KCoreAppUIsDisableKeyguard
    fgInact = (TInt)User::InactivityTime().Int();
    GLOG(QString("FG%1 screen disp=%2(err%3) backlight=%4(err%5) bright=%6(err%7) autolock=%8(err%9) keyguardDisable=%10(err%11) inactSec=%12").arg(fg ? 1 : 0).arg(fgDisp).arg(fgDispErr).arg(fgBack).arg(fgBackErr).arg(fgBright).arg(fgBrightErr).arg(fgAuto).arg(fgAutoErr).arg(fgGu).arg(fgGuErr).arg(fgInact));   // 2026-12-23：失焦瞬间是熄屏/自动锁/亮屏被抢焦点，用状态区分
#endif
    if (!fg) GLOG(QString("FG0 detail surf=%1 pressId=%2 nr=%3 finalizing=%4 nrAgeMs=%5 boost=%6 boostTimer=%7").arg((int)m_surf).arg(m_pressId).arg(m_nr).arg(m_devFinalizing ? 1 : 0).arg(m_nrTick.isValid() ? (qint64)m_nrTick.elapsed() : -1).arg(m_screenBoost ? 1 : 0).arg(m_boostT && m_boostT->isActive() ? 1 : 0));   // 2026-12-23：黑屏/锁屏诊断（锁屏键误触 vs 自动锁）
    applyScreenBoost();                              // r20：切后台恢复原亮度/停防熄屏，回前台重新生效
    if (!fg) {
        m_photo.noFrame();
        m_photo.takeHeader();
        if (!m_galPendingDel.isEmpty()) {
            m_galPendingDel.clear();
            setMsg(U("删除失败，请稍后重试"));
            GLOG("GAL pending delete canceled on FG0");
        }
        // ADJ: interrupted gesture. Restore the last committed value before any pending settings flush.
        if (m_adjOpen && m_pressId>=21 && m_pressId<=23) {
            if (m_pressId==21) m_sat=m_scroll0;
            else if (m_pressId==22) m_contrast=m_scroll0;
            else m_bright=m_scroll0;
            m_adjPaintT->stop();
            m_adjResetTap=false;
        }
        flushPendingSave();          // 2026-12-25：退后台前落盘延迟保存的设置
        m_countT->stop(); m_count = 0;
        m_early.clear(); m_cancelT->stop(); m_devCancel = false; m_devConfirmWait = false;   // 2026-12-24：后台同时清除确认等待，防final完成照旧执行原确认
        if (m_pressId == 31 || m_pressId == 32) {   // U3 审计修复：即使值被边界夹紧/回到原值，FG0 也恢复按下前生效档位
            const bool nrChanged = (m_nr != m_nrAtPress);
            m_nr = m_devNrZeroAtPress ? m_nrBeforeZeroSwipe : m_nrAtPress;   // 2026-12-25：从0档视图起手时 m_nrAtPress=0；FG0回滚要回原调整档
            m_devNrZeroActive = m_devNrZeroAtPress; m_nrPaintT->stop();
            GLOG(QString("NR swipe rollback on foreground loss -> %1 changed=%2 restore zeroActive=%3").arg(m_nr).arg(nrChanged ? 1 : 0).arg(m_devNrZeroActive ? 1 : 0));
        }
        m_pressId = 0; m_drag = false; m_zoomUi = false; m_zoomSwPending = false; m_zoomSwApp = false; m_zoomT->stop();   // r85：切后台 → 清触摸/变焦瞬时状态（release 可能收不到）
        m_devLastTapT = 0;                             // r102：切后台 → 清双击首击（手势可能被系统打断）；保留m_nr实际档位与上次档恢复缓存，回前台仍可双击恢复
        m_shootAfterAf = false; m_halfDown = false; m_afterShotHalf = false;
        cancelPendingRetry();
        // 审计修复：FG0前先取消在飞 AF 并恢复超焦兜底焦段/辅助灯；否则宽限内回前台会复用旧 AF，N8 硬件焦段停留 0x02/0x20
        if (m_af == 1 || m_afRetargetPending) camSend(m_cam, CamEngine::CmdCancelAf);
        if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
        if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }
        m_af = 0; m_afRetry = 0; m_afShotPending = false; m_afRetargetPending = false; m_afFallback = false; m_afFallbackOk = false;   // FG0清AF在飞状态，避免后台丢弃结果后m_af永为1
        m_openSizeAfterReady = false;   // v90fix：切后台取消延迟打开的尺寸页
        m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0;   // r101：切后台 → 停 UI 定时器（m_anim 33ms 全屏刷新/相册解码/LUT 构建等别在后台烧 CPU）
        m_pickTouchHeld = false;   // 系统可能没有送出 TouchEnd，回前台后允许新的鼠标按下。
        m_optSnap = false; m_touchScr = false; m_galPinching = false; m_galReanchor = false; m_touchScrolledList = false; m_touchTapHandled = false; m_afShotPending = false;   // 手势可能被系统打断，回前台后第一下仍可响应：别让 onFrame 的滚轮暂停标志/余指重锚卡到回前台
#ifdef Q_OS_SYMBIAN
        m_gridDelivery.lastPulse.invalidate();
#endif
        m_anim->stop(); m_galT->stop(); m_lutBuildT->stop(); m_lutWarmT->stop(); m_lutMarqT->stop(); if (m_lutPickHiT) m_lutPickHiT->stop();   // beta：后台停竖图预览高清线程轮询（线程结束回前台再收）
        if (m_surf == SLut && !m_lutPickSaving) {
            // U28：后台暂停 LUT 择图预览工作（不触碰保存任务；保存中的 prep/final/hi 全部保持原样）
            const bool hadHi = (m_lutPickHiDec != 0 || !m_lutPickHiPendingPath.isEmpty());
            if (m_lutPickPrepDebounceT) m_lutPickPrepDebounceT->stop();
            cancelLutPickHiRes();
            // 审计修复：已 ready 的完整 .pickprep 是可用结果，FG0 不再删除逼 FG1 重算；只取消在途 prep
            const bool canceledPrep = !m_lutPickPrepReady;
            if (canceledPrep) cancelLutPickPrep();
            if (m_lutWorker) m_lutWorker->clearPickBaseCache();
            if (hadHi) m_lutPickHiBgPaused = true;
            GLOG(QString("FG0 LUT pick bg pause: hiWasActive=%1 paused=%2 prepCanceled=%3").arg(hadHi ? 1 : 0).arg(m_lutPickHiBgPaused ? 1 : 0).arg(canceledPrep ? 1 : 0));
        } else if (m_surf == SLut && m_lutPickSaving) {
            GLOG("FG0 LUT pick save in progress -> keep save/prep/final untouched (watchdog remains active)");
        }
        if (m_surf == SLut && !m_lutPickSaving && m_lutPickHiT) m_lutPickHiT->stop();   // U28：后台不轮询，FG1 再启动回收/续跑
        m_resumeT->stop(); m_relockT->stop();
        if (m_devFinalT->isActive()) { m_devFinalT->stop(); m_devFinalBgPending = true; GLOG("BG final deferred (timer stopped in background)"); }   // 后台停止定稿延时timer，回前台再补排，禁止1Hz自续
        if (m_camState == CamEngine::Capturing || m_captureCmdPending) {
            // 拍摄在途保护：不能在固件还没给出照片缓冲/CapWriter 还没结束时关相机（会取消固件拍照或丢写盘成功回调）。
            // 前后台失焦只是延迟关相机，等 onCaptured 终态再安全收尾；若期间回前台则让本次拍摄按正常流程继续。
            m_closeAfterCapturePending = true;
            GLOG(QString("FOREGROUND LOST during capture (state=%1 cmdPending=%2) -> defer close until captured terminal").arg((int)m_camState).arg(m_captureCmdPending ? 1 : 0));
        } else if (m_fgCloseT) {
            m_fgCloseT->start(800);   // 800ms宽限：系统悬浮按钮/解锁界面造成短暂FG抖动时不关相机，FG1回来即取消
            GLOG(QString("FG close deferred 800ms grace (camState=%1) - avoid closing sensor on transient focus flaps").arg((int)m_camState));
        } else {
            closeEngines();
        }
        if (m_lutPrevValid && !m_lutPickSnapValid && !m_lutPickSaving) {
            if (m_lutNativeChosen && !m_lutOn) {   // 原生按钮主动选择：切后台保持原生且保留循环切换记忆，回前台仍可点原生切回旧LUT
                GLOG("FG0: keep user-chosen native + toggle memory");
            } else {   // 双击原片临时对比：FG0前恢复之前LUT
                m_lut = m_lutPrev; m_lutOn = true; m_lutSel = m_lutPrevSel; m_lutPath = m_lutPrevPath; m_lutGraded = m_lutPrevGraded;
                m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear();
                GLOG("FG0: restored previous LUT from native temp toggle before saveSettings");
            }
        }
        saveSettings();
    } else {
        if (!m_bgCaptureError.isEmpty()) {
            setMsg(m_bgCaptureError);
            m_bgCaptureError.clear();
            GLOG("BG_CAPTURE error replayed on foreground");
        }
        if (m_camState == CamEngine::Ready) captureKeys(true);   // v90：若重建在后台到Ready，回前台补键捕获
        if (m_surf == SDev && (m_devBusy || m_devConfirmWait || m_devFade)) m_anim->start();   // r101：回前台恢复必要的动画
        if (m_surf == SDev) {   // 2026-12-23：锁屏/切后台回来重算当前档即时预览，保证显示与m_nr一致（0档视图保留0档不重算）
            const bool needNr = m_nr != 0 && !m_devGraded0.isNull();
            if (needNr) requestTexturePreview();
            GLOG(QString("FG1 dev state nr=%1 zeroActive=%2 gradedNull=%3 showLut=%4 restoreNr=%5").arg(m_nr).arg(m_devNrZeroActive ? 1 : 0).arg(m_devGraded.isNull() ? 1 : 0).arg(m_devShowLut ? 1 : 0).arg(needNr ? 1 : 0));
        }
        // A same-name replacement may preserve the original file time.
        // Force the background reader to recheck the sample on return.
        m_railLatestMtime=-1;
        m_railDirty = true; m_railLatestNeedScan = true;   // 回前台时再刷新一次最新照片缩略图（不再用每10秒扫目录，避免取景卡顿）
        // USB 大容量储存/切后台会打断 MdaAudio 会话；回前台必须重建 player，不能沿用 ok=true 的旧对象。
        if (g_focusTone) g_focusTone->reset();
        if (g_tone) g_tone->reset();
        if (m_surf == SGallery) {
            m_galT->start();
            if (m_galScanPending) QTimer::singleShot(0,this,SLOT(finishGalleryOpen()));
            else if (!m_lutPickSaving) {
                // Only the same selection can wake an in-flight JPEG reader.
                // The worker rechecks the source revision before consuming bytes.
                if (m_galDec && !m_galDec.ready()) {
#ifdef Q_OS_SYMBIAN
                    const bool resumed=m_galView>=0 && m_galView==m_galDec->index() &&
                        m_galFiles.value(m_galView)==m_galDec->path() && m_galDec->resumeDirect();
                    if (!resumed)
#endif
                        m_galDec.cancel();
                }
                if (m_thumbDec && !m_thumbDec.ready()) m_thumbDec.cancel();
                if (m_galDec.ready() || m_thumbDec.ready()) onGalTick();
                m_gridRetried.clear(); m_retriedPhoto.clear();
                m_galBad.clear(); m_galFullBad.clear();
                scanGallery(); // background metadata only, no directory enumeration
            }
        } else if (m_galDec || m_thumbDec) m_galT->start();
        if (m_surf == SLut) m_lutBuildT->start();
        if (m_surf == SLut && m_lutPickHiBgPaused && !m_lutPickSaving && !m_lutPickPath.isEmpty()) {
            // U28：回前台恢复 LUT 择图高清预览底图（先回收仍在结束的旧解码，再续目标）；随后仍按去抖重新预执行。
            m_lutPickHiBgPaused = false;
            if (!m_lutPickHiDec) startLutPickHiRes(m_lutPickPath, -1);
            else {
                m_lutPickHiPendingPath = m_lutPickPath; m_lutPickHiPendingIdx = -1;
                if (m_lutPickHiT && !m_lutPickHiT->isActive()) m_lutPickHiT->start();
            }
            GLOG("FG1 resume LUT pick hi-res base decode");
        } else if (m_surf != SLut || m_lutPickSaving) {
            m_lutPickHiBgPaused = false;
        }
        if (m_lutPickHiT && (m_lutPickHiDec || !m_lutPickHiPendingPath.isEmpty())) m_lutPickHiT->start();   // beta：回前台继续收竖图LUT预览底图
        if (m_surf == SLut && !m_lutPickPath.isEmpty() && m_lutOn && m_lut.isValid() && !m_lutPickSaving) scheduleLutPickPrep();   // 2026-12-23：回前台后重新静置计时（不立即抢UI）
        if (m_surf==SLut && m_lutPickPath.isEmpty() && !m_lutPickSaving) m_lutWarmT->start();
        if (m_devFinalBgPending) {   // 后台到点的定稿延后：仅当前台、冲洗页、文件就绪、无busy/等待/在途定稿/已有成片时补排一次
            m_devFinalBgPending = false;
            const bool canSubmit = m_surf == SDev && m_fg && m_devFileReady && !m_devBusy && !m_devConfirmWait && !m_devFinalizing && m_devOut.isEmpty();
            if (canSubmit) { GLOG("BG final deferred -> reschedule on foreground"); m_devFinalT->start(650); }
            else { m_devConfirmAfterBg = false; GLOG(QString("BG final pending cleared (not eligible) surf=%1 fileReady=%2 busy=%3 wait=%4 fin=%5 out=%6").arg((int)m_surf).arg(m_devFileReady ? 1 : 0).arg(m_devBusy ? 1 : 0).arg(m_devConfirmWait ? 1 : 0).arg(m_devFinalizing ? 1 : 0).arg(m_devOut.isEmpty() ? 0 : 1)); }
        }
        if (m_closeAfterCapturePending) {
            m_closeAfterCapturePending = false;
            GLOG("FOREGROUND back during in-flight capture -> cancel deferred close; let captured finish normally");
        } else if (m_camState == CamEngine::Capturing || m_captureCmdPending) {
            GLOG("FOREGROUND back while capture in flight -> no openEngine/reopen, wait captured/Ready");
        } else {
            QTimer::singleShot(250, this, SLOT(openEngine()));
            m_resumeT->start();   // 回前台补恢复取景：后台/切页窗口里的 resumeVf() 可能因 !m_fg 早退且无人重排，导致 m_vfPaused 遗留为 true，重开相机也不出帧
        }
        // A pose reported while locked may already be obsolete. Let queued sensor events
        // replace it after foreground work, without delaying normal rotations or input.
        if (m_ui.requested!=m_ui.pose && !m_ui.scheduled) {
            if (m_ui.mode==0) {
                m_ui.scheduled=true;
                GLOG(QString("UI wake pose=%1 pending=%2").arg(m_ui.pose).arg(m_ui.requested));
                QTimer::singleShot(48, this, SLOT(applyUiPose()));
            } else requestUiPose(m_ui.sensor);
        }
    }
}

void PCamWindow::onFgCloseTimeout()
{
    if (m_fg) return;   // FG1已恢复（正常应已stop）
    if (m_camState == CamEngine::Capturing || m_captureCmdPending) { m_closeAfterCapturePending = true; GLOG("FG close grace expired during capture -> defer until captured terminal"); return; }
    GLOG(QString("FG close grace expired -> closeEngines (camState=%1)").arg((int)m_camState));
    closeEngines();
}

void PCamWindow::onTick()
{
    if (m_cam) m_cam->uiTick();
    // 日志线程会在首条入队后 200ms 内主动刷尾段，UI 的周期回调不再等待磁盘。
    if (m_fg && m_surf == SSettings) update(QRect(362, 50, 278, 310));
    static int hb = 0;
    if (++hb % 3 == 0) {                             // r21：每 ~30s 一条心跳（崩溃后最后一条心跳即线索）
        TInt ramFree = -1;
        HAL::Get(HALData::EMemoryRAMFree, ramFree);   // v44：文字渲染失效时区分是否低内存
        const int fh = QFontMetrics(fnt(13, true)).height();   // v44：字体引擎活着的旁证
        GLOG(QString("HB surf=%1 cam=%2 af=%3 devBusy=%4 fg=%5 shots=%6 t=%7ms ramFree=%8 fontH=%9")
             .arg((int)m_surf).arg((int)m_camState).arg(m_af).arg(m_devBusy ? 1 : 0).arg(m_fg ? 1 : 0).arg(m_shots)
             .arg(startClock ? startClock->elapsed() : -1).arg((int)ramFree).arg(fh));
    }
}

void PCamWindow::setMsg(const QString &s, int durationMs)
{
    m_gallerySavedPath.clear();
    m_msg=s;
    m_msgT->start(durationMs);
    update(vfRect());
}
void PCamWindow::msgClear() { m_gallerySavedPath.clear(); m_msg.clear(); update(vfRect()); }

