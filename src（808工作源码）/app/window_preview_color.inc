// 曝光补偿增益（2^(ev/100) 固定点 ×65536）：对任意档位值都恒为正、无表洞、不反相
static int evGain16(int ev)
{
    ev = qBound(-400, ev, 400);
    const int ip = ev / 100;                // 整数档
    const int fp = ev - ip * 100;           // 小数部分
    int g = 65536 + fp * 454;               // 2^(fp/100) ≈ 1 + fp·0.00693
    if (ip >= 0) g <<= ip; else g >>= -ip;
    return qMax(1024, g);
}

// 曝光/白平衡三通道增益（16 位定点，65536=1×）；取景与 LUT 预览共用
// v1.2-beta r10 白平衡预览校准：
//   · 以「自动白平衡 = 中性」为基准，方向与真实白平衡一致：假设光源越暖 → 补偿越冷（红↓蓝↑）；
//   · 阴天的假设光源比日光更冷（6500K vs 5500K）→ 补偿更暖（红↑蓝↓）——旧值方向反了（阴天反而偏冷）；
//   · 荧光灯光色偏绿 → 需要洋红补偿（绿↓）；旧值只做了蓝↑，没压绿；
//   · 日光：轻微暖调（+3%R / −4%B）；白炽灯：强冷（−20%R / +32%B）。
static void previewGainRGB(int ev, int wb, int &gr, int &gg, int &gb)
{
    if (ev == 0 && wb == 0) return;                 // 全 1×
    const int evg = ev == 0 ? 65536 : evGain16(ev);
    gr = 65536; gg = 65536; gb = 65536;
    switch (wb) {
    case 1: gr = 67502; gb = 62915; break;              // 日光：轻微暖（R+3% B−4%）
    case 2: gr = 70779; gb = 58982; break;              // 阴天：更暖（R+8% B−10%）
    case 4: gr = 52429; gb = 86508; break;              // 白炽灯：强冷（R−20% B+32%）
    case 8: gg = 58982; gb = 69468; break;              // 荧光灯：洋红补偿（G−10% B+6%）
    }
    gr = qMax(1024, (int)(((qint64)gr * evg) >> 16));
    gg = qMax(1024, (int)(((qint64)gg * evg) >> 16));
    gb = qMax(1024, (int)(((qint64)gb * evg) >> 16));
}

// ISO 亮度增益（基准 ISO 400，×65536）：50→0.35× 100→0.5× 400→1× 800→1.4× 1600→2×
static int isoGain16(int iso)
{
    switch (iso) {
    case 50:   return 23170;
    case 100:  return 32768;
    case 200:  return 46341;
    case 400:  return 65536;
    case 800:  return 92682;
    case 1600: return 131072;
    case 3200: return 185364;
    }
    if (iso <= 0) return 65536;
    return 65536 + (iso - 400) * 30;        // 其他档位线性近似
}

// 画面调节面板三滑块命中（横向滑条）：21=饱和度 22=对比度 23=亮度
static int adjHit(const QPoint &p)
{
    for (int k = 0; k < 3; k++) {
        const int y = 118 + k * 82;
        if (p.x() >= 0 && p.x() <= 510 && p.y() >= y - 30 && p.y() <= y + 30) return 21 + k;   // r18：含左侧名称区（点名称→归零）
    }
    return 0;
}

// 横向滑条：像素位置 → 档位（r17：−50..+50，101 档）
static int adjPosToStep(int px)
{
    return qBound(-50, ((px - 150) * 100 + 170) / 340 - 50, 50);
}

static void mark(QPainter &p, int x, int yc, int kind, const QColor &c)
{
    if (kind == MkArrow) { for (int k = 0; k < 4; k++) p.fillRect(x + k, yc - 3 + k, 1, 7 - 2 * k, c); return; }
    if (kind == MkBack) { for (int k = 0; k < 4; k++) p.fillRect(x + 6 - k, yc - 3 + k, 1, 7 - 2 * k, c); return; }
    p.save(); p.setRenderHint(QPainter::Antialiasing, true);
    if (kind == MkDot) { p.setPen(Qt::NoPen); p.setBrush(c); p.drawEllipse(QRectF(x, yc - 3.5, 7, 7)); }
    else if (kind == MkCross) { p.setPen(QPen(c, 2, Qt::SolidLine, Qt::RoundCap)); p.drawLine(QPointF(x + 1, yc - 3), QPointF(x + 7, yc + 3)); p.drawLine(QPointF(x + 7, yc - 3), QPointF(x + 1, yc + 3)); }
    p.restore();
}
