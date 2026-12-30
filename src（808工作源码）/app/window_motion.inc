// ================================================================ animation
// 冲洗进度圈和负片渐显分别调度，渐显进度按单调时间计算。
void PCamWindow::onAnim(){
    if (!m_fg || m_surf != SDev) { m_anim->stop(); return; }   // r101：后台不跑动画
    const qint64 fel = m_devFade && m_devFadeStart.isValid() ? m_devFadeStart.elapsed() : m_devFadeDur;
    const int cadence=(m_devFade && fel<m_devFadeDur)?16:33;
    if (m_anim->interval()!=cadence) m_anim->setInterval(cadence);
    if (m_devFade && fel < m_devFadeDur) {
        // Stage changes, taps, rotation and the final frame still invalidate the whole page.
        // update(QRect) maps the entire photo and its overlays to the current glass orientation.
        const bool pictureOnly = fel >= 33 && m_devShowLut && devButtonsReady() &&
            !m_devCancel && !m_restore0AfterFinal && !m_restore0Pending && !m_pressId &&
            !m_dz.active && m_dz.zoom == qreal(1) && !m_ui.travel && m_slide.page < 0 &&
            !m_devGraded.isNull() && m_msg.isEmpty() && m_devOut.isEmpty();
        update(pictureOnly ? QRect(0,0,480,360) : vfRect());
        return;
    }
    if (m_devFade) {                                                      // r92：渐显到点 → 清标志 + 强制最终成片整屏帧
        const qint64 avgGap = g_devFadeFrames > 1 ? (g_devFadePrevMs - m_devFadeS) / (g_devFadeFrames - 1) : 0;
        GLOG(QString("DEV fade end dur=%1ms elapsed=%2ms frames=%3 avgGap=%4ms maxGap=%5ms").arg(m_devFadeDur).arg(fel).arg(g_devFadeFrames).arg(avgGap).arg(g_devFadeMaxGap));
        m_devFade = false;                                                //      （以前直接 stop → 可能定格在最后的半混合帧）
        update(vfRect());
        return;                                                           // 下一 tick 再进转圈分支
    }
    if (m_devBusy || m_devConfirmWait) {
        // r104：r95 起转圈动画 = 33ms 一次整屏 drawDev（808 单核上一次 20–40ms ≈ 吃满主线程）→ 后台 worker 的 img.save 被拖慢 10 倍
        //       （1114 日志：JOB FINAL img.save 36399ms ok=1，commit 132ms；历史上 16–42s 的慢保存全部发生在 busy/confirmWait 动画运行期间）
        //       → 节流到 250ms 一帧（转圈角度按墙钟算，照样在转），把 CPU 让给 worker。
        static qint64 s_lastBusyUpd = 0;
        const qint64 nowB = QDateTime::currentMSecsSinceEpoch();
        if (nowB < s_lastBusyUpd || nowB - s_lastBusyUpd >= 250) { s_lastBusyUpd = nowB; update(vfRect()); }
        return;
    }
    m_anim->stop();
}


// 2026-12-25：原生 808 EV 页直方图移植（Histogram.qml：128×72 = 128×64 的 1px 竖线 + 底部 6px 黑→白标尺）。
// EV 页左上显示。取景区可独立开启，避开按钮和变焦条。
// 数据：取当前展示的预览帧（已含 EV/WB/ISO 软件增益），Rec.601 亮度 256 档按相邻两档并成 128 根。
static QByteArray lumHistogram128(const QImage &img, const QRect &area, int rows=120)
{
    QByteArray out(128, 0);
    if (img.isNull()) return out;
    const QRect a = area.intersected(img.rect());
    if (a.isEmpty()) return out;
    int h[256] = {0};
    const int step = qMax(1, qMin(a.width(), a.height()) / rows);   // 约120行采样，808上开销很小
    for (int y = a.top() + step / 2; y <= a.bottom(); y += step) {
        const QRgb *line = img.format() == QImage::Format_RGB32 ? (const QRgb *)img.constScanLine(y) : 0;
        for (int x = a.left() + step / 2; x <= a.right(); x += step) {
            const QRgb c = line ? line[x] : img.pixel(x, y);
            const int v = (qRed(c) * 77 + qGreen(c) * 150 + qBlue(c) * 29) >> 8;
            ++h[v & 255];
        }
    }
    int bins[128] = {0};
    int mx = 0;
    for (int i = 0; i < 128; i++) { bins[i] = h[i * 2] + h[i * 2 + 1]; if (bins[i] > mx) mx = bins[i]; }
    if (mx <= 0) return out;
    for (int i = 0; i < 128; i++) {
        int len = bins[i] * 64 / mx;
        if (bins[i] > 0 && len < 1) len = 1;
        out[i] = (char)qBound(0, len, 64);
    }
    return out;
}

