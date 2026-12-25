// v1.2-beta r22：降噪引擎（内存优化版）
//  - 亮度：自导向滤波 guided filter（He/Sun/Tang 2010）整数版：a=var/(var+eps), b=mean−a·mean,
//    q=mean(a)·I+mean(b)；盒式滑窗 O(N)，无浮点；
//  - 只处理块均值 < 220（含亮部，≥220极亮保留）；
//  - 提速：mul/shift 代替每像素除法 + eps 查表；
//  - r22 内存：窗口和改 16 位（u8 平面窗口和 ≤ 255*169=43095 < 65536），平方和直算（不另开 n*4 的 sq 数组），
//    中间向量用作用域及时释放 —— 8MP 图像峰值内存从 ~300MB 降到 ~120MB 级（修 8MP 下 NR 卡死/闪退）；
//  - 色度：Cb/Cr 大半径盒式平滑（同样只对暗部/中间调块）；
//  - 负档：细节增强（亮度 3×3 USM 锐化）+ 高斯噪点（4 个均匀随机数之和的 CLT 高斯近似，σ 随档位增大）。
//  - r88 12MP 内存安全：引导滤波的 s1/s2/sa/sb 与盒式和的整幅 tmp 全部改为逐行流式（只占 O(w)），
//    12MP 峰值额外堆从 ~180MB 降到 ~60MB（含 img 约 108MB）；入口再按剩余堆估算，不足则优雅跳过；
//    分配失败由 std::bad_alloc 兜底 catch（img 在最终写回前未被改动）→ 不闪退。
#include "noisered.h"
#include "glog.h"
#include <QVector>
#include <QTime>
#include <cmath>
#include <new>
#ifdef Q_OS_SYMBIAN
#include <e32std.h>
#include <hal.h>
#endif

QAtomicInt g_jobAbort(0);

// r88：流式盒式窗口（只保留 O(w) 的「列累加」缓冲，不再分配整幅 tmp）。
//      先按列滑动求 (2r+1) 行的垂直和，再做水平滑窗；整数加法可交换，窗口和范围不变
//      （u8 平面 ≤ 255*169 = 43095；平方和 ≤ 65025*169 = 10989225 < 2^32），与旧版逐点结果完全一致。
//      square=true 时累加 v*v，只配 T=quint32 使用；T=quint16 时用于普通 u8 平面（窗口和 ≤ 43095）。
//      row(y,dst) 必须按 y=0,1,2… 顺序调用；返回 false = g_jobAbort 已置位（调用方立即退出）。
template <class T>
class BoxWindow
{
public:
    BoxWindow(const QVector<quint8> &src, int w, int h, int r, bool square, const QAtomicInt *abortFlag = &g_jobAbort)
        : m_src(src.constData()), m_w(w), m_h(h), m_r(r), m_square(square), m_col(w), m_y(-1), m_abort(abortFlag) {}

    bool row(int y, T *dst)
    {
        if (m_abort && *m_abort) return false;   // r93：中止标志由调用方传入（主线程即时预览传 0 → 不受 g_jobAbort 影响）
        if (m_y < 0) {                                  // 第 0 行：上边界 clamp 到行 0
            m_col.fill(0);
            for (int k = -m_r; k <= m_r; k++) addRow(qBound(0, k, m_h - 1), 1);
        } else {
            addRow(qMin(m_h - 1, y + m_r), 1);
            addRow(qMax(0, y - m_r - 1), -1);
        }
        m_y = y;
        quint32 s = 0;
        for (int x = -m_r; x <= m_r; x++) s += m_col[qBound(0, x, m_w - 1)];
        dst[0] = (T)s;
        for (int x = 1; x < m_w; x++) {
            s += m_col[qMin(m_w - 1, x + m_r)];
            s -= m_col[qMax(0, x - m_r - 1)];
            dst[x] = (T)s;
        }
        return true;
    }
private:
    void addRow(int ry, int sign)
    {
        const quint8 *row = m_src + ry * m_w;
        quint32 *col = m_col.data();
        if (m_square) {
            for (int x = 0; x < m_w; x++) {
                const quint32 v = row[x];
                if (sign > 0) col[x] += v * v; else col[x] -= v * v;
            }
        } else {
            for (int x = 0; x < m_w; x++) {
                if (sign > 0) col[x] += row[x]; else col[x] -= row[x];
            }
        }
    }
    const quint8 *m_src;
    int m_w, m_h, m_r;
    bool m_square;
    QVector<quint32> m_col;
    int m_y;
    const QAtomicInt *m_abort;
};

