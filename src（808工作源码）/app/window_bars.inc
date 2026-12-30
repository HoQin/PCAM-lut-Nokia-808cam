void PCamWindow::buildBar()
{
    // 六项参数完全匹配时，按下只画被触及的一行，松手直接复用正常态。
    const QString key = QString::number(int(g_uiEn)) + "|" + QString("%1|%2|%3|%4|%5|%6")
        .arg(m_flash).arg(m_ev).arg(m_wb).arg(m_iso).arg(m_nd).arg(m_focus);
    const int active = (m_pressId >= 10 && m_pressId <= 15) ? m_pressId - 10 : -1;
    const bool reuse = !m_barIdle.isNull() && m_barIdleKey == key;
    m_barDirty = false;
    if (reuse && active < 0) { m_bar = m_barIdle; return; }
    QImage next = reuse ? m_barIdle.copy() : QImage(150, 360, QImage::Format_ARGB32_Premultiplied);
    if (next.isNull()) { m_bar = reuse ? m_barIdle : QImage(); m_barDirty = true; return; }
    if (!reuse) next.fill(0);
    QPainter p(&next);
    const int h = 40, gap = 14, total = 6 * h + 5 * gap;
    const int y0 = (360 - total) / 2;
    for (int i = 0; i < 6; i++) {
        if (reuse && i != active) continue;
        const int y = y0 + i * (h + gap);
        if (reuse) {
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.fillRect(0, y - gap / 2, next.width(), h + gap, Qt::transparent);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        }
        QRect r(6, y, 56, h);                                       // 宽 56：84 缩短三分之一，左缘 6 不变
        const bool pressed = (m_pressId == 10 + i);
        QString label; QString val; bool on = false;
        switch (i) {
        case 0: {
            static const char *fn[4] = { "关", "自动", "开", "去红眼" };
            int fi = m_flash == 1 ? 1 : (m_flash == 2 ? 2 : (m_flash == 8 ? 3 : 0));
            label = U("闪光灯"); val = U(fn[fi]); on = m_flash != 0;
            break;
        }
        case 1: {
            label = U("曝光");
            val = m_ev == 0 ? U("0") : QString(U("%1%2")).arg(m_ev > 0 ? "+" : "").arg(m_ev / 100.0, 0, 'f', 1);
            on = m_ev != 0;
            break;
        }
        case 2: {
            static const char *wn[5] = { "自动", "日光", "阴天", "白炽灯", "荧光灯" };
            static const int wv[5] = { 0, 1, 2, 4, 8 };
            int wi = 0;
            for (int k = 0; k < 5; k++) if (wv[k] == m_wb) { wi = k; break; }
            label = U("白平衡"); val = U(wn[wi]); on = m_wb != 0;
            break;
        }
        case 3: { label = U("ISO"); val = m_iso ? QString::number(m_iso) : U("自动"); on = m_iso != 0; break; }
        case 4: { static const char *nn[3] = { "自动", "关闭", "打开" }; label = U("ND"); val = U(nn[m_nd]); on = m_nd != 0; break; }
        case 5: { static const char *fn[4] = { "自动", "特写", "超焦", "无穷远" };
                  static const int fv[4] = { 0x00, 0x01, 0x20, 0x40 };
                  int fi = 0;
                  for (int k = 0; k < 4; k++) if (fv[k] == m_focus) { fi = k; break; }
                  label = U("对焦"); val = U(fn[fi]); on = m_focus != 0; break; }
        }
        // r50：六按钮换成 按钮.svg 形状（2:1 胶囊 + 右侧圆孔位图）——原槽位居中；默认灰 / 已更改金（配色不变）
        {
            static const QImage biOff(QString::fromLatin1(":/btn6_off.png"));
            static const QImage biOn(QString::fromLatin1(":/btn6_on.png"));
            const QImage &bi = on ? biOn : biOff;
            // r120：六按钮形状换 圆角矩形2.svg（1693:1024）——原位原大小：宽仍 56、中心 y+20 不变，按原比例高 33.87
            const qreal bh = 56.0 * 1024.0 / 1693.0;
            QRectF br(6, y + 20 - bh / 2.0, 56, bh);
            if (pressed) br.translate(0, 2);
            if (!bi.isNull()) { p.save(); p.setRenderHint(QPainter::SmoothPixmapTransform, true); p.drawImage(br, bi); p.restore(); }
        }
        const int textY=y+(pressed?2:0);  // Keep label and value attached to the button during press.
        // r56：再下移 1px（用户目视下方留白仍比上方多）→ 整块文字视觉居中于 56×36 按钮
        const int labelPx = (i == 3 || i == 4) ? 14 : 12;   // ISO / ND 两个英文标签再大2px；使用 Vision
        txtInkCentered(p, QRect(6, textY + 5, 56, 20),
            QFontMetrics(fntForText(labelPx, true, label)).elidedText(label, Qt::ElideRight, 50), labelPx, true, on ? kInk : kCream);
        const bool valBold = false;
        txtInkCentered(p, QRect(6, textY + 21, 56, 15),      // r50 间距 −4px 保留（两行中心差 13.5px）
            QFontMetrics(fntForText(10, valBold, val)).elidedText(val, Qt::ElideRight, 50), 10, valBold, on ? QColor(0x48, 0x36, 0x0D) : kLav);
    }
    p.end();
    m_bar = next;
    if (active < 0) { m_barIdle = next; m_barIdleKey = key; }
}

