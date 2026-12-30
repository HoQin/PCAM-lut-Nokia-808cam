// ================================================================ 二级选项页（Belle 列表：平铺数值，滑动选择）
void PCamWindow::openOpt(int kind)
{
    if (m_devPending) return;   // 与 openSurface 同门：等进冲洗页期间禁止从六项/尺寸条绕过改参数或尺寸
    if (kind != 6) m_openSizeAfterReady = false;
    // v90fix：尺寸页绝不在相机重开/Opening/选尺寸后仍处于Ready快照的过渡窗口里建页（此时m_sizesSnap/画面可能是过渡态，实测必现空页）。
    // 记下用户意图，等这次重开走到稳定Ready后由onCamState自动打开。
    if (kind == 6 && m_camState == CamEngine::Failed && !m_openPending) {   // 审计修复：Failed 终态点尺寸条=重试重开相机（原只会置flag永远等不到Ready）
        m_openSizeAfterReady = true;
        GLOG("OPTOPEN(6) on Failed -> retry openEngine");
        QTimer::singleShot(10, this, SLOT(openEngine()));
        return;
    }
    if (kind == 6 && (m_camState != CamEngine::Ready || m_openPending || m_reopenAfterSizeChange)) {
        m_openSizeAfterReady = true;
        GLOG(QString("OPTOPEN(6) deferred until Ready state=%1 openPending=%2").arg((int)m_camState).arg(m_openPending ? 1 : 0));
        return;
    }
    if (kind == 6 && m_sizesSnap.isEmpty()) { GLOG("OPTOPEN(6) ignored: empty sizes"); return; }   // 防御：绝不建空尺寸页
    m_openWheel = QImage();     // 列表/语言/参数仅在同一次打开中有效
    m_openSizeAfterReady = false;
    if (m_optTrans) finishOptTransition();   // 防御：不留旧转场
    QImage transFromBg, transFromBar;
    const bool transAnimate = (kind != 6 && m_surf == SMain);   // 2026-12-25：仅左栏六按钮进选项页加 192ms OutCubic 转场；尺寸页/现有交互不变
    if (transAnimate) {
        // openOpt 绕过 openSurface，按相同规则结束主界面半按。转场中可能收不到松键。
        m_halfDown = false; m_afterShotHalf = false;
        m_optReopen = false;
        m_pageGuard.clear();   // 进入滚轮页后由 m_optTrans 隔离输入，不沿用上次收回的冷却
        // The outgoing column already exists. Only capture the destination background.
        if (m_barDirty) buildBar();
        transFromBar=m_bar;
        m_optTransBarRect=QRect(0,16,80,330);
        if (!transFromBar.isNull()) transFromBar=transFromBar.copy(m_optTransBarRect);
    }
    if (m_surf == SMain) {   // v3.2：选项页也走统一 AF 清理；旧版绕过 openSurface，surf=5 的迟到结果会留下旧绿/旧锁
        if (m_af == 1) camSend(m_cam, CamEngine::CmdCancelAf);
        if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
        if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }
        m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_shootAfterAf = false; m_afShotPending = false; m_afRetargetPending = false;   // v47
    }
    m_afShotPending = false; m_afRetargetPending = false;   // v47：离开主界面清掉AF完成后100ms抓拍令牌/抢占pending
    cancelPendingRetry();
    m_countT->stop(); m_count = 0;                  // r85：选项页不经 openSurface → 也要取消延时倒计时（否则到点会在选项页里偷拍）
    m_zoomUi = false; m_zoomSwPending = false; m_zoomSwApp = false; m_zoomT->stop();   // r85：变焦手势状态复位
    m_adjOpen = false;                              // 打开二级页：收起画面调节面板
    m_histBins.clear();                             // 2026-12-25：EV 直方图仅属于本次 EV 页，离开/重开立即清旧数据
    // Reopening the same wheel can reuse its bounded, text-checked metrics.
    // resetUiFonts invalidates them independently. Never reuse image or EV bins here.
    if (m_optKind != kind) m_optRows.clear();
    m_optKind = kind;
    m_optLabels.clear();
    m_optVals.clear();
    m_optSizes.clear();
    m_optSel = 0;
    m_optScroll = 0;
    m_optRowsSel = -9999;
    switch (kind) {
    case 0: m_optTitle = U("闪光灯");
        m_optLabels << U("开") << U("自动") << U("关") << U("去红眼");
        m_optVals << 2 << 1 << 0 << 8;
        m_optSel = m_optVals.indexOf(m_flash);
        break;
    case 1: {
        m_optTitle = U("曝光补偿");
        QList<int> v = m_evStepsSnap;
        if (v.isEmpty()) v << 0;                       // 不从 UI 伪造相机不支持的档位
        qSort(v.begin(), v.end(), qGreater<int>());     // 官方 EV Tumbler：Cxe 支持步、降序（正数在上，0 居中，负数在下）
        for (int i = 0; i < v.size(); i++) {
            m_optVals << v[i];
            m_optLabels << (v[i] == 0 ? U("0") : QString(U("%1%2")).arg(v[i] > 0 ? "+" : "").arg(v[i] / 100.0, 0, 'f', 1));
        }
        m_optSel = qMax(0, m_optVals.indexOf(m_ev));
        break;
    }
    case 2: m_optTitle = U("白平衡");
        m_optLabels << U("日光") << U("自动") << U("阴天") << U("白炽灯") << U("荧光灯");
        m_optVals << 1 << 0 << 2 << 4 << 8;
        m_optSel = m_optVals.indexOf(m_wb);
        break;
    case 3: {
        m_optTitle = U("ISO");
        QList<int> v = m_isoRatesSnap;
        for (int i = v.size() - 1; i >= 0; i--) { m_optLabels << QString::number(v[i]); m_optVals << v[i]; }   // 官方 ISO：倒序
        m_optLabels << U("自动"); m_optVals << 0;                                                              // 自动在末尾
        m_optSel = qMax(0, m_optVals.indexOf(m_iso));
        break;
    }
    case 4: m_optTitle = U("ND");
        m_optLabels << U("关闭") << U("自动") << U("打开");
        m_optVals << 1 << 0 << 2;
        m_optSel = qMax(0, m_optVals.indexOf(m_nd));   // 顺序已按官方改，不能再把 m_nd 当索引
        break;
    case 5: m_optTitle = U("对焦");
        {   // 无穷远 / 超焦 / 特写 / 自动（默认自动）；只显示相机支持的范围
            const unsigned fr = m_focusRangesSnap;
            static const int fv[4] = { 0x40, 0x20, 0x01, 0x00 };
            static const char *fn[4] = { "无穷远", "超焦", "特写", "自动" };
            for (int k = 0; k < 4; k++) {
                if (fv[k] != 0x00 && !(fr & (unsigned)fv[k])) continue;
                m_optVals << fv[k];
                m_optLabels << U(fn[k]);
            }
            m_optSel = qMax(0, m_optVals.indexOf(m_focus));
        }
        break;
    case 6: {
        m_optTitle = U("尺寸 · 画质");
        m_optLabels << U("自动");
        m_optSizes << QSize();
        m_optSel = 0;
        QList<QSize> s = m_sizesSnap;
        for (int i = 0; i < s.size(); i++) {
            if ((qint64)s[i].width() * s[i].height() > 12000000) continue;   // 全分辨率已移除
            if ((qint64)s[i].width() * s[i].height() < 5000000) continue;    // 删除 5MP 以下（保证真实有效像素）
            const int mp = (s[i].width() * (qint64)s[i].height() + 500000) / 1000000;
            m_optLabels << QString(U("%1MP")).arg(mp);                  // 只显示像素数
            m_optSizes << s[i];
            if (s[i] == m_resChoice) m_optSel = m_optSizes.size() - 1;
        }
        if (m_resAuto) m_optSel = 0;   // 自动档：高亮“自动”（即使m_resChoice缓存了上次5/8MP的实际值）
        break;
    }
    }
    if (m_optSel < 0) m_optSel = 0;
    m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0;                     // 进入页面：停止惯性滚动
    // 初始滚动：让当前选中项停在屏幕水平中轴线（垂直居中 y=180；如曝光 0 档打开即居中）
    m_optSnap = false; m_optSnapTo = 0;
    if (m_optKind != 6) m_optScroll = qBound(-117, m_optSel * 50 - 117, optScrollMax());   // 选项初始就在中心线
    m_optBgDirty = true;   // 进入选项页重建一次背景缓存
    // The wheel still belongs to the viewfinder. Keep the current
    // button read but never defer a tap to launch an external app.
    m_railOpenPending=0;
    m_pages.enter(SOpt);
    m_pressId = 0;
    m_pickNeedMousePress = m_pickNeedTouchBegin = true;   // 旧页的触摸尾部、合成鼠标移动和松手不跨页
    update();   // r55：同上，进选项页不再重建 bar/rail
    if (transAnimate) startOptOpenTransition(transFromBg, transFromBar);
    if (kind != 6) { m_wheelWarm.next = 0; if (!m_optTrans) queueWheelWarm(); }
}

