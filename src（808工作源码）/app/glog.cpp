// Pcam 诊断日志实现（v1.2-beta）：线程安全追加写 E:/Pcam/diag/pcam.log，>256KB 轮转为 .old
// 同版修订：新增全局运行日志开关；关闭时不写入/不flush/不加锁，启用时照旧。
// 2026-12-25：日志改为内存缓冲，每 200ms 或 4KB 批量写盘+flush（原每行同步flush在808上一条可卡20-70ms；
//             一次触摸对焦十余条日志累计拖慢约200-500ms）。显式 glogFlush()/导出/正常退出/关闭日志均落盘。
#include "resources_p.h"
#include "glog.h"
#include "gosclock.h"
#include <QThread>
#include <QWaitCondition>
#include <QAtomicInt>
#include <QFile>
#include <QDir>
#include <QDateTime>
#include <QMutex>
#include <QMutexLocker>
#include <QFileInfo>
#include <QByteArray>

QString errName(int e) { return QString("error %1").arg(e); }


// 控制操作在主线程串行发起，生产者只使用 g_queueLock，磁盘 I/O 永远在其外。
// 启动期（QApplication 之前）显式同步，glogAsync 后由写线程独占 QFile。
static QMutex g_controlLock, g_queueLock;
static QWaitCondition g_ready, g_ack;
static QAtomicInt g_logEnabled(1);
static bool g_async = false;
static QByteArray g_queue;
static GosClock g_firstQueued;
static const int kLimit = 64 * 1024;
static const int kWaitMs = 3000;
static const int kLogBufFlushBytes = 4096;
static const int kLogFlushIntervalMs = 200;
static const qint64 kLogMax = 256 * 1024;

// 以下文件状态仅在写线程或启动期访问。待重试缓冲与生产队列分别限长。
static QFile *g_logFile = 0;
static QString g_logPath;
static qint64 g_logSize = 0;
static QByteArray g_logBuf;
// Single writer only. Delay retries with the monotonic tick, including across wall-clock changes.
static GosClock g_logRetryOpen, g_logRetryRotate;
static const qint64 kLogRetryOpenIntervalMs = 5000, kLogRotateRetryMs = 60000;

bool glogEnabled() { return g_logEnabled.fetchAndAddAcquire(0) != 0; }

static void appendBounded(QByteArray &dst, const QByteArray &src)
{
    if (src.size() >= kLimit) { dst = src.right(kLimit); return; }
    if (dst.size() > kLimit - src.size()) {
        // 长期坏盘优先保留诊断尾段，按块腾空，避免每行都移动 64 KB。
        const int first = dst.indexOf('\n', qMax(kLimit / 4, src.size()) - 1);
        if (first < 0) dst.clear(); else dst.remove(0, first + 1);
    }
    dst.append(src);
}

void glogWrite(const QString &line)
{
    if (!glogEnabled()) return;
    const QByteArray b = (QDateTime::currentDateTime().toString("MM-dd hh:mm:ss.zzz ") + line + "\n").toUtf8();
    QMutexLocker l(&g_queueLock);
    if (!glogEnabled()) return;
    const int oldSize = g_queue.size();
    if (!oldSize) g_firstQueued.start();
    appendBounded(g_queue, b);
    if (!oldSize || (oldSize < kLogBufFlushBytes && g_queue.size() >= kLogBufFlushBytes))
        g_ready.wakeOne();
}

static void closeFile()
{
    delete g_logFile;
    g_logFile = 0;
}

static bool openFile()
{
    if (g_logFile && g_logFile->isOpen()) return true;
    if (g_logPath.isEmpty()) return false;
    QDir().mkpath(QFileInfo(g_logPath).absolutePath());
    if (!g_logFile) g_logFile = new QFile(g_logPath);
    if (!g_logFile->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        closeFile();
        return false;
    }
    g_logSize = g_logFile->size();
    return true;
}

static void rotate()
{
    closeFile();
    const QString old = g_logPath + ".old";
    if ((!QFile::exists(old) || QFile::remove(old)) && QFile::rename(g_logPath, old))
        g_logRetryRotate = GosClock();
    else
        g_logRetryRotate.start();
    if (!openFile()) g_logRetryOpen.start();
}

