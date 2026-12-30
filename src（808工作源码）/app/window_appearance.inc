// ---------------------------------------------------------------- P cam 调色板（黑金：深灰底 + 金色强调，黑白灰金和谐）
static const QColor kInk(0x0A, 0x0A, 0x0A);
static const QColor kViolet(0x1C, 0x1C, 0x1C);
static const QColor kViolet2(0x28, 0x28, 0x28);
static const QColor kCream(0xF3, 0xE9, 0xD2);
static const QColor kYellow(0xD4, 0xAF, 0x37);
static const QColor kRed(0xFF, 0x3B, 0x30);
static const QColor kLime(0xB6, 0xFF, 0x3B);
static const QColor kDim(0x7E, 0x7A, 0x6E);

// Qt/Symbian synthesizes Bold by overstriking the only available CJK face.
static bool g_uiTall = false;
static QFont fnt(int px, bool bold = false)
{
    bold=false;   // XiaoMiLanTingPro is Regular only. Avoid synthetic strokes in either orientation.
    static QHash<int, QFont> fc;                 // r43：按 (px,bold) 缓存 QFont —— 每次重绘几十次 fnt() 不再重复构造
    const int k = px * 4 + (g_uiTall ? 2 : 0) + (bold ? 1 : 0);
    QHash<int, QFont>::const_iterator it = fc.find(k);
    if (it != fc.end()) return it.value();
    QFont f(g_famReg);
#ifdef Q_OS_SYMBIAN
    // Qt/S60 can report a Latin cmap for the installed Chinese face. The
    // bundled subset contains 库. Check its own table, without Qt fallback.
    if (!g_famReg.isEmpty() && !g_famVision.isEmpty() && g_famReg!=g_famVision) {
        QFont probe(f);
        probe.setPixelSize(16);
        probe.setStyleStrategy(QFont::NoFontMerging);
        static const bool wrongMap=!QFontMetrics(probe).inFont(QChar(0x5e93));
        // Keep normal fallback for Chinese. Use matching Latin glyphs for
        // filenames, counts and punctuation only on affected font servers.
        if (wrongMap) f.setFamily(g_famVision);
    }
#endif
    f.setPixelSize(px);
    if (g_uiTall) f.setStyleStrategy(QFont::PreferAntialias);
    f.setBold(false);
    fc.insert(k, f);
    return f;
}

// 纯英文/数字字符串用 Vision（Regular/Bold），含中文的用小米兰亭Pro常规字重。
static QFont fntLatin(int px, bool bold = false)
{
    if (px<=24 || g_famVisionBold.isEmpty()) bold=false;
    static QHash<int, QFont> fc;
    const int k = px * 4 + (g_uiTall ? 2 : 0) + (bold ? 1 : 0);
    QHash<int, QFont>::const_iterator it = fc.find(k);
    if (it != fc.end()) return it.value();
    // Symbian 应用字体：同一 family 加第二个人 face 时 fontsOnServerAfter.count() 不增，
    // qt_symbian registerFont 会判失败并返回 -1（日志 Vision-Bold load FAILED）。所以把 Bold 的
    // family 改名为独立的 "Vision Bold"，这里显式选它；若它没加载成功就用正常字重。
    const bool useBoldFace = bold && !g_famVisionBold.isEmpty();
    QFont f(useBoldFace ? g_famVisionBold : (g_famVision.isEmpty() ? g_famReg : g_famVision));
    f.setPixelSize(px);
    if (g_uiTall) f.setStyleStrategy(QFont::PreferAntialias);
    f.setBold(false);
    fc.insert(k, f);
    return f;
}
static bool onlyLatinText(const QString &s)
{
    if (s.isEmpty()) return false;
    for (int i = 0; i < s.size(); ++i) {
        const ushort u = s.at(i).unicode();
        if (u > 0x024F || (u >= 0x80 && u < 0xA0)) return false;
    }
    return true;
}
static QFont fntForText(int px, bool bold, const QString &s)
{
    if (!s.isEmpty() && onlyLatinText(s) && !g_famVision.isEmpty()) return fntLatin(px, bold);
    return fnt(px, bold);
}

