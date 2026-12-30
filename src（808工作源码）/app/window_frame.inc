void PCamWindow::paintEvent(QPaintEvent *ev)
{
    PcamFrameState::Pass pass(m_frames);
    if (!pass.active()) { update(); return; }
    PcamResources::PaintSample<GosClock> sample;
    const unsigned revision=m_pages.revision();
    const int layout=PcamFrameState::key(int(m_surf),m_surf==SMain && m_adjOpen,
                                        m_surf==SDev && m_devCancel,m_optTrans,m_ui.pose);
    const int photo = m_surf == SGallery ? m_galView : -1;
    if (requireWholePage(layout, photo, ev->region() == QRegion(rect()),
                         m_frames.layout, m_frames.photo, m_frames.repair)) {
        GLOG(QString("PAINT resync layout=%1->%2 photo=%3->%4 rects=%5")
             .arg(m_frames.layout).arg(layout).arg(m_frames.photo).arg(photo).arg(ev->region().rectCount()));
        update(); return;
    }
    QPainter p(this);
    if (!p.isActive()) return;
    p.setClipRegion(ev->region());
    if (m_optTrans) {
        if (m_optTransFrames && !m_optMotionRegion.isEmpty() &&
            !QRegion(m_optMotionRegion).subtracted(ev->region()).isEmpty()) {
            QWidget::update(); return;
        }
        const qint64 rsp = g_rspT0;
        g_rspT0 = 0;
        const qint64 entered = rsp ? QDateTime::currentMSecsSinceEpoch() : 0;
        drawOptTransition(p);
        if (rsp) {
            const qint64 done = QDateTime::currentMSecsSinceEpoch();
            GLOG(QString("RSP tran frame %1ms after input (closing=%2) painted=%3ms draw=%4ms")
                 .arg(entered - rsp).arg(m_optTransClosing ? 1 : 0).arg(done - rsp).arg(done - entered));
        }
        return;
    }
    if (m_surf==SDev && glogEnabled() && (m_devFade || m_devBusy || m_devConfirmWait ||
        m_dz.active || m_dz.zoom>1.01) && ev->region() != QRegion(rect())) {
        const QRect picture=m_ui.transform().mapRect(portrait()?QRect(0,0,360,480):QRect(0,0,480,360));
        const QRect dirty=ev->region().boundingRect();
        if (dirty.intersects(picture) && !QRegion(picture).subtracted(ev->region()).isEmpty()) {
            static qint64 lastPartial=0;
            const qint64 now=QDateTime::currentMSecsSinceEpoch();
            if (now<lastPartial || now-lastPartial>=1500) {
                lastPartial=now;
                GLOG(QString("DEV partial pose=%1 rect=%2,%3 %4x%5 fade=%6 busy=%7 zoom=%8")
                     .arg(m_ui.pose).arg(dirty.x()).arg(dirty.y()).arg(dirty.width()).arg(dirty.height())
                     .arg(int(m_devFade)).arg(int(m_devBusy)).arg(int(m_dz.zoom*100)));
            }
        }
    }
    if (m_surf == SLut && ev->region() != QRegion(rect())) {
        const QRect br = ev->region().boundingRect();
        GLOG(QString("PAINTLUT partial rects=%1 bbox=%2,%3 %4x%5").arg(ev->region().rectCount()).arg(br.x()).arg(br.y()).arg(br.width()).arg(br.height()));
    }
    // r95：删除 r41 的「转圈块快刷」通道 —— Symbian Qt4.7.4 raster 对 33ms 高频小块 AA 更新不稳（偶发细碎花屏在转圈框附近）；
    //      Always compose the full page. The stable waiting view can reuse its opaque backing.
    const bool sliding = drawUiSlide(p);
    const bool firstCancel=!sliding && m_surf==SDev && m_devCancel && m_cancelSec==0 && m_fg;
    const qint64 devEnter=m_surf==SDev && g_rspT0 ? QDateTime::currentMSecsSinceEpoch() : 0;
#ifdef Q_OS_SYMBIAN
    // Count both portrait and landscape. Do not count cached transitions.
    const bool measure=!sliding && m_surf==SGallery && m_galView<0 && glogEnabled();
    GosClock gridDraw;
    if (measure) gridDraw.start();
#endif
    if (devEnter || firstCancel) m_waitFrame.panelAt=0;
    if (sliding) { /* cached static page, already painted */ }
    else if (m_surf==SDev && drawDevWaitFrame(p)) { /* complete frame plus live indicator */ }
    else if (m_ui.pose!=1) {
        const QRect dirty=ev->region().boundingRect();
        m_useShownPreview=m_surf==SMain && !m_adjOpen && !m_ui.travel &&
            (dirty.width()<=112 || dirty.height()<=80);
        drawPortrait(p);
        m_useShownPreview=false;
    }
    else if (m_surf == SLut) drawLuts(p);
    else if (m_surf == SDev) drawDev(p);
    else if (m_surf == SGallery) drawGallery(p);
    else if (m_surf == SSettings) drawSettings(p);
    else if (m_surf == SOpt) {
        // 用户要求：实时当前尺寸画面+当前调节效果；但每个触摸事件都重算整屏预览会卡。
        // 背景缓存/直方图统一由 ensureOptBgSnapshot 构建；paint 与 192ms 转场共用同一份。
        ensureOptBgSnapshot();
        if (m_optBg.isNull()) { p.fillRect(vfRect(), QColor(0x18, 0x18, 0x18)); drawLiveFrame(p, false, true); }
        else p.drawImage(0, 0, m_optBg);
        p.save(); p.translate(m_ui.shift(36),0); drawOpt(p); p.restore();
    }

    else {
        if (m_adjOpen) { drawAdjPanel(p); }            // 画面调节面板：只显示实时背景 + 三条横向滑块
        else {
            if (ev->region().intersects(vfRect())) {
                // r71：必须每次都 drawVf 打底——r58 曾跳过它只叠按钮层，半透明边/变焦滑条等在同一位置二次叠加 → 一按就全闪
                const QRect dirty = ev->region().boundingRect();
                // 按钮的小块刷新使用屏幕正在显示的取景底图。新相机帧总是整屏请求。
                m_useShownPreview = dirty.width() <= 112 && dirty.height() <= 112;
                if (dirty.right() < 80 && camLive() && m_frameSnap.size() == QSize(640, 480))
                    p.fillRect(dirty, kInk);  // 4:3 左侧 80 像素完全在画面外，仍需不透明打底
                else drawVf(p);
                m_useShownPreview = false;
                drawOverlays(p);
            }
            const QRect barArea(0, 16, 80, 330);
            const QRect barAt=barArea.translated(-m_ui.shift(48),0);
            if (ev->region().intersects(barAt)) {
                if (m_barDirty) buildBar();
                p.drawImage(barAt, m_bar, barArea);
            }
            const QRect railArea(44, 34, 112, 294);
            const QRect railAt=railArea.translated(480,0);
            if (ev->region().intersects(railAt)) {
                if (m_railDirty) buildRail();
                p.drawImage(railAt, m_rail, railArea);
            }
        }
    }
#ifdef Q_OS_SYMBIAN
    if (measure && m_galView<0) {
        ++m_gridDelivery.frames;
        m_gridDelivery.paintMax=qMax(m_gridDelivery.paintMax,int(gridDraw.elapsed()));
    }
#endif
    if (revision!=m_pages.revision()) { update(); return; }
    if (firstCancel) {
        if (ev->region()!=QRegion(rect())) { update(); return; }
        m_cancelSec=5;
        m_cancelT->start();
    }
    if (devEnter) {
        const qint64 done=QDateTime::currentMSecsSinceEpoch();
        if (firstCancel || done-g_rspT0>=120)
            GLOG(QString("DEV feedback modal=%1 first=%2 queue=%3 draw=%4 final=%5 panel=%6 cached=%7 atlas=%8")
                 .arg(int(m_devCancel)).arg(int(firstCancel)).arg(devEnter-g_rspT0)
                 .arg(done-devEnter).arg(int(m_devFinalizing))
                 .arg(m_devCancel && m_waitFrame.panelAt>0 ? done-m_waitFrame.panelAt : -1)
                 .arg(int(!m_waitFrame.image.isNull())).arg(int(!m_cancelPanel.isNull())));
    }
    if (m_slide.page>=0 && m_slide.frames==1) {
        m_slide.prep=int(m_slide.clock.elapsed());
        m_slide.clock.start();
    }
    if (!sliding && m_ui.pose==1 && (m_surf == SSettings || m_surf == SOpt || (m_surf == SMain && m_adjOpen)))
        drawGalleryToast(p, m_msg);
    // A pending grid snapshot is not a safe tap target.
    if (!m_clickPageReady) m_pages.acknowledge(revision,ev->region()==QRegion(rect()),
        PcamPagePolicy::canArm(m_fg,m_surf==SGallery,m_galScanPending,sliding && m_slide.scan));
    if (!m_firstPaintLogged && startClock) {
        m_firstPaintLogged = true;
        GLOG(QString("STARTUP first paint at %1 ms").arg(startClock->elapsed()));
    }
    if (g_rspT0) {   // r55：输入(按下/松手) → 这一帧画完 = 用户看到的响应延迟
        GLOG(QString("RSP paint %1ms after input (surf=%2)").arg(QDateTime::currentMSecsSinceEpoch() - g_rspT0).arg((int)m_surf));
        g_rspT0 = 0;
    }
}