void PCamWindow::buildRail()
{
    m_railDirty = false;
    // 即使图层命中，也必须先安排新照片刷新。回调替换缩略图后 cacheKey 随之改变。
    if (m_railLatestNeedScan && !m_railLatestRefreshPending) {
        m_railLatestRefreshPending = true;
        QTimer::singleShot(0, this, SLOT(refreshRailLatest()));
    }
    if (m_railLatestPath.isEmpty()) m_railLatestThumb = QImage();
    const qint64 thumb = m_railLatestThumb.cacheKey();
    const int press = (m_pressId >= 1 && m_pressId <= 3) ? m_pressId : 0;
    const int old = m_railPaintedPress;
    const bool all = m_rail.isNull() || old < 0;
    const bool gallery = all || m_railPaintedThumb != thumb || ((press == 1) != (old == 1));
    const bool shutter = all || ((press == 2) != (old == 2));
    const bool settings = all || ((press == 3) != (old == 3));
    if (!gallery && !shutter && !settings) return;
    if (m_rail.isNull()) m_rail = QImage(160, 360, QImage::Format_ARGB32_Premultiplied);
    if (m_rail.isNull()) { m_railDirty = true; return; }
    if (all) m_rail.fill(0);
    QPainter p(&m_rail);
    if (!p.isActive()) { m_railDirty = true; m_railPaintedPress = -1; return; }
    // 仅清除变化按钮的旧像素，避免重复混合半透明边缘。三处互不相交。
    if (!all) {
        p.setCompositionMode(QPainter::CompositionMode_Source);
        if (gallery) p.fillRect(railButtonRect(1).translated(-kRailX, 0), Qt::transparent);
        if (shutter) p.fillRect(railButtonRect(2).translated(-kRailX, 0), Qt::transparent);
        if (settings) p.fillRect(railButtonRect(3).translated(-kRailX, 0), Qt::transparent);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    }
    // 三个正圆按钮：一大两小，整体垂直居中，快门右缘距边框 6px，两个小按钮与快门水平中心对齐
    const int DBig = 108, DSmall = 64;
    const int xBig = 160 - 6 - DBig, xSmall = xBig + (DBig - DSmall) / 2;
    // 右栏两个小按钮：用户提供的 SVG 图标（离线栅格化为金色 PNG）。灰底圆角方块承载（镂空处透出灰底），
    // 不再使用旧的正圆按钮/圆块。
    // 素材库（下，与设置原位置对调 → y=259）；入口始终显示最新一张照片的缩略图（不再用旧gallery_icon）
    if (gallery) {
      const QRectF r(xSmall, 259, DSmall, DSmall);
      static const QImage frameRing(QString::fromLatin1(":/gallery_latest_frame.png"));   // 预生成：SVG形状3px金环 64×64 PNG
      static const QImage frameMask(QString::fromLatin1(":/gallery_latest_mask.png"));   // 预生成：SVG形状白alpha蒙版 64×64 PNG
      bool drew = false;
      const QRectF rr = (m_pressId == 1) ? r.translated(0, 2) : r;
      if (!m_railLatestThumb.isNull()) {
              p.save(); p.setRenderHint(QPainter::SmoothPixmapTransform, true);
              if (portrait()) {
                  p.translate(rr.center()); p.rotate(m_ui.pose==6 ? -90 : 90); p.translate(-rr.center());
              }
              if (!frameMask.isNull()) {
                  // 不解析SVG、不临时生成金环：直接用预烘的64×64位图，仅对新缩略图做一次alpha裁切
                  QImage masked(m_railLatestThumb.size(), QImage::Format_ARGB32_Premultiplied);
                  if (masked.isNull()) { m_railDirty = true; m_railPaintedPress = -1; p.restore(); return; }
                  masked.fill(QRgb(0));
                  QPainter mp(&masked);
                  mp.drawImage(0, 0, m_railLatestThumb);
                  mp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
                  mp.drawImage(0, 0, frameMask);
                  mp.end();
                  p.drawImage(rr, masked);
                  if (!frameRing.isNull()) p.drawImage(rr, frameRing);
              } else {
                  p.drawImage(rr, m_railLatestThumb);
              }
              p.restore(); drew = true;
              if (m_railPaintedThumb!=thumb) GLOG(QString("RAIL button draw 64x64 %1").arg(QFileInfo(m_railLatestPath).fileName()));
      }
      if (!drew) {   // 无照片：预生成灰底+金框图（不带旧入口图标）；按压仍下沉2px
          static const QImage emptyArt(QString::fromLatin1(":/gallery_latest_empty.png"));
          if (!emptyArt.isNull()) p.drawImage(rr, emptyArt);
          else if (!frameRing.isNull()) p.drawImage(rr, frameRing);
      }
    }
    // 快门（中）：用户提供的金属快门位图；常态 100px，按下以中心缩3px（97px），松开回100px，不位移
    if (shutter) {
      const bool pressed = (m_pressId == 2);
      const qreal D = pressed ? 97.0 : 100.0;
      const QPointF c(xBig + DBig / 2.0, 126 + DBig / 2.0);  // 与原快门同中心 (100,180)
      const QRectF so(c.x() - D / 2, c.y() - D / 2, D, D);   // 始终以同中心缩放
      // r10：去掉灰色圆盘底（背景透明，镂空处直接透出取景画面），只保留图标与热区
      static QImage sh;
      if (sh.isNull()) sh = QImage(QString::fromLatin1(":/shutter_icon.png"));
      if (sh.isNull()) m_railDirty = true;
      if (!sh.isNull()) {
          p.save();
          // 用户要求：启动时不要变灰，快门始终按原图正常亮度显示
          p.setRenderHint(QPainter::SmoothPixmapTransform, true);
          p.drawImage(so, sh);
          p.restore();
      }
    }
    // 设置（上，与素材库原位置对调 → y=37）；按钮热区仍64×64，图标居中并向中心缩到48×48（原64的3/4）
    if (settings) {
      const QRectF r(xSmall, 37, DSmall, DSmall);
      static QImage gear;
      if (gear.isNull()) gear = QImage(QString::fromLatin1(":/set_icon.png"));
      if (gear.isNull()) m_railDirty = true;
      drawIconButton(p, r, m_pressId == 3, gear, DSmall * 3 / 4);
    }
    m_railPaintedPress = m_railDirty ? -1 : press;
    m_railPaintedThumb = thumb;
}

