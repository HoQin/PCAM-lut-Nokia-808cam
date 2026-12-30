void PCamWindow::ensureOptBgSnapshot()
{
    const int isoEl = m_isoSimActive ? (int)m_isoClock.elapsed() : 999999;
    const int fade = qBound(0, 1000 - isoEl * 2 / 5, 1000);
    const int g16 = (m_isoSimActive && m_iso > 0 && isoEl < 2500) ? 65536 + (isoGain16(m_iso) - 65536) * fade / 1000 : 65536;
    const bool optLive = camLive() && !m_frameSnap.isNull();
    const int optFrame = m_useShownPreview && m_scaledFrame >= 0 && !m_vfDisp.isNull() ? m_scaledFrame : m_framesSnap;
    const QString optKey = QString("%1|%2|%3|%4|%5|%6|%7|%8").arg(optFrame).arg(m_ev).arg(m_wb).arg(g16).arg(m_sat).arg(m_contrast).arg(m_bright).arg(optLive ? 1 : 0);
    if (m_optBg.size() != QSize(640, 360) || m_optBgDirty || m_optBgKey != optKey) {
        if (m_optBg.size() != QSize(640, 360) || !m_optBg.isDetached())
            m_optBg = QImage(640, 360, QImage::Format_RGB32);
        if (m_optBg.isNull()) { m_optBgDirty = true; m_histBins.clear(); return; }
        m_optBg.fill(QRgb(0x181818));
        QRect optImg;
        // 六轮独有的无 LUT 取景。EV/WB/ISO 增益与 applyPreviewGains 同序、同一档截断；
        // 已正确缩放的 RGB32 帧通过 3×256 个通道值直写背景，省下一次分离、一次整图搬运。
        // 转场仍取已经上屏的帧。尺寸不符、分配失败或有额外软件调节时沿用完整路径。
        if (optLive && m_optKind != 6 && !m_useShownPreview && (m_ev || m_wb || g16 != 65536) &&
            (!(m_sat || m_contrast || m_bright) || !lutSoftwareAdjust())) {
            const int sw = m_frameSnap.width(), sh = m_frameSnap.height();
            int w = 640, h = w * sh / sw;
            if (h > 360) { h = 360; w = h * sw / sh; }
            prescaleVf();
            if (!m_vfDisp.isNull() && m_vfDisp.size() == QSize(w, h) && m_vfDisp.format() == QImage::Format_RGB32) {
                optImg = QRect((640 - w) / 2, (360 - h) / 2, w, h);
                int gr = 65536, gg = 65536, gb = 65536;
                if (m_ev || m_wb) previewGainRGB(m_ev, m_wb, gr, gg, gb);
                const int gi = qMax(1024, g16);
                unsigned char r[256], g[256], b[256];
                for (int v = 0; v < 256; ++v) {
                    r[v] = (unsigned char)qMin(255, (qMin(255, (v * gr) >> 16) * gi) >> 16);
                    g[v] = (unsigned char)qMin(255, (qMin(255, (v * gg) >> 16) * gi) >> 16);
                    b[v] = (unsigned char)qMin(255, (qMin(255, (v * gb) >> 16) * gi) >> 16);
                }
                for (int y = 0; y < h; ++y) {
                    const QRgb *src = (const QRgb *)m_vfDisp.constScanLine(y);
                    QRgb *dst = (QRgb *)m_optBg.scanLine(optImg.y() + y) + optImg.x();
                    for (int x = 0; x < w; ++x) {
                        const QRgb c = src[x];
                        dst[x] = qRgb(r[qRed(c)], g[qGreen(c)], b[qBlue(c)]);
                    }
                }
            }
        }
        if (optLive && optImg.isEmpty()) { QPainter bp(&m_optBg); optImg = drawLiveFrame(bp, false, true); }   // 按图片实际宽高比contain显示（4:3居中480x360/16:9满宽），两侧为纯深色底，绝不留取景框/右栏控件
        if (m_optKind == 1) m_histBins = optImg.isNull() ? QByteArray() : lumHistogram128(m_optBg, optImg);   // EV 页实时直方图（只统计可见画面，不含两侧深色底）
        m_optBgKey = optKey; m_optBgDirty = false;
    }
}