static bool writeBatchImpl(const QByteArray &batch, bool forceOpen)
{
    appendBounded(g_logBuf, batch);
    const bool opening = !g_logFile;
    if (opening) {
        if (!forceOpen && g_logRetryOpen.isValid() && g_logRetryOpen.elapsed() < kLogRetryOpenIntervalMs)
            return false;
        if (!openFile()) { g_logRetryOpen.start(); return false; }
    }
    // A flush without bytes must not rotate the just-finished batch out from under an export.
    if ((opening || !g_logBuf.isEmpty()) && g_logSize > kLogMax && (!g_logRetryRotate.isValid() || g_logRetryRotate.elapsed() >= kLogRotateRetryMs))
        rotate();
    if (!g_logFile || !g_logFile->isOpen()) return false;
    const bool recovering = g_logRetryOpen.isValid();
    g_logRetryOpen = GosClock();
    if (g_logBuf.isEmpty()) return true;
    const qint64 n = g_logFile->write(g_logBuf);
    const bool flushOk = g_logFile->flush();
    const bool ok = n == g_logBuf.size() && flushOk && g_logFile->error() == QFile::NoError;
    if (flushOk && n > 0) {
        g_logBuf.remove(0, int(n));
        g_logSize += n;
    }
    if (!ok) {
        // Reopen stale device handles on the writer. Preserve any unwritten suffix.
        closeFile();
        g_logRetryOpen.start();
    } else if (recovering) {
        GLOG("LOG storage recovered");
    }
    return ok;
}

// A log allocation or a failing QFile must not unwind through QThread::run.
static bool writeBatch(const QByteArray &batch, bool forceOpen)
{
    try { return writeBatchImpl(batch,forceOpen); }
    catch (...) {
        // Keep the bounded tail for the next open. An exceptional partial
        // write can duplicate a log line; never spin on a failed backend.
        closeFile();
        g_logRetryOpen.start();
        return false;
    }
}

static QByteArray takeQueue()
{
    QMutexLocker l(&g_queueLock);
    const QByteArray b = g_queue;
    g_queue.clear();
    return b;
}

class LogWriter : public QThread
{
public:
    LogWriter() : stop(false), opened(false), flushOK(false), request(0), done(0) {}
    // 以下状态均用 g_queueLock 保护。只要写线程还在运行，主线程就不碰文件。
    bool stop, opened, flushOK;
    uint request, done;
protected:
    void run()
    {
        bool first = true;
        for (;;) {
            QByteArray batch;
            uint ticket;
            bool last, explicitFlush;
            {
                QMutexLocker l(&g_queueLock);
                while (!first && !stop && done == request) {
                    if (g_queue.isEmpty()) {
                        if (!g_logBuf.isEmpty() && g_logRetryOpen.isValid()) {
                            // Retry the bounded pending tail even if no further lines arrive.
                            const qint64 retry = kLogRetryOpenIntervalMs - g_logRetryOpen.elapsed();
                            if (retry <= 0) break;
                            g_ready.wait(&g_queueLock, (unsigned long)retry);
                        } else g_ready.wait(&g_queueLock);
                        continue;
                    }
                    const qint64 left = kLogFlushIntervalMs - g_firstQueued.elapsed();
                    if (g_queue.size() >= kLogBufFlushBytes || left <= 0) break;
                    g_ready.wait(&g_queueLock, (unsigned long)left);
                }
                last = stop;
                ticket = request;
                explicitFlush = ticket != done;
                batch = g_queue;
                g_queue.clear();
            }
            PcamResources::Active logWrite(PcamResources::Log);
            const bool ok = writeBatch(batch, first || explicitFlush || last);
            first = false;
            if (last) closeFile();
            {
                QMutexLocker l(&g_queueLock);
                opened = g_logFile && g_logFile->isOpen();
                if (explicitFlush || last) { flushOK = ok; done = ticket; g_ack.wakeAll(); }
            }
            if (last) break;
        }
    }
};

static LogWriter *g_writer = 0;