static void header(QPainter &p, const QString &title, bool backEnabled = true, bool drawGoldLine = true, int pageWidth = 640)
{
    p.fillRect(QRect(0, 0, 640, 46), QColor(0x1C, 0x1C, 0x1C));
    if (drawGoldLine) p.fillRect(QRect(0, 46, 640, 1), QColor(212, 175, 55));   // 2026-12-23：实色不透明，不再半透明
    // 返回按钮（v1.2-beta r9）：用户提供的 返回-copy.svg 金色位图；去掉描边/底块（按钮底=页面背景同色）
    static QImage bi;
    if (bi.isNull()) bi = QImage(QString::fromLatin1(":/back_icon.png"));
    if (!bi.isNull()) {
        p.save();
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        if (!backEnabled) p.setOpacity(0.22);   // beta：保存中返回键变灰（点击也由lutsTap禁止）
        const qreal h = 26, w = h * bi.width() / bi.height();   // 等比（约 33.6×26）
        p.drawImage(QRectF(14, (46 - h) / 2, w, h), bi);
        p.restore();
    }
    // 2026-12-23：顶栏所有标题（含素材库单张“当前张/总张数”）在46px栏内按真实墨迹包围盒横纵居中
    txtInkCentered(p, QRect(0, 0, pageWidth, 46), title, 17, true, kCream);
}

