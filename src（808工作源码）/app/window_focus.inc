QRect PCamWindow::focusViewRect() const
{
    // 所有拍摄尺寸共用：以当前取景帧的真实宽高比算可见显示矩形（4:3 → 480×360 x=80；16:9 → 640×360）。
    const QImage &fr = m_frameSnap;
    if (!fr.isNull() && fr.width() > 0 && fr.height() > 0) {
        int vw = 640, vh = 640 * fr.height() / fr.width();
        if (vh > 360) { vh = 360; vw = 360 * fr.width() / fr.height(); }
        return QRect((640 - vw) / 2, (360 - vh) / 2, vw, vh);
    }
    if (m_aspect == 1) return QRect(0, 0, 640, 360);
    return QRect(80, 0, 480, 360);
}

void PCamWindow::postAfCommand(int op)
{
    // A rejected queue operation cannot produce either an attempt ID or
    // afDone. Keep the ordinary driver failure path separate from that case.
    m_af = 1;
    // Assign the serial before crossing threads. An old attempt-start
    // notification must never claim the next shutter after a resume.
    m_afAttemptSnap = m_afAttemptSnap >= 0x7fffffff ? 1 : m_afAttemptSnap + 1;
    bool posted = false;
    const bool temporary=m_afLightTmp && m_mode!=MNight;
    camSend(m_cam, op, m_afAttemptSnap, int(temporary), 0, 0, QString(), &posted);
    if (posted) return;

    const bool shot = m_shootAfterAf || m_afShotPending;
    m_af = 0; m_afRetry = 0;
    m_afRetargetPending = m_afRearmPending = false;
    m_afFallback = m_afFallbackOk = false;
    m_shootAfterAf = m_afShotPending = false;
    if (shot) m_recovery.dispatched(false);
    if (m_afLightTmp) {
        m_afLightTmp = false;
        camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired());
    }
    if (shot) setMsg(U("相机未就绪，已取消拍摄"));
    GLOG("AF command not queued: release pending focus without firing shutter");
}

