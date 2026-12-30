// ================================================================ 2026-12-25 option-page 192ms OutCubic transition
// 保留现有界面/交互与页面最终状态，只在现有 SMain ↔ SOpt 切换外叠一层预渲染快照补间。
// Pcam keeps its centered wheel. A shared OutCubic clock moves the side keys by
// 86 px and the wheel by 96 px. Only the controls are blended, never two screens.
static QRect cropImageToOpaque(QImage &img, QVector<QRect> *parts = 0)
{
    if (parts) parts->clear();
    if (img.isNull()) return QRect();
    const int w = img.width(), h = img.height();
    const QImage::Format f = img.format();
    if (f != QImage::Format_ARGB32_Premultiplied && f != QImage::Format_ARGB32) return QRect(0, 0, w, h);
    // 复用透明边扫描。按上下文字、中央箭头、右侧直方图分区，分区外只跳过全透明像素。
    QRect bounds[6];
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = 0; y < h; ++y) {
        const QRgb *ln = (const QRgb *)img.constScanLine(y);
        const int band = (y < 144 ? 0 : (y < 216 ? 2 : 4));
        for (int block = 0; block < (parts ? 2 : 1); ++block) {
            int l = block ? 480 : 0, r = (parts && !block ? qMin(480, w) : w) - 1;
            // OR before testing alpha. Transparent RGB garbage is immaterial.
            while (r - l >= 7 && !qAlpha(ln[l] | ln[l+1] | ln[l+2] | ln[l+3] |
                                         ln[l+4] | ln[l+5] | ln[l+6] | ln[l+7])) l += 8;
            while (l <= r && !qAlpha(ln[l])) ++l;
            if (l > r) continue;
            while (r - l >= 8 && !qAlpha(ln[r] | ln[r-1] | ln[r-2] | ln[r-3] |
                                         ln[r-4] | ln[r-5] | ln[r-6] | ln[r-7])) r -= 8;
            while (r > l && !qAlpha(ln[r])) --r;
            if (parts) bounds[band + block] |= QRect(l, y, r - l + 1, 1);
            x0 = qMin(x0, l); x1 = qMax(x1, r);
            y0 = qMin(y0, y); y1 = y;
        }
    }
    if (x1 < x0) { img = QImage(); return QRect(); }
    const QRect r(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
    if (r != QRect(0, 0, w, h)) img = img.copy(r);
    if (parts) {
        int area = 0;
        for (int i = 0; i < 6; ++i) {
            if (bounds[i].isEmpty()) continue;
            parts->append(bounds[i].translated(-x0, -y0));
            area += bounds[i].width() * bounds[i].height();
        }
        if (area * 4 >= r.width() * r.height() * 3) parts->clear();   // 接近实心时一次绘制更经济
    }
    return r;
}

QImage PCamWindow::renderOptionWheelOverlay()
{
    m_vfHist.transition=m_optKind==1?m_histBins:QByteArray();
    QImage w(640, 360, QImage::Format_ARGB32_Premultiplied);
    if (w.isNull()) return w;
    w.fill(0);
    QPainter p(&w);
    // Keep EV fixed in display coordinates, outside the wheel's transparent bands.
    if (m_optKind==1) m_histBins.clear();
    drawOpt(p);
    if (m_optKind==1) m_histBins=m_vfHist.transition;
    p.end();
    m_optTransWheelRect = cropImageToOpaque(w, &m_optTransWheelParts);   // 2026-12-26：只保留实际字/箭头/直方图包围盒，减少 per-frame 透明混合面积
    return w;
}

void PCamWindow::captureOptionTransitionLayers(QImage &bg, QImage &wheel, bool captureBackground)
{
#ifndef PCAM_TARGET_N8
    // On close the wheel can be reused directly, including the last displayed EV bins.
    if (captureBackground) {
        m_useShownPreview = true;
        ensureOptBgSnapshot();
        m_useShownPreview = false;
        bg = m_optBg;
    }
#else
    bg = QImage(640, 360, QImage::Format_RGB32);
    bg.fill((uint)qRgb(0x18, 0x18, 0x18));
#endif
    // 同一次开关选项，没有改动滚轮就复用透明文字层。EV 的直方图每次取新帧。
    if (!m_openWheel.isNull() && m_openWheelKind == m_optKind &&
        m_openWheelScroll == m_optScroll && m_openWheelSel == m_optSel)
        wheel = m_openWheel;
    else wheel = renderOptionWheelOverlay();
    m_openWheel = QImage();
}

