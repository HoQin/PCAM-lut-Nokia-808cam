// ---------------------------------------------------------------- touch routing
static const int kRailX = 480;
// 按压脏区包含原位置和按下位置，热区仍完全由 railHit 决定。
static QRect railButtonRect(int id)
{
    if (id == 1) return QRect(kRailX + 68, 259, 64, 66);
    if (id == 2) return QRect(kRailX + 46, 126, 108, 108);
    return QRect(kRailX + 68, 37, 64, 66);
}

static int railHit(const QPoint &p)
{
    if (p.x() < kRailX) return 0;
    QPoint q(p.x() - kRailX, p.y());
    if (QRect(68, 259, 64, 64).contains(q)) return 1;   // 素材库（下，原设置位置中点）
    if (QRect(46, 126, 108, 108).contains(q)) return 2; // 快门
    if (QRect(68, 37, 64, 64).contains(q)) return 3;    // 设置（上，原素材库位置中点）
    return 0;
}

// 左侧面板命中：六个选项行 = 10..15（按钮宽 56：84 缩短三分之一，左缘 6 不变）
static int leftHit(const QPoint &p)
{
    if (p.x() >= 6 && p.x() < 62 && p.y() >= 25 && p.y() < 335) {
        const int row = (p.y() - 25) / 54;
        if (row >= 0 && row < 6 && (p.y() - 25) % 54 < 40) return 10 + row;
    }
    return 0;
}

static int galHeaderOff(qreal z)
{
    return qBound(0, (int)((z - 1.0) * 92.0 + 0.5), 46);
}
static int galFooterOff(qreal z)   // 2026-12-23：底部路径灰栏随zoom下滑收起，0..34px（与顶栏同速，z≈1.5全收起）
{
    return qBound(0, (int)((z - 1.0) * 68.0 + 0.5), 34);
}
static int galArrowSideOff(qreal z)   // 左右箭头随放大向屏幕两侧滑出：0..90px（z≈1.5全部滑出，与上下栏同步）
{
    return qBound(0, (int)((z - 1.0) * 180.0 + 0.5), 90);
}
static QRect galViewArea(qreal z, bool tall)
{
    const int hoff = galHeaderOff(z);
    const int foff = galFooterOff(z);
    int top = qMax(0, 50 - hoff);
    if (hoff >= 46) top = 0;               // 栏完全滑出后，图片用掉上方全部空间，不留黑条
    const int bottom = (tall ? 606 : 326) + foff;         // 2026-12-23：底栏收起→图片区向下扩展给看图让路，最多到360
    return QRect(0, top, tall ? 360 : 640, bottom - top);
}
// 审计修复（用户真机）：放大看图时图片边缘必须能拖到屏幕中心（而非只到视口边缘）；仅当内容超出视口才允许平移，最大位移=内容尺寸/2。
static void galPanMax(qreal dw, qreal dh, const QRect &gva, qreal *mx, qreal *my, qreal zoom)
{
    (void)gva;
    // 原生相册式连续平移边界：1×必须居中；1.0→1.35×平移上限从0平滑放开到“边缘可拖到屏幕中心”。
    // 旧逻辑在 dw跨640 / dh跨视口高 时上限 0→内容一半，双指放大经过阈值会瞬间闪跳到锚点（左上→右下）。
    const qreal ramp = qBound((qreal)0.0, (qreal)((zoom - 1.0) / 0.35), (qreal)1.0);
    *mx = dw * ramp / 2.0;
    *my = dh * ramp / 2.0;
}

// 左缘右滑返回：鼠标/触摸两路共用（触摸列表页不再把边缘手势吞成列表滚动）
void PCamWindow::edgeBackSwipe()
{
    if (m_surf == SDev && (m_devBusy || m_devConfirmWait || m_devDiscardPending)) return;
    if (m_surf == SLut && m_lutPickSaving) return;
    if (m_surf == SGallery && m_lutPickSaving) return;
    if (m_surf == SGallery && m_lutPickGallery) { m_lutPickGallery = false; openSurface(SLut); return; }
    if (m_surf == SDev) {
        if (m_devCancel) { m_early.clear(); m_devCancel = false; m_cancelT->stop(); }
        m_devChoice = 0; confirmDev(); return;
    }
    if (m_surf != SMain) openSurface(SMain);
#ifdef Q_OS_SYMBIAN
    else { CCoeEnv *env = CCoeEnv::Static(); if (env) env->RootWin().SetOrdinalPosition(-1); }
#endif
}

enum { SetMode = 0, SetAfLight, SetComp, SetDelay, SetBoost, SetOrientation, SetHistogram, SetGrain, SetGallery, SetSaveLoc, SetAfSound, SetShutterSound, SetLang, SetLog, SetDiag, SetCount };

static bool settingsBackHit(const QPoint &pt)
{
    return QRect(0, 0, 80, 44).contains(pt);
}

// 设置第一列与 LUT 列表共用触摸采样和惯性计时器。返回区、右列不参与滚动。
static bool settingsScrollHit(const QPoint &pt)
{
    return pt.x() >= 0 && pt.x() < 140 && pt.y() >= 50 && !settingsBackHit(pt);
}

static QRect settingsScrollRect(bool tall=false)
{
    return QRect(0, 50, 140, tall ? 590 : 310);
}

static bool isSettingsNavigation(bool mainPage, bool settingsPage, bool adjustOpen, const QPoint &pt)
{
    // 主界面素材库与设置只放行新按下。旧触摸、快门和拍摄中禁止进库仍受各自保护。
    const int rail = mainPage && !adjustOpen ? railHit(pt) : 0;
    return rail == 1 || rail == 3 || (settingsPage && settingsBackHit(pt));
}

#include "upright.inc"

// 0 = outside, 1 = pick a photo, 2 = save. Never extend a write
// action into the gutter. A pending effect on a picked image is a save too.
int PCamWindow::lutHeaderAction(const QPoint &pt) const
{
    if (!QRect(520,0,120,46).contains(pt)) return 0;
    const bool save = m_lq.pending()
        ? ((!m_lq.source.isEmpty() || !m_lutPickPath.isEmpty()) && m_lq.view==LutQuick::Effect)
        : (!m_lutPickPath.isEmpty() && m_lutOn && m_lut.isValid());
    return save ? (QRect(524,6,108,34).contains(pt) ? 2 : 0) : 1;
}