// ================================================================ LUT 界面
// LUT 右栏行预渲染（长条胶囊色块：无描边；不透明 RGB32，滚动纯贴图最流畅；只显示文件名）
static QImage lutRowImage(int i, const QStringList &files, bool lutOn, int lutSel, bool pinned)
{
    QImage row(144, 36, QImage::Format_RGB32);
    row.fill(qRgb(0x12, 0x12, 0x12));                   // 页面纯色背景：整行不透明，无 Alpha 混合开销
    QPainter rp(&row);
    const QRect ri(0, 2, 144, 32);                      // 上下各留 2px 空隙
    const bool on = (lutOn && lutSel == i);
    const QString name = QFileInfo(files[i]).completeBaseName();   // 只显示文件名（不显示文件夹）
    rp.save();
    rp.setRenderHint(QPainter::Antialiasing, true);
    rp.setPen(Qt::NoPen);                               // 去描边：只留色块
    rp.setBrush(on ? kYellow : QColor(0x2A, 0x2A, 0x2A));
    rp.drawRoundedRect(QRectF(0, 2, 144, 32), 16, 16);  // 长条胶囊
    rp.restore();
    // r47：最右边的小星标（置顶 = 金；未置顶 = 浅灰）
    {
        static const QImage pinG(QString::fromLatin1(":/pin_gray.png"));
        static const QImage pinY(QString::fromLatin1(":/pin_gold.png"));
        static const QImage pinD(QString::fromLatin1(":/pin_dark.png"));
        const QImage &si = on ? pinD : (pinned ? pinY : pinG);
        if (!si.isNull()) {
            const int st = 18;
            const QRect sr(144 - 6 - st, (36 - st) / 2, st, st);
            rp.save();
            rp.setRenderHint(QPainter::SmoothPixmapTransform, true);
            if (on && !pinned) rp.setOpacity(0.45);       // 金底上的未置顶星：暗色半透明
            rp.drawImage(sr, si);
            rp.restore();
        }
    }
    // r49：只有“选中的长名行”留给 drawLuts 画跑马灯；其它长名行仍画静态省略号文字
    {
        const int tw = ri.width() - 44;
        const bool fits = QFontMetrics(fntForText(13, on, name)).width(name) <= tw;
        if (fits)
            txtInkLeftVCentered(rp, QRect(ri.left() + 14, ri.top(), tw, ri.height()),
                name, 13, on, on ? kInk : kCream);
        else if (!on)
            txtInkLeftVCentered(rp, QRect(ri.left() + 14, ri.top(), tw, ri.height()),
                QFontMetrics(fntForText(13, on, name)).elidedText(name, Qt::ElideRight, tw), 13, on, on ? kInk : kCream);
    }
    return row;
}

// LUT 文件夹列行预渲染（不透明：滚动纯贴图）
static QImage lutFoldRowImage(const QString &name, bool on)
{
    QImage row(134, 32, QImage::Format_RGB32);
    row.fill(qRgb(0x12, 0x12, 0x12));
    QPainter rp(&row);
    rp.save();
    rp.setRenderHint(QPainter::Antialiasing, true);
    rp.setPen(Qt::NoPen);
    rp.setBrush(on ? kYellow : QColor(0x2A, 0x2A, 0x2A));
    rp.drawRoundedRect(QRectF(0, 0, 134, 32), 16, 16);
    rp.restore();
    const bool totalRow = name.startsWith(U("全部:")) && QFontMetrics(fntForText(13,on,name)).width(name)>106;
    const int tx = totalRow ? 9 : 14, tw = totalRow ? 118 : 106;   // “全部:共N个”适当增宽，避免3位数被截断
    txtInkLeftVCentered(rp, QRect(tx, 0, tw, 32),
        QFontMetrics(fntForText(13, on, name)).elidedText(name, Qt::ElideRight, tw), 13, on, on ? kInk : kCream);
    return row;
}

// r48：LUT 名称太长时横向循环滚动（名字 + 30px 间隔，循环）
static void drawLutMarquee(QPainter &p, const QRect &r, const QString &name, bool on, int offset)
{
    p.save();
    p.setClipRect(r, Qt::IntersectClip);   // 长名称滚过列表上沿时保留外层裁剪
    const QFont marqF = fntForText(13, on, name);
    p.setFont(marqF);
    p.setPen(on ? kInk : kCream);
    const QFontMetrics fm(marqF);
    const int tw = fm.width(name);
    const int period = tw + 30;
    QRect br = fm.tightBoundingRect(name); if (br.isEmpty()) br = fm.boundingRect(name);
    const int by = r.y() + (r.height() - br.height() + 1) / 2 - br.y();
    if (period > 4) {
        int x = r.left() - (offset % period);
        for (; x < r.right(); x += period)
            uiInk(p,QPoint(x, by), name);
    }
    p.restore();
}

void PCamWindow::onLutMarq()
{
    if (!m_fg || (m_surf != SLut && m_surf != SDev) || m_lutPickSaving) { m_lutMarqT->stop(); return; }   // 2026-12-23：SDev新增LUT名胶囊跑马灯
    if (m_surf == SDev && (m_dz.active || m_dz.zoom != qreal(1) || m_devBusy || m_devConfirmWait || m_devFade)) { m_lutMarqT->stop(); return; }   // 2026-12-24 性能：冲洗渐显/busy/等待定稿时停跑马灯，防80ms整屏drawDev绕过250ms节流抢CPU
    if (m_ui.travel) return; // The moving page already has its own snapshot.
    if (m_surf==SLut && (m_touchScr || m_drag || (m_kinSurf==2 && m_kinT->isActive()))) return;
    m_lutMarq += 2;                      // r49：50px/s → 25px/s（80ms 间隔）
    if (m_lutMarq > 100000) m_lutMarq = 0;
    if (m_surf == SDev) update(QRect(0, 0, 480, 40)); else update();   // 冲洗页只刷新左上胶囊，不整屏重绘
}