void PCamWindow::captureMainTransitionLayers(QImage &bg, QImage &bar)
{
    if (m_barDirty) buildBar();
    if (m_railDirty) buildRail();
    bar = m_bar;
    m_optTransBarRect = cropImageToOpaque(bar);   // 2026-12-26：裁掉透明边（实际仅 x6..62）
    bg = QImage(640, 360, QImage::Format_RGB32);
    if (bg.isNull()) return;
    // drawVf 首条操作已用不透明底色填满 vfRect()，不再重复写 640×360。
    QPainter p(&bg);
    m_useShownPreview = true;
    drawVf(p);
    m_useShownPreview = false;
    if (m_ui.pose==3) p.setWorldTransform(m_ui.transform(),true);
    drawOverlays(p);
    const QRect rr(44, 34, 112, 294);
    p.drawImage(rr.translated(480, 0), m_rail, rr);
}

// Both a lost frame and a change in pose must restore all of the previous ink.
static QRect optMotionRegion(const QRect &bar, const QRect &wheel)
{
    return bar.united(bar.translated(86,0)).united(wheel).united(wheel.translated(-96,0));
}

void PCamWindow::beginOptMotion()
{
    const QRect bar=m_optTransBarRect.translated(0,portrait()?m_ui.barOffset():0);
    const QRect wheel=portrait()?m_optTransWheelRect.translated(-140,140):m_optTransWheelRect;
    QRect region=optMotionRegion(bar,wheel);
    if (m_optKind==1) region|=QRect(8,6,132,76);
    m_optMotionRegion=m_ui.transform().mapRect(region).intersected(QRect(0,0,640,360));
    m_optTransFrames = 0;
    m_optDrawSum = m_optDrawMax = 0;
    m_optTransFirstMs = m_optTransLastMs = m_optTransMaxGap = 0;
    m_optTransClock.start();
    m_optTrans = true;
    m_optTransT->start();
    update();
}

void PCamWindow::startOptOpenTransition(const QImage &fromBg, const QImage &fromBar)
{
    if (fromBar.isNull()) return;
    if (m_optTrans) finishOptTransition();
    m_optTransFromBg = fromBg;
    m_optTransBar = fromBar;
    captureOptionTransitionLayers(m_optTransToBg, m_optTransWheel, true);
    if (m_optTransToBg.isNull() || m_optTransWheel.isNull()) { finishOptTransition(); return; }
    if (m_optKind != 1 && m_optTransWheel.byteCount() <= 320 * 1024) {
        m_openWheel = m_optTransWheel;   // 共享已裁剪图层，当前选项关掉即释放
        m_openWheelKind = m_optKind; m_openWheelScroll = m_optScroll; m_openWheelSel = m_optSel;
    }
    m_optTransClosing = false;
    m_optTransPrepared = false;
    beginOptMotion();
    GLOG(QString("OPTRAN open start kind=%1 dur=%2").arg(m_optKind).arg(kOptTransMs));
}

void PCamWindow::prepareOptCloseTransition()
{
    if (m_optTrans) finishOptTransition();
    captureOptionTransitionLayers(m_optTransFromBg, m_optTransWheel, false);
    captureMainTransitionLayers(m_optTransToBg, m_optTransBar);
    if (m_optTransToBg.isNull() || m_optTransWheel.isNull() || m_optTransBar.isNull()) {
        finishOptTransition(); return;
    }
    m_optTransClosing = true;
    m_optTransPrepared = true;
    GLOG(QString("OPTRAN close prepared kind=%1").arg(m_optKind));
}

void PCamWindow::startPreparedOptCloseTransition()
{
    if (!m_optTransPrepared) return;
    m_optTransPrepared = false;
    m_optTransClosing = true;
    beginOptMotion();
    GLOG(QString("OPTRAN close start dur=%1").arg(kOptTransMs));
}