void PCamWindow::mousePressEvent(QMouseEvent *e)
{
    // 2026-12-25：等待 worker/删除重试期间（“正在删除…”）忽略任何按压；以前一触就把删除静默取消，留下原片+成片且无提示。
    // 用 m_pressSwallowed 同时吞掉这次 press 对应的 release，防滑 NR/划返触发 confirmDev 跳过待完成删除。
    if (m_lutPickSaving || m_pickTouchHeld) { m_pickNeedMousePress = true; e->accept(); return; }
    if (m_surf == SDev && m_devDiscardPending) { m_pressSwallowed = true; m_drag = false; e->accept(); return; }
    const QPoint nav = e->pos();
    // Releases can arrive after a deferred delete has selected the next file.
    if (m_surf==SGallery && m_galView>=0 &&
        ((!m_galPendingDel.isEmpty() && nav.x()>=18 &&
          !QRect(0,-galHeaderOff(m_photo.navigationZoom(m_galZoom)),80,44).contains(nav)) ||
         (!m_lutPickGallery && m_photo.deleteBlocked() &&
          GalleryLayout(portrait()).action(galHeaderOff(m_photo.navigationZoom(m_galZoom))).contains(nav)))) {
        m_pickNeedMousePress=true;
        e->accept(); return;
    }
    const qint64 pressTime=QDateTime::currentMSecsSinceEpoch();
    // TouchBegin already armed this very contact. A mirrored press must
    // not overwrite its meaning after a pending preview finishes.
    if (m_panelDownUntil && !m_pickNeedTouchBegin && !m_pickNeedMousePress &&
        ((m_ui.mouse && m_ui.touch) || (pressTime<=m_panelDownUntil && pressTime>=m_panelDownUntil-120)) &&
        (m_surf==SSettings || m_surf==SLut || m_surf==SOpt)) {
        const int drift=(nav-m_press).manhattanLength();
        const bool save=m_surf==SLut && lutHeaderAction(nav)==2;
        if (save || m_pressId==52) {
            if (!save || m_pressId!=52 || drift>16) m_listTapCancelled=true;
            e->accept();return;
        }
        if (drift<=24) { e->accept();return; }
    }
    m_panelDownUntil=0;
    // A native touch and Qt's mouse stream can both report the same
    // main-page down. Keep the first verified button and press origin.
    if (m_surf==SMain && m_fg && !m_adjOpen && !m_pickNeedMousePress &&
        !m_pressSwallowed && !m_drag && m_ui.mouse && m_ui.touch &&
        !m_optTrans && !m_optTransSwallowTouch &&
        ((m_pressId>=10 && m_pressId<=15) || (m_pressId>=41 && m_pressId<=43)) &&
        (nav-m_press).manhattanLength()<=8) { e->accept(); return; }
    const int headerAction=m_surf==SLut ? lutHeaderAction(nav) : 0;
    const bool cooldown = pressTime < m_pageGuard.deadline();
    // 切页后只提前放行新按下的安全操作。保留拍摄、保存、删除、取消、单图及冲图等原有冷却。
    bool freshNav = isSettingsNavigation(m_surf == SMain, m_surf == SSettings, m_adjOpen, nav);
    if (m_optReopen && m_surf == SMain && !m_adjOpen && leftHit(nav)) freshNav = true;
    if (cooldown && !freshNav && PcamPagePolicy::canNavigate(m_clickPageReady || reopeningPhotoAt(nav),m_fg,m_pressId!=0,
        m_captureCmdPending || m_camState==CamEngine::Capturing,m_devPending,m_devFinalizing)) {
        if (m_surf == SMain) {
            freshNav = m_adjOpen || leftHit(nav) ||
                       QRect(114, 1, 200, 26).contains(nav) || QRect(326, 1, 200, 26).contains(nav) ||
                       QRect(278, 314, 84, 46).contains(nav);
        } else if (m_surf == SSettings) {
            freshNav = QRect(0, 44, 80, 6).contains(nav) || QRect(0, 50, 140, portrait() ? 590 : 310).contains(nav) ||
                       (m_setSel >= 0 && m_setSel <= SetDiag && QRect(148, 52, 200, 308).contains(nav));
        } else if (m_surf == SLut) {
            freshNav = headerAction==1 || QRect(0, 0, 80, 44).contains(nav) || QRect(5, 52, 287, portrait()?288:308).contains(nav) ||
                       // Safe, non-saving panel only. lutsTap checks the exact
                       // photo/button rectangles before committing any action.
                       QRect(295,51,345,portrait()?281:303).contains(nav);
        } else if (m_surf == SGallery) {
            freshNav = QRect(0, 0, 80, 44).contains(nav) || (m_galView < 0 && nav.y() >= 52);
            if (m_galView>=0 && !m_lutPickSaving && m_galPendingDel.isEmpty()) {
                const int off=galHeaderOff(m_photo.navigationZoom(m_galZoom));
                const GalleryLayout g(portrait());
                freshNav=freshNav || g.photoInput(nav,off,m_lutPickGallery);
            }
        } else if (m_surf == SOpt) freshNav = true;
    }
    if (m_optTrans || m_optTransSwallowTouch || (cooldown && !freshNav)) {
        GLOG(QString("INPUT guard surf=%1 transition=%2 tail=%3 cooldown=%4 x=%5 y=%6")
             .arg(int(m_surf)).arg(int(m_optTrans)).arg(int(m_optTransSwallowTouch))
             .arg(int(cooldown)).arg(nav.x()).arg(nav.y()));
        m_pressSwallowed = true; m_drag = false; e->accept(); return;
    }
    if (m_surf == SSettings) { m_lastDy=0; }
    // The mouse may already have finished when the final touch sets
    // pinchTail. Retire it only on a fresh press after both streams ended.
    if (m_surf==SGallery && m_galView>=0 && m_pickNeedMousePress &&
        !m_ui.touch && !m_galPinching) m_galPinchTail=false;
    m_pickNeedMousePress = false;
    m_pressSwallowed = false;   // 前次手势被系统打断也不丢下一次合法按下
    if (m_devConfirmAfterBg) { m_devConfirmAfterBg = false; GLOG("BG deferred confirm intent cleared by user input"); }   // 2026-12-23：P1保守：任何触摸都不自动确认
    g_rspT0 = QDateTime::currentMSecsSinceEpoch();
    m_listTapCancelled=false;
    m_press = m_last = e->pos(); m_drag = false; m_pressId = headerAction ? 50+headerAction : 0; m_touchTapHandled = false;   // 2026-12-24：防御性清触摸去重标记
    if (m_surf==SGallery && m_galView>=0)
        m_photo.armHeader(photoPressKey(nav,galHeaderOff(m_photo.navigationZoom(m_galZoom))),m_ui.touch);
    if (m_optSnap) { m_optSnap = false; m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0; }
    m_zoomSwPending = false; m_zoomSwApp = false;   // r72：新的一次按下 → 清手势判定
    m_zoomTickLogged = false; m_zoomAfKeptLogged = false;   // 同版修订：新手势的日志首记标志复位
    m_scroll0 = (m_surf == SLut) ? m_lutScroll : (m_surf == SGallery ? m_galScroll : (m_surf == SOpt ? m_optScroll : (m_surf == SSettings ? m_setScroll : m_zoomStep)));
    // A press in a moving column brakes it. Fixed controls stay live.
    if ((m_surf==SSettings && m_kinSurf==4) || (m_surf==SOpt && m_kinSurf==1)) {
        m_listTapCancelled=m_kinT->isActive() &&
            (m_surf==SSettings ? settingsScrollHit(nav) : nav.x()<220);
        m_kinT->stop(); m_kinSurf=m_kinSpeed=0;
    }
    m_lutFoldScroll0 = m_lutFoldScroll;                         // LUT 左栏按压起始偏移
    if (m_surf == SMain) {
        // 画面调节滑块：按压即跳转（与变焦滑条同款手感）；面板展开时其余区域不产生任何主界面按压
        if (m_adjOpen) {
            const int a = adjHit(e->pos());
            if (a) {
                m_pressId = a;
                m_scroll0 = a == 21 ? m_sat : (a == 22 ? m_contrast : m_bright);  // Before this drag, for FG0 rollback.
                // r18：点名称（左侧文字）→ 归零；按旋钮/滑条必须按位置开始拖动，否则整个滑块都失效（真机 20:39 日志确认）
                const bool resetTap = (e->pos().x() < 132);  // Keep the full leftmost knob (x=150 +/- 17) draggable.
                m_adjResetTap = resetTap;   // 归零后同手势抖动不再按 x 拖成极端值；按旋钮时 resetTap=false，正常拖动
                const int v = resetTap ? 0 : adjPosToStep(e->pos().x());   // 横向：按压即跳到对应档位
                if (a == 21) { if (m_sat != v) m_adjTick.start(); m_sat = v; }
                else if (a == 22) { if (m_contrast != v) m_adjTick.start(); m_contrast = v; }
                else { if (m_bright != v) m_adjTick.start(); m_bright = v; }
                update(vfRect());
                return;
            }
            m_pressId = 0;                                          // 面板空白区：只等松手关闭，绝不触发快门等主界面按钮
            return;
        }
        // Keep the same physical 4:3 swipe area in all three layouts. Buttons take precedence.
        // 点击仍是点对焦（见 mouseReleaseEvent 的 startAf）。旧的「点左侧滑条直接跳档」已移除。
        int r = railHit(e->pos());
        if (!r) r = leftHit(e->pos());
        m_pressId = r;
        // 只有快门/素材库/模式做按压重建（其余按钮立即响应，避免重绘延迟）
        if (r == 1 || r == 2 || r == 3) { m_railDirty = true; update(railButtonRect(r)); }
        if (r >= 10 && r <= 15) { m_barDirty = true; update(QRect(0, 18 + (r - 10) * 54, 76, 54)); }   // r55：按下立即画按下态（r71：恢复全量重绘，不再跳过取景层）
        if (!r) {   // r55：顶部两条 / 底部画面调节胶囊 的按下反馈
            if (e->pos().y() < 48) {
                if (QRect(114, 1, 200, 26).contains(e->pos())) { m_pressId = 41; update(QRect(114, 1, 200, 26)); }
                else if (QRect(326, 1, 200, 26).contains(e->pos())) { m_pressId = 42; update(QRect(326, 1, 200, 26)); }
            } else if (QRect(278, 314, 84, 46).contains(e->pos())) { m_pressId = 43; update(QRect(278, 314, 84, 46)); }   // 扩大调整按钮按压区（与N8一致）
        }
        // r72：什么都没命中且在 4:3 画面区 → 记成「可能是变焦滑动」，等 mouseMove 判定方向
        m_zoomSwPending = (m_pressId == 0 && QRect(80, 0, 480, 360).contains(portrait() ? m_ui.focus : e->pos()));
    }
}