static void drawEvHistogram(QPainter &p, const QByteArray &bins)
{
    if (bins.size() != 128) return;
    const int hx=0, hy=0;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(Qt::NoPen);
    p.fillRect(QRect(0,0,128,72), QColor(0,0,0,72));
    const QColor bar(246, 246, 246, 230);
    for (int i = 0; i < 128; i++) {
        const int len = qBound(0, (int)(unsigned char)bins.at(i), 64);
        if (len > 0) p.fillRect(QRect(hx + i, hy + 64 - len, 1, len), bar);
    }
    QLinearGradient g(hx, 0, hx + 128, 0);
    g.setColorAt(0.0, QColor(0, 0, 0));
    g.setColorAt(1.0, QColor(255, 255, 255));
    p.fillRect(QRect(hx, hy + 66, 128, 6), g);
    p.restore();
}

void PCamWindow::sampleViewHistogram(const QImage &img, bool cover)
{
    if (!cover && m_useShownPreview && m_scaledFrame!=m_framesSnap) return; // Never mark the next frame sampled.
    if (img.isNull()) { m_vfHist.clear(); return; }
    if (!m_vfHist.plot.isNull() && m_vfHist.cover==cover) {
#ifdef PCAM_TARGET_N8
        const int interval=125;
#else
        const int interval=80;
#endif
        if (m_vfHist.frame==m_framesSnap || m_vfHist.age.elapsed()<interval) return;
    }
    if (m_vfHist.plot.isNull()) {
        m_vfHist.plot=QImage(128,72,QImage::Format_ARGB32_Premultiplied);
        if (m_vfHist.plot.isNull()) return;
    }
    m_vfHist.frame=m_framesSnap; m_vfHist.cover=cover; m_vfHist.age.start();
    m_vfHist.plot.fill(0);
    QPainter graph(&m_vfHist.plot);
    drawEvHistogram(graph,lumHistogram128(img,img.rect(),60));
}

void PCamWindow::drawViewHistogram(QPainter &p, bool cover)
{
    if (!m_vfHist.enabled || m_vfHist.plot.isNull() || cover!=m_vfHist.cover) return;
    p.save();
    if (m_ui.pose!=1) p.setWorldTransform(m_ui.transform(),true);
    const int x=cover || portrait()?(!cover && m_zoomUi && m_ui.pose==6?70:10):(m_zoomUi?164:80);
    const int y=cover?8:(portrait()?(m_ui.pose==8?120:(m_zoomUi?142:41)):35);
    p.drawImage(QPoint(x,y),m_vfHist.plot);
    p.restore();
}


// ================================================================ drawing
// 迟到的旧页局部刷新不能成为新页首帧。整页请求只补一次，窗口受遮挡时仍能继续绘制。
static bool requireWholePage(int layout, int photo, bool whole, int &lastLayout, int &lastPhoto, bool &queued)
{
    if (!whole && lastLayout >= 0 && !queued && (layout != lastLayout || photo != lastPhoto)) {
        queued = true;
        return true;
    }
    lastLayout = layout; lastPhoto = photo; queued = false;
    return false;
}

void PCamWindow::resetUiFonts()
{
    if (g_uiTall==portrait()) return;
    g_uiTall=portrait();
    m_setLeftCache=QImage(); m_setLeftSel=-1;
    // LUT rows are laid out once in unrotated 134x32 / 144x36 bitmaps. Keep them:
    // list, language, pin and selection changes retain their own invalidation paths.
    // Keep independent landscape and portrait glyphs. buildBar and drawOverlays still check all values.
    qSwap(m_otherPills,m_topPills); qSwap(m_otherTopSig,m_topSig);
    qSwap(m_otherBar,m_barIdle); qSwap(m_otherBarKey,m_barIdleKey);
#ifdef PCAM_TARGET_N8
    qSwap(m_otherBarBox,m_idleBarBox);
#endif
    m_optRows.clear(); m_wheelGold=QImage(); m_wheelGoldLabel.clear();
    for (int i=0;i<8;++i) m_wheelSprites[i].white=QImage();
}

// No timed movement over the startup placeholder. It must always show complete controls.
bool PCamWindow::slideCanMove() const
{
    return m_surf!=SMain || (camLive() && !m_openPending && !m_frameSnap.isNull());
}