void PCamWindow::finishOptTransition()
{
    if (m_optTransT) m_optTransT->stop();
    const bool wasClosing = m_optTransClosing;
    m_optTrans = false;
    m_optTransPrepared = false;
    m_optTransFromBg = QImage(); m_optTransToBg = QImage(); m_optTransWheel = QImage(); m_optTransBar = QImage();
    update();
    if (m_fg && !wasClosing && m_surf==SOpt) queueWheelWarm();
    GLOG(QString("OPTRAN abort closing=%1").arg(wasClosing ? 1 : 0));
}

void PCamWindow::onOptTransTick()
{
    if (!m_optTrans) { m_optTransT->stop(); return; }
    const qint64 el = m_optTransClock.elapsed();
    // 剩余不足一个调度周期时直接提交最终页面，避免再排一帧接近完成的全屏混合。
    if (el >= kOptTransMs - 12) {
        const bool wasClosing = m_optTransClosing;
        m_optTransT->stop();
        m_optTrans = false;
        m_optTransPrepared = false;
        m_optTransFromBg = QImage(); m_optTransToBg = QImage(); m_optTransWheel = QImage(); m_optTransBar = QImage();
        m_optReopen = wasClosing && m_surf == SMain;
        if (!wasClosing && m_surf==SOpt) queueWheelWarm();
        const int fr = m_optTransFrames;
        const qint64 gap = fr > 1 ? (m_optTransLastMs - m_optTransFirstMs) / (fr - 1) : 0;
        GLOG(QString("OPTRAN end closing=%1 elapsed=%2 frames=%3 avgGap=%4ms maxGap=%5ms first=%6ms last=%7ms drawAvg=%8ms drawMax=%9ms")
             .arg(wasClosing ? 1 : 0).arg(el).arg(fr).arg(gap).arg(m_optTransMaxGap).arg(m_optTransFirstMs).arg(m_optTransLastMs)
             .arg(fr ? m_optDrawSum / fr : 0).arg(m_optDrawMax));
        update();
        return;
    }
    if (m_optTransFrames && !m_optMotionRegion.isEmpty()) QWidget::update(m_optMotionRegion);
    else update();
}

void PCamWindow::drawOptTransition(QPainter &p)
{
    const qint64 nowMs = m_optTransClock.elapsed();
    if (!m_optTransFrames) m_optTransFirstMs = nowMs;
    if (m_optTransFrames > 0) {
        const qint64 gap = nowMs - m_optTransLastMs;
        if (gap > m_optTransMaxGap) m_optTransMaxGap = gap;
    }
    m_optTransLastMs = nowMs;
    ++m_optTransFrames;
    // 提前一个小步，首帧就能看见位移，终点和总时长保持一致。
    const qreal raw = qBound((qreal)0.0, (qreal)(nowMs + kOptLeadMs) / (kOptTransMs + kOptLeadMs), (qreal)1.0);
    const qreal u = 1.0 - raw;
    const qreal t = 1.0 - u * u * u;   // Easing.OutCubic
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setRenderHint(QPainter::SmoothPixmapTransform, false);
    p.drawImage(0,0,m_optTransToBg);
    if (m_ui.pose!=1) p.setWorldTransform(m_ui.transform(),true);
    if (m_optKind==1 && !m_vfHist.transition.isEmpty()) {
        p.save(); p.translate(10,8);
        p.setOpacity(m_optTransClosing ? (1.0-t) : t);
        drawEvHistogram(p,m_vfHist.transition);
        p.restore();
    }
    if (portrait()) p.translate(0,m_ui.barOffset());
    const qreal barOp = m_optTransClosing ? t : (1.0 - t);
    if (barOp > 0.0 && !m_optTransBar.isNull() && !m_optTransBarRect.isEmpty()) {
        const int bdx = m_optTransClosing ? qRound(86.0 * (1.0 - t)) : qRound(86.0 * t);
        p.setOpacity(barOp);
        p.drawImage(bdx + m_optTransBarRect.x(), m_optTransBarRect.y(), m_optTransBar);
    }
    if (portrait()) p.translate(m_optKind==6?16:-140,140-m_ui.barOffset());
    const qreal wheelOp = m_optTransClosing ? (1.0 - t) : t;
    if (wheelOp > 0.0 && !m_optTransWheel.isNull() && !m_optTransWheelRect.isEmpty()) {
        const int wdx = m_optTransClosing ? qRound(-96.0 * t) : qRound(-96.0 * (1.0 - t));
        // Unlike a narrow off-screen drawer the centered text is visible from the start.
        // Reach full ink early instead of dimming it over the entire movement.
        p.setOpacity(qMin(qreal(1.0),wheelOp*qreal(1.6)));
        const QPoint pos = m_optTransWheelRect.topLeft() + QPoint(wdx, 0);
        if (m_optTransWheelParts.isEmpty()) p.drawImage(pos, m_optTransWheel);
        else for (int i = 0; i < m_optTransWheelParts.size(); ++i) {
            const QRect src = m_optTransWheelParts.at(i);
            p.drawImage(pos + src.topLeft(), m_optTransWheel, src);
        }
    }
    p.restore();
    const qint64 spent = m_optTransClock.elapsed() - nowMs;
    m_optDrawSum += spent;
    m_optDrawMax = qMax(m_optDrawMax, spent);
}