// Qt classifies a half turn as negative scaling. Keep glyph rasterisation
// upright for both quarter turns and the opposite landscape orientation.
static bool transformedText(const QPainter &p)
{
    const QTransform &m=p.worldTransform();
    return (m.m11()<0 && m.m22()<0) || (g_uiTall && m.isRotating());
}
// Do not let an empty font-server bitmap outlive a failed paint.
static bool hasLabelPixels(const QImage &bitmap)
{
    for (int y=0;y<bitmap.height();++y) {
        const QRgb *row=reinterpret_cast<const QRgb *>(bitmap.constScanLine(y));
        for (int x=0;x<bitmap.width();++x)
            if (qAlpha(row[x])) return true;
    }
    return false;
}
static void uiInk(QPainter &p,const QPoint &base,const QString &s)
{
    if (s.isEmpty()) return;
    if (!transformedText(p)) { p.drawText(base,s); return; }
    struct Run { QFont font; QString text; QColor color; QImage image; QPoint xy; };
    static Run runs[16];
    static unsigned cursor=0;
    const QColor c=p.pen().color();
    const QFont font=p.font();
    for (int i=0;i<16;++i) {
        const Run &r=runs[i];
        if (r.text==s && r.color==c && r.font==font && !r.image.isNull()) {
            p.drawImage(base+r.xy,r.image); return;
        }
    }
    const QFontMetrics fm(font,p.device());
    QRect ink=fm.tightBoundingRect(s);
    if (ink.isEmpty()) ink=fm.boundingRect(s);
    ink.adjust(-2,-2,2,2);
    const bool cacheable=s.size()<=96 && qint64(ink.width())*ink.height()<=8192;
    if (!cacheable && p.device()) {
        const QRect device(0,0,p.device()->width(),p.device()->height());
        ink &= p.worldTransform().inverted().mapRect(device).translated(-base);
    }
    if (ink.isEmpty()) return;
    QImage glyph(ink.size(),QImage::Format_ARGB32_Premultiplied);
    if (glyph.isNull()) { p.drawText(base,s); return; }
    glyph.fill(0);
    QPainter gp(&glyph);
    if (!gp.isActive()) { p.drawText(base,s); return; }
    gp.setFont(font); gp.setPen(c); gp.setRenderHint(QPainter::TextAntialiasing,true);
    gp.drawText(-ink.topLeft(),s); gp.end();
    if (!cacheable) { p.drawImage(base+ink.topLeft(),glyph); return; }
    if (!hasLabelPixels(glyph)) {
        if (s.trimmed().isEmpty()) return;
        // Keep the original baseline and orientation. Never cache a fallback
        // under the requested face, even when the system font succeeds.
        QFont system(font);
        system.setFamily(font.defaultFamily());
        const QFontMetrics metrics(system);
        const QRect box=metrics.boundingRect(s).adjusted(-2,-2,2,2);
        if (box.isEmpty() || box.width()>1024 || box.height()>128) return;
        QImage retry(box.size(),QImage::Format_ARGB32_Premultiplied);
        if (retry.isNull()) return;
        retry.fill(0);
        QPainter out(&retry);
        if (!out.isActive()) return;
        out.setFont(system); out.setPen(c); out.drawText(-box.topLeft(),s); out.end();
        static int reports=0;
        if (reports<4) {
            ++reports;
            GLOG(QString("FONT empty run px=%1 len=%2 fallback=%3")
                 .arg(font.pixelSize()).arg(s.size()).arg(int(hasLabelPixels(retry))));
        }
        p.drawImage(base+box.topLeft(),retry);
        return;
    }
    Run &r=runs[cursor++ & 15];
    r.xy=ink.topLeft(); r.font=font; r.color=c; r.text=s; r.image=glyph;
    p.drawImage(base+r.xy,glyph);
}
static void camSend(CamEngine *cam, int op, int a = 0, int b = 0, int c = 0, int d = 0, const QString &s = QString(), bool *posted = 0)
{
    if (posted) *posted = cam != 0;
    if (!cam) return;
    if (QThread::currentThread() == cam->thread()) { cam->camCmd(op, a, b, c, d, s); return; }
    // Across threads no command has started until the post succeeds. Preserve
    // the normal rejection path if Qt cannot allocate its queued arguments.
    bool accepted = false;
    try {
        accepted = QMetaObject::invokeMethod(cam, "camCmd", Qt::QueuedConnection,
                                   Q_ARG(int, op), Q_ARG(int, a), Q_ARG(int, b), Q_ARG(int, c), Q_ARG(int, d), Q_ARG(QString, s));
    } catch (...) {}
    if (posted) *posted = accepted;
    if (!accepted) {
        try { GLOG(QString("CAMCMD invoke failed op=%1").arg(op)); } catch (...) {}
    }
}

