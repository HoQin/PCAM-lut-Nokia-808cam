// Pcam LUT 引擎实现：.cube 快速整数解析 + 整数定点四面体插值。
#include "lut.h"
#include <QFile>
#include <QFileInfo>
#include <QByteArray>
#include <cstdlib>
#include "noisered.h"
#include <QDateTime>
#include "glog.h"
#include <QDir>
#include <cstring>
#include <QCryptographicHash>
#include <QDateTime>
#include <QThreadPool>
#include <QRunnable>
#include <QMutex>
#ifdef Q_OS_SYMBIAN
#include <unistd.h>
#endif

// r101：取一行里的 n 个浮点（DOMAIN_MIN/MAX、LUT_3D_INPUT_RANGE 用）
static void lutParseFloats(const char *c, const char *e, float *out, int n)
{
    for (int k = 0; k < n; k++) {
        while (c < e && (*c == ' ' || *c == '\t' || *c == ',')) c++;
        if (c >= e) return;
        char b[64]; int j = 0;
        while (c < e && j < 63 && (*c == '-' || *c == '+' || *c == '.' || (*c >= '0' && *c <= '9') || *c == 'e' || *c == 'E')) b[j++] = *c++;
        b[j] = 0;
        out[k] = (float)strtod(b, 0);
    }
}
static void lutBuildAxis(int *axis, int nm1, float dmin, float dmax)   // r101：DOMAIN -> 15 位定点 axis 表
{
    if (!(dmax > dmin)) { dmin = 0.0f; dmax = 1.0f; }
    for (int i = 0; i < 256; i++) {
        float u = ((i / 255.0f) - dmin) / (dmax - dmin);
        if (u < 0.0f) u = 0.0f;
        if (u > 1.0f) u = 1.0f;
        int sc = (int)(u * nm1 * 255.0f + 0.5f);
        int base = sc / 255;
        int frac = ((sc - base * 255) << 15) / 255;
        axis[i] = (base << 15) | frac;
    }
}

// r107：无浮点的 .cube 数值解析（取代每表 82 万次 strtod）。
// 返回 q = round(value * 257 * 65536)（0..0xFFFF0000），即 Q16.16 的「×257」定点。
// 调用方换算：scaled ? (q+32768)>>16 : min(65535, (q*255+32768)>>16)。
// 对齐原管线：strtod 的最长合法前缀；+/-、'.'、e/E 指数；无数字→0；负数→0；
// ≥255→饱和 0xFFFF0000；<1e-8→0。与旧 (float)strtod 管线舍入最多差 1 个 16 位 LSB。
// r108：.cube 数值解析（r107 的 lutCubeFixed 每条一次 64 位除法 __udivmoddi4 → 全表 82 万次仍 ~1.5s）
// 改为「按位权重的整数累加」：q = round(value * 257 * 65536) 直接累加各小数位的权重，全程无除法。
// W[j][d] = round(d * 257*65536 / 10^j)，j=1..8；整数部分 ip * 257*65536。
// 直接读 raw 指针（不再拷 num[64]）；函数把 p 前进过原 token 规则的 token 末尾。
// 语义与 r107/strtod 管线一致：+/-、'.' 或 ',' 小数、e/E 指数；无数字→0；负数→0；≥255→饱和。
static quint32 lutCubeFixed(const char *&pp, const char *end)
{
    static const quint32 kOne = 257u * 65536u;
    static const quint32 kMax = 0xFFFF0000u;
    static const quint32 W[9][10] = {
        { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 0, 1684275, 3368550, 5052826, 6737101, 8421376, 10105651, 11789926, 13474202, 15158477 },
        { 0, 168428, 336855, 505283, 673710, 842138, 1010565, 1178993, 1347420, 1515848 },
        { 0, 16843, 33686, 50528, 67371, 84214, 101057, 117899, 134742, 151585 },
        { 0, 1684, 3369, 5053, 6737, 8421, 10106, 11790, 13474, 15158 },
        { 0, 168, 337, 505, 674, 842, 1011, 1179, 1347, 1516 },
        { 0, 17, 34, 51, 67, 84, 101, 118, 135, 152 },
        { 0, 2, 3, 5, 7, 8, 10, 12, 13, 15 },
        { 0, 0, 0, 1, 1, 1, 1, 1, 1, 2 }
    };
    const char *p = pp;
    bool neg = false;
    if (p < end && (*p == '-' || *p == '+')) { neg = (*p == '-'); p++; }
    quint32 ip = 0; int nd = 0;
    while (p < end && *p >= '0' && *p <= '9') { if (ip < 100000u) ip = ip * 10u + (quint32)(*p - '0'); nd++; p++; }
    quint64 q = (quint64)ip * kOne;
    int j = 0;
    if (p < end && (*p == '.' || *p == ',')) {
        p++;
        while (p < end && *p >= '0' && *p <= '9') { j++; if (j <= 8) q += W[j][*p - '0']; p++; }
    }
    if (nd == 0 && j == 0) q = 0;
    else if (p < end && (*p == 'e' || *p == 'E')) {
        const char *q2 = p + 1;
        int es = 1;
        if (q2 < end && *q2 == '+') q2++; else if (q2 < end && *q2 == '-') { es = -1; q2++; }
        if (q2 < end && *q2 >= '0' && *q2 <= '9') {
            int e = 0;
            while (q2 < end && *q2 >= '0' && *q2 <= '9') { if (e < 100000) e = e * 10 + (*q2 - '0'); q2++; }
            e *= es;
            if (e > 0) { if (q == 0) e = 0; else if (e > 10) e = 10; for (int k = 0; k < e; k++) { q *= 10; if (q > kMax) { q = kMax; break; } } }   // r125-n8：防 0e999999 正指数死循环
            else if (e < 0) {   // v39：e<=-10 时 10^12 在 quint32 内溢出回绕 → 先判负指数；q<4.3e9, /1e10=0
                const int ae = -e;
                if (ae >= 10) q = 0;
                else { quint32 den = 1; for (int k = 0; k < ae; k++) den *= 10; q = (q + den / 2) / den; }
            }
        }
    }
    if (neg) q = 0;
    if (q > kMax) q = kMax;
    while (p < end) {
        const char c = *p;
        if ((c >= '0' && c <= '9') || c == '.' || c == ',' || c == '+' || c == '-' || c == 'e' || c == 'E') p++;
        else break;
    }
    pp = p;
    return (quint32)q;
}