// r87：选项页滚动上限统一：尺寸页两列按 max(列行数)*44+44-258；普通页按行数*46-302（与 drawOpt 完全一致）
int PCamWindow::optScrollMax() const
{
    if (m_optKind == 6) {
        int n43 = 0, n169 = 0;
        for (int i = 0; i < m_optSizes.size(); i++) {
            if (i == 0) continue;                                   // 自动
            if (m_optSizes[i].width() > m_optSizes[i].height() * 1.6) n169++; else n43++;
        }
        return qMax(0, qMax(n43 + 1, n169) * (36 + 8) + 44 - 258);
    }
    return qMax(-117, (m_optVals.size() - 1) * 50 - 117);   // 滚轮：每个选项都能滚到中心线；小表不能人为截到0
}

int PCamWindow::optAppliedIndex() const
{
    switch (m_optKind) {
    case 0: return m_optVals.indexOf(m_flash);
    case 1: return m_optVals.indexOf(m_ev);
    case 2: return m_optVals.indexOf(m_wb);
    case 3: return m_optVals.indexOf(m_iso);
    case 4: return m_optVals.indexOf(m_nd);
    case 5: return m_optVals.indexOf(m_focus);
    }
    return -1;
}

void PCamWindow::startOptWheelSnap()
{
    if (m_optKind == 6 || m_optVals.isEmpty()) return;
    int i = (m_optScroll + 142) / 50;            // 中心线 y=180 对应 row 中心 (y0=44+19)
    if (i < 0) i = 0;
    if (i >= m_optVals.size()) i = m_optVals.size() - 1;
    m_optSnapTo = i * 50 - 117;
    const int oldScroll = m_optScroll;
    if (i != optAppliedIndex()) {
        // 松手这一瞬间就应用目标值（中心线那个）——不再等吸附动画跑完，取值/对焦立即开始。
        m_optScroll = m_optSnapTo;
        m_optTapFromWheel = true;
        optTap(QPoint(320, 180));
        m_optTapFromWheel = false;
        if (m_surf != SOpt) return;               // optTap 打中空白把页面关了的话，不要再起动画
        m_optScroll = oldScroll;                  // 动画仍从原位置滑到中心线（纯视觉）
        { int oi = (oldScroll + 142) / 50; if (oi < 0) oi = 0; if (oi >= m_optVals.size()) oi = m_optVals.size() - 1; m_optSel = oi; }   // 首帧高亮仍跟随当前滚轮位置
    }
    m_kinSurf = 0; m_kinSpeed = 0;
    if (m_optScroll == m_optSnapTo) {
        m_optSnap = false; m_kinT->stop();
        m_optSel = i;   // 刚才的拖动或 optTap 已请求重绘，完全对齐时不用启动空动画。
        return;
    }
    m_optSnapFrom = m_optScroll;
    m_kinClk.start(); m_optSnap = true;
    m_kinT->start();                              // 16ms 动画到中心线
    GLOG(QString("OPT wheel snap -> %1 (%2)").arg(i).arg(m_optLabels.value(i)));
}