static void txt(QPainter &p, const QRect &r, int flags, const QString &s, int px, bool bold, const QColor &c)
{
    p.setFont(fntForText(px, bold, s)); p.setPen(c);
    if (!transformedText(p)) { p.drawText(r, flags, s); return; }
    if (s.isEmpty() || r.isEmpty()) return;
    if ((flags & Qt::TextWordWrap) || s.contains(QLatin1Char('\n'))) {
        QImage label(r.size(),QImage::Format_ARGB32_Premultiplied);
        if (!label.isNull()) {
            label.fill(0);
            QPainter out(&label);
            if (out.isActive()) {
                out.setFont(p.font()); out.setPen(c);
                out.setRenderHint(QPainter::TextAntialiasing,true);
                out.drawText(label.rect(),flags,s);
                out.end();
                p.drawImage(r.topLeft(),label);
                return;
            }
        }
        p.drawText(r,flags,s);
        return;
    }
    {
        const QFontMetrics fm(p.font());
        int x=r.left(), y=r.top();
        if (flags & Qt::AlignHCenter) x+=(r.width()-fm.width(s))/2;
        else if (flags & Qt::AlignRight) x+=r.width()-fm.width(s);
        if (flags & Qt::AlignVCenter) y+=(r.height()-fm.height())/2;
        else if (flags & Qt::AlignBottom) y+=r.height()-fm.height();
        p.save(); p.setClipRect(r,Qt::IntersectClip);
        uiInk(p,QPoint(x,y+fm.ascent()),s); p.restore();
    }
}
// beta：按实际字形墨迹包围盒做水平+垂直居中（不是行框AlignCenter，也不用固定偏移）；用于右上角按钮文字。
static void txtInkCenteredFont(QPainter &p, const QRect &r, const QString &s, const QFont &f, const QColor &c)
{
    QFontMetrics fm(f, p.device());   // 用实际绘制设备度量（与屏幕一致），避免默认设备DPI差异
    QRect br = fm.tightBoundingRect(s);
    if (br.isEmpty()) br = fm.boundingRect(s);
    p.save();
    p.setFont(f); p.setPen(c);
    const int bx = r.x() + (r.width() - br.width() + 1) / 2 - br.x();
    const int by = r.y() + (r.height() - br.height() + 1) / 2 - br.y();
    uiInk(p,QPoint(bx, by),s);
    p.restore();
}
static void txtInkCentered(QPainter &p, const QRect &r, const QString &s, int px, bool bold, const QColor &c)
{
    txtInkCenteredFont(p, r, s, fntForText(px, bold, s), c);
}