void PCamWindow::optTap(const QPoint &pt)
{
    GLOG(QString("OPT tap kind=%1 %2,%3").arg(m_optKind).arg(pt.x()).arg(pt.y()));
    if (m_optKind == 6) {
        // 画质列（第三列）：点击即选，不退出页面
        { static const int qv[3] = { 80, 90, 100 };
          for (int i = 0; i < 3; i++) {
              if (QRect(222, 92 + i * 44, 88, 36).contains(pt)) {
                  m_jpegQ = qv[i];
                  camSend(m_cam, CamEngine::CmdSetJpegQuality, qv[i]);              // 画质立即作用于相机直出 JPEG（此前仅 LUT 冲洗生效）
                  saveSettings();
                  dirtyAll();
                  return;
              }
          }
        }
        // （构图选项已移入「设置」页）
        const int y0 = 92, ih = 36, gap = 8;
        int i43 = 0, i169 = 0;
        for (int i = 0; i < m_optSizes.size(); i++) {
            int col, row;
            if (i == 0) { col = 0; row = 0; }
            else if (m_optSizes[i].width() > m_optSizes[i].height() * 1.6) { col = 1; row = i169++; }
            else { col = 0; row = i43++ + 1; }
            const int yy = y0 + row * (ih + gap) - m_optScroll;
            if (yy + ih < 78 || yy > 362) continue;   // v83：与drawOpt一致，滚出视口的尺寸行不可点中
            if (QRect(col == 0 ? 18 : 120, yy, 88, ih).contains(pt)) {
                GLOG(QString("SIZE CHOICE %1x%2 -> %3x%4 (aspect %5)")
                     .arg(m_resChoice.width()).arg(m_resChoice.height())
                     .arg(m_optSizes[i].width()).arg(m_optSizes[i].height()).arg(m_aspect));
                m_resChoice = m_optSizes[i];
                m_resAuto = (i == 0);   // 选“自动”恢复自动尺寸：夜景自动5MP；其余显式档立即固定
                if (m_resChoice.isValid()) m_aspect = (m_resChoice.width() > m_resChoice.height() * 1.6) ? 1 : 0;
                saveSettings();
                // r20：不再先 closeEngines() 再等 10ms 二次 open（两次状态跳变 + 中间窗口易出岔子）；
                // 直接 openEngine() → m_cam->open(want) 内部自带 teardown，一步完成切换。
                // 换尺寸后 AF 要回到同一套干净状态：取消/清理残留，ROI 与焦点区间都由引擎重开后的同一流程重建。
                camSend(m_cam, CamEngine::CmdCancelAf);
                m_afRetargetPending = false; m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false;
                m_afPt = QPoint(); m_afHasPoint = false; m_shootAfterAf = false; m_resizeTries = 0; m_resizeGaveUp = false;
                if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }
                camSend(m_cam, CamEngine::CmdResetFocusPoint);
                if (m_camState == CamEngine::Ready) { m_openPending = true; QTimer::singleShot(10, this, SLOT(openEngineDeferred())); }   // v82
                openSurface(SMain);
                QTimer::singleShot(400, this, SLOT(afRelock()));   // 同尺寸重选不会触发 Ready，也要重新 AF
                return;
            }
        }
        openSurface(SMain);                                     // 点击空白处关闭
        return;
    }
    const QPoint hitPt = pt;
    // 2026-12-25：默认重置热区从两侧小三角改为“两个三角箭头中间”的选中项中心行。单击当前选中项 → 回默认0档。
    // 注意：滚轮吸附/惯性收尾会程序化调用 optTap(QPoint(320,180)) 应用中心项，必须用 m_optTapFromWheel 放过，
    //       否则滑动一下就会把刚选中的值又重置成默认。
    bool centerReset = false;
    // 2026-12-25：滚轮吸附/惯性动画进行时不算“单击选中项”，避免动画中途触摸被误判回默认。
    if (hitPt.y() >= 146 && hitPt.y() < 214 && !m_optTapFromWheel && !m_optSnap && !(m_kinSurf == 1 && m_kinT && m_kinT->isActive()) && m_optSel >= 0 && m_optSel < m_optVals.size()) {
        const qreal au = (m_optScroll + 117) / 50.0;
        const qreal at = qAbs((qreal)m_optSel - au);
        if (at <= 0.05) {   // 选中项已停在中心线（静止/吸附完成）；滑动拖动中不触发
            const QString av = m_optLabels.value(m_optSel);
            const int afs = optWheelFontPx(0, optLabelIsNumeric(av));
            const QFontMetrics afm(fntForText(afs, true, av));
            int lx = 320, rx = 320;
            const bool evSignedA = (m_optKind == 1 && (av.startsWith(QLatin1Char('+')) || av.startsWith(QLatin1Char('-'))));
            if (evSignedA) {
                const QRect nb = afm.tightBoundingRect(av.mid(1)), sb = afm.tightBoundingRect(av.left(1));
                lx = qRound(320 - nb.width() / 2.0 - 2 - sb.width()); rx = qRound(320 + nb.width() / 2.0);
            } else {
                const int aw = afm.tightBoundingRect(av).width(); lx = 320 - aw / 2; rx = 320 + aw / 2;
            }
            const int gap = 26;   // 与绘制箭头时距文字墨迹的间距一致
            const QRect middle(lx - gap, 146, (rx + gap) - (lx - gap), 68);   // 两箭头之间整块中心行（y=146..214）
            if (middle.contains(hitPt)) centerReset = true;
        }
    }
    // 2026-12-25：两侧小三角的“回默认”保留，且热区比原来(±7/±8)再向外扩4px → ±11/±12。
    bool arrowReset = false;
    if (hitPt.y() >= 158 && hitPt.y() < 202 && !m_optTapFromWheel && m_optSel >= 0 && m_optSel < m_optVals.size()) {
        const qreal au = (m_optScroll + 117) / 50.0;
        const qreal at = qAbs((qreal)m_optSel - au);
        if (at <= 3.45) {
            const QString av = m_optLabels.value(m_optSel);
            const int afs = optWheelFontPx(at, optLabelIsNumeric(av));
            const QFontMetrics afm(fntForText(afs, true, av));
            int lx = 320, rx = 320;
            const bool evSignedA = (m_optKind == 1 && (av.startsWith(QLatin1Char('+')) || av.startsWith(QLatin1Char('-'))));
            if (evSignedA) {
                const QRect nb = afm.tightBoundingRect(av.mid(1)), sb = afm.tightBoundingRect(av.left(1));
                lx = qRound(320 - nb.width() / 2.0 - 2 - sb.width()); rx = qRound(320 + nb.width() / 2.0);
            } else {
                const int aw = afm.tightBoundingRect(av).width(); lx = 320 - aw / 2; rx = 320 + aw / 2;
            }
            const int ah = 20, gap = 26;
            const int awL = 35 * ah / 60, awR = 35 * ah / 60;
            const int ay = 180 - ah / 2;
            QRect arR(rx + gap, ay, awL, ah), arL(lx - gap - awR, ay, awR, ah);   // 与绘制同样按实际墨迹边界等距
            arR.adjust(-11, -12, 11, 12); arL.adjust(-11, -12, 11, 12);   // 2026-12-25：原±7/±8 基础上每边再扩4px
            if (arR.contains(hitPt) || arL.contains(hitPt)) arrowReset = true;
        }
    }
    int bestI = -1; qreal bestD = 1000000.0;
    // startOptWheelSnap already chose the exact centered slot. This path
    // cannot be entered by a real finger. All application/AF logic stays shared.
    const int aligned = m_optScroll + 117;
    if (m_optTapFromWheel && hitPt == QPoint(320, 180) && aligned >= 0 &&
        aligned % 50 == 0 && aligned / 50 < m_optVals.size()) {
        bestI = aligned / 50;
    } else if (!arrowReset && !centerReset) {
        const qreal ou = (m_optScroll + 117) / 50.0;
        for (int i = 0; i < m_optVals.size(); i++) {
            const qreal od = (qreal)i - ou, ot = qAbs(od);
            if (ot > 3.45 || ot >= bestD) continue;
            const int cy = 180 + (od < 0 ? -optWheelOffsetY(ot) : optWheelOffsetY(ot));
            const QString val = m_optLabels.value(i);
            const int fs = optWheelFontPx(ot, optLabelIsNumeric(val));
            const QRect bb = QFontMetrics(fntForText(fs, true, val)).tightBoundingRect(val);
            const QRect hr(320 - bb.width() / 2 - 28, cy - bb.height() / 2 - 3, bb.width() + 56, bb.height() + 6);   // 与绘制同映射/同字号，EV符号挂左/大字号均易点中
            if (hr.contains(hitPt) && ot < bestD) { bestD = ot; bestI = i; }   // 墨迹框重叠时取离中线最近
        }
    }
    if (arrowReset) {
        bestI = m_optVals.indexOf(0);         // 点击任意一侧小三角 → 回到默认0档（两侧功能保留）
        if (bestI >= 0) { m_optScroll = bestI * 50 - 117; GLOG(QString("OPT arrow reset -> %1 (%2)").arg(bestI).arg(m_optLabels.value(bestI))); }
    } else if (centerReset) {
        bestI = m_optVals.indexOf(0);         // 单击选中项中心位置 → 回到默认0档（仍走下面统一的应用/保存流程）
        if (bestI >= 0) { m_optScroll = bestI * 50 - 117; GLOG(QString("OPT center reset -> %1 (%2)").arg(bestI).arg(m_optLabels.value(bestI))); }
    }
    if (bestI >= 0) {
        const int i = bestI;
        {
            const int v = m_optVals[i];
            if (i == optAppliedIndex()) {       // 已经是当前值：不重复下发，只确保它居中
                m_optSel = i; m_optScroll = i * 50 - 117; update(); return;   // 不再dirtyAll强制重建实时背景
            }
            bool kickVf = false, kickFocus = false;                     // ISO restart / AF after focus-mode change
            switch (m_optKind) {
            case 0: m_flash = v; camSend(m_cam, CamEngine::CmdSetFlash, v); break;
            case 1: m_ev = v; camSend(m_cam, CamEngine::CmdSetEv, v); break;                   // 曝光：软件增益实时预览
            case 2: m_wb = v; camSend(m_cam, CamEngine::CmdSetWb, v); break;                   // 白平衡：软件增益实时预览
            case 3: m_iso = v; camSend(m_cam, CamEngine::CmdSetIso, v); m_isoSimActive = true; m_isoClock.start(); break;  // ISO：软件瞬时预览；不再每次换档 pause VF 600ms（真机每次换ISO卡一下的根因）
            case 4: m_nd = v; if (m_camState == CamEngine::Ready) { static const int nm[3] = { 0x01, 0x02, 0x20 }; camSend(m_cam, CamEngine::CmdNdSet, nm[v]); } break;
            case 5: {
                m_focus = v;
                if (m_focus == 0x20 || m_focus == 0x40) { m_afHasPoint = false; camSend(m_cam, CamEngine::CmdResetFocusPoint); }
                camSend(m_cam, CamEngine::CmdSetFocusRange, v);                                    // 焦段偏置：特写=近距优先，超焦/无穷远=远距优先
                camSend(m_cam, CamEngine::CmdCancelAf);
                m_af = 0;
                kickFocus = true;                                           // 不等待：本次选择内立即发起 Single AF
                break;
            }
            }
            // 选择后【不退出】页面：参数已实时下发引擎，背景实时预览立即显示效果
            m_optSel = i; m_optScroll = i * 50 - 117;
            // The camera command has already been sent. Coalesce only persistence.
            scheduleSaveSettings();
            if (kickVf && m_camState == CamEngine::Ready) {
                camSend(m_cam, CamEngine::CmdSetVfPaused, true);                                   // 停取景器
                QTimer::singleShot(600, this, SLOT(resumeVf()));             // 600ms 后重启：AE 重新测光，ISO 效果立即呈现
            }
            dirtyAll();
            if (kickFocus) { GLOG("OPT focus range -> AF immediately (no 400ms wait)"); afRelock(); }
            return;
        }
    }
    openSurface(SMain);                                         // 点击非文字空白处退出（恢复旧行为）
}