// 画面调节面板：全屏只显示实时预览背景（铺满）+ 三条横向滑块（名称在滑块右上角，金色加粗）
void PCamWindow::drawAdjBackdrop(QPainter &p)
{
    p.fillRect(rect(), QColor(0x18, 0x18, 0x18));
    // 用户确认：调整面板必须跟随“取景预览”开关——开=带LUT（与真实成片同序/同效果）；关=不套LUT（最低饱和度预览按软件饱和度为黑白）。
    if (!drawLiveFrame(p, true).isNull() && m_vfHist.enabled) drawViewHistogram(p,true); // 铺满画面；是否套LUT严格遵循 m_lutPreview 开关
}

void PCamWindow::drawAdjPanel(QPainter &p)
{
    if (m_ui.travel && !m_slide.image.isNull()) p.drawImage(0,0,m_slide.image);
    else drawAdjBackdrop(p);
    static const char *nm[3] = { "饱和度", "对比度", "亮度" };
    const int vals[3] = { m_sat, m_contrast, m_bright };
    const bool pulse = (m_adjTick.isValid() && m_adjTick.elapsed() < 120);   // 换档反馈：旋钮短暂增亮
    if (portrait()) {
        p.save(); p.setWorldTransform(m_ui.transform(),true);
        p.translate(m_ui.shift(32),0);
        for (int k=0;k<3;++k) {
            const int y=207+k*122, x=20+(vals[k]+50)*320/100;
            txtInkCentered(p,QRect(20,y-67,320,38),U(nm[k]),18,true,kYellow);
            p.save(); p.setRenderHint(QPainter::Antialiasing,true); p.setPen(Qt::NoPen);
            p.setBrush(QColor(255,255,255,170)); p.drawRoundedRect(QRect(20,y-7,320,14),7,7);
            p.setPen(QPen(QColor(138,109,31),2)); p.setBrush(pulse?QColor(255,232,138):kYellow);
            p.drawEllipse(QPoint(x,y),16,16); p.restore();
            txtInkCentered(p,QRect(x-18,y-18,36,36),(vals[k]>0?QString("+"):QString())+QString::number(vals[k]),16,true,kInk);
        }
        p.restore(); return;
    }
    p.save();
    if (m_ui.pose==3) p.setWorldTransform(m_ui.transform(),true);
    p.translate(m_ui.shift(32),0);
    for (int k = 0; k < 3; k++) {
        const int y = 118 + k * 82;
        // 名称：滑块左侧，间距约两字符，金色加粗
        txt(p, QRect(10, y - 18, 112, 36), Qt::AlignRight | Qt::AlignVCenter, U(nm[k]), 18, false, kYellow);   // 2026-12-23：滑块左侧字加大不加粗
        // 滑条：不变（14px 高；不透明度提高更清晰）
        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 170));
        p.drawRoundedRect(QRectF(150, y - 7, 340, 14), 7, 7);
        p.restore();
        const int kx = 150 + (vals[k] + 50) * 340 / 100;
        // 圆点：全金色填充（32px）
        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(QColor(0x8A, 0x6D, 0x1F), 2.0));
        p.setBrush(pulse ? QColor(0xFF, 0xE8, 0x8A) : QColor(0xD4, 0xAF, 0x37));
        p.drawEllipse(QRectF(kx - 16, y - 16, 32, 32));
        p.restore();
        // 档位数值：圆点内部，大号加粗深色（16px 粗体）；2026-12-23：按实际字形墨迹包围盒居中（不是行框 AlignCenter），四个滑块统一
        const QString vs = vals[k] == 0 ? U("0") : QString(U("%1%2")).arg(vals[k] > 0 ? "+" : "").arg(vals[k]);
        txtInkCentered(p, QRect(kx - 18, y - 18, 36, 36), vs, 16, true, kInk);
    }
    p.restore();
}