// Rotated pages use a display-space painter. Live camera frames and cached
// backgrounds are already in glass coordinates, even when held upside down.
void PCamWindow::drawPortrait(QPainter &p)
{
    if (m_surf == SMain && !m_adjOpen) {
        drawVf(p);
        p.save();
        if (!portrait()) p.setWorldTransform(m_ui.transform(),true);
        drawOverlays(p);
        if (m_barDirty) buildBar();
        if (m_railDirty) buildRail();
        const QRect bar(0,16,80,330), rail(44,34,112,294);
        if (portrait()) {
            // The portrait rail stays on the physical shutter edge.
            p.save(); p.setWorldTransform(m_ui.transform(),true);
            p.drawImage(bar.translated(-m_ui.shift(48),m_ui.barOffset()),m_bar,bar);
            p.restore();
        } else p.drawImage(bar.translated(-m_ui.shift(48),0),m_bar,bar);
        p.drawImage(rail.translated(480,0),m_rail,rail);
        p.restore();
        return;
    }
    if (m_surf==SOpt) {
#ifdef PCAM_TARGET_N8
        p.fillRect(rect(),QColor(24,24,24));
#else
        ensureOptBgSnapshot();
        if (m_optBg.isNull()) { p.fillRect(rect(),QColor(24,24,24)); drawLiveFrame(p,false,true); }
        else p.drawImage(0,0,m_optBg);
#endif
    } else if (m_surf==SMain && m_adjOpen) drawAdjPanel(p);
    p.save(); p.setWorldTransform(m_ui.transform(),true);
    if (m_surf==SLut) drawLuts(p);
    else if (m_surf==SDev) drawDev(p);
    else if (m_surf==SGallery) drawGallery(p);
    else if (m_surf==SSettings) drawSettings(p);
    else if (m_surf==SOpt) {
        p.save(); if (portrait()) p.translate(m_optKind==6 ? 16 : -140,140);
        p.translate(m_ui.shift(36),0); drawOpt(p); p.restore();
    }
    if (m_surf==SSettings || m_surf==SOpt || (m_surf==SMain && m_adjOpen)) {
        if (portrait()) p.translate(-140,140);
        drawGalleryToast(p,m_msg);
    }
    p.restore();
}

