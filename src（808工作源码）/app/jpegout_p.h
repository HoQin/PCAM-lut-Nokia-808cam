#ifndef PCAM_JPEGOUT_P_H
#define PCAM_JPEGOUT_P_H
#include <QtCore/QTemporaryFile>
// Private to the 808 develop worker. Fallback uses 256 KiB chunks.
static bool lutJobStale(int jobId)
{
    if (jobId <= 0) return false;
    return g_jobAbort.fetchAndAddOrdered(0) != 0 || !lutGateAllows(jobId);
}

// 冲图定稿按需读取，不额外缓存整张压缩图。包装 QIODevice 防止插件绕过取消检查。
// 与写盘相同，撤销只影响当前任务，读侧退出并关闭文件后 UI 仍须确认 worker 空闲。
#include <stdlib.h>
class DevJpegSource : public QIODevice
{
public:
    DevJpegSource(const QString &path, int jobId)
        : m_file(path), m_job(jobId), m_length(0), m_cursor(0), m_first(0),
          m_used(0), m_window(0), m_failed(false), m_aborted(false) {}
    ~DevJpegSource() { ::free(m_window); }
    bool start()
    {
        if (cancelled() || m_file.isOpen()) return false;
        // Avoid stacking QFile's own buffer on this one. Under heap pressure,
        // fall back to the original buffered QFile path without a second image.
        if (!m_window) m_window = static_cast<char *>(::malloc(65536));
        QIODevice::OpenMode mode = QIODevice::ReadOnly;
        if (m_window) mode |= QIODevice::Unbuffered;
        if (!m_file.open(mode)) return false;
        m_length = m_file.size();
        return m_length > 0 && QIODevice::open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }
    bool pickedJpeg()
    {
        // Reuse the first block for format detection, header parsing and decoding.
        char soi[2];
        if (readData(soi, 2) == 2 && uchar(soi[0]) == 0xff && uchar(soi[1]) == 0xd8)
            return seek(0);
        m_file.close();
        return false;
    }
    qint64 size() const { return m_length; }
    bool seek(qint64 pos)
    {
        if (cancelled() || m_failed || pos < 0 || pos > m_length) return false;
        if (!QIODevice::seek(pos)) { m_failed = true; return false; }
        // The file descriptor stays at the end of the most recent read.
        // A miss repositions it lazily, so header rewinds cost no file seek.
        m_cursor = pos;
        return true;
    }
    bool cancelled(bool stop=false)
    {
        if (!m_aborted && (stop || lutJobStale(m_job))) {
            m_aborted = true;
            m_file.close();
        }
        return m_aborted;
    }
    bool failed() const { return m_failed; }
protected:
    qint64 readData(char *data, qint64 length)
    {
        if (cancelled() || m_failed) return -1; // also on a cache hit
        const qint64 wanted = qMin(length, m_length - m_cursor);
        if (wanted <= 0) return 0;
        if (!m_window) {
            if (fetch(data, wanted) != wanted) return -1;
            m_cursor += wanted;
            return wanted;
        }
        qint64 done = 0;
        while (done < wanted) {
            if (m_cursor < m_first || m_cursor - m_first >= m_used) {
                m_first = m_cursor;
                m_used = 0;
                const qint64 next = qMin<qint64>(65536, m_length - m_first);
                if (fetch(m_window, next) != next) return -1;
                m_used = int(next);
            }
            const int offset = int(m_cursor - m_first);
            const int n = int(qMin<qint64>(wanted - done, m_used - offset));
            memcpy(data + done, m_window + offset, n);
            m_cursor += n;
            done += n;
        }
        return done;
    }
    qint64 writeData(const char *, qint64) { return -1; }
private:
    qint64 fetch(char *data, qint64 wanted)
    {
        if (m_file.pos() != m_cursor && !m_file.seek(m_cursor)) { m_failed = true; return -1; }
        qint64 done = 0;
        while (done < wanted) {
            const qint64 n = m_file.read(data + done, qMin<qint64>(65536, wanted - done));
            if (cancelled()) return -1;
            if (n <= 0 || m_file.error() != QFile::NoError) { m_failed = true; return -1; }
            done += n;
        }
        return done;
    }
    QFile m_file;
    int m_job;
    qint64 m_length, m_cursor, m_first;
    int m_used;
    char *m_window;
    bool m_failed, m_aborted;
};

