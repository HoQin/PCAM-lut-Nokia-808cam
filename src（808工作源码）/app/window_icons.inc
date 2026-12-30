// 右栏图标按钮：只画金色图标（v1.2-beta r10：去掉灰色圆角底块 → 背景透明，只保留热区）
static void drawIconButton(QPainter &p, const QRectF &r, bool pressed, const QImage &img, qreal iconPx = 48)
{
    const QRectF rr = pressed ? r.translated(0, 2) : r;
    if (img.isNull()) return;
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const qreal s = iconPx;
    const QRectF ir(rr.left() + (rr.width() - s) / 2, rr.top() + (rr.height() - s) / 2, s, s);
    p.drawImage(ir, img);
    p.restore();
}

// 无描边圆角色块（设置页第二列选项：去掉白边，层级更清晰）
static void plateFlat(QPainter &p, const QRectF &r, bool on)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);   // 设置页第二列选项：不要描边（用户定稿）
    p.setBrush(on ? QColor(0xD4, 0xAF, 0x37) : QColor(0x2A, 0x2A, 0x2A));
    p.drawRoundedRect(r, 16, 16);
    p.restore();
}

static const char *kModeName[PCamWindow::MCount] = { "拍照", "夜景" };