static bool optLabelIsNumeric(const QString &s)
{
    if (s.isEmpty()) return false;
    for (int i = 0; i < s.size(); ++i) {
        const QChar c = s.at(i);
        if (!(c.isDigit() || c == QLatin1Char('+') || c == QLatin1Char('-') || c == QLatin1Char('.') || c == QLatin1Char('%'))) return false;
    }
    return true;
}
// 2026-12-23：非等距滚轮映射——t为距中心的行槽距离(选中=0，相邻=1,2,3)。中心附近最宽、靠边渐紧并贴近上下边缘，同时视觉空隙更均匀：
// 用户忌讳数字4：选中→±1行68px、±1→±2行56px、±2→±3行38px => 累积偏移0/68/124/162（y=180、112/248、56/304、18/342）。
static int optWheelOffsetY(qreal t)
{
    if (t <= 0) return 0;
    if (t <= 1) return qRound(68.0 * t);
    if (t <= 2) return qRound(68.0 + 56.0 * (t - 1));
    return qRound(124.0 + 38.0 * (t - 2));
}
static int optWheelFontPx(qreal t, bool bigNumbers = false)
{
    // 汉字选项46/32/24/18；所有纯数字选项(EV/ISO等)58/38/28/20；槽中心精确取到，拖动中按t平滑过渡
    if (t < 0) t = 0;
    if (bigNumbers) {
        if (t <= 1) return qRound(58.0 - 20.0 * t);
        if (t <= 2) return qRound(38.0 - 10.0 * (t - 1));
        const qreal v = 28.0 - 8.0 * (t - 2);
        return v < 20 ? 20 : qRound(v);
    }
    if (t <= 1) return qRound(46.0 - 14.0 * t);
    if (t <= 2) return qRound(32.0 - 8.0 * (t - 1));
    const qreal v = 24.0 - 6.0 * (t - 2);
    return v < 18 ? 18 : qRound(v);
}