// Only the LUT preview uses this cached badge. Center the actual painted pixels,
// including fallback glyphs and descenders, in the same raster for both orientations.
static void drawLutCaption(QPainter &p, const QRect &pv, const QString &caption)
{
    if (caption.isEmpty()) return;
    const int h=24, maxW=qBound(32,pv.width()-12,328);
    const QColor gold(235,201,97), shade(12,12,12,190);
    const QFont face=fntForText(15,false,caption);
    static QFont lastFace;
    static QString lastCaption;
    static QImage badge;
    const int top=pv.bottom()-29;
    static int lastMaxW=0;
    if (badge.isNull() || lastCaption!=caption || lastFace!=face || lastMaxW!=maxW) {
        const QFontMetrics fm(face);
        const QString shown=fm.elidedText(caption,Qt::ElideMiddle,maxW-20);
        if (shown.isEmpty()) return;
        const QRect box=fm.boundingRect(shown).adjusted(-4,-4,4,4);
        QImage glyph(qMin(maxW+8,box.width()),qMin(48,box.height()),QImage::Format_ARGB32_Premultiplied);
        QRect ink;
        if (!glyph.isNull()) {
            glyph.fill(0);
            QPainter gp(&glyph);
            gp.setRenderHint(QPainter::TextAntialiasing,true);
            gp.setFont(face); gp.setPen(gold);
            gp.drawText(-box.topLeft(),shown);
            gp.end();
            for (int y=0;y<glyph.height();++y) {
                const QRgb *line=reinterpret_cast<const QRgb *>(glyph.constScanLine(y));
                int l=0,r=glyph.width()-1;
                while (l<=r && !qAlpha(line[l])) ++l;
                if (l>r) continue;
                while (r>l && !qAlpha(line[r])) --r;
                ink |= QRect(l,y,r-l+1,1);
            }
        }
        // Match the ink parity. An odd-height run gets a half-pixel outline offset,
        // keeping the diameter at 24 and the glyphs on integer pixels.
        const int iw=ink.isEmpty()?fm.width(shown):ink.width();
        const int w=qBound(h+(iw&1),iw+16,maxW-(iw&1));
        const int extra=ink.height()&1;
        QImage next(w,h+extra,QImage::Format_ARGB32_Premultiplied);
        if (ink.isEmpty() || next.isNull()) {
            const QRect fallback(pv.x()+(pv.width()-w)/2,top,w,h);
            p.save(); p.setRenderHint(QPainter::Antialiasing,true);
            p.setBrush(shade); p.setPen(Qt::NoPen);
            p.drawRoundedRect(QRectF(fallback),h/2,h/2); p.restore();
            txtInkCenteredFont(p,fallback,shown,face,gold);
            return;
        }
        next.fill(0);
        QPainter cp(&next);
        cp.setRenderHint(QPainter::Antialiasing,true);
        cp.setBrush(shade); cp.setPen(Qt::NoPen);
        cp.drawRoundedRect(QRectF(0,extra*0.5,w,h),h/2,h/2);
        cp.drawImage(QPoint((w-ink.width())/2,(next.height()-ink.height())/2),glyph,ink);
        cp.end();
        badge=next; lastCaption=caption; lastFace=face; lastMaxW=maxW;
    }
    p.drawImage(pv.x()+(pv.width()-badge.width())/2,top,badge);
}

// 2026-12-23：左对齐按钮文字的墨迹包围盒纵向居中（保留按钮内左内边距，不用字体行框VCenter）。
static void txtInkLeftVCenteredFont(QPainter &p, const QRect &r, const QString &s, const QFont &f, const QColor &c)
{
    QFontMetrics fm(f, p.device());
    QRect br = fm.tightBoundingRect(s);
    if (br.isEmpty()) br = fm.boundingRect(s);
    p.save();
    p.setFont(f); p.setPen(c);
    const int bx = r.x() - br.x();
    const int by = r.y() + (r.height() - br.height() + 1) / 2 - br.y();
    uiInk(p,QPoint(bx, by),s);
    p.restore();
}
static void txtInkLeftVCentered(QPainter &p, const QRect &r, const QString &s, int px, bool bold, const QColor &c)
{
    txtInkLeftVCenteredFont(p, r, s, fntForText(px, bold, s), c);
}

// ---------------------------------------------------------------- 纯色块按钮（无渐变无高光：黑金统一风格，绘制轻量）
static const QColor kLav(0xA4, 0x9C, 0x8C);
static void plate(QPainter &p, const QRectF &r, bool pressed = false, qreal rad = 14, const QColor & = QColor())        // 深灰圆角色块
{
    const QRectF rr = pressed ? r.translated(0, 2) : r;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);   // 2026-12-23：全局按钮取消描边（唯一例外：取景框上方两胶囊手工描边保留）
    p.setBrush(QColor(0x2A, 0x2A, 0x2A));
    p.drawRoundedRect(rr, rad, rad);
    p.restore();
}
static void plateAmber(QPainter &p, const QRectF &r, bool pressed = false, qreal rad = 14, const QColor & = QColor())   // 金色圆角色块（选中/开）
{
    const QRectF rr = pressed ? r.translated(0, 2) : r;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);   // 2026-12-23：全局按钮取消描边（顶栏两胶囊手工描边除外）
    p.setBrush(QColor(0xD4, 0xAF, 0x37));
    p.drawRoundedRect(rr, rad, rad);
    p.restore();
}

