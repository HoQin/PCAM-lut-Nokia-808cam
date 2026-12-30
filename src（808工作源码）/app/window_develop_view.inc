// v17：系统文件导出 —— 从手机 Z: 只读区把 cameraapp/cxengine/ecam 等拷到 E:\Pcam\sysdump\，并写目录清单
// 用途：手机端权限补丁打开后可读系统区；PC 端 MTP 看不到 Z:。手动触发，不后台驻留、不联网。
// ================================================================ LUT 冲洗界面（拍摄后套色 + 前后对比）
// 负片→成片 渐显：手动整数混合（单遍 32 位运算，比 Qt 每帧 setOpacity+alpha 转换更快更稳，渐显不掉帧）
static bool blendInto(QImage &dst, const QImage &a, const QImage &b, int k256, bool turn=false)
{
    // r93：尺寸/格式保护放进函数内（以前只靠唯一调用处的 guard）
    if (a.isNull() || b.isNull() || a.size() != b.size()) return false;
    if (a.format() != QImage::Format_RGB32 || b.format() != QImage::Format_RGB32) return false;
    const QSize result=turn ? QSize(a.height(),a.width()) : a.size();
    if (dst.size() != result || dst.format() != QImage::Format_RGB32 || !dst.isDetached())
        dst = QImage(result, QImage::Format_RGB32);
    if (dst.isNull()) return false;   // Let the painter combine the two complete images.
    // k256 is 0..256. Red and blue each have a full 16-bit lane:
    // 255 * 256 = 65280. Unsigned difference arithmetic preserves the
    // exact weighted sum modulo 2^32, then the same truncation as qRgb.
    const quint32 weight = quint32(k256);
    const int width = a.width(), height = a.height();
    // A portrait photo on a landscape display previously allocated and rotated
    // a second full image every tick. Blend into the final orientation by tiles.
    if (turn) {
        QRgb *pixels=reinterpret_cast<QRgb*>(dst.bits());
        if (!pixels) return false;
        const int stride=dst.bytesPerLine()/sizeof(QRgb);
        const QRgb *rowA=reinterpret_cast<const QRgb*>(a.constBits());
        const QRgb *rowB=reinterpret_cast<const QRgb*>(b.constBits());
        const int stepA=a.bytesPerLine()/sizeof(QRgb), stepB=b.bytesPerLine()/sizeof(QRgb);
        for (int y0=0;y0<height;y0+=16) {
            const int end=qMin(height,y0+16);
            for (int x0=0;x0<width;x0+=16) {
                const int right=qMin(width,x0+16);
                for (int y=y0;y<end;++y) {
                    const QRgb *la=rowA+stepA*y;
                    const QRgb *lb=rowB+stepB*y;
                    for (int x=x0;x<right;++x) {
                        const quint32 ca=la[x], cb=lb[x];
                        const quint32 rb=ca & 0x00ff00ffu, g=ca & 0x0000ff00u;
                        const quint32 mixedRB=(rb<<8)+((cb&0x00ff00ffu)-rb)*weight;
                        const quint32 mixedG=(g<<8)+((cb&0x0000ff00u)-g)*weight;
                        pixels[(width-1-x)*stride+y]=0xff000000u |
                            ((mixedRB>>8)&0x00ff00ffu) | ((mixedG>>8)&0x0000ff00u);
                    }
                }
            }
        }
        return true;
    }
    for (int y = 0; y < height; ++y) {
        const QRgb *la = (const QRgb *)a.constScanLine(y);
        const QRgb *lb = (const QRgb *)b.constScanLine(y);
        QRgb *o = (QRgb *)dst.scanLine(y);
        for (int x = 0; x < width; ++x) {
            const quint32 ca = la[x], cb = lb[x];
            const quint32 rb = ca & 0x00ff00ffu, g = ca & 0x0000ff00u;
            const quint32 mixedRB = (rb << 8) + ((cb & 0x00ff00ffu) - rb) * weight;
            const quint32 mixedG  = (g  << 8) + ((cb & 0x0000ff00u) - g)  * weight;
            o[x] = 0xff000000u | ((mixedRB >> 8) & 0x00ff00ffu) | ((mixedG >> 8) & 0x0000ff00u);
        }
    }
    return true;
}

// 2026-12-23：不裁切完整等比contain；竖图调用前先逆时针90°转正。能上下顶格就上下顶格（4:3），否则左右顶格（16:9）。
static QRect devContainRect(const QSize &sz, const QRect &area)
{
    if (sz.width() <= 0 || sz.height() <= 0 || area.width() <= 0 || area.height() <= 0) return QRect();
    QSize fit = sz; fit.scale(area.size(), Qt::KeepAspectRatio);
    return QRect(area.left() + (area.width() - fit.width()) / 2, area.top() + (area.height() - fit.height()) / 2, fit.width(), fit.height());
}

