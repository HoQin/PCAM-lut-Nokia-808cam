// Pcam LUT 引擎实现：.cube 快速整数解析 + 整数定点四面体插值。
#include "resources_p.h"
#include "lut.h"
#include <QFile>
#include <QBuffer>
#include <QFileInfo>
#include <QByteArray>
#include <cstdlib>
#include "noisered.h"
#include <QDateTime>
#include "glog.h"
#include <QDir>
#include <cstring>
#include <QCryptographicHash>
#include <QThreadPool>
#include <QRunnable>
#include <QCoreApplication>
#include <QTimer>
#include "gosclock.h"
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
static void lutBuildAxis(int *axis, int nm1, float dmin, float dmax, int stride, int axisId, bool packed)
{
    // 分母 255*128：默认域下每个 8 位输入恰好落在整数坐标上。仅自定义 DOMAIN 在建轴时使用浮点。
    const int den = 255 * 128;
    const bool normal = (dmin == 0.0f && dmax == 1.0f) || !(dmax > dmin);
    for (int i = 0; i < 256; ++i) {
        int coord = i * nm1 * 128;
        if (!normal) {
            const double u = (i / 255.0 - dmin) / (double(dmax) - dmin);
            coord = u <= 0.0 ? 0 : (u >= 1.0 ? nm1 * den : int(u * (nm1 * den) + 0.5));
        }
        // 末端用最后一个有效单元的全权重，四个顶点始终在表内。低 16 位为预乘的网格坐标。
        const int base = qMin(nm1 - 1, coord / den);
        const int fraction = (coord - base * den) << 16;
        axis[i] = packed ? fraction | (axisId<<20) | (3*base*stride)
                         : fraction | (axisId<<13) | (base*stride);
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
            if (e > 0) { if (q == 0) e = 0; else if (e > 10) e = 10; for (int k = 0; k < e; k++) { q *= 10; if (q > kMax) { q = kMax; break; } } }   // v1.22 r120 修订：防 0e999999 正指数死循环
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

// The file timestamp may be coarse or preserved on replacement. Bind a
// cache entry to the bytes parsed, never to a later background write.
// Check the full small table or at most 3 KiB for a large .cube.
static QByteArray lutSourceKey(const QString &path, QIODevice &src)
{
    const qint64 size = src.size();
    if (size <= 0 || size > 8LL*1024*1024) return QByteArray();
    QCryptographicHash key(QCryptographicHash::Sha1);
    key.addData(path.toUtf8());
    const bool wholeTable = size <= 3072;
    const int length = wholeTable ? int(size) : 1024;
    const qint64 offsets[] = { 0, (size-length)/2, size-length };
    for (int i = 0; i < (wholeTable ? 1 : 3); ++i) {
        if (!src.seek(offsets[i])) return QByteArray();
        const QByteArray block = src.read(length);
        if (block.size() != length) return QByteArray();
        key.addData(block);
    }
    return key.result();
}

static QByteArray lutFileKey(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly | QIODevice::Unbuffered) ? lutSourceKey(path,file) : QByteArray();
}

bool Lut::sourceCurrent() const
{
    return !m_sourceKey.isEmpty() && m_sourceKey == lutFileKey(m_path);
}

// The 76-byte header retains its layout. Older path-only keys miss once.
static const int kLutCacheHeader = 76;
static const char *kLutCacheMagic = "PCLUT121";

static QString lutCachePath(const QString &src)
{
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

// Recover interrupted publications before admitting a writer. Never probe or
// delete unrelated .bin files here. lutCacheLoad verifies the selected entry
// and a miss is replaced only after parsing and committing a fresh table.
static void lutCacheSweep()
{
    GosClock elapsed; elapsed.start();
    const QDir dir("E:/Pcam/lutcache");
    const QStringList names=dir.entryList(QStringList()<<"*.bin.old"<<"*.bin.tmp*",
                                           QDir::Files,QDir::Unsorted);
    int removed=0, restored=0;
    for (int i=0;i<names.size();++i) {
        const QString name=names.at(i);
        const QString base=name.left(44);
        if (!lutCacheBaseName(base)) continue;
        const QString tail=name.mid(44);
        if (tail==".old") {
            // If both exist, leave the backup to the normal commit path.
            const QString target=dir.filePath(base);
            if (!QFile::exists(target) && QFile::rename(dir.filePath(name),target)) ++restored;
        } else if (tail==".tmp" || (tail.startsWith(".tmp") && lutCacheAllDigits(tail.mid(4)))) {
            if (QFile::remove(dir.filePath(name))) ++removed;
        }
    }
    GLOG(QString("LUT cache recovery entries=%1 removed=%2 restoredOld=%3 ms=%4")
         .arg(names.size()).arg(removed).arg(restored).arg(elapsed.elapsed()));
}

static bool lutCacheLoad(const QString &src, QByteArray &key, int &n, float *dmin, float *dmax, QVector<quint16> &out)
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
    const QFileInfo fi(src);
    if (!fi.isFile() || nn < 2 || nn > 65 || cnt != (quint32)nn * nn * nn * 3u) return false;
    if (sz != (qint64)fi.size() || mt != fi.lastModified().toMSecsSinceEpoch()) return false;
    if (b.size() != kLutCacheHeader + (int)cnt * 2) return false;
    key = lutFileKey(src);
    if (key.size() != 20 || memcmp(b.constData()+56,key.constData(),20) != 0) return false;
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

// 首次清扫与首批后台快选不能同时读写 .tmp/.old。后续读取不持有写盘锁。
static QMutex g_lutSweepLock;
static QMutex g_lutTimerInit;
static QAtomicInt g_lutWriting(0);
static bool lutSourceMatches(const QString &src, qint64 bytes, qint64 stamp)
{
    const QFileInfo current(src);
    return current.isFile() && current.size() == bytes && current.lastModified().toMSecsSinceEpoch() == stamp;
}

static void lutCacheSave(const QString &src, const QByteArray &srcHash, qint64 sz, qint64 mt, int n, const float *dmin, const float *dmax, const QVector<quint16> &data)
{
    // 只写读取当时的源版本。后台开始前若被同名替换，旧表绝不能套上新文件的元数据。
    if (data.isEmpty() || !lutSourceMatches(src, sz, mt)) return;
    const quint32 nn = (quint32)n, cnt = (quint32)data.size();
    if (cnt != nn * nn * nn * 3u) return;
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
    if (!QDir().mkpath("E:/Pcam/lutcache")) return;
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
        if (ioErr || f.error() != QFile::NoError || QFileInfo(tp).size() != b.size()) {   // U21：写失败/短写/未同步 → 清 tmp，绝不覆盖旧缓存
            GLOG(QString("LUT cache save write/sync FAIL tmp=%1 wrote=%2/%3 flush=%4 err=%5").arg(tp).arg(w).arg(b.size()).arg(flushed ? 1 : 0).arg((int)f.error()));
            QFile::remove(tp);
            return;
        }
    }
    if (!lutSourceMatches(src, sz, mt)) { QFile::remove(tp); return; }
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

// Cache publication is optional. An event-loop timer owns a short queue of
// implicitly shared tables. Never sleep in the pool or hold a lock during I/O.
struct PendingLut {
    QString src, title;
    QByteArray key;
    qint64 bytes, stamp;
    int n;
    float lo[3], hi[3];
    QVector<quint16> data;
};
class LutCacheSaveTask : public QRunnable
{
public:
    explicit LutCacheSaveTask(const PendingLut &entry) : permit(PcamResources::Table), m_entry(entry) {}
    bool granted() const { return permit.granted(); }
    void run() {
        try {
            const PendingLut &e=m_entry;
            const qint64 t0=QDateTime::currentMSecsSinceEpoch();
            lutCacheSave(e.src,e.key,e.bytes,e.stamp,e.n,e.lo,e.hi,e.data);
            GLOG(QString("LUT cache save async done %1 ms=%2").arg(QFileInfo(e.src).baseName()).arg(QDateTime::currentMSecsSinceEpoch()-t0));
        } catch (...) {} // A cache allocation failure never invalidates the selected table.
        g_lutWriting.fetchAndStoreRelease(0);
    }
private:
    PcamResources::Storage permit;
    PendingLut m_entry;
};

class LutCacheIdle : public QTimer
{
public:
    LutCacheIdle() : m_armed(false) {
        setInterval(QuietMs);
        QCoreApplication *app=QCoreApplication::instance();
        moveToThread(app->thread());
        // Disarm on the main thread before its event dispatcher shuts down.
        connect(app,SIGNAL(aboutToQuit()),this,SLOT(stop()),Qt::DirectConnection);
    }
    bool touch(const QString &path, PendingLut &hit) {
        QMutexLocker lock(&m_lock);
        m_last.start();
        for (int i=m_pending.size()-1;i>=0;--i) {
            if (m_pending.at(i).src==path) {
                hit=m_pending.at(i);
                if (i!=m_pending.size()-1) m_pending.move(i,m_pending.size()-1);
                return true;
            }
        }
        return false;
    }
    void defer(const QString &path,const QString &title,const QByteArray &key,qint64 bytes,qint64 stamp,int n,
               const float *lo,const float *hi,const QVector<quint16> &data) {
        PendingLut e;
        e.src=path; e.title=title; e.key=key; e.bytes=bytes; e.stamp=stamp; e.n=n; e.data=data;
        memcpy(e.lo,lo,sizeof(e.lo)); memcpy(e.hi,hi,sizeof(e.hi));
        QMutexLocker lock(&m_lock);
        m_last.start();
        int words=e.data.size();
        for (int i=m_pending.size()-1;i>=0;--i) {
            if (m_pending.at(i).src==path) m_pending.removeAt(i);
            else words+=m_pending.at(i).data.size();
        }
        while (!m_pending.isEmpty() && (m_pending.size()>=3 || words>65*65*65*3)) {
            words-=m_pending.first().data.size(); m_pending.removeFirst();
        }
        m_pending.append(e);
        if (!m_armed) m_armed=QMetaObject::invokeMethod(this,"start",Qt::QueuedConnection);
    }
protected:
    void timerEvent(QTimerEvent *event) {
        if (event->timerId()!=timerId()) return;
        stop();
        QMutexLocker lock(&m_lock);
        m_armed=false;
        if (m_pending.isEmpty() || QCoreApplication::closingDown()) return;
        const int left=QuietMs-int(qMin<qint64>(QuietMs,m_last.elapsed()));
        if (left<=0 && PcamResources::canStart(PcamResources::Table) && g_lutWriting.testAndSetOrdered(0,1)) {
            LutCacheSaveTask *task=0;
            try {
                task=new LutCacheSaveTask(m_pending.last());
                if (task && task->granted() && QThreadPool::globalInstance()->tryStart(task)) {
                    task=0;
                    m_pending.removeLast();
                } else { delete task; g_lutWriting.fetchAndStoreRelease(0); }
            } catch (...) { delete task; g_lutWriting.fetchAndStoreRelease(0); }
        }
        if (!m_pending.isEmpty()) {
            start(left>0 ? left : (PcamResources::cachePressure() ? 600 : int(QuietMs)));
            m_armed=isActive();
        } else setInterval(QuietMs);
    }
private:
    enum { QuietMs=2300 };
    QMutex m_lock;
    GosClock m_last;
    QList<PendingLut> m_pending;
    bool m_armed;
};
Q_GLOBAL_STATIC(LutCacheIdle, lutCacheIdle)

// 解析 .cube：LUT_3D_SIZE N 后跟 N^3 行 "r g b"（0..1 或 0..255 自动识别）
bool Lut::load(const QString &path)
{
    m_path = path;   // 2026-12-23：保留文件身份；即使后面解析失败也不会把旧路径当有效
    const qint64 t0 = QDateTime::currentMSecsSinceEpoch();
    m_size = 0;
    m_sourceKey.clear();
    m_data = QVector<quint16>();   // Drop any previous allocation before loading the next cube.
    m_name = QFileInfo(path).baseName();
    for (int k = 0; k < 3; k++) { m_dmin[k] = 0.0f; m_dmax[k] = 1.0f; }   // r101：DOMAIN 默认 0..1

    LutCacheIdle *idle=0;
    if (QCoreApplication::instance() && !QCoreApplication::closingDown()) {
        try {
            // Serialize initial construction: Qt4 can create competing temporary
            // Q_GLOBAL_STATIC instances on simultaneous background first use.
            { QMutexLocker init(&g_lutTimerInit); idle=lutCacheIdle(); }
            PendingLut hit;
            if (idle && idle->touch(path,hit) && lutSourceMatches(path,hit.bytes,hit.stamp) &&
                !hit.key.isEmpty() && hit.key==lutFileKey(path)) {
                m_sourceKey=hit.key;
                m_name=hit.title; m_size=hit.n; m_data=hit.data;
                memcpy(m_dmin,hit.lo,sizeof(m_dmin)); memcpy(m_dmax,hit.hi,sizeof(m_dmax));
                return isValid();
            }
        } catch (...) {} // optional shortcut, continue with normal load
    }
    // Serialize recovery with the first lookup. Other loads never scan the directory.
    {
        QMutexLocker guard(&g_lutSweepLock);
        static bool s_lutCacheSwept = false;
        if (!s_lutCacheSwept) { lutCacheSweep(); s_lutCacheSwept = true; }
    }
    {
        const qint64 tc0 = QDateTime::currentMSecsSinceEpoch();
        int cn = 0; float cdmin[3], cdmax[3]; QVector<quint16> cd;
        if (lutCacheLoad(path, m_sourceKey, cn, cdmin, cdmax, cd)) {
            m_size = cn;
            for (int k = 0; k < 3; k++) { m_dmin[k] = cdmin[k]; m_dmax[k] = cdmax[k]; }
            m_data = cd;
            GLOG(QString("LUTLOADCACHE %1 n=%2 bytes=%3 read=%4 total=%5")
                 .arg(m_name).arg(cn).arg(cd.size() * 2).arg(QDateTime::currentMSecsSinceEpoch() - tc0).arg(QDateTime::currentMSecsSinceEpoch() - t0));
            return isValid();
        }
    }

    const QFileInfo sourceInfo(path);
    const qint64 sourceSize = sourceInfo.size(), sourceStamp = sourceInfo.lastModified().toMSecsSinceEpoch();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    if (f.size() <= 0 || f.size() > 8LL*1024*1024) { GLOG(QString("LUTLOAD %1 rejected size=%2").arg(m_name).arg(f.size())); return false; }   // v39：readAll 前硬上限
    QByteArray raw = f.readAll();
    if (raw.size() != sourceSize || f.error() != QFile::NoError) return false;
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
    for (int k = 0; k < 3; k++) {   // v1.22 r120 修订：坏 DOMAIN → 回落 0..1（防 NaN 轴/越界）；此 Qt 无 qIsFinite，手写判断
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
    // No parser pointer is used below. Release the text before allocating the
    // 16-bit table, including on the synchronous N8 cache path.
    const int rawBytes = raw.size();
    { QBuffer source(&raw);
      if (!source.open(QIODevice::ReadOnly)) return false;
      m_sourceKey = lutSourceKey(path,source); }
    raw = QByteArray();
    const qint64 t3 = QDateTime::currentMSecsSinceEpoch();

    // 3) 归一化：r101 —— 只有明显是 0..255 编码（出现 >1.5）才按 255 缩放；轻微 >1 的 HDR/扩展域表不再被整表压暗
    //    r107：用定点阈值（1.5*257*65536），不再经过 float。
    const quint32 *values = qs.constData();
    int nBig = 0;
    for (int i = 0; i < qs.size(); i++) if (values[i] > (257u * 65536u * 3u) / 2u) nBig++;
    const bool scaled = nBig * 64 > qs.size();   // r108：需 >=1/64 的值 >1.5 才判 0..255 表（防个别离群值把整表压暗）
    const qint64 t4 = QDateTime::currentMSecsSinceEpoch();

    // 4) 转 16 位定点：q = round(value*257*65536)，直接整数换算（无浮点/NaN 问题）
    if (!lutSourceMatches(path, sourceSize, sourceStamp)) return false;
    m_size = expected;
    m_data.resize(qs.size());
    quint16 *target = m_data.data();
    if (scaled) {
        for (int i = 0; i < qs.size(); i++)
            target[i] = (quint16)((values[i] + 32768u) >> 16);                  // == round(value*257)
    } else {
        const quint32 kOne = 257u * 65536u;                                  // 1.0 的定点
        for (int i = 0; i < qs.size(); i++) {
            const quint32 q = values[i];
            // q>=kOne 时先夹 65535，避免 q*255 溢出 32 位
            target[i] = q >= kOne ? 65535 : (quint16)((q * 255u + 32768u) >> 16);   // == round(value*65535)
        }
    }
    qs = QVector<quint32>();   // Cache writes need only the 16-bit table.
    const qint64 t5 = QDateTime::currentMSecsSinceEpoch();
    GLOG(QString("LUTLOAD %1 n=%2 bytes=%3 read=%4 hdr=%5 tok=%6 scan=%7 conv=%8 total=%9 scaled=%10")
         .arg(m_name).arg(expected).arg(rawBytes).arg(t1-t0).arg(t2-t1).arg(t3-t2).arg(t4-t3).arg(t5-t4).arg(t5-t0).arg(scaled ? 1 : 0));
    if (idle) {
        try { idle->defer(path,m_name,m_sourceKey,sourceSize,sourceStamp,expected,m_dmin,m_dmax,m_data); } catch (...) {}
    }
    return isValid();
}

// 整数定点四面体插值（读 src 写 dst；src 与 dst 可为同一缓冲——逐像素先读后写，无跨像素依赖）。
// 保持四面体及 16 位表不变。四个顶点一次加权后按 65535→255 舍入，避免三段差分截断和 >>8 的暗亮偏差。
// 每像素只用 32 位整数；预览、原地套色和后台定稿共用。
void Lut::applyInto(const QImage &src, QImage &dst, const QAtomicInt *abortFlag, int uprightExif) const
{
    if (!isValid() || src.isNull()) return;
    if (uprightExif!=1 && (&src==&dst || src.format()!=QImage::Format_RGB32 ||
                           uprightExif<2 || uprightExif>8 || (abortFlag && *abortFlag))) return;
    // RGB16 等非 4 字节格式：先统一转 RGB32 再处理（防按 4 字节读 2 字节像素造成花屏）
    if (src.format() != QImage::Format_RGB32 && src.format() != QImage::Format_ARGB32) {
        dst = src.convertToFormat(QImage::Format_RGB32);
        applyInto(dst, dst, abortFlag);
        return;
    }
    QSize target=src.size();
    if (uprightExif>=5) target.transpose();
    if (dst.size() != target || (dst.format() != QImage::Format_RGB32 && dst.format() != QImage::Format_ARGB32))
        dst = QImage(target, QImage::Format_RGB32);
    if (dst.isNull()) { GLOG("LUT applyInto: dst alloc FAILED -> keep previous frame"); return; }   // v39：低内存不再写空 scanLine
    dst.detach();   // v83：防止src/dst为同一QImage（自别名）时dst.scanLine触发detach使已取的src行指针悬垂

    if (dst.isNull()) { GLOG("LUT applyInto: dst detach FAILED"); return; }
    const int w = src.width(), h = src.height();
    const int n = m_size;
    const int nm1 = n - 1;

    int axisR[256], axisG[256], axisB[256];
    // For [0,1] the lower 7 fractional bits are always zero, leaving
    // room for the complete vertex offset and axis ID. Preserve the original
    // 1/32640 step for all other .cube DOMAIN declarations.
    const bool packed = n<=65 && m_dmin[0]==0.f && m_dmin[1]==0.f && m_dmin[2]==0.f
                     && m_dmax[0]==1.f && m_dmax[1]==1.f && m_dmax[2]==1.f;
    lutBuildAxis(axisR, nm1, m_dmin[0], m_dmax[0], 1, 0, packed);
    lutBuildAxis(axisG, nm1, m_dmin[1], m_dmax[1], n, 1, packed);
    lutBuildAxis(axisB, nm1, m_dmin[2], m_dmax[2], packed ? n*n : n, 2, packed);
    const quint16 *d = m_data.constData();
    const int steps[3] = {3, n*3, n*n*3};
    const int diagonal = steps[0]+steps[1]+steps[2];
    if (uprightExif!=1) {
        // Gather a small block in sensor order, then grade straight into
        // the writer's frame. No full rotated intermediate or second LUT.
        const bool turn=uprightExif>=5;
        const bool flipX=uprightExif==2 || uprightExif==3 || uprightExif==6 || uprightExif==7;
        const bool flipY=uprightExif==3 || uprightExif==4 || uprightExif==7 || uprightExif==8;
        const int pitch=src.bytesPerLine()/4;
        const int sx=flipX?-1:1, sy=flipY?-pitch:pitch;
        const QRgb *first=reinterpret_cast<const QRgb *>(src.constBits())+
            (flipX?w-1:0)+(flipY?h-1:0)*pitch;
        const int dx=turn?sy:sx,dy=turn?sx:sy;
        QRgb *output=reinterpret_cast<QRgb *>(dst.bits());
        const int stride=dst.bytesPerLine()/4;
        QRgb tile[16*16];
        for (int y=0;y<target.height();y+=16) {
            const int ny=qMin(16,target.height()-y);
            for (int x=0;x<target.width();x+=16) {
                if (abortFlag && *abortFlag) { dst=QImage(); return; }
                const int nx=qMin(16,target.width()-x);
                const QRgb *block=first+y*dy+x*dx;
                for (int j=0;j<ny;++j) {
                    const QRgb *row=block+j*dy;
                    QRgb *line=tile+16*j;
                    int i=0;
                    for (;i+3<nx;i+=4) {
                        line[i]=row[i*dx]; line[i+1]=row[(i+1)*dx];
                        line[i+2]=row[(i+2)*dx]; line[i+3]=row[(i+3)*dx];
                    }
                    for (;i<nx;++i) line[i]=row[i*dx];
                }
                for (int j=0;j<ny;++j) {
                    QRgb *out=output+(y+j)*stride+x;
                    if (packed) gradeRow<true>(tile+16*j,out,nx,axisR,axisG,axisB,d,steps,n,diagonal);
                    else gradeRow<false>(tile+16*j,out,nx,axisR,axisG,axisB,d,steps,n,diagonal);
                }
            }
        }
        return;
    }
    for (int y=0; y<h; ++y) {
        if (abortFlag && *abortFlag) return;
        const QRgb *line = reinterpret_cast<const QRgb *>(src.constScanLine(y));
        QRgb *out = reinterpret_cast<QRgb *>(dst.scanLine(y));
        if (packed) gradeRow<true>(line,out,w,axisR,axisG,axisB,d,steps,n,diagonal);
        else gradeRow<false>(line,out,w,axisR,axisG,axisB,d,steps,n,diagonal);
    }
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