// r109/U21：LUT 解析结果的二进制缓存。按源文件完整路径 SHA1 + size + mtime 失效。
// v121 格式（76 字节头）：magic(8) n(4) dmin(12) dmax(12) size(8) mtime(8) cnt(4) pathSha1(20) + data。
// 写入用同目录 .tmp<digits> → flush/fsync/大小复验 → .old 备份+原子替换；读时校验长度、路径哈希与字段。
static const int kLutCacheHeader = 76;
static const char *kLutCacheMagic = "PCLUT121";

static QString lutCachePath(const QString &src)
{
    QDir().mkpath("E:/Pcam/lutcache");
    const QByteArray h = QCryptographicHash::hash(src.toUtf8(), QCryptographicHash::Sha1).toHex();
    return QString("E:/Pcam/lutcache/%1.bin").arg(QString::fromLatin1(h));
}

static bool lutCacheAllDigits(const QString &s)
{
    if (s.isEmpty()) return false;
    for (int i = 0; i < s.length(); i++) if (!s.at(i).isDigit()) return false;
    return true;
}
static bool lutCacheBaseName(const QString &n)
{
    if (n.size() != 44 || !n.endsWith(QString(".bin"))) return false;   // 40位SHA1(hex)+.bin
    const QString l = n.toLower();
    for (int i = 0; i < 40; i++) {
        const QChar c = l.at(i);
        if (!((c >= QChar('0') && c <= QChar('9')) || (c >= QChar('a') && c <= QChar('f')))) return false;
    }
    return true;
}