void PCamWindow::drawVf(QPainter &p)
{
    if (m_surf==SMain && m_ui.travel && !m_slide.image.isNull()) {
        p.drawImage(0,0,m_slide.image); return;
    }
    const QRect vf = vfRect();
    // An opaque 1:1 camera blit covers its own destination. Clear the
    // uncovered rails AFTER the blit so even the first frame is complete.
    const bool clearEdges = p.opacity()==qreal(1) && p.worldTransform().isIdentity() &&
        p.compositionMode()==QPainter::CompositionMode_SourceOver &&
        !m_frameSnap.hasAlphaChannel() && !m_frameSnap.isNull();
    if (!clearEdges) p.fillRect(vf,kInk);
    // A cache hit during rotation is not a measurement of the cost of processing a new frame.
    const bool measure=!m_useShownPreview && !m_ui.travel && m_scaledFrame!=m_framesSnap;
    GosClock liveClock;
    if (measure) liveClock.start();
    const QRect t = drawLiveFrame(p);
    if (clearEdges && t!=vf) {
        if (t.isEmpty()) p.fillRect(vf,kInk);
        else {
            if (t.left()>vf.left()) p.fillRect(vf.left(),vf.top(),t.left()-vf.left(),vf.height(),kInk);
            if (t.right()<vf.right()) p.fillRect(t.right()+1,vf.top(),vf.right()-t.right(),vf.height(),kInk);
            if (t.top()>vf.top()) p.fillRect(t.left(),vf.top(),t.width(),t.top()-vf.top(),kInk);
            if (t.bottom()<vf.bottom()) p.fillRect(t.left(),t.bottom()+1,t.width(),vf.bottom()-t.bottom(),kInk);
        }
    }
    if (measure && !t.isNull()) m_slide.liveCost=int(liveClock.elapsed());
    if (m_ui.pose==3) { p.save(); p.setWorldTransform(m_ui.transform(),true); }
    if (t.isNull()) {
        // r118：用户给的 相机.svg 图标（已栅格化为 :/camera_state.png）+ 状态文字
        //       图标在文字上方隔 2 个字符；整组在界面内上下左右等边居中（四周环绕居中）
        static QImage camIc;
        if (camIc.isNull()) camIc = QImage(QString::fromLatin1(":/camera_state.png"));
        const QFontMetrics fm16(fnt(16, true));
        const int iw = 64, ihh = iw * 118 / 128, gap = fm16.height(), th = fm16.height();   // r119：图标与文字间距从 2 字高减为 1 字高
        const int top = (vf.height() - (ihh + gap + th)) / 2;
        if (!camIc.isNull()) {
            p.save();
            p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            p.drawImage(QRect(vf.left() + (vf.width() - iw) / 2, vf.top() + top, iw, ihh), camIc);
            p.restore();
        }
        QString s = m_camState == CamEngine::Failed ? m_lastErrorSnap : U("正在启动传感器…");
        txt(p, QRect(vf.left(), vf.top() + top + ihh + gap, vf.width(), th), Qt::AlignCenter, s, 16, true, kCream);
        if (m_ui.pose==3) p.restore();
        return;
    }
    drawCompOverlay(p, t);
    if (m_ui.pose==3) p.restore();
    if (m_vfHist.enabled) drawViewHistogram(p,false);
}