// The NR0 backup is optional even after the main encoder falls back.
// All three paths observe the same per-job cancel and per-backup withdrawal.
static bool jpegWriteCancelled(int job, QAtomicInt *skip)
{
    return (skip && skip->fetchAndAddOrdered(0)) || lutJobStale(job);
}

class AbortableJpegBuffer : public QBuffer
{
public:
    AbortableJpegBuffer(QByteArray *ba, int jobId, QAtomicInt *skip = 0) : QBuffer(ba), m_jobId(jobId), m_skip(skip) {}
protected:
    qint64 writeData(const char *data, qint64 len)
    {
        if (jpegWriteCancelled(m_jobId,m_skip)) { try { GLOG(QString("JPEG buffer abort job=%1 abortFlag=%2 gateAllows=%3").arg(m_jobId).arg(g_jobAbort.fetchAndAddOrdered(0) != 0 ? 1 : 0).arg(lutGateAllows(m_jobId) ? 1 : 0)); } catch (...) {} return -1; }
        return QBuffer::writeData(data, len);
    }
private:
    int m_jobId;
    QAtomicInt *m_skip;
};

static bool flushAndSyncFile(QFile &f)
{
    if (!f.flush()) return false;
#ifdef Q_OS_SYMBIAN
    // 根因修复：Symbian QFile 是 RFile 后端，handle() 返回 -1；::fsync(-1) 必失败。QFile::flush() 已调用 RFile::Flush() 落盘刷新，
    // 后续用 f.error() 与调用方文件大小校验，不再使用无效的 POSIX fsync。
#endif
    return f.error() == QFile::NoError;
}

// 审计修复：对已存在的临时文件补 flush/fsync/error（用于 worker 复制出的 .nr0）。
static bool flushAndSyncExistingFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadWrite)) return false;
    bool ok = f.flush();
#ifdef Q_OS_SYMBIAN
    // 根因同上：QFile::flush() 已是 Symbian RFile::Flush()，不调用无效 ::fsync(handle()==-1)
#endif
    if (ok && f.error() != QFile::NoError) ok = false;
    f.close();
    if (ok && f.error() != QFile::NoError) ok = false;
    return ok;
}

// 只复制本任务的临时文件；取消或已决定离开时无需把整份可选的 NR0 写完。
static bool copyDevBackup(const QString &src, const QString &tmp0, int jobId, QAtomicInt &skip)
{
    QFile in(src);
    PcamJpegFile out(tmp0);
    if (lutJobStale(jobId) || skip.fetchAndAddOrdered(0) || !in.open(QIODevice::ReadOnly)) return false;
    const qint64 expected = in.size();
    qint64 left = expected;
    if (left <= 0 || out.exists()) return false;
    QByteArray buf;
    try { buf.resize(65536); } catch (...) { return false; }
    if (buf.size() != 65536 || !out.openForBlocks(QIODevice::WriteOnly)) return false;
    while (left > 0 && !lutJobStale(jobId) && !skip.fetchAndAddOrdered(0)) {
        const qint64 n = qMin<qint64>(left, buf.size());
        if (in.read(buf.data(), n) != n || in.error() != QFile::NoError) break;
        if (lutJobStale(jobId) || skip.fetchAndAddOrdered(0)) break;
        if (out.write(buf.constData(), n) != n || out.error() != QFile::NoError) break;
        left -= n;
    }
    bool ok = !left && !lutJobStale(jobId) && !skip.fetchAndAddOrdered(0) && flushAndSyncFile(out);
    out.close();
    if (!ok || out.error() != QFile::NoError || QFileInfo(tmp0).size()!=expected || lutJobStale(jobId) || skip.fetchAndAddOrdered(0)) {
        QFile::remove(tmp0);
        return false;
    }
    return true;
}