// 首次访问缓存目录时的一次性清扫：恢复本程序 v121 .old、删除 .tmp<digits>/旧 .bin.tmp 与旧 magic/无效 .bin 缓存。
// 审计收紧：只认 40位SHA1.bin 的 .old/.tmp；其它名字（即使含 .tmp/.old）不动；旧格式 .bin 仍按 magic 清理。
static void lutCacheSweep()
{
    QDir d("E:/Pcam/lutcache");
    if (!d.exists()) return;
    const QStringList all = d.entryList(QDir::Files);
    int removed = 0, restored = 0;
    for (int i = 0; i < all.size(); i++) {
        const QString n = all[i], p = d.filePath(n), low = n.toLower();
        if (low.endsWith(QString(".old"))) {
            if (!lutCacheBaseName(n.left(n.length() - 4))) continue;   // 非本程序缓存备份不动
            const QString tgt = p.left(p.length() - 4);
            if (QFile::exists(tgt)) { if (QFile::remove(p)) removed++; }
            else if (QFile::rename(p, tgt)) restored++;
            continue;
        }
        if (low.contains(QString(".tmp"))) {
            if (low.endsWith(QString(".bin.tmp"))) { if (QFile::remove(p)) removed++; continue; }   // 旧版固定tmp
            const int t = low.lastIndexOf(QString(".tmp"));
            if (t > 0 && lutCacheBaseName(n.left(t)) && lutCacheAllDigits(low.mid(t + 4))) { if (QFile::remove(p)) removed++; }
            continue;   // 不匹配的 .tmp 文件保留，不误删
        }
        if (!low.endsWith(QString(".bin"))) continue;
        QFile f(p);
        bool good = false;
        if (f.open(QIODevice::ReadOnly)) {
            const QByteArray h = f.read(8);
            good = (h.size() == 8 && memcmp(h.constData(), kLutCacheMagic, 8) == 0);
            f.close();
        }
        if (!good) { if (QFile::remove(p)) removed++; }   // 含旧 magic / 旧哈希名的 .bin
    }
    if (removed || restored) GLOG(QString("LUT cache sweep removed=%1 restoredOld=%2").arg(removed).arg(restored));
}

static bool lutCacheLoad(const QString &src, int &n, float *dmin, float *dmax, QVector<quint16> &out)
{
    QFile cf(lutCachePath(src));
    if (!cf.open(QIODevice::ReadOnly)) return false;
    const qint64 fsz = cf.size();
    if (fsz < kLutCacheHeader || fsz > kLutCacheHeader + 65LL*65*65*3*2) { cf.close(); return false; }   // v39/U21：读前上限
    const QByteArray b = cf.readAll();
    cf.close();
    if (b.size() != fsz || b.size() < kLutCacheHeader || memcmp(b.constData(), kLutCacheMagic, 8) != 0) return false;
    quint32 nn = 0, cnt = 0; qint64 sz = -1, mt = -1;
    memcpy(&nn, b.constData() + 8, 4);
    memcpy(dmin, b.constData() + 12, 12);
    memcpy(dmax, b.constData() + 24, 12);
    memcpy(&sz, b.constData() + 36, 8);
    memcpy(&mt, b.constData() + 44, 8);
    memcpy(&cnt, b.constData() + 52, 4);
    const QByteArray wantHash = QCryptographicHash::hash(src.toUtf8(), QCryptographicHash::Sha1);
    if (wantHash.size() != 20 || memcmp(b.constData() + 56, wantHash.constData(), 20) != 0) return false;   // U21：路径身份校验
    const QFileInfo fi(src);
    if (!fi.isFile() || nn < 2 || nn > 65 || cnt != (quint32)nn * nn * nn * 3u) return false;
    if (sz != (qint64)fi.size() || mt != fi.lastModified().toMSecsSinceEpoch()) return false;
    if (b.size() != kLutCacheHeader + (int)cnt * 2) return false;
    for (int k = 0; k < 3; k++) {   // v39：缓存 domain 和文本路径同样复验，防坏缓存 NaN/负轴越界
        const float a = dmin[k], bmax = dmax[k];
        if (!((a == a) && (a < 1e30f) && (a > -1e30f)) || !((bmax == bmax) && (bmax < 1e30f) && (bmax > -1e30f)) || !(bmax > a)) {
            dmin[k] = 0.0f; dmax[k] = 1.0f;
        }
    }
    out.resize((int)cnt);
    memcpy(out.data(), b.constData() + kLutCacheHeader, (int)cnt * 2);
    n = (int)nn;
    return true;
}