void PCamWindow::mouseMoveEvent(QMouseEvent *e)
{
    if (m_pickNeedMousePress) { e->accept(); return; }
    if (m_pressSwallowed) { e->accept(); return; }
    if (m_touchScrolledList) return;   // Symbian SDK 0号触点 Touch+Mouse 双发：触摸滚动已接管，合成鼠标移动不能再按 m_scroll0 回拉
    if (m_surf == SDev && m_devDiscardPending) return;   // 2026-12-25：删除等待/重试期间忽略合成 mouse move，防 NR/手势串入
    m_last = e->pos();
    // 列表页（LUT/素材库/二级选项）用更低拖动阈值：滑动即时响应，无"慢半秒"粘滞感
    const bool listSurf = (m_surf == SLut || m_surf == SGallery || m_surf == SOpt || m_surf == SSettings);
    // A horizontal fingertip wobble is not a vertical scroll. Keep photo panning independent.
    if (listSurf && (m_last-m_press).manhattanLength()>16) m_listTapCancelled=true;
    const bool verticalList=listSurf && !(m_surf==SGallery && m_galView>=0);
    if (verticalList && !m_drag && m_press.x()<18 && m_last.x()-m_press.x()>8 &&
        m_last.x()-m_press.x()>qAbs(m_last.y()-m_press.y())) return;
    if (verticalList ? qAbs(m_last.y()-m_press.y())>5 :
                       (m_last-m_press).manhattanLength()>(listSurf?5:14)) {
        m_drag = true;
        if (m_surf == SDev) m_devLastTapT = 0;   // r102：冲洗页一拖动 → 清双击首击
    }
    if (m_surf == SLut && m_drag && m_press.y() >= 48 && m_press.x() < 292) {
        if (m_press.x() < 140) {                                    // 左栏：文件夹列独立滑动
            m_lutScrFold = true;
            m_lastDy = m_last.y() - m_press.y() - m_lutFoldScroll0 + m_lutFoldScroll;
            const int ns = qBound(0, m_lutFoldScroll0 - (m_last.y() - m_press.y()), qMax(0, (m_lutDirs.size() + 1) * 36 - (portrait()?288:308)));
            if (ns != m_lutFoldScroll) { m_lutFoldScroll = ns; update(); }   // r110：LUT 页一律整屏 update（r95 同款：Symbian raster 局部更新不稳）
        } else {                                                    // 右栏：LUT 列表独立滑动
            m_lutScrFold = false;
            m_lastDy = m_last.y() - m_press.y() - m_scroll0 + m_lutScroll;
            const int ns = qBound(0, m_scroll0 - (m_last.y() - m_press.y()), qMax(0, m_lutVis.size() * 36 - (portrait()?288:308)));
            if (ns != m_lutScroll) { m_lutScroll = ns; update(); }   // r110：整屏 update（防局部更新花屏）
        }
    } else if (m_surf == SGallery && m_drag && m_galView < 0 && m_press.y()>=46) {
        m_lastDy = m_last.y() - m_press.y() - m_scroll0 + m_galScroll;
        const int ns = qBound(0, m_scroll0 - (m_last.y() - m_press.y()), GalleryLayout(portrait()).limit(m_galFiles.size()));
        if (ns != m_galScroll) { m_galScroll = ns; m_galLastScrollMs = QDateTime::currentMSecsSinceEpoch(); update(GalleryLayout(portrait()).grid()); }
    } else if (m_surf == SOpt && m_drag) {
        m_lastDy = m_last.y() - m_press.y() - m_scroll0 + m_optScroll;
        if (m_optKind==6 && m_lastDy) m_setMouseMoveClk.start();
        const int lo = (m_optKind == 6) ? 0 : -117;
        const int ns = qBound(lo, m_scroll0 - (m_last.y() - m_press.y()), optScrollMax());
        if (ns != m_optScroll) { m_optScroll = ns; if (m_optKind != 6 && !m_optVals.isEmpty()) { int ci = (m_optScroll + 142) / 50; if (ci < 0) ci = 0; if (ci >= m_optVals.size()) ci = m_optVals.size() - 1; if (ci != m_optSel) { m_optSel = ci; m_optRowsSel = -9999; } } update((m_optKind == 6) ? QRect(0, 0, 230, 360) : QRect(0, 0, 640, 360)); }
    } else if (m_surf == SSettings && m_drag && settingsScrollHit(m_press)) {
        // 仅有合成鼠标时沿用 LUT 的位移与释放速度；触摸已接管时由上方直接返回。
        const int target = qBound(0, m_scroll0 - (m_last.y() - m_press.y()), SetCount * 46 - (portrait() ? 578 : 298));
        m_lastDy = m_setScroll - target;
        if (m_lastDy) { m_setMouseMoveClk.start(); listScroll(4, m_lastDy); }
    } else if (m_surf == SMain && m_zoomSwPending && m_pressId == 0) {
        // Run along the physical short edge. A portrait swipe starting in the back strip stays a back gesture.
        const QPoint dd = m_last - m_press;
        if (m_ui.zoomIntent(dd,18)) {
            m_zoomSwPending = false; m_zoomSwApp = true;
            m_scroll0 = m_zoomStep;
            m_pressId = 8;
            m_zoomUi = true;                                   // 一开始滑动 → 整个变焦模块显示出来
            m_zoomSendCount = 0; m_zoomAckMaxMS = 0; m_zoomTickLogged = false; m_zoomAfKeptLogged = false;   // 同版修订：本次手势遥测清零
            const int zs0 = qBound(0, m_scroll0 + m_ui.zoomDelta(m_last-m_press) * 100 / 200, 100);
            GLOG(QString("ZOOM swipe start %1%").arg(zs0));
            // The first movement is intentional. Queue it before painting.
            if (zs0!=m_zoomStep) {
                m_zoomStep=zs0;
                if (!m_zoomT->isActive()) onZoomSend();
            }
            // Showing or hiding the slider also moves the histogram.
            update(vfRect());
        }
    } else if (m_surf == SMain && m_pressId == 8) {
        const int step=qBound(0,m_scroll0+m_ui.zoomDelta(m_last-m_press)*100/200,100);
        if (step!=m_zoomStep) {
            m_zoomStep=step;
            if (!m_zoomT->isActive()) m_zoomT->start();
            update(QRect(62, 24, 96, 314));
        }
    } else if (m_surf == SMain && m_pressId >= 21 && m_pressId <= 23) {
        // Keep tracking when the pointer returns to the exact press location.
        if (m_adjResetTap) return;   // 审计修复：点名称/数值归零的这次手势内一律不拖动
        if (m_drag || (m_last - m_press).manhattanLength() > 1) {
            m_drag = true;
            const int v = adjPosToStep(m_last.x());                  // r17：101 档，直接 1:1 跟手
            bool changed = false;
            if (m_pressId == 21) { if (m_sat != v) { m_adjTick.start(); m_sat = v; changed = true; } }
            else if (m_pressId == 22) { if (m_contrast != v) { m_adjTick.start(); m_contrast = v; changed = true; } }
            else { if (m_bright != v) { m_adjTick.start(); m_bright = v; changed = true; } }
            if (changed) {                                          // r13：未变化不重绘；r74：拖动中 16ms 合并刷新一次预览（更顺）
                if (!m_adjPaintT->isActive()) { update(vfRect()); m_adjPaintT->start(); }
            }
        }
    } else if (m_surf == SDev && m_pressId == 0 && devUiReady() && !m_devCancel && devTextureAtRest()
               && m_press.x() >= 18 && m_press.x() < m_dz.view.width() && m_press.y() >= 0 && m_press.y() < m_dz.view.height()) {   // 审计修复：左缘18px留给边缘划返，NR不抢占
        // 2026-12-23 新交互：像取景框变焦一样整块4:3图片左右滑动调NR；起手横向>16px才触发；拖动中才显示滑块。
        const QPoint dd0 = m_last - m_press;
        if (qAbs(dd0.x()) >= 16 && qAbs(dd0.x()) > qAbs(dd0.y())) {
            // 审计修复：双端归零后 m_nr 仍保留调整档用于切回，但滑条必须从0位置起拖（否则滑块仍停在旧值）
            m_nrBeforeZeroSwipe = m_nr;   // 2026-12-25：若从0档视图起手，保存原调整档；滑回原点/FG0 时恢复
            m_pressId = 32; m_nrAtPress = m_devNrZeroActive ? 0 : m_nr; m_devNrZeroAtPress = m_devNrZeroActive; m_devLastTapT = 0;   // U3：记住按下前生效档位
#ifdef Q_OS_SYMBIAN
            User::ResetInactivityTime();
#endif
            const int v0 = PcamInputRoute::texture(m_nrAtPress,dd0.x());
            m_devDragNr = v0; m_nrTick.start();
            if (m_nrPulseT) m_nrPulseT->start();
            GLOG(QString("NR swipe start press=%1,%2 base=%3 v=%4").arg(m_press.x()).arg(m_press.y()).arg(m_nrAtPress).arg(m_devDragNr));
            dirtyAll();
        }
    } else if (m_surf == SDev && m_pressId == 32 && devTextureAtRest()) {
        const int dx = m_last.x() - m_press.x();
        const int v = PcamInputRoute::texture(m_nrAtPress,dx);   // 200px=满量程，与取景变焦手感一致
        if (v != m_devDragNr) { m_devDragNr = v; m_nrTick.start(); if (m_nrPulseT) m_nrPulseT->start();
            if (!m_nrPaintT->isActive()) { update(QRect(0, 146, 480, 68)); m_nrPaintT->start(); }
        }
    }
}

