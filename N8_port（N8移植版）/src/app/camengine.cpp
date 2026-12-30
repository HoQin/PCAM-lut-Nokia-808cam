// GOS Camera - native ECam engine. Pattern proven by AN1Probe / DN1 Bridge on the 808:
// New2L -> (orientation override, use-case hint) -> Reserve -> PowerOn -> PrepareImageCaptureL -> viewfinder -> CaptureImage.
// PrepareImageCaptureL must come BEFORE the viewfinder is started (after it, the 808 answers KErrNotReady).
#include "camengine.h"
#include "glog.h"
#include "jpegmeta.h"
#include "wd.h"
#include <QTimer>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#ifndef Q_OS_SYMBIAN
#include <QTemporaryFile>
#endif
#include <QThread>
#include <QByteArray>
#include <QObject>
#include <QPointer>
#include "gosclock.h"
#include "camtransitions_p.h"
#include <QMetaObject>
#include <QStringList>
#ifdef Q_OS_SYMBIAN
#include <unistd.h>
#include <f32file.h>
#endif

#include <e32std.h>
#include <e32base.h>
#include <hal.h>
#include <ecam.h>
#include <ecamadvsettings.h>
#include <ecamimageprocessing.h>
#include <ecamroi.h>
#include <ecamusecasehintcustomapi.h>
#include <ecamuiorientationoverridecustomapi.h>
#include <ecamusageorientation.h>
#include <ecam/camerasnapshot.h>
#include <fbs.h>
#include <coemain.h>
#include <w32std.h>

// real pixel size from the JPEG SOF marker (requested vs delivered check)
static QSize jpegDims(const uchar *p, int n)
{
    if (n < 4 || p[0] != 0xFF || p[1] != 0xD8) return QSize();
    int i = 2;
    while (i + 9 < n) {
        if (p[i] != 0xFF) { i++; continue; }
        int m = p[i + 1];
        if (m == 0xFF) { i++; continue; }
        if (m == 0xD8 || (m >= 0xD0 && m <= 0xD7) || m == 0x01) { i += 2; continue; }
        int len = (p[i + 2] << 8) | p[i + 3];
        if ((m >= 0xC0 && m <= 0xCF) && m != 0xC4 && m != 0xC8 && m != 0xCC)
            return QSize((p[i + 7] << 8) | p[i + 8], (p[i + 5] << 8) | p[i + 6]);
        if (m == 0xDA) break;
        i += 2 + len;
    }
    return QSize();
}

// exposure time / ISO / bias from the EXIF block of a JPEG (what the camera really did)
static int exifExposure(const uchar *p, int n, int *expUs, int *iso, int *bias100)
{
    *expUs = 0; *iso = 0; *bias100 = 0;
    if (n < 16 || p[0] != 0xFF || p[1] != 0xD8) return 0;
    int i = 2; const uchar *t = 0; int tl = 0;
    while (i + 10 < n && p[i] == 0xFF) {
        int m = p[i + 1], len = (p[i + 2] << 8) | p[i + 3];
        if (m == 0xE1 && len > 14 && !memcmp(p + i + 4, "Exif\0\0", 6)) { t = p + i + 10; tl = qMin(len - 8, n - i - 10); break; }
        if (m == 0xDA) break;
        i += 2 + len;
    }
    if (!t || tl < 16) return 0;
    const bool le = t[0] == 'I' && t[1] == 'I';
    if (!le && !(t[0]=='M' && t[1]=='M')) return 0;
    int valid = 0; // bit 0 exposure, bit 1 ISO, bit 2 signed bias (including zero)
#define R16(o) (le ? (t[o] | (t[(o) + 1] << 8)) : ((t[o] << 8) | t[(o) + 1]))
#define R32(o) (le ? (uint)(t[o] | (t[(o) + 1] << 8) | (t[(o) + 2] << 16) | ((uint)t[(o) + 3] << 24)) : (uint)(((uint)t[o] << 24) | (t[(o) + 1] << 16) | (t[(o) + 2] << 8) | t[(o) + 3]))
    if (R16(2) != 42) return 0;
    uint ifd = R32(4), sub = 0;
    if (ifd < 8 || ifd > (uint)tl - 2) return 0;   // r67：防无符号回绕
    int cnt = R16(ifd);
    for (int k = 0; k < cnt && ifd + 2 + k * 12 + 12 <= (uint)tl; k++) { uint e = ifd + 2 + k * 12; if (R16(e) == 0x8769 && R16(e+2)==4 && R32(e+4)==1) sub = R32(e + 8); }
    if (sub < 8 || sub > (uint)tl - 2) return 0;   // r67
    cnt = R16(sub);
    for (int k = 0; k < cnt && sub + 2 + k * 12 + 12 <= (uint)tl; k++) {
        uint e = sub + 2 + k * 12; int tag = R16(e); uint v = R32(e + 8);
        const int kind = R16(e + 2);
        if (R32(e + 4) != 1) continue;
        if (tag == 0x8827 && kind == 3 && R16(e + 8) != 0) {
            *iso = R16(e + 8); valid |= 2;
        } else if (v >= 8 && v <= (uint)tl - 8) {
            if (tag == 0x829A && kind == 5) {
                const uint den = R32(v + 4);
                if (!den) continue;
                const double usec = (double)R32(v) * 1000000.0 / den;
                if (usec >= 0.5 && usec <= 2147483647.0) { *expUs = (int)(usec + 0.5); valid |= 1; }
            } else if (tag == 0x9204 && kind == 10) {
                const int den = (int)R32(v + 4);
                if (!den) continue;
                const double x = (double)(int)R32(v) * 100.0 / den;
                if (x >= -2147483647.0 && x <= 2147483647.0) {
                    *bias100 = (int)(x + (x >= 0 ? 0.5 : -0.5)); valid |= 4;
                }
            }
        }
    }
#undef R16
#undef R32
    return valid;
}

// Time only uninterrupted bitmap acquisition. This is not the screen refresh rate.
// The common path tests a counter only; sample the monotonic clock at boundaries.
struct VfRateWindow
{
    GosClock clock;
    int first, next;
    VfRateWindow() : first(0), next(0) {}
    void reset() { first = next = 0; }
    void sample(int total)
    {
        if (!first) {
            first = total;
            next = total + 29;
            clock.start();
            return;
        }
        const int span = total - first;
        const qint64 ms = clock.elapsed();
        GLOG(QString("VF frames=%1 active fps=%2 spanFrames=%3 spanMs=%4")
             .arg(total).arg(ms > 0 ? span * 1000.0 / ms : 0.0, 0, 'f', 1).arg(span).arg(ms));
        next = total + 600;
        first = total;
        clock.start();
    }
};

class CamEnginePriv : public MCameraObserver2
{
public:
    CamEnginePriv(CamEngine *qq) : q(qq), cam(0), snap(0), adv(0), ip(0), roi(0), fmt(CCamera::EFormatExif), uo(0),
        evLogged(0), vfErrLogged(0), vfReturned(0), vfSkipped(0), vfReports(0), vfChecked(0), gateTimer(0), gated(false), gateStarvedMs(0), gateFrames(0), captureCancelled(false), bufferSeen(false), writeSerial(0), writerHasJpeg(false), resumeRetried(false) {}
    CamEngine *q;
    CCamera *cam;
    CCamera::CCameraSnapshot *snap;    // 相机拍摄瞬间小图（ECamSnapshot）；可为空=设备不支持
    CCamera::CCameraAdvancedSettings *adv;
    CCamera::CCameraImageProcessing *ip;
    CCamera::CCameraROI *roi;          // r29：触摸对焦 ROI
    CCamera::TFormat fmt;
    CCamera::CCameraUsageOrientation *uo;
    QString capPath;
    bool captureCancelled;             // 取消拍照后忽略迟到的 ImageBufferReady，防止双回调/状态机污染
    bool bufferSeen;                   // 审计修复：本轮拍照只接受第一个 ImageBufferReady，防同轮双回调双写同 tmp
    GosClock capClock;
    VfRateWindow vfRate;
    int zoomPreset; // stored only until applyAll during the next open
    QTimer *openTimer, *afTimer, *capTimer, *vfTimer, *writeTimer;
    int writeSerial;
    bool writerHasJpeg, resumeRetried;
    QTimer *prepareTimer, *resumeTimer;
    PcamPreparePlan prepare;
    PcamDetachedWrite detached;
    int evLogged, vfErrLogged, vfReturned, vfSkipped, vfReports, vfChecked;
    // A valid skipped preview is also proof of camera progress.
    // Neither error callbacks nor failed copies count as such.
    int vfProgress() const { return q->m_frames + vfSkipped; }
    // v0.7: native 0.5 s timer above the camera's own active objects. It tells the watchdog that the active
    // scheduler is alive and trips the "viewfinder gate" when viewfinder frames keep coming but Qt's own events
    // (timers, posted events, paint) are not dispatched any more - see README_v7 "The hang".
    CPeriodic *gateTimer;
    bool gated;
    unsigned gateStarvedMs, gateFrames;
    static TInt gateTickS(TAny *self) { static_cast<CamEnginePriv *>(self)->gateTick(); return 1; }
    void gateTick();

    void HandleEvent(const TECAMEvent &e);
    void ViewFinderReady(MCameraBuffer &b, TInt err);
    void ImageBufferReady(MCameraBuffer &b, TInt err);
    void VideoBufferReady(MCameraBuffer &b, TInt) {
        MCameraBuffer *volatile supplied = &b;
        MCameraBuffer *const buffer = supplied;
        if (buffer) buffer->Release();
    }

    void orientationOverride();
    void preHint(const QSize &want);
};

// ------------------------------------------------------------------------------------------ observer