static void lutCacheSave(const QString &src, int n, const float *dmin, const float *dmax, const QVector<quint16> &data)
{
    const QFileInfo fi(src);
    if (!fi.isFile() || data.isEmpty()) return;
    const quint32 nn = (quint32)n, cnt = (quint32)data.size();
    if (cnt != nn * nn * nn * 3u) return;
    const qint64 sz = (qint64)fi.size();
    const qint64 mt = fi.lastModified().toMSecsSinceEpoch();
    const QByteArray srcHash = QCryptographicHash::hash(src.toUtf8(), QCryptographicHash::Sha1);
    if (srcHash.size() != 20) return;
    QByteArray b;
    b.resize(kLutCacheHeader + data.size() * 2);
    memcpy(b.data(), kLutCacheMagic, 8);
    memcpy(b.data() + 8, &nn, 4);
    memcpy(b.data() + 12, dmin, 12);
    memcpy(b.data() + 24, dmax, 12);
    memcpy(b.data() + 36, &sz, 8);
    memcpy(b.data() + 44, &mt, 8);
    memcpy(b.data() + 52, &cnt, 4);
    memcpy(b.data() + 56, srcHash.constData(), 20);
    memcpy(b.data() + kLutCacheHeader, data.constData(), data.size() * 2);
    const QString cp = lutCachePath(src);
    const QString tp = cp + QString(".tmp%1").arg(QDateTime::currentMSecsSinceEpoch());
    const QString old = cp + ".old";
    {
        QFile f(tp);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) { GLOG(QString("LUT cache save open FAIL %1").arg(tp)); return; }
        const qint64 w = f.write(b);
        const bool flushed = f.flush();   // 根因修复：Symbian QFile::flush() 已调用 RFile::Flush()；handle()==-1，不再调用无效 POSIX fsync
        const bool ioErr = (w != b.size()) || !flushed || (f.error() != QFile::NoError);
        f.close();
        if (ioErr || QFileInfo(tp).size() != b.size()) {   // U21：写失败/短写/未同步 → 清 tmp，绝不覆盖旧缓存
            GLOG(QString("LUT cache save write/sync FAIL tmp=%1 wrote=%2/%3 flush=%4 err=%5").arg(tp).arg(w).arg(b.size()).arg(flushed ? 1 : 0).arg((int)f.error()));
            QFile::remove(tp);
            return;
        }
    }
    const bool cpExists = QFile::exists(cp);
    // 审计修复：只有当前 cp 存在时才删除被遮蔽的旧 .old；cp 缺失而 .old 是最后可用缓存时保留，等新 tmp 成功后再清。
    if (cpExists && QFile::exists(old) && !QFile::remove(old)) { GLOG(QString("LUT cache save stale .old remove FAIL %1").arg(old)); QFile::remove(tp); return; }
    bool movedOld = false;
    if (cpExists) {
        if (!QFile::rename(cp, old)) { GLOG(QString("LUT cache save backup old FAIL %1").arg(cp)); QFile::remove(tp); return; }
        movedOld = true;
    }
    if (QFile::rename(tp, cp)) {
        if (QFile::exists(old) && !QFile::remove(old)) GLOG(QString("LUT cache save previous .old remove FAIL %1").arg(old));
        return;
    }
    GLOG(QString("LUT cache save rename FAIL tmp=%1 dst=%2").arg(tp).arg(cp));
    if (movedOld) {
        if (!QFile::rename(old, cp)) GLOG(QString("LUT cache save rollback FAIL keep .old=%1").arg(old));
    } else if (QFile::exists(old)) {
        GLOG(QString("LUT cache save failed; preserved existing old cache %1").arg(old));
    }
    QFile::remove(tp);
}

// 2026-12-25：首次解析的 .cube 缓存写回（215KB）在 808 实测可阻塞 UI 200-800ms（日志选LUT load=1001ms 内含）。
// 改为抛到全局线程池低开销后台串行写；tmp+原子改名逻辑不变，后台写失败仅丢缓存不影响当前LUT。
class LutCacheSaveTask : public QRunnable
{
public:
    LutCacheSaveTask(const QString &src, int n, const float *dmin, const float *dmax, const QVector<quint16> &data)
        : m_src(src), m_n(n), m_data(data) { for (int k = 0; k < 3; k++) { m_dmin[k] = dmin[k]; m_dmax[k] = dmax[k]; } }
    void run() {
        static QMutex s_writeMu;
        QMutexLocker l(&s_writeMu);
        const qint64 t0 = QDateTime::currentMSecsSinceEpoch();
        lutCacheSave(m_src, m_n, m_dmin, m_dmax, m_data);
        GLOG(QString("LUT cache save async done %1 ms=%2").arg(QFileInfo(m_src).baseName()).arg(QDateTime::currentMSecsSinceEpoch() - t0));
    }
private:
    QString m_src; int m_n; float m_dmin[3], m_dmax[3]; QVector<quint16> m_data;
};