// 构图辅助线（0 无 / 1 井字 / 2 螺旋 / 3 黄金 / 4 十字）：只在预览画面区内绘制（位图/直通两种取景器共用）
void PCamWindow::drawCompOverlay(QPainter &p, const QRect &t)
{
    const QColor gc(243, 233, 210, 150);
    p.save();
    p.setClipRect(t);
    if (m_comp == 1) {                                          // 井字：预览区三等分
        p.fillRect(QRect(t.left() + t.width() / 3, t.top(), 1, t.height()), gc);
        p.fillRect(QRect(t.left() + t.width() * 2 / 3, t.top(), 1, t.height()), gc);
        p.fillRect(QRect(t.left(), t.top() + t.height() / 3, t.width(), 1), gc);
        p.fillRect(QRect(t.left(), t.top() + t.height() * 2 / 3, t.width(), 1), gc);
    } else if (m_comp == 2) {                                   // 黄金螺旋：大尺寸铺满画面
        if (m_spiral.isEmpty()) {
            const double phi = 1.6180339887, a = 12.0;
            for (int k = 0; k <= 140; k++) {
                const double th = k * 3.4 * 3.14159265358979 / 140.0;
                const double r = a * pow(phi, th * 2.0 / 3.14159265358979);
                if (r > 310.0) break;
                m_spiral << QPoint((int)(t.center().x() + r * cos(th)), (int)(t.center().y() - r * sin(th)));
            }
        }
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(gc, 2, Qt::SolidLine, Qt::RoundCap));
        p.drawPolyline(m_spiral.constData(), m_spiral.size());
    } else if (m_comp == 3) {                                   // 黄金分割：预览区 0.382/0.618
        p.fillRect(QRect(t.left() + t.width() * 382 / 1000, t.top(), 1, t.height()), gc);
        p.fillRect(QRect(t.left() + t.width() * 618 / 1000, t.top(), 1, t.height()), gc);
        p.fillRect(QRect(t.left(), t.top() + t.height() * 382 / 1000, t.width(), 1), gc);
        p.fillRect(QRect(t.left(), t.top() + t.height() * 618 / 1000, t.width(), 1), gc);
    } else if (m_comp == 4) {                                   // 十字：预览区中心横竖全线（贯穿整个画面）
        p.fillRect(QRect(t.center().x(), t.top(), 1, t.height()), gc);
        p.fillRect(QRect(t.left(), t.center().y(), t.width(), 1), gc);
    }
    p.restore();
}