// 2026-12-23（10:32压力日志优化）：成对盒窗合一。导向滤波两遍本来各建两个BoxWindow：
//   第一遍 Y（普通和）与 Y²（平方和），第二遍 A与B。每个BoxWindow每行都自己 addRow 两次，整幅源被反复读。
//   本类同时维护两套列和，行流式一次完成，算术与分开两个BoxWindow完全一致（逐点结果不变、内存仍O(w)），
//   只省重复读取/循环调度。全尺寸4000×3000 r=8最重路径尤其受益；不改算法/半径/输出。
template <class T>
class BoxWindow2
{
public:
    BoxWindow2(const QVector<quint8> &srcA, const QVector<quint8> &srcB, int w, int h, int r, bool squareA, bool squareB, const QAtomicInt *abortFlag = &g_jobAbort)
        : m_srcA(srcA.constData()), m_srcB(srcB.constData()), m_w(w), m_h(h), m_r(r), m_squareA(squareA), m_squareB(squareB), m_colA(w), m_colB(w), m_y(-1), m_abort(abortFlag) {}

    bool row(int y, T *dstA, T *dstB)
    {
        if (m_abort && *m_abort) return false;
        if (m_y < 0) {
            m_colA.fill(0); m_colB.fill(0);
            for (int k = -m_r; k <= m_r; k++) addRow(qBound(0, k, m_h - 1), 1);
        } else {
            addRow(qMin(m_h - 1, y + m_r), 1);
            addRow(qMax(0, y - m_r - 1), -1);
        }
        m_y = y;
        quint32 sA = 0, sB = 0;
        for (int x = -m_r; x <= m_r; x++) { const int i = qBound(0, x, m_w - 1); sA += m_colA[i]; sB += m_colB[i]; }
        dstA[0] = (T)sA; dstB[0] = (T)sB;
        for (int x = 1; x < m_w; x++) {
            const int a = qMin(m_w - 1, x + m_r), b = qMax(0, x - m_r - 1);
            sA += m_colA[a]; sA -= m_colA[b];
            sB += m_colB[a]; sB -= m_colB[b];
            dstA[x] = (T)sA; dstB[x] = (T)sB;
        }
        return true;
    }
private:
    void addRow(int ry, int sign)
    {
        const quint8 *rowA = m_srcA + ry * m_w, *rowB = m_srcB + ry * m_w;
        quint32 *colA = m_colA.data(), *colB = m_colB.data();
        if (m_srcA == m_srcB && !m_squareA && m_squareB) {     // 第一遍：同一Y，Y普通和与Y²一起算
            for (int x = 0; x < m_w; x++) { const quint32 v = rowA[x]; if (sign > 0) { colA[x] += v; colB[x] += v * v; } else { colA[x] -= v; colB[x] -= v * v; } }
        } else if (!m_squareA && !m_squareB) {                 // 第二遍：A/B普通和一起读
            for (int x = 0; x < m_w; x++) { if (sign > 0) { colA[x] += rowA[x]; colB[x] += rowB[x]; } else { colA[x] -= rowA[x]; colB[x] -= rowB[x]; } }
        } else {
            for (int x = 0; x < m_w; x++) {
                if (m_squareA) { const quint32 v = rowA[x]; if (sign > 0) colA[x] += v * v; else colA[x] -= v * v; } else { if (sign > 0) colA[x] += rowA[x]; else colA[x] -= rowA[x]; }
                if (m_squareB) { const quint32 v = rowB[x]; if (sign > 0) colB[x] += v * v; else colB[x] -= v * v; } else { if (sign > 0) colB[x] += rowB[x]; else colB[x] -= rowB[x]; }
            }
        }
    }
    const quint8 *m_srcA, *m_srcB;
    int m_w, m_h, m_r; bool m_squareA, m_squareB;
    QVector<quint32> m_colA, m_colB; int m_y; const QAtomicInt *m_abort;
};