// 解析 .cube：LUT_3D_SIZE N 后跟 N^3 行 "r g b"（0..1 或 0..255 自动识别）
bool Lut::load(const QString &path)
{
    m_path = path;   // 2026-12-23：保留文件身份；即使后面解析失败也不会把旧路径当有效
    const qint64 t0 = QDateTime::currentMSecsSinceEpoch();
    m_size = 0;   // 审计修复：先清旧表数据再拒绝超大/缺失文件，避免 isValid 仍真但 path 已换成新路径
    m_data.clear();
    m_name = QFileInfo(path).baseName();
    for (int k = 0; k < 3; k++) { m_dmin[k] = 0.0f; m_dmax[k] = 1.0f; }   // r101：DOMAIN 默认 0..1
    { const QFileInfo lfi(path); if (!lfi.exists() || lfi.size() <= 0 || lfi.size() > 8 * 1024 * 1024) { GLOG(QString("LUTLOAD reject size %1 bytes: %2").arg(lfi.size()).arg(path)); return false; } }   // r125-n8：限 8MB，防超大 .cube 把 256MB 机拖死

    // U21：首次访问先清缓存目录的孤儿 tmp/.old/旧 magic；之后命中只读 ~1.65MB（代替 read 742ms + tok 511ms）
    static bool s_lutCacheSwept = false;
    if (!s_lutCacheSwept) { s_lutCacheSwept = true; lutCacheSweep(); }
    {
        const qint64 tc0 = QDateTime::currentMSecsSinceEpoch();
        int cn = 0; float cdmin[3], cdmax[3]; QVector<quint16> cd;
        if (lutCacheLoad(path, cn, cdmin, cdmax, cd)) {
            m_size = cn;
            for (int k = 0; k < 3; k++) { m_dmin[k] = cdmin[k]; m_dmax[k] = cdmax[k]; }
            m_data = cd;
            GLOG(QString("LUTLOADCACHE %1 n=%2 bytes=%3 read=%4 total=%5")
                 .arg(m_name).arg(cn).arg(cd.size() * 2).arg(QDateTime::currentMSecsSinceEpoch() - tc0).arg(QDateTime::currentMSecsSinceEpoch() - t0));
            return isValid();
        }
    }

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    if (f.size() <= 0 || f.size() > 8LL*1024*1024) { GLOG(QString("LUTLOAD %1 rejected size=%2").arg(m_name).arg(f.size())); return false; }   // v39：readAll 前硬上限
    const QByteArray raw = f.readAll();
    f.close();
    const qint64 t1 = QDateTime::currentMSecsSinceEpoch();

    // 1) 快速扫描头部：LUT_3D_SIZE 与 TITLE
    int expected = 0;
    const char *s = raw.constData();
    const char *end = s + raw.size();
    const char *dataStart = s;          // 数据起点（跳过头部）
    while (s < end) {
        const char *line = s;
        while (s < end && *s != '\n' && *s != '\r') s++;
        const char *lineEnd = s;
        while (s < end && (*s == '\n' || *s == '\r')) s++;
        // 跳过空白行 / 注释
        const char *c = line;
        while (c < lineEnd && (*c == ' ' || *c == '\t')) c++;
        if (c >= lineEnd || *c == '#') { dataStart = s; continue; }
        // 关键字
        if (lineEnd - c >= 11 && qstrnicmp(c, "LUT_3D_SIZE", 11) == 0) {
            expected = atoi(c + 11);
            dataStart = s;
            continue;
        }
        if (lineEnd - c >= 5 && qstrnicmp(c, "TITLE", 5) == 0) {
            const char *q1 = c;
            while (q1 < lineEnd && *q1 != '"') q1++;
            const char *q2 = q1 + 1;
            while (q2 < lineEnd && *q2 != '"') q2++;
            if (q1 < lineEnd && q2 < lineEnd && q2 > q1) m_name = QString::fromUtf8(q1 + 1, q2 - q1 - 1).trimmed();
            dataStart = s;
            continue;
        }
        if (lineEnd - c >= 11 && qstrnicmp(c, "LUT_1D_SIZE", 11) == 0) {
            // r100：1D shaper 暂不支持 → 明确拒绝该文件（原来关键字长度写错 12→永不匹配，shaper 数值会被当 3D 数据读入、串色）
            return false;
        }
        if (lineEnd - c >= 10 && qstrnicmp(c, "DOMAIN_MIN", 10) == 0) {   // r101：解析 DOMAIN_MIN（原来只跳过）
            float v[3] = {0, 0, 0}; lutParseFloats(c + 10, lineEnd, v, 3);
            for (int k = 0; k < 3; k++) m_dmin[k] = v[k];
            dataStart = s; continue;
        }
        if (lineEnd - c >= 10 && qstrnicmp(c, "DOMAIN_MAX", 10) == 0) {   // r101
            float v[3] = {1, 1, 1}; lutParseFloats(c + 10, lineEnd, v, 3);
            for (int k = 0; k < 3; k++) m_dmax[k] = v[k];
            dataStart = s; continue;
        }
        if (lineEnd - c >= 18 && qstrnicmp(c, "LUT_3D_INPUT_RANGE", 18) == 0) {   // r101：单值对 → 三通道同域
            float v[2] = {0, 1}; lutParseFloats(c + 18, lineEnd, v, 2);
            for (int k = 0; k < 3; k++) { m_dmin[k] = v[0]; m_dmax[k] = v[1]; }
            dataStart = s; continue;
        }
        if (lineEnd - c >= 6 && (qstrnicmp(c, "DOMAIN", 6) == 0 || qstrnicmp(c, "LUT_1D", 6) == 0 || qstrnicmp(c, "LUT_DAT", 7) == 0)) {
            dataStart = s;
            continue;
        }
        if (lineEnd - c >= 12 && (qstrnicmp(c, "LUT_3D_INPUT", 12) == 0 || qstrnicmp(c, "LUT_1D_INPUT", 12) == 0)) {
            // 输入范围声明（部分工具导出）：跳过，防止其数字被误当 3D 数据造成串表
            dataStart = s;
            continue;
        }
        // 数值行：结束头部扫描
        break;
    }

    if (expected < 2 || expected > 65) return false;
    for (int k = 0; k < 3; k++) {   // r125-n8：坏 DOMAIN → 回落 0..1（防 NaN 轴/越界）；此 Qt 无 qIsFinite，手写判断
        const float a = m_dmin[k], b = m_dmax[k];
        if (!((a == a) && (a < 1e30f) && (a > -1e30f)) || !((b == b) && (b < 1e30f) && (b > -1e30f)) || !(b > a)) { m_dmin[k] = 0.0f; m_dmax[k] = 1.0f; }
    }
    const qint64 t2 = QDateTime::currentMSecsSinceEpoch();

    // 2) 严格解析 N^3×3 个数值：逐个 token 读取；逗号小数（部分工具导出 0,5 写法）归一为点；
    //    尾部多余内容（元数据/范围声明）一律忽略——防串表产生暗部红/蓝纯色块
    QVector<quint32> qs;                                // r107：round(value*257*65536)
    qs.reserve(expected * expected * expected * 3);
    const char *p = dataStart;
    while (p < end && qs.size() < expected * expected * expected * 3) {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++;
        if (p >= end) break;
        if (*p == '#') { while (p < end && *p != '\n') p++; continue; }
        if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) {   // 关键字行（如尾部 LUT_3D_INPUT_RANGE）：整行跳过
            while (p < end && *p != '\n') p++;
            continue;
        }
        if (!((*p >= '0' && *p <= '9') || *p == '-' || *p == '+' || *p == '.')) { p++; continue; }
        qs << lutCubeFixed(p, end);          // r108：直接读 raw（不再拷 num[64]），p 自动前进

    }
    if (qs.size() != expected * expected * expected * 3) return false;
    const qint64 t3 = QDateTime::currentMSecsSinceEpoch();

    // 3) 归一化：r101 —— 只有明显是 0..255 编码（出现 >1.5）才按 255 缩放；轻微 >1 的 HDR/扩展域表不再被整表压暗
    //    r107：用定点阈值（1.5*257*65536），不再经过 float。
    int nBig = 0;
    for (int i = 0; i < qs.size(); i++) if (qs[i] > (257u * 65536u * 3u) / 2u) nBig++;
    const bool scaled = nBig * 64 > qs.size();   // r108：需 >=1/64 的值 >1.5 才判 0..255 表（防个别离群值把整表压暗）
    const qint64 t4 = QDateTime::currentMSecsSinceEpoch();

    // 4) 转 16 位定点：q = round(value*257*65536)，直接整数换算（无浮点/NaN 问题）
    m_size = expected;
    m_data.resize(qs.size());
    if (scaled) {
        for (int i = 0; i < qs.size(); i++)
            m_data[i] = (quint16)((qs[i] + 32768u) >> 16);                  // == round(value*257)
    } else {
        const quint32 kOne = 257u * 65536u;                                  // 1.0 的定点
        for (int i = 0; i < qs.size(); i++) {
            const quint32 q = qs[i];
            // q>=kOne 时先夹 65535，避免 q*255 溢出 32 位
            m_data[i] = q >= kOne ? 65535 : (quint16)((q * 255u + 32768u) >> 16);   // == round(value*65535)
        }
    }
    const qint64 t5 = QDateTime::currentMSecsSinceEpoch();
    GLOG(QString("LUTLOAD %1 n=%2 bytes=%3 read=%4 hdr=%5 tok=%6 scan=%7 conv=%8 total=%9 scaled=%10")
         .arg(m_name).arg(expected).arg(raw.size()).arg(t1-t0).arg(t2-t1).arg(t3-t2).arg(t4-t3).arg(t5-t4).arg(t5-t0).arg(scaled ? 1 : 0));
    // 2026-12-25：缓存写回改后台线程池，UI线程不再等写盘；下次选同一张仍可命中磁盘缓存