// 只在 GUI 线程准备当前滚轮的字图。低于常规 update 和输入的优先级，每次只处理一行。
// 转场首帧不做额外测字。切页、退后台或已经拖动时终止，事件本身不持有窗口外资源。
void PCamWindow::queueWheelWarm()
{
    if (m_wheelWarm.queued || m_wheelWarm.next >= 7) return;
    if (!m_wheelWarm.type) m_wheelWarm.type = QEvent::registerEventType();
    if (m_wheelWarm.type < QEvent::User) return;
    m_wheelWarm.queued = true;
    QCoreApplication::postEvent(this, new QEvent((QEvent::Type)m_wheelWarm.type), Qt::LowEventPriority - 1);
}

void PCamWindow::customEvent(QEvent *e)
{
    if (e->type() != m_wheelWarm.type) { QWidget::customEvent(e); return; }
    m_wheelWarm.queued = false;
    if (m_surf != SOpt || !m_fg || m_optKind == 6 || m_optTrans || m_optSnap ||
        m_touchScrolledList || m_drag || m_optSel < 0) return;
    const int order[] = {0, -1, 1, -2, 2, -3, 3};
    while (m_wheelWarm.next < 7) {
        const int i = m_optSel + order[m_wheelWarm.next++];
        if (i < 0 || i >= m_optLabels.size()) continue;
        wheelImage(i);
        queueWheelWarm();
        break;
    }
}

// 只保留 8 行最大字号白字和一行选中金字。符号单列，EV 数字始终以自身中心对齐。
const QImage &PCamWindow::wheelImage(int i)
{
    WheelSprite &s = m_wheelSprites[i & 7];
    const QString &val = m_optLabels.at(i);
    if (s.label != val || s.white.isNull()) {
        const bool sign = m_optKind == 1 && (val.startsWith(QLatin1Char('+')) || val.startsWith(QLatin1Char('-')));
        s.refPx = optWheelFontPx(0, optLabelIsNumeric(val));
        const QFont font = fntForText(s.refPx, true, val);
        const QFontMetrics fm(font);
        const QString number = sign ? val.mid(1) : val;
        const QRect ink = fm.tightBoundingRect(number);
        const QRect si = sign ? fm.tightBoundingRect(val.left(1)) : QRect();
        s.label = val;
        s.width = ink.width(); s.height = ink.height();
        s.signWidth = sign ? si.width() + 2 : 0;
        s.topPad = sign ? 2 + qMax(0, ink.top() - si.top()) : 2;
        const int bottom = sign ? 2 + qMax(0, si.bottom() - ink.bottom()) : 2;
        const int w = s.width + s.signWidth + 4, h = s.height + s.topPad + bottom;
        s.white = (w <= 360 && h <= 72 && !ink.isEmpty())
            ? QImage(w, h, QImage::Format_ARGB32_Premultiplied) : QImage();
        if (!s.white.isNull()) {
            s.white.fill(0);
            QPainter wp(&s.white); wp.setPen(Qt::white); wp.setFont(font);
            const int y = s.topPad - ink.top();
            wp.drawText(QPoint(2 + s.signWidth - ink.left(), y), number);
            if (sign) wp.drawText(QPoint(2 - si.left(), y), val.left(1));
        }
    }
    if (i != m_optSel || s.white.isNull()) return s.white;
    if (m_wheelGoldLabel != val || m_wheelGold.isNull()) {
        m_wheelGoldLabel = val;
        m_wheelGold = s.white.copy();
        if (!m_wheelGold.isNull()) {
            QPainter tint(&m_wheelGold); tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
            tint.fillRect(m_wheelGold.rect(), kYellow);
        }
    }
    return m_wheelGold;
}