// Precompose only the dialog graphics before any photo job. The short edge
// of the screen is always 360 px. Portrait rotates this same upright raster.
static void paintDiscardFace(QPainter &p, int seconds)
{
    const QRect box(200, 116, 240, 150);
    p.save(); p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(QColor(212, 175, 55, 150), 1.5)); p.setBrush(QColor(0x20, 0x20, 0x20));
    p.drawRoundedRect(box, 16, 16); p.restore();
    // 三段内容（标题 / 数字+S / 说明）在按钮上方区域垂直均匀分布，各自居中；标题为醒目红色
    txt(p, QRect(box.left(), box.top(), box.width(), 36), Qt::AlignCenter, U("全部不保留"), 18, true, kRed);
    txt(p, QRect(box.left(), box.top() + 44, box.width(), 36), Qt::AlignCenter,
        seconds<0 ? U("正在删除…") : QString(U("%1S")).arg(seconds), seconds<0 ? 16 : 30, true, kYellow);   // 2026-12-23：读秒数字*S下移2px
    if (seconds>=0) txt(p, QRect(box.left(), box.top() + 63, box.width(), 36), Qt::AlignCenter, U("后执行"), 12, false, kCream);   // 2026-12-23：“后执行”上移3px
    // 第三段：两个按钮水平对齐（全部删除 / 中断），中间空两个字符，中断无 ✕ 标记
    { const QRect zb=UprightUi::discardFace(false);
      plate(p, zb, false, 12, QColor(0, 0, 0, 0));
      txtInkCentered(p, zb, U("全部删除"), 15, true, kRed); }   // U23：文案与真实行为一致（删原片+成片+辅助文件）
    { const QRect xb=UprightUi::discardFace(true);
      plate(p, xb, false, 12, QColor(0, 0, 0, 0));
      txtInkCentered(p, xb, U("中断"), 15, true, kCream); }
}

static QRect discardClockTile(int seconds)
{
    return QRect(((seconds-1)%2)*122,154+((seconds-1)/2)*36,122,36);
}

static QImage buildDiscardPanel()
{
    QImage atlas(244,226,QImage::Format_ARGB32_Premultiplied);
    if (atlas.isNull()) return QImage();
    atlas.fill(0);
    QPainter p(&atlas);
    if (!p.isActive()) return QImage();
    p.setRenderHint(QPainter::TextAntialiasing,true);
    for (int sec=5;sec>=1;--sec) {
        const QRect dst=sec==5 ? QRect(0,0,244,154) : discardClockTile(sec);
        const QPoint origin=sec==5 ? QPoint(198,114) : QPoint(259,160);
        p.save();
        p.setClipRect(dst);
        p.translate(dst.topLeft()-origin);
        paintDiscardFace(p,sec);
        p.restore();
    }
    if (!p.end()) return QImage();
    return atlas;
}

static QImage makeDiscardPanel()
{
    try { return buildDiscardPanel(); }
    catch (...) { return QImage(); } // Optional cache. Keep the original paint path.
}

static void showDiscardPanel(QPainter &p, const QImage &atlas, int seconds)
{
    if (seconds<0) { paintDiscardFace(p,seconds); return; }
    const int sec=seconds>=1 && seconds<5 ? seconds : 5;
    if (atlas.isNull()) { paintDiscardFace(p,sec); return; }
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform,false);
    p.drawImage(QPoint(198,114),atlas,QRect(0,0,244,154));
    if (sec!=5) p.drawImage(QPoint(259,160),atlas,discardClockTile(sec));
    p.restore();
}

