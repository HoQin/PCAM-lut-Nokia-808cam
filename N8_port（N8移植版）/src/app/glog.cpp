// Pcam 诊断日志实现（v1.2-beta）：线程安全追加写 E:/Pcam/diag/pcam.log，>256KB 轮转为 .old
// 同版修订：新增全局运行日志开关；关闭时不写入/不flush/不加锁，启用时照旧。
// 2026-12-25：日志改为内存缓冲，每 200ms 或 4KB 批量写盘+flush（原每行同步flush在808上一条可卡20-70ms；
//             一次触摸对焦十余条日志累计拖慢约200-500ms）。显式 glogFlush()/导出/正常退出/关闭日志均落盘。
// 2026-12-26 N8：轮转/打开每一步都检查结果（原实现无论成败都把 g_logSize 清零、且重开失败后句柄已关对象仍在，
//             之后每条日志被静默丢弃——运行日志会“假死”到用户手动切一次开关；.old 删不掉时文件还会无限增长）。
#include "glog.h"
#include <QAtomicInt>
#include <QFile>
#include <QDir>
#include <QDateTime>
#include <QMutex>
#include <QMutexLocker>
#include <QFileInfo>
#include <QByteArray>

QString errName(int e) { return QString("error %1").arg(e); }

static QMutex g_logMutex;
static QAtomicInt g_logEnabled(1);   // 默认开；main 在启动日志前读 ini logEnabled 并调用 glogSetEnabled
static QFile *g_logFile = 0;
static QString g_logPath;
static qint64 g_logSize = 0;
static QByteArray g_logBuf;
static qint64 g_logLastFlushMs = 0;
static const qint64 kLogMax = 256 * 1024;
static const int kLogBufFlushBytes = 4096;
static const qint64 kLogFlushIntervalMs = 200;
static qint64 g_logRetryOpenMs = 0;    // 文件打不开后的下次自动重开时刻（最多每 5s 试一次，不每条日志都去撞盘）
static qint64 g_logNextRotateMs = 0;   // 轮转失败后的下次尝试时刻（.old 删不掉时不至于每写一条就 close/remove/rename/open）
static const qint64 kLogRetryOpenIntervalMs = 5000;
static const qint64 kLogRotateRetryMs = 60000;

bool glogEnabled() { return g_logEnabled.fetchAndAddAcquire(0) != 0; }

static void glogFlushBufLocked()
{
    if (g_logFile && g_logFile->isOpen() && !g_logBuf.isEmpty()) {
        const qint64 n = g_logFile->write(g_logBuf);
        const bool flushed = g_logFile->flush();
        if (n != (qint64)g_logBuf.size() || !flushed || g_logFile->error() != QFile::NoError) {
            // 第二轮：写/flush 失败不能照旧清空（否则最接近故障的尾段静默丢失）；保留尾部并限长防膨胀
            if (g_logBuf.size() > 64 * 1024) g_logBuf = g_logBuf.right(64 * 1024);
            g_logLastFlushMs = QDateTime::currentMSecsSinceEpoch();
            return;
        }
    }
    g_logBuf.clear();
    g_logLastFlushMs = QDateTime::currentMSecsSinceEpoch();
}

// 以追加方式打开日志文件（目录不存在则先建）。失败时释放文件对象并返回 false——
// 不留下「对象在、句柄关」的假在线状态（那会让之后每条日志被 isOpen() 静默丢弃）。
static bool glogOpenAppendLocked()
{
    if (g_logPath.isEmpty()) return false;
    if (g_logFile && g_logFile->isOpen()) return true;
    if (!g_logFile) {
        QDir().mkpath(QFileInfo(g_logPath).absolutePath());
        g_logFile = new QFile(g_logPath);
    }
    if (!g_logFile->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) { delete g_logFile; g_logFile = 0; return false; }
    g_logSize = g_logFile->size();
    g_logLastFlushMs = QDateTime::currentMSecsSinceEpoch();
    return true;
}

static void glogRotateLocked();