// u8 平面盒式窗口求和 → quint16（全幅输出版：正档/色度仍用；临时内存只剩 O(w)）。
// r83：中止时清空 dst（调用方随后检查 g_jobAbort 退出，避免用空数组越界读）。
static void boxSum8(const QVector<quint8> &src, QVector<quint16> &dst, int w, int h, int r, const QAtomicInt *abortFlag = &g_jobAbort)
{
    dst.resize(w * h);
    BoxWindow<quint16> win(src, w, h, r, false, abortFlag);
    quint16 *d = dst.data();
    for (int y = 0; y < h; y++) {
        if (!win.row(y, d + y * w)) { dst.clear(); return; }
    }
}

// 色度 rc 可到8：17×17 窗口和最大 255*289=73695，quint16 会回绕（全尺寸成片暗部中间调偏色）。
// 色度专用 32 位输出；A/B、亮度最大 r<=4，原 quint16 版仍安全。
static void boxSum8Wide(const QVector<quint8> &src, QVector<quint32> &dst, int w, int h, int r, const QAtomicInt *abortFlag = &g_jobAbort)
{
    dst.resize(w * h);
    BoxWindow<quint32> win(src, w, h, r, false, abortFlag);
    quint32 *d = dst.data();
    for (int y = 0; y < h; y++) {
        if (!win.row(y, d + y * w)) { dst.clear(); return; }
    }
}

// 颗粒噪声：低格点随机值 + smoothstep 双线性插值；格点距越大，颗粒越大且边缘仍然柔和（非每像素白噪声）。
static inline quint32 grainHash(quint32 seed, int x, int y)
{
    quint32 h = seed ^ ((quint32)x * 0x9E3779B1u) ^ ((quint32)y * 0x85EBCA77u);
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}

// 审计修复（用户真机）：加噪点颗粒最大(+50)按“整张图片像素数(MP)”适配，不只看宽度；锚点 5MP=1.8px、8MP=2.9px、12MP=4.2px。
// 4:3/16:9 同像素数同颗粒；5MP以下按 sqrt 平滑缩小；≥12MP封顶4.2px；预览用 refWidth 还原源图MP后再按处理宽等比缩小。
static double grainBaseForPixels(double pixels)
{
    if (pixels <= 0.0) return 1.8;
    if (pixels >= 12000000.0) return 4.2;   // 用户硬上限：最高就是4.2px，12MP以上不再增长
    if (pixels >= 8000000.0) return 2.9 + (pixels - 8000000.0) / 4000000.0 * (4.2 - 2.9);
    if (pixels >= 5000000.0) return 1.8 + (pixels - 5000000.0) / 3000000.0 * (2.9 - 1.8);
    return 1.8 * ::sqrt(pixels / 5000000.0);
}