void PCamWindow::mouseReleaseEvent(QMouseEvent *e)
{
    const QPoint pt = e->pos();
    // Only the matching native release can finish a touch-armed Save.
    // The panel clears m_panelDownUntil before dispatching that release.
    if (m_panelDownUntil && (m_surf==SOpt ||
        (m_surf==SSettings && m_press.x()>=148))) {
        if ((pt-m_press).manhattanLength()>16) m_listTapCancelled=true;
        e->accept(); return;
    }
    if (m_surf==SLut && m_pressId==52 && m_panelDownUntil) {
        if ((pt-m_press).manhattanLength()>16 || lutHeaderAction(pt)!=2) m_listTapCancelled=true;
        e->accept(); return;
    }
    if (m_pressSwallowed) { m_pressSwallowed = false; m_pressId = 0; m_drag = false; m_touchTapHandled = true; e->accept(); return; }   // 审计修复：被冷却挡下的 press，其 release 不得用旧 m_press 走边缘/AF
    if (m_pickNeedMousePress) { e->accept(); return; }
    // A coalesced swipe can contain just the two endpoints. Route it through the same acquisition gate.
    if (m_surf==SMain && m_zoomSwPending && !m_pressId && !m_touchTapHandled &&
        !m_touchScrolledList && m_ui.zoomIntent(pt-m_press,18)) mouseMoveEvent(e);
    if (m_surf != SDev) m_pickNeedMousePress = true;   // 一个按下只分派一次，重复 release 不补点
    g_rspT0 = QDateTime::currentMSecsSinceEpoch();
    const bool wasTouchScroll = m_touchScrolledList;
    const bool wasPinchTail = m_galPinchTail; m_galPinchTail = false;
    m_touchScrolledList = false;
    const int pid = m_pressId; m_pressId = 0;
    // The synthetic mouse may lift before either native pinch contact.
    // This release belongs to zoom even if the first finger hit a button.
    if (m_surf==SGallery && m_galView>=0 && (m_galPinching || wasPinchTail)) {
        m_drag=false; m_touchTapHandled=true; e->accept(); return;
    }
    if (m_touchTapHandled) { m_touchTapHandled = false; return; }   // v1.22 r120 修订：TouchEnd 已处理这次点按 → 合成 mouseRelease 不重复
    m_zoomSwPending = false;
    if (pid >= 41 && pid <= 43) update();   // r55：松手清掉按下态（没命中动作也要恢复）
    if (pid >= 10 && pid <= 15) { m_barDirty = true; update(QRect(0, 18 + (pid - 10) * 54, 76, 54)); }   // r55：六按钮松手 → 重建未按下态（进入选项页后回主界面也是新的）
    GLOG(QString("RELEASE surf=%1 pid=%2 x=%3 y=%4 drag=%5 touchScroll=%6 dx=%7 dy=%8")
         .arg(int(m_surf)).arg(pid).arg(pt.x()).arg(pt.y()).arg(int(m_drag)).arg(int(wasTouchScroll))
         .arg(pt.x()-m_press.x()).arg(pt.y()-m_press.y()));
    if (pid == 1 || pid == 2 || pid == 3) { m_railDirty = true; update(railButtonRect(pid)); }
    if (pid == 8) {                                       // 变焦滑条松开：v38 只保留已锁 m_af==2，在飞 AF 撤销/重排
        if (m_zoomSwApp && m_surf==SMain && m_fg) {
            const int endStep=qBound(0,m_scroll0+m_ui.zoomDelta(pt-m_press)*100/200,100);
            if (endStep!=m_zoomStep) { m_zoomStep=endStep; if (!m_zoomT->isActive()) m_zoomT->start(); }
        }
        if (m_zoomT->isActive()) {                          // r66：只有还有没发出的最终值才补发一次；已发过就不再重复 setZoom（重复下发给相机 → 画面抖一下）
            m_zoomT->stop();
            onZoomSend();   // v71：若上一档在飞，这里不会塞队列；等回执只补发最新值
        }
        m_zoomTransfer.release(m_maxZoomSnap,m_zoomStep);
        GLOG(QString("ZOOM -> %1% sends=%2 maxAck=%3ms").arg(m_zoomStep).arg(m_zoomSendCount).arg(m_zoomAckMaxMS));
        if (m_zoomSwApp) { m_zoomSwApp = false; m_zoomUi = false; update(vfRect()); GLOG("ZOOM swipe end -> hide ui"); }   // r72：停止滑动 → 立刻隐藏变焦模块
        // v38：成功锁跨触摸变焦保留；在飞AF/失败重试必须由 cancelAfForZoomChange 取消。
        return;
    }
    if (pid >= 21 && pid <= 23) {                             // 画面调节滑块：松手保存 + 立即下发硬件
        // ADJ: final sample may arrive without a corresponding move event.
        if (!m_fg || m_surf!=SMain || !m_adjOpen) { m_adjPaintT->stop(); return; }
        if (!m_adjResetTap && (m_drag || qAbs(pt.x()-m_press.x())>1)) {
            const int value=adjPosToStep(pt.x());
            int &channel=pid==21 ? m_sat : (pid==22 ? m_contrast : m_bright);
            if (channel!=value) { channel=value; m_adjTick.start(); }
        }
        GLOG(QString("ADJ sat=%1 contrast=%2 bright=%3").arg(m_sat).arg(m_contrast).arg(m_bright));
        saveSettings();
        { const bool swA = lutSoftwareAdjust(); camSend(m_cam, CamEngine::CmdSetImageAdjust, swA ? 0 : m_bright * 2, swA ? 0 : m_contrast * 2, swA ? 0 : m_sat * 2); }
        m_adjPaintT->stop(); update(vfRect());   // r74：松手补一次最终刷新
        return;
    }
    // Portrait repositions the controls and maps empty finder space to (320,180).
    // Only the displacement survives that mapping. Keep the physical rail and pill hits.
    if (m_surf == SMain && portrait() && !m_adjOpen && !wasTouchScroll &&
        (pid == 0 || (pid >= 10 && pid <= 15)) && m_ui.focus.x() < 526 &&
        m_ui.start.x() >= 0 && m_ui.start.x() < 18 && pt.x() - m_press.x() > 90) {
        const QPoint d = pt - m_press;
        m_drag = false;
        if (d.x() > qAbs(d.y()) && m_fg && !m_captureCmdPending &&
            m_camState != CamEngine::Capturing && !m_devPending && !m_devFinalizing)
            edgeBackSwipe();
        return;
    }
    if (pid == 31 || pid == 32) {                           // 2026-12-23：整图横向滑动NR松手：值变了才处理；回 0 = 恢复备份不运算
        m_nrPaintT->stop(); update(QRect(0, 146, 480, 68));   // r75：松手补最终帧；滑块在水平中心线180
        // 第二指接管、后台取消或旧页尾部释放都不能提交中间值。
        if (pid == 32) {
            if (m_surf != SDev || !m_fg || !devTextureAtRest() || m_devCancel || m_devConfirmWait || m_devDiscardPending) return;
            // Only a captured stroke can apply the final coalesced sample.
            if (!pt.isNull() && pt!=m_last) m_devDragNr=PcamInputRoute::texture(m_nrAtPress,pt.x()-m_press.x());
            m_nr = m_devDragNr;
            if (m_nr != m_nrAtPress) { m_devNrZeroActive = false; m_devShowLut = true; }
        }
        GLOG(QString("NR swipe -> %1").arg(m_nr));
#ifdef Q_OS_SYMBIAN
        User::ResetInactivityTime();                            // 2026-12-23：松手启动后台重算前重置活动计时
#endif
        if (m_surf == SDev && !m_devCancel && m_nr != m_nrAtPress) {
            // Per-photo texture is never persisted. Keep the settings writer
            // out of zero-backup and full-resolution image work.
            if (m_nr == 0) nrRestore0(); else nrReprocess();
        } else if (m_surf == SDev && !m_devCancel) {
            m_devNrZeroActive = m_devNrZeroAtPress;   // U3：数值回到原位（未改档）→ 恢复按下前的0档/调整档视图
            if (m_devNrZeroAtPress) m_nr = m_nrBeforeZeroSwipe;   // 2026-12-25：从0档视图滑回原点，恢复原调整档（修复 m_nr 被永久清0、双击切不回）
            GLOG(QString("NR swipe unchanged -> restore zeroActive=%1 nr=%2").arg(m_devNrZeroActive ? 1 : 0).arg(m_nr));
            dirtyAll();   // 2026-12-23：数值未变（例如0档视图按到原旋钮位置）松手也强制重绘当前实际档位预览
        }
        return;
    }
    if (m_adjOpen) { m_adjOpen = false; startUiSlide(); dirtyAll(); return; }  // 面板空白区松手：只关闭面板，绝不触发主界面任何按钮
    if (wasTouchScroll) { m_drag = false; return; }   // 2026-12-24：触摸滚动已接管，不再走边缘划返（双重手势修复）
    // edge swipe from the left = back（放大看图时左缘起手是平移图片，不退出素材库）
    if (m_press.x() < 18 && pt.x() - m_press.x() > 90 && !(m_surf == SGallery && m_galView >= 0 && m_photo.navigationZoom(m_galZoom) > 1.01)) { edgeBackSwipe(); return; }
    // r18：用「是否真的滚动了」判断，而不是 m_drag（手指小抖动不再吞掉点按）
    const int tapDist = (pt - m_press).manhattanLength();
    if (m_surf == SLut) {
        // Buttons never depend on a different column coasting. A write
        // requires the same strict action at both ends of the gesture.
        const bool listDown=m_press.y()>=48 && m_press.x()<292;
        const bool scrolled=listDown && ((m_lutScroll!=m_scroll0)||(m_lutFoldScroll!=m_lutFoldScroll0));
        const int armed=(pid==51 || pid==52) ? pid-50 : 0;
        if (armed || lutHeaderAction(m_press) || lutHeaderAction(pt)) {
            if (armed && !m_listTapCancelled && tapDist <= 16 &&
                lutHeaderAction(m_press)==armed && lutHeaderAction(pt)==armed) lutsTap(m_press);
            else GLOG(QString("LUT header cancel down=%1 up=%2 dist=%3").arg(armed).arg(lutHeaderAction(pt)).arg(tapDist));
            m_drag=false; return;
        }
        if (scrolled && m_press.y() >= 48 && m_press.x() < 292) { m_kinSurf = 2; m_kinSpeed = qBound(-48, m_lastDy * 3 / 2, 48); if (m_kinSpeed >= 3 || m_kinSpeed <= -3) { m_kinAcc = 0; m_kinClk.start(); m_kinT->start(); } }
        else if (!scrolled && !(m_drag && listDown) && !m_listTapCancelled && tapDist <= 16) {
            // A small vertical wobble on the preview is not a list drag.
            if (!listDown) m_drag=false;
            lutsTap(m_press);   // 目录、滤镜与星标按最初命中的控件处理
        }
        m_drag = false;   // 2026-12-23：松手清拖动标志，避免缓存背景复用/停相机帧永久生效
        return;
    }
    if (m_surf == SDev) { if (!m_drag || tapDist <= 16) devTap(pt); m_drag = false; return; }
    if (m_surf == SSettings) {
        if (m_drag && settingsScrollHit(m_press)) {
            if (m_setScroll != m_scroll0 && qAbs(m_lastDy) >= 2 &&
                m_setMouseMoveClk.isValid() && m_setMouseMoveClk.elapsed() < 70) {
                m_kinSurf = 4; m_kinSpeed = qBound(-48, m_lastDy * 3 / 2, 48);
                m_kinAcc = 0; m_kinClk.start(); m_kinT->start();
            }
            m_drag = false; return;   // 到边界或拖回原位也不选中设置行
        }
        if (settingsBackHit(m_press)) {
            if (!m_listTapCancelled && tapDist <= 16) settingsTap(m_press);
        } else if (QRect(0, 44, 80, 6).contains(m_press)) {
            // 仅补返回下沿到列表裁剪线之间的空隙。按下和松开都必须在返回一侧，跨进列表不操作。
            if (m_clickPageReady && !m_listTapCancelled && tapDist <= 16 && QRect(0, 0, 80, 50).contains(pt)) openSurface(SMain);
        } else if (m_setScroll == m_scroll0 && !m_listTapCancelled && tapDist <= 16 && !settingsBackHit(pt)) {
            settingsTap(m_press);
        }
        m_drag = false; return;
    }
    if (m_surf == SGallery) {
        // Qt may release the emulated mouse first. Consume the matching native tail.
        // A mouse mirror has no finger ID. Leave native header presses
        // to their matching TouchEnd even when the mouse releases first.
        // 9..16 px still qualifies as a native tap. The mouse cannot
        // deliver it, so leave the original press for TouchEnd to check.
        if (m_galView>=0 && m_photo.nativeHeader(tapDist>8 && tapDist<=16)) { m_drag=false;return; }
        if (m_galView>=0 && !m_galPinching && !wasPinchTail &&
            GalleryLayout(portrait()).action(galHeaderOff(m_photo.navigationZoom(m_galZoom))).contains(m_press))
            m_pickNeedTouchBegin=true;
        if (m_galView>=0 && !GalleryLayout(portrait()).actionAligned(m_press,pt,galHeaderOff(m_photo.navigationZoom(m_galZoom)),
                m_lutPickGallery,m_photo.takeHeader(),m_galFiles.size()>1 && m_photo.navigationZoom(m_galZoom)<=1.01)) {
            m_drag=false; return;
        }
        const bool scrolled = (m_galScroll != m_scroll0);
        if (scrolled) { m_kinSurf = 3; m_kinSpeed = qBound(-48, m_lastDy * 3 / 2, 48); if (m_kinSpeed >= 3 || m_kinSpeed <= -3) { m_kinAcc = 0; m_kinClk.start(); m_kinT->start(); } }
        else if (m_galView<0 && m_press.y()<46) {
            if (!wasPinchTail && !m_listTapCancelled && tapDist <= 12 && QRect(0,0,80,44).contains(m_press) &&
                QRect(0,0,80,46).contains(pt)) galleryTap(m_press);
        } else if (!m_listTapCancelled && tapDist <= 8 && !wasPinchTail && (m_galView>=0 || (!m_drag && pt.y()>=46))) {
            // If the mouse dispatches first, its native twin must not
            // advance a second row or turn a single press into a double.
            if (m_galView>=0) m_pickNeedTouchBegin=true;
            galleryTap(pt);
        }
        if (scrolled) update(GalleryLayout(portrait()).grid());   // 松手补一次平滑帧
        m_drag = false;
        return;
    }
    if (m_surf == SOpt) {
        const bool scrolled = (m_optScroll != m_scroll0);
        if (scrolled) {
            if (m_optKind!=6) startOptWheelSnap();
            else if (m_setMouseMoveClk.isValid() && m_setMouseMoveClk.elapsed()<70 && qAbs(m_lastDy)>=2) {
                m_kinSurf=1; m_kinSpeed=qBound(-48,m_lastDy*3/2,48);
                m_kinAcc=0; m_kinClk.start(); m_kinT->start();
            }
        }
        else if (!m_drag && !m_listTapCancelled && tapDist <= 16) optTap(m_press);
        m_drag = false;
        return;
    }
    if (pid >= 1 && pid <= 3) {
        // 快门/素材库/设置：以「按下点」判定（手指轻微漂移也算命中——高灵敏度）
        if (pid == 1) {
            // 内置库原有保护也覆盖外部图库和最新拍摄，防拍摄/定稿中被外部程序切后台。
            if (m_devPending || m_camState == CamEngine::Capturing || m_captureCmdPending || m_devFinalizing) {
                setMsg(U("正在保存，请稍候")); update(vfRect()); return;
            }
            if (m_galleryTarget == 1) openGlxGallery();
            else if (m_galleryTarget == 2) openLatestShot();
            else openSurface(SGallery);
    }
        else if (pid == 2) shutter();
        else openSurface(SSettings);            // 设置（下，齿轮按钮）
        return;
    }
    // 左侧六个按钮：以「按下点」判定（手指释放时轻微漂移不算失手——此前按释放点判定导致点很多下无反应）
    if (pid >= 10 && pid <= 15 && (!m_drag || tapDist <= 16)) {
        openOpt(pid - 10);
        return;
    }
    // 底部画面调节胶囊：点击展开/收起
    if (pid == 43 && QRect(278, 314, 84, 46).contains(m_press) && (!m_drag || tapDist <= 24)) {
        m_adjOpen = !m_adjOpen;
        startUiSlide();
        GLOG(QString("ADJ panel %1 (press %2,%3 rel %4,%5 tap=%6)").arg(m_adjOpen ? "open" : "close").arg(m_press.x()).arg(m_press.y()).arg(pt.x()).arg(pt.y()).arg(tapDist));
        dirtyAll();
        return;
    }
    if (pid == 43) { m_drag = false; return; }   // 按在调整按钮上但未命中：吞掉，绝不落入对焦
    // 顶部两项按按下目标判定，轻微漂移不脱靶，大幅拖出也不落到对焦。
    if (pid == 41 || pid == 42) {
        if (tapDist <= 16) {
            if (pid == 41) openSurface(SLut);
            else openOpt(6);
        }
        return;
    }
    if (pt.y() < 48 || m_press.y() < 48) return;
    if (tapDist <= 16 && pt.x() < 640 && camLive()) {         // 仅点按触发对焦；小抖动仍算点按（r18）
        startAf(portrait() ? m_ui.focus : m_ui.display(pt).toPoint(), false, true);            // 点按对焦（唯一带 1x1 ROI 的路径）：所有焦段模式均支持（在所选焦段内合焦）
    }
}

