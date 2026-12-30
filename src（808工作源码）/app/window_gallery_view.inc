// beta：素材库内的操作结果提示（保存成功/失败等）；原 m_msg 只由主界面 drawOverlays 绘制，素材库单图/网格也要可见。
static void drawGalleryToast(QPainter &p, const QString &msg)
{
    if (msg.isEmpty()) return;
    // 用户要求：“正在删除…”等状态提示显示在屏幕正中间，金色字
    const int maxW=g_uiTall?340:470;
    int px=18;
    while (px>14 && QFontMetrics(fntForText(px,false,msg)).width(msg)>maxW-24) --px;
    const QFont face=fntForText(px,false,msg);
    const QFontMetrics fm(face);
    const int w=qMin(maxW,fm.width(msg)+44);
    const bool split=fm.width(msg)>w-24;
    const int h=split?60:44;
    const QRect r((640-w)/2,180-h/2,w,h);
    plate(p,r,false,14);
    if (!split) { txtInkCenteredFont(p,r,msg,face,kYellow); return; }
    // Avoid rotated, synthetic bold wrapping. Measure both lines with the actual font.
    int mid=msg.size()/2;
    while (mid>1 && fm.width(msg.left(mid))>w-24) --mid;
    while (mid+1<msg.size() && fm.width(msg.mid(mid))>w-24 &&
           fm.width(msg.left(mid+1))<=w-24) ++mid;
    const QRect line(r.x(),r.y()+8,w,22);
    txtInkCenteredFont(p,line,msg.left(mid).trimmed(),face,kYellow);
    txtInkCenteredFont(p,line.translated(0,22),fm.elidedText(msg.mid(mid).trimmed(),Qt::ElideRight,w-24),face,kYellow);
}

// 2026-12-23：相框内图等比cover源裁切（填满灰区，无下方空隙；不拉伸）
static QRect galleryCoverSourceRect(const QSize &sz, const QSize &dst)
{
    if (sz.width() <= 0 || sz.height() <= 0 || dst.width() <= 0 || dst.height() <= 0) return QRect();
    const qreal da = (qreal)dst.width() / (qreal)dst.height();
    QRect sr(0, 0, sz.width(), sz.height());
    if ((qreal)sz.width() / (qreal)sz.height() > da) { const int sw = qMax(1, (int)qRound(sz.height() * da)); sr = QRect((sz.width() - sw) / 2, 0, sw, sz.height()); }
    else { const int sh = qMax(1, (int)qRound(sz.width() / da)); sr = QRect(0, (sz.height() - sh) / 2, sz.width(), sh); }
    return sr;
}

// 2026-12-23：素材库胶片相框：资源只解码/缩放一次，静态QImage复用（196×185，约145KB），所有卡片共享，减少内存与逐帧缩放。
static const QImage &galleryFrameCard()
{
    static QImage img;
    static bool tried = false;
    if (!tried) {
        tried = true;
        QImage src(QString::fromLatin1(":/gallery_frame.png"));
        if (!src.isNull()) {
            if (src.width() == 196 && src.height() == 185) img = src.convertToFormat(QImage::Format_ARGB32_Premultiplied);   // 使用 808 原相框按同一 Qt 算法预生成的像素，保留原图回退
            else img = src.scaled(196, 185, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32_Premultiplied);
        }
    }
    return img;
}