// 2026-12-23：复用拍摄参数调节界面的方向图标，只染成比按钮灰#2A2A2A略浅的#5A5A5A（保留alpha形状）。
static QImage lightGrayArrow(const QImage &src)
{
    if (src.isNull()) return QImage();
    QImage im = src.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < im.height(); ++y) for (int x = 0; x < im.width(); ++x) {
        const QRgb p = im.pixel(x, y); const int a = qAlpha(p);
        if (a > 0) im.setPixel(x, y, qRgba(0x70, 0x70, 0x70, a));
    }
    return im;
}

// 放大时只提交图区可见的源块。竖图由画笔逆时针旋转，不额外复制或旋转整幅高清图。
static void drawDevZoomFrame(QPainter &p, const QImage &frame, const QRect &area, const QSize &fit,
                             const QPointF &pan, qreal zoom, bool active, int orientation = 1)
{
    if (frame.isNull() || fit.isEmpty() || zoom <= 0) return;
    const qreal dw = fit.width() * zoom, dh = fit.height() * zoom;
    const QRectF view(area);
    const QPointF center = view.center() + pan;
    const QRectF dst(center.x() - dw * 0.5, center.y() - dh * 0.5, dw, dh);
    const QRectF vis = dst.intersected(view);
    if (vis.isEmpty()) return;
    p.save();
    p.setClipRect(area, Qt::IntersectClip);
    p.setRenderHint(QPainter::SmoothPixmapTransform, !active);
    if (orientation >= 2 && orientation <= 8) {
        // 与 jpegOrientImage 后再按冲图规则转横向一致，只绘制当前视口覆盖的源像素。
        QTransform raw;
        switch (orientation) {
        case 2: raw.scale(-1, 1); break;
        case 3: raw.rotate(180); break;
        case 4: raw.scale(1, -1); break;
        case 5: raw.scale(-1, 1); raw.rotate(90); break;
        case 6: raw.rotate(90); break;
        case 7: raw.scale(-1, 1); raw.rotate(270); break;
        case 8: raw.rotate(270); break;
        }
        if (area.width()>=area.height() && (orientation >= 5 ? frame.width() > frame.height() : frame.height() > frame.width()))
            raw *= QTransform().rotate(-90);
        const QRectF bounds = raw.mapRect(QRectF(frame.rect()));
        const QTransform xform = raw * QTransform::fromTranslate(-bounds.x(), -bounds.y())
            * QTransform::fromScale(dw / bounds.width(), dh / bounds.height())
            * QTransform::fromTranslate(dst.x(), dst.y());
        const QRectF src = xform.inverted().mapRect(vis).intersected(QRectF(frame.rect()));
        p.setWorldTransform(xform, true);
        if (!src.isEmpty()) p.drawImage(src, frame, src);
    } else if (area.width()>=area.height() && frame.height() > frame.width()) {
        const qreal sx = frame.width() / dh, sy = frame.height() / dw;
        const QRectF src((dst.bottom() - vis.bottom()) * sx, (vis.left() - dst.left()) * sy,
                         vis.height() * sx, vis.width() * sy);
        p.translate(vis.left(), vis.bottom());
        p.rotate(-90);
        p.drawImage(QRectF(0, 0, vis.height(), vis.width()), frame, src);
    } else {
        const qreal sx = frame.width() / dw, sy = frame.height() / dh;
        const QRectF src((vis.left() - dst.left()) * sx, (vis.top() - dst.top()) * sy,
                         vis.width() * sx, vis.height() * sy);
        p.drawImage(vis, frame, src);
    }
    p.restore();
}