// ================================================================ 触摸滚动（比鼠标合成事件更连续，列表滑动顺滑）
// 统一列表滚动（供触摸 / 鼠标 / 惯性三路使用）
bool PCamWindow::listScroll(int surf, int dy)
{
    if (surf == 4) {
        if (m_surf != SSettings) return false;
        const int ns = qBound(0, m_setScroll - dy, SetCount * 46 - (portrait() ? 578 : 298));   // 根据设置项数量保留末行下方 16px
        if (ns == m_setScroll) return false;
        m_setScroll = ns;
        update(settingsScrollRect(portrait()));
        return true;
    }
    if (surf == 1) {
        const int lo = (m_optKind == 6) ? 0 : -117;
        const int ns = qBound(lo, m_optScroll - dy, optScrollMax());
        if (ns == m_optScroll) return false;                                  // r13：到边界 → 不重绘（不空转）
        m_optScroll = ns;
        if (m_optKind != 6 && !m_optVals.isEmpty()) { int ci = (m_optScroll + 142) / 50; if (ci < 0) ci = 0; if (ci >= m_optVals.size()) ci = m_optVals.size() - 1; if (ci != m_optSel) { m_optSel = ci; m_optRowsSel = -9999; } }
        // 整条窄列全高重绘（0..360）：行会滚进标题区下方与窗口底部之外，区域必须覆盖上下边界，否则出现撕裂
        update((m_optKind == 6) ? QRect(0, 0, 230, 360) : QRect(0, 0, 640, 360));
        return true;
    } else if (surf == 2) {
        if (m_lutScrFold) {                                             // 左栏：文件夹列
            const int ns = qBound(0, m_lutFoldScroll - dy, qMax(0, (m_lutDirs.size() + 1) * 36 - (portrait()?288:308)));
            if (ns == m_lutFoldScroll) return false;
            m_lutFoldScroll = ns;
            update();   // r110：整屏 update（原 QRect(0,50,140,310) 局部）
            return true;
        } else {                                                        // 右栏：LUT 列表
            const int ns = qBound(0, m_lutScroll - dy, qMax(0, m_lutVis.size() * 36 - (portrait()?288:308)));
            if (ns == m_lutScroll) return false;
            m_lutScroll = ns;
            update();   // r110：整屏 update（原 QRect(140,50,152,310) 局部）
            return true;
        }
    } else if (surf == 3) {
        const int ns = qBound(0, m_galScroll - dy, GalleryLayout(portrait()).limit(m_galFiles.size()));
        if (ns == m_galScroll) return false;
        m_galScroll = ns;
        // A bounded continuation is protected from its release. Re-arming
        // the brake on every timer tick would swallow the next real tap.
        m_galLastScrollMs = m_gridGesture.coasting ? m_gridGesture.tailAt : QDateTime::currentMSecsSinceEpoch();
        update(GalleryLayout(portrait()).grid());
        return true;
    }
    return false;
}