bool PCamWindow::slideStatic() const
{
    return m_surf==SMain && (m_slide.hold || m_scaledFrame==m_framesSnap) &&
           !m_adjOpen && !m_pressId && !m_zoomUi && !m_count &&
           m_msg.isEmpty() && !m_barDirty && !m_railDirty && m_af==m_slide.focusState &&
           m_afHasPoint==m_slide.hasFocus && (!m_afHasPoint || m_slide.focus==m_afPt);
}

void PCamWindow::startUiSlide()
{
    if (!slideCanMove()) { stopUiSlide(); m_ui.travel=0; m_ui.slideOffset=QPoint(); return; }
    if (!m_fg || !m_firstPaintLogged || m_optTrans) return;
    m_ui.slideOffset=QPoint();
    m_slideTimer.stop(); m_slide.pending=false;
    m_slide.page=int(m_surf);
    m_slide.frames=0;
    m_slide.panel=m_adjOpen;
    m_slide.prep=m_slide.backdrop=m_slide.gap=m_slide.last=0;
    m_slide.hold=m_slide.baked=false;
    m_slide.image=QImage();
    m_ui.travel=144;
}

void PCamWindow::stopUiSlide()
{
    if (m_slide.page<0) return;
    m_slideTimer.stop(); m_slide.pending=false;
    m_slide.page=-1; m_ui.travel=0; m_slide.image=QImage();
    QWidget::update();
}

void PCamWindow::onUiSlideTick()
{
    if (m_slide.page<0) { m_slideTimer.stop(); m_slide.pending=false; return; }
    if (m_slide.page!=int(m_surf) || !m_fg || m_optTrans || !slideCanMove()) { stopUiSlide(); return; }
    const qint64 elapsed=m_slide.clock.elapsed();
    // The first frame owns setup. Don't submit two identical frames after a slow prepare.
    if (m_slide.frames==1 && elapsed<8) return;
    if (elapsed>=240) { stopUiSlide(); return; }  // obscured window or delayed paint
    QWidget::update();
}

void PCamWindow::drawUiPage(QPainter &p)
{
    if (m_ui.pose!=1) drawPortrait(p);
    else if (m_surf==SGallery) drawGallery(p);
    else if (m_surf==SLut) drawLuts(p);
    else if (m_surf==SDev) drawDev(p);
    else if (m_surf==SSettings) { drawSettings(p); drawGalleryToast(p,m_msg); }
}