// 实时取景帧绘制链（取景/画面调节面板共用）：预缩放→EV/WB→ISO→画面调节→贴图；返回预览显示区（无帧返回空）
// 取景按设置决定是否套 LUT；同一帧上的按钮、缩放条、对焦框重绘可复用上次像素。
// cover=true：铺满全屏（源帧中央裁出 16:9，如曝光补偿页背景）
// 2026-12-24：取景单遍处理链——把 EV/WB增益 + ISO 增益 + 对比度/亮度/饱和度 合并在一次逐像素循环，保持与原顺序/整数公式一致
static void applyPreviewGains(QImage &img, int ev, int wb, int g16, QImage *reuse = 0)
{
    if (img.isNull()) return;
    const bool hasGain0 = (ev != 0 || wb != 0);
    const bool hasIso = (g16 != 65536);
    if (!hasGain0 && !hasIso) {
        // 调整界面无增益的共享帧仍需独立工作区，沿用上一帧的独占缓冲。
        if (reuse && !img.isDetached() && reuse->isDetached() && img.format()==QImage::Format_RGB32 &&
            reuse->format()==img.format() && reuse->size()==img.size() &&
            img.bytesPerLine()==img.width()*4 && reuse->bytesPerLine()==img.bytesPerLine()) {
            uchar *ptr=reuse->bits();
            if (ptr) { memcpy(ptr,img.constBits(),img.byteCount()); img=*reuse; *reuse=QImage(); }
        }
        return;
    }
    const QImage::Format f = img.format();
    if (f != QImage::Format_RGB32 && f != QImage::Format_ARGB32 && f != QImage::Format_ARGB32_Premultiplied)
        img = img.convertToFormat(QImage::Format_RGB32);
    int gr = 65536, gg = 65536, gb = 65536;
    if (hasGain0) previewGainRGB(ev, wb, gr, gg, gb);
    const int gi = hasIso ? qMax(1024, g16) : 65536;
    // 保留 EV/WB 后先截断、再做 ISO 的两级定点运算，不能先合并乘数。
    unsigned char red[256], green[256], blue[256];
    for (int v = 0; v < 256; ++v) {
        red[v] = (unsigned char)qMin(255, (qMin(255, (v * gr) >> 16) * gi) >> 16);
        green[v] = (unsigned char)qMin(255, (qMin(255, (v * gg) >> 16) * gi) >> 16);
        blue[v] = (unsigned char)qMin(255, (qMin(255, (v * gb) >> 16) * gi) >> 16);
    }
    // 缩放图通常由取景器共享，直接写派生图，避免先分离复制整帧再覆盖。
    const bool shared = !img.isDetached();
    QImage out;
    if (shared) {
        // 命中尺寸的独占缓存直接覆写。转场持有或与输入共享的缓冲绝不复用。
        if (reuse) {
            if (reuse->isDetached() && reuse->size()==img.size() && reuse->format()==img.format()) out=*reuse;
            *reuse=QImage();
        }
        if (out.isNull()) out = QImage(img.size(), img.format());
        if (out.isNull()) { img = QImage(); return; }
    }
    const int width = img.width();
    for (int y = 0; y < img.height(); y++) {
        QRgb *dst = (QRgb *)(shared ? out.scanLine(y) : img.scanLine(y));
        if (!dst) { img = QImage(); return; }
        const QRgb *src = shared ? (const QRgb *)img.constScanLine(y) : dst;
        for (int x = 0; x < width; ++x) {
            const QRgb c = src[x];
            dst[x] = qRgb(red[qRed(c)], green[qGreen(c)], blue[qBlue(c)]);
        }
    }
    if (shared) img = out;
}