static bool writeFileChunks(QFile &f, const QByteArray &data, int jobId, QAtomicInt *skip = 0)
{
    const int chunk = 256 * 1024;
    for (int off = 0; off < data.size(); off += chunk) {
        if (jpegWriteCancelled(jobId,skip)) return false;
        const int n = qMin(chunk, data.size() - off);
        if (f.write(data.constData() + off, n) != n) return false;
    }
    return !jpegWriteCancelled(jobId,skip);
}

// Last-resort streaming when the normal banks and the Qt memory buffer
// are unavailable. Qt 4 JPEG only checks write() for -1. Reject short writes
// explicitly, and flush/verify the original writer before it is closed.
class DevDirectJpegSink : public QIODevice
{
public:
    DevDirectJpegSink(QFile &file, int job, QAtomicInt *skip)
        : m_file(file), m_job(job), m_skip(skip), m_bytes(0), m_head(0), m_tail(0), m_failed(false) {}
    bool isSequential() const { return true; }
    qint64 byteCount() const { return m_bytes; }
    bool complete() const {
        return !m_failed && m_bytes>=4 && m_head==0xffd8 && m_tail==0xffd9
            && !jpegWriteCancelled(m_job,m_skip);
    }
protected:
    qint64 readData(char *,qint64) { return -1; }
    qint64 writeData(const char *p, qint64 n) {
        if (n<=0) return n;
        if (m_failed || jpegWriteCancelled(m_job,m_skip) ||
            m_file.write(p,n)!=n || m_file.error()!=QFile::NoError) {
            m_failed=true;
            return -1;
        }
        for (int i=0; i<n && i+m_bytes<2; ++i) m_head=(m_head<<8)|uchar(p[i]);
        m_tail=((n>=2 ? uchar(p[n-2]) : m_tail & 255)<<8) | uchar(p[n-1]);
        m_bytes+=n;
        return n;
    }
private:
    QFile &m_file;
    int m_job;
    QAtomicInt *m_skip;
    qint64 m_bytes;
    int m_head, m_tail;
    bool m_failed;
};

// The encoder writes sensor-order pixels. All paths must carry the
// requested orientation and keep an existing APP1 (including LUT notes).
static bool applyOutputExif(QByteArray &jpeg, const QByteArray &seg, int orientation)
{
    if (!seg.isEmpty()) {
        const int n=seg.size();
        if (n<12 || n>65537 || ((uchar)seg.at(2)*256+(uchar)seg.at(3))+2!=n ||
            !jpegApplyExifSegment(jpeg,seg)) return false;
    } else if (orientation>=2 && orientation<=8) {
        if (!jpegSetExifOrientation(jpeg,orientation)) return false;
    } else return true;
    return jpegExifOrientation(jpeg)==orientation;
}

// Reuse the caller's segment after validation. Keep the probe out of
// the encoder's lifetime, especially on low-memory fallback.
static bool outputExifSegment(QByteArray &out, const QByteArray &seg, int orientation)
{
    QByteArray tiny("\xff\xd8\xff\xd9",4);
    if (!applyOutputExif(tiny,seg,orientation)) return false;
    out=seg.isEmpty() ? tiny.mid(2,tiny.size()-4) : seg;
    return out.size()==tiny.size()-4;
}

