// ================================================================ hardware keys
// 实体键路由：Symbian 扫描码经 QKeyEvent::nativeScanCode 送达（此前版本无此路由，实体键全部失灵）
void PCamWindow::keyPressEvent(QKeyEvent *e)
{
    if (m_optTrans) { e->accept(); return; }   // 2026-12-26：转场期间忽略实体键，防半按/快门在动画中切入
    if (e->isAutoRepeat()) return;   // r101：Qt S60 的 autorepeat 是 KeyRelease+KeyPress 成对 → 长按会反复 cancelAf/startAf；忽略 repeat
    const int sc = e->nativeScanCode();
    GLOG(QString("KEY press sc=0x%1 key=0x%2 repeat=%3").arg(sc, 0, 16).arg((uint)e->key(), 0, 16).arg(e->isAutoRepeat() ? 1 : 0));   // r101：验证用日志（真机 A/B）
    if (sc) { hwKey(sc, true); return; }
#ifndef PCAM_TARGET_N8
    // 兜底：若窗口服务把呼叫键映射成 Qt::Key_Yes/Key_Call 但没带 nativeScanCode，也走同一个对焦入口
    if (e->key() == Qt::Key_Yes) { hwKey(0xc4, true); return; }
    if (e->key() == Qt::Key_Call) { hwKey(0xa1, true); return; }
#endif
    QWidget::keyPressEvent(e);
}

void PCamWindow::keyReleaseEvent(QKeyEvent *e)
{
    if (m_optTrans) { e->accept(); return; }   // 2026-12-26：与 keyPress 成对吞掉，避免释放串到下一完整按键
    if (e->isAutoRepeat()) return;   // r101
    const int sc = e->nativeScanCode();
    if (sc) GLOG(QString("KEY release sc=0x%1 key=0x%2 repeat=%3").arg(sc, 0, 16).arg((uint)e->key(), 0, 16).arg(e->isAutoRepeat() ? 1 : 0));   // r101：验证用日志
    if (sc) { hwKey(sc, false); return; }
    QWidget::keyReleaseEvent(e);
}

void PCamWindow::hwKey(int scan, bool down)
{
    GLOG(QString("HWKEY %1 scan=0x%2").arg(down ? "down" : "up").arg(scan, 0, 16));   // r101：验证用日志
    // v83/v89：半按相机键的释放事件必须在页面/调整面板过滤之前复位 m_halfDown，否则按住半键时切页面/打开调整面板，
    // 释放事件被早退吞掉，m_halfDown 永久粘住，回主界面后触摸拍照会跳过拍后AF复位。
    // 注意：正常主界面的 m_afterShotHalf 语义必须保留，只在早退拦截(非Main/非Dev或调整面板开)时才一并清掉，不能提前清。
    const bool keyBlocked = !m_fg || (m_surf != SMain && m_surf != SDev) || m_adjOpen;
    if (scan == EStdKeyApplication1E && !down) { m_halfDown = false; if (keyBlocked) m_afterShotHalf = false; }
    // 二级页面不响应拍摄相关实体键（快门/对焦只在主界面生效）；画面调节面板展开时实体键一律隔离
    // 音量键：本应用不使用（无任何反应）
    if (keyBlocked) return;
#ifndef PCAM_TARGET_N8
    // A fresh focus key supersedes an automatic retake, including its AF
    // settling interval. Keep manual shots and posted exposures intact.
    if (down && m_surf==SMain && m_recovery.active() &&
        (scan==EStdKeyApplication1E || scan==0xc4 || scan==0xa1))
        cancelPendingRetry();
    if (scan == 0xc4 || scan == 0xa1) {              // 808 下方左侧绿色拨号/呼叫键（实际 EStdKeyYes=0xc4；0xa1 兼容旧固件）：对焦当前框，不拍照
        if (!down) return;
        if (m_surf != SMain || !camLive()) return;
        if (m_devBusy || m_devPending || m_devConfirmWait || m_openPending || m_captureCmdPending) return;
        if (m_af == 1) { GLOG("HWKEY dial -> AF already in progress (ignore)"); return; }
        const QPoint afp = m_afPt.isNull() ? vfRect().center() : m_afPt;
        GLOG(QString("HWKEY dial -> focus current box %1,%2 (af was %3, sc=0x%4)").arg(afp.x()).arg(afp.y()).arg(m_af).arg(scan, 0, 16));
        m_afterShotHalf = false; m_halfDown = false;
        startAf(afp, false, false);
        return;
    }
#endif
    if (scan == 0xb4) {                               // v18：0xb4=系统导航键(返回/切后台)。绝不能拍照；只吞掉不动作
        GLOG("HWKEY 0xb4 ignored (system navigation key)");
        return;
    }
    if (scan == 0xe2) {                               // v25：用户明确：对焦/相机键的第一段已老化，轻触就直接拍照（不再只对焦）
        if (!down) return;
        if (!camLive() || m_surf != SMain) return;
        m_halfDown = false; m_afterShotHalf = false;
        GLOG(QString("HWKEY 0xe2 -> shutter (light-press capture, af was %1)").arg(m_af));
        shutter();                                    // 未对焦→对焦后拍；对焦中→等锁后拍；已锁/失败→直接拍
        return;
    }
    if (scan == EStdKeyApplication1E) {             // camera key, half press: focus
        m_halfDown = down;
        // A second half press or its release during the 100 ms settling
        // interval cannot replace or cancel the already accepted exposure.
        if (m_afShotPending) { m_afterShotHalf = false; return; }
        if (down && camLive() && m_surf == SMain) {
            m_afterShotHalf = false;   // 新半按手势开始（此前拍到状态已由 onCaptured 设置；若在 up 时已处理则此处清零无害）
            // v4：半按也只对已选点；已锁定(2)不重跑，正在对焦(1)不打断（否则会把好锁改成中心）
            if (m_af == 0 || m_af == 3) {
                startAf(m_afPt.isNull() ? vfRect().center() : m_afPt);
                if (m_af==1) m_recovery.focusOwner=PcamCaptureRecovery::HalfKey;
            }
        } else if (!down && !m_shootAfterAf && m_camState == CamEngine::Ready) {
            const bool held=m_af==1 && m_recovery.focusOwner==PcamCaptureRecovery::HalfKey;
            // A full press started the timer. Keep this scan alive through
            // release so zero is the exposure time, not the start of a new AF.
            if (held && m_count>0) m_recovery.focusOwner=PcamCaptureRecovery::Countdown;
            else if (held || (m_afterShotHalf && (m_af==2 || m_af==3))) {
                if (!m_afRetargetPending) camSend(m_cam, CamEngine::CmdCancelAf);
                if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
                m_afRetargetT->stop();
                m_af = 0; m_afRetry = 0; m_afFallback = m_afFallbackOk = false;
                m_afRetargetPending = m_afRearmPending = false;
                if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }
                update(vfRect());
                if (m_surf == SMain) m_relockT->start();
            }
            m_afterShotHalf = false;
        }
    } else if (scan == EStdKeyDevice7) {            // full press
        if (down) shutter();
    }
}