// 2026-12-25：同帧（含同一帧上的对焦框/缩放条等UI重绘）直接复用上次实时LUT结果，避免重复套色；
// 新帧/增益/调节/LUT改变/目标尺寸改变都会换键重算。m_lutLiveKey 在相机重启清帧时一并清空。
QString PCamWindow::lutLiveKeyFor(bool cover, const QSize &target, int g16) const
{
    // contain 以实际参与运算的缩放图为键。转场快照不能借用下一帧的编号污染实时 LUT。
    const bool scaled = !cover && m_scaledFrame >= 0 && m_vfDisp.size() == target && !m_vfDisp.isNull();
    return QString("L%1|%2|%3|%4|%5|%6|%7|%8|%9|%10|%11|%12|%13")
        .arg((cover ? 1 : 0) | (lutSoftwareAdjust() ? 2 : 0)).arg(scaled ? m_scaledFrame : m_framesSnap)
        .arg(scaled ? m_vfDisp.cacheKey() : m_frameSnap.cacheKey())
        .arg(m_ev).arg(m_wb).arg(g16)
        .arg(m_sat).arg(m_contrast).arg(m_bright)
        .arg(m_lutPath).arg(QString::number((qulonglong)(quintptr)m_lut.dataKey()))
        .arg(target.width()).arg(target.height());
}