// The size list is still supplied by ECam. Its bounded vocabulary is compiled
// from the installed fonts so a missing font-server glyph cannot erase a choice.
static const char kSizeLabels[] = "尺寸 · 画质|Size & Quality|4:3|16:9|画质|Quality|自动|Auto|标准|Std|高等|High|超精细|Fine|5MP|6MP|7MP|8MP|9MP|10MP|11MP|12MP";
static void sizeCaption(QPainter &p, const QRect &box, const QString &label, int px, const QColor &color)
{
    static const QStringList labels=QString::fromUtf8(kSizeLabels).split(QLatin1Char('|'));
    static const QImage sheet(QString::fromLatin1(":/size_labels.png"));
    const int row=labels.indexOf(label);
    if (row<0 || sheet.size()!=QSize(320,24*labels.size())) {
        txtInkCentered(p,box,label,px,true,color);
        return;
    }
    const int w=qMin(box.width(),160);
    const QRect source((color==kInk?160:0)+(160-w)/2,row*24,w,24);
    p.drawImage(box.topLeft()+QPoint((box.width()-w)/2,(box.height()-24)/2),sheet,source);
}

void PCamWindow::drawOpt(QPainter &p)
{
    // 透明悬浮选项（拍照预览可见）：左上角大标题汉字 + 靠左短胶囊列表 + 上下渐隐
    if (m_optKind == 6) {
        // 尺寸页：4:3 / 16:9 两列，短胶囊（刚好框住文字），只显示 MP
        const int y0 = 92, ih = 36, gap = 8;
        m_optScroll = qBound(0, m_optScroll, optScrollMax());   // r87：统一滚动上限（与 drawOpt 尺寸页原公式一致）
        int i43 = 0, i169 = 0;
        for (int i = 0; i < m_optSizes.size(); i++) {
            int col, row;
            if (i == 0) { col = 0; row = 0; }                       // 自动 → 左列顶
            else if (m_optSizes[i].width() > m_optSizes[i].height() * 1.6) { col = 1; row = i169++; }
            else { col = 0; row = i43++ + 1; }
            const int yy = y0 + row * (ih + gap) - m_optScroll;
            if (yy + ih < 78 || yy > 362) continue;                 // 平滑滚出（与底部一致）
            const QRect r(col == 0 ? 18 : 120, yy, 88, ih);
            const bool cur = i == m_optSel;
            if (cur) plateAmber(p, r, false, 18, kYellow); else plate(p, r, false, 18, kYellow);
            sizeCaption(p, r, m_optLabels[i], 16, cur ? kInk : kCream);
        }
        // 标题与列标题：纯汉字（无胶囊无背景条）；列标题金色
        sizeCaption(p, QRect(0, 8, portrait()?328:640, 34), m_optTitle, 20, kCream);
        sizeCaption(p, QRect(18, 48, 88, 30), U("4:3"), 16, kYellow);
        sizeCaption(p, QRect(120, 48, 88, 30), U("16:9"), 16, kYellow);
        sizeCaption(p, QRect(222, 48, 88, 30), U("画质"), 16, kYellow);
        // 画质列：三个选项（当前项金色高亮）
        { static const char *qn[3] = { "标准", "高等", "超精细" };
          static const int qv[3] = { 80, 90, 100 };
          for (int i = 0; i < 3; i++) {
              const QRect qr(222, 92 + i * 44, 88, 36);
              const bool cur = m_jpegQ == qv[i];
              if (cur) plateAmber(p, qr, false, 18, kYellow); else plate(p, qr, false, 18, kYellow);
              sizeCaption(p, qr, U(qn[i]), 16, cur ? kInk : kCream);
          }
        }
        // （构图选项已移入「设置」页）
        return;
    }
    // 普通选项页：顶部功能名和顶栏全部删掉，只留中心线大字滚轮（2026-12-23：7行，行距50，全屏高度铺开；所有纯数字选项(EV/ISO等)字号58/38/28/20、其它汉字字号46/32/24/18；EV数字部分统一x=320、正负号挂左；其它列整串墨迹中心x=320；y=180选中中心，越靠外越小并渐隐）；空白处点击退出。
    const int n = m_optVals.size();
    m_optScroll = qBound(-117, m_optScroll, optScrollMax());
    static QImage galArrowL(QString::fromLatin1(":/arrow_left_gray.png"));
    static QImage galArrowR(QString::fromLatin1(":/arrow_right_gray.png"));
    p.save();
    p.setClipRect(QRect(0, 0, 640, 360));   // 2026-12-23：7行铺开，使用全屏高度，最外行也能显示
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const int centerY = 180;   // 屏幕几何中心(320,180)：y=180横中线；x=320竖中线
    const qreal optU = (m_optScroll + 117) / 50.0;   // 当前中心索引（可带小数，拖动中连续）
    // 最多七个可见标签。长 EV 列表只遍历中心附近的槽，实际显隐仍由原来的 3.45 判断。
    const int row = (m_optScroll + 117) / 50;
    const int end = qMin(n, row + 5);
    // 刚进页尚未完成预热时，第一帧只使用现成的字图。跳过多档时每帧最多补一行。
    bool allowNewSprite = !m_wheelWarm.queued;
    for (int i = qMax(0, row - 3); i < end; i++) {
        const qreal optDelta = (qreal)i - optU, optT = qAbs(optDelta);
        if (optT > 3.45) continue;   // 选中±0..±3行可见；再外的行滚入/滚出
        const int cy = centerY + (optDelta < 0 ? -optWheelOffsetY(optT) : optWheelOffsetY(optT));
        const int d = qAbs(cy - centerY);
        const QString &val = m_optLabels.at(i);
        const int fs = optWheelFontPx(optT, optLabelIsNumeric(val));   // EV/ISO数字58/38/28/20；汉字46/32/24/18
        int alpha = 255;
        alpha = qBound(0, 255 * (200 - d) / 200, 255);   // 越靠边越淡：偏移68≈168,124≈97,162≈48
        QColor col = (i == m_optSel) ? kYellow : QColor(255, 255, 255);
        col.setAlpha(alpha);
        // 只按 (行槽,字号) 缓存测量结果。重开页清空，标签变化或滚动跨槽自动重测。
        const bool evSigned = (m_optKind == 1 && (val.startsWith(QLatin1Char('+')) || val.startsWith(QLatin1Char('-'))));
        // 拖动、吸附的中间帧沿用原字号曲线，最大字号字图只做平滑缩小。
        // 停稳和内存不足时走下方原生绘制，不把取景、直方图或箭头烘进字图。
        const WheelSprite &s = m_wheelSprites[i & 7];
        const bool cached = s.label == val && !s.white.isNull();
        if ((m_touchScrolledList || m_drag || m_optSnap) && (m_optScroll + 117) % 50 && (cached || allowNewSprite)) {
            if (!cached) allowNewSprite = false;
            const QImage &glyph = wheelImage(i);
            if (!glyph.isNull()) {
                const qreal scale = qreal(fs) / s.refPx;
                const qreal x = 320 - (s.width * 0.5 + s.signWidth) * scale;
                const qreal y = cy - s.height * 0.5 * scale;
                const qreal opacity = p.opacity();
                p.setOpacity(opacity * alpha / 255.0);
                p.drawImage(QRectF(x - 2 * scale, y - s.topPad * scale, glyph.width() * scale, glyph.height() * scale), glyph);
                p.setOpacity(opacity);
                if (i == m_optSel) {
                    const int right = qRound(320 + s.width * scale * 0.5);
                    const int ah = 20, gap = 26, ay = centerY - ah / 2;
                    const int awL = galArrowL.isNull() ? 14 : ah * galArrowL.width() / galArrowL.height();
                    const int awR = galArrowR.isNull() ? 14 : ah * galArrowR.width() / galArrowR.height();
                    if (!galArrowR.isNull()) p.drawImage(QRect(qRound(x) - gap - awR, ay, awR, ah), galArrowR);
                    if (!galArrowL.isNull()) p.drawImage(QRect(right + gap, ay, awL, ah), galArrowL);
                }
                continue;
            }
        }
        WheelText &text = m_optRows[((i & 7) << 6) | fs];
        if (text.label != val) {
            text.font = fntForText(fs, true, val);
            const QFontMetrics fm(text.font);
            text.number = evSigned ? val.mid(1) : val;
            text.sign = evSigned ? val.left(1) : QString();
            text.ink = fm.tightBoundingRect(text.number);
            if (evSigned) text.signInk = fm.tightBoundingRect(text.sign);
            text.label = val;
        }
        p.setFont(text.font); p.setPen(col);
        // EV 数字共用中轴，符号单独挂左。颜色、渐隐和箭头位置随当前触点逐帧更新。
        if (evSigned) {
            const QString &sign = text.sign, &num = text.number;
            const QRect &nb = text.ink, &sb = text.signInk;
            const int dy = qRound(cy - nb.top() - nb.height() / 2.0);
            const int dx = qRound(320 - nb.left() - nb.width() / 2.0);
            const int gapSign = 2;
            const int sx = qRound(320 - nb.width() / 2.0 - gapSign - sb.left() - sb.width());
            uiInk(p,QPoint(dx, dy), num);   // 所有EV数字部分共同轴x=320
            uiInk(p,QPoint(sx, dy), sign);  // 符号固定挂数字左侧
            if (i == m_optSel) {
                const int leftInk = qRound(320 - nb.width() / 2.0 - gapSign - sb.width());
                const int rightInk = qRound(320 + nb.width() / 2.0);
                const int ah = 20, gap = 26;
                const int awL = galArrowL.isNull() ? 14 : ah * galArrowL.width() / galArrowL.height();
                const int awR = galArrowR.isNull() ? 14 : ah * galArrowR.width() / galArrowR.height();
                const int ay = centerY - ah / 2;
                // 2026-12-23：箭头按实际墨迹左右边界各留26px，左右距离严格一致（符号挂左后不再用居中对称的假边界）
                if (!galArrowR.isNull()) p.drawImage(QRect(leftInk - gap - awR, ay, awR, ah), galArrowR);
                if (!galArrowL.isNull()) p.drawImage(QRect(rightInk + gap, ay, awL, ah), galArrowL);
            }
            continue;
        }
        const QRect &bb = text.ink;
        uiInk(p,QPoint(qRound(320 - bb.left() - bb.width() / 2.0), qRound(cy - bb.top() - bb.height() / 2.0)), val);   // 其它列整串墨迹bbox中心x=320、垂直居中
        if (i == m_optSel) {
            const int leftInk = qRound(320 - bb.width() / 2.0), rightInk = qRound(320 + bb.width() / 2.0);
            const int ah = 20, gap = 26;
            const int awL = galArrowL.isNull() ? 14 : ah * galArrowL.width() / galArrowL.height();
            const int awR = galArrowR.isNull() ? 14 : ah * galArrowR.width() / galArrowR.height();
            const int ay = centerY - ah / 2;
            if (!galArrowR.isNull()) p.drawImage(QRect(leftInk - gap - awR, ay, awR, ah), galArrowR);
            if (!galArrowL.isNull()) p.drawImage(QRect(rightInk + gap, ay, awL, ah), galArrowL);
        }
    }
    p.restore();
    if (m_optKind == 1) {
        // Undo the upright wheel's offset before anchoring the graph to the screen.
        p.save();
        if (portrait()) p.translate(140,-140);
        p.translate(10,8); drawEvHistogram(p, m_histBins);
        p.restore();
    }
    // （辅助对焦开关已移入「设置」页）
}