// Use a separate preparation interval: a slow font, JPEG or LUT must not eat the animation.
// Touch down cancels the slide before any hit test or slider movement.
bool PCamWindow::drawUiSlide(QPainter &p)
{
    if (m_slide.page<0) return false;
    if (!m_fg || int(m_surf)!=m_slide.page || m_optTrans || !slideCanMove()) { stopUiSlide(); return false; }
    if (m_surf==SMain && m_slide.panel!=m_adjOpen) { stopUiSlide(); return false; }
    if (!m_slide.frames) m_slide.clock.start();
    const qint64 elapsed=m_slide.frames?m_slide.clock.elapsed():0;
    m_slide.gap=qMax(m_slide.gap,int(elapsed)-m_slide.last);
    m_slide.last=int(elapsed);
    m_ui.travel=UprightUi::remaining(elapsed);
    if (!m_ui.travel) {
        GLOG(QString("UI slide page=%1 pose=%2 frames=%3 ms=%4 prep=%5 bg=%6 panel=%7 gap=%8 cached=%9 live=%10 hold=%11 tick=16").arg(m_slide.page).arg(m_ui.pose)
             .arg(m_slide.frames).arg(elapsed).arg(m_slide.prep).arg(m_slide.backdrop).arg(int(m_slide.panel)).arg(m_slide.gap).arg(int(m_slide.baked)).arg(m_slide.liveCost).arg(int(m_slide.hold)));
        m_slideTimer.stop(); m_slide.pending=false;
        m_slide.page=-1; m_slide.image=QImage();
        return false;
    }
    ++m_slide.frames;
    if (!m_slide.pending) {
        m_slide.pending=true;
        // Qt coalesces late timeouts. Don't re-arm from the previous paint.
        m_slideTimer.start(16);
    }
    // Only controls slide over the live view. The rail and sensor frame never move.
    if (m_surf==SMain) {
        if (m_adjOpen) {
            m_ui.slideBody=QRect(0,0,640,360);
            const int dx=m_ui.shift(32);
            m_ui.slideOffset=m_ui.slideVector(dx);
        }
        // Use the image already on the glass for the first pose, in exactly the same LUT/size.
        // Never attach a new sensor sequence number to the previous displayed image.
        // A stationary focus rectangle need not defeat the entire rotation cache.
        const bool simple=!m_adjOpen && !m_pressId && !m_zoomUi && !m_count && m_msg.isEmpty();
        if (m_slide.baked && !slideStatic()) {
            m_slide.image=QImage(); m_slide.hold=m_slide.baked=false;
        } else if (m_slide.frames==1) {
            QImage bg(640,360,QImage::Format_RGB16);
            if (!bg.isNull()) {
                QPainter cp(&bg);
                if (cp.isActive()) {
                    m_useShownPreview=!m_adjOpen;
                    if (m_adjOpen) drawAdjBackdrop(cp); else drawVf(cp);
                    m_useShownPreview=false;
                    m_slide.backdrop=int(m_slide.clock.elapsed());
                    m_slide.hold=m_slide.backdrop>=16 || (!m_adjOpen && m_slide.liveCost>=16);
                    // No moving element touches the three fixed keys. Composite them once.
                    // With a cheap live preview, reuse only until the next delivered frame.
                    if (simple && (m_slide.hold || (m_scaledFrame>=0 && m_scaledFrame==m_framesSnap))) {
                        if (m_barDirty) buildBar();
                        if (m_railDirty) buildRail();
                        if (!m_barDirty && !m_railDirty && !m_rail.isNull() && !m_bar.isNull()) {
                            const QRect rail(44,34,112,294);
                            m_slide.focus=m_afPt; m_slide.hasFocus=m_afHasPoint; m_slide.focusState=m_af;
                            // The bracket belongs below the fixed rail even if it touches the shutter.
                            m_slide.railOnTop=m_afHasPoint && (m_ui.pose==3 ? m_afPt.x()<170 : m_afPt.x()>=470);
                            if (m_ui.pose==3) cp.setWorldTransform(m_ui.transform(),true);
                            if (!m_slide.railOnTop) cp.drawImage(rail.translated(480,0),m_rail,rail);
                            m_slide.baked=true;
                        }
                    }
                    cp.end();
                    if (m_slide.hold && !PcamResources::cachePressure())
                        UprightUi::matchDisplay(bg,p.device()->depth());
                    m_slide.image=bg;
                }
            }
        } else if (!m_slide.hold && !m_slide.baked) m_slide.image=QImage();
        if (m_slide.baked) {
            p.drawImage(0,0,m_slide.image);
            if (m_ui.pose==3) p.setWorldTransform(m_ui.transform(),true);
            drawOverlays(p);
            const QRect bar(0,16,80,330);
            const QRect dst=bar.translated(-m_ui.shift(48),portrait()?m_ui.barOffset():0);
            if (!portrait()) p.drawImage(dst,m_bar,bar);
            else {
                p.save(); p.setWorldTransform(m_ui.transform(),true); p.drawImage(dst,m_bar,bar); p.restore();
            }
            if (m_slide.railOnTop) {
                const QRect rr(44,34,112,294);
                p.drawImage(rr.translated(480,0),m_rail,rr);
            }
            return true;
        }
        return false;
    }
    if (m_surf==SOpt) return false;
    if (m_surf!=SGallery && m_surf!=SSettings && m_surf!=SLut && m_surf!=SDev) return false;
    // The grid snapshot stays immutable during motion. The last full paint uses live rows.
    if (m_surf==SGallery && m_slide.photo!=m_galView)
        m_slide.image=QImage();
    if (m_slide.image.isNull()) {
        m_slide.image=QImage(640,360,QImage::Format_RGB16);
        if (m_slide.image.isNull()) { stopUiSlide(); return false; }
        m_slide.scan=m_galScanPending; m_slide.photo=m_galView;
        m_slide.image.fill(0);
        QPainter cache(&m_slide.image);
        if (!cache.isActive()) { stopUiSlide(); return false; }
        drawUiPage(cache);
        cache.end();
        if (!PcamResources::cachePressure())
            UprightUi::matchDisplay(m_slide.image,p.device()->depth());
    }
    const QRect fixed=m_ui.slideLayout(m_surf==SGallery,m_surf==SDev);
    const QRect body=m_ui.slideBody;
    const QPoint offset=m_ui.slideOffset;
    const int dx=m_ui.shift(36);
    const QRect part=body.intersected(body.translated(offset));
    if (!portrait()) p.fillRect(m_ui.pose==3?640-dx:0,0,dx,360,kInk);
    else p.fillRect(0,m_ui.pose==6?360-dx:0,640,dx,kInk);
    if (!fixed.isEmpty()) p.drawImage(fixed.topLeft(),m_slide.image,fixed);
    p.drawImage(part.topLeft(),m_slide.image,part.translated(-offset));
    return true;
}