// 竖屏单图标题避开右侧两个操作。返回、关闭和保存仍使用原有状态。
// Cache the final opaque raster at native orientation. No font lookup / scaling / rotation on a hit.
struct GalleryCard {
    QString path;
    qint64 imageKey;
    bool bad;
    int turn;
    QImage layer;
    GalleryCard() : imageKey(0), bad(false), turn(0) {}
};
static GalleryCard *galleryCards()
{
    static GalleryCard cache[12];
    return cache;
}
static void clearGalleryCards()
{
    GalleryCard *cache = galleryCards();
    for (int i=0;i<12;++i) cache[i]=GalleryCard();
}
#ifdef PCAM_TARGET_N8
static QImage galleryGridDisp(const QImage &th, const QSize &dst)
{
    const QRect sr=galleryCoverSourceRect(th.size(),dst);
    if (!sr.isValid()) return QImage();
    return th.copy(sr).scaled(dst,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
}
#endif
static void galleryGridName(QPainter &p, const QRect &card, const QString &path, bool tall)
{
    // Keep embedded dots and the distinguishing end of long camera filenames.
    const QString nm=QFileInfo(path).completeBaseName();
    const int px=tall ? 13 : 12;
    const QFont font=fntForText(px,!tall,nm);
    const QRect area=card.adjusted(4,card.height()-(tall?15:18),-4,0);
    const QString shown=QFontMetrics(font).elidedText(nm,Qt::ElideMiddle,area.width()-6);
    p.save(); p.setClipRect(area,Qt::IntersectClip);
    txtInkCenteredFont(p,area,shown,font,QColor(0xe8,0xbd,0x53,173));  // filenames only, 68% opacity
    p.restore();
}
static void galleryCardPaint(QPainter &p, const GalleryLayout &g, const QRect &card, const QImage &frame,
                             const QImage &th, const QString &path, bool bad)
{
    if (!frame.isNull()) p.drawImage(card.topLeft(),frame);
    const QRect inner = g.photo(card);
    if (!th.isNull()) {
#ifdef PCAM_TARGET_N8
        const QImage thd = galleryGridDisp(th, inner.size());
        if (!thd.isNull()) p.drawImage(inner.topLeft(),thd);
        else
#endif
        {
            p.save(); p.setRenderHint(QPainter::SmoothPixmapTransform,true);
            p.drawImage(inner, th, galleryCoverSourceRect(th.size(),inner.size())); p.restore();
        }
    } else if (bad) txtInkCentered(p,inner,U("无法预览"),11,true,kDim);
    galleryGridName(p,card,path,g.tall);
}

// Qt 4 renders the styled vertical handle with its classic slider control.
// Sample just the handle using the native extent and palette, without
// creating a hidden widget or polishing a style sheet in the first paint.
static QImage galleryThumbStamp()
{
    const int rawExtent=QApplication::style()->pixelMetric(QStyle::PM_ScrollBarExtent);
    // Only the widget width was clamped. Its two end buttons still used
    // the unmodified theme metric when computing the available track.
    if (rawExtent<0 || rawExtent>216/2-16) return QImage();
    const int extent=qBound(8,rawExtent,28);
    QStyleOptionSlider opt;
    opt.orientation=Qt::Vertical;
    opt.minimum=0; opt.maximum=100; opt.pageStep=100;
    opt.sliderPosition=opt.sliderValue=50;
    opt.state=QStyle::State_Enabled|QStyle::State_Active;
    opt.palette=QApplication::palette("QScrollBar");
    opt.palette.setColor(QPalette::Button,QColor(21,22,25));
    // The reference track is 216 px high. Its page and range are equal.
    opt.rect=QRect(0,0,extent,216/2-rawExtent);
    QImage img(opt.rect.size(),QImage::Format_RGB32);
    if (img.isNull()) return QImage();
    img.fill(qRgb(21,22,25));
    QWindowsStyle style;
    QPainter brush(&img);
    style.drawControl(QStyle::CE_ScrollBarSlider,&opt,&brush);
    brush.end();
    return img.scaledToWidth(6,Qt::SmoothTransformation);
}

static void drawGridThumb(QPainter &p,const QRect &box)
{
    if (box.width()!=6 || box.height()<16) return;
    static QImage skin,stamp;
    static bool tried=false;
    if (!tried) {
        tried=true;
        stamp=galleryThumbStamp();
        // Lift the theme by at most six levels once, keeping its relief and hue.
        if (stamp.format()==QImage::Format_RGB32 || stamp.format()==QImage::Format_ARGB32_Premultiplied) {
            for (int y=0;y<stamp.height();++y) {
                QRgb *row=reinterpret_cast<QRgb *>(stamp.scanLine(y));
                for (int x=0;x<stamp.width();++x) {
                    const QRgb px=row[x];
                    const int lift=qMin(6,qAlpha(px)-qMax(qRed(px),qMax(qGreen(px),qBlue(px))));
                    row[x]=qRgba(qRed(px)+lift,qGreen(px)+lift,qBlue(px)+lift,qAlpha(px));
                }
            }
        }
    }
    if (skin.size()!=box.size()) {
        QImage img(box.size(),QImage::Format_RGB32);
        if (img.isNull()) {
            p.fillRect(box.adjusted(1,1,-1,-1),QColor(49,49,49));
            return;
        }
        if (stamp.width()!=6 || stamp.height()<16) {
            // A broken theme must not prevent dragging or drawing the list.
            img.fill(qRgb(49,49,49));
        } else {
            // Reuse both bevels unchanged. Copy the middle without a second
            // horizontal rescale or a separate track.
            QPainter copy(&img);
            copy.drawImage(QPoint(0,0),stamp,QRect(0,0,6,6));
            copy.drawImage(img.rect().adjusted(0,6,0,-6),stamp,stamp.rect().adjusted(0,6,0,-6));
            copy.drawImage(QPoint(0,img.height()-6),stamp,QRect(0,stamp.height()-6,6,6));
            copy.end();
        }
        skin=img;
    }
    p.drawImage(box.topLeft(),skin);
}

static void galleryHeader(QPainter &p, const GalleryLayout &g, const QString &title, bool back, bool single, bool picking)
{
    if (!g.tall) { header(p, title, back, false); return; }
    header(p, QString(), back, false);
    const QRect label = !single ? QRect(0, 0, g.w, 46) : QRect(60, 0, (picking ? g.action().x() : g.color().x()) - 64, 46);
    QString shown = title;
    int px = 17;
    if (single && QFontMetrics(fntForText(px, true, shown)).width(shown) > label.width()) shown.remove(' ');
    while (px > 11 && QFontMetrics(fntForText(px, true, shown)).width(shown) > label.width()) --px;
    p.save(); p.setClipRect(label, Qt::IntersectClip);
    txtInkCentered(p, label, QFontMetrics(fntForText(px, true, shown)).elidedText(shown, Qt::ElideMiddle, label.width()), px, true, kCream);
    p.restore();
}

static void galleryMessage(QPainter &p, const GalleryLayout &g, const QString &msg, bool arrows=false)
{
    if (!g.tall) { drawGalleryToast(p, msg); return; }
    if (msg.isEmpty()) return;
    const QFontMetrics fm(fntForText(16, true, msg));
    const int w = qMin(arrows ? g.w - 116 : g.w - 20, fm.width(msg) + 32);
    const QRect r((g.w - w) / 2, (g.h - 44) / 2, w, 44);
    plate(p, r, false, 14);
    txt(p, r, Qt::AlignCenter, fm.elidedText(msg, Qt::ElideMiddle, w - 16), 16, true, kYellow);
}

static QRect galMotionBox(const QRectF &v)
{
    const int x=qRound(v.left()),y=qRound(v.top());
    return QRect(x,y,qRound(v.right())-x,qRound(v.bottom())-y);
}

static bool galUsesStrips(const QTransform &world,int depth)
{
    return world.m12()!=0 || (world.isIdentity() && depth==16);
}

// GCCE may miscompile a four-way scatter with a negative stride. Reverse
// the source index table once. Every store now advances by a positive stride.
#ifdef __GNUC__
__attribute__((noinline))
#endif
static void galSampleRow(QRgb *out,const QRgb *src,const ushort *xs,int w,int stride)
{
    for (int i=0;i<w;++i) {
#if defined(__GNUC__) && defined(__arm__) && !defined(__thumb__)
        if (i+8<w) __builtin_prefetch(src+xs[i+8],0,1);
#endif
        out[i*stride]=src[xs[i]];
    }
}

// During a rotated return, Qt's general transform visits the full-size
// image down its columns. Read the same nearest pixels in scanline order
// and rotate only a narrow unscaled strip. The 1x frame stays on Qt smooth.
static bool galMotionPixels(QPainter &p,const QImage &source,const QRectF &dr,const QRectF &vis,int *blit)
{
    if (source.format()!=QImage::Format_RGB32 || source.width()>16384 || source.height()>16384 ||
        source.width()<1 || source.height()<1 || dr.isEmpty() || vis.isEmpty()) return false;
    const QTransform world=p.worldTransform();
    const int turn=world==QTransform(0,-1,1,0,0,360) ? -1 : world==QTransform(0,1,-1,0,640,0) ? 1 : 0;
    // With no rotation or depth conversion Qt blits straight to the
    // backbuffer. A second strip pass is slower on the 808 in that case.
    if (!turn && (!world.isIdentity() || !p.device() || p.device()->depth()!=16)) return false;
    const QRect box=galMotionBox(vis);
    const int left=box.x(),top=box.y(),w=box.width(),h=box.height();
    if (w<=0 || h<=0 || w>640 || h>640) return false;
    const qreal dx=source.width()/dr.width(),dy=source.height()/dr.height();
    const int xmax=source.width()-1,ymax=source.height()-1;
    ushort xs[640];
    for (int i=0;i<w;++i) xs[turn<0 ? w-1-i : i]=ushort(qBound(0,int((left+0.5+i-dr.left())*dx),xmax));
    QImage strip;
    const int lines=qMin(h,16);
    try { strip=QImage(turn ? lines:w,turn ? w:lines,QImage::Format_RGB32); } catch (...) { return false; }
    if (strip.isNull()) return false;
    if (turn) { p.save(); p.setWorldTransform(QTransform()); }
    for (int y=0;y<h;y+=lines) {
        QRgb *dst=strip.isDetached() ? reinterpret_cast<QRgb *>(strip.bits()) : 0;
        if (!dst) { if (turn) p.restore(); return false; }
        const int n=qMin(lines,h-y);
        for (int j=0;j<n;++j) {
            const int sy=qBound(0,int((top+0.5+y+j-dr.top())*dy),ymax);
            const QRgb *src=reinterpret_cast<const QRgb *>(source.constScanLine(sy));
            QRgb *out=dst+(turn<0 ? j : turn>0 ? lines-1-j : j*w);
            galSampleRow(out,src,xs,w,turn ? lines : 1);
        }
#ifdef Q_OS_SYMBIAN
        const TUint32 start=blit ? User::FastCounter() : 0;
#else
        Q_UNUSED(blit);
#endif
        if (turn) p.drawImage(world.mapRect(QRect(left,top+y,w,n)).topLeft(),strip,QRect(turn>0 ? lines-n : 0,0,n,w));
        else p.drawImage(QPoint(left,top+y),strip,QRect(0,0,w,n));
#ifdef Q_OS_SYMBIAN
        if (blit) {
            const TUint32 end=User::FastCounter();
            *blit+=qMin(TUint32(end-start),TUint32(start-end));
        }
#endif
    }
    if (turn) p.restore();
    return true;
}

// One first-tap budget. No file access, no adjacent photo, no work on
// the second tap. Each poll draws at most one band from the active image.
bool PCamWindow::prepareGalleryStart()
{
    PcamPhoto::FirstPaint &f=m_photo.first;
    if (!m_fg || m_surf!=SGallery || m_ui.travel || m_galFitW<=0 || m_galFitH<=0 ||
        m_galZoom<1 || (m_galZoom>1 && m_galZoom<=1.01)) return false;
    const QImage &im=m_photo.visible();
    if (im.format()!=QImage::Format_RGB32) return false;
    const bool back=m_galZoom>1;
    const bool tall=portrait();
    const QTransform world=m_ui.transform();
    qreal z; QPointF pan;
    galStep(m_galZoom,back?1:2,back?m_galPan:QPointF(),QPointF(),220,zoomFirstStep(),tall,z,pan);
    const QRectF dr=galPlacement(z,tall,m_galFitW,m_galFitH,pan);
    const QRectF vis=dr.intersected(QRectF(galViewArea(z,tall)));
    const int depth=m_photo.motionDepth(back);
    const bool strips=galUsesStrips(world,depth);
    const QRect box=strips ? galMotionBox(vis) : vis.toAlignedRect();
    if (box.isEmpty() || !QRect(0,0,640,360).contains(world.mapRect(box))) return false;
    GosClock cost; cost.start();
    if (!f.matches(im,world,dr,box)) {
        f.reset();
        if (!f.reserve(depth)) return false;
        f.alloc=int(cost.elapsed());
        f.key=im.cacheKey(); f.world=world; f.rect=dr; f.box=box;
    }
    const QRect band(box.x(),box.y()+f.rows,box.width(),qMin(f.rows ? (tall?128:72) : 40,box.height()-f.rows));
    QPainter out(&f.pixels);
    if (!out.isActive()) return false;
    out.setWorldTransform(world);
    if (strips) {
        if (!galMotionPixels(out,im,dr,QRectF(band),0)) return false;
    } else {
        out.setClipRect(band);
        out.fillRect(band,QColor(0x2A,0x2A,0x2A));
        out.drawImage(vis,im,PcamPhoto::cropFor(im,dr,vis));
    }
    if (!out.end()) return false;
    f.rows+=band.height();
    const int ms=int(cost.elapsed());
    f.work+=ms; f.peak=qMax(f.peak,ms);
    return true;
}

static bool galUseStart(QPainter &p,PcamPhoto::FirstPaint &f,const QImage &im,const QRectF &dr,const QRectF &vis)
{
    if (f.rows<=0 || f.used || f.pixels.isNull() || !p.device() ||
        f.pixels.depth()!=p.device()->depth()) return false;
    const QTransform world=p.worldTransform();
    const bool strips=galUsesStrips(world,f.pixels.depth());
    const QRect box=strips ? galMotionBox(vis) : vis.toAlignedRect();
    if (f.rows>box.height() || !f.matches(im,world,dr,box)) return false;
    // A fast second tap can arrive between bands. Copy only completed
    // rows, with the same mapping and rounding as prepareGalleryStart().
    const QRect target=world.mapRect(QRect(box.topLeft(),QSize(box.width(),f.rows)));
    if (!f.pixels.rect().contains(target)) return false;
    if (f.rows<box.height()) {
        const QRect rest=box.adjusted(0,f.rows,0,0);
        if (strips) {
            if (!galMotionPixels(p,im,dr,QRectF(rest),0)) return false;
        } else {
            p.save();
            p.setClipRect(rest,Qt::IntersectClip);
            p.drawImage(vis,im,PcamPhoto::cropFor(im,dr,vis));
            p.restore();
        }
    }
    p.save(); p.setWorldTransform(QTransform());
    p.drawImage(target.topLeft(),f.pixels,target);
    p.restore();
    f.used=true;
    return true;
}

void PCamWindow::drawGallery(QPainter &p)
{
    const bool track=m_galFitPaint.row>=0;
    const bool present=m_galPresent.isValid();
    const GosClock &phase=track ? m_galZoomAnimClock : m_galPresent;
    const int enter=track || present ? int(phase.elapsed()) : 0;
    const int waited=present ? int(m_galPresent.elapsed()) : 0;
    int before=enter,after=enter,blit=0;
    const GalleryLayout g(portrait());
    const bool single=m_galView>=0 && m_galView<m_galFiles.size();
    // Only a successful save follows one photo. Retire it on inspection or
    // navigation, without silencing errors or losing it during the rescan.
    if (!m_gallerySavedPath.isEmpty() && !m_msg.isEmpty() &&
        (single ? (m_galFiles.at(m_galView)!=m_gallerySavedPath || m_galZoom>1.01 ||
                   m_galFullBad.contains(m_galView)) : m_galReopenPath.isEmpty())) {
        m_msg.clear();
        m_gallerySavedPath.clear();
    }
    const QImage *view=single && m_photo.ready() ? &m_photo.visible() : 0;
    QImage galThumbFallback;
    if (single && !view && !m_photo.waitingForCard() && !m_galFullBad.contains(m_galView)) {
        galThumbFallback=m_galThumbs.value(m_galFiles.at(m_galView));
        if (galThumbFallback.isNull()) galThumbFallback=m_galQuickTiles.value(m_galFiles.at(m_galView)).second;
        if (!galThumbFallback.isNull()) view=&galThumbFallback;
    }
    // The saved tile is also the index's revision check. Never show an
    // encoder buffer once the card has been rejected or the file is ready.
    const bool rendered=view && !m_photo.ready() && !m_photo.rendered().image.isNull();
    if (single && !view) m_photo.noFrame();
    const qreal controlsZoom=view ? m_galZoom : qreal(1);
    const bool deferGalFill = single &&
        m_galZoomIdx == m_galView && m_galZoom >= 1.50 &&
        view!=0;
    // Keep the grid gutters and the film perforations on the same near-black
    // matte. The single-image surround stays at its original brightness.
    if (!deferGalFill) p.fillRect(g.screen(), !single
        ? QColor(0x18,0x18,0x18) : QColor(0x2A,0x2A,0x2A));
    if (single) {

        // 放大时顶栏随 m_galZoom 自动向上滑出隐藏；缩回 1.0× 才重新出现。
        const int hoff = galHeaderOff(controlsZoom);
        if (hoff < 46) {
            p.save();
            if (hoff > 0) { p.setClipRect(QRect(0, 0, g.w, 46)); p.translate(0, -hoff); }
            galleryHeader(p, g, QString("%1 / %2").arg(m_galView + 1).arg(m_galFiles.size()), !m_lutPickSaving, true, m_lutPickGallery);   // 素材库旧黄线删除，只在内容后重画顶栏同层实色线   // beta：顶栏正中（原“素材库”标题位）恢复显示【当前张/总张数】；路径/名称在图片下方；保存中返回键变灰
            p.restore();
        }
    } else if (!p.hasClipping() || p.clipRegion().boundingRect().intersects(QRect(0,0,g.w,46))) {
        galleryHeader(p, g, U("素材库"), !m_lutPickSaving, false, false);   // 素材库旧黄线删除，只在内容后重画顶栏同层实色线   // beta：目标单图异常缺失时网格兜底显示保存中锁态（返回键变灰）
    }
    if (single) {
        bool fitHit=false,reportPath=false;
        if (view) {
            // A full image can replace a rounded tile during the return.
            // Draw the new pixels immediately without moving its anchor.
            const bool galAnimating = m_galZoomAnimT && m_galZoomAnimT->isActive();
            const bool returning = galAnimating && m_galZoomAnimDur==220 && m_galZoomAnimTo==1;
            if (m_galFitW<=0 || m_galFitH<=0 || (!m_galPinching && !returning)) {
                const QSize source=m_photo.ready() ? m_photo.base().source :
                    rendered ? m_photo.rendered().source : view->size();
                const QSize fit=PcamPhoto::fitted(source,g.fit());
                m_galFitW=qMax(1,fit.width()); m_galFitH=qMax(1,fit.height());
            }
            const bool zoomFree = m_galPinching || galAnimating;
            if (m_galZoom < (zoomFree ? 0.90 : 1.0)) m_galZoom = zoomFree ? 0.90 : 1.0;
            if (m_galZoom > (zoomFree ? 10.5 : 10.0)) m_galZoom = zoomFree ? 10.5 : 10.0;   // 捏合/回弹动画允许轻微越界，结束后夹回1..10
            const qreal dw = m_galFitW * m_galZoom, dh = m_galFitH * m_galZoom;
            const QRect gv = galViewArea(m_galZoom, portrait());
            const QRectF dr=galPlacement(m_galZoom,portrait(),m_galFitW,m_galFitH,m_galPan);
            const bool galGesture = m_galPinching || m_touchScr || m_galFling || galAnimating;
            if (m_photo.ready() && m_galZoom>1.01 && !returning) {
                const QRect home=galViewArea(1,portrait());
                m_photo.planFit(p,QRectF((home.width()-m_galFitW)*0.5,home.top()+(home.height()-m_galFitH)*0.5,
                                         m_galFitW,m_galFitH));
                if (!galGesture && m_photo.needsFit() && m_galT && m_galT->isActive() && m_galT->interval()>16)
                    m_galT->setInterval(16);
            }
            if (m_photo.ready() && m_galZoom==1 && !galGesture) {
                const QRect target=galViewArea(2,portrait());
                m_photo.planDouble(p,QRectF(target.width()*0.5-dw,target.top()+target.height()*0.5-dh,2*dw,2*dh),target);
            }
            const QImage *paint=view;
            if (deferGalFill && (gv != g.screen() || !dr.contains(QRectF(g.screen())) || paint->hasAlphaChannel() || paint->isNull()))
                p.fillRect(g.screen(), QColor(0x2A, 0x2A, 0x2A));
            p.save(); p.setClipRect(gv);
            p.setRenderHint(QPainter::SmoothPixmapTransform, !galGesture);   // 手势中仍用已加载的高清图，但关闭高成本双线性；松手后再做平滑采样
            const QRectF vis=dr.intersected(QRectF(gv));
            if (!vis.isEmpty() && !paint->isNull()) {
                const QRectF unit((vis.left()-dr.left())/dw,(vis.top()-dr.top())/dh,
                                  vis.width()/dw,vis.height()/dh);
                QImage detail;
                QRectF area;
                const bool native=!rendered && m_photo.detail(m_galZoom>=3 ? unit : QRectF(),detail,area);
                if (track || present) before=int(phase.elapsed());
                if (rendered) m_photo.paintRender(p,dr,vis);
                else if (native) p.drawImage(vis,detail,area);
                else if (galAnimating && m_photo.ready() && galUseStart(p,m_photo.first,*paint,dr,vis)) {}
                else if ((galAnimating || m_galPinching) && m_photo.ready() && galMotionPixels(p,*paint,dr,vis,track && glogEnabled()?&blit:0)) {
                    if (returning) ++m_galFitPaint.strips;
                }
                else {
                    const bool home=m_galZoom==1 && vis==dr && m_photo.ready();
                    const bool twice=m_galZoom==2 && m_galPan.isNull() && m_photo.ready();
                    if (galGesture || (!home && !twice) || !m_photo.paintFit(p,dr,vis,*paint,twice,fitHit))
                        p.drawImage(vis,*paint,PcamPhoto::cropFor(*paint,dr,vis));
                }
                // A double tap may beat the idle poll. Spread missing rows
                // across the return instead of resampling the entire last frame.
                if (returning && m_galZoom>1.01 && m_photo.needsFit() && p.device()==this && !m_ui.travel)
                    m_photo.warmFit(true,48);
                if (track || present) after=int(phase.elapsed());
                const QString milestone=native ? m_photo.detailPainted(detail.size(),m_galZoom) :
                                                m_photo.painted(rendered?m_photo.rendered().image:*paint,m_galZoom);
                if (!milestone.isEmpty()) GLOG(milestone);
                if (!native && !rendered && !m_photo.ready() && m_fg && !m_galScanPending &&
                    p.device()==this && m_photo.paintCard(*paint)) {
                    GLOG(QString("GAL verified card drawn idx=%1").arg(m_galView));
                }
            }
            p.restore();
            if (m_zoomPath.kind && m_zoomPath.kind<=3) {
                if ((m_zoomPath.kind==1 && m_galPinching) ||
                    (m_zoomPath.kind>=2 && galAnimating && m_galZoomAnimDur==220)) m_zoomPath.note(dr,m_galZoom);
                else if (m_zoomPath.kind>=2 && !galAnimating && !m_galPinching && m_galZoom==m_galZoomAnimTo) {
                    m_zoomPath.note(dr,m_galZoom);
                    reportPath=true;
                } else m_zoomPath.kind=0;
            }
            if (m_galZoom <= 1.01) {
                const QRect idr = dr.toRect();
                p.fillRect(QRect(idr.left() - 1, idr.top() - 1, idr.width() + 2, 1), QColor(255, 255, 255, 110));
                p.fillRect(QRect(idr.left() - 1, idr.bottom() + 1, idr.width() + 2, 1), QColor(255, 255, 255, 110));
                p.fillRect(QRect(idr.left() - 1, idr.top(), 1, idr.height()), QColor(255, 255, 255, 110));
                p.fillRect(QRect(idr.right() + 1, idr.top(), 1, idr.height()), QColor(255, 255, 255, 110));
            }
        } else if (m_galFullBad.contains(m_galView)) {
            if (m_msg.isEmpty()) {
                txt(p, QRect(0, g.h / 2 - 40, g.w, 40), Qt::AlignCenter, U("无法查看此图"), 14, true, kRed);
                m_photo.replacementShown();
            }

        } else if (m_msg.isEmpty()) {
            const QImage strip=m_photo.progress();
            if (!strip.isNull()) {
                // Only at fit. A partial scan cannot become an editable image,
                // enable deletion of a successor, or count as a final paint.
                const QSize fit=PcamPhoto::fitted(strip.size(),g.fit());
                const QRect box=galViewArea(1,portrait());
                const QRect target((box.width()-fit.width())/2,box.top()+(box.height()-fit.height())/2,
                                   fit.width(),fit.height());
                p.drawImage(target,strip);
                const QString scan=m_photo.progressPainted();
                if (!scan.isEmpty()) GLOG(scan);
            } else {
                txtInkCentered(p, g.grid(), U("加载中…"), 14, true, kCream);
                m_photo.loading();
            }
        }
        { const int foff = galFooterOff(controlsZoom);   // 2026-12-23：底部路径灰栏同顶栏，放大时自动下滑收起；双击回1.0×自动恢复
          if (foff < 34) {
              QString loc = m_galFiles[m_galView]; loc.replace('/', '\\');
              p.save(); if (foff > 0) { p.setClipRect(QRect(0, g.h - 34, g.w, 34)); p.translate(0, foff); }
              txt(p, QRect(0, g.h - 38, g.w, 30), Qt::AlignCenter,
                  QFontMetrics(fntForText(13, !g.tall, loc)).elidedText(loc, Qt::ElideMiddle, g.w - 40), 13, !g.tall, kCream);
              p.restore();
          } }
        { const int hoff2 = galHeaderOff(controlsZoom);
          if (hoff2 < 46) {   // 与顶栏同一组：同样向上平移，而不是留在原处
              p.save(); if (hoff2 > 0) { p.setClipRect(QRect(0, 0, g.w, 46)); p.translate(0, -hoff2); }
              if (m_lutPickGallery) {   // LUT库择图模式：只有「确认」，两字按钮缩短1/3（72宽）
                  const QRect conf = g.action();
                  plate(p, conf, false, 12);
                  txtInkCentered(p, conf, U("确认"), 18, true, m_lutPickSaving ? kDim : kYellow);
              } else {   // beta：正常单图：左「择色套图/保存中...」（108宽）+ 右「删除」（两字缩短1/3→72宽），墨迹包围盒居中
                  const QRect color = g.color();   // beta：与右侧删除(560起)间隙4→6px，左按钮左移2px
                  plate(p, color, false, 12);
                  txtInkCentered(p, color, m_lutPickSaving ? U("保存中...") : U("择色套图"), 18, true, m_lutPickSaving ? kDim : kCream);
                  const QRect del = g.action();
                  plate(p, del, false, 12);
                  // Match the press guard after this frame has verified its pixels.
                  const bool timed=m_pageGuard.active() || m_photo.coolingDown();
                  if (timed && p.device()==this) m_photo.paintedGuard();
                  const bool blocked=timed || m_lutPickSaving || m_galScanPending ||
                                     !m_galPendingDel.isEmpty() || m_photo.deleteNeedsFrame();
                  txtInkCentered(p, del, U("删除"), 18, true, blocked ? kDim : kRed);
              }
              p.restore();
          }
        }
        if (m_galFiles.size() > 1) {
        const int arrowOff = galArrowSideOff(controlsZoom);   // 放大时左右箭头像上下栏一样向两侧滑出；1×滑回；放大后切换命中仍禁用
        if (arrowOff < 90) {
        // 左右切换箭头：圆形按钮 + 大箭头（16:9 图时距图片边缘约 8px）
        p.save(); p.translate(g.arrow(false).x() - arrowOff, g.arrow(false).y());
        { QRectF lb(0, 0, 44, 44);
          p.save(); p.setRenderHint(QPainter::Antialiasing, true); if (m_lutPickSaving) p.setOpacity(0.25);   // beta：保存中箭头变灰
          p.setPen(QPen(QColor(255, 255, 255, 120), 1.2)); p.setBrush(QColor(0x2A, 0x2A, 0x2A));   // 2026-12-24：恢复白色描边
          p.drawEllipse(lb); p.restore();
          p.save(); p.setRenderHint(QPainter::Antialiasing, true); if (m_lutPickSaving) p.setOpacity(0.25);   // beta：保存中箭头变灰
          p.setPen(QPen(kCream, 3, Qt::SolidLine, Qt::RoundCap));
          p.drawLine(QPointF(26, 13), QPointF(18, 22));
          p.drawLine(QPointF(18, 22), QPointF(26, 31));
          p.restore(); }
        p.restore();
        p.save(); p.translate(g.arrow(true).x() + arrowOff, g.arrow(true).y());
        { QRectF rb(0, 0, 44, 44);
          p.save(); p.setRenderHint(QPainter::Antialiasing, true); if (m_lutPickSaving) p.setOpacity(0.25);   // beta：保存中箭头变灰
          p.setPen(QPen(QColor(255, 255, 255, 120), 1.2)); p.setBrush(QColor(0x2A, 0x2A, 0x2A));   // 2026-12-24：恢复白色描边
          p.drawEllipse(rb); p.restore();
          p.save(); p.setRenderHint(QPainter::Antialiasing, true); if (m_lutPickSaving) p.setOpacity(0.25);   // beta：保存中箭头变灰
          p.setPen(QPen(kCream, 3, Qt::SolidLine, Qt::RoundCap));
          p.drawLine(QPointF(18, 13), QPointF(26, 22));
          p.drawLine(QPointF(26, 22), QPointF(18, 31));
          p.restore(); }
        p.restore();
        }
        }   // end m_galFiles.size()>1 arrows
        galleryMessage(p, g, m_msg, m_galFiles.size()>1);   // beta：素材库保存成功/失败提示（4秒）
        { const int hoffRedraw = galHeaderOff(controlsZoom);   // 2026-12-23：黄线与顶栏同层，内容绘制后最后重绘，避免被图片/按钮盖住
          if (hoffRedraw < 46) {
              p.save(); if (hoffRedraw > 0) { p.setClipRect(QRect(0, 0, g.w, 46)); p.translate(0, -hoffRedraw); }
              p.fillRect(QRect(0, 46, g.w, 1), QColor(212, 175, 55));
              p.restore();
          } }
        if (present && view && m_photo.ready()) {
            const int end=int(phase.elapsed());
            GLOG(QString("GAL display idx=%1 waitMs=%2 prepMs=%3 rasterMs=%4 uiMs=%5 zoom100=%6")
                .arg(m_galView).arg(waited).arg(before-enter).arg(after-before).arg(end-after).arg(qRound(100*m_galZoom)));
            m_galPresent=GosClock();
        }
        // Count actual gallery paint completions, including the smooth 1x frame.
        if (m_galFitPaint.row>=0) {
            const bool moving=view && !m_touchScr && !m_galPinching && m_galZoomAnimT &&
                m_galZoomAnimT->isActive() && m_galZoomAnimDur==220 && m_galZoomAnimTo==1;
            const int end=int(m_galZoomAnimClock.elapsed());
            m_galFitPaint.note(qRound(m_galZoom*100),enter,before,after,end,blit);
            if (m_galFitPaint.record(view ? m_galView : -1,moving,end)) {
                GLOG(m_galFitPaint.trace(m_galView));
                GLOG(QString("GAL fit end idx=%1 frames=%2 firstMs=%3 maxGapMs=%4 lastGapMs=%5 totalMs=%6 stripFrames=%7 from100=%8 pose=%9 hit=%10 maxMoveMs=%11 pixels=%12x%13 layer=%14")
                     .arg(m_galView).arg(m_galFitPaint.frames).arg(m_galFitPaint.first).arg(m_galFitPaint.maxGap)
                     .arg(m_galFitPaint.lastGap).arg(m_galFitPaint.last).arg(m_galFitPaint.strips)
                     .arg(qRound(m_galZoomAnimFrom*100)).arg(m_ui.pose).arg(fitHit?1:0).arg(m_galFitPaint.moveGap)
                     .arg(rendered?m_photo.rendered().image.width():view->width())
                     .arg(rendered?m_photo.rendered().image.height():view->height())
                     .arg(rendered?"saved":m_photo.ready()?"full":"tile"));
            }
        }
        if (reportPath) {
            GLOG(QString("GAL motion %1 hit=%2 ms/z100/x/y").arg(m_zoomPath.kind).arg(fitHit?1:0)+m_zoomPath.report());
            GLOG(QString("GAL first hit=%1 rows=%2 workMs=%3 peakMs=%4 allocMs=%5")
                .arg(int(m_photo.first.used)).arg(m_photo.first.rows).arg(m_photo.first.work).arg(m_photo.first.peak).arg(m_photo.first.alloc));
            m_photo.first.reset();
            m_zoomPath.kind=0;
        }
        return;
    }
    // 缩略图网格（3列；更大的胶片相框196×185；行步长193）。只裁掉header(0..45)，图区画到屏幕底边，不再留顶部细条/底部灰条。
    const int cw = g.cw, ch = g.ch;
    m_galScroll = qBound(0, m_galScroll, g.limit(m_galFiles.size()));
    p.save();
    p.setClipRect(g.grid(),Qt::IntersectClip);
    const QRect redraw=p.clipRegion().boundingRect().intersected(g.grid());
    static QImage tallFrame;
    const QImage emptyFrame;
    const QImage &normalFrame=m_galFiles.isEmpty()?emptyFrame:galleryFrameCard();
    if (g.tall && tallFrame.isNull() && !normalFrame.isNull())
        tallFrame = normalFrame.scaled(cw, ch, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const QImage &galFrame = g.tall ? tallFrame : normalFrame;
    static QImage cardBase;
    if (!galFrame.isNull() && cardBase.size()!=galFrame.size()) {
        cardBase=QImage();
        QImage base(cw,ch,QImage::Format_RGB32);
        if (!base.isNull()) {
            base.fill(qRgb(0x18,0x18,0x18));
            QPainter ink(&base);
            if (ink.isActive()) {
                ink.drawImage(0,0,galFrame);
                if (ink.end()) cardBase=base;
            }
        }
    }
    const bool haveBase=!galFrame.isNull() && cardBase.size()==QSize(cw,ch);
    const QTransform map=p.worldTransform();
    int turn=0;
    if (g.tall && map.m11()==0 && map.m22()==0 && map.m12()==-map.m21() && qAbs(map.m12())==1 &&
        map.isAffine() && map.dx()==qRound(map.dx()) && map.dy()==qRound(map.dy())) turn=map.m12()<0?-90:90;
    const QSize layerSize=turn?QSize(ch,cw):QSize(cw,ch);
    if (turn) p.setWorldTransform(QTransform()); // clip retained in device coordinates
    const int start = g.row(m_galScroll) * g.cols;
    const int end = qMin(m_galFiles.size(), start + g.ahead() * g.cols);
    for (int i = start; i < end; ++i) {
        const QRect card = g.cell(i, m_galScroll);
        if (!card.intersects(redraw)) continue;
        const QString &path=m_galFiles.at(i);
        QImage th=m_galThumbs.value(path);
        if (th.isNull()) th=m_galQuickTiles.value(path).second;
        const bool bad=m_galBad.contains(i);
        GalleryCard &slot=galleryCards()[i%12];
        const bool firstDraw=!th.isNull() && (slot.path!=path || slot.imageKey!=th.cacheKey());
        if (slot.layer.size()!=layerSize || slot.turn!=turn || slot.path!=path ||
            slot.bad!=bad || slot.imageKey!=th.cacheKey()) {
            slot.layer=QImage();
            QImage im=haveBase ? cardBase : QImage(cw,ch,QImage::Format_RGB32);
            if (!im.isNull()) {
                if (haveBase) im.detach();  // copy the entire backing once
                else im.fill(qRgb(0x18,0x18,0x18));
            }
            if (!im.isNull()) {
                QPainter bp(&im);
                galleryCardPaint(bp,g,im.rect(),haveBase?emptyFrame:galFrame,th,path,bad);
                bp.end();
                slot.layer=turn?im.transformed(QTransform().rotate(turn)):im;
                slot.path=path; slot.imageKey=th.cacheKey(); slot.turn=turn; slot.bad=bad;
            }
        }
        if (slot.layer.isNull()) {
            p.save(); p.setWorldTransform(map);
            galleryCardPaint(p,g,card,galFrame,th,path,bad); p.restore();
        } else p.drawImage(turn?map.mapRect(card).topLeft():card.topLeft(),slot.layer);
        if (firstDraw && !m_galScanPending)
            GLOG(QString("GAL grid draw idx=%1 preview=%2 pixels=%3x%4")
                 .arg(i).arg(int(!m_galThumbs.contains(path))).arg(th.width()).arg(th.height()));
    }
    p.restore();
    if (m_msg.isEmpty() && m_galFiles.isEmpty()) {
        if (m_galScanPending) txtInkCentered(p, g.grid(), U("加载中…"), 13, false, kDim);   // 2026-12-25：灰底加载中用墨迹bbox居中，不用字体行框
        else txt(p, QRect(0, g.h / 2 - 40, g.w, 40), Qt::AlignCenter, U("暂无照片\n拍照后会显示在这里"), 13, false, kDim);
    }
    // Restore the logical transform first: portrait cards use device pixels.
    const QRect handle=g.thumb(g.limit(m_galFiles.size()),m_galScroll);
    drawGridThumb(p,handle);
    if (m_lutPickSaving && m_galView < 0) { const QRect sr((g.w - 160) / 2, g.h - 60, 160, 32); plate(p, sr, false, 12); txtInkCentered(p, sr, U("保存中..."), 15, true, kDim); }   // beta：目标单图异常缺失时网格兜底保存中提示
    galleryMessage(p, g, m_msg);   // beta：素材库保存成功/失败提示（4秒）
    p.fillRect(QRect(0, 46, g.w, 1), QColor(212, 175, 55));   // 2026-12-23：黄线与顶栏同层，最后重绘，不被滚动缩略图覆盖
}