// 后台写盘线程：相机缓冲区 JPEG（数 MB）写 E: 盘耗时数百毫秒——放在后台，GUI 动画（转圈/负片渐显）绝不冻结
class CapWriter : public QThread
{
public:
    CapWriter(const QByteArray &data, const QString &path, int rc0, int ms0, CamEngine *engine, int serial)
        : m_data(data), m_path(path), m_rc(rc0), m_ms(ms0), m_serial(serial),
          m_engine(engine), m_cancel(0), m_resultReady(0), m_resultBytes(0)
    {
        // Registered before deleteLater. The writer remains owned by the camera
        // thread. A queued, argument-free completion can recover a lost post.
        if (engine) {
            try { QObject::connect(this, SIGNAL(finished()), engine,
                                   SLOT(onCaptureWriterFinished()), Qt::QueuedConnection); }
            catch (...) {} // The ordinary result post is still available.
        }
    }
    bool matches(int serial, const QString &path) const
    {
        return serial == m_serial && path == m_path;
    }
    bool receipt(int serial, const QString &path, int &bytes, int &rc, int &ms)
    {
        if (!m_resultReady.fetchAndAddAcquire(0) || !matches(serial, path))
            return false;
        bytes = m_resultBytes; rc = m_rc; ms = m_ms;
        return true;
    }
    void requestCancel() { m_cancel.fetchAndStoreRelease(1); }   // U8：超时/作废时协作中止
    static QString rescueName(const QString &path, int number) {
        return path + (number==1 ? QString(".recovered.jpg") : QString(".recovered%1.jpg").arg(number));
    }
#ifndef Q_OS_SYMBIAN
    // Keep QTemporaryFile's exclusive creation and the block policy in PcamJpegFile.
    class CaptureTemp : public QTemporaryFile {
    public:
        explicit CaptureTemp(const QString &name) : QTemporaryFile(name) {}
        bool openForBlocks() {
            if (!QTemporaryFile::open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
            setOpenMode(openMode() | QIODevice::Unbuffered);
            return true;
        }
    };
#endif
protected:
    void run()
    {
        const qint64 t0 = QDateTime::currentMSecsSinceEpoch();
        int bytes = 0, rc = m_rc;
        if (m_rc == KErrNone && !m_data.isEmpty()) {
#if defined(Q_OS_SYMBIAN) || defined(PCAM_TEST_CAPTURE_FILE)
            // No QFile per-block buffering, implicit second flush on close, or
            // copy fallback on a failed rename. Only clean up a file we created.
            qint64 tOpen=t0, tWrite=t0, tFlush=t0, tCheck=t0;
            TInt status=KErrNone;
            bool owned=false, buffered=true;
            int rescued=0;
            try {
                QString dest=m_path;
                dest.replace('/','\\');
                const QString temp=dest+".tmp", backup=dest+".old";
                const TPtrC dst(reinterpret_cast<const TUint16*>(dest.utf16()),dest.length());
                const TPtrC part(reinterpret_cast<const TUint16*>(temp.utf16()),temp.length());
                const TPtrC old(reinterpret_cast<const TUint16*>(backup.utf16()),backup.length());
                struct CaptureHandles {
                    RFs fs;
                    RFile file;
                    const TPtrC &name;
                    bool &ownsPart;
                    CaptureHandles(const TPtrC &n, bool &flag) : name(n), ownsPart(flag) {}
                    ~CaptureHandles() {
                        file.Close();
                        if (ownsPart) fs.Delete(name);
                        fs.Close();
                    }
                } io(part,owned);
                if (m_cancel.fetchAndAddOrdered(0)) status=KErrCancel;
                else if (dest.length()<4 || temp.length()>KMaxFileName || dest.at(1)!=':' || dest.at(2)!='\\')
                    status=KErrBadName;
                else status=io.fs.Connect();
                if (status==KErrNone) {
                    status=io.file.Create(io.fs,part,EFileWrite|EFileShareExclusive|EFileWriteBuffered);
                    if (status==KErrNotSupported || status==KErrArgument) {
                        buffered=false;
                        status=io.file.Create(io.fs,part,EFileWrite|EFileShareExclusive);
                    }
                    owned=status==KErrNone;
                }
                tOpen=QDateTime::currentMSecsSinceEpoch();
                const int block=256*1024;
                int offset=0;
                while (status==KErrNone && offset<m_data.size()) {
                    if (m_cancel.fetchAndAddOrdered(0)) { status=KErrCancel; break; }
                    const int n=qMin(block,m_data.size()-offset);
                    const TPtrC8 data(reinterpret_cast<const TUint8*>(m_data.constData()+offset),n);
                    status=io.file.Write(data); // synchronous, the original buffer is alive throughout
                    if (status==KErrNone) offset+=n;
                }
                tWrite=QDateTime::currentMSecsSinceEpoch();
                // A stop during the last successful Write cannot make that
                // complete file partial again. Verify before deciding to publish.
                if (status==KErrNone) status=io.file.Flush();
                tFlush=QDateTime::currentMSecsSinceEpoch();
                TInt length=0;
                if (status==KErrNone) status=io.file.Size(length);
                if (status==KErrNone && length!=m_data.size()) status=KErrCorrupt;
                io.file.Close();
                TEntry info;
                if (status==KErrNone) status=io.fs.Entry(part,info);
                if (status==KErrNone && (info.IsDir() || info.iSize!=m_data.size())) status=KErrCorrupt;
                if (status==KErrNone) {
                    // The bytes are now verified. A cancellation may prevent
                    // publication, but must never erase the only complete copy.
                    owned=false;
                    bytes=m_data.size();
                }
                tCheck=QDateTime::currentMSecsSinceEpoch();
                if (status==KErrNone && m_cancel.fetchAndAddOrdered(0)) status=KErrCancel;
                if (status==KErrNone) {
                    TInt found=io.fs.Entry(dst,info);
                    if (found==KErrNotFound) found=io.fs.Entry(old,info);
                    if (m_cancel.fetchAndAddOrdered(0)) status=KErrCancel;
                    else if (found==KErrNone) status=KErrAlreadyExists;
                    else if (found!=KErrNotFound) status=found;
                    else status=io.fs.Rename(part,dst);
                    // Keep the original error and request path. A success for
                    // dst would let the UI process a different person's file.
                    for (int i=1; status==KErrAlreadyExists && i<=9; ++i) {
                        if (m_cancel.fetchAndAddOrdered(0)) break;
                        const QString rescue=rescueName(dest,i);
                        if (rescue.length()>KMaxFileName) break;
                        const TPtrC keep(reinterpret_cast<const TUint16*>(rescue.utf16()),rescue.length());
                        const TInt moved=io.fs.Rename(part,keep);
                        if (moved==KErrNone) rescued=i;
                        if (moved!=KErrAlreadyExists) break;
                    }
                }
                if (status==KErrNone) rc=KErrNone;
                else if (status==KErrCancel) rc=KErrCancel;
                else if (status==KErrAlreadyExists) rc=KErrGeneral;
                else if (status==KErrDiskFull || status==KErrCorrupt) rc=KErrDiskFull;
                else rc=KErrAccessDenied;
            } catch (...) { status=KErrNoMemory; rc=KErrNoMemory; }
            const qint64 tCommit=QDateTime::currentMSecsSinceEpoch();
            try {
                GLOG(QString("CAPWRITE stages native=1 buffered=%1 open=%2ms write=%3ms flush=%4ms verify=%5ms commit=%6ms status=%7 rescue=%8")
                    .arg(buffered?1:0).arg(tOpen-t0).arg(tWrite-tOpen).arg(tFlush-tWrite)
                     .arg(tCheck-tFlush).arg(tCommit-tCheck).arg(status).arg(rescued));
                if (bytes && rc!=KErrNone)
                    GLOG(QString("CAPWRITE retained=%1").arg(rescued ? rescueName(m_path,rescued) : m_path+".tmp"));
            } catch (...) {}
#else
            // The host must never truncate another writer's existing .tmp.
            CaptureTemp f(m_path + ".tmp.XXXXXX");
            if (m_cancel.fetchAndAddOrdered(0) != 0) rc = KErrCancel;
            else if (f.openForBlocks()) {
                const QString tmp=f.fileName();
                bool wOk = true;
                const int chunk = 256 * 1024;
                for (int off = 0; off < m_data.size() && wOk; off += chunk) {
                    if (m_cancel.fetchAndAddOrdered(0) != 0) { wOk = false; rc = KErrCancel; break; }
                    const int n = qMin(chunk, m_data.size() - off);
                    if (f.write(m_data.constData() + off, n) != n) { wOk = false; rc = KErrDiskFull; break; }
                }
                if (wOk && !f.flush()) { wOk = false; rc = KErrDiskFull; }
                if (wOk && f.error() != QFile::NoError) { wOk = false; rc = KErrDiskFull; }
                const QFile::FileError fe = f.error();
                f.close();
                const QFile::FileError feAfter = f.error();   // 审计修复：close 也可能暴露 write/flush 错误
                bytes = (int)qMin((qint64)m_data.size(), QFileInfo(tmp).size());
                if (wOk && (fe != QFile::NoError || feAfter != QFile::NoError || QFileInfo(tmp).size() != m_data.size())) { wOk = false; rc = KErrDiskFull; }
                if (wOk) f.setAutoRemove(false);
                if (wOk && m_cancel.fetchAndAddOrdered(0) != 0) { wOk = false; rc = KErrCancel; }
                if (!wOk) {
                    GLOG(QString("CAPWRITE FAILED rc=%1 tmp=%2").arg(errName(rc)).arg(tmp));
                } else {
                    const bool busy=QFile::exists(m_path) || QFile::exists(m_path+".old");
                    if (m_cancel.fetchAndAddOrdered(0)) rc=KErrCancel;
                    else if (!busy && f.rename(m_path)) rc=KErrNone;
                    else {
                        rc=busy || QFile::exists(m_path) ? KErrGeneral : KErrAccessDenied;
                        for (int i=1; rc==KErrGeneral && i<=9 && !m_cancel.fetchAndAddOrdered(0); ++i) {
                            const QString rescue=rescueName(m_path,i);
                            if (!QFile::exists(rescue) && f.rename(rescue)) break;
                            if (!QFile::exists(rescue)) break;
                        }
                        GLOG(QString("CAPWRITE retained=%1").arg(f.fileName()));
                    }
                }
            } else rc = KErrAccessDenied;
#endif
        }
        m_data.clear(); // The preview owns its own reference by this point.
        m_rc = rc; m_resultBytes = bytes;
        m_resultReady.fetchAndStoreRelease(1);
        bool posted = false;
        try {
            if (m_engine)
                posted = QMetaObject::invokeMethod((QObject *)m_engine, "onCaptureWritten", Qt::QueuedConnection,
                               Q_ARG(int, m_serial), Q_ARG(QString, m_path), Q_ARG(int, bytes), Q_ARG(int, rc), Q_ARG(int, m_ms));
        } catch (...) {}
        try {
            GLOG(QString("CAPWRITE %1 bytes=%2 rc=%3 in %4ms posted=%5").arg(m_path).arg(bytes).arg(rc)
                 .arg(QDateTime::currentMSecsSinceEpoch() - t0).arg(posted ? 1 : 0));
        } catch (...) {}
    }
private:
    QByteArray m_data;
    QString m_path;
    int m_rc, m_ms;
    int m_serial;
    QPointer<CamEngine> m_engine;
    QAtomicInt m_cancel, m_resultReady;
    int m_resultBytes;
};

void CamEnginePriv::HandleEvent(const TECAMEvent &e)
{
    TUid u = e.iEventType;
    WD(u == KUidECamEventCameraSettingsOptimalFocus ? "ECam event OptimalFocus" : (u == KUidECamEventReserveComplete ? "ECam event ReserveComplete"
       : (u == KUidECamEventPowerOnComplete ? "ECam event PowerOnComplete" : "ECam event (other)")));
    if (u == KUidECamEventReserveComplete) {
        GLOG("ECAM ReserveComplete " + errName(e.iErrorCode));
        if (e.iErrorCode != KErrNone) {      // never tear the camera down inside its own callback
            q->m_failWhat = "reserve"; q->m_failErr = e.iErrorCode;
            QMetaObject::invokeMethod(q, "onAsyncFail", Qt::QueuedConnection, Q_ARG(int, q->m_openSerial)); return; }
        if (cam) cam->PowerOn();
    } else if (u == KUidECamEventPowerOnComplete) {
        GLOG("ECAM PowerOnComplete " + errName(e.iErrorCode));
        if (e.iErrorCode != KErrNone) {
            q->m_failWhat = "poweron"; q->m_failErr = e.iErrorCode;
            QMetaObject::invokeMethod(q, "onAsyncFail", Qt::QueuedConnection, Q_ARG(int, q->m_openSerial)); return; }
        QMetaObject::invokeMethod(q, "onPowered", Qt::QueuedConnection, Q_ARG(int, q->m_openSerial));
    } else if (u == KUidECamEventCameraNoLongerReserved) {
        GLOG("ECAM CameraNoLongerReserved " + errName(e.iErrorCode));
        QMetaObject::invokeMethod(q, "onLost", Qt::QueuedConnection, Q_ARG(int, q->m_openSerial));
    } else if (u == KUidECamEventCameraSettingsOptimalFocus) {
        GLOG("ECAM OptimalFocus " + errName(e.iErrorCode));
        if (e.iErrorCode == KErrNone && roi) {       // r30：日志看 AF 真正锁在哪个区域（验证 ROI 是否生效）
            RArray<CCamera::CCameraROI::TROIInfo> rr;
            TRAPD(eg, roi->GetFocusLockRegionsL(rr));
            if (eg == KErrNone) {
                QString ls = QString("FOCUS LOCK regions=%1").arg(rr.Count());
                for (int i = 0; i < rr.Count() && i < 4; i++) {
                    const TRect &rc = rr[i].iRectangle;
                    ls += QString(" [%1,%2 %3x%4 ref %5x%6]").arg(rc.iTl.iX).arg(rc.iTl.iY).arg(rc.Width()).arg(rc.Height())
                          .arg(rr[i].iReferenceSize.iWidth).arg(rr[i].iReferenceSize.iHeight);
                }
                GLOG(ls);
            } else GLOG("FOCUS LOCK regions err " + errName(eg));
            rr.Close();
        }
        if (q->m_afPending) {
            const qint64 dt = QDateTime::currentMSecsSinceEpoch() - q->m_afStartMs;
            if (q->m_afContinuous) {
                // v5 CAF... v6：首个 err0 只算候选——不能马上绿。CAF 的 OptimalFocus 是状态通知，
                // 历史日志见 0 之后 114ms 又来 0，且 r34 曾在之后变成 -12104。等400ms不复失才确认。
                if (dt < 100) {   // 上次取消遗留；先不动 pending
                    GLOG(QString("AF result ignored: CAF too soon after start (%1ms) attempt=%2").arg(dt).arg(q->m_afPendingAttempt));
                    return;
                }
                if (e.iErrorCode == KErrNone) {
                    if (!q->m_afCafCandidate) {
                        q->m_afCafCandidate = true;
                        afTimer->stop();
                        afTimer->start(400);   // 候选静置窗：这400ms内不允许 -12104/取消/新意图
                        GLOG(QString("AF CAF candidate ok dt=%1ms -> wait 400ms stability (attempt=%2)").arg(dt).arg(q->m_afPendingAttempt));
                    } else {
                        GLOG(QString("AF CAF candidate still ok (repeat 0) dt=%1ms").arg(dt));
                    }
                    return;
                }
                // 非0：CAF 当前没锁上（-12104 等）→ 立即失败，Off 后 emit false（保留旧attemptId）
                q->m_afPending = false;
                q->m_afContinuous = false;
                q->m_afCafCandidate = false;
                afTimer->stop();
                GLOG(QString("AF CAF result ok=0 dt=%1ms attempt=%2 err=%3").arg(dt).arg(q->m_afPendingAttempt).arg(e.iErrorCode));
                if (q->m_state == CamEngine::Ready) {
                    adv->SetAutoFocusType(CCamera::CCameraAdvancedSettings::EAutoFocusTypeOff);
                    GLOG(QString("AF CAF stop -> AutoFocusType readback=0x%1").arg((int)adv->AutoFocusType(), 0, 16));
                }
                q->emitFocusInfo();   // v54
                emit q->afDone(false, q->m_afPendingAttempt);
                return;
            }
            if (dt < 100) {   // v3.2：刚 start 就来的 OptimalFocus 必是上一代取消遗留（本机最快成功约208ms；迟到旧事件不能冒新成功）
                GLOG(QString("AF result ignored: too soon after start (%1ms) attempt=%2").arg(dt).arg(q->m_afPendingAttempt));
            } else {
                q->m_afPending = false;
                afTimer->stop();
                q->emitFocusInfo();   // v54
                emit q->afDone(e.iErrorCode == KErrNone, q->m_afPendingAttempt);
            }
        }
    } else if (u == KUidECamEventCameraSnapshot) {
        GLOG("ECAM Snapshot event err " + errName(e.iErrorCode));
        const bool recentSnap = (q->m_state == CamEngine::Capturing) || (!capPath.isEmpty() && capClock.elapsed() < 10000);
        if (e.iErrorCode == KErrNone && snap && recentSnap) {
            // SnapshotDataL may leave after growing order. Close it outside TRAP.
            RArray<TInt> order;
            TRAPD(es, {
                MCameraBuffer &b = snap->SnapshotDataL(order);
                TDesC8 *dsc = 0;
                TRAPD(e1, dsc = b.DataL(0));
                if (e1 == KErrNone && dsc && dsc->Length() > 0) {
                    QByteArray small(reinterpret_cast<const char *>(dsc->Ptr()), dsc->Length());
                    GLOG(QString("SNAPSHOT ready bytes=%1").arg(small.size()));
                    emit q->snapshotReady(small, q->m_captureOrient, capPath);
                } else GLOG("SNAPSHOT DataL failed " + errName(e1));
                b.Release();
            });
            order.Close();
            if (es != KErrNone) GLOG("SNAPSHOT fetch failed " + errName(es));
        }
    } else {
        // 同版修订（变焦卡顿）：数字变焦完成事件(日志实测UID 0x1020e7ab, err0)每个变焦节拍都回；
        // 若每次GLOG持锁+同步flush，会阻塞UI/相机线程。成功的该高频事件不再逐条记；错误仍记录。
        const bool zoomEvOk = (u.iUid == 0x1020e7ab && e.iErrorCode == KErrNone);
        if (evLogged < 400 && !zoomEvOk) { evLogged++; GLOG(QString("ECAM event 0x%1 err %2").arg((uint)u.iUid, 0, 16).arg(e.iErrorCode)); }
    }
}

void CamEnginePriv::ViewFinderReady(MCameraBuffer &b, TInt err)
{
    // ECam may supply a null address on error despite the reference ABI.
    MCameraBuffer *volatile supplied = &b;
    MCameraBuffer *const buffer = supplied;
    if (err != KErrNone || !buffer) {
        if (buffer) { buffer->Release(); ++vfReturned; }
        if (vfErrLogged < 10) { vfErrLogged++; GLOG("VF frame error " + errName(err)); }
        return;
    }
    if (q->m_state != CamEngine::Ready && q->m_state != CamEngine::Capturing) { b.Release(); ++vfReturned; return; }
    // A queued notification already owns a complete image. Release this
    // preview buffer without locking the bitmap heap or copying 640x480.
    // Still capture uses ImageBufferReady and never goes through this path.
    if (q->m_vfPaused || q->m_frameNotifyPending.fetchAndAddAcquire(0)) {
        b.Release(); ++vfReturned; ++vfSkipped; return;
    }
    bool copied = false;
    CFbsBitmap *bmp = 0;
    WDHOT("VF frame: BitmapL/copy/Release");
    wdVfFrame();
    TRAPD(e1, bmp = &b.BitmapL(0));
    TSize sz(0,0);
    TDisplayMode dm=ENone;
    if (e1 == KErrNone && bmp) {
        sz=bmp->SizeInPixels();
        dm=bmp->DisplayMode();
        QImage::Format f = QImage::Format_Invalid;
        if (dm == EColor16MU || dm == EColor16MA || dm == EColor16MAP) f = QImage::Format_RGB32;
        else if (dm == EColor64K) f = QImage::Format_RGB16;
        if (f != QImage::Format_Invalid && sz.iWidth>0 && sz.iHeight>0 && sz.iWidth<=16384 && sz.iHeight<=16384) {
            QImage &dst = q->m_frameRing[q->m_frameWriteSlot];   // 只写未共享的当前写槽：不覆盖 UI 仍持有的帧，也就不触发隐式 detach
            int stride = CFbsBitmap::ScanLineLength(sz.iWidth, dm);
            uchar *out = 0;
            try {
                if (dst.width() != sz.iWidth || dst.height() != sz.iHeight || dst.format() != f)
                    dst = QImage(sz.iWidth, sz.iHeight, f);
                if (!dst.isNull()) out = dst.scanLine(0);
            } catch (...) {
                // No bitmap data lock yet. Drop this frame through the normal Release path.
                out = 0;
            }
            const int pitch = out ? dst.bytesPerLine() : 0;
            const int rowBytes = sz.iWidth * (f==QImage::Format_RGB16 ? 2 : 4);
            if (out && rowBytes>0 && stride>=rowBytes && pitch>=rowBytes) {
                bmp->BeginDataAccess();
                const uchar *src = (const uchar *)bmp->DataAddress();
                if (src) {
                    for (int y = 0; y < sz.iHeight; y++)
                        memcpy(out + y * pitch, src + y * stride, rowBytes);
                    copied = true;
                }
                bmp->EndDataAccess(ETrue);
            }
        }
    }
    // Return the ECam lease before any diagnostic formatting or Qt signal.
    b.Release(); ++vfReturned;
    if (!copied) {
        if (vfErrLogged<10) {
            ++vfErrLogged;
            GLOG(QString("VF copy dropped rc=%1 mode=%2 size=%3x%4")
                 .arg(e1).arg(int(dm)).arg(sz.iWidth).arg(sz.iHeight));
        }
        return;
    }
    ++q->m_frames;
    if (q->m_frames==1)
        GLOG(QString("VF first frame %1x%2 displaymode %3").arg(sz.iWidth).arg(sz.iHeight).arg(int(dm)));
    if (q->m_frames>=vfRate.next && !q->m_vfPaused && q->m_state==CamEngine::Ready)
        vfRate.sample(q->m_frames);
    WDHOT("VF frame: -> window onFrame");
    q->emitFrameReady();
    WDHOT("VF frame: returned to the scheduler");
}

// Runs from its own high-priority active object every 0.5 s (never inside a camera callback).
void CamEnginePriv::gateTick()
{
    wdNativeTick();
    if (!cam || !q->optVfGate || gated || q->m_state != CamEngine::Ready) return;
    const unsigned starved = wdMsSinceQtTick(), frames = wdVfFramesSinceQtTick();
    if (starved < 1500 || frames < 6) return;
    if (!cam->ViewFinderActive()) return;
    WD("VF gate: StopViewFinder (Qt loop starved)");
    cam->StopViewFinder();
    gated = true; gateStarvedMs = starved; gateFrames = frames;
    q->m_gateTrips++;
    wdGateTrip();
    QMetaObject::invokeMethod(q, "onVfGate", Qt::QueuedConnection);      // delivered as soon as Qt's loop turns again
    WD("VF gate: viewfinder stopped");
}

void CamEnginePriv::ImageBufferReady(MCameraBuffer &b, TInt err)
{
    WD("ImageBufferReady: buffer ready");
    // ecam.h permits NULL on failure. Reload through a volatile pointer so GCCE
    // retains the check even though the observer ABI declares a reference.
    MCameraBuffer *volatile supplied = &b;
    MCameraBuffer *const buffer = supplied;
    if (captureCancelled || bufferSeen) { if (buffer) buffer->Release(); return; }
    bufferSeen = true;
    if (q->m_state != CamEngine::Capturing) { if (buffer) buffer->Release(); return; }
    // Buffer ownership ends here even when copying the full JPEG runs out
    // of memory. Keep the capture watchdog until the callback is accounted for.
    const int serial = q->m_captureSerial;
    int rc = (!buffer && err == KErrNone) ? KErrGeneral : err;
    int exifValid = 0;
    q->lastExpUs = q->lastIso = q->lastBias = 0;
    q->m_delivered = QSize();
    QByteArray payload;
    try {
        if (rc == KErrNone) {
            TDesC8 *dsc = 0;
            TRAPD(e1, dsc = buffer->DataL(0));
            if (e1 == KErrNone && dsc && dsc->Length() > 0) {
                q->m_delivered = jpegDims(dsc->Ptr(), dsc->Length());
                exifValid = exifExposure(dsc->Ptr(), dsc->Length(), &q->lastExpUs, &q->lastIso, &q->lastBias);
                if (q->m_hasNextEv) {           // HDR series: next exposure starts settling while this file is written
                    q->m_hasNextEv = false;
                    q->setEv(q->m_nextEv);
                }
                payload = QByteArray(reinterpret_cast<const char *>(dsc->Ptr()), dsc->Length());
            } else rc = e1 ? e1 : KErrGeneral;
        }
    } catch (...) { rc = KErrNoMemory; }
    if (buffer) buffer->Release();
    q->m_hasNextEv = false;
    if (rc == KErrNone && payload.isEmpty()) rc = KErrNoMemory;
    if (rc == KErrNone) {
        try {
            GLOG(QString("CAPTURE exif shot=%1 expUs=%2 iso=%3 bias100=%4 valid=%5")
                 .arg(q->m_captureSerial).arg(q->lastExpUs).arg(q->lastIso).arg(q->lastBias).arg(exifValid));
            if (!jpegSetExifOrientation(payload, q->m_captureOrient))
                GLOG(QString("CAPTURE orient write FAILED exif=%1").arg(q->m_captureOrient));
        } catch (...) {} // Optional metadata/diagnostics cannot veto the original.
    }
    const int ms = (int)capClock.elapsed();
    try {
        if (rc!=KErrNone)
            GLOG(QString("CAPTURE failure stage=%1 native=%2 rc=%3 serial=%4 open=%5 frames=%6 af=%7 ms=%8")
                 .arg(err!=KErrNone ? "callback" : "data").arg(err).arg(rc)
                 .arg(q->m_captureSerial).arg(q->m_openSerial).arg(q->m_frames).arg(int(q->m_afPending)).arg(ms));
        GLOG(QString("CAPTURE buffer err=%1 bytes=%2 ms=%3 requested=%4x%5 delivered=%6x%7 %8 -> %9").arg(errName(rc)).arg(payload.size()).arg(ms)
             .arg(q->m_capSize.width()).arg(q->m_capSize.height()).arg(q->m_delivered.width()).arg(q->m_delivered.height())
             .arg(q->m_delivered == q->m_capSize ? "MATCH" : "MISMATCH").arg(capPath));
    } catch (...) {}
    CapWriter *w = 0;
    writeSerial = serial;
    writerHasJpeg = false;
    if (rc == KErrNone) {
        // The camera thread owns the writer. A short job can already be
        // finished here; a failed QThread::start has neither flag set.
        try {
            for (int i = q->m_writers.size()-1; i >= 0; --i)
                if (q->m_writers.at(i).isNull()) q->m_writers.removeAt(i);
            w = new CapWriter(payload, capPath, rc, ms, q, serial);
            if (w && QObject::connect(w, SIGNAL(finished()), w, SLOT(deleteLater()))) {
                q->m_writers.append(w);
                writeTimer->start(60000);
                w->start(QThread::NormalPriority);
            }
        } catch (...) {}
        if (w && (w->isRunning() || w->isFinished())) {
            capTimer->stop();
            writerHasJpeg = true;
            try {
                QMetaObject::invokeMethod(q, "imageBufferReady", Qt::QueuedConnection,
                                          Q_ARG(QString, capPath), Q_ARG(QByteArray, payload));
            } catch (...) {} // The file-ready path can start the preview later.
            return;
        }
        if (w) {
            if (!q->m_writers.isEmpty() && q->m_writers.last().data() == w)
                q->m_writers.removeLast();
            delete w;
        }
        rc = KErrNoMemory;
        try { GLOG("CAPTURE writer unavailable before file open"); } catch (...) {}
    }
    // Do not queue a second task to report an error, especially on low memory.
    // No writer was started. Preserve driver errors such as KErrNotReady (-18).
    payload.clear();
    capTimer->stop();
    q->onCaptureWritten(serial, capPath, 0, rc, ms);
}

// 后台写盘完成：置回 Ready、恢复取景器（捕获期间引擎保持 Capturing，防重入）
void CamEngine::onCaptureWritten(int serial, const QString &path, int bytes, int rc, int ms)
{
    // Accept only the currently armed writer, once. A repeated completion with
    // the same capture serial is stale as soon as the first one disarms it.
    if (m_state != Capturing || serial != m_captureSerial || serial != d->writeSerial ||
        path != d->capPath) return;
    d->writeTimer->stop();
    d->writeSerial = 0;
    d->writerHasJpeg = false;
    emit captured(path, bytes, rc, ms);
    if (d->detached.pending()) {
        ++m_captureSerial;
        GLOG(QString("CAPTURE writer after camera loss rc=%1").arg(rc));
        finishDetachedWrite();
        return;
    }
    if (m_state != Capturing || serial != m_captureSerial) return;
    setState(Ready);
    d->resumeRetried = false;
    d->resumeTimer->start(0);
}

void CamEngine::onCaptureWriterFinished()
{
    if (m_state != Capturing || !d->writerHasJpeg || d->writeSerial != m_captureSerial)
        return;
    // This signal may be much older than the active exposure. Never take a
    // receipt from a retired instance, even if a file name has been reused.
    QObject *const source = sender();
    for (int i = m_writers.size()-1; i >= 0; --i) {
        CapWriter *const w = m_writers.at(i).data();
        if (!w || w != source) continue;
        int bytes, rc, ms;
        if (w->receipt(m_captureSerial, d->capPath, bytes, rc, ms)) {
            const QString path = d->capPath;
            onCaptureWritten(m_captureSerial, path, bytes, rc, ms);
        }
        return;
    }
}

void CamEngine::finishDetachedWrite()
{
    QSize want;
    const PcamDetachedWrite::Action next = d->detached.take(want);
    if (next == PcamDetachedWrite::Reopen) open(want);
    else if (next == PcamDetachedWrite::StayClosed) setState(Closed);
    else if (next == PcamDetachedWrite::ReportLoss) setState(Failed);
}

// U8：写盘看门狗。CapWriter 已支持协作取消；这里作废旧代、立即通知 UI 并重建相机，避免永久停在 Capturing/等成片。
void CamEngine::onWriteTimeout()
{
    WD("onWriteTimeout");
    if (m_state != Capturing || (!d->cam && !d->detached.pending())) return;
    if (d->writeSerial != m_captureSerial) return;
    // A posted result can be waiting behind this timer, even while the
    // writer is still logging. Read only its published, matching receipt.
    for (int i=m_writers.size()-1; i>=0; --i) {
        CapWriter *const w=m_writers.at(i).data();
        int bytes,rc,ms;
        if (w && w->receipt(m_captureSerial,d->capPath,bytes,rc,ms)) {
            const QString path=d->capPath;
            onCaptureWritten(m_captureSerial,path,bytes,rc,ms);
            return;
        }
    }
    GLOG("CAPTURE write timeout 60 s - cancel writers, invalidate serial and rebuild camera");
    ++m_captureSerial;
    d->writeSerial = 0;
    d->captureCancelled = true;
    for (int i = 0; i < m_writers.size(); ++i) if (m_writers.at(i)) m_writers.at(i)->requestCancel();
    emit captured(d->capPath, 0, KErrTimedOut, 60000);
    d->writerHasJpeg = false;
    if (d->detached.pending()) {
        finishDetachedWrite();
        return;
    }
    const QSize keep = m_capSize;
    close();
    open(keep);
}

// stock cxengine forces the landscape CamSpecs before Reserve; portrait CamSpecs lack the full-sensor sizes
void CamEnginePriv::orientationOverride()
{
    // v76：不在相机线程访问 CCoeEnv（TLS 在普通 QThread 中为空）；用 UI 线程构造时预枚举的 m_landScreenMode。
    int land = (q->optOrientMode >= 0) ? q->optOrientMode : q->m_landScreenMode;
    MCameraUIOrientationOverride *o =
        static_cast<MCameraUIOrientationOverride *>(cam->CustomInterface(KCameraUIOrientationOverrideUid));
    if (!o) { GLOG("ORIENT override interface 0x2001E2AE absent"); return; }
    if (land < 0) { GLOG("ORIENT no landscape screen mode found (precomputed=-1)"); return; }
    TRAPD(e, o->SetOrientationModeL(land));
    GLOG(QString("ORIENT SetOrientationModeL(%1) -> %2").arg(land).arg(errName(e)));
}

void CamEnginePriv::preHint(const QSize &want)
{
    TCameraInfo ci; cam->CameraInfo(ci);
    CCamera::TFormat f = (ci.iImageFormatsSupported & CCamera::EFormatExif) ? CCamera::EFormatExif : CCamera::EFormatJpeg;
    if (q->optFormat) f = (CCamera::TFormat)q->optFormat;
    QStringList l; int idx = -1; qint64 best = 0;
    for (int i = 0; i < ci.iNumImageSizesSupported && i < 64; i++) {
        TSize s(0, 0); cam->EnumerateCaptureSizes(s, i, f);
        if (s.iWidth <= 0) continue;
        l << QString("%1:%2x%3").arg(i).arg(s.iWidth).arg(s.iHeight);
        if (want.isValid() && s.iWidth == want.width() && s.iHeight == want.height()) { idx = i; best = Q_INT64_C(1) << 60; }
        else if ((qint64)s.iWidth * s.iHeight > best) { best = (qint64)s.iWidth * s.iHeight; idx = i; }
    }
    GLOG(QString("PRE-RESERVE sizes n=%1: %2").arg(ci.iNumImageSizesSupported).arg(l.join(" ")));
    if (!q->optUseCaseHint) return;
    MCameraUseCaseHint *h = static_cast<MCameraUseCaseHint *>(cam->CustomInterface(KCameraUseCaseHintUid));
    if (!h) { GLOG("HINT interface 0x2002EA1A absent"); return; }
    if (q->optSizeIdx >= 0) idx = q->optSizeIdx;
    if (q->optHintIdx >= 0) idx = q->optHintIdx;
    if (idx < 0) { GLOG("HINT skipped (no size enumerated before reserve)"); return; }
    TRAPD(e, h->HintStillCaptureL(f, idx));
    GLOG(QString("HINT HintStillCaptureL(fmt 0x%1, idx %2) -> %3").arg((uint)f, 0, 16).arg(idx).arg(errName(e)));
}

// ------------------------------------------------------------------------------------------ engine
CamEngine::CamEngine(QObject *parent) : QObject(parent),
    optOrientOverride(true), optUseCaseHint(true), vfRequest(480, 360),
    optOrientMode(-1), optUsageOrient(false), optAutoRot(-1), optPriority(0), optCamIndex(0), optHintIdx(-1),
    optFormat(0), optSizeIdx(-1), optVf(true), optPrepareAfterVf(false), optBurst(0),
    d(new CamEnginePriv(this)), m_state(Closed),
    m_flashModes(0), m_wbModes(0), m_sceneModes(0), m_focusRanges(0), m_maxZoom(0),
    m_adjMask(0), m_ndSupported(false), m_hasAf(false), m_capsKnown(false),
    m_iso(0), m_ev(0), m_wb(0), m_flash(0), m_scene(0), m_focusRange(0), m_zoom(0), m_jpegq(90),
    m_bright(0), m_contrast(0), m_sat(0), m_afLight(-1),
    m_frameWriteSlot(0), m_frames(0), m_afPending(false), m_afContinuous(false), m_afCafCandidate(false), m_afAttemptId(0), m_afPendingAttempt(0), m_afStartMs(0), m_openSerial(0), m_captureSerial(0), m_captureOrient(1), m_nextEv(0), m_hasNextEv(false)
{
    optVfGate = false; m_vfPaused = false; m_gateTrips = 0; m_gateRun = 0; m_frameNotifyPending = 0;   // 取景门控已禁用：
    // 808 桌面静置（背光变暗）时 Qt 事件循环空闲而相机仍持续送帧，门控误判为「Qt 饿死」→ 停取景器；
    // 拿起手机后 Qt 恢复，重启取景器还要等退避延时 + ECam 重新起流——画面卡在放下时的状态 7-8 秒（用户实报偶发故障）。
    optDirect = false; directWindow = 0; m_vfDirect = false;
    m_evClock.start();
    m_focusModes = 0; m_afLightSup = -1; lastExpUs = lastIso = lastBias = 0;
    // v76：CCoeEnv/CWsScreenDevice 只能在 UI 线程访问。CamEngine 构造仍在 UI 线程（moveToThread 之前），先枚举好横屏模式编号。
    m_landScreenMode = -1;
    {
        CCoeEnv *env = CCoeEnv::Static();
        if (env) {
            CWsScreenDevice *sd = env->ScreenDevice();
            int n = sd->NumScreenModes(), cur = sd->CurrentScreenMode(), land = -1, wide = -1;
            for (int i = 0; i < n; i++) {
                TPixelsAndRotation pr;
                sd->GetScreenModeSizeAndRotation(i, pr);
                GLOG(QString("ORIENT UI mode %1 %2x%3 rot=%4%5").arg(i).arg(pr.iPixelSize.iWidth).arg(pr.iPixelSize.iHeight)
                     .arg((int)pr.iRotation).arg(i == cur ? " (current)" : ""));
                if (land < 0 && pr.iRotation == CFbsBitGc::EGraphicsOrientationRotated90) land = i;
                if (wide < 0 && pr.iPixelSize.iWidth > pr.iPixelSize.iHeight) wide = i;
            }
            if (land < 0) land = wide;
            m_landScreenMode = land;
        } else GLOG("ORIENT UI screen modes unavailable in constructor");
    }
    d->zoomPreset = -1;
    d->openTimer = new QTimer(this); d->openTimer->setSingleShot(true);
    d->afTimer = new QTimer(this);   d->afTimer->setSingleShot(true);
    d->capTimer = new QTimer(this);  d->capTimer->setSingleShot(true);
    connect(d->openTimer, SIGNAL(timeout()), this, SLOT(onOpenTimeout()));
    connect(d->afTimer, SIGNAL(timeout()), this, SLOT(onAfTimeout()));
    connect(d->capTimer, SIGNAL(timeout()), this, SLOT(onCaptureTimeout()));
    d->vfTimer = new QTimer(this); d->vfTimer->setInterval(3000);
    connect(d->vfTimer, SIGNAL(timeout()), this, SLOT(onVfWatch()));
    d->writeTimer = new QTimer(this); d->writeTimer->setSingleShot(true);
    connect(d->writeTimer, SIGNAL(timeout()), this, SLOT(onWriteTimeout()));
    d->prepareTimer = new QTimer(this); d->prepareTimer->setSingleShot(true);
    connect(d->prepareTimer, SIGNAL(timeout()), this, SLOT(continuePrepare()));
    d->resumeTimer = new QTimer(this); d->resumeTimer->setSingleShot(true);
    connect(d->resumeTimer, SIGNAL(timeout()), this, SLOT(afterCapture()));
    m_vfLastProgress = 0; m_vfRestarts = 0; m_vfStalled = false;
    // v61：CamEngine 会被 moveToThread 到相机线程。gate 已禁用(optVfGate=false)，不再在UI线程创建 CPeriodic；
    // 否则它是绑创建线程的活动对象，随对象跨线程析构/使用不安全。
    d->gateTimer = 0;
}

// viewfinder watchdog: Ready but no new frame for 3 s。v45：active=1（相机自称在跑却没帧）绝不调用阻塞的
// StopViewFinder/startVf 重启——实测会把整个 UI 线程卡死；只记录并保留界面可操作。active=0 时才尝试 startVf。
void CamEngine::onVfWatch()
{
    WD("onVfWatch");
    if (!d->cam || m_state != Ready || !optVf || m_vfPaused || d->gated) return;
    if (m_vfDirect) return;                 // direct viewfinder: the frames never come through us
    const bool copied=d->vfChecked!=m_frames;
    d->vfChecked=m_frames;
    if (d->vfProgress() != m_vfLastProgress) {
        m_vfLastProgress = d->vfProgress(); m_vfRestarts = 0; m_vfStalled = false;
        // A busy GUI can leave one notification queued for the whole interval.
        // Observe it separately. Never clear its ownership or restart ECam.
        if (copied || !int(m_frameNotifyPending)) d->vfReports=0;
        else if (d->vfReports<3) {
            ++d->vfReports;
            GLOG(QString("VF waiting UI frames=%1 skipped=%2 afId=%3")
                 .arg(m_frames).arg(d->vfSkipped).arg(m_afPendingAttempt));
        }
        return;
    }
    TInt dispState = 1;
    HAL::Get(HALData::EDisplayState, dispState);
    if (dispState == 0) { GLOG(QString("VF watchdog: display off, skip camera restart (frames total %1)").arg(m_frames)); return; }   // v44：熄屏无帧是正常，别在此时同步 restart 卡死 UI
    // A stalled driver may report inactive on the next tick. Only an actual
    // restart consumes an attempt. Never stop an active, frameless finder.
    WD("VF watchdog ViewFinderActive");
    if (d->cam->ViewFinderActive()) {
        m_vfStalled=true;
        if (d->vfReports<3) {
            ++d->vfReports;
            GLOG(QString("VF watchdog active without progress frames=%1 released=%2 skipped=%3 queued=%4")
                 .arg(m_frames).arg(d->vfReturned).arg(d->vfSkipped).arg(int(m_frameNotifyPending)));
        }
        return;
    }
    m_vfStalled = false;
    if (m_vfRestarts >= 5) return; // Still detect a frameless active finder after the last attempt.
    ++m_vfRestarts;
    GLOG(QString("VF watchdog: no frames for 3 s (total %1, active=0) - startVf %2/5").arg(m_frames).arg(m_vfRestarts));
    startVf();
}

// ---- v0.7 viewfinder gate / pause
// Queued by gateTick(): Qt's loop is turning again because the viewfinder is off. Leave it off for a moment (longer
// after every trip in a row), then start it again.
void CamEngine::onVfGate()
{
    WD("onVfGate");
    m_gateRun = (m_gateClock.isValid() && m_gateClock.elapsed() < 15000) ? m_gateRun + 1 : 1;
    m_gateClock.start();
    int off = qMin(5000, 500 << qMin(m_gateRun - 1, 4));
    GLOG(QString("VF GATE trip %1 (run %2): Qt event loop got no turn for %3 ms while %4 viewfinder frames arrived - viewfinder stopped, back in %5 ms")
         .arg(m_gateTrips).arg(m_gateRun).arg(d->gateStarvedMs).arg(d->gateFrames).arg(off));
    QTimer::singleShot(off, this, SLOT(onVfGateRestart()));
}

void CamEngine::onVfGateRestart()
{
    WD("onVfGateRestart");
    d->gated = false;
    if (!d->cam || m_state != Ready || !optVf || m_vfPaused) return;
    m_vfLastProgress = d->vfProgress(); m_vfRestarts = 0;
    startVf();
}

// the window pauses the viewfinder while a merge runs and nobody uses the camera (capture, AF and settings still work)
void CamEngine::setVfPaused(bool on)
{
    if (m_vfPaused == on) {
        // r14：已处于暂停态但取景器又被唤起（有些重开路径 onPowered 里 startVf 不检查 m_vfPaused）→ 再停一次
        if (on && d->cam && optVf && !m_vfStalled && d->cam->ViewFinderActive()) d->cam->StopViewFinder();
        return;
    }
    m_vfPaused = on;
    d->vfRate.reset();
    if (!d->cam || !optVf) return;
    if (on) {
        WD("setVfPaused: StopViewFinder");
        if (m_vfStalled) GLOG("VF stalled active -> skip StopViewFinder on pause (avoid UI deadlock)");   // v47
        else if (d->cam->ViewFinderActive()) d->cam->StopViewFinder();
        GLOG(QString("VF paused (frames so far %1)").arg(m_frames));
    } else if (m_state == Ready && !d->gated) {
        m_vfLastProgress = d->vfProgress(); m_vfRestarts = 0;
        bool ok = startVf();
        d->vfTimer->start();
        GLOG(QString("VF resume watchdog active=%1").arg(d->vfTimer->isActive() ? 1 : 0));
        GLOG(QString("VF resumed -> %1").arg(ok));
    }
    WD("setVfPaused done");
}

CamEngine::~CamEngine()
{
    blockSignals(true);   // v1.22 r120 修订：析构中 teardown emit captured 会回调已析构一半的窗口 → 先断信号
    if (d->gateTimer) { d->gateTimer->Cancel(); delete d->gateTimer; d->gateTimer = 0; }
    // The owner thread can quit before the queued receipt. Let only the active
    // copied original finish, within the application's existing exit deadline.
    const bool keepOriginal = m_state == Capturing && d->writerHasJpeg &&
                              d->writeSerial == m_captureSerial;
    for (int i = 0; i < m_writers.size(); ++i) {
        CapWriter *w = m_writers.at(i).data();
        if (!w) continue;
        if (w->isRunning()) {
            if (!keepOriginal || !w->matches(m_captureSerial, d->capPath)) w->requestCancel();
            w->wait();
        }
        delete w;
    }
    m_writers.clear();
    teardown();
    delete d;
}

void CamEngine::setState(State s)
{
    if (m_state == s) return;
    m_state = s;
    d->vfRate.reset();
    if (s == Failed) emit errorText(m_lastError);   // v57：失败文本随信号送UI
    static const char *names[] = { "Closed", "Opening", "Ready", "Capturing", "Failed" };
    GLOG(QString("STATE %1").arg(names[s]));
    emit stateChanged((int)s);
}

void CamEngine::fail(const QString &what, int err)
{
    m_lastError = what + " " + errName(err);
    GLOG("FAIL " + m_lastError);
    teardown();
    setState(Failed);
}

void CamEngine::teardown(bool keepWrite)
{
    d->openTimer->stop(); d->afTimer->stop(); d->capTimer->stop(); d->vfTimer->stop();
    d->prepareTimer->stop();
    d->prepare.reset();
    d->resumeTimer->stop();
    if (!keepWrite) {
        ++m_captureSerial;
        d->writeTimer->stop(); d->writeSerial = 0;
        d->detached.reset();
        d->writerHasJpeg = false;
        for (int i = 0; i < m_writers.size(); ++i)
            if (m_writers.at(i)) m_writers.at(i)->requestCancel();
    }
    m_afPending = false;
    m_afContinuous = false;
    m_afCafCandidate = false;
    ++m_afAttemptId;   // v3.2：使所有旧 afDone/旧 Open 回调失效
    m_hasNextEv = false;
    d->gated = false;   // v47：保留 m_vfPaused（页面暂停意图）跨teardown；回主界面 setVfPaused(false) 才清
    m_adjMask = 0; m_ndSupported = false; m_hasAf = false; m_capsKnown = false;   // r122-N8：每次开相机重新探测
    WD("teardown: cancel/stop/PowerOff/Release/delete");
    if (d->cam) {
        if (m_state == Capturing) {
            const bool alreadyCancelled = d->captureCancelled;   // v83：超时路径已 CancelCaptureImage 并发过 KErrTimedOut，不能再发一次 KErrCancel
            d->captureCancelled = true;          // r84：先关闸再 Cancel（Cancel 可能同步触发迟到的 ImageBufferReady，之前会漏进来）
            if (!alreadyCancelled) d->cam->CancelCaptureImage();
            // 拍摄中热重启：迟到的 ImageBufferReady 会被状态闸丢弃，这里主动补发取消回调——
            // 否则窗口侧 m_devPending 永不复位，快门永久锁死
            if (!alreadyCancelled) emit captured(d->capPath, 0, KErrCancel, (int)d->capClock.elapsed());
        }
        if (!m_vfStalled && d->cam->ViewFinderActive()) d->cam->StopViewFinder();   // 2026-12-24：VF watchdog已标记active但无帧时跳过硬停（实测会卡死UI/相机线程），交给PowerOff/Release收尾
    }
    m_vfDirect = false;
    delete d->roi; d->roi = 0;
    delete d->uo;  d->uo = 0;
    delete d->ip;  d->ip = 0;
    delete d->adv; d->adv = 0;
    if (d->snap) { if (d->snap->IsSnapshotActive()) d->snap->StopSnapshot(); delete d->snap; d->snap = 0; GLOG("SNAPSHOT released"); }
    if (d->cam) {
        d->cam->PowerOff();
        d->cam->Release();
        delete d->cam; d->cam = 0;
        GLOG("camera released");
    }
    WD("teardown done");
}

// Queued to the camera thread only. The QThread QObject lives in the UI
// thread, so queuing quit() to it would stall behind the UI's bounded wait.
// If the JPEG outlived ECam, keep the event loop available for its receipt
// during the caller's existing 250 ms grace interval. The caller then quits.
void CamEngine::shutdownForExit()
{
    if (m_state == Capturing && d->writerHasJpeg && d->writeSerial == m_captureSerial &&
        !d->detached.pending()) {
        // The original is independent of ECam. Release the camera now, without
        // cancelling its file or synthesizing a second terminal notification.
        d->detached.detach();
        d->captureCancelled = true;
        teardown(true);
    }
    close();
    if (d->detached.pending()) return;
    QThread::currentThread()->quit();
}

void CamEngine::close()
{
    if (d->detached.deferClose()) return;
    teardown();
    setState(Closed);
}

void CamEngine::open(const QSize &wantSize)
{
    if (d->detached.deferOpen(wantSize)) return;
    if (d->cam) teardown();
    m_want = wantSize;
    m_frames = 0; d->vfErrLogged = 0;
    d->vfReturned = d->vfSkipped = d->vfReports = d->vfChecked = 0;
    m_frame = QImage();          // r115：新一代相机：清掉上一代的最后一帧（否则 Ready→首帧 ~236ms 会闪旧画面）
    for (int i = 0; i < 3; i++) m_frameRing[i] = QImage();
    m_frameWriteSlot = 0;        // 新一代相机从槽0重新开始；旧待处理信号仍有自己的 QImage 共享引用，不受清槽影响
    m_openSerial++;
    m_state = Closed;
    setState(Opening);
    m_delivered = QSize();
    GLOG(QString("OPEN want=%1x%2 cam=%3 priority=%4 orient=%5 orientmode=%6 usageorient=%7 autorot=%8 hint=%9")
         .arg(wantSize.width()).arg(wantSize.height()).arg(optCamIndex).arg(optPriority).arg(optOrientOverride)
         .arg(optOrientMode).arg(optUsageOrient).arg(optAutoRot).arg(optUseCaseHint));
    GLOG(QString("OPEN hintidx=%1 format=0x%2 sizeidx=%3 vf=%4 prepareaftervf=%5 burst=%6")
         .arg(optHintIdx).arg(optFormat, 0, 16).arg(optSizeIdx).arg(optVf).arg(optPrepareAfterVf).arg(optBurst));
    WD("open: CCamera::New2L");
    TRAPD(e, d->cam = CCamera::New2L(*d, optCamIndex, optPriority));
    if (e != KErrNone || !d->cam) { d->cam = 0; fail("New2L", e ? e : KErrGeneral); return; }
    if (optUsageOrient || optAutoRot >= 0) {
        TRAPD(eu, d->uo = CCamera::CCameraUsageOrientation::NewL(*d->cam));
        if (eu != KErrNone || !d->uo) { d->uo = 0; GLOG("USAGEORIENT NewL " + errName(eu)); }
        else {
            GLOG(QString("USAGEORIENT supported=0x%1 current=0x%2 autoRotSupported=%3").arg((uint)d->uo->SupportedCameraUsageOrientations(), 0, 16)
                 .arg((uint)d->uo->CameraUsageOrientation(), 0, 16).arg((int)d->uo->IsAutomaticStillRotationSupported()));
            if (optUsageOrient) {
                d->uo->SetCameraUsageOrientation(CCamera::CCameraUsageOrientation::EOrientationLandscape);
                GLOG("USAGEORIENT SetCameraUsageOrientation(Landscape) called");
            }
        }
    }
    if (optOrientOverride) d->orientationOverride();
    d->preHint(wantSize);
    d->openTimer->start(20000);
    WD("open: Reserve");
    d->cam->Reserve();
    WD("open: Reserve issued");
}

void CamEngine::onAsyncFail(int serial)
{
    if (serial != m_openSerial) return;   // 旧一代相机的异步事件：不得作用于新相机
    if (m_state == Opening) fail(m_failWhat, m_failErr);
}

void CamEngine::onOpenTimeout()
{
    if (m_state == Opening) fail("open timeout", KErrTimedOut);
}

void CamEngine::onLost(int serial)
{
    if (serial != m_openSerial) return;   // 旧一代相机的异步事件：不得作用于新相机
    if (!d->cam || m_state == Closed || d->detached.pending()) return;
    m_lastError = "camera taken by another app";
    if (m_state == Capturing && d->writerHasJpeg && d->writeSerial == m_captureSerial &&
        d->writeTimer->isActive()) {
        d->detached.detach();
        d->captureCancelled = true;   // JPEG 已脱离 ECam，禁止重复取消回执
        GLOG("CAMERA LOST after buffer -> release ECam, keep writer");
        teardown(true);
        return;
    }
    teardown();
    setState(Failed);
}

// ------------------------------------------------------------------------------------------ ND filter (experimental)
static const TUid KGosAdvSettings5Uid = { 0x2003E147 };
class MGosCameraAdvancedSettings5
{
public:
    virtual void Release() = 0;                                                              // slot 0 (never called)
    virtual void GetSupportedNDFilterL(TUint &aSupported) const = 0;                         // slot 1
    virtual void GetNDFilterL(CCamera::CCameraAdvancedSettings::TNDFilter &aFilter) const = 0; // slot 2
    virtual void SetNDFilterL(CCamera::CCameraAdvancedSettings::TNDFilter aFilter) = 0;      // slot 3
};

#ifdef PCAM_TARGET_N8
// r125-n8：彻底删除 12MP 档 → N8 5–9MP 进选档/降级
static bool n8CaptureSizeOk(const QSize &s)
{
    if (!s.isValid()) return false;
    const qint64 a = (qint64)s.width() * s.height();
    return a >= 5000000 && a <= 9000000;   // r125-n8：N8 可用 5–9MP
}
#endif

void CamEngine::onPowered(int serial)
{
    WD("onPowered: info/sizes/settings");
    if (serial != m_openSerial) return;   // 旧一代相机的异步事件：不得作用于新相机
    if (!d->cam || m_state != Opening || d->prepare.current(serial)) return;
    CCamera *cam = d->cam;
    TCameraInfo ci; cam->CameraInfo(ci);
    d->fmt = (ci.iImageFormatsSupported & CCamera::EFormatExif) ? CCamera::EFormatExif : CCamera::EFormatJpeg;
    if (optFormat) d->fmt = (CCamera::TFormat)optFormat;
    if (d->uo) GLOG(QString("USAGEORIENT after power-on: current=0x%1").arg((uint)d->uo->CameraUsageOrientation(), 0, 16));
    m_flashModes = (unsigned)ci.iFlashModesSupported;
    m_wbModes = (unsigned)ci.iWhiteBalanceModesSupported;
    m_sceneModes = (unsigned)ci.iExposureModesSupported;
    m_maxZoom = ci.iMaxDigitalZoom;
    GLOG(QString("INFO sizes=%1 formats=0x%2 options=0x%3 flash=0x%4 wb=0x%5 exposure=0x%6 maxDigitalZoom=%7")
         .arg(ci.iNumImageSizesSupported).arg((uint)ci.iImageFormatsSupported, 0, 16).arg((uint)ci.iOptionsSupported, 0, 16)
         .arg(m_flashModes, 0, 16).arg(m_wbModes, 0, 16).arg(m_sceneModes, 0, 16).arg(m_maxZoom));

    m_sizes.clear(); m_sizeIdx.clear();
    QStringList l;
    for (int i = 0; i < ci.iNumImageSizesSupported && i < 64; i++) {
        TSize s(0, 0); cam->EnumerateCaptureSizes(s, i, d->fmt);
        if (s.iWidth <= 0 || s.iHeight <= 0) continue;
        m_sizes << QSize(s.iWidth, s.iHeight); m_sizeIdx << i;
        l << QString("%1:%2x%3").arg(i).arg(s.iWidth).arg(s.iHeight);
    }
    GLOG("SIZES " + l.join(" "));
    if (m_sizes.isEmpty()) { fail("no capture sizes", KErrNotSupported); return; }

    // advanced settings + image processing (both optional)
    TRAPD(ea, d->adv = CCamera::CCameraAdvancedSettings::NewL(*cam));
    if (ea != KErrNone) { d->adv = 0; GLOG("AdvancedSettings NewL " + errName(ea)); }
    TRAPD(ei, d->ip = CCamera::CCameraImageProcessing::NewL(*cam));
    if (ei != KErrNone) { d->ip = 0; GLOG("ImageProcessing NewL " + errName(ei)); }
    // ---- r122-N8：设备能力探测（N8 上可能缺项；808 全部照旧）
    m_adjMask = 0; m_ndSupported = false; m_hasAf = false;
    if (d->ip) {
        RArray<TUid> st; TInt est = KErrNone;
        TRAP(est, d->ip->GetSupportedTransformationsL(st));
        if (est == KErrNone) {
            QStringList sl;
            for (TInt i = 0; i < st.Count(); i++) {
                const TUid u = st[i];
                sl << QString("0x%1").arg((uint)u.iUid, 0, 16);
                if (u == KUidECamEventImageProcessingAdjustBrightness) m_adjMask |= 1;
                else if (u == KUidECamEventImageProcessingAdjustContrast) m_adjMask |= 2;
                else if (u == KUidECamEventImageProcessingAdjustSaturation) m_adjMask |= 4;
            }
            GLOG(QString("IMAGEPROC supports err=%1 n=%2 [%3] -> mask=%4").arg(errName(est)).arg(st.Count()).arg(sl.join(" ")).arg(m_adjMask));
        } else GLOG(QString("IMAGEPROC supports FAILED %1").arg(errName(est)));
        st.Close();
    } else GLOG("IMAGEPROC absent -> adjust mask=0");
#ifdef PCAM_TARGET_N8
    m_ndSupported = false;   // r122-N8：N8 不碰 808 的 Gos 私有 ND 接口（0x2003E147），ND 行隐藏
    GLOG("ND interface: skipped on N8 build (no 808 Gos private ND)");
#else
    {
        MGosCameraAdvancedSettings5 *nd = static_cast<MGosCameraAdvancedSettings5 *>(cam->CustomInterface(KGosAdvSettings5Uid));
        m_ndSupported = (nd != 0);
        if (nd) { TUint ndsup = 0; TRAPD(en, nd->GetSupportedNDFilterL(ndsup));
                  GLOG(QString("ND interface present=1 supported=0x%1 err=%2").arg(ndsup, 0, 16).arg(errName(en))); }
        else GLOG("ND interface present=0 -> ND hidden");
    }
#endif
    TRAPD(ero, d->roi = CCamera::CCameraROI::NewL(*cam));
    if (ero != KErrNone) { d->roi = 0; GLOG("ROI NewL " + errName(ero)); }
    else if (d->roi) {
        const TUint32 rs = d->roi->SupportedROISettings();
        GLOG(QString("ROI supported=0x%1 (focus=%2)").arg((uint)rs, 0, 16).arg((rs & CCamera::CCameraROI::EFocusROISupported) ? 1 : 0));
        if (rs & CCamera::CCameraROI::EFocusROISupported) GLOG(QString("ROI maxfocus=%1").arg(d->roi->MaxNumberOfROIs(CCamera::CCameraROI::TROIInfo::EROIFocus)));
        if (!(rs & CCamera::CCameraROI::EFocusROISupported)) { delete d->roi; d->roi = 0; GLOG("ROI focus not supported"); }
    }
    if (d->adv) GLOG(QString("AF area supported=0x%1 current=%2").arg(d->adv->SupportedAutoFocusAreas()).arg((int)d->adv->AutoFocusArea()));
    m_isoRates.clear(); m_evSteps.clear(); m_focusRanges = 0;
    if (d->adv) {
        RArray<TInt> a;
        TRAPD(e1, d->adv->GetSupportedIsoRatesL(a));
        if (e1 == KErrNone) for (TInt i = 0; i < a.Count(); i++) m_isoRates << a[i];
        a.Reset();
        TValueInfo vi = ENotActive;
        TRAPD(e2, d->adv->GetExposureCompensationStepsL(a, vi));
        if (e2 == KErrNone) for (TInt i = 0; i < a.Count(); i++) m_evSteps << a[i];
        a.Close();
        m_focusRanges = (unsigned)d->adv->SupportedFocusRanges();
        if (d->adv->SupportedFocusModes() & CCamera::CCameraAdvancedSettings::EFocusModeAuto)
            d->adv->SetFocusMode(CCamera::CCameraAdvancedSettings::EFocusModeAuto);
        m_focusModes = d->adv->SupportedFocusModes();
        { TInt sup = 0; TRAPD(es, d->adv->GetSupportedAFAssistantLightL(sup)); m_afLightSup = es == KErrNone ? sup : -1;
          GLOG(QString("ADV focusModes=0x%1 SupportedAFAssistantLight=0x%2 (%3) current=%4").arg(m_focusModes, 0, 16).arg((uint)sup, 0, 16).arg(errName(es)).arg(afLightReadback())); }
        GLOG(QString("ADV iso=%1 (%2) evSteps=%3 (%4) focusRanges=0x%5 afTypes=0x%6 flashAdv=0x%7")
             .arg(m_isoRates.size()).arg(errName(e1)).arg(m_evSteps.size()).arg(errName(e2))
             .arg(m_focusRanges, 0, 16).arg((uint)d->adv->SupportedAutoFocusTypes(), 0, 16)
             .arg((uint)d->adv->SupportedFlashModes(), 0, 16));
    }
    if (d->adv) m_hasAf = (d->adv->SupportedAutoFocusTypes() & CCamera::CCameraAdvancedSettings::EAutoFocusTypeSingle) != 0;   // r122-N8
    m_capsKnown = true;   // r122-N8：能力已探测完（窗口用它决定左栏是否按能力收缩）
    GLOG(QString("CAPS r122-N8 af=%1 afTypes=0x%2 adjMask=%3 nd=%4").arg(m_hasAf ? 1 : 0)
         .arg(d->adv ? (uint)d->adv->SupportedAutoFocusTypes() : 0u, 0, 16).arg(m_adjMask).arg(m_ndSupported ? 1 : 0));

    // choose the size: exact match, else the largest
    int pick = -1; qint64 best = 0;
    for (int i = 0; i < m_sizes.size(); i++) {
#ifdef PCAM_TARGET_N8
        if (!n8CaptureSizeOk(m_sizes[i])) continue;   // N8 5–9MP
#endif
        if (m_want.isValid() && m_sizes[i] == m_want) { pick = i; break; }
        qint64 a = (qint64)m_sizes[i].width() * m_sizes[i].height();
        if (a > best) { best = a; pick = i; }
    }
#ifdef PCAM_TARGET_N8
    if (pick < 0) { fail("no N8 5-9MP capture size", KErrNotSupported); return; }
#endif

    applyAll();
    if (d->uo && optAutoRot >= 0) {
        TRAPD(er, d->uo->SetAutomaticStillRotationL(optAutoRot ? ETrue : EFalse));
        GLOG(QString("SetAutomaticStillRotationL(%1) -> %2").arg(optAutoRot).arg(errName(er)));
    }
    if (optBurst > 0 && d->adv) {
        d->adv->SetDriveMode(CCamera::CCameraAdvancedSettings::EDriveModeBurst);
        d->adv->SetBurstImages(optBurst);
        GLOG(QString("DRIVE burst n=%1 (readback mode 0x%2 n %3)").arg(optBurst).arg((uint)d->adv->DriveMode(), 0, 16).arg(d->adv->BurstImages()));
    }
    if (optSizeIdx >= 0) {          // forced raw index: make it a list entry even if it enumerated as 0x0
        int at = m_sizeIdx.indexOf(optSizeIdx);
        if (at < 0) { TSize s(0, 0); cam->EnumerateCaptureSizes(s, optSizeIdx, d->fmt); m_sizes << QSize(s.iWidth, s.iHeight); m_sizeIdx << optSizeIdx; at = m_sizes.size() - 1; }
        pick = at;
        GLOG(QString("forced sizeidx %1 -> %2x%3").arg(optSizeIdx).arg(m_sizes[at].width()).arg(m_sizes[at].height()));
    }
#ifdef PCAM_TARGET_N8
    if (pick >= 0 && !n8CaptureSizeOk(m_sizes[pick])) { fail("N8 forced sizeidx is not 5-9MP", KErrNotSupported); return; }
#endif
    if (optPrepareAfterVf && optVf && !m_vfPaused) startVf();   // v47：保留页面暂停意图，不在静态页起VF

    // prepare (before the viewfinder). On failure walk down to smaller sizes.
    QList<int> order; order << pick;
    for (int i = 0; i < m_sizes.size(); i++) {
#ifdef PCAM_TARGET_N8
        if (i != pick && n8CaptureSizeOk(m_sizes[i])) order << i;
#else
        if (i != pick) order << i;
#endif
    }
    d->prepare.begin(serial, order, KErrGeneral);
    continuePrepare();
}

void CamEngine::continuePrepare()
{
    // Never spin a nested Qt event loop from an ECam setup callback. A close
    // or loss stops the timer, clears the plan and releases the camera.
    if (!d->cam || m_state != Opening || !d->prepare.current(m_openSerial)) return;
    CCamera *cam = d->cam;
    int used = -1;
    while (d->prepare.index() >= 0) {
        const int i = d->prepare.index();
        WD("onPowered: PrepareImageCaptureL");
        TRAPD(pe, cam->PrepareImageCaptureL(d->fmt, m_sizeIdx[i]));
        WD("onPowered: PrepareImageCaptureL returned");
        GLOG(QString("PREPARE %1x%2 idx %3 try %4 -> %5").arg(m_sizes[i].width()).arg(m_sizes[i].height())
             .arg(m_sizeIdx[i]).arg(d->prepare.attempt()).arg(errName(pe)));
        if (pe == KErrNone) { used = i; break; }
        const bool temporary = (pe == KErrNotReady || pe == KErrInUse);
        d->prepare.failed(pe, temporary);
        if (temporary) {
            d->prepareTimer->start(500);
            return;
        }
    }
    if (used < 0) { fail("prepare", d->prepare.lastError()); return; }
    d->prepare.reset();
    m_capSize = m_sizes[used];
    TRAP_IGNORE(cam->SetJpegQuality(m_jpegq));
    GLOG(QString("JPEG quality set %1 -> %2").arg(m_jpegq).arg(cam->JpegQuality()));
    m_vfStalled = false;
    if (optVf && !m_vfPaused) { startVf(); m_vfLastProgress = d->vfProgress(); m_vfRestarts = 0; d->vfTimer->start(); }   // v47：paused意图跨teardown不清
    // 尝试启用相机快照：拍照瞬间给一张 480×360 JPEG 小图（实际拍摄像素，不是取景帧）；不支持则安静跳过
    if (!d->snap && d->cam) {
        TRAPD(es, d->snap = CCamera::CCameraSnapshot::NewL(*d->cam));
        if (es == KErrNone && d->snap) {
            const TUint32 sf = d->snap->SupportedFormats();
            GLOG(QString("SNAPSHOT supported formats=0x%1").arg((uint)sf, 0, 16));
            if (sf & CCamera::EFormatJpeg) {
                TRAPD(ep, d->snap->PrepareSnapshotL(CCamera::EFormatJpeg, TSize(480, 360), ETrue));
                if (ep == KErrNone) { d->snap->StartSnapshot(); GLOG(QString("SNAPSHOT started jpeg 480x360 active=%1").arg(d->snap->IsSnapshotActive() ? 1 : 0)); }
                else { GLOG("SNAPSHOT prepare failed " + errName(ep)); delete d->snap; d->snap = 0; }
            } else { GLOG("SNAPSHOT jpeg format unsupported"); delete d->snap; d->snap = 0; }
        } else { d->snap = 0; GLOG("SNAPSHOT NewL failed " + errName(es)); }
    }

    d->openTimer->stop();
    WD("onPowered: -> Ready");
emitFocusInfo();   // v54：Ready时同步一次对焦信息
    emitReadyInfo();   // v57：Ready时把能力快照发给UI
    setState(Ready);
    WD("onPowered done");
}

bool CamEngine::startVf()
{
    if (!d->cam || m_vfPaused) return false;   // v47：任何路径暂停中都不能恢复取景器

    if (d->cam->ViewFinderActive()) return true;
    // match the viewfinder aspect to the capture aspect
    int w = vfRequest.width(), h = vfRequest.height();
    if (m_capSize.isValid()) {
        int hh = w * m_capSize.height() / m_capSize.width();
        if (hh <= h) h = hh; else w = h * m_capSize.width() / m_capSize.height();
    }
    TSize s(w & ~1, h & ~1);
    if (optDirect && directWindow && directRect.isValid()) {
        // ΔCam: the viewfinder goes straight to the display (ECam + GCE surface behind our translucent window): no frame
        // copies, no Qt repaint per frame. The rect keeps the capture aspect inside directRect.
        CCoeEnv *env = CCoeEnv::Static();
        QRect r = directRect;
        if (m_capSize.isValid()) {
            int rw = r.width(), rh = rw * m_capSize.height() / m_capSize.width();
            if (rh > r.height()) { rh = r.height(); rw = rh * m_capSize.width() / m_capSize.height(); }
            r = QRect(r.left() + (r.width() - rw) / 2, r.top() + (r.height() - rh) / 2, rw, rh);
        }
        TRect tr(r.left(), r.top(), r.left() + r.width(), r.top() + r.height());
        WD("StartViewFinderDirectL");
        TRAPD(ed, d->cam->StartViewFinderDirectL(env->WsSession(), *env->ScreenDevice(), *(RWindowBase *)directWindow, tr));
        WD("StartViewFinderDirectL returned");
        GLOG(QString("VF start DIRECT rect %1,%2 %3x%4 -> %5 (screen rect back %6,%7 %8x%9)").arg(r.left()).arg(r.top()).arg(r.width()).arg(r.height())
             .arg(errName(ed)).arg(tr.iTl.iX).arg(tr.iTl.iY).arg(tr.Width()).arg(tr.Height()));
        if (ed == KErrNone) { m_vfDirect = true; m_directShown = QRect(tr.iTl.iX, tr.iTl.iY, tr.Width(), tr.Height()); return true; }
        GLOG("VF direct refused - falling back to bitmaps for this run");
        optDirect = false;
    }
    m_vfDirect = false;
    d->vfRate.reset();
    WD("StartViewFinderBitmapsL");
    TRAPD(e, d->cam->StartViewFinderBitmapsL(s));
    WD("StartViewFinderBitmapsL returned");
    GLOG(QString("VF start bitmaps req %1x%2 -> %3x%4 : %5").arg(w).arg(h).arg(s.iWidth).arg(s.iHeight).arg(errName(e)));
    return e == KErrNone;
}

void CamEngine::afterCapture()
{
    if (!d->cam || m_state != Ready) return;
    WD("afterCapture: ViewFinderActive");
    if (optVf && !m_vfPaused && !d->gated && !d->cam->ViewFinderActive()) {
        GLOG("VF inactive after capture - restarting");
        if (!startVf() && !d->resumeRetried) {
            d->resumeRetried = true;
            d->resumeTimer->start(300);
        }
    }
    WD("afterCapture done");
}

// ------------------------------------------------------------------------------------------ settings
void CamEngine::applyAll()
{
    setFlash(m_flash); setWb(m_wb); setScene(m_scene); setIso(m_iso); setEv(m_ev);
    setFocusRange(m_focusRange);
    const int zoom = d->zoomPreset >= 0 ? d->zoomPreset : m_zoom;
    d->zoomPreset = -1;
    setZoom(zoom);
    setImageAdjust(m_bright, m_contrast, m_sat);
    if (m_afLight >= 0) setAfLight(m_afLight);
}

void CamEngine::setIso(int iso)
{
    m_iso = iso;
    if (!d->cam || !d->adv) return;
    TInt e = KErrNone;
    WD("SetISORateL");
    if (iso > 0) { TRAP(e, d->adv->SetISORateL(CCamera::CCameraAdvancedSettings::EISOManual, iso)); }
    else { TRAP(e, d->adv->SetISORateL(CCamera::CCameraAdvancedSettings::EISOAutoUnPrioritised, 0)); }
    GLOG(QString("SET iso %1 -> %2").arg(iso).arg(errName(e)));
}

void CamEngine::setEv(int step)
{
    m_ev = step;
    if (!d->cam || !d->adv) return;
    WD("SetExposureCompensationStep");
    d->adv->SetExposureCompensationStep(step);
    WD("after SetExposureCompensationStep");
    m_evClock.restart();
    GLOG(QString("SET ev %1 (readback %2)").arg(step).arg(d->adv->ExposureCompensationStep()));
}

int CamEngine::msSinceEv() const
{
    return (int)m_evClock.elapsed();
}

void CamEngine::setWb(int wb)
{
    m_wb = wb;
    if (!d->cam) return;
    WD("SetWhiteBalanceL");
    TRAPD(e, d->cam->SetWhiteBalanceL((CCamera::TWhiteBalance)wb));
    GLOG(QString("SET wb 0x%1 -> %2 (readback 0x%3)").arg(wb, 0, 16).arg(errName(e)).arg((uint)d->cam->WhiteBalance(), 0, 16));
}

void CamEngine::setFlash(int flash)
{
    m_flash = flash;
    if (!d->cam) return;
    WD("SetFlashL");
    TRAPD(e, d->cam->SetFlashL((CCamera::TFlash)flash));
    GLOG(QString("SET flash 0x%1 -> %2 (readback 0x%3)").arg(flash, 0, 16).arg(errName(e)).arg((uint)d->cam->Flash(), 0, 16));
}

void CamEngine::setScene(int scene)
{
    m_scene = scene;
    if (!d->cam) return;
    WD("SetExposureL");
    TRAPD(e, d->cam->SetExposureL((CCamera::TExposure)scene));
    GLOG(QString("SET scene 0x%1 -> %2 (readback 0x%3)").arg(scene, 0, 16).arg(errName(e)).arg((uint)d->cam->Exposure(), 0, 16));
}

void CamEngine::setFocusRange(int range)
{
    if (range != 0 && m_focusRanges && !(m_focusRanges & (unsigned)range)) { GLOG(QString("SET focusRange 0x%1 skipped (not supported; focusRanges=0x%2)").arg(range, 0, 16).arg(m_focusRanges, 0, 16)); return; }   // r125-n8：N8 不支持 0x08 → 不下发
    m_focusRange = range;
    if (!d->cam || !d->adv) return;
    if (!m_hasAf) return;   // r122-N8：无 AF 不发焦段设置
    WD("SetFocusRange");
    d->adv->SetFocusRange((CCamera::CCameraAdvancedSettings::TFocusRange)range);
    GLOG(QString("SET focusRange 0x%1").arg(range, 0, 16));
}

int CamEngine::setZoom(int z, int *applied)
{
    if (applied) *applied = -1;
    if (!d->cam) return KErrNotReady;
    if (z < 0) z = 0;
    if (m_maxZoom <= 0) {
        m_zoom = 0;
        if (applied) *applied = 0;
        return z == 0 ? KErrNone : KErrNotSupported;
    }
    if (z > m_maxZoom) z = m_maxZoom;
    WD("SetDigitalZoomFactorL");
    TRAPD(e, d->cam->SetDigitalZoomFactorL(z));
    if (e != KErrNone) {
        // No readback on the normal drag path, no retry. Never cache a rejected target.
        const int actual = m_state == Ready ? d->cam->DigitalZoomFactor() : -1;
        if (actual >= 0 && actual <= m_maxZoom) {
            m_zoom = actual;
            if (applied) *applied = actual;
        }
        GLOG(QString("SET zoom %1 -> %2 read=%3").arg(z).arg(errName(e)).arg(actual));
        return e;
    }
    m_zoom = z;
    if (applied) *applied = z;
    return KErrNone;
}

void CamEngine::setJpegQuality(int qv)
{
    m_jpegq = qv;
    if (!d->cam || (m_state != Ready)) return;
    TRAP_IGNORE(d->cam->SetJpegQuality(qv));
    GLOG(QString("SET jpegq %1 (readback %2)").arg(qv).arg(d->cam->JpegQuality()));
}

void CamEngine::setImageAdjust(int brightness, int contrast, int saturation)
{
    m_bright = brightness; m_contrast = contrast; m_sat = saturation;
    if (!d->cam || !d->ip) return;
    WD("SetTransformationValue (cap-gated)");
    // r122-N8：只下发 GetSupportedTransformationsL 确认支持的项（808 三项齐全时与原来完全一致）
    if (m_adjMask & 1) d->ip->SetTransformationValue(KUidECamEventImageProcessingAdjustBrightness, brightness);
    if (m_adjMask & 2) d->ip->SetTransformationValue(KUidECamEventImageProcessingAdjustContrast, contrast);
    if (m_adjMask & 4) d->ip->SetTransformationValue(KUidECamEventImageProcessingAdjustSaturation, saturation);
    GLOG(QString("SET imageAdjust bright=%1 contrast=%2 sat=%3 mask=%4").arg(brightness).arg(contrast).arg(saturation).arg(m_adjMask));
}

void CamEngine::setAfLight(int mode)
{
    m_afLight = mode;
    if (!d->cam || !d->adv || mode < 0) return;
    if (!m_hasAf) return;   // r122-N8：无 AF 的设备不碰辅助灯
    WD("SetAFAssistantLightL");
    TRAPD(e, d->adv->SetAFAssistantLightL((CCamera::CCameraAdvancedSettings::TAFAssistantLight)mode));
    GLOG(QString("SET afLight %1 -> %2 (readback %3)").arg(mode).arg(errName(e)).arg(afLightReadback()));
}

// ------------------------------------------------------------------------------------------ AF / capture
// r29：触摸对焦 —— 把对焦区域设到用户点的位置（CCameraROI，坐标=可见取景区域 [0,0..refW-1,refH-1]）
void CamEngine::setFocusPoint(int x, int y, int refW, int refH)
{
    if (!m_hasAf || !d->roi || refW <= 0 || refH <= 0) return;   // r122-N8：无 AF 不设 ROI
    const int cx = qBound(0, x, refW - 1), cy = qBound(0, y, refH - 1);
    // v10：搬运官方 cxengine 0x14bec 的 Cxe point-ROI：矩形就是左上 (x,y) 的 1×1 点框，不传自定义大框、不随变焦缩框。
    CCamera::CCameraROI::TROIInfo info;
    info.iRectangle = TRect(TPoint(cx, cy), TPoint(cx + 1, cy + 1));
    info.iReferenceSize = TSize(refW, refH);   // 官方用取景显示尺寸(如640x360/480x360)
    info.iPriority = 0;
    info.iType = CCamera::CCameraROI::TROIInfo::EROIFocus;
    TRAPD(er, d->roi->ResetROIsL(CCamera::CCameraROI::TROIInfo::EROIFocus));
    if (er != KErrNone) { GLOG(QString("FOCUS AREA reset failed -> skip SetROI (%1)").arg(errName(er))); return; }
    TRAPD(e, d->roi->SetROIL(info));
    GLOG(QString("FOCUS AREA point x=%1 y=%2 ref=%3x%4 rect=1x1 (official Cxe ROI) -> %5").arg(cx).arg(cy).arg(refW).arg(refH).arg(errName(e)));
}

void CamEngine::resetFocusPoint()
{
    if (!d->roi) return;
    TRAPD(e, d->roi->ResetROIsL(CCamera::CCameraROI::TROIInfo::EROIFocus));
    GLOG(QString("FOCUS AREA reset -> %1").arg(errName(e)));
}

void CamEngine::emitFocusInfo()
{
    emit focusInfo(focusMode(), focusDistance());
}

void CamEngine::emitFrameReady()
{
    if (m_frameNotifyPending.testAndSetAcquire(0, 1)) {
        // 成功占用单飞名额后：把“当前写槽”浅引用给 m_frame/信号（不拷贝像素），UI消费完才会再放行下一帧；
        // 随后轮换写槽，下一帧写到独立槽，UI持有的旧槽不会被 scanLine() 修改，避免每帧隐式 detach 分配/深拷贝。
        try {
            m_frame = m_frameRing[m_frameWriteSlot];
            m_frameWriteSlot = (m_frameWriteSlot + 1) % 3;
            emit frameReady(m_frame);
        } catch (...) {
            // A failed queued notification has no UI acknowledgement.
            m_frameNotifyPending.fetchAndStoreRelease(0);
        }
    }   // v64：UI未处理上一帧就不再排新帧（写槽保持不动，期间新帧只覆盖未共享的同一写槽）
}

void CamEngine::emitReadyInfo()
{
    QString sizes, iso, ev;
    for (int i = 0; i < m_sizes.size(); i++) sizes += QString("%1x%2;").arg(m_sizes[i].width()).arg(m_sizes[i].height());
    for (int i = 0; i < m_isoRates.size(); i++) iso += QString::number(m_isoRates[i]) + ",";
    for (int i = 0; i < m_evSteps.size(); i++) ev += QString::number(m_evSteps[i]) + ",";
    emit readyInfo(sizes, iso, ev, m_maxZoom, (int)m_flashModes, (int)m_wbModes, (int)m_sceneModes, (int)m_focusRanges, m_focusModes, m_afLightSup, QString("%1x%2").arg(m_capSize.width()).arg(m_capSize.height()), m_vfDirect ? 1 : 0);
    emit n8Caps(m_hasAf ? 1 : 0, m_ndSupported ? 1 : 0, (int)m_adjMask, m_capsKnown ? 1 : 0);   // v59
}

void CamEngine::startAf()
{
    const int attempt = ++m_afAttemptId;
    emit afAttemptChanged(attempt);   // v69：代次一递增就送UI，提前失败/无AF分支也不会漏；必须在相机调用前入队
    if (!m_hasAf) { m_afPending = false; d->afTimer->stop(); emit afDone(false, attempt); return; }   // r122-N8 + v85：无AF不得伪造成功绿框，按失败结束
    if (!d->cam || !d->adv || m_state != Ready) { m_afPending = false; if (d->afTimer) d->afTimer->stop(); emitFocusInfo();   // v54/v85：早退也停旧定时器，防迟到重复afDone
        emit afDone(false, attempt); return; }
    m_afPending = true;
    m_afContinuous = false;
    m_afCafCandidate = false;
    m_afPendingAttempt = attempt;
    m_afStartMs = QDateTime::currentMSecsSinceEpoch();
    d->afTimer->start(4000);
    WD("SetAutoFocusType(Single)");
    d->adv->SetAutoFocusType(CCamera::CCameraAdvancedSettings::EAutoFocusTypeSingle);
    WD("after SetAutoFocusType(Single)");
    GLOG("AF start");
}

// r34：混合对焦第 2 步 —— 切到 Continuous（AF Servo）。设置 AF 类型本身就会开始对焦（同 Single 的做法）
void CamEngine::startAfContinuous()
{
    const int attempt = ++m_afAttemptId;
    emit afAttemptChanged(attempt);   // v69：代次一递增就送UI，提前失败/无AF分支也不会漏；必须在相机调用前入队
    if (!m_hasAf) { m_afPending = false; d->afTimer->stop(); emit afDone(false, attempt); return; }   // r122-N8 + v85：无AF不得伪造成功绿框，按失败结束
    if (!d->cam || !d->adv || m_state != Ready) { m_afPending = false; if (d->afTimer) d->afTimer->stop(); emitFocusInfo();   // v54/v85：早退也停旧定时器，防迟到重复afDone
        emit afDone(false, attempt); return; }
    m_afPending = true;
    m_afContinuous = true;
    m_afCafCandidate = false;
    m_afPendingAttempt = attempt;
    m_afStartMs = QDateTime::currentMSecsSinceEpoch();
    d->afTimer->start(1500);      // v5 CAF：1.5s 内无 OptimalFocus → 当失败，先 Off 再交给下一级
    d->adv->SetAutoFocusType(CCamera::CCameraAdvancedSettings::EAutoFocusTypeContinuous);
    GLOG("AF start (continuous)");
}

void CamEngine::cancelAf()
{
    // v5：先清状态/停表/作废旧代，即使相机已部分 teardown 也不能留下 pending
    m_afPending = false;
    m_afContinuous = false;
    m_afCafCandidate = false;
    ++m_afAttemptId;   // v3.2：取消 → 旧代作废（旧 afDone 代次与窗口当前不符）
    emit afAttemptChanged(m_afAttemptId);   // v69：取消代次立即送UI
    if (d->afTimer) d->afTimer->stop();
    if (!d->cam || !d->adv) return;
    if (!m_hasAf) return;   // r122-N8：无 AF 不发 Off
    WD("SetAutoFocusType(Off)");
    if (m_state == Ready) d->adv->SetAutoFocusType(CCamera::CCameraAdvancedSettings::EAutoFocusTypeOff);
    WD("after SetAutoFocusType(Off)");
}

void CamEngine::onAfTimeout()
{
    WD("onAfTimeout");
    if (!m_afPending) return;
    if (m_afContinuous && m_afCafCandidate) {
        // v6：400ms 候选窗到点且期间无 -12104/取消 → 确认 CAF 稳定成功；先 Off 再 emit（attemptId 不变）
        m_afPending = false; m_afContinuous = false; m_afCafCandidate = false;
        if (m_state == Ready && d->adv) {
            d->adv->SetAutoFocusType(CCamera::CCameraAdvancedSettings::EAutoFocusTypeOff);
            GLOG(QString("AF CAF confirm -> Off readback=0x%1").arg((int)d->adv->AutoFocusType(), 0, 16));
        }
        GLOG(QString("AF CAF confirmed stable after 400ms attempt=%1").arg(m_afPendingAttempt));
        emitFocusInfo();   // v54
        emit afDone(true, m_afPendingAttempt);
        return;
    }
    m_afPending = false;
    const bool wasCaf = m_afContinuous;
    m_afContinuous = false; m_afCafCandidate = false;
    if (d->cam && d->adv && m_state == Ready) {
        // 审计修复：Single 超时也先 Off 再 emit，避免固件“已是 Single 再设 Single 不重新触发扫描”导致后续连续 4s 超时
        d->adv->SetAutoFocusType(CCamera::CCameraAdvancedSettings::EAutoFocusTypeOff);
        GLOG(QString("AF %1 timeout -> Off readback=0x%2").arg(wasCaf ? "CAF" : "Single").arg((int)d->adv->AutoFocusType(), 0, 16));
    }
    GLOG(QString("AF timeout (no OptimalFocus event; CAF=%1) attempt=%2").arg(wasCaf ? 1 : 0).arg(m_afPendingAttempt));
    emitFocusInfo();   // v54
        emit afDone(false, m_afPendingAttempt);
}

bool CamEngine::capture(const QString &path, int exifOrientation)
{
    if (!d->cam || m_state != Ready) return false;
    ++m_captureSerial;               // 新拍照代次：拍照前自增，本次 ImageBufferReady 的新 writer 拿到新值；旧 writer 结果作废
    m_captureOrient = (exifOrientation >= 1 && exifOrientation <= 8) ? exifOrientation : 1;
    d->resumeTimer->stop();  // a pending viewfinder retry belongs to the previous shot
    d->capPath = path;
    d->captureCancelled = false;
    d->bufferSeen = false;
    d->capClock.start();
    setState(Capturing);
    d->capTimer->start(45000);
    GLOG(QString("CAPTURE start %1x%2 -> %3").arg(m_capSize.width()).arg(m_capSize.height()).arg(path));
    GLOG(QString("CAPTURE orient exif=%1").arg(m_captureOrient));
    WD("CaptureImage");
    if (d->snap && !d->snap->IsSnapshotActive()) { TRAP_IGNORE(d->snap->StartSnapshot()); GLOG("SNAPSHOT start ensured before capture"); }
    d->cam->CaptureImage();
    WD("after CaptureImage");
    return true;
}

void CamEngine::onCaptureTimeout()
{
    WD("onCaptureTimeout");
    if (m_state != Capturing || !d->cam) return;
    ++m_captureSerial;               // 超时作废：迟到缓冲区已被 captureCancelled 闸住，这里再作废在途 writer 的回调
    GLOG("CAPTURE timeout 45 s - cancelling");
    m_hasNextEv = false;
    d->captureCancelled = true;          // 取消后忽略迟到的 ImageBufferReady
    d->cam->CancelCaptureImage();
    // v83：超时不再先 setState(Ready)/afterCapture()（避免用户抢拍，旧相机缓冲冒充新照）。
    // 先通知UI超时（仍保持Capturing），然后在同一相机线程调用栈内立刻 close+open 强制重建；旧相机/旧缓冲彻底作废后才对UI发布Closed/Opening。
    emit captured(d->capPath, 0, KErrTimedOut, 45000);
    const QSize keep = m_capSize;
    GLOG(QString("CAPTURE timeout rebuild camera keep=%1x%2").arg(keep.width()).arg(keep.height()));
    close();   // teardown sees captureCancelled=true -> skip duplicate KErrCancel
    open(keep);
}

void CamEngine::rebuildAfterCaptureTimeout()
{
    // 只在超时后仍保持 Ready（没有新拍摄接手）时重建；正常拍照完全不经过这里。
    if (m_state != Ready) return;
    const QSize keep = m_capSize;
    GLOG(QString("CAPTURE timeout rebuild camera keep=%1x%2").arg(keep.width()).arg(keep.height()));
    close();
    open(keep);
}

// v56：UI 线程只向这里发命令；本方法在相机线程内执行，按序调用原相机操作，不改变参数与顺序。
void CamEngine::camCmd(int op, int a, int b, int c, int d, const QString &s)
{
    switch (op) {
    case CmdOpen: vfRequest = QSize(c, d); open(QSize(a, b)); break;   // v60：取景尺寸随open命令同队列传递
    case CmdClose: close(); break;
    case CmdSetIso: setIso(a); break;
    case CmdSetEv: setEv(a); break;
    case CmdSetWb: setWb(a); break;
    case CmdSetFlash: setFlash(a); break;
    case CmdSetScene: setScene(a); break;
    case CmdSetFocusRange: setFocusRange(a); break;
    case CmdSetZoom: {
        // The UI sends its settings before CmdOpen. Only a preset, never a stale drag,
        // may be staged while closed. Every command completes with exactly one receipt.
        if (!b && !this->d->cam) this->d->zoomPreset = qMax(0, a);
        int applied = -1;
        const int status = setZoom(a, &applied);
        emit zoomApplied(a, applied, status, b);
        break;
    }
    case CmdSetJpegQuality: setJpegQuality(a); break;
    case CmdSetImageAdjust: setImageAdjust(a, b, c); break;
    case CmdSetAfLight: setAfLight(a); break;
    case CmdSetFocusMode: setFocusMode(a); break;
    case CmdSetFocusDistance: setFocusDistance(a); break;
    case CmdStartAf: startAf(); break;
    case CmdStartAfContinuous: startAfContinuous(); break;
    case CmdCancelAf: cancelAf(); break;
    case CmdSetFocusPoint: setFocusPoint(a, b, c, d); break;
    case CmdResetFocusPoint: resetFocusPoint(); break;
    case CmdSetVfPaused: setVfPaused(a != 0); break;
    case CmdCapture: if (!capture(s, a)) emit captured(s, 0, KErrNotReady, 0); break;   // v74：拒绝时走原失败回调，避免界面已进冲洗页却永远等不到结果
    case CmdNdSet: { const int e = ndSet(a); GLOG(QString("CMD ndSet 0x%1 -> %2").arg(a, 0, 16).arg(errName(e))); break; }
    case CmdDisableBaselineLevers: optOrientOverride = false; optUsageOrient = false; optUseCaseHint = false; break;
    default: GLOG(QString("CAMCMD unknown op=%1").arg(op)); break;
    }
}

QString CamEngine::ndQuery()
{
    if (!d->cam || m_state != Ready) return "camera not ready";
    MGosCameraAdvancedSettings5 *nd = static_cast<MGosCameraAdvancedSettings5 *>(d->cam->CustomInterface(KGosAdvSettings5Uid));
    if (!nd) return "present=0";
    TUint sup = 0; CCamera::CCameraAdvancedSettings::TNDFilter cur = CCamera::CCameraAdvancedSettings::ENDFilterNone;
    TRAPD(e1, nd->GetSupportedNDFilterL(sup));
    TRAPD(e2, nd->GetNDFilterL(cur));
    return QString("present=1 supported=0x%1 (%2) current=0x%3 (%4)").arg(sup, 0, 16).arg(errName(e1)).arg((uint)cur, 0, 16).arg(errName(e2));
}

int CamEngine::ndSet(int mode)
{
    if (!d->cam || m_state != Ready) return KErrNotReady;
    MGosCameraAdvancedSettings5 *nd = static_cast<MGosCameraAdvancedSettings5 *>(d->cam->CustomInterface(KGosAdvSettings5Uid));
    if (!nd) return KErrNotSupported;
    TRAPD(e, nd->SetNDFilterL((CCamera::CCameraAdvancedSettings::TNDFilter)mode));
    GLOG(QString("SET nd 0x%1 -> %2").arg(mode, 0, 16).arg(errName(e)));
    return e;
}

// ------------------------------------------------------------------------------------------ v0.6 probes / manual controls
static QString arr(const RArray<TInt> &a, int max = 40)
{
    QStringList l;
    for (TInt i = 0; i < a.Count() && i < max; i++) l << QString::number(a[i]);
    if (a.Count() > max) l << QString("... (%1)").arg(a.Count());
    return l.join(",");
}

void CamEngine::probe()
{
    if (!d->cam || !d->adv || m_state != Ready) { GLOG("PROBE skipped: camera not ready"); return; }
    CCamera::CCameraAdvancedSettings *a = d->adv;
    GLOG(QString("MF probe SupportedFocusModes=0x%1 FocusMode=0x%2 SupportedFocusRanges=0x%3 FocusRange=0x%4")
         .arg((uint)a->SupportedFocusModes(), 0, 16).arg((uint)a->FocusMode(), 0, 16)
         .arg((uint)a->SupportedFocusRanges(), 0, 16).arg((uint)a->FocusRange(), 0, 16));
    GLOG(QString("MF probe FocusDistance=%1 MinFocalLength=%2 AFtypes=0x%3 AFtype=0x%4 AFareas=0x%5 AFlock=%6")
         .arg(a->FocusDistance()).arg(a->GetMinFocalLength()).arg((uint)a->SupportedAutoFocusTypes(), 0, 16)
         .arg((uint)a->AutoFocusType(), 0, 16).arg((uint)a->SupportedAutoFocusAreas(), 0, 16).arg((int)a->AutoFocusLockOn()));
    {
        RArray<TInt> s; TValueInfo vi = ENotActive;
        TRAPD(e, a->GetCurrentFocusModeStepsL(s, vi));
        GLOG(QString("MF probe GetCurrentFocusModeStepsL -> %1 info=%2 n=%3: %4").arg(errName(e)).arg((int)vi).arg(s.Count()).arg(arr(s)));
        s.Close();
        TInt mn = 0, cur = 0, mx = 0;
        TRAPD(e2, a->GetFocalLengthInfoL(mn, cur, mx));
        GLOG(QString("MF probe GetFocalLengthInfoL -> %1 min=%2 cur=%3 max=%4").arg(errName(e2)).arg(mn).arg(cur).arg(mx));
    }
    GLOG(QString("PROBE SupportedExposureModes=0x%1 ExposureMode=0x%2 metering=0x%3 drive=0x%4 bracketModes=0x%5 bracketParams=0x%6 bracketSteps=0x%7 stabil=0x%8")
         .arg((uint)a->SupportedExposureModes(), 0, 16).arg((uint)a->ExposureMode(), 0, 16).arg((uint)a->SupportedMeteringModes(), 0, 16)
         .arg((uint)a->SupportedDriveModes(), 0, 16).arg((uint)a->SupportedBracketModes(), 0, 16).arg((uint)a->SupportedBracketParameters(), 0, 16)
         .arg((uint)a->SupportedBracketSteps(), 0, 16).arg((uint)a->SupportedStabilizationModes(), 0, 16));
    {
        RArray<TInt> s; TValueInfo vi = ENotActive;
        TRAPD(e, a->GetShutterSpeedsL(s, vi));
        GLOG(QString("PROBE GetShutterSpeedsL -> %1 info=%2 n=%3: %4").arg(errName(e)).arg((int)vi).arg(s.Count()).arg(arr(s)));
        s.Reset(); vi = ENotActive;
        TRAPD(e2, a->GetAperturesL(s, vi));
        GLOG(QString("PROBE GetAperturesL -> %1 info=%2 n=%3: %4").arg(errName(e2)).arg((int)vi).arg(s.Count()).arg(arr(s)));
        s.Reset(); vi = ENotActive;
        TRAPD(e3, a->GetExposureCompensationStepsL(s, vi));
        GLOG(QString("PROBE evSteps -> %1 info=%2 n=%3: %4").arg(errName(e3)).arg((int)vi).arg(s.Count()).arg(arr(s)));
        s.Reset();
        TRAPD(e4, a->GetSupportedIsoRatesL(s));
        GLOG(QString("PROBE isoRates -> %1 n=%2: %3").arg(errName(e4)).arg(s.Count()).arg(arr(s)));
        s.Close();
        TInt types = 0;
        TRAPD(e5, a->GetSupportedISORateTypeL(types));
        GLOG(QString("PROBE isoRateTypes -> %1 0x%2").arg(errName(e5)).arg((uint)types, 0, 16));
    }
    {
        TInt sup = 0; CCamera::CCameraAdvancedSettings::TAFAssistantLight cur = CCamera::CCameraAdvancedSettings::EAFAssistantLightOff;
        TRAPD(e, a->GetSupportedAFAssistantLightL(sup));
        TRAPD(e2, a->GetAFAssistantLightL(cur));
        GLOG(QString("PROBE SupportedAFAssistantLight -> %1 0x%2 ; current -> %3 0x%4").arg(errName(e)).arg((uint)sup, 0, 16).arg(errName(e2)).arg((uint)cur, 0, 16));
    }
    GLOG("PROBE now: " + expInfo());
}

QString CamEngine::expInfo()
{
    if (!d->cam || !d->adv) return "camera closed";
    CCamera::CCameraAdvancedSettings *a = d->adv;
    CCamera::CCameraAdvancedSettings::TISORateType t = CCamera::CCameraAdvancedSettings::EISONone; TInt par = 0, rate = 0;
    TRAPD(e, a->GetISORateL(t, par, rate));
    return QString("shutter=%1 iso=%2 isoL=(%3 type 0x%4 param %5 rate %6) evStep=%7 aperture=%8 expMode=0x%9 aeLock=%10 focusMode=0x%11 focusDist=%12 focusRange=0x%13")
            .arg(a->ShutterSpeed()).arg(a->IsoRate()).arg(e).arg((uint)t, 0, 16).arg(par).arg(rate)
            .arg(a->ExposureCompensationStep()).arg(a->Aperture()).arg((uint)a->ExposureMode(), 0, 16).arg((int)a->ExposureLockOn())
            .arg((uint)a->FocusMode(), 0, 16).arg(a->FocusDistance()).arg((uint)a->FocusRange(), 0, 16);
}

void CamEngine::setFocusMode(int mode)
{
    if (mode != 0 && m_focusModes && !(m_focusModes & mode)) { GLOG(QString("SET focusMode 0x%1 skipped (not supported; focusModes=0x%2)").arg(mode, 0, 16).arg(m_focusModes, 0, 16)); return; }   // r125-n8：N8 只有 Auto(0x1)，不下发 Manual(4)
    if (!d->cam || !d->adv) return;
    if (!m_hasAf) return;   // r122-N8：无 AF 不切 FocusMode
    d->adv->SetFocusMode((CCamera::CCameraAdvancedSettings::TFocusMode)mode);
    GLOG(QString("SET focusMode 0x%1 (readback 0x%2)").arg(mode, 0, 16).arg((uint)d->adv->FocusMode(), 0, 16));
}

void CamEngine::setFocusDistance(int dist)
{
    if (!d->cam || !d->adv) return;
    d->adv->SetFocusDistance(dist);
}

int CamEngine::focusDistance()
{
    return (d->cam && d->adv) ? d->adv->FocusDistance() : -1;
}

int CamEngine::focusMode() const
{
    return (d->cam && d->adv) ? (int)d->adv->FocusMode() : -1;
}

void CamEngine::setShutter(int v)
{
    if (!d->cam || !d->adv) return;
    d->adv->SetShutterSpeed(v);
    GLOG(QString("SET shutter %1 (readback %2)").arg(v).arg(d->adv->ShutterSpeed()));
}

void CamEngine::setExposureMode(int v)
{
    if (!d->cam || !d->adv) return;
    d->adv->SetExposureMode((CCamera::TExposure)v);
    GLOG(QString("SET exposureMode 0x%1 (readback 0x%2)").arg(v, 0, 16).arg((uint)d->adv->ExposureMode(), 0, 16));
}

void CamEngine::setAeLock(int on)
{
    if (!d->cam || !d->adv) return;
    d->adv->SetExposureLockOn(on ? ETrue : EFalse);
    GLOG(QString("SET aeLock %1 (readback %2)").arg(on).arg((int)d->adv->ExposureLockOn()));
}

int CamEngine::afLightReadback()
{
    if (!d->cam || !d->adv) return -18;
    CCamera::CCameraAdvancedSettings::TAFAssistantLight cur = CCamera::CCameraAdvancedSettings::EAFAssistantLightOff;
    TRAPD(e, d->adv->GetAFAssistantLightL(cur));
    return e != KErrNone ? e : (int)cur;
}