void glogInit(const QString &path)
{
    QMutexLocker l(&g_logMutex);
    if (g_logFile) glogFlushBufLocked();
    g_logBuf.clear();
    g_logPath = path;
    if (g_logFile) { g_logFile->close(); delete g_logFile; g_logFile = 0; }
    g_logRetryOpenMs = 0;                     // 重新初始化：立即允许打开/重试
    g_logNextRotateMs = 0;                    // 重新初始化：清掉上一文件的轮转重试闸
    if (!glogEnabled()) return;             // 关闭时不创建/打开文件，启动首条日志也不写
    if (!glogOpenAppendLocked()) return;
    if (g_logSize > kLogMax) glogRotateLocked();
}

// 轮转：pcam.log → pcam.log.old，再新开 pcam.log。逐步看结果：
//  · 改名失败（典型：.old 被占用删不掉）→ 日志仍在原文件，继续追加并保留真实大小（不假装已清零 → 文件无限增长），
//    60s 内不再重试，避免每写一条都 close/remove/rename/open 抖动。
//  · 改名成功但新文件打不开（满盘/目录丢失）→ 释放文件对象，旧日志安全留在 .old；glogWrite 最多每 5s 自愈重开一次。
static void glogRotateLocked()
{
    if (!g_logFile || g_logPath.isEmpty()) return;
    glogFlushBufLocked();
    const qint64 sizeBefore = g_logSize;
    g_logFile->close();
    const QString old = g_logPath + ".old";
    QFile::remove(old);
    const bool renamed = QFile::rename(g_logPath, old);
    // 只有改名失败才需要 60s 重试闸；成功轮转的新文件不应被上一文件的失败闸拖住
    g_logNextRotateMs = renamed ? 0 : QDateTime::currentMSecsSinceEpoch() + kLogRotateRetryMs;
    if (!glogOpenAppendLocked()) return;      // 失败时已释放 g_logFile（缓冲的尾段保留，重开后写出）
    if (!renamed) g_logSize = sizeBefore;     // 仍在写同一个文件：保留真实大小
}

void glogWrite(const QString &line)
{
    if (!glogEnabled()) return;              // 快速无锁前置检查（宏通常已在求值前短路）
    QMutexLocker l(&g_logMutex);
    if (!glogEnabled()) return;              // 等锁期间被关闭：不再写
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!g_logFile) {
        // 2026-12-26 N8：启动/轮转时打不开（盘未就绪、被占用）不再永久丢日志——最多每 5s 自愈重开一次
        if (now < g_logRetryOpenMs) return;
        g_logRetryOpenMs = now + kLogRetryOpenIntervalMs;
        if (!glogOpenAppendLocked()) return;
    }
    if (g_logSize > kLogMax && now >= g_logNextRotateMs) glogRotateLocked();
    if (!g_logFile || !g_logFile->isOpen()) return;
    const QByteArray b = (QDateTime::currentDateTime().toString("MM-dd hh:mm:ss.zzz ") + line + "\n").toUtf8();
    g_logBuf.append(b);
    g_logSize += b.size();
    if (g_logBuf.size() >= kLogBufFlushBytes || now - g_logLastFlushMs >= kLogFlushIntervalMs) glogFlushBufLocked();
}

bool glogSetEnabled(bool on)
{
    if (!on) {
        g_logEnabled.fetchAndStoreRelease(0);
        QMutexLocker l(&g_logMutex);
        if (g_logFile) { glogFlushBufLocked(); g_logFile->close(); delete g_logFile; g_logFile = 0; }
        g_logBuf.clear();
        return true;
    }
    g_logEnabled.fetchAndStoreRelease(1);
    QMutexLocker l(&g_logMutex);
    if (g_logFile) return g_logFile->isOpen();      // 已打开
    if (g_logPath.isEmpty()) return true;           // main 在 glogInit 前先按 ini 预置开关：此时只登记 enabled，glogInit 负责打开
    if (!glogOpenAppendLocked()) { g_logEnabled.fetchAndStoreRelease(0); return false; }   // 开启失败：不要假报 enabled，UI 可提示重试
    if (g_logSize > kLogMax) glogRotateLocked();
    const bool ok = g_logFile && g_logFile->isOpen();
    if (!ok) g_logEnabled.fetchAndStoreRelease(0);
    return ok;
}

void glogFlush()
{
    if (!glogEnabled()) return;
    QMutexLocker l(&g_logMutex);
    if (g_logFile) glogFlushBufLocked();
}
void glogAsync() {}