static bool nrApplyCore(QImage &img, int level, int refWidth, int jpegQuality, const QAtomicInt *abortFlag, quint32 seedOverride = 0)
{
    if (img.isNull() || level == 0) return true;
    const int w = img.width(), h = img.height();
    if (w < 4 || h < 4) return true;
    const int n = w * h;
    const int lv = qBound(1, qAbs(level), 50);

    // r88：堆预检 —— 本函数峰值「额外」堆约为 5 字节/像素（Y/Cb/Cr 3 + A/B 2；正档 s1、色度 sc 都只多 2，
    //      更小），按 6n + 2MB 留余量估算。12MP 预检门槛 ~74MB；不够就在动任何像素之前直接返回（img 原样），
    //      绝不冒险分配 → 不闪退；未超过上限的机型/图像仍照常走质感调节。
    //      可用内存 = 当前线程堆里的空闲（User::Available 的返回值；形参只是最大空闲块）+ 系统空闲 RAM
    //      （堆还能向系统要内存，两者相加才不保守）。取不到读数就跳过预检，由下面的 bad_alloc 兜底。
#ifdef Q_OS_SYMBIAN
    {
        TInt biggest = 0;
        const TInt heapFree = User::Available(biggest);
        TInt ramFree = 0;
        const bool haveRam = (HAL::Get(HALData::EMemoryRAMFree, ramFree) == KErrNone && ramFree >= 0);   // r89：读失败≠0 空闲
        const quint64 avail = (quint64)(heapFree > 0 ? heapFree : 0) + (quint64)(haveRam ? ramFree : 0);
        if (haveRam && heapFree > 0) {      // r89：读数不全（不支持/失败）就跳过预检，交给 bad_alloc 兜底；绝不误判「没内存」把 NR 全禁
            const quint64 need = (quint64)n * ((level < 0) ? 13 : 10) + 2u * 1024u * 1024u;   // 2026-12-24：计入detach 4n与负档色度sc 4n；正档10n/负档13n
            if (need > 150u * 1024u * 1024u) { GLOG(QString("NR skipped: job too large %1x%2 level=%3 need=%4KB").arg(w).arg(h).arg(level).arg((qulonglong)(need / 1024))); return false; }   // 256MB堆保护
            if (avail < need) {
                try {
                    GLOG(QString("NR skipped: low memory %1x%2 level=%3 avail=%4KB need=%5KB")
                         .arg(w).arg(h).arg(level).arg((qulonglong)(avail / 1024)).arg((qulonglong)(need / 1024)));
                } catch (...) {}
                return false;
            }
        }
    }
#endif

    // r90：格式转换 / detach 挪到堆预检之后 —— 预检不过时 img 保持原格式原样（之前先 convert 会改 format）
    if (img.format() != QImage::Format_RGB32 && img.format() != QImage::Format_ARGB32) {
        QImage conv = img.convertToFormat(QImage::Format_RGB32);
        if (conv.isNull()) return false;          // 转换分配失败 → 保留原图返回，不把 img 变成 null
        img = conv;
    }
    img.detach();

    // ---- RGB → YCbCr（BT.601，整数）----
    QVector<quint8> Y(n), Cb(n), Cr(n);
    for (int y = 0; y < h; y++) {
        const QRgb *ln = (const QRgb *)img.constScanLine(y);
        quint8 *ry = Y.data() + y * w, *rcb = Cb.data() + y * w, *rcr = Cr.data() + y * w;
        for (int x = 0; x < w; x++) {
            const QRgb c = ln[x];
            const int r = qRed(c), g = qGreen(c), b = qBlue(c);
            ry[x]  = (quint8)qBound(0, (77 * r + 150 * g + 29 * b) >> 8, 255);
            rcb[x] = (quint8)qBound(0, 128 + ((-43 * r - 85 * g + 128 * b) >> 8), 255);
            rcr[x] = (quint8)qBound(0, 128 + ((128 * r - 107 * g - 21 * b) >> 8), 255);
        }
    }

    if (abortFlag && *abortFlag) return false;
    if (level < 0) {   // r40：两端对调 —— 左（负档）= 质感减弱（导向滤波降噪）；右（正档）= 质感增强（细节+颗粒）
        // ---- 亮度：自导向滤波（guided filter）整数版 ----
        // r26：预览小图按比例缩小半径（refWidth=原图宽；eps 是亮度方差量纲，与分辨率无关 → 不缩放）
        const double sf = (refWidth > 0 && refWidth > w) ? (double)w / (double)refWidth : 1.0;
        int r = 1 + (lv - 1) * 7 / 49;             // v81：1→8（17×17 最大）
        // 用户真机(10:0x)：负档整体再减1/5（在4/3基础上×4/5=16/15；r最大9≈19×19）
        r = (int)(r * 16.0 / 15.0 + 0.5); if (r > 9) r = 9;
        if (sf < 1.0) { r = (int)(r * sf + 0.5); if (r < 1) r = 1; }   // v84：按比例缩半径，最小1（不抬高到2，避免预览比成片更糊；成片r最大8）
        // 用户真机：预览降得猛、成片降不动——预览缩图方差约按sf²缩小，eps若不缩则a=var/(var+eps)远小于成片→预览过度平滑。
        // eps 随 sf² 缩放（成片sf=1不变）；最小1，保证预览/成片 guided 强度同比例。
        // 用户真机(10:0x)：负档整体再减1/5（4/3×4/5=16/15；lv50 1888→1510，lv1 58.7→46.9）
        const double epsBase = (16.0 + lv * 28.0) * (16.0 / 15.0);
        int eps = (int)(epsBase * (double)sf * (double)sf + 0.5);
        if (eps < 1) eps = 1;
        const int win = (2 * r + 1) * (2 * r + 1);
        const int mulWin = (65536 + win / 2) / win; // 乘−移位代替每像素除法（ARM11 除法很贵）

        // r16 + v81 + 用户真机：块均值 < 220 才处理（覆盖中间调/亮部噪点；≥220极亮保留）
        const int BS = (sf < 1.0) ? qMax(2, (int)(16 * sf + 0.5)) : 16;   // r26：预览按比例缩块（最小2；4时小预览/竖拍块相对成片过大，预览NR偏强）
        const int bw = (w + BS - 1) / BS, bh = (h + BS - 1) / BS;
        QVector<quint8> act(bw * bh);
        int nAct = 0;
        for (int by = 0; by < bh; by++) {
            const int y0 = by * BS, y1 = qMin(h, y0 + BS);
            for (int bx = 0; bx < bw; bx++) {
                const int x0 = bx * BS, x1 = qMin(w, x0 + BS);
                int s = 0;
                for (int y = y0; y < y1; y++) {
                    const quint8 *row = Y.constData() + y * w;
                    for (int x = x0; x < x1; x++) s += row[x];
                }
                if (s < (x1 - x0) * (y1 - y0) * 220) { act[by * bw + bx] = 1; nAct++; }   // 用户定稿阈值220：亮部噪点也纳入，≥220极亮保留
            }
        }
        if (nAct == 0) return true;                     // 整张都是高光 → 无需降噪，原样返回

        QVector<quint8> A(n, 255), B(n, 0);        // 未处理区 = 恒等（a=255,b=0），边缘过渡自然
        {
            // eps 查表：a = var*256/(var+eps) → 免每像素除法（65536 项，构表 ~几 ms）
            QVector<quint8> atab(65536);
            for (int v = 0; v < 65536; v++) { int a = v * 256 / (v + eps); atab[v] = (quint8)(a > 255 ? 255 : a); }
            const quint8 *ptab = atab.constData();
            // r88：引导滤波改为「逐行流式」，不再整幅分配 s1(16 位)/s2(32 位)/sa/sb(16 位)：
            //      第一遍只读 Y，用 O(w) 的列累加滚动求出 Y/Y² 的窗口和，当场算该行 a/b 写入 A/B；
            //      第二遍只读 A/B（不再读 Y），同样逐行求 A/B 的窗口和并直接合成 q 写回 Y。
            //      分两遍是为了避免「边算窗口和边原地改写 Y」把滑出窗口的旧行减成新值；
            //      整数加法可交换、窗口和范围不变 → 与旧版整幅算法逐点结果完全一致。
            {
                BoxWindow2<quint32> winYY(Y, Y, w, h, r, false, true, abortFlag);   // 2026-12-23：Y和Y²合一（输出同两个BoxWindow）
                QVector<quint32> rowY(w);
                QVector<quint32> rowY2(w);
                for (int y = 0; y < h; y++) {
                    if (!winYY.row(y, rowY.data(), rowY2.data())) return false;   // r83：中止即退出
                    quint8 *paRow = A.data() + y * w;
                    quint8 *pbRow = B.data() + y * w;
                    const quint8 *actRow = act.constData() + (y / BS) * bw;
                    const quint8 *yRow = Y.constData() + y * w;
                    for (int x = 0; x < w; x++) {
                        if (!actRow[x / BS] || yRow[x] >= 220) continue;   // 仅极亮(≥220)保持原样（用户定稿220）
                        // r100：乘 mulWin 后四舍五入再 >>16（原来截断：r=2 时平场 Y=100 算成 mean=99 → var=197 假方差）
                        const int mean = (int)(((quint64)rowY[x] * mulWin + 32768) >> 16);
                        const int m2 = (int)(((quint64)rowY2[x] * mulWin + 32768) >> 16);
                        int var = m2 - mean * mean;
                        if (var < 0) var = 0;
                        if (var > 65535) var = 65535;
                        const int a = ptab[var];
                        paRow[x] = (quint8)a;
                        pbRow[x] = (quint8)qBound(0, mean - ((a * mean) >> 8), 255);
                    }
                }
            }
            {
                BoxWindow2<quint32> winAB(A, B, w, h, r, false, false, abortFlag);   // 2026-12-23：A/B窗口合一，输出同两个BoxWindow
                QVector<quint32> rowA(w), rowB(w);
                quint8 *py = Y.data();
                for (int y = 0; y < h; y++) {
                    if (!winAB.row(y, rowA.data(), rowB.data())) return false;   // r83：中止即退出
                    const quint8 *arow = act.constData() + (y / BS) * bw;
                    const int yw = y * w;
                    for (int x = 0; x < w; x++) {
                        const int i = yw + x;
                        if (!arow[x / BS] || py[i] >= 220) continue;   // 高光边缘保留（≥220），其余降噪
                        const int ab = (int)(((quint64)rowA[x] * mulWin + 32768) >> 16);
                        const int bb = (int)(((quint64)rowB[x] * mulWin + 32768) >> 16);
                        const int q = ((ab * py[i] + 128) >> 8) + bb;
                        py[i] = (quint8)qBound(0, q, 255);
                    }
                }
            }
        }
        A = QVector<quint8>(); B = QVector<quint8>();

        if (abortFlag && *abortFlag) return false;
        // ---- 色度：大半径盒式平滑（同样只处理暗部/中间调块）----
        int rc = 2 + lv * 16 / 50;                  // v81：2..18 → 5×5 … 37×37
        // 用户真机(10:0x)：彩噪半径在4/3基础上×4/5（最大19≈39×39），整体再减1/5
        rc = (int)(rc * 16.0 / 15.0 + 0.5); if (rc > 19) rc = 19;
        if (sf < 1.0) { rc = (int)(rc * sf + 0.5); if (rc < 1) rc = 1; }   // v84：按比例缩半径，最小1（与成片一致性优先）
        const int winc = (2 * rc + 1) * (2 * rc + 1);
        const int mulC = (65536 + winc / 2) / winc;
        QVector<quint32> sc;                      // 32位：rc=8时窗口和可达73695
        boxSum8Wide(Cb, sc, w, h, rc, abortFlag);
        if (abortFlag && *abortFlag) return false;   // r83：中止即退出，别用被清空的窗口和数组越界
        {
            const quint32 *psc = sc.constData();
            quint8 *pcb = Cb.data();
            for (int y = 0; y < h; y++) {
                const quint8 *arow = act.constData() + (y / BS) * bw;
                const int yw = y * w;
                for (int x = 0; x < w; x++) {
                    if (!arow[x / BS]) continue;
                    const int i = yw + x;
                    pcb[i] = (quint8)qMin(255, (int)(((quint64)psc[i] * mulC + 32768) >> 16));
                }
            }
        }
        boxSum8Wide(Cr, sc, w, h, rc, abortFlag);
        if (abortFlag && *abortFlag) return false;   // r83：中止即退出，别用被清空的窗口和数组越界
        {
            const quint32 *psc = sc.constData();
            quint8 *pcr = Cr.data();
            for (int y = 0; y < h; y++) {
                const quint8 *arow = act.constData() + (y / BS) * bw;
                const int yw = y * w;
                for (int x = 0; x < w; x++) {
                    if (!arow[x / BS]) continue;
                    const int i = yw + x;
                    pcr[i] = (quint8)qMin(255, (int)(((quint64)psc[i] * mulC + 32768) >> 16));
                }
            }
        }
    } else {
        // ---- 正档（右端）：质感增强 —— 细节增强（亮度 3×3 USM 锐化）+ 高斯噪点（胶片颗粒）----
        //      （r40 两端对调后：右=正档）
        QVector<quint16> s1;
        boxSum8(Y, s1, w, h, 1, abortFlag);
        if (abortFlag && *abortFlag) return false;   // r83：中止即退出，别用被清空的窗口和数组越界
        const int mul9 = (65536 + 4) / 9;
        quint32 seed = seedOverride ? seedOverride : ((quint32)QTime::currentTime().msec() * 2654435761u + 0x9E3779B9u);
        const quint16 *ps1 = s1.constData();
        quint8 *py = Y.data();
        // 同版修订（5MP颗粒适配）：正挡颗粒格距按实际处理宽度相对12MP基准宽4000缩放。
        // 旧的 (1.0+lv*0.104) px 是固定全图像素：5MP宽约2592时同一6.2px颗粒占画面比例比12MP大~1.54倍，显得过粗。
        // 预览800/480宽也按 w/4000 得同一屏幕比例颗粒；负挡的 refWidth 缩放逻辑保持不变。
        const double grainRes = (double)w / 4000.0;      // USM增益仍按线性宽比（未改动）
        // 用户真机(07:24)重标定：+50档最大颗粒按整图像素适配：5MP=1.8px、8MP=2.9px、12MP=4.2px；不同图片尺寸/宽高比自动插值。
        // 预览(refWidth=完整源宽)先按源图MP取目标颗粒，再乘 处理宽/源宽 得到同画面比例；成片(refWidth=0)直接用本图MP。
        const double srcW = (refWidth > w) ? (double)refWidth : (double)w;
        const double srcH = (double)h * srcW / (double)qMax(1, w);
        const double grainTarget = grainBaseForPixels(srcW * srcH);
        const double grainLvScale = (0.8916923077 + (lv - 1) * 0.067516) / 4.2;   // 档位比例：+50→1.0；+1→0.2123
        double grain = grainTarget * ((double)w / srcW) * grainLvScale;   // 源图MP目标 × 预览缩小比例 × 档位比例
        if (grain < 0.35) grain = 0.35;                  // 预览小图下限，避免格距过小导致逐行哈希开销暴涨
        // 同版修订（质量适配）：Q80/90/100 保留颗粒依次更多；幅度按档位略降以接近一致的观感（Q80维持旧57）。
        const int jq = qBound(80, jpegQuality, 100);
        const int grainAmp = 57 - (jq - 80) * 7 / 20;   // Q80=57, Q90=54, Q100=50
        // 同版修订（USM也适配）：正档USM增益同样按 w/4000 缩放并按JPEG质量微调（Q80=100%、Q90=95%、Q100=90%）。
        // 全整数逐像素：usmGain=round(lv*9*grainRes*usmPct/100)，usm=d*usmGain/500；
        // 12MP/Q80/lv50 =>450 与原 d*lv*9/500 完全一致；5MP2592/Q80=>292(约0.584d)；8MP3264=>367(约0.734d)。
        const int usmPct = 100 - (jq - 80) / 2;         // Q80=100, Q90=95, Q100=90
        const int usmGain = (int)(lv * 9.0 * grainRes * usmPct / 100.0 + 0.5);
        GLOG(QString("NR grain size=%1x%2 lv=%3 scale=%4 grain=%5px jpegQ=%6 amp=%7 usmPct=%8 usmGain=%9").arg(w).arg(h).arg(lv).arg(grainRes,0,'f',3).arg(grain,0,'f',2).arg(jq).arg(grainAmp).arg(usmPct).arg(usmGain));
        const int grain256 = (int)(grain * 256.0 + 0.5);   // 固定点格距（1/256 px）
        const int gw = ((w - 1) * 256) / grain256 + 2;
        QVector<int> gxi(w), gwx(w);
        for (int x = 0; x < w; x++) {
            const int ax = x * 256;
            const int xi = ax / grain256;
            int f = (ax - xi * grain256) * 256 / grain256;   // 0..255
            gxi[x] = xi;
            gwx[x] = (f * f * (3 * 256 - 2 * f)) >> 16;     // smoothstep, 0..255（全整数）
        }
        QVector<int> grow0(gw), grow1(gw);
        for (int y = 0; y < h; y++) {
            if (abortFlag && *abortFlag) return false;
            const int ay = y * 256;
            const int gy = ay / grain256;
            const int fy = (ay - gy * grain256) * 256 / grain256;
            const int wy = (fy * fy * (3 * 256 - 2 * fy)) >> 16;
            for (int k = 0; k < gw; k++) {
                grow0[k] = (int)(grainHash(seed, k, gy) >> 24) - 128;
                grow1[k] = (int)(grainHash(seed, k, gy + 1) >> 24) - 128;
            }
            const int rowOff = y * w;
            for (int x = 0; x < w; x++) {
                const int i = rowOff + x;
                const int xi = gxi[x];
                const int wv = gwx[x];
                const int n0 = grow0[xi] + (((grow0[xi + 1] - grow0[xi]) * wv) >> 8);
                const int n1 = grow1[xi] + (((grow1[xi + 1] - grow1[xi]) * wv) >> 8);
                const int noise = n0 + (((n1 - n0) * wy) >> 8);
                const int mean = (int)(((quint64)ps1[i] * mul9 + 32768) >> 16);
                // USM 为主：3x3 局部均值做非锐化掩模，阈值去噪（±1 内不放大），强度随档位升到约 0.9×，
                // 上限 ±60 防白边；比原来的 lv/100 大约强 1.8 倍。参考官方 Sharpness 的 Hard/Normal/Soft 分段意图。
                int d = (int)py[i] - mean;
                if (d > 1) d -= 1; else if (d < -1) d += 1; else d = 0;
                int usm = d * usmGain / 500;   // 同版修订：USM增益按实际处理宽/4000 + JPEG质量缩放（12MP/Q80与原式一致）
                if (usm > 60) usm = 60; else if (usm < -60) usm = -60;
                int q = (int)py[i] + usm;
                q += (noise * lv * grainAmp) >> 14;   // 平滑值噪声幅度比旧白噪声柔约15%；幅度随档位+jpegQuality适配（Q80旧57，Q100=50）
                py[i] = (quint8)qBound(0, q, 255);
            }
        }
    }

    // ---- YCbCr → RGB（BT.601 逆变换，整数）----
    for (int y = 0; y < h; y++) {
        QRgb *ln = (QRgb *)img.scanLine(y);
        const quint8 *ry = Y.constData() + y * w, *rcb = Cb.constData() + y * w, *rcr = Cr.constData() + y * w;
        for (int x = 0; x < w; x++) {
            const int yy = ry[x], cb = (int)rcb[x] - 128, cr = (int)rcr[x] - 128;
            const int r = yy + ((359 * cr) >> 8);
            const int g = yy - ((88 * cb + 183 * cr) >> 8);
            const int b = yy + ((454 * cb) >> 8);
            ln[x] = qRgb(qBound(0, r, 255), qBound(0, g, 255), qBound(0, b, 255)) | (ln[x] & 0xff000000);
        }
    }
    return true;
}