void PCamWindow::startAf(const QPoint &pt, bool shootPending, bool fromTap, bool deferredRearm)
{
    if (!m_fg) return;   // v90：后台不发起AF
    if (m_camState != CamEngine::Ready || m_openPending || m_captureCmdPending) return;   // v74
    if (m_af!=1 || fromTap) m_recovery.focusOwner=PcamCaptureRecovery::Independent;
    if (m_afRetargetPending && m_af == 1) {   // 已在等旧 AF 排空：只更新“最后意图”，不重复取消/起表
        if (shootPending || m_shootAfterAf) return;
        if (fromTap) { m_afPt = pt; m_afHasPoint = true; }
        update(vfRect());
        return;
    }
    m_afRearmPending=false;
    if (m_afRetargetPending) m_afRetargetPending = false;   // 已被其他清理路径取消 → 旧 pending 作废
    if (m_af == 1) {
        // v4：点按=最新用户意图。旧版先改 m_afPt 再 m_af==1 return → 屏幕框移到用户点而硬件 ROI 还在旧点。
        // 待拍的 AF 不能偷换成别的目标；否则取消旧 AF、复原焦段/灯，再从用户点重新开始。
        if (shootPending || m_shootAfterAf) return;   // 等待拍摄中：不打断旧 AF；且不写 m_afPt，框不漂移
        // On the 808 this is the one bracket retry, not CAF. Do not swallow a nearby new target.
        if (m_afRetry==1 && m_afFallback && (pt-m_afPt).manhattanLength()<=8) {
            GLOG("AF same tap during box retry"); return;
        }
        GLOG("AF preempt: user retarget -> cancel old AF; defer 300ms to drain");
        camSend(m_cam, CamEngine::CmdCancelAf);
        if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
        if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }
        m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false;
        if (fromTap) { m_afPt = pt; m_afHasPoint = true; }
        m_af = 1;                       // 逻辑上仍 busy：afRelock/shootNow 不会抢入；旧 afDone 因 attemptId 不符被丢
        m_afRetargetPending = true;
        update(vfRect());
        m_afDrainUntil=QDateTime::currentMSecsSinceEpoch()+300;
        m_afRetargetT->start(300);   // 旧代取消后留300ms排空：日志曾见取消后239ms才来的OptimalFocus；加100ms tooSoon覆盖约400ms
        return;
    }
    const qint64 now=QDateTime::currentMSecsSinceEpoch();
    const bool userPoint=fromTap && !shootPending && !m_shootAfterAf && !m_afShotPending &&
                         m_surf==SMain && m_focus!=0x20 && m_focus!=0x40;
    const bool repeat=userPoint && m_af==2 && m_zoomStep>0 && m_afHasPoint &&
                      m_afTapMs>0 && now>=m_afTapMs && now-m_afTapMs<=4000;
    const bool rearm=(userPoint && (m_af==3 || repeat)) ||
                     (deferredRearm && m_focus!=0x20 && m_focus!=0x40);
    m_afTapMs=userPoint && !rearm ? now : 0;
    if (fromTap) { m_afPt=pt; m_afHasPoint=true; }
    // Wait only for outstanding work. Never pause a normal tap after an acknowledged zoom.
    const qint64 drain=m_afDrainUntil-now;
    const bool zoomTail=m_zoomTransfer.pending() && now>=m_zoomSendMS && now-m_zoomSendMS<500;
    if ((drain>0 && drain<=300) || zoomTail || m_zoomT->isActive() || m_zoomSwApp) {
        if (m_relockT) m_relockT->stop();
        if (m_af==3 && m_afFallback) camSend(m_cam,CamEngine::CmdSetFocusRange,m_focus);
        m_af=1; m_afRetargetPending=true; m_afRetry=0;
        m_afRearmPending=rearm;
        m_afFallback=m_afFallbackOk=false;
        if (shootPending) m_shootAfterAf=true;
        m_afRetargetT->start(drain>0 && drain<=300 ? int(drain) : 25);
        update(vfRect()); return;
    }
    m_afDrainUntil=0;
    if (m_relockT) m_relockT->stop();   // 新 AF 取代任何定时到的“空闲预对焦”
    if (!shootPending) m_shootAfterAf = false;   // 新的一次非快门对焦：清掉上一轮残留的「等焦后即拍」
    m_afRetry = 0;
    m_afFallbackOk = m_afFallback = false;
    if (rearm) {
        // The last Single already completed. Re-arm on explicit user intent only.
        GLOG(QString("AF rearm state=%1 zoom=%2 range=%3").arg(m_af).arg(m_zoomStep).arg(m_focus));
        camSend(m_cam, CamEngine::CmdCancelAf);
    }
    camSend(m_cam, CamEngine::CmdSetFocusMode, 1);
    if (rearm) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
    // 2026-12-25 回退：保留每 tap SetFocusMode(1)+ResetROIs（15:35 实测成功的序列）；上一版删掉后 4:3/高倍变焦对焦大面积失败。
    // 官方 QML：仅用户触摸才 setFocusROI；未触摸、超焦(0x20)、无穷远(0x40)不设 1x1 ROI（官方 Cxe 对这些 mode 会拒收 point）。
    const bool roiAllowed = (m_focus != 0x20 && m_focus != 0x40);
    if (!roiAllowed) m_afHasPoint = false;   // 超焦/无穷远实际走resetFocusPoint，不能把框画在触点
    if (m_afHasPoint && roiAllowed) {
        const QRect fv = focusViewRect();
        const int dx = qBound(0, m_afPt.x() - fv.x(), fv.width() - 1);
        const int dy = qBound(0, m_afPt.y() - fv.y(), fv.height() - 1);
        camSend(m_cam, CamEngine::CmdSetFocusPoint, dx, dy, fv.width(), fv.height());
    } else {
        camSend(m_cam, CamEngine::CmdResetFocusPoint);   // ROI=-1,-1 哨兵：用固件默认 AF 区
    }
    if (m_afLight) { camSend(m_cam, CamEngine::CmdSetAfLight, 1); m_afLightTmp = true; }   // r96：每次真正发起 AF 都先点亮辅助灯（静默锁焦/快门/重试同）
    postAfCommand(CamEngine::CmdStartAf);
    update(vfRect());
}