QRect PCamWindow::drawLiveFrame(QPainter &p, bool cover, bool skipLut, bool forceLut)
{
    const QRect vf = vfRect();
    const QImage &img = m_frameSnap;
    if (!camLive() || img.isNull()) return QRect();   // r114：撤回 r112 的“Opening 定格上一帧”（用户要原来的显示方式）
    // ISO 模拟增益：选择后 2.5 秒内淡出（硬件取景器重启后接管）；已移除拖影帧平均（移动时产生"拖影感"）
    const int isoEl = m_isoSimActive ? (int)m_isoClock.elapsed() : 999999;
    const int fade = qBound(0, 1000 - isoEl * 2 / 5, 1000);       // 2500ms 内 1000→0
    const int g16 = (m_isoSimActive && m_iso > 0 && isoEl < 2500)
                    ? 65536 + (isoGain16(m_iso) - 65536) * fade / 1000 : 65536;
    const bool adjOn = (m_sat != 0 || m_contrast != 0 || m_bright != 0);   // 画面调节（档位 −50..+50）
    const bool swAdjOn = lutSoftwareAdjust();   // LUT开：画面调节在LUT后软件应用；LUT关：由硬件调节，预览不再二次软件叠加
    if (cover) {
        // 铺满：源帧中央裁出 16:9 后处理（增益/调节链）
        const int ch = qMin(img.height(), img.width() * vf.height() / vf.width());
        const int cy = (img.height() - ch) / 2;
        QString lk;
        const bool useLut = !skipLut && (m_lutPreview || forceLut) && m_lutOn && m_lut.isValid();
        // 只缓存有实际增益/软件调节的派生帧。skipLut 用于生成滚轮快照，不替换主缓存。
        const bool plain = !useLut && !skipLut && (m_ev || m_wb || g16 != 65536 || (swAdjOn && adjOn));
        if (useLut || plain) {
            // 2026-12-25 回退：808 实时预览恢复全分辨率 LUT（用户实测降半分辨率纯负优化、并未更流畅）；
            // 同帧缓存保留：同一帧上的 UI 重绘直接复用 m_lutPrevBuf，不再重复套 LUT。
            const QSize lkTarget(img.width(), ch);
            const QSize lkBuf = lkTarget;
            lk = lutLiveKeyFor(true, lkTarget, g16);
            if (plain) lk[0] = QLatin1Char('P');
            if (m_lutLiveKey == lk && m_lutPrevBuf.size() == lkBuf) {
                if (m_vfHist.enabled && !skipLut) sampleViewHistogram(m_lutPrevBuf,cover);
                p.drawImage(vf, m_lutPrevBuf);
                return vf;
            }
        }
        // 只借用无需增益的 RGB32。直接画图或只读 LUT 时可借用裁剪行，原地调节仍用独立图。
        const bool directFrame = img.format() == QImage::Format_RGB32 && ch > 0
            && !m_ev && !m_wb && g16 == 65536 && (useLut || !swAdjOn || !adjOn);
        const bool gain = m_ev || m_wb || g16 != 65536;
        const bool borrowGain = gain && ch>0 && img.format()==QImage::Format_RGB32;
        if (!directFrame && !skipLut) {
            if (!borrowGain) m_lutPrevBuf = QImage();
            m_lutLiveKey.clear();
        }
        QImage disp, held;
        if (directFrame && ch < img.height() && !useLut && (!m_vfHist.enabled || skipLut) && !p.testRenderHint(QPainter::SmoothPixmapTransform)) {
            p.drawImage(vf,img,QRect(0,cy,img.width(),ch));
            return vf;
        }
        if (borrowGain || (directFrame && ch < img.height() && useLut)) {
            // 只在此调用内借取源像素。held 保证共享，增益总写入独立输出。
            held = QImage(img.constScanLine(cy), img.width(), ch, img.bytesPerLine(), QImage::Format_RGB32);
            disp = held;
        }
        else disp = directFrame && ch == img.height() ? img : img.copy(QRect(0, cy, img.width(), ch)).convertToFormat(QImage::Format_RGB32);
        if (disp.isNull()) return QRect();   // RGB16 帧统一转 RGB32：防 LUT 预览花屏
        // 成片顺序：EV/WB/ISO/画面调节由 ISP 先烘焙进原片 → 再套 LUT。实时预览也必须同序，否则非线性运算不交换，预览≠成片。
        applyPreviewGains(disp, m_ev, m_wb, g16, borrowGain && !skipLut ? &m_lutPrevBuf : 0);   // EV/WB/ISO增益先于LUT；画面调节统一放LUT后
        if (disp.isNull()) return QRect();
        if (useLut) {
            if (directFrame) {
                // 只复用当前独占的结果图，避免覆盖转场持有的旧帧。
                if (!m_lutPrevBuf.isDetached()) m_lutPrevBuf = QImage();
                m_lut.applyInto(disp, m_lutPrevBuf);
            } else {
                m_lutPrevBuf = disp;
                disp = QImage();   // 裁剪图所有权交给缓存，原地 LUT 时不再因共享复制整幅图。
                if (m_lutPrevBuf.format() != QImage::Format_RGB32 && m_lutPrevBuf.format() != QImage::Format_ARGB32)
                    m_lutPrevBuf = m_lutPrevBuf.convertToFormat(QImage::Format_RGB32);
                m_lut.applyInto(m_lutPrevBuf, m_lutPrevBuf);
            }
            m_lutLiveKey = lk;
            if (swAdjOn) applyImageAdjustOnly(m_lutPrevBuf, m_sat, m_contrast, m_bright);
            if (m_vfHist.enabled && !skipLut) sampleViewHistogram(m_lutPrevBuf,cover);
            p.drawImage(vf, m_lutPrevBuf);
            return vf;
        }
        if (swAdjOn) applyImageAdjustOnly(disp, m_sat, m_contrast, m_bright);
        if (plain && !disp.isNull()) { m_lutPrevBuf = disp; m_lutLiveKey = lk; }
        if (m_vfHist.enabled && !skipLut) sampleViewHistogram(disp,cover);
        p.drawImage(vf, disp);
        return vf;
    }
    // contain：4:3 上下顶满、左右居中留黑边；16:9 满屏。源帧 640×480 超采样，无马赛克
    const QImage &src0 = img;
    int w = vf.width(), h = w * src0.height() / qMax(1, src0.width());
    if (h > vf.height()) { h = vf.height(); w = h * src0.width() / qMax(1, src0.height()); }
    QRect t(vf.left() + (vf.width() - w) / 2, vf.top() + (vf.height() - h) / 2, w, h);
    // 绘制时用最新帧预缩放（低延迟 + 未绘制帧不浪费 CPU）
    if (!m_useShownPreview || m_scaledFrame < 0 || m_vfDisp.isNull() || m_vfDisp.size() != t.size())
        prescaleVf();
    const QImage &src = (!m_vfDisp.isNull() && m_vfDisp.size() == t.size()) ? m_vfDisp : src0;
    // The four combinations of preview gains and grading share one cache
    // lookup and one display path. A plain frame never overwrites a LUT hit.
    const bool adjust=swAdjOn && adjOn;
    const bool derived=m_ev || m_wb || g16!=65536 || adjust;
    const bool grade=!skipLut && (m_lutPreview || forceLut) && m_lutOn && m_lut.isValid();
    const bool cache=!skipLut && (grade || (derived && src.size()==t.size()));
    QString key;
    if (cache) {
        key=lutLiveKeyFor(false,t.size(),g16);
        if (!grade) key[0]=QLatin1Char('P');
    }
    QImage result;
    if (cache && key==m_lutLiveKey && m_lutPrevBuf.size()==t.size()) {
        result=m_lutPrevBuf;
    } else if (grade || derived) {
        if (!skipLut) m_lutLiveKey.clear();
        if (derived) {
            result=src;
            applyPreviewGains(result,m_ev,m_wb,g16,skipLut ? 0 : &m_lutPrevBuf);
            if (result.isNull()) return QRect();
            if (grade) {
                m_lutPrevBuf=QImage();
                m_lut.applyInto(result,result);
            }
        } else {
            m_lut.applyInto(src,m_lutPrevBuf);
            result=m_lutPrevBuf;
        }
        if (adjust) applyImageAdjustOnly(result,m_sat,m_contrast,m_bright);
        if (result.isNull()) return QRect();
        if (cache) { m_lutPrevBuf=result; m_lutLiveKey=key; }
    } else result=src;
    if (m_vfHist.enabled && !skipLut) sampleViewHistogram(result,cover);
    if (result.size()==t.size()) p.drawImage(t.topLeft(),result);
    else p.drawImage(t,result);
    return t;
}

