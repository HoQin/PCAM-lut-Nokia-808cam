// Pcam 诊断日志实现（v1.2-beta）：线程安全追加写 E:/Pcam/diag/pcam.log，>256KB 轮转为 .old
// 同版修订：新增全局运行日志开关；关闭时不写入/不flush/不加锁，启用时照旧。
// 2026-12-25：日志改为内存缓冲，每 200ms 或 4KB 批量写盘+flush（原每行同步flush在808上一条可卡20-70ms；
//             一次触摸对焦十余条日志累计拖慢约200-500ms）。显式 glogFlush()/导出/正常退出/关闭日志均落盘。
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

void glogInit(const QString &path)
{
    QMutexLocker l(&g_logMutex);
    if (g_logFile) glogFlushBufLocked();
    g_logBuf.clear();
    g_logPath = path;
    QDir().mkpath(QFileInfo(path).absolutePath());
    if (g_logFile) { g_logFile->close(); delete g_logFile; g_logFile = 0; }
    if (!glogEnabled()) return;             // 关闭时不创建/打开文件，启动首条日志也不写
    g_logFile = new QFile(path);
    if (!g_logFile->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) { delete g_logFile; g_logFile = 0; return; }
    g_logSize = g_logFile->size();
    g_logLastFlushMs = QDateTime::currentMSecsSinceEpoch();
    if (g_logSize > kLogMax) { g_logFile->close(); QFile::remove(path + ".old"); QFile::rename(path, path + ".old"); g_logFile->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text); g_logSize = 0; }
}

static void glogRotateLocked()
{
    if (!g_logFile || g_logPath.isEmpty()) return;
    glogFlushBufLocked();
    g_logFile->close();
    const QString old = g_logPath + ".old";
    QFile::remove(old);
    QFile::rename(g_logPath, old);
    g_logFile->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text);
    g_logSize = 0;
    g_logLastFlushMs = QDateTime::currentMSecsSinceEpoch();
}

void glogWrite(const QString &line)
{
    if (!glogEnabled()) return;              // 快速无锁前置检查（宏通常已在求值前短路）
    QMutexLocker l(&g_logMutex);
    if (!glogEnabled()) return;              // 等锁期间被关闭：不再写
    if (!g_logFile) return;
    if (g_logSize > kLogMax) glogRotateLocked();
    if (!g_logFile->isOpen()) return;
    const QByteArray b = (QDateTime::currentDateTime().toString("MM-dd hh:mm:ss.zzz ") + line + "\n").toUtf8();
    g_logBuf.append(b);
    g_logSize += b.size();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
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
    QDir().mkpath(QFileInfo(g_logPath).absolutePath());
    QFile *f = new QFile(g_logPath);
    if (!f->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        delete f; g_logFile = 0; g_logEnabled.fetchAndStoreRelease(0);   // 开启失败：不要假报 enabled，UI 可提示重试
        return false;
    }
    g_logFile = f; g_logSize = g_logFile->size();
    g_logLastFlushMs = QDateTime::currentMSecsSinceEpoch();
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