// v4：点按抢占的排空回调——等 300ms 让取消前的旧 OptimalFocus 过期（期间 m_afPending=false，引擎会丢；日志实测迟到239ms）
// 然后真正用最新用户点设 ROI 并 startAf。若期间用户又点/快门，m_afPt/m_shootAfterAf 已是最终意图。
void PCamWindow::afRetargetStart()
{
    if (!m_afRetargetPending) return;
    const qint64 now=QDateTime::currentMSecsSinceEpoch();
    if (m_fg && !m_openPending && !m_captureCmdPending &&
        m_surf==SMain && m_camState==CamEngine::Ready && m_af==1 &&
        (m_zoomT->isActive() || m_zoomSwApp ||
         (m_zoomTransfer.pending() && now>=m_zoomSendMS && now-m_zoomSendMS<500) ||
         (m_afDrainUntil>now && m_afDrainUntil-now<=300))) {
        m_afRetargetT->start(25); return;
    }
    m_afRetargetPending = false;
    if (m_af != 1) return;                       // 已被清理/页切换作废
    if (!m_fg || m_surf != SMain || m_camState != CamEngine::Ready || m_openPending || m_captureCmdPending) {
        m_afRearmPending = false;
        m_recovery.dispatched(m_captureCmdPending || m_camState == CamEngine::Capturing);
        m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_shootAfterAf = false; m_afShotPending = false; m_afRetargetPending = false;   // v47
        update(vfRect());
        return;
    }
    const bool shoot = m_shootAfterAf;
    m_af = 0;                                    // 让 startAf 作为一次正常的全新 AF 进入
    GLOG("AF preempt: drain done -> start at last tapped point");
    const bool rearm=m_afRearmPending;
    m_afRearmPending=false;
    const PcamCaptureRecovery::FocusOwner owner=m_recovery.focusOwner;
    startAf(m_afPt, shoot, false, rearm);
    if (m_af==1) m_recovery.focusOwner=owner;
}

void PCamWindow::afterAfCapture()
{
    // 官方 QML 在 AF 结果后等 100ms 才 startCapture。用独立抓拍令牌：这100ms内用户点按/滑动变焦造成 m_af 变化，
    // 不能把已经按下快门的这一张悄悄丢掉。只有离开主界面/切后台/相机不再 Ready/存储忙才取消。
    if (!m_afShotPending) return;
    if (!m_fg || m_surf != SMain || m_camState != CamEngine::Ready || m_devBusy || m_devPending || m_openPending || m_captureCmdPending) {
        m_afShotPending = false;
        m_recovery.dispatched(m_captureCmdPending || m_camState == CamEngine::Capturing);
        GLOG(QString("AF capture pending canceled: fg=%1 surf=%2 cam=%3").arg(m_fg ? 1 : 0).arg((int)m_surf).arg((int)m_camState));
        return;
    }
    m_afShotPending = false;
    if (m_af == 1) {                 // 期间又被点按/换对焦：等这次新AF出结果，仍要拍（m_shootAfterAf 会再次排100ms）
        m_shootAfterAf = true;
        GLOG("AF capture pending: new AF in progress -> wait for its result");
        return;
    }
    if (m_af == 0) {                 // 期间变焦清了锁：重新按快门流程对焦后拍，不能直接把这次意图扔了
        m_shootAfterAf = true;
        GLOG("AF capture pending: AF was cleared by zoom -> restart shutter flow");
        shootNow();
        m_recovery.dispatched(m_captureCmdPending || m_shootAfterAf || m_afShotPending);
        return;
    }
    captureOne();                    // m_af==2/3：成功/失败都照官方直接拍
    // A retake may have been accepted while waiting for AF. A volume can
    // disappear or fill up before dispatch, in which case no callback follows.
    m_recovery.dispatched(m_captureCmdPending);
}

// 2026-12-25：KErrNotReady(-18)自动重开相机后仅自动重拍一次；Ready+800ms的afRelock先起焦，Ready+1100ms触发。
void PCamWindow::cancelPendingRetry()
{
    m_retryT->stop();
    const PcamCaptureRecovery::Cancellation action=m_recovery.cancel(
        m_captureCmdPending || m_camState==CamEngine::Capturing);
    if (action==PcamCaptureRecovery::Unchanged) return;
    if (action==PcamCaptureRecovery::CancelFocus) { m_shootAfterAf=false; m_afShotPending=false; }
    GLOG("CAPTURE retry canceled by user or foreground loss");
}

void PCamWindow::retryCaptureAfterReopen()
{
    if (!m_recovery.waiting()) return;
    const bool allowed=m_fg && m_surf==SMain && m_camState==CamEngine::Ready &&
        !m_openPending && !m_devPending && !m_devBusy && !m_captureCmdPending &&
        !m_adjOpen && m_count<=0 && !m_closeAfterCapturePending;
    switch (m_recovery.advance(allowed,m_vfDirectSnap || m_framesSnap>0)) {
    case PcamCaptureRecovery::Cancel:
        GLOG("CAPTURE retry canceled (state changed before auto shot)");
        return;
    case PcamCaptureRecovery::PollFrame:
        m_retryT->start(250);
        GLOG("CAPTURE retry awaiting first frame");
        return;
    case PcamCaptureRecovery::NoFrame:
        GLOG("CAPTURE retry canceled: no frame after reopen");
        setMsg(U("相机未就绪，已取消拍摄"));
        return;
    case PcamCaptureRecovery::Shoot:
        GLOG("CAPTURE retry: camera Ready -> auto shoot once");
        shootNow();
        m_recovery.dispatched(m_captureCmdPending || m_shootAfterAf || m_afShotPending);
        return;
    default:
        return;
    }
}

