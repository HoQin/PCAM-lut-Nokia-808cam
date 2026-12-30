// The first movement posts immediately. Throttle only the following drag steps.
void PCamWindow::onZoomSend()
{
    if (!m_fg || m_camState!=CamEngine::Ready || m_openPending) return; // Ready replays the desired step.
    const int raw=m_maxZoomSnap*m_zoomStep/100;
    const int ticket=m_zoomTransfer.request(raw);
    if (!ticket) return;
    m_zoomSendMS = QDateTime::currentMSecsSinceEpoch(); ++m_zoomSendCount;
    bool posted=false;
    camSend(m_cam, CamEngine::CmdSetZoom, raw, ticket, 0, 0, QString(), &posted);
    if (!posted) { m_zoomTransfer.rejected(ticket); return; }
    // 同版修订（变焦卡顿）：GLOG每条flush且持全局锁；不能每个25ms节拍都写三条日志。
    // 本手势首次发送记一次，其余节拍不打日志；松手时汇总发送次数/最大回执耗时（见mouseReleaseEvent）。
    if (!m_zoomTickLogged) { m_zoomTickLogged = true; GLOG(QString("ZOOM send first %1% raw=%2").arg(m_zoomStep).arg(raw)); }
    cancelAfForZoomChange();   // v38：成功锁保留；在飞AF撤销/重排（官方只在实体变焦键 cancelFocus）
}

// v71：相机线程处理完一档变焦后回来；若拖动期间目标又变了，立刻补发最新值（不是补发所有中间值）。
void PCamWindow::onZoomApplied(int requested, int applied, int status, int ticket)
{
    // Negative tickets are passive settings replay, never a drag receipt.
    if (ticket<0 && m_zoomT && m_zoomT->isActive()) return;
    const PcamZoomTransfer::Result result=m_zoomTransfer.complete(
        ticket,requested,applied,status,m_maxZoomSnap,m_zoomStep,
        m_camState==CamEngine::Ready,m_fg,m_zoomSwApp);
    if (result==PcamZoomTransfer::Stale || ticket<0) return;
    const qint64 dt=QDateTime::currentMSecsSinceEpoch()-m_zoomSendMS;
    if (dt>m_zoomAckMaxMS) m_zoomAckMaxMS=dt;
    if (result==PcamZoomTransfer::SendLatest && !m_zoomT->isActive()) m_zoomT->start();
    if (result==PcamZoomTransfer::Settled && m_zoomT->isActive()) m_zoomT->stop();
}

// v38 稳定性修正：v34 的“完全 no-op”太宽。
// - m_af==2 的成功锁继续跨触摸变焦保留（用户实测：变焦后按快门不应重新对焦）；
// - 但 m_af==1 的在飞 AF 在变焦后必须作废：cancelAf() 令 attemptId 递增，旧 ROI 的结果
//   不能在变焦后写成 m_af=2/3（否则旧结果被认成新构图已锁，按快门会拍失焦图）。
// - 失败重试等待(N8)同样撤销；无拍摄承诺的 pending 抢占目标直接丢弃，有承诺的等变焦停后重对。
void PCamWindow::cancelAfForZoomChange()
{
    if (m_afRetargetPending) {
        if (!m_zoomSwApp) return; // Last queued step of a released gesture must not erase a newer tap.
        if (m_shootAfterAf) return;   // 待拍：afRetargetStart 会等 zoom 停后按最后意图重新AF
        m_afRetargetPending = false;
        m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false;
        m_afPt = QPoint(); m_afHasPoint = false;
        if (m_relockT) m_relockT->start();
        GLOG("AF retarget wait cancelled: zoom changed");
        update(vfRect());
        return;
    }
    if (m_af == 2) {
        if (!m_zoomAfKeptLogged) { m_zoomAfKeptLogged = true; GLOG("AF locked kept across zoom"); }
        return;
    }
    if (m_af == 3) {
        // A failed point (including a pending range retry on N8) is not a lock.
        // Its red frame must not survive the next composition or bypass shutter AF.
        camSend(m_cam, CamEngine::CmdCancelAf);
        if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
        if (m_afLightTmp) { m_afLightTmp=false; camSend(m_cam,CamEngine::CmdSetAfLight,afLightDesired()); }
        m_af=0; m_afRetry=0; m_afFallback=m_afFallbackOk=false;
        m_afHasPoint=false; m_afPt=QPoint(); m_afTapMs=0;
        if (!m_afShotPending && !m_shootAfterAf && m_relockT) m_relockT->start();
        GLOG("AF failed cleared on zoom; re-meter after settle");
        update(vfRect()); return;
    }
    if (m_af != 1) return;
    const bool keepShot = m_shootAfterAf;
    GLOG(QString("AF cancelled: zoom changed during focus; keepShot=%1").arg(keepShot ? 1 : 0));
    camSend(m_cam, CamEngine::CmdCancelAf);
    m_afDrainUntil=QDateTime::currentMSecsSinceEpoch()+300;
    if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
    if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }
    m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false;
    if (keepShot) {
        m_af = 1; m_afRetargetPending = true;   // v75
        GLOG("AF zoom retarget scheduled after zoom (shootAfter kept)");
        m_afRetargetT->start(300);
        update(vfRect());
        return;
    }
    m_afRetargetPending = false;
    m_afPt = QPoint(); m_afHasPoint = false;
    if (m_relockT) m_relockT->start();
    update(vfRect());
}

// r74：画面调节滑块拖动中 → 最多 25ms 刷一次预览（同变焦节流；滑块位置本身在 move 里立即跟着变）
void PCamWindow::onAdjPaintTick()
{
    if (m_surf == SMain) update(vfRect());
}

// r75：冲洗页「质感调节」滑块拖动中 → 25ms 合并刷新滑块区（值 m_nr 每次 move 照旧立即改）
void PCamWindow::onNrPaintTick()
{
    if (m_surf == SDev) update(QRect(0, 146, 480, 68));
}