// 惯性滚动（r14：时间基——按真实流逝 ms 计算位移与衰减，不再假设每次 tick 恰好 16ms）
void PCamWindow::onKin()
{
    if (m_optSnap) {
        if (!m_fg || m_surf != SOpt) { m_optSnap = false; m_kinT->stop(); return; }
        // 松手即应用，吸附只负责余下最多半档。按经过时间减速，不让延迟回调拖长动画。
        const int offset = m_optSnapFrom - m_optSnapTo;
        const int distance = qAbs(offset);
        const int duration = 48 + qMin(48, distance * 2);
        const int elapsed = (int)qBound<qint64>(0, m_kinClk.elapsed(), duration);
        const int left = duration - elapsed, div = duration * duration;
        const int rem = (distance * left * left + div / 2) / div;
        if (!rem) {
            m_optScroll = m_optSnapTo; m_optSnap = false; m_kinT->stop();
            const int ti = (m_optSnapTo + 117) / 50;
            if (ti != optAppliedIndex()) { m_optTapFromWheel = true; optTap(QPoint(320, 180)); m_optTapFromWheel = false; }   // 只有值真的变了才下发（ISO/AF 不白重启）；程序化应用不算居中单击
            else { m_optSel = ti; GLOG(QString("OPT snap finalize sel=%1 applied=%2 scroll=%3 (unchanged -> refresh only)").arg(ti).arg(optAppliedIndex()).arg(m_optScroll)); update(); }   // 值没变不再dirtyAll重建预览缓存，减少“调一个参数卡一下”
            return;
        }
        const int next = m_optSnapTo + (offset < 0 ? -rem : rem);
        if (next == m_optScroll) return;
        m_optScroll = next;
        if (!m_optVals.isEmpty()) { int ci = (m_optScroll + 142) / 50; if (ci < 0) ci = 0; if (ci >= m_optVals.size()) ci = m_optVals.size() - 1; if (ci != m_optSel) { m_optSel = ci; m_optRowsSel = -9999; } }
        update(QRect(0, 0, 640, 360));
        return;
    }
    if (!m_fg) { m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0; return; }   // r101
    if (m_kinSurf <= 0 || m_kinSpeed == 0) { m_kinT->stop(); m_kinSurf = 0; return; }
    qint64 dt = m_kinClk.isValid() ? m_kinClk.restart() : 16;
#ifdef Q_OS_SYMBIAN
    if (m_kinSurf==3 && dt>m_gridDelivery.tickMax && glogEnabled())
        m_gridDelivery.tickMax=int(qMin<qint64>(60000,dt));
#endif
    if (dt < 1) dt = 1;
    if (dt > 48) dt = 48;                                           // 卡顿时封顶，防跳屏
    const int step = (int)((qint64)m_kinSpeed * dt / 16);
    if (step != 0 && !listScroll(m_kinSurf, step)) {                // 到边界：立刻停
        m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0; update(); return;   // 停下补最后一帧（画廊恢复平滑采样）
    }
    m_kinAcc += dt;
    while (m_kinAcc >= 16) { m_kinSpeed = m_kinSpeed * 92 / 100; m_kinAcc -= 16; }   // ×0.92 / 16ms：滑行 ≈ 初速像素/16ms × 12.5
    if (m_kinSpeed > -3 && m_kinSpeed < 3) { m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0; update(); }   // 惯性结束补最后一帧
}

// 冲图手势始终在 480×360 图框里计算。拖动与捏合均从按下时的坐标算起，高清图换入不改变锚点。
static QPointF devBoundPan(const QSize &fit, const QSize &view, qreal zoom, QPointF p)
{
    const qreal mx = qMax(qreal(0), qreal((fit.width() * zoom - view.width()) * 0.5));
    const qreal my = qMax(qreal(0), qreal((fit.height() * zoom - view.height()) * 0.5));
    return QPointF(mx > 0 ? qBound(-mx, p.x(), mx) : 0, my > 0 ? qBound(-my, p.y(), my) : 0);
}

#include "devgesture_p.inc"

#include "gridinput_p.inc"