void PCamWindow::onAfDone(bool ok, int attemptId)
{
    if (m_cam) m_cam->focusReceived(attemptId);
    if (m_afRetargetPending) { GLOG(QString("AF result ignored (retarget pending) gotAttempt=%1 ok=%2").arg(attemptId).arg(ok ? 1 : 0)); return; }   // v75：拆旧AF等待期间，旧代结果不能在排队后抢先被接受
    if (m_af != 1 || attemptId != m_afAttemptSnap) { GLOG(QString("AF result ignored (stale) state=%1 gotAttempt=%2 curAttempt=%3 ok=%4").arg(m_af).arg(attemptId).arg(m_afAttemptSnap).arg(ok ? 1 : 0)); return; }   // v3.2：attempt 代次校验；cancel/切页/新代后迟到回调不能写状态
    if (!m_fg || m_camState != CamEngine::Ready) { GLOG(QString("AF result ignored (background/not ready) fg=%1 cam=%2 ok=%3 -> reset AF state for relock").arg(m_fg ? 1 : 0).arg((int)m_camState).arg(ok ? 1 : 0)); m_af = 0; m_afRetry = 0; m_afShotPending = false; m_shootAfterAf = false; m_afRetargetPending = false; return; }   // 后台/非Ready迟到AF：复位AF状态，回前台可afRelock；不再永停m_af=1
    m_af = ok ? 2 : 3;
    if (ok && m_afSound && g_focusTone) { g_focusTone->setVolumePercent(afSoundPercent(m_afSound)); g_focusTone->play(); }   // v35：低40%/中70%/高100%
    // 2026-12-25：官方 1×1 点 ROI 仍是首次 Single 的唯一流程（成功/快门路径完全不变）；
    // 仅当点 ROI 失败且非等快门时，追加一次“屏幕对焦框同尺寸”ROI 的 Single 重试（4:3 高倍 1px 点易落在低对比区）。
    const bool willRetryBox = !ok && !m_shootAfterAf && m_afRetry == 0 && !m_afFallback && m_afHasPoint && m_surf == SMain;
    if (m_afLightTmp && !willRetryBox) {
        m_afLightTmp = false;
        camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired());
    }
    GLOG(QString("AF %1 (focus range 0x%2) dist=%3mm").arg(ok ? "LOCKED" : "FAILED").arg(m_focus, 0, 16).arg(m_focusDistSnap));
    const bool wasFallback = m_afFallback;
    GLOG(QString("AF stage retry=%1 fallback=%2 shootAfter=%3 surf=%4").arg(m_afRetry).arg(wasFallback ? 1 : 0).arg(m_shootAfterAf ? 1 : 0).arg((int)m_surf));
    m_afFallback = false;
    m_afFallbackOk = wasFallback && ok;
    if (m_surf != SMain && m_surf != SOpt) { m_af = 0; m_afFallbackOk = false; m_shootAfterAf = false; m_afRetry = 0; update(vfRect()); return; }   // 其他二级页面：结果不保留成旧锁；普通选项页要保留换档后的对焦结果
    if (m_shootAfterAf) {
        // Both terminal results share the settling interval. A shutter
        // request must not be delayed by a second AF attempt.
        m_shootAfterAf = false; m_afRetry = 0; m_afShotPending = true;
        if (ok) GLOG("AF done (shoot pending) -> capture after official 100ms delay");
        else GLOG("AF failed (shoot pending) -> capture after official 100ms delay");
        QTimer::singleShot(100, this, SLOT(afterAfCapture()));
        update(vfRect());
        return;
    }
    if (willRetryBox) {
        const QRect fv = focusViewRect();
        const int dx = qBound(0, m_afPt.x() - fv.x(), fv.width() - 1);
        const int dy = qBound(0, m_afPt.y() - fv.y(), fv.height() - 1);
        m_afRetry = 1; m_afFallback = true; m_afFallbackOk = false;
        GLOG(QString("AF point ROI failed -> retry once with focus-bracket ROI at x=%1 y=%2 ref=%3x%4").arg(dx).arg(dy).arg(fv.width()).arg(fv.height()));
        camSend(m_cam, CamEngine::CmdSetFocusBox, dx, dy, fv.width(), fv.height());
        postAfCommand(CamEngine::CmdStartAf);
        update(vfRect());
        return;
    }
    m_afRetry = 0;
    if (!ok) GLOG("AF failed -> single-shot done (official-style: no retry ladder)");
    update(vfRect());
}