// Keep the same arc geometry and clock on both paths.
static void drawDevWaitArc(QPainter &p,const GosClock &clock)
{
        p.setPen(QPen(QColor(0xD4, 0xAF, 0x37), 4, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(171, 167, 26, 26), int(clock.elapsed() % 1920) * 3, 110 * 16);
}

// Called in physical coordinates. Only the stable "saving" page is reusable.
// Compose a complete opaque frame, never a partial spinner patch on stale pixels.
bool PCamWindow::drawDevWaitFrame(QPainter &p)
{
    DevWaitFrame &c=m_waitFrame;
    if (!m_devConfirmWait || !m_devFinalizing || !m_fg || m_devCancel || m_devDiscardPending ||
        m_devFade || m_devBusy || m_restore0AfterFinal || m_restore0Pending || m_devNrZeroActive || !m_devOut.isEmpty() ||
        m_dz.active || m_dz.zoom!=qreal(1) || m_ui.travel || m_pressId || !m_msg.isEmpty() ||
        m_devCaps.offset(false)!=0 || m_devGraded.isNull() || !p.worldTransform().isIdentity()) {
        if (!c.image.isNull()) c.image=QImage();
        return false;
    }
    const qint64 base=m_devBase.cacheKey(), graded=m_devGraded.cacheKey();
    if (c.image.isNull() || c.job!=m_devJobId || c.pose!=m_ui.pose ||
        c.choice!=m_devChoice || c.lut!=m_devShowLut || c.base!=base || c.graded!=graded) {
        c.image=QImage();
        QImage back(640,360,p.device()->depth()==16 ? QImage::Format_RGB16 : QImage::Format_RGB32);
        if (back.isNull()) return false;
        QPainter layer(&back);
        if (!layer.isActive()) return false;
        layer.setWorldTransform(m_ui.transform());
        drawDev(layer,true);
        if (!layer.end()) return false;
        c.image=back; c.job=m_devJobId; c.pose=m_ui.pose; c.choice=m_devChoice;
        c.lut=m_devShowLut; c.base=base; c.graded=graded;
    }
    p.save();
    p.drawImage(0,0,c.image);
    if (m_ui.pose!=1) p.setWorldTransform(m_ui.transform(),true);
    if (portrait()) p.translate(-60,60);
    p.setRenderHint(QPainter::Antialiasing,true);
    drawDevWaitArc(p,m_devAnimClock);
    p.restore();
    return true;
}

void PCamWindow::drawDev(QPainter &p, bool omitArc)
{
    // 纯色背景（不用渐变：动画期间每帧重绘，渐变光栅化会拖慢 UI）
    const bool tall=portrait();
    const QRect screen=tall?QRect(0,0,360,640):rect();
    // The opaque photo well supplies its own background on every frame.
    const bool nativeRaster = p.opacity()==qreal(1) && p.worldTransform()==m_ui.transform() &&
        p.compositionMode()==QPainter::CompositionMode_SourceOver;
    const QRect controlsArea=tall ? QRect(0,480,360,160) : QRect(480,0,160,360);
    p.fillRect(nativeRaster ? controlsArea : screen, QColor(0x18, 0x18, 0x18));
    // 2026-12-23：移除顶部LUT标题/顶部分隔白线/底部细条；4:3图区0..360铺满，图片自身1px白描边保留；LUT名/操作提示浮在左上角胶囊。
    const QRect img=tall?QRect(0,0,360,480):QRect(0,0,480,360);
    m_dz.view=img.size();

    QImage cur;
    QImage overlay;
    qreal ovAlpha = 1.0;
    // Wait for graded pixels before fading from the negative.
    const qint64 fel = m_devFade && m_devFadeStart.isValid() ? m_devFadeStart.elapsed() : m_devFadeDur;
    if (m_devShowLut && m_devFade) {
        { const qint64 ftNow = m_devFadeS + fel;   // 2026-12-26：统计真实渐显帧间隔
          if (g_devFadeClockS != m_devFadeS) { g_devFadeClockS = m_devFadeS; g_devFadePrevMs = m_devFadeS; g_devFadeMaxGap = 0; g_devFadeFrames = 0; }
          if (g_devFadePrevMs > 0 && ftNow > g_devFadePrevMs) { const qint64 fg = ftNow - g_devFadePrevMs; if (fg > g_devFadeMaxGap) g_devFadeMaxGap = fg; }
          g_devFadePrevMs = ftNow; ++g_devFadeFrames; }
        const QImage &fromf = m_devFadeFrom.isNull() ? (m_devNeg.isNull() ? m_devBase : m_devNeg) : m_devFadeFrom;
        if (fel < 0) cur = fromf;                                       // 1s 等待窗内 → 保持负片
        else if (!m_devGraded.isNull() && fel < m_devFadeDur) {          // 2026-12-26：1.2s 线性渐显
            const int k256 = qBound(0, (int)(fel * 256 / qMax(1, m_devFadeDur)), 255);
            const bool turn=!tall && m_dz.zoom==qreal(1) && !m_dz.active && fromf.height()>fromf.width();
            // On slow devices perform two smooth fits once, then mix only the
            // displayed pixels. Preserve full-source blending without a prepared pair,
            // rotation, zoom, opacity, or any failure to acquire both endpoints.
            // Qt 4 uses a different filter for transformed RGB16. Retain
            // the original interpolation on every rotated target.
            const bool small=nativeRaster && !tall && !turn && p.worldTransform().isIdentity() &&
                m_fg && !m_ui.travel &&
                !m_dz.active && m_dz.zoom==qreal(1) && m_fadePair.behind(fromf,m_devGraded,int(fel)) &&
                m_fadePair.prepare(fromf,m_devGraded,devContainRect(fromf.size(),img).size(),
                                   m_devFadeDur-int(fel),m_devFadeBuf);
            if (small && blendInto(m_devFadeBuf,m_fadePair.start(),m_fadePair.end(),k256,false)) {
                cur=m_devFadeBuf;
            } else
            if (!fromf.isNull() && blendInto(m_devFadeBuf, fromf, m_devGraded, k256, turn)) {   // r93：blendInto 自己校尺寸/格式
                cur = m_devFadeBuf;                                       // 手动混合：单遍整数，渐显平滑不掉帧
            } else {
                cur = fromf;
                overlay = m_devGraded;                                  // 尺寸不一致的兜底路径
                ovAlpha = qBound(0.0, (double)fel / (double)qMax(1, m_devFadeDur), 1.0);
            }
        } else cur = m_devGraded.isNull() ? fromf : m_devGraded;
    } else if (m_devBusy && m_devStage < 2) {
        if (m_devRefine) cur = (m_devShowLut && !m_devGraded.isNull()) ? m_devGraded : m_devBase;   // r21：重冲洗保持上一版
        else cur = !m_devGraded.isNull() ? m_devGraded : (!m_devSnap.isNull() ? m_devSnap : m_devVFBase);   // 真实成片预览/相机实拍小图/虚化占位
    } else if (m_devShowLut) {
        const bool nrZeroView = m_devNrZeroActive && !m_devGraded0.isNull() && !m_devGraded.isNull();   // 当前生效0档：显示缓存的0档预览；m_nr保留调整档用于切回/一次定稿
        cur = nrZeroView ? m_devGraded0 : (m_devGraded.isNull() ? m_devBase : m_devGraded);
    } else cur = m_devBase;                                          // 看原图
    // No second opaque fill underneath the photo. Zoom, rotation, alpha,
    // placeholders, unusual transforms and failed decodes retain a full backing.
    if (nativeRaster && !cur.isNull() && cur.format()==QImage::Format_RGB32 &&
        (tall || cur.width()>=cur.height()) && overlay.isNull() && !m_dz.active &&
        m_dz.zoom==qreal(1) && (m_devVFBase.isNull() || cur.cacheKey()!=m_devVFBase.cacheKey())) {
        const QRect solid=devContainRect(cur.size(),img);
        if (solid.isEmpty()) p.fillRect(img,kInk);
        else if (solid.width()<img.width()) {
            if (solid.left()>0) p.fillRect(0,0,solid.left(),img.height(),kInk);
            p.fillRect(solid.right()+1,0,img.right()-solid.right(),img.height(),kInk);
        } else if (solid.height()<img.height()) {
            if (solid.top()>0) p.fillRect(0,0,img.width(),solid.top(),kInk);
            p.fillRect(0,solid.bottom()+1,img.width(),img.bottom()-solid.bottom(),kInk);
        }
    } else p.fillRect(img,kInk);
    if (m_devBusy && !m_devRefine && !m_devFade && m_devStage==1 && m_devShowLut &&
        m_fg && nativeRaster && !tall && p.worldTransform().isIdentity() && !m_ui.travel &&
        !m_dz.active && m_dz.zoom==qreal(1) && m_devNeg.width()>=m_devNeg.height() && !m_devNeg.isNull())
        m_fadePair.prime(m_devNeg,devContainRect(m_devNeg.size(),img).size());
    else if (!m_devFade || !m_devShowLut || m_dz.active || m_dz.zoom!=qreal(1)) m_fadePair.clear();
    // Only immutable 1x imagery is reused. HUD, gesture, status and modal layers stay live.
    if (nativeRaster && m_fg && !omitArc && !m_devFade && !m_devBusy && !m_devConfirmWait &&
        !m_dz.active && m_dz.zoom==qreal(1) && !m_ui.travel && !cur.isNull() && overlay.isNull() &&
        (m_devVFBase.isNull() || cur.cacheKey()!=m_devVFBase.cacheKey())) {
        if (m_devRaster.draw(p,m_devFadeBuf,cur,img,m_ui.pose,m_dz.fit)) cur=QImage();
    } else if (m_fg && !m_devFade && !m_devBusy && !m_devConfirmWait &&
               (m_dz.active || m_dz.zoom!=qreal(1))) {
        if (nativeRaster && m_dz.active && m_dz.duration==220 && m_dz.target==1 &&
            m_dz.mode==DevZoomGesture::Idle && !omitArc && !m_ui.travel && overlay.isNull())
            m_devRaster.prepare(p,cur,img,m_ui.pose);
        m_devRaster.hold(m_devFadeBuf,cur,m_ui.pose);
    }
    else m_devRaster.forget();
    const bool zoomView = m_dz.active || m_dz.zoom != qreal(1);
    if (zoomView && !cur.isNull()) {
        // 锚点以 1× 时的低清预览确定，切换原片和成片或高清图就绪都不重算倍率和取景中心。
        if (m_dz.fit.isEmpty()) {
            QSize size = cur.size();
            if (img.width()>=img.height() && size.height() > size.width()) size.transpose();
            m_dz.fit = devContainRect(size, img).size();
        }
        int orientation = 1;
        const QImage pixels = devZoomPixels(orientation);
        const QImage &hi = pixels.isNull() ? devZoomImage() : pixels;
        const bool useDetail = !m_devFade && overlay.isNull() && !hi.isNull();
        // A published camera image stays pinned by pixels until sampling ends.
        // During a pinch the user can be looking at the adjusted 818x460
        // preview while even the zero-level final is still decoding.
        const QImage &frame=useDetail ? hi : cur;
        const int exif=useDetail ? (pixels.isNull() ? m_dh.orientation : orientation) : 1;
        const bool moving=m_dz.active && !(m_dz.mode==DevZoomGesture::Pan &&
            m_dz.canTap && !m_dz.moved && !m_devZoomMotionT->isActive());
        const bool tiled=!m_devFade && overlay.isNull() && PcamDevViewport::draw(
            p,m_devFadeBuf,frame,img,m_dz.fit,m_dz.pan,m_dz.zoom,moving,exif);
        if (!tiled) drawDevZoomFrame(p,frame,img,m_dz.fit,m_dz.pan,m_dz.zoom,moving,exif);
        if (m_zoomPath.kind==4 && m_dz.mode==DevZoomGesture::Pinch) {
            const QPointF mid(img.width()*0.5,img.height()*0.5);
            m_zoomPath.note(QRectF(mid+m_dz.pan,QSizeF(0,0)),m_dz.zoom);
        }
        if (!overlay.isNull()) {
            p.save(); p.setOpacity(ovAlpha);
            drawDevZoomFrame(p, overlay, img, m_dz.fit, m_dz.pan, m_dz.zoom, moving);
            p.restore();
        }
    } else if (!cur.isNull()) {
        // 2026-12-23：不许裁；竖图先逆时针90°转正；完整等比contain。4:3→480×360上下顶格；16:9→480×270左右顶格、上下居中(黑边45px)。
        QImage curDisp = cur; if (img.width()>=img.height() && curDisp.height() > curDisp.width()) curDisp = curDisp.transformed(QTransform().rotate(-90));
        QRect dr = devContainRect(curDisp.size(), img);
        if (!m_devVFBase.isNull() && cur.cacheKey() == m_devVFBase.cacheKey() && !m_devPlaceholderSize.isEmpty()) {
            QSize fit = m_devPlaceholderSize;
            if (img.width() >= img.height() && fit.height() > fit.width()) fit.transpose();
            dr = devContainRect(fit, img);
        }
        m_dz.fit = dr.size();
        p.save(); p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.drawImage(dr, curDisp);
        if (!overlay.isNull()) {
            QImage ovDisp = overlay; if (img.width()>=img.height() && ovDisp.height() > ovDisp.width()) ovDisp = ovDisp.transformed(QTransform().rotate(-90));
            const QRect odr = devContainRect(ovDisp.size(), img);
            p.save(); p.setOpacity(ovAlpha); p.drawImage(odr, ovDisp); p.restore();
        }
        p.restore();
        // 2026-12-23：图片四周1px半透明白描边，沿实际图片矩形dr内缘（16:9上下黑边不套框）。
        const QColor ibc(255, 255, 255, 110);
        p.fillRect(QRect(dr.left(), dr.top(), dr.width(), 1), ibc);
        p.fillRect(QRect(dr.left(), dr.bottom(), dr.width(), 1), ibc);
        p.fillRect(QRect(dr.left(), dr.top(), 1, dr.height()), ibc);
        p.fillRect(QRect(dr.right(), dr.top(), 1, dr.height()), ibc);
    }
    // 2026-12-23 新交互：左上角 LUT 名称胶囊 + 6px + “左右滑动调节质感”胶囊（同LUT库胶囊色/圆角，长名跑马灯）
    const int capsOff = m_devCaps.offset(zoomView);
    if (capsOff < 36) {
        p.save();
        p.setClipRect(QRect(0, 0, 480, 40), Qt::IntersectClip);
        p.translate(0, -capsOff);
        p.save(); p.setOpacity(0.6);   // 2026-12-23：左上两个胶囊底色/箭头60%，文字恢复100%
        const bool lutOnV = m_lutOn && m_lut.isValid();
        const QString lutCap = lutOnV ? m_lut.name() : U("原生");
        const QString guide = U("滑动调节质感");
        const int capY = 6, capH = 26, pad = 24, gap = 6, capMaxW = 200, arrowH = 10, arrowGap = 4;   // 2026-12-23：方向箭头高20→10px（缩小一半，至少小四分之二）
        static const QImage gArrowL0(QString::fromLatin1(":/arrow_left_gray.png"));    // 复用拍摄参数调节界面同款方向图标
        static const QImage gArrowR0(QString::fromLatin1(":/arrow_right_gray.png"));
        static const QImage gArrowL = lightGrayArrow(gArrowL0);                         // 2026-12-23：以浅灰色显示
        static const QImage gArrowR = lightGrayArrow(gArrowR0);
        const int awL = gArrowL.isNull() ? 8 : arrowH * gArrowL.width() / gArrowL.height();
        const int awR = gArrowR.isNull() ? 8 : arrowH * gArrowR.width() / gArrowR.height();
        const QFontMetrics fmCap(fntForText(13, true, lutCap), p.device());
        const QRect capInk = fmCap.tightBoundingRect(lutCap);
        const int lutInkW = capInk.isEmpty() ? fmCap.width(lutCap) : capInk.width();   // 2026-12-23：胶囊宽按真实墨迹bbox宽，非advance
        int w1 = qMin(capMaxW, lutInkW + pad); if (w1 < 48) w1 = 48;
        const QFontMetrics fmGuide(fntForText(13, true, guide), p.device());
        const QRect guideInk = fmGuide.tightBoundingRect(guide);
        const int giw = guideInk.isEmpty() ? fmGuide.width(guide) : guideInk.width();   // 墨迹bbox宽；箭头/文字/胶囊都围绕它对称分配
        const int w2 = giw + awL + awR + arrowGap * 2 + 20;   // 提示胶囊：左右各10px+箭头+4px+墨迹文字+4px+箭头+10px
        if (portrait()) w1=qBound(48,w1,qMax(48,344-gap-w2));
        const int x1 = 8, x2 = x1 + w1 + gap;
        p.save(); p.setRenderHint(QPainter::Antialiasing, true); p.setPen(Qt::NoPen);   // 无白边
        p.setBrush(QColor(0x2A, 0x2A, 0x2A));   // 2026-12-23：深灰胶囊按钮 + 金色文字
        p.drawRoundedRect(QRectF(x1, capY, w1, capH), capH / 2.0, capH / 2.0);
        p.drawRoundedRect(QRectF(x2, capY, w2, capH), capH / 2.0, capH / 2.0);
        p.restore();
        // 箭头图标属于按钮图形：在50%透明度下绘制；文字在恢复100%后再绘制。
        const int ay = capY + (capH - arrowH) / 2;
        p.save(); p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        if (!gArrowL.isNull()) p.drawImage(QRect(x2 + 10, ay, awL, arrowH), gArrowL);
        if (!gArrowR.isNull()) p.drawImage(QRect(x2 + w2 - 10 - awR, ay, awR, arrowH), gArrowR);
        p.restore();
        p.restore();   // 底色/箭头60%结束；下面所有文字100%
        p.save(); p.setOpacity(1.0);   // 2026-12-23：文字显式强制100%不透明（LUT名/跑马灯/滑动调节质感），杜绝任何继承透明度
        const bool longName = lutInkW > w1 - pad;
        if (longName) {
            const QRect mr(x1 + 12, capY, w1 - 24, capH);
            p.save(); p.setClipRect(mr, Qt::IntersectClip);
            const QFont mf = fntForText(13, true, lutCap); p.setFont(mf); p.setPen(kYellow);
            const QFontMetrics mfm(mf, p.device());
            const int tw = mfm.width(lutCap); const int period = tw + 30;
            QRect mbr = mfm.tightBoundingRect(lutCap); if (mbr.isEmpty()) mbr = mfm.boundingRect(lutCap);
            const int by = mr.top() + (mr.height() - mbr.height() + 1) / 2 - mbr.top();
            if (period > 4) for (int xx = mr.left() - (m_lutMarq % period); xx < mr.right(); xx += period) uiInk(p,QPoint(xx, by), lutCap);
            p.restore();
        } else txtInkCentered(p, QRect(x1 + 12, capY, w1 - 24, capH), lutCap, 13, true, kYellow);
        // 2026-12-23：取消三连叠加假描粗；恢复字体自身的 bold（txtInkCentered→fntForText(13,true,guide)），仍13px金色100%
        txtInkCentered(p, QRect(x2 + 10 + awL + arrowGap, capY, giw, capH), guide, 13, true, kYellow);   // 文字矩形=墨迹bbox宽；左右箭头距墨迹各4px、外缘各10px完全对称
        if (m_fg) {
            if (!zoomView && longName && !(m_devBusy && !m_restore0Pending) && !m_devConfirmWait && !m_devFade) { if (!m_lutMarqT->isActive()) m_lutMarqT->start(); }
            else if (m_lutMarqT->isActive()) m_lutMarqT->stop();
        }
        p.restore();   // 文字100%绘制状态结束
        p.restore();
    } else if (m_lutMarqT->isActive()) m_lutMarqT->stop();
    // 转圈与1.2秒渐显同步，最多允许超半秒；仅首轮“照片冲洗中”转圈受限（NR重冲洗/确认保存仍正常显示）
    const qint64 spinNow = QDateTime::currentMSecsSinceEpoch();
    const bool spinCapped = (!m_devRefine && !m_restore0AfterFinal && m_devFadeS > 0 && (spinNow - m_devFadeS > m_devFadeDur + 500));
    if (m_devConfirmWait || (m_devBusy && !m_restore0Pending && !spinCapped)) {
        // r28：m_devBusy=预览管线中（stage<2）；m_devConfirmWait=已点确定、等后台定稿完就离开
        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        // 用户要求：转圈框显示在图片（480x360）正中央；框中心(240,180) → x=240-85, y=180-27
        if (tall) p.translate(-60,60);
        const QRectF box(155, 153, 170, 54);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(20, 20, 20, 200));
        p.drawRoundedRect(box, 14, 14);
        if (!omitArc) drawDevWaitArc(p,m_devAnimClock);
        txt(p, QRect(211, 153, 108, 54), Qt::AlignLeft | Qt::AlignVCenter, m_devConfirmWait ? U("保存高清成片…") : U("照片冲洗中…"), 13, true, kCream);
        p.restore();
    }
    // 2026-12-23 新交互：平时隐藏滑块；整个4:3图片横向滑动触发NR时才显示，位置在图片水平中心线sy=180，松手即隐藏。
    if (!zoomView && m_pressId == 32) {
        const int sx0=tall?26:40, sx1=tall?334:440, sy=tall?240:180;
        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 150));
        p.drawRoundedRect(QRectF(sx0, sy - 6, sx1 - sx0, 12), 6, 6);
        const int dispNr = m_devDragNr;
        const int kx = sx0 + (dispNr + 50) * (sx1 - sx0) / 100;    // 当前生效档：−50→40, 0→240, +50→440
        const bool npulse = (m_nrTick.isValid() && m_nrTick.elapsed() < 120);
        p.setPen(QPen(QColor(0x8A, 0x6D, 0x1F), 2.0));
        p.setBrush(npulse ? QColor(0xFF, 0xE8, 0x8A) : QColor(0xD4, 0xAF, 0x37));
        p.drawEllipse(QRectF(kx - 16, sy - 16, 32, 32));
        p.restore();
        // r40：两端都从 0 开始计数（显示绝对值 0..50，不再带负号）
        const QString nvs = QString::number(qAbs(dispNr));
        // r94：和画面调节滑块的数字对齐 —— 16px 粗体 + 36×36；2026-12-23：与三个画面调节滑块统一按真实墨迹包围盒居中（紧致包围盒，不是行框）
        txtInkCentered(p, QRect(kx - 18, sy - 18, 36, 36), nvs, 16, true, kInk);
    }
    // Qt may union this tick with a button or full-page update. Skip off-screen
    // controls only when the actual painter clip is exactly the complete photo.
    if (m_devFade && m_devShowLut && !m_devCancel && !m_devDiscardPending &&
        m_msg.isEmpty() && m_devOut.isEmpty() && p.hasClipping() && p.clipRegion()==QRegion(img))
        return;
    // 右侧按钮列（整体左移 3px、间距收紧、视觉均匀）：对比 / 三个保留选项（单选高亮）+ 底部确定/取消圆钮
    // A picture-only repaint cannot reach these buttons. Keep the live
    // overlay, toast and frame accounting below, even when controls are clipped.
    if (!nativeRaster || !p.hasClipping() || p.clipRegion().intersects(controlsArea)) {
        const QRect tb=tall?UprightUi::compare():QRect(489,12,140,50);
        if (devButtonsReady() || m_restore0AfterFinal) { plateAmber(p, tb, false, 12, QColor(0, 0, 0, 0));   // r91：无白边，正常不透明度
            // r114：主文字「当前成片/当前原片」在按钮内居中（和原来单行一样，不和小字捆绑居中）；
            //       小字「点击看原片/点击看成片」在四个字下方水平居中即可
            {
                const QString mainT = m_devShowLut ? U("当前成片") : U("当前原片");
                const QString subT  = m_devShowLut ? U("点 击 看 原 片") : U("点 击 看 成 片");   // r115：字与字之间空一个字符
                // 2026-12-23：大字(18)+小字(11)视为一个整体：两行真实墨迹包围盒合成总墨迹盒，在按钮tb内横纵居中（行间墨迹空隙2px）。
                const QFont cmF1 = fntForText(18, false, mainT), cmF2 = fntForText(10, false, subT);
                const QFontMetrics cmM1(cmF1, p.device()), cmM2(cmF2, p.device());
                QRect cmB1 = cmM1.tightBoundingRect(mainT); if (cmB1.isEmpty()) cmB1 = cmM1.boundingRect(mainT);
                QRect cmB2 = cmM2.tightBoundingRect(subT); if (cmB2.isEmpty()) cmB2 = cmM2.boundingRect(subT);
                const int cmGap = 2, cmTotalH = cmB1.height() + cmGap + cmB2.height();
                const int cmTop = tb.top() + (tb.height() - cmTotalH) / 2;
                p.save();
                p.setFont(cmF1); p.setPen(kInk);
                uiInk(p,QPoint(tb.left() + (tb.width() - cmB1.width()) / 2 - cmB1.left(), cmTop - cmB1.top()), mainT);
                p.setFont(cmF2); p.setPen(QColor(0x46, 0x3C, 0x18));
                uiInk(p,QPoint(tb.left() + (tb.width() - cmB2.width()) / 2 - cmB2.left(), cmTop + cmB1.height() + cmGap - cmB2.top()), subT);
                p.restore();
            } }
        else { plate(p, tb, false, 12, QColor(0, 0, 0, 0)); txtInkCentered(p, tb, U("点击切换"), 18, true, kDim); }   // 2026-12-23：与其它三按钮一致17px粗体   // 冲洗中：按原逻辑变暗
        static const char *choiceName[3] = { "全部保留", "仅存成片", "仅存原片" };
        for (int i = 0; i < 3; i++) {
            const QRect cb=tall?UprightUi::choice(i):QRect(489,80+i*68,140,50);
            if (devButtonsReady()) { if (m_devChoice == i) plateAmber(p, cb, false, 12, QColor(0, 0, 0, 0)); else plate(p, cb, false, 12, QColor(0, 0, 0, 0));
                txtInkCentered(p, cb, U(choiceName[i]), 18, true, m_devChoice == i ? kInk : kCream); }
            else { plate(p, cb, false, 12, QColor(0, 0, 0, 0)); txtInkCentered(p, cb, U(choiceName[i]), 18, true, kDim); }   // 冲洗中：按原逻辑置灰
        }
        // 底部两个图标按钮（r11）：用户提供的 确定.svg / 取消.svg —— 已去背景灰块（只留图标本体：圆环+勾/叉），
        // 统一金色（主色调）；以原按钮中心居中、大小 60→56（缩小 4px）。
        { const QRectF ob=tall?QRectF(UprightUi::accept().adjusted(2,2,-2,-2)):QRectF(493,286,56,56);               // 原确定钮 (491,284,60,60) 中心 (521,314) 不变
          static const QImage ic(QString::fromLatin1(":/ok_icon.png"));   // r43：静态缓存（原来每帧解码 PNG）
          if (!ic.isNull()) {
              p.save();
              if (!devButtonsReady()) p.setOpacity(0.35);      // 冲洗中：置暗（r19：预览就绪即正常亮起）
              p.setRenderHint(QPainter::SmoothPixmapTransform, true);
              p.drawImage(ob, ic);
              p.restore();
          } }
        { const QRectF cb2=tall?QRectF(UprightUi::cancel().adjusted(2,2,-2,-2)):QRectF(571,286,56,56);              // 原取消钮 (569,284,60,60) 中心 (599,314) 不变
          static const QImage ic(QString::fromLatin1(":/cancel_icon.png"));   // r43：静态缓存
          if (!ic.isNull()) {
              p.save();
              if (!devButtonsReady() && !devCancelAllowed()) p.setOpacity(0.35);   // 原片落盘后的忙碌/等定稿期允许点取消，图标保持正常亮度
              p.setRenderHint(QPainter::SmoothPixmapTransform, true);
              p.drawImage(cb2, ic);
              p.restore();
          } }
    }
    // 「全部不保留」读秒确认覆盖层（紧凑圆角面板；除按钮外的三段内容垂直均匀分布）
    if (m_devCancel) {
        if (!m_cancelSec || g_rspT0) m_waitFrame.panelAt=QDateTime::currentMSecsSinceEpoch();
        p.fillRect(screen, QColor(10, 10, 10, 215));
        p.save(); if (tall) p.translate(-140,140);
        showDiscardPanel(p,m_cancelPanel,m_cancelSec);
        p.restore();
    }
    if (tall) { p.save(); p.translate(-140,140); }
    if (m_devDiscardPending) drawGalleryToast(p, U("正在删除…"));   // 2026-12-25：等 worker/重试期间持续显示，不受 m_msg 4秒计时影响
    else if (m_msg.isEmpty() && !m_devCancel && !m_devOut.isEmpty()
             && m_devOutNr == 0 && m_devFinalNr != 0 && m_nr != 0 && !m_devNrZeroActive)
        drawGalleryToast(p, U("质感未应用，请重试或选0档"));
    else if (!m_devCancel) drawGalleryToast(p, m_msg);
    if (tall) p.restore();
    // Count completed picture paints, not timer callbacks or a cached waiting page.
    if (!omitArc && m_dz.fitFrames>=0) {
        const int elapsed=int(m_dz.sample.elapsed());
        const bool button=m_dz.mode==DevZoomGesture::Legacy && m_dz.button.key>=1 && m_dz.button.key<=4;
        if (!m_dz.returningToFit() || elapsed<m_dz.fitLast ||
            (!m_dz.active && m_dz.zoom!=1) || (!button && m_dz.mode!=DevZoomGesture::Idle)) {
            m_dz.fitFrames=-1;
            if (m_zoomPath.kind==5) m_zoomPath.kind=0;
        } else if (!p.hasClipping() || p.clipRegion().boundingRect().contains(img)) {
            const int gap=m_dz.fitFrames ? elapsed-m_dz.fitLast : 0;
            if (!m_dz.fitFrames) m_dz.fitFirst=elapsed;
            if (m_zoomPath.kind==5) m_zoomPath.note(QRectF(m_dz.pan,QSizeF(0,0)),m_dz.zoom);
            ++m_dz.fitFrames; m_dz.fitLast=elapsed; m_dz.fitGap=qMax(m_dz.fitGap,gap);
            if (!m_dz.active) {
                GLOG(QString("DEV fit end frames=%1 firstMs=%2 maxGapMs=%3 lastGapMs=%4 totalMs=%5")
                    .arg(m_dz.fitFrames).arg(m_dz.fitFirst).arg(m_dz.fitGap).arg(gap).arg(elapsed));
                if (m_zoomPath.kind==5) {
                    GLOG(QString("DEV fit ms/z100/panX/panY")+m_zoomPath.report());
                    m_zoomPath.kind=0;
                }
                m_dz.fitFrames=-1;
            }
        }
    }
    // U25：冲洗页删除/保存失败提示（m_msg 4秒计时）
}