static bool saveJpegDirectFallback(QImage &img, const QString &path, int quality, const QByteArray &exifSeg, int exifO, int jobId, QAtomicInt *skip = 0)
{
    if (jpegWriteCancelled(jobId,skip)) return false;
    QByteArray seg;
    if (!outputExifSegment(seg,exifSeg,exifO)) return false;
    {
        QFile sf(path);
        DevDirectJpegSink sink(sf,jobId,skip);
        if (!sink.open(QIODevice::WriteOnly | QIODevice::Unbuffered)
            || !sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
        const bool ok = img.save(&sink,"JPG",quality) && sink.complete() && flushAndSyncFile(sf);
        sf.close();
        if (!ok || sf.error()!=QFile::NoError || !sink.complete() || QFileInfo(path).size()!=sink.byteCount()) {
            removeFileChecked(path,"JPEG fallback incomplete");
            return false;
        }
    }
    if (seg.isEmpty()) return true;
    const QString tmp = path + ".exif";
    removeFileChecked(tmp, "JPEG fallback stale exif temp");
    QFile src(path);
    PcamJpegFile dst(tmp);
    if (!src.open(QIODevice::ReadOnly) || src.size() < 2 || !dst.openForBlocks(QIODevice::WriteOnly | QIODevice::Truncate)) {
        src.close(); dst.close(); removeFileChecked(tmp, "JPEG fallback exif open fail");
        removeFileChecked(path,"JPEG fallback EXIF unavailable");
        return false;
    }
    const char soi[2] = { (char)0xFF, (char)0xD8 };
    bool ok = (dst.write(soi, 2) == 2) && (dst.write(seg) == seg.size());
    if (ok && src.seek(2)) {
        const int chunk = 256 * 1024;
        while (!src.atEnd()) {
            if (jpegWriteCancelled(jobId,skip)) { ok = false; break; }
            const QByteArray b = src.read(chunk);
            if (b.isEmpty()) break;
            if (dst.write(b) != b.size()) { ok = false; break; }
        }
    } else ok = false;
    const qint64 wantSize = src.size() + seg.size();
    src.close();
    if (ok) ok = !jpegWriteCancelled(jobId,skip) && flushAndSyncFile(dst) && !jpegWriteCancelled(jobId,skip);
    dst.close();
    if (ok && dst.error() != QFile::NoError) ok = false;
    if (ok) ok = (QFileInfo(tmp).size() == wantSize);
    if (!ok || !safeReplaceFile(tmp, path)) {
        removeFileChecked(tmp, "JPEG fallback exif temp cleanup");
        removeFileChecked(path,"JPEG fallback EXIF incomplete");
        return false;
    }
    GLOG(QString("JPEG fallback EXIF stream injected bytes=%1 orientation=%2").arg(seg.size()).arg(exifO));
    return true;
}

// r101/r103：成片带原片完整 EXIF（拍摄时间/曝光/ISO/机型/方向/缩略图等）。
// U13/U19/U22：可中止的编码/分块写 + flush/fsync/size 校验后再交给提交闸门；
// OOM 降级仍保留方向与 EXIF（流式注入，显式记录任何降级）。
static bool saveJpegBuffered(QImage &img, const QString &path, int quality, const QByteArray &exifSeg, int exifO, int jobId = 0, QAtomicInt *phase = 0, QAtomicInt *skip = 0)
{
    try {
        if (jpegWriteCancelled(jobId,skip)) { GLOG(QString("JPEG buffer pre-check stale job=%1 abortFlag=%2 gateAllows=%3").arg(jobId).arg(g_jobAbort.fetchAndAddOrdered(0) != 0 ? 1 : 0).arg(lutGateAllows(jobId) ? 1 : 0)); return false; }
        QByteArray out;
        AbortableJpegBuffer buf(&out, jobId, skip);
        if (!buf.open(QIODevice::WriteOnly)) return false;
        const qint64 encStart = glogEnabled() ? QDateTime::currentMSecsSinceEpoch() : 0;
        const bool enc = img.save(&buf, "JPG", quality);
        buf.close();
        const qint64 encEnd = encStart ? QDateTime::currentMSecsSinceEpoch() : 0;
        if (jpegWriteCancelled(jobId,skip)) {
            GLOG(QString("JPEG buffer aborted job=%1 enc=%2 out=%3 abortFlag=%4 gateAllows=%5").arg(jobId).arg(enc ? 1 : 0).arg(out.size()).arg(g_jobAbort.fetchAndAddOrdered(0) != 0 ? 1 : 0).arg(lutGateAllows(jobId) ? 1 : 0));
            return false;
        }
        if (!enc || out.size() < 4 || uchar(out.at(0))!=255 || uchar(out.at(1))!=216
            || uchar(out.at(out.size()-2))!=255 || uchar(out.at(out.size()-1))!=217) {
            // 审计修复（真机日志 12-23 20:08：4.9s 后 JOB FINAL img.save ok=0 且无OOM日志）：QBuffer 编码失败不能静默丢保存，降级到直接写盘流式编码
            GLOG(QString("JPEG buffer encode FAILED job=%1 enc=%2 out=%3 -> direct streaming fallback").arg(jobId).arg(enc ? 1 : 0).arg(out.size()));
            out.clear();   // 直接编码兜底前先释放之前失败的 JPEG 大缓冲
            removeFileChecked(path, "JPEG buffer encode failed pre-clean");
            return saveJpegDirectFallback(img, path, quality, exifSeg, exifO, jobId, skip);
        }
        if (!applyOutputExif(out,exifSeg,exifO)) return false;
        if (jpegWriteCancelled(jobId,skip)) return false;
        // Only a final camera job may publish this short window. The compressed buffer
        // is now fully allocated and accounted for by the heap. Every exit clears the flag.
        struct DevWriteScope {
            QAtomicInt *slot;
            DevWriteScope(QAtomicInt *p, int id) : slot(p) { if (slot) slot->fetchAndStoreRelease(id); }
            ~DevWriteScope() { if (slot) slot->fetchAndStoreRelease(0); }
        } writeScope(phase, jobId);
        const qint64 writeStart = encStart ? QDateTime::currentMSecsSinceEpoch() : 0;
        PcamJpegFile f(path);
        if (!f.openForBlocks(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
        bool w = writeFileChunks(f, out, jobId, skip);
        const bool wChunks = w;
        if (w) w = flushAndSyncFile(f);
        const QFile::FileError err = f.error();
        f.close();
        if (!w || jpegWriteCancelled(jobId,skip) || err != QFile::NoError || f.error() != QFile::NoError || QFileInfo(path).size() != out.size()) {
            if (!wChunks && err==QFile::NoError && f.error()==QFile::NoError && jpegWriteCancelled(jobId,skip)) {
                GLOG(QString("JPEG write cancelled stale id=%1 path=%2").arg(jobId).arg(path));
            } else GLOG(QString("JPEG write verify FAILED path=%1 err=%2 size=%3/%4 chunks=%5 flush=%6 stale=%7").arg(path).arg((int)err).arg(QFileInfo(path).size()).arg(out.size()).arg(wChunks ? 1 : 0).arg(w ? 1 : 0).arg(jpegWriteCancelled(jobId,skip) ? 1 : 0));
            removeFileChecked(path, "JPEG write verify failed");
            return false;
        }
        if (encStart) GLOG(QString("JPEG stage id=%1 encode=%2ms meta=%3ms writeVerify=%4ms bytes=%5")
            .arg(jobId).arg(encEnd - encStart).arg(writeStart - encEnd).arg(QDateTime::currentMSecsSinceEpoch() - writeStart).arg(out.size()));
        return true;
    } catch (const std::bad_alloc &) {
        try { GLOG("JPEG+EXIF buffer save OOM -> streaming fallback with EXIF/orientation preserved"); } catch (...) {}
    } catch (...) {
        try { GLOG("JPEG+EXIF buffer save exception -> streaming fallback with EXIF/orientation preserved"); } catch (...) {}
    }
    removeFileChecked(path, "JPEG fallback pre-clean");   // 清掉可能写了一半的临时文件，再退回直接保存
    return saveJpegDirectFallback(img, path, quality, exifSeg, exifO, jobId, skip);
}


// Private 808 JPEG output. The encoder thread is the sole owner of these handles.
// Native requests borrow the descriptor and pixel bytes until WaitForRequest returns.
#if defined(Q_OS_SYMBIAN)
#include <f32file.h>
#endif
class PcamBlockFile
{
public:
    PcamBlockFile() : m_pending(false), m_open(false), m_bad(false), m_pos(0)
#if !defined(Q_OS_SYMBIAN) && !defined(PCAM_TEST_RFILE)
        , m_file(QString())
#endif
    {}
    ~PcamBlockFile() { closeFile(); }
    bool start(const QString &path) {
#if defined(Q_OS_SYMBIAN) || defined(PCAM_TEST_RFILE)
        if (path.length()>KMaxFileName || path.length()<4 || path.at(1)!=':') return false;
        QString native=path; native.replace('/','\\');
        const TPtrC name(reinterpret_cast<const TUint16 *>(native.utf16()),native.length());
        if (m_fs.Connect()!=KErrNone) return false;
        if (m_file.Create(m_fs,name,EFileWrite|EFileShareExclusive|EFileWriteBuffered)!=KErrNone) {
            m_fs.Close(); return false;
        }
#else
        m_file.setFileName(path);
        if (m_file.exists() || !m_file.openForBlocks(QIODevice::WriteOnly)) return false;
#endif
        m_open=true;
        return true;
    }
    bool drain() {
#if defined(Q_OS_SYMBIAN) || defined(PCAM_TEST_RFILE)
        if (m_pending) {
            User::WaitForRequest(m_request);
            m_pending=false;
            if (m_request.Int()!=KErrNone) m_bad=true;
        }
#endif
        return !m_bad;
    }
    bool busy() const {
#if defined(Q_OS_SYMBIAN) || defined(PCAM_TEST_BURST)
        // Poll only for coalescing. drain() must still consume every request.
        return m_pending && m_request.Int()==KRequestPending;
#else
        return false;
#endif
    }
    bool post(const char *p, int n) {
        if (!m_open || m_pending || m_bad || n<=0 || m_pos>0x7fffffff-n) return false;
#if defined(Q_OS_SYMBIAN) || defined(PCAM_TEST_RFILE)
        m_block.Set(reinterpret_cast<const TUint8 *>(p),n);
        m_file.Write(m_pos,m_block,m_request);
        m_pending=true;
#else
        if (m_file.write(p,n)!=n || m_file.error()!=QFile::NoError) { m_bad=true; return false; }
#endif
        m_pos+=n;
        return true;
    }
    bool verify(int expected) {
        if (!m_open || !drain() || expected!=m_pos) return false;
#if defined(Q_OS_SYMBIAN) || defined(PCAM_TEST_RFILE)
        TInt size=0;
        if (m_file.Flush()!=KErrNone || m_file.Size(size)!=KErrNone || size!=expected) return false;
#else
        if (!flushAndSyncFile(m_file) || m_file.size()!=expected) return false;
#endif
        closeFile();
        return !m_bad;
    }
    void closeFile() {
        if (!m_open) return;
        drain();
#if defined(Q_OS_SYMBIAN) || defined(PCAM_TEST_RFILE)
        m_file.Close();
        m_fs.Close();
#else
        m_file.close();
        if (m_file.error()!=QFile::NoError) m_bad=true;
#endif
        m_open=false;
    }
private:
    Q_DISABLE_COPY(PcamBlockFile)
    bool m_pending, m_open, m_bad;
    int m_pos;
#if defined(Q_OS_SYMBIAN) || defined(PCAM_TEST_RFILE)
    RFs m_fs;
    RFile m_file;
    TPtrC8 m_block;
    TRequestStatus m_request;
#else
    PcamJpegFile m_file;
#endif
};

// A sequential device for Qt's RGB -> JPEG encoder. Only completed temporary
// files reach lutGateCommit. Only one request in flight, even during a stall.
class PcamJpegStream : public QIODevice
{
    enum { Bank=128*1024 };
public:
    PcamJpegStream(int job, QAtomicInt *skip) : m_job(job), m_skip(skip), m_data(0),
        m_slot(0), m_fill(0), m_size(0), m_tail(0), m_first(true), m_unsupported(false), m_failed(false) {}
    ~PcamJpegStream() { m_file.closeFile(); }
    bool isSequential() const { return true; }
    bool start(const QString &path, const QByteArray &seg, int orientation, bool burst=false) {
        if (!outputExifSegment(m_exif,seg,orientation)) return false;
        // Post at 128 KiB boundaries while the disk keeps up. During a
        // stall the other bank can absorb up to 4 MiB without blocking
        // the encoder. Keep the small pair if the extra memory is scarce.
        m_limit=Bank;
        if (burst) {
            try {
                m_banks.resize(8*1024*1024);
                if (m_banks.size()==8*1024*1024) m_limit=4*1024*1024;
            } catch (...) {}
        }
        if (m_limit==Bank) m_banks.resize(Bank*2);
        if (m_banks.size()!=m_limit*2) return false;
        m_data=m_banks.data();
        m_fill=m_size=m_exif.size();
        if (stale() || !QIODevice::open(QIODevice::WriteOnly|QIODevice::Unbuffered)) return false;
        return m_file.start(path);
    }
    bool stale() const {
        return jpegWriteCancelled(m_job,m_skip);
    }
    bool unsupported() const { return m_unsupported; }
    bool failed() const { return m_failed; }
    int byteCount() const { return m_size; }
    bool finish() {
        bool ok=!m_failed && !stale() && m_tail==0xffd9 && m_size>=m_exif.size()+4;
        if (ok && m_fill) ok=flushBank();
        if (ok) ok=m_file.drain() && !stale() && m_file.verify(m_size) && !stale();
        m_file.closeFile();
        return ok;
    }
    void abandon() { m_file.closeFile(); }
protected:
    qint64 readData(char *,qint64) {return -1;}
    qint64 writeData(const char *p, qint64 size) {
        if (size<=0) return size;
        if (m_failed || stale() || size>0x7fffffff-m_size) { m_failed=true;return -1; }
        const int n=(int)size;
        m_tail=((n>=2 ? (uchar)p[n-2] : m_tail & 255)<<8) | (uchar)p[n-1];
        int used=0;
        while (used<n) {
            const int take=qMin(n-used,int(Bank)-(m_fill%Bank));
            memcpy(m_data+m_slot+m_fill,p+used,take);
            m_fill+=take;used+=take;m_size+=take;
            // Qt's JPEG plugin tests for -1 only. Never acknowledge a partial write.
            if ((m_fill==m_limit || (m_fill%Bank==0 && !m_file.busy())) && !flushBank()) {m_failed=true;return -1;}
        }
        return size;
    }
private:
    bool standardHeader(const uchar *j, int n) const {
        // Do not double-inject APP1 if another JPEG plugin provided its own.
        if (n<4 || j[0]!=255 || j[1]!=216) return false;
        for (int i=2;i+3<n;) {
            if (j[i]!=255) return false;
            if (j[i+1]==218) return true;
            if (j[i+1]==225) return false;
            const int len=(j[i+2]<<8)+j[i+3];
            if (len<2 || len>n-i-2) return false;
            i+=2+len;
        }
        return false;
    }
    bool flushBank() {
        char *p=m_data+m_slot;
        if (m_first) {
            const int extra=m_exif.size();
            if (!standardHeader(reinterpret_cast<const uchar*>(p+extra),m_fill-extra)) {
                m_unsupported=true; return false;
            }
            if (extra) {
                p[0]=char(0xff); p[1]=char(0xd8);
                memcpy(p+2,m_exif.constData(),extra);
            }
            m_first=false;
        }
        if (!m_file.drain() || stale() || !m_file.post(p,m_fill)) return false;
        m_slot=m_limit-m_slot; m_fill=0;
        return true;
    }
    int m_job;
    QAtomicInt *m_skip;
    QByteArray m_banks, m_exif;
    char *m_data;
    int m_limit,m_slot,m_fill,m_size,m_tail;
    bool m_first,m_unsupported,m_failed;
    PcamBlockFile m_file; // destroy before the borrowed data
};

#include "jpegstripe_p.h"
static QAtomicInt g_stripeDisabled(0);
static bool stripeCancelled(QIODevice *sink)
{
    return static_cast<PcamJpegStream*>(sink)->stale();
}

// A failed self-check writes nothing. Once output starts, only the transaction
// owner may discard a partial file and retry. Never append another SOI to it.
static bool encodeDevStream(const QImage &img,int quality,PcamJpegStream &stream,bool &stripe)
{
    if (!g_stripeDisabled.fetchAndAddOrdered(0) && PcamStripeEncoder::preferred(img,quality)) {
        PcamStripeEncoder *encoder=0;
        bool ok=false;
        try {
            encoder=new PcamStripeEncoder;
            if (encoder) ok=encoder->encode(img,quality,stream,stripeCancelled);
        } catch (...) {}
        stripe=encoder && encoder->began();
        delete encoder;
        if (stripe || stream.stale() || stream.failed()) return ok;
        g_stripeDisabled.fetchAndStoreRelease(1);
        GLOG("JPEG stripe self-check or allocation failed; use Qt for this session");
    }
    return !stream.stale() && img.save(&stream,"JPG",quality);
}

// 1 complete, 0 use compatible buffered encoder, -1 revoked or storage error.
static int streamDevJpeg(QImage &img,const QString &path,int quality,const QByteArray &exif,
                         int orientation,int job,QAtomicInt *phase,QAtomicInt *skip,bool &owned,bool editedQ100=false,bool burst=false)
{
    PcamJpegStream stream(job,skip);
    if (!stream.start(path,exif,orientation,burst)) return (stream.stale() || QFile::exists(path)) ? -1 : 0;
    owned=true;
    const qint64 start=glogEnabled() ? QDateTime::currentMSecsSinceEpoch() : 0;
    bool stripe=false;
    // Restore Qt's original scan encoder on the affected capture path.
    // Keep the cancellable streaming sink, EXIF and atomic commit unchanged.
    const bool encoded=editedQ100 ? (!stream.stale() && img.save(&stream,"JPG",quality))
                                  : encodeDevStream(img,quality,stream,stripe);
    const qint64 tail=start ? QDateTime::currentMSecsSinceEpoch() : 0;
    bool ok=false;
    if (encoded && !stream.stale()) {
        struct Tail {
            QAtomicInt *p;
            Tail(QAtomicInt *s,int id) : p(s) {if (p) p->fetchAndStoreRelease(id);}
            ~Tail() {if (p) p->fetchAndStoreRelease(0);}
        } guard(phase,job);
        ok=stream.finish();
    }
    stream.abandon();
    if (ok && !stream.stale() && QFileInfo(path).size()==stream.byteCount()) {
        if (start) GLOG(QString("JPEG stage id=%1 pipe=1 encodeOverlap=%2ms tailVerify=%3ms bytes=%4 stripe=%5")
            .arg(job).arg(tail-start).arg(QDateTime::currentMSecsSinceEpoch()-tail).arg(stream.byteCount()).arg(stripe?1:0));
        return 1;
    }
    const bool stale=stream.stale();
    const bool fallback=!stale && (stream.unsupported() || (!encoded && !stream.failed()));
    GLOG(QString("JPEG pipe incomplete id=%1 stale=%2 failed=%3 retry=%4").arg(job).arg(stale?1:0).arg(stream.failed()?1:0).arg(fallback?1:0));
    if (!removeFileChecked(path,"JPEG pipe incomplete")) return -1;
    return fallback ? 0 : -1;
}

static bool saveJpegWithExif(QImage &img, const QString &path, int quality, const QByteArray &exifSeg,
                             int exifO, int jobId = 0, QAtomicInt *phase = 0, QAtomicInt *optional = 0, bool editedQ100=false,bool burst=false,bool exclusive=false)
{
    if (lutJobStale(jobId) || (optional && optional->fetchAndAddOrdered(0))) return false;
    bool owned=false;
    try {
        const int rc=streamDevJpeg(img,path,quality,exifSeg,exifO,jobId,phase,optional,owned,editedQ100,burst);
        if (rc!=0) return rc>0;
    } catch (...) {
        // Scope destruction drained and closed our temporary file before this cleanup.
        if (owned ? !removeFileChecked(path,"JPEG pipe exception") : QFile::exists(path)) return false;
    }
    if (lutJobStale(jobId) || (optional && optional->fetchAndAddOrdered(0))) return false;
    GLOG(QString("JPEG pipe unavailable id=%1 -> buffered compatibility path").arg(jobId));
    if (exclusive) {
        // The buffered and direct fallbacks can truncate their own work file.
        // Never pass the visible stage name or a possibly occupied temp to them.
        QString name;
        {
            // Qt 4 keeps the native handle until the temporary is destroyed.
            QTemporaryFile scratch(path+".XXXXXX");
            if (!scratch.open()) return false;
            name=scratch.fileName();
            scratch.setAutoRemove(false);
        }
        if (saveJpegBuffered(img,name,quality,exifSeg,exifO,jobId,phase,optional) &&
            !lutJobStale(jobId) && safeReplaceFile(name,path,false,true)) return true;
        removeFileChecked(name,"JPEG private fallback");
        return false;
    }
    return saveJpegBuffered(img,path,quality,exifSeg,exifO,jobId,phase,optional);
}
#endif