void PCamWindow::drawOverlays(QPainter &p)
{
    const QRect vf = vfRect();
    const bool live = camLive();
    // 顶部中央：LUT 圆角条 + 尺寸/画质条——预渲染缓存（每帧只 blit，不重复 AA+文字，帧率更稳）
    {
        const bool prepared = live && !m_openPending && m_capSizeSnap.isValid();
        const QSize cs = prepared ? m_capSizeSnap : (m_resChoice.isValid() ? m_resChoice : m_capSizeSnap);
        const bool wide = prepared ? cs.width() > cs.height() * 1.6 : m_aspect == 1;
        // 每帧只比对决定显示内容的值。命中缓存时不翻译、不拼接标签、不做 64 位除法。
        TopPillKey sig;
        sig.size = cs;
        sig.aspect = prepared || m_resChoice.isValid() ? int(wide) : -1;
        sig.quality = m_jpegQ;
        sig.on = m_lutOn; sig.tall = portrait(); sig.english = g_uiEn;
        if (m_lutOn) sig.lut = m_lut.name();
        if (m_topSig != sig || m_topPills.isNull()) {
            const QString s1 = QString(U("LUT · %1")).arg(m_lutOn ? sig.lut : U("关"));
            static const char *qn[3] = { "标准", "高等", "超精细" };
            const QString aspect = (prepared || m_resChoice.isValid()) ? (wide ? U("16:9") : U("4:3")) : U("自动");
            QString mp = U("--");
            if (cs.isValid()) mp = QString(U("%1MP")).arg((cs.width() * (qint64)cs.height() + 500000) / 1000000);
            const QString s2 = portrait()
                ? QString::fromLatin1("%1  %2  %3").arg(aspect).arg(mp).arg(U(qn[m_jpegQ == 80 ? 0 : (m_jpegQ == 90 ? 1 : 2)]))
                : QString(U("尺寸画质:%1 %2 %3")).arg(aspect).arg(mp).arg(U(qn[m_jpegQ == 80 ? 0 : (m_jpegQ == 90 ? 1 : 2)]));
            m_topSig = sig;
            m_topPills = QImage(412, 34, QImage::Format_ARGB32_Premultiplied);
            m_topPills.fill(0);
            QPainter tp(&m_topPills);
            const int pillWidth=portrait()?166:200;
            QRect r(0, 1, pillWidth, 26);
            tp.save();
            tp.setRenderHint(QPainter::Antialiasing, true);
            tp.setPen(QPen(QColor(212, 175, 55, 120), 1.2));
            tp.setBrush(QColor(0x2A, 0x2A, 0x2A));
            tp.drawRoundedRect(r, 13, 13);
            tp.restore();
            const QFont topFont = fnt(13, true);   // 2026-12-23：LUT按钮与尺寸画质按钮同一字体/字号（13px粗体，不再按拉丁/中文选不同字体）
            txtInkLeftVCenteredFont(tp, r.adjusted(14, 0, -20, 0), QFontMetrics(topFont).elidedText(s1, Qt::ElideRight, pillWidth - 34), topFont, m_lutOn ? kYellow : kCream);
            mark(tp, r.right() - 14, r.top() + r.height() / 2, MkArrow, m_lutOn ? kYellow : kCream);
            QRect r2(212, 1, pillWidth, 26);                 // 200宽 + 12间格（2026-12-23：两顶部按钮同字号13并加宽）
            tp.save();
            tp.setRenderHint(QPainter::Antialiasing, true);
            tp.setPen(QPen(QColor(212, 175, 55, 120), 1.2));
            tp.setBrush(QColor(0x2A, 0x2A, 0x2A));
            tp.drawRoundedRect(r2, 13, 13);
            tp.restore();
            txtInkLeftVCenteredFont(tp, r2.translated(0, -1).adjusted(10, 0, -18, 0), QFontMetrics(topFont).elidedText(s2, Qt::ElideRight, pillWidth - 28), topFont, kYellow);   // 2026-12-25：保持左对齐；真机反馈纵向偏低，文字墨迹上移1px对准按钮横中线
            mark(tp, r2.right() - 14, r2.top() + r2.height() / 2, MkArrow, kYellow);
        }
        if (portrait()) {
            p.save(); p.setWorldTransform(m_ui.transform(),true);
            for (int i=0; i<2; ++i) {
                const QRect to=m_ui.pill(i).translated(0,m_ui.shift(28)*(m_ui.pose==8?1:-1));
                p.drawImage(to,m_topPills,QRect(i*212,1,to.width(),26));
                if (m_pressId==41+i) {
                    p.setRenderHint(QPainter::Antialiasing,true);
                    p.setPen(Qt::NoPen); p.setBrush(QColor(255,255,255,26));
                    p.drawRoundedRect(to,13,13);
                }
            }
            p.restore();
        } else p.drawImage(114, -m_ui.shift(26), m_topPills);
        if (!portrait() && (m_pressId == 41 || m_pressId == 42)) {   // r55：按下反馈（圆角白 26）
            p.save(); p.setRenderHint(QPainter::Antialiasing, true); p.setPen(Qt::NoPen); p.setBrush(QColor(255, 255, 255, 26));
            p.drawRoundedRect(m_pressId == 41 ? QRectF(114, 1, 200, 26) : QRectF(326, 1, 200, 26), 15, 15);
            p.restore();
        }
    }
    if (live) {
        // focus bracket: 官方 QML 是两套：640宽取景(width640)=103×59；480宽取景(4:3)=81×59，都高59。
        const QColor c = (m_af == 2) ? kLime : (m_af == 3 ? kRed : kCream);   // 官方式：AF 成功统一绿，失败红
        const bool hasPoint = m_afHasPoint;
        // The AF engine always owns the physical point. Map it only for the inverted painter.
        const QPoint c0 = !hasPoint ? vf.center() : m_ui.pose==3 ? m_ui.display(m_afPt).toPoint() : m_afPt;
        const QRect fv = focusViewRect();
        const int boxW = (fv.width() >= 640) ? 103 : 81;   // 16:9:103×59 / 4:3:81×59（官方 focusBracket）
        const int boxH = 59, k = 12, t = (m_af == 2 || m_af == 3) ? 3 : 2;
        if (m_af != 0 || hasPoint) {
            const int x0 = qBound(fv.x(), c0.x() - boxW / 2, fv.x() + fv.width() - boxW);
            const int y0 = qBound(fv.y(), c0.y() - boxH / 2, fv.y() + fv.height() - boxH);
            int xs[2] = { x0, x0 + boxW - k }, ys[2] = { y0, y0 + boxH - t };
            for (int i = 0; i < 2; i++) for (int j = 0; j < 2; j++) {
                p.fillRect(xs[i], ys[j], k, t, c);
                p.fillRect(i ? x0 + boxW - t : x0, j ? y0 + boxH - k : y0, t, k, c);
            }
        }
    }

    // Δ 快门动画已移除（老机型性能优化）
    if (portrait()) {
        p.save(); p.setWorldTransform(m_ui.transform(),true);
        if (m_count>0) {
            const QRect r(130,270,100,100); plate(p,r,false,20);
            txt(p,r,Qt::AlignCenter,QString::number(m_count),64,true,kYellow);
        }
        if (m_zoomUi) {
            // Mirror precisely the same physical track (x=94, y=321..39). Keep digits upright.
            const int ky=321-282*m_zoomStep/100;
            const QPoint knob=m_ui.display(QPoint(94,ky)).toPoint();
            const int y=knob.y();
            p.save(); p.setRenderHint(QPainter::Antialiasing,true); p.setPen(Qt::NoPen);
            p.setBrush(QColor(255,255,255,170)); p.drawRoundedRect(QRectF(m_ui.pose==6?38:39,y-4,282,8),4,4);
            p.setBrush(QColor(0xD4,0xAF,0x37)); p.drawEllipse(knob,12,12); p.restore();
            const int labelY=y+14;
            txt(p,QRect(knob.x()-25,labelY,50,26),Qt::AlignCenter,QString::number(m_zoomStep)+"%",16,true,kYellow);
        }
#ifdef PCAM_TARGET_N8
        if (adjAvailable())
#endif
        {
            const bool on=m_sat || m_contrast || m_bright;
            const QRect box=m_ui.adj().translated(m_ui.shift(32)+(m_pressId==43?-2:0),0);
            drawAdjustStamp(p,box.topLeft(),on,true);
        }
        p.translate(-140,140); drawGalleryToast(p,m_msg); p.restore();
        return;
    }
    if (m_count > 0) {                      // self-timer: big pixel number
        QRect r(270, 130, 100, 100);
        plate(p, r, false, 20);
        txt(p, r, Qt::AlignCenter, QString::number(m_count), 64, true, kYellow);
    }
    // r72：变焦模块（滑条+滑块+百分比）默认隐藏 → 只在滑动变焦时显示（m_zoomUi）；停止滑动立刻隐藏
    if (m_zoomUi) { const int y0 = 39, y1 = 321;                    // 282 高，上下各留 39，垂直居中
      p.save();
      p.setRenderHint(QPainter::Antialiasing, true);
      p.setPen(Qt::NoPen);
      p.setBrush(QColor(255, 255, 255, 170));
      p.drawRoundedRect(QRectF(90, y0, 8, y1 - y0), 4, 4);   // r59：整体左移 10px
      const int ky = y1 - (y1 - y0) * m_zoomStep / 100;
      p.setBrush(QColor(0xD4, 0xAF, 0x37));
      p.drawRoundedRect(QRectF(82, ky - 12, 24, 24), 12, 12);
      p.restore();
      txt(p, QRect(110, ky - 13, 44, 26), Qt::AlignLeft | Qt::AlignVCenter, QString(U("%1%")).arg(m_zoomStep), 16, true, kYellow);
    }
    if (!m_msg.isEmpty() && m_surf != SLut) drawGalleryToast(p, m_msg);   // 删除/保存/错误提示统一屏幕正中央金色toast（与素材库/冲图一致）
    // v1.22 r120（同版修订）：下方「调整」按钮改成与左侧六按钮同款——圆角矩形2 位图（btn6_off / btn6_on）
    //       宽 56、按原比例 1693:1024 → 高 33.87；中心不变 (320,339)；按下仍下沉 2px；文字 14px 粗体（墨迹包围盒居中）。
    { const bool adjOn = (m_sat != 0 || m_contrast != 0 || m_bright != 0);
      drawAdjustStamp(p,QPoint(292,322+m_ui.shift(32)+(m_pressId==43?2:0)),adjOn,false);
    }
}