#ifndef PCAM_TARGET_N8
    QThreadPool::globalInstance()->start(new LutCacheSaveTask(path, expected, m_dmin, m_dmax, m_data));
#else
    // 2026-12-26 N8：QThreadPool::start 在真机选LUT时实测偶发阻塞 0.4–0.8s（LUTLOAD 224ms 后还要等0.5–0.9s），且后台写卡抢CPU；
    // N8浏览LUT优先响应：不在选择时写缓存（已有缓存仍会LUTLOADCACHE命中；本会话内存缓存仍生效）。
#endif
    return isValid();
}

// 整数定点四面体插值（读 src 写 dst；src 与 dst 可为同一缓冲——逐像素先读后写，无跨像素依赖）。
// 808 为软浮点：采用 15 位小数定点——diff(≤65535)×frac(≤32767) 恰在 int32 范围内，
// 全程 32 位乘法（ARM11 单周期）；三分数经排序网络确定四面体走向，单条插值路径无数据依赖分支
// （比三线性少一半查表、免 64 位乘法、免分支预测失败，速度约 3 倍且更平滑——Adobe/DaVinci 同法）。
void Lut::applyInto(const QImage &src, QImage &dst, const QAtomicInt *abortFlag) const
{
    if (!isValid() || src.isNull()) return;
    // RGB16 等非 4 字节格式：先统一转 RGB32 再处理（防按 4 字节读 2 字节像素造成花屏）
    if (src.format() != QImage::Format_RGB32 && src.format() != QImage::Format_ARGB32) {
        dst = src.convertToFormat(QImage::Format_RGB32);
        applyInto(dst, dst, abortFlag);
        return;
    }
    if (dst.size() != src.size() || (dst.format() != QImage::Format_RGB32 && dst.format() != QImage::Format_ARGB32))
        dst = QImage(src.size(), QImage::Format_RGB32);
    if (dst.isNull()) { GLOG("LUT applyInto: dst alloc FAILED -> keep previous frame"); return; }   // v39：低内存不再写空 scanLine
    dst.detach();   // v83：防止src/dst为同一QImage（自别名）时dst.scanLine触发detach使已取的src行指针悬垂

    const int w = src.width(), h = src.height();
    const int n = m_size;
    const int nm1 = n - 1;

    // 预计算 256 项轴查找表：pos = (base<<15) | frac15（base 0..n-1，frac 0..32767）
    // r101：按 DOMAIN_MIN/MAX 逐通道映射（默认 0..1 时与原公式一致）
    int axisR[256], axisG[256], axisB[256];
    lutBuildAxis(axisR, nm1, m_dmin[0], m_dmax[0]);
    lutBuildAxis(axisG, nm1, m_dmin[1], m_dmax[1]);
    lutBuildAxis(axisB, nm1, m_dmin[2], m_dmax[2]);

    const quint16 *d = m_data.constData();
    const int n3 = n * 3;
    const int n2_3 = n * n * 3;
#define LERP(ia, ib, f) ((((int)(d[(ib)]) - (int)(d[(ia)])) * (f)) >> 15)
#define TETRAP(c0, c1, c2, c3, f1, f2, f3) \
    ((int)(d[(c0)]) + LERP(c0, c1, f1) + LERP(c1, c2, f2) + LERP(c2, c3, f3))
    for (int y = 0; y < h; y++) {
        if (abortFlag && *abortFlag) return;   // r87：中止标志由调用方传入（主线程预览传 0 → 不再被后台取消误伤定格）
        const QRgb *line = (const QRgb *)src.constScanLine(y);
        QRgb *o = (QRgb *)dst.scanLine(y);
        for (int x = 0; x < w; x++) {
            const QRgb px = line[x];
            const int ax = axisR[qRed(px)], ay = axisG[qGreen(px)], az = axisB[qBlue(px)];
            const int x0 = ax >> 15, y0 = ay >> 15, z0 = az >> 15;
            const int fx = ax & 0x7fff, fy = ay & 0x7fff, fz = az & 0x7fff;
            const int x1 = x0 < nm1 ? x0 + 1 : x0;
            const int y1 = y0 < nm1 ? y0 + 1 : y0;
            const int z1 = z0 < nm1 ? z0 + 1 : z0;

            const int base = ((z0 * n + y0) * n + x0) * 3;

            // 三个轴：分数 + 单位步进偏移（轴被钳制在边界时步进为 0）
            int f1 = fx, f2 = fy, f3 = fz;
            int o1 = (x1 == x0) ? 0 : 3;
            int o2 = (y1 == y0) ? 0 : n3;
            int o3 = (z1 == z0) ? 0 : n2_3;
            // 排序网络：按分数降序（f1 最大），同步交换步进偏移——单条插值路径，无数据依赖分支
            if (f1 < f2) { int t = f1; f1 = f2; f2 = t; t = o1; o1 = o2; o2 = t; }
            if (f2 < f3) { int t = f2; f2 = f3; f3 = t; t = o2; o2 = o3; o3 = t; }
            if (f1 < f2) { int t = f1; f1 = f2; f2 = t; t = o1; o1 = o2; o2 = t; }

            const int c0 = base;
            const int c1 = base + o1;
            const int c2 = base + o1 + o2;
            const int c3 = base + o1 + o2 + o3;

            const int ro = TETRAP(c0, c1, c2, c3, f1, f2, f3);
            const int go = TETRAP(c0 + 1, c1 + 1, c2 + 1, c3 + 1, f1, f2, f3);
            const int bo = TETRAP(c0 + 2, c1 + 2, c2 + 2, c3 + 2, f1, f2, f3);

            // 关键钳制：整数截断累计误差可把 0 附近的插值结果压到 -1/-2——
            // 若直接 qRgb(-1,...)，-1 打包成 0xFF 通道 → 暗部出现纯红/纯蓝小方块（用户实测两个 LUT 复现）
            o[x] = qRgb(qBound(0, ro >> 8, 255), qBound(0, go >> 8, 255), qBound(0, bo >> 8, 255)) | (px & 0xff000000);
        }
    }
#undef LERP
#undef TETRAP
}

// 原地套用（深拷贝后再写：scanLine 不触发隐式共享 detach，写穿会污染共享同一缓冲的其它 QImage）
void Lut::apply(QImage &img) const
{
    if (!isValid() || img.isNull()) return;
    if (img.format() != QImage::Format_RGB32 && img.format() != QImage::Format_ARGB32)
        img = img.convertToFormat(QImage::Format_RGB32);
    img.detach();
    applyInto(img, img, 0);
}

// 后台 worker 专用：可被 g_jobAbort 中止的原地套用（主线程实时预览用 apply/applyInto，不受中止影响）
void Lut::applyAbortable(QImage &img) const
{
    if (!isValid() || img.isNull()) return;
    if (img.format() != QImage::Format_RGB32 && img.format() != QImage::Format_ARGB32)
        img = img.convertToFormat(QImage::Format_RGB32);
    img.detach();
    applyInto(img, img, &g_jobAbort);
}