// Shared with the viewfinder Adjust button. Measure each painted glyph,
// then centre its ink on the same axis. Called only on a stamp cache miss.
static void drawVerticalInk(QPainter &ip, const QString &labels, int top, const QColor &ink)
{
    QImage cell(34,24,QImage::Format_ARGB32_Premultiplied);
    for (int i=0;i<labels.size();++i) {
        const QRect line(0,top+18*i,34,24);
        if (cell.isNull()) { txtInkCentered(ip,line,labels.mid(i,1),14,false,ink); continue; }
        cell.fill(0);
        QPainter glyph(&cell);
        glyph.setRenderHint(QPainter::TextAntialiasing,true);
        txtInkCentered(glyph,cell.rect(),labels.mid(i,1),14,false,ink);
        glyph.end();
        int l=34,r=-1,t=24,b=-1;
        for (int y=0;y<24;++y) {
            const QRgb *row=reinterpret_cast<const QRgb *>(cell.constScanLine(y));
            // Ignore the faint antialias fringe when measuring the body of a stroke.
            for (int x=0;x<34;++x) if (qAlpha(row[x])>=96) {
                l=qMin(l,x); r=qMax(r,x); t=qMin(t,y); b=qMax(b,y);
            }
        }
        if (r>=l) ip.drawImage((34-r+l)/2-l,line.y()+(24-b+t)/2-t,cell);
        else txtInkCentered(ip,line,labels.mid(i,1),14,false,ink);
    }
}

