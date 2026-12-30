// v1.2-beta r22：降噪引擎（内存优化版）
//  - 亮度：自导向滤波 guided filter（He/Sun/Tang 2010）整数版：a=var/(var+eps), b=mean−a·mean,
//    q=mean(a)·I+mean(b)；盒式滑窗 O(N)，无浮点；
//  - 只处理块均值 < 220（含亮部，≥220极亮保留）；
//  - 提速：mul/shift 代替每像素除法 + eps 查表；
//  - 色度：Cb/Cr 大半径盒式平滑（同样只对暗部/中间调块）；
//  - 正档：亮度 3×3 USM 锐化与原有平滑颗粒各自计算。
//  - 负档亮度、色度都用双通道逐行窗口，输出画布同时作为阶段工作区。含结果的像素工作区最多 5n。
//  - 正档按三行滚动。两条路径都在完整处理后交付，失败或中止不替换调用方的图像。
#include "noisered.h"
#include "glog.h"
#include <QVector>
#include <QStringList>
#include <QTime>
#include <cmath>
#include <new>
#include <cstring>
#ifdef Q_OS_SYMBIAN
#include <e32std.h>
#include <hal.h>
#endif

QAtomicInt g_jobAbort(0);

// 2026-12-23（10:32压力日志优化）：成对盒窗合一。导向滤波两遍本来各建两个BoxWindow：
//   第一遍 Y（普通和）与 Y²（平方和），第二遍 A与B。每个BoxWindow每行都自己 addRow 两次，整幅源被反复读。
//   本类同时维护两套列和，行流式一次完成，算术与分开两个BoxWindow完全一致（逐点结果不变、内存仍O(w)），
//   只省重复读取/循环调度。全尺寸4000×3000 r=8最重路径尤其受益；不改算法/半径/输出。
template <class T>
class PairedBoxWindow
{
public:
    PairedBoxWindow(const quint8 *srcA, const quint8 *srcB, int w, int h, int r, bool squareA, bool squareB, const QAtomicInt *abortFlag = &g_jobAbort)
        : m_srcA(srcA), m_srcB(srcB), m_w(w), m_h(h), m_r(r), m_squareA(squareA), m_squareB(squareB), m_colA(w), m_colB(w), m_y(-1), m_abort(abortFlag) {}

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
        const quint32 *colA = m_colA.constData(), *colB = m_colB.constData();
        quint32 sA = 0, sB = 0;
        for (int x = -m_r; x <= m_r; x++) { const int i = qBound(0, x, m_w - 1); sA += colA[i]; sB += colB[i]; }
        dstA[0] = (T)sA; dstB[0] = (T)sB;
        for (int x = 1; x < m_w; x++) {
            const int a = qMin(m_w - 1, x + m_r), b = qMax(0, x - m_r - 1);
            sA += colA[a]; sA -= colA[b];
            sB += colB[a]; sB -= colB[b];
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

// 颗粒噪声：低格点随机值 + smoothstep 双线性插值；格点距越大，颗粒越大且边缘仍然柔和（非每像素白噪声）。
static inline quint32 grainHash(quint32 seed, int x, int y)
{
    quint32 h = seed ^ ((quint32)x * 0x9E3779B1u) ^ ((quint32)y * 0x85EBCA77u);
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}

// +50 以整张照片的实际像素数确定格距，不受横竖或长宽比影响。
// 5MP 以下按原来的平方根规律缩小，但不得低于 +1 的 0.9px 起点。
static double grainBaseForPixels(double pixels)
{
    if (pixels >= 12000000.0) return 3.4;
    if (pixels >= 8000000.0) return 2.4 + (pixels - 8000000.0) / 4000000.0;
    if (pixels >= 5000000.0) return 1.6 + (pixels - 5000000.0) / 3000000.0 * 0.8;
    if (pixels <= 0.0) return 0.9;
    return qMax(0.9, 1.6 * ::sqrt(pixels / 5000000.0));
}

// 源图 +1 从 0.9px 起步，+50 到达该分辨率的目标。预览先按源图定标，再同比缩小。
static double grainSpacing(int w, int h, int refWidth, int lv)
{
    const double srcW = qMax(w, refWidth);
    const double srcH = (double)h * srcW / w;
    const double target = grainBaseForPixels(srcW * srcH);
    const double spacing = 0.9 + (target - 0.9) * (lv - 1) / 49.0;
    return qMax(0.35, spacing * ((double)w / srcW));
}

// 正档只在每次处理开始时标定一次。lv 为 1..50，使用千分数精确表达每档 2.5%、3%、3.5% 的斜率。
// Q80 成片 +10/20/30/40/50 分别为 25/50/80/115/150%。预览使用 60%，与横竖方向及缩略图宽度无关。
// 返回旧像素核使用的 1/500 单位。质量和预览比例相乘后只取整一次，最大中间值为 15,000,000。
static int positiveUsmGain(int lv, int usmPct, bool preview)
{
    const int permille = (lv <= 20) ? lv * 25
                       : (lv <= 30) ? 500 + (lv - 20) * 30
                                    : 800 + (lv - 30) * 35;
    return (permille * usmPct * (preview ? 60 : 100) + 10000) / 20000;
}

// 强边沿用原有压缩曲线，亮暗两侧对称。阈值内的细节用精确的 3×3 残差。
static inline int limitUsm(int amount)
{
    const int knee = 16;
    if (amount <= knee) return amount;
    return knee + (knee * (amount - knee) + amount / 2) / amount;
}

// 9Y - sum3×3 范围 [-2040,2040]。只在每张图开始时计算，像素循环仅查表。
// |Y-均值| < 16 时保留半级以下死区，小信号增强随反差渐退，接入原有强边增量。
static void buildFineDeltas(qint8 *delta, int gain)
{
    const int edge = limitUsm(15 * gain / 500);
    int lastDiff = -1, amount = 0;
    for (int d9 = 0; d9 <= 2040; ++d9) {
        if (d9 < 144) {
            const int d = qMax(0, d9 - 4);
            const int slope = 144 - d9;
            const int extra = (2 * d * slope * slope + 10368) / 20736;  // 2d × (1 - d9/144)²
            amount = qMin(edge, limitUsm(((d + extra) * gain + 2250) / 4500));
        } else {
            const int diff = (d9 + 4) / 9;
            if (diff != lastDiff) {
                lastDiff = diff;
                amount = limitUsm((diff - 1) * gain / 500);
            }
        }
        delta[2040 + d9] = (qint8)amount;
        delta[2040 - d9] = (qint8)-amount;
    }
}


// r124: the image is a private RGB32/ARGB32 copy. Keep source luma for
// three rows, since writing one row would otherwise affect the next USM.
// Every RGB triple still takes the original integral BT.601 round trip.
static void readLumaRow(const QImage &img, int y, quint8 *row)
{
    const QRgb *src = (const QRgb *)img.constScanLine(y);
    const int width = img.width();
    for (int x = 0; x < width; ++x) {
        const QRgb c = src[x];
        row[x] = (quint8)((77 * qRed(c) + 150 * qGreen(c) + 29 * qBlue(c)) >> 8);
    }
}

static bool enhanceRows(const QImage &source, QImage &output, int lv, int refWidth, int jpegQuality,
                        const QAtomicInt *abortFlag, quint32 seedOverride, bool grainEnabled)
{
    const int w = output.width(), h = output.height();
    const int jq = qBound(80, jpegQuality, 100);
    const int usmPct = 100 - (jq - 80) / 2;
    const int usmGain = positiveUsmGain(lv, usmPct, refWidth > 0);
    QVector<qint8> fine(4081);
    buildFineDeltas(fine.data(), usmGain);
    const qint8 *usmDelta = fine.constData() + 2040;
    QVector<int> gxi, gwx, row0, row1;
    const int *index = 0, *weight = 0;
    int *grow0 = 0, *grow1 = 0;
    int grain256 = 1, gw = 0, lastGy = -2;
    quint32 seed = seedOverride;
    const int grainAmp = 57 - (jq - 80) * 7 / 20;
    if (!grainEnabled) {
        GLOG(QString("NR sharpen only size=%1x%2 lv=%3 jpegQ=%4 usmGain=%5").arg(w).arg(h).arg(lv).arg(jq).arg(usmGain));
    } else {
        if (!seed) seed = (quint32)QTime::currentTime().msec() * 2654435761u + 0x9E3779B9u;
        const double grainRes = (double)w / 4000.0;
        const double grain = grainSpacing(w, h, refWidth, lv);
        GLOG(QString("NR grain size=%1x%2 lv=%3 scale=%4 grain=%5px jpegQ=%6 amp=%7 usmPct=%8 usmGain=%9").arg(w).arg(h).arg(lv).arg(grainRes,0,'f',3).arg(grain,0,'f',2).arg(jq).arg(grainAmp).arg(usmPct).arg(usmGain));
        grain256 = (int)(grain * 256.0 + 0.5);
        gw = ((w - 1) * 256) / grain256 + 2;
        gxi.resize(w); gwx.resize(w);
        int *xiRow = gxi.data(), *wxRow = gwx.data();
        for (int x = 0; x < w; ++x) {
            const int ax = x * 256;
            const int xi = ax / grain256;
            const int f = (ax - xi * grain256) * 256 / grain256;
            xiRow[x] = xi;
            wxRow[x] = (f * f * (3 * 256 - 2 * f)) >> 16;
        }
        index = xiRow; weight = wxRow;
        row0.resize(gw); row1.resize(gw);
        grow0 = row0.data(); grow1 = row1.data();
    }

    QVector<quint8> luma(3 * w);
    QVector<qint16> detail(w);
    quint8 *top = luma.data(), *middle = top + w, *bottom = middle + w;
    qint16 *enhanced = detail.data();
    readLumaRow(source, 0, middle);
    memcpy(top, middle, w);
    const int grainScale = lv * grainAmp;
    // All luma candidates and reconstructed RGB channels lie in [-256,511].
    quint8 saturation[768];
    memset(saturation, 0, 256);
    for (int v = 0; v < 256; ++v) saturation[256 + v] = (quint8)v;
    memset(saturation + 512, 255, 256);
    const quint8 *clip = saturation + 256;
    for (int y = 0; y < h; ++y) {
        if (abortFlag && *abortFlag) return false;
        readLumaRow(source, qMin(y + 1, h - 1), bottom);
        // Replicate the nearest column on each edge. Do not clamp the
        // intermediate result until after adding the optional grain.
        int center = top[0] + middle[0] + bottom[0], left = center;
        for (int x = 0; x + 1 < w; ++x) {
            const int right = top[x+1] + middle[x+1] + bottom[x+1];
            const int l = middle[x];
            enhanced[x] = (qint16)(l + usmDelta[9 * l - (left + center + right)]);
            left = center; center = right;
        }
        const int last = middle[w-1];
        enhanced[w-1] = (qint16)(last + usmDelta[9 * last - (left + 2 * center)]);
        if (grainEnabled) {
            const int ay = y * 256;
            const int gy = ay / grain256;
            const int fy = (ay - gy * grain256) * 256 / grain256;
            const int wy = (fy * fy * (3 * 256 - 2 * fy)) >> 16;
            if (gy != lastGy) {
                if (gy == lastGy + 1) qSwap(grow0, grow1);
                else for (int k = 0; k < gw; ++k) grow0[k] = (int)(grainHash(seed, k, gy) >> 24) - 128;
                for (int k = 0; k < gw; ++k) grow1[k] = (int)(grainHash(seed, k, gy + 1) >> 24) - 128;
                lastGy = gy;
            }
            for (int x = 0; x < w; ++x) {
                const int xi = index[x], wv = weight[x];
                const int n0 = grow0[xi] + (((grow0[xi + 1] - grow0[xi]) * wv) >> 8);
                const int n1 = grow1[xi] + (((grow1[xi + 1] - grow1[xi]) * wv) >> 8);
                const int noise = n0 + (((n1 - n0) * wy) >> 8);
                enhanced[x] += (noise * grainScale) >> 14;
            }
        }
        const QRgb *src = (const QRgb *)source.constScanLine(y);
        QRgb *line = (QRgb *)output.scanLine(y);
        for (int x = 0; x < w; ++x) {
            const int yy = clip[enhanced[x]];
            const QRgb c = src[x];
            const int red = qRed(c), green = qGreen(c), blue = qBlue(c);
            // Both signed chroma values are in [-128,127] for 8-bit RGB.
            const int cb = (-43 * red - 85 * green + 128 * blue) >> 8;
            const int cr = (128 * red - 107 * green - 21 * blue) >> 8;
            const int r = yy + ((359 * cr) >> 8);
            const int g = yy - ((88 * cb + 183 * cr) >> 8);
            const int b = yy + ((454 * cb) >> 8);
            line[x] = qRgb(clip[r], clip[g], clip[b]);
        }
        quint8 *spare = top; top = middle; middle = bottom; bottom = spare;
    }
    return !abortFlag || !*abortFlag;
}

// floor(v*256/(v+eps)) first reaches k at ceil(k*eps/(256-k)).
// Repeated thresholds are valid. The entire table requires 255 divisions.
static void buildVarianceTable(quint8 *table, int eps)
{
    int begin = 0;
    for (int k = 1; k < 256; ++k) {
        const int d = 256 - k;
        const int end = qMin(65536, (k * eps + d - 1) / d);
        if (end > begin) memset(table + begin, k - 1, end - begin);
        if (end == 65536) return;
        begin = end;
    }
    memset(table + begin, 255, 65536 - begin);
}

static bool nrApplyCore(QImage &img, int level, int refWidth, int jpegQuality, const QAtomicInt *abortFlag, quint32 seedOverride, bool grainEnabled)
{
    if (img.isNull() || level == 0) return true;
    const int w = img.width(), h = img.height();
    if (w < 4 || h < 4) return true;
    // Guard n and the 1/256 px grain coordinates before integer arithmetic.
    if (w > 0x7fffffff / 4 / h || w > 0x7fffffff / 256 || h > 0x7fffffff / 256) return false;
    const int n = w * h;
    const int lv = qAbs(qBound(-50, level, 50));

    // Positive: 4n plus 13w + 8*gw + 4081 bytes, gw <= 256*w/90 + 2. Negative: up to
    // 5n inclusive of the output, optional 4n for format conversion, plus block/row tables.
    // Keep the absolute job-size guard independent of the reduced peak.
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
            const quint64 cap = (quint64)n * 10u + 2u * 1024u * 1024u;
            const quint64 need = level > 0 ? (quint64)n * 4u + 40u * (quint64)w + 2u * 1024u * 1024u : cap;
            if (cap > 150u * 1024u * 1024u || need > 150u * 1024u * 1024u) { GLOG(QString("NR skipped: job too large %1x%2 level=%3 need=%4KB").arg(w).arg(h).arg(level).arg((qulonglong)(qMax(cap, need) / 1024))); return false; }   // 256MB堆保护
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

    // The source may be shared with the zero frame, JPEG writer or viewer.
    // Never detach or mutate the caller's image, even on failure.
    if (abortFlag && *abortFlag) return false;
    QImage converted;
    if (img.format() != QImage::Format_RGB32 && img.format() != QImage::Format_ARGB32) {
        converted = img.convertToFormat(QImage::Format_RGB32);
        if (converted.isNull()) return false;
        // This private conversion already owns the whole output. The positive
        // kernel reads each row before overwriting it, as on the N8 r125 path.
        if (level > 0) {
            if (!enhanceRows(converted, converted, lv, refWidth, jpegQuality, abortFlag, seedOverride, grainEnabled))
                return false;
            img = converted;
            return true;
        }
    }
    const QImage &input = converted.isNull() ? img : converted;
    // Both kernels write every pixel. Preserve unusual Qt image metadata via
    // copy(), but avoid a redundant 48 MB pre-copy on normal 12 MP captures.
    bool copyMetadata = input.colorCount() != 0;
#ifndef QT_NO_IMAGE_TEXT
    copyMetadata = copyMetadata || !input.textKeys().isEmpty();
#endif
    QImage output = copyMetadata ? input.copy() : QImage(w, h, input.format());
    if (output.isNull() || !output.isDetached() || output.bytesPerLine() != w * 4) return false;
    if (!copyMetadata) {
        if (output.dotsPerMeterX()!=input.dotsPerMeterX()) output.setDotsPerMeterX(input.dotsPerMeterX());
        if (output.dotsPerMeterY()!=input.dotsPerMeterY()) output.setDotsPerMeterY(input.dotsPerMeterY());
        if (!input.offset().isNull()) output.setOffset(input.offset());
    }

    if (level > 0) {
        if (!enhanceRows(input, output, lv, refWidth, jpegQuality, abortFlag, seedOverride, grainEnabled))
            return false;
        img = output;
        return true;
    }

    // ---- RGB → YCbCr（BT.601，整数）----
    // A single packed 4n allocation. No QImage mutation or alias is allowed
    // while these byte views exist. The input is always a separate image.
    QVector<quint8> Y(n);
    quint8 *const work = output.bits();
    if (!work) return false;
    quint8 *const Cb = work, *const Cr = work + n;
    quint8 *const A = work + 2*n, *const B = work + 3*n;
    quint8 *const pairs = A;
    for (int y = 0; y < h; y++) {
        if (abortFlag && *abortFlag) return false;
        const QRgb *ln = (const QRgb *)input.constScanLine(y);
        quint8 *ry = Y.data() + y * w, *rcb = Cb + y * w, *rcr = Cr + y * w;
        for (int x = 0; x < w; x++) {
            const QRgb c = ln[x];
            const int r = qRed(c), g = qGreen(c), b = qBlue(c);
            ry[x]  = (quint8)qBound(0, (77 * r + 150 * g + 29 * b) >> 8, 255);
            rcb[x] = (quint8)qBound(0, 128 + ((-43 * r - 85 * g + 128 * b) >> 8), 255);
            rcr[x] = (quint8)qBound(0, 128 + ((128 * r - 107 * g - 21 * b) >> 8), 255);
        }
    }

    if (abortFlag && *abortFlag) return false;
    {   // Negative levels only. Drop temporary rows before RGB reconstruction.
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
        // Reuse the same column-to-block mapping for all three passes.
        QVector<int> blockIndex(w);
        int *block = blockIndex.data();
        for (int bx = 0; bx < bw; ++bx) {
            const int stop = qMin(w, (bx + 1) * BS);
            for (int x = bx * BS; x < stop; ++x) block[x] = bx;
        }
        int nAct = 0;
        for (int by = 0; by < bh; by++) {
            if (abortFlag && *abortFlag) return false;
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
        if (nAct == 0) {    // 纯高光，保留原算法的成功格式转换行为
            if (abortFlag && *abortFlag) return false;
            if (!converted.isNull()) img = converted;
            return true;
        }

        memset(A,255,n); memset(B,0,n);        // 未处理区 = 恒等（a=255,b=0），边缘过渡自然
        {
            // eps 查表：a = var*256/(var+eps) → 免每像素除法（65536 项，构表 ~几 ms）
            QVector<quint8> atab(65536);
            buildVarianceTable(atab.data(), eps);
            const quint8 *ptab = atab.constData();
            // r88：引导滤波改为「逐行流式」，不再整幅分配 s1(16 位)/s2(32 位)/sa/sb(16 位)：
            //      第一遍只读 Y，用 O(w) 的列累加滚动求出 Y/Y² 的窗口和，当场算该行 a/b 写入 A/B；
            //      第二遍只读 A/B（不再读 Y），同样逐行求 A/B 的窗口和并直接合成 q 写回 Y。
            //      分两遍是为了避免「边算窗口和边原地改写 Y」把滑出窗口的旧行减成新值；
            //      整数加法可交换、窗口和范围不变 → 与旧版整幅算法逐点结果完全一致。
            {
                PairedBoxWindow<quint32> winYY(Y.constData(), Y.constData(), w, h, r, false, true, abortFlag);   // 2026-12-23：Y和Y²合一（输出同两个BoxWindow）
                QVector<quint32> rowY(w);
                QVector<quint32> rowY2(w);
                quint32 *ys = rowY.data(), *y2s = rowY2.data();
                for (int y = 0; y < h; y++) {
                    if (!winYY.row(y, ys, y2s)) return false;   // r83：中止即退出
                    quint8 *paRow = A + y * w;
                    quint8 *pbRow = B + y * w;
                    const quint8 *actRow = act.constData() + (y / BS) * bw;
                    const quint8 *yRow = Y.constData() + y * w;
                    for (int x = 0; x < w; x++) {
                        if (!actRow[block[x]] || yRow[x] >= 220) continue;   // 仅极亮(≥220)保持原样（用户定稿220）
                        // r100：乘 mulWin 后四舍五入再 >>16（原来截断：r=2 时平场 Y=100 算成 mean=99 → var=197 假方差）
                        const int mean = (int)(((quint64)ys[x] * mulWin + 32768) >> 16);
                        const int m2 = (int)(((quint64)y2s[x] * mulWin + 32768) >> 16);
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
                PairedBoxWindow<quint32> winAB(A, B, w, h, r, false, false, abortFlag);   // 2026-12-23：A/B窗口合一，输出同两个BoxWindow
                QVector<quint32> rowA(w), rowB(w);
                quint32 *as = rowA.data(), *bs = rowB.data();
                quint8 *py = Y.data();
                for (int y = 0; y < h; y++) {
                    if (!winAB.row(y, as, bs)) return false;   // r83：中止即退出
                    const quint8 *arow = act.constData() + (y / BS) * bw;
                    const int yw = y * w;
                    for (int x = 0; x < w; x++) {
                        const int i = yw + x;
                        if (!arow[block[x]] || py[i] >= 220) continue;   // 高光边缘保留（≥220），其余降噪
                        const int ab = (int)(((quint64)as[x] * mulWin + 32768) >> 16);
                        const int bb = (int)(((quint64)bs[x] * mulWin + 32768) >> 16);
                        const int q = ((ab * py[i] + 128) >> 8) + bb;
                        py[i] = (quint8)qBound(0, q, 255);
                    }
                }
            }
        }

        if (abortFlag && *abortFlag) return false;
        // ---- 色度：大半径盒式平滑（同样只处理暗部/中间调块）----
        int rc = 2 + lv * 16 / 50;                  // v81：2..18 → 5×5 … 37×37
        // 用户真机(10:0x)：彩噪半径在4/3基础上×4/5（最大19≈39×39），整体再减1/5
        rc = (int)(rc * 16.0 / 15.0 + 0.5); if (rc > 19) rc = 19;
        if (sf < 1.0) { rc = (int)(rc * sf + 0.5); if (rc < 1) rc = 1; }   // v84：按比例缩半径，最小1（与成片一致性优先）
        const int winc = (2 * rc + 1) * (2 * rc + 1);
        const int mulC = (65536 + winc / 2) / winc;
        // Cb/Cr 的 39×39 窗口和最高 387855，用 32 位逐行计算。乘以对应
        // mulC 并加 32768 后仍小于 2^25。A/B 接收结果，不覆盖滑窗仍要读取的旧行。
        {
            PairedBoxWindow<quint32> chroma(Cb, Cr, w, h, rc, false, false, abortFlag);
            QVector<quint32> rowCb(w), rowCr(w);
            quint32 *sumCb = rowCb.data(), *sumCr = rowCr.data();
            // A/B are dead. Reuse their 2n bytes for interleaved Cb,Cr.
            for (int y = 0; y < h; ++y) {
                if (!chroma.row(y, sumCb, sumCr)) return false;
                const quint8 *arow = act.constData() + (y / BS) * bw;
                const int yw = y * w;
                for (int x = 0; x < w; ++x) {
                    const int i = yw + x;
                    if (!arow[block[x]]) {
                        pairs[2*i] = Cb[i];
                        pairs[2*i+1] = Cr[i];
                        continue;
                    }
                    pairs[2*i] = (quint8)qMin(255, int((sumCb[x] * mulC + 32768) >> 16));
                    pairs[2*i+1] = (quint8)qMin(255, int((sumCr[x] * mulC + 32768) >> 16));
                }
            }
        }
    }

    // ---- YCbCr → RGB（BT.601 逆变换，整数）----
    if (abortFlag && *abortFlag) return false;
    // Expand in forward pixel order. Pixel i reads bytes 2n+2i and 2n+2i+1
    // before writing [4i,4i+4). The next pair starts at 2n+2i+2 >= 4i+4,
    // including the last two pixels. No unconsumed byte can be overwritten.
    for (int y = 0; y < h; y++) {
        if (abortFlag && *abortFlag) return false;
        QRgb *ln = reinterpret_cast<QRgb *>(work) + y*w;
        const quint8 *ry = Y.constData() + y*w, *chroma = pairs + 2*y*w;
        for (int x = 0; x < w; x++) {
            const int yy = ry[x], cb = (int)chroma[2*x] - 128, cr = (int)chroma[2*x+1] - 128;
            const int r = yy + ((359 * cr) >> 8);
            const int g = yy - ((88 * cb + 183 * cr) >> 8);
            const int b = yy + ((454 * cb) >> 8);
            ln[x] = qRgb(qBound(0, r, 255), qBound(0, g, 255), qBound(0, b, 255));
        }
    }
    if (abortFlag && *abortFlag) return false;
    img = output;
    return true;
}

// 工作图完整写入后才替换 img，异常时由调用方保留完整底图。
// 返回值：true=已应用或本来就不需要处理；false=低内存跳过/分配失败/被中止。调用方必须先查 gate/abort：被中止须丢弃；非中止 false 时 img 仍是完整原图，可降级保存 LUT-only。
bool nrApply(QImage &img, int level, int refWidth, int jpegQuality, quint32 seedOverride, bool grainEnabled)
{
    if (img.isNull() || level == 0) return true;
    try {
        return nrApplyCore(img, level, refWidth, jpegQuality, &g_jobAbort, seedOverride, grainEnabled);
    } catch (const std::bad_alloc &) {
        try { GLOG("NR skipped: out of memory"); } catch (...) {}
        return false;
    } catch (...) {
        return false;
    }
}

// r93：主线程即时预览专用 —— 不受 g_jobAbort 影响（上一次 abort 还没被 worker 清掉时，nrApply 会整段提前 return，
//      即时预览就静默变成 0 档图）。与 nrApply 同一套核，只是中止标志传 0。
bool nrApplyNoAbort(QImage &img, int level, int refWidth, int jpegQuality, quint32 seedOverride, bool grainEnabled)
{
    if (img.isNull() || level == 0) return true;
    try {
        // 即时预览的原图头暂不可读时，仍按预览标定。原颗粒计算在 refWidth=0 时同样回退到 img.width()。
        if (level > 0 && refWidth <= 0) refWidth = img.width();
        return nrApplyCore(img, level, refWidth, jpegQuality, 0, seedOverride, grainEnabled);
    } catch (const std::bad_alloc &) {
        try { GLOG("NR skipped: out of memory"); } catch (...) {}
        return false;
    } catch (...) {
        return false;
    }
}