// ================================================================ 设置页（v1.2-beta：两栏式，逻辑参考 LUT 库）
// 左列：设置项（第一列拉长）；第二列：当前项的选项/开关；最右：当前项说明
static const char *kSetNames[SetCount] = { "拍照模式", "辅助对焦", "构图", "延时拍照", "屏幕常亮", "屏幕方向", "取景区直方图", "噪点开关", "图库入口", "存图位置", "对焦提示音", "快门声", "语言", "运行日志", "导出诊断日志" };
static const char *kSetDesc[SetCount] = {
    "切换拍摄模式。\n拍照：标准自动曝光。\n夜景：夜景曝光程序，暗处更亮，自动联动辅助对焦灯与 5MP 超采样。",
    "辅助对焦灯开关。\n打开：夜景模式下每次对焦都亮灯辅助合焦；拍照模式下仅触摸对焦瞬间亮灯。\n关闭：对焦灯始终不亮。",
    "取景画面上的构图参考线：\n无 / 井字 / 螺旋 / 黄金 / 十字。",
    "延时拍照：按下快门后倒计时 3 / 5 / 9 秒再拍。\n等待期间自动对好焦；再按一次快门可取消。",
    "屏幕常亮：打开后每秒重置一次活动计时，防止自动熄屏变暗。\n屏幕亮度由系统管控（本应用没有权限调高，保持原亮度）；只在应用前台生效，关闭/切后台即停止。",
    "自动方向随手机转动。锁定后界面保持所选方向，拍摄方向仍由传感器判断。",
    "打开后在取景区左上方显示亮度分布。关闭后仅在曝光补偿页显示。",
    "打开后，正档锐化并加颗粒。\n关闭后，正档只锐化。\n零档和负档不变。",
    "素材库按钮的入口：\n内置素材库 / 系统多媒体资料 / 最新拍摄（用系统多媒体资料打开最新一张照片）。",
    "照片的保存位置：自动判断 → 优先储存卡；也可固定手机内存或储存卡。",
    "对焦成功后的提示音：关闭 / 低 / 中 / 高。",
    "拍照时的官方快门声开关。\n打开：每次按下快门后播放系统 capture.wav。\n关闭：拍照不播放快门声；对焦提示音不受影响。",
    "界面语言：中文 / English。\n切换后立即生效，设置会记住。",
    "运行日志开关。\n启用：照旧记录运行日志，便于排查问题。\n关闭：全局停止日志记录（所有线程都不再写，导出也不可用）；已有日志文件保留，下次启动仍保持关闭。",
    "导出诊断日志：把运行日志与当前状态快照保存到 E:/Pcam/diag/ 目录。\n需先打开「运行日志」。"
};
static const int kSetY0 = 54, kSetIH = 38, kSetGap = 8;   // 末行下方预留 16px