// r88：分配失败的兜底 —— QVector 分配失败在 -fexceptions 下抛 std::bad_alloc，这里接住后返回 false。
//      nrApplyCore 只在最后的 YCbCr→RGB 写回循环里改 img，而该循环不分配内存 → 抛异常时 img 仍是原样。
// 返回值：true=已应用或本来就不需要处理；false=低内存跳过/分配失败/被中止。调用方必须先查 gate/abort：被中止须丢弃；非中止 false 时 img 仍是完整原图，可降级保存 LUT-only。
bool nrApply(QImage &img, int level, int refWidth, int jpegQuality, quint32 seedOverride)
{
    if (img.isNull() || level == 0) return true;
    try {
        return nrApplyCore(img, level, refWidth, jpegQuality, &g_jobAbort, seedOverride);
    } catch (const std::bad_alloc &) {
        try { GLOG("NR skipped: out of memory"); } catch (...) {}
        return false;
    } catch (...) {
        return false;
    }
}

// r93：主线程即时预览专用 —— 不受 g_jobAbort 影响（上一次 abort 还没被 worker 清掉时，nrApply 会整段提前 return，
//      即时预览就静默变成 0 档图）。与 nrApply 同一套核，只是中止标志传 0。
bool nrApplyNoAbort(QImage &img, int level, int refWidth, int jpegQuality, quint32 seedOverride)
{
    if (img.isNull() || level == 0) return true;
    try {
        return nrApplyCore(img, level, refWidth, jpegQuality, 0, seedOverride);
    } catch (const std::bad_alloc &) {
        try { GLOG("NR skipped: out of memory"); } catch (...) {}
        return false;
    } catch (...) {
        return false;
    }
}