// 同步请求以序号确认，等待期间释放队列锁。超时后迟到的旧确认不能冒充新请求。
static bool confirmWrite(bool openOnly)
{
    if (!g_writer) return writeBatch(takeQueue(), true);
    if (QThread::currentThread() == g_writer) return false;
    QMutexLocker l(&g_queueLock);
    if (g_writer->stop) return false;
    if (openOnly && g_writer->opened) return true;
    const uint want = ++g_writer->request;
    g_ready.wakeOne();
    GosClock timer;
    timer.start();
    while (g_writer->done != want) {
        const qint64 left = kWaitMs - timer.elapsed();
        if (left <= 0) return false;
        g_ack.wait(&g_queueLock, (unsigned long)left);
    }
    return g_writer->flushOK;
}

static bool startWriter()
{
    try {
        g_writer = new LogWriter();
        if (g_writer) g_writer->start(QThread::LowPriority);
    } catch (...) {}
    if (g_writer && g_writer->isRunning()) return true;
    delete g_writer;
    g_writer = 0;
    return false;
}

// 返回 false 表示尚未停稳，不删除活线程。正常关闭也要汇报最后一批写入的结果。
static bool stopWriter(bool &saved, unsigned long waitMs = kWaitMs)
{
    if (!g_writer) {
        saved = g_logFile ? writeBatch(takeQueue(), false) : g_logBuf.isEmpty();
        closeFile();
        return true;
    }
    {
        QMutexLocker l(&g_queueLock);
        g_writer->stop = true;
        g_ready.wakeOne();
    }
    if (!g_writer->wait(waitMs)) { saved = false; return false; }
    saved = g_writer->flushOK;
    delete g_writer;
    g_writer = 0;
    return true;
}

void glogInit(const QString &path)
{
    QMutexLocker control(&g_controlLock);
    if (g_async) return;   // 仅用于 main 的两次启动初始化
    if (g_logFile) writeBatch(takeQueue(), false);
    closeFile();
    if (g_logPath != path) {
        g_logBuf.clear();
        g_logRetryOpen = g_logRetryRotate = GosClock();
    }
    g_logPath = path;
    if (glogEnabled()) writeBatch(takeQueue(), true);
}

void glogAsync()
{
    QMutexLocker control(&g_controlLock);
    if (g_async) return;
    g_async = true;
    closeFile();  // 各线程独立创建和销毁 QFile，不能跨线程复用启动期句柄。
    if (glogEnabled() && !startWriter()) g_logEnabled.fetchAndStoreRelease(0);
}

bool glogSetEnabled(bool on)
{
    QMutexLocker control(&g_controlLock);
    if (!on) {
        g_logEnabled.fetchAndStoreRelease(0);
        bool saved;
        return stopWriter(saved) && saved;
    }
    if (g_logPath.isEmpty()) { g_logEnabled.fetchAndStoreRelease(1); return true; }
    // 关闭超时后需先确认旧线程已经停稳，避免并发占用同一文件。
    if (g_writer && g_writer->stop) {
        bool saved;
        if (!stopWriter(saved)) return false;
    }
    GosClock openClock;
    openClock.start();
    const bool ok = (!g_async || g_writer || startWriter()) && confirmWrite(true);
    g_logEnabled.fetchAndStoreRelease(ok ? 1 : 0);
    if (!ok && g_writer) {
        // 开启失败也要停止写线程。收尾只用本次开启剩余的等待时间。
        bool saved;
        const qint64 left = kWaitMs - openClock.elapsed();
        stopWriter(saved, left > 0 ? (unsigned long)left : 0UL);
    }
    return ok;
}

bool glogFlush()
{
    QMutexLocker control(&g_controlLock);
    if (!glogEnabled()) {
        // 关闭曾超时：只回收已结束的线程，不能在写入途中导出或误报尾段已保存。
        bool saved;
        if (g_writer && !stopWriter(saved, 0)) return false;
        QMutexLocker l(&g_queueLock);
        return g_queue.isEmpty() && g_logBuf.isEmpty();
    }
    return confirmWrite(false);
}

bool glogShutdown()
{
    QMutexLocker control(&g_controlLock);
    g_logEnabled.fetchAndStoreRelease(0);
    bool saved;
    return stopWriter(saved);
}