static void drawLutColumn(QPainter &ip, const QRect &col, const QString &label,
                          int size, int pitch, const QColor &ink)
{
    // Align the actual strokes, not the font bearings. Measure at 4x
    // so odd and even glyph widths share the same half-pixel centre.
    const int scale=4;
    QFont face=fnt(size*scale,false);
    face.setStyleStrategy(QFont::PreferAntialias);
    QImage cell(24*scale,24*scale,QImage::Format_ARGB32_Premultiplied);
    for (int i=0;i<label.size();++i) {
        const QString ch=label.mid(i,1);
        const QRect line(col.left(),col.top()+pitch*i,col.width(),pitch);
        if (cell.isNull()) { txtInkCentered(ip,line,ch,size,false,ink); continue; }
        cell.fill(0);
        QPainter gp(&cell);
        if (!gp.isActive()) { txtInkCentered(ip,line,ch,size,false,ink); continue; }
        gp.setRenderHint(QPainter::TextAntialiasing,true);
        txtInkCenteredFont(gp,cell.rect(),ch,face,ink);
        gp.end();
        int left=cell.width(),right=-1;
        for (int y=0;y<cell.height();++y) {
            const QRgb *row=reinterpret_cast<const QRgb *>(cell.constScanLine(y));
            for (int x=0;x<cell.width();++x) if (qAlpha(row[x])>=96) {
                left=qMin(left,x); right=qMax(right,x);
            }
        }
        if (right<left) { txtInkCentered(ip,line,ch,size,false,ink); continue; }
        const int x=(left+right+1-col.width()*scale)/2;
        QImage glyph=cell.copy(x,(24-pitch)*scale/2,col.width()*scale,pitch*scale)
            .scaled(line.size(),Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
        if (glyph.isNull()) { txtInkCentered(ip,line,ch,size,false,ink); continue; }
        // Keep the faintest resampling fringe out of the visible box.
        for (int y=0;y<glyph.height();++y) {
            QRgb *row=reinterpret_cast<QRgb *>(glyph.scanLine(y));
            for (int j=0;j<glyph.width();++j) if (qAlpha(row[j])<24 ||
                (size==14 && (j<3 || j>=glyph.width()-3) && qAlpha(row[j])<52)) row[j]=0;
        }
        ip.drawImage(line.topLeft(),glyph);
    }
}

static void drawLutVerticalHint(QPainter &p, const QRect &box)
{
    static QImage hints[2];
    QImage &stamp=hints[g_uiEn?1:0];
    if (stamp.isNull() || stamp.size()!=box.size()) {
        QImage tile(box.size(),QImage::Format_ARGB32_Premultiplied);
        if (tile.isNull()) return;
        tile.fill(0);
        QPainter ip(&tile);
        if (!ip.isActive()) return;
        const QString label=U("启用会致卡顿");
        ip.setRenderHint(QPainter::TextAntialiasing,true);
        if (g_uiEn) {
            ip.translate(0,box.height()); ip.rotate(-90);
            txtInkCentered(ip,QRect(0,0,box.height(),box.width()),label,12,false,kLav);
        } else {
            drawLutColumn(ip,QRect(0,(box.height()-14*label.size())/2,box.width(),14*label.size()),label,12,14,kLav);
        }
        ip.end();
        stamp=tile;
    }
    p.drawImage(box.topLeft(),stamp);
}

static void drawLutVerticalButton(QPainter &p, const QRect &box, bool preview, bool active)
{
    static QImage cache[8];
    QImage &stamp=cache[(preview?1:0)|(active?2:0)|(g_uiEn?4:0)];
    const QString label=preview ? (active ? U("取景预览：开") : U("取景预览：关")) : U("原图");
    const QColor &ink=active ? kInk : kCream;
    if (stamp.isNull() || stamp.size()!=box.size()) {
        QImage tile(box.size(),QImage::Format_ARGB32_Premultiplied);
        QPainter ip;
        if (!tile.isNull()) { tile.fill(0); ip.begin(&tile); }
        QPainter &out=ip.isActive()?ip:p;
        out.save();
        if (!ip.isActive()) out.translate(box.topLeft());
        const QRect r(QPoint(),box.size());
        if (active) plateAmber(out,r,false,12); else plate(out,r,false,12);
        out.setRenderHint(QPainter::TextAntialiasing,true);
        if (g_uiEn) {
            out.translate(0,r.height()); out.rotate(-90);
            txtInkCentered(out,QRect(0,0,r.height(),r.width()),label,preview?14:12,false,ink);
        } else if (preview) {
            const int pad=(r.height()-120)/2;
            const int left=(r.width()-18)/2;
            drawLutColumn(out,QRect(left,pad+12,18,72),label.left(4),14,18,ink);
            out.fillRect(QRect(10,pad+86,14,1),QColor(ink.red(),ink.green(),ink.blue(),115));
            drawLutColumn(out,QRect(left,pad+92,18,18),label.right(1),14,18,ink);
        } else {
            drawLutColumn(out,QRect((r.width()-18)/2,(r.height()-36)/2,18,36),label,14,18,ink);
        }
        out.restore();
        if (!ip.isActive()) return;
        ip.end();
        stamp=tile;
    }
    p.drawImage(box.topLeft(),stamp);
}

// Centre the *rasterised* strokes on one column before rotating the layout.
// Qt 4 font bearings on the phone can differ from tightBoundingRect by a pixel.
static void drawAdjustStamp(QPainter &p, const QPoint &at, bool adjOn, bool tall)
{
    static QImage g_adjBtnCache[8];
    const int slot=(adjOn?1:0)|(tall?2:0)|(g_uiEn?4:0);
    QImage &stamp=g_adjBtnCache[slot];
    if (stamp.isNull()) {
        static const QImage off(QString::fromLatin1(":/btn6_off.png"));
        static const QImage active(QString::fromLatin1(":/btn6_on.png"));
        const QImage &base=adjOn?active:off;
        QImage tile(tall?34:56,tall?56:34,QImage::Format_ARGB32_Premultiplied);
        if (tile.isNull()) return;
        tile.fill(0);
        QPainter ip(&tile);
        if (!ip.isActive()) return;
        ip.save();
        if (tall) { ip.translate(0,56); ip.rotate(-90); }
        ip.setRenderHint(QPainter::SmoothPixmapTransform,true);
        if (!base.isNull()) ip.drawImage(QRect(0,0,56,34),base);
        if (!tall || g_uiEn) txtInkCentered(ip,QRect(0,0,56,34),U("调整"),14,true,adjOn?kInk:kCream);
        ip.restore();
        if (tall && !g_uiEn) {
            drawVerticalInk(ip,U("调整"),7,adjOn?kInk:kCream);
        }
        ip.end();
        stamp=tile;
    }
    p.drawImage(at,stamp);
}


// small marks drawn instead of the ▸ ● ✕ glyphs (DeltaGrid has none of them)
enum { MkNone = 0, MkArrow, MkDot, MkCross, MkBack };

