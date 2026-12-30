#include "galleryphoto_p.h"
#include "galleryjpeg_p.h"
// ================================================================ construction / settings
// 全屏大图/缩略图后台解码线程（QThread：本 SDK 无 QtConcurrent；解码在子线程完成，UI 永不阻塞）

// EColor16MU stores B,G,R,unused. The original and EXIF transpose share one
// pass. Both buffers are already allocated. The caller owns the heap lock.
static bool galleryCopyRgb(const uchar *src,int stride,int w,int h,int orientation,
                           QRgb *dst,int pitch,const QAtomicInt *stop)
{
    const bool transpose=orientation>=5 && orientation<=8;
    const bool flipX=orientation==2 || orientation==3 || orientation==6 || orientation==7;
    const bool flipY=orientation==3 || orientation==4 || orientation==7 || orientation==8;
    if (!src || !dst || w<=0 || h<=0 || stride/4<w || pitch<(transpose?h:w)) return false;
    if (transpose) {
        // Read small tiles and write adjacent pixels. Strided framebuffer
        // stores otherwise force the CPU to revisit a cache line per pixel.
        const int dx=flipX ? -stride : stride;
        for (int row=0;row<w;row+=16) {
            if (stop && int(*stop)) return false;
            const int bottom=qMin(row+16,w);
            for (int col=0;col<h;col+=16) {
                const int n=qMin(16,h-col);
                const int start=(flipX ? h-1-col : col)*stride;
                for (int y=row;y<bottom;++y) {
                    const uchar *p=src+start+4*(flipY ? w-1-y : y);
                    QRgb *out=dst+y*pitch+col;
                    for (int k=0;k<n;++k)
                        out[k]=*reinterpret_cast<const QRgb*>(p+k*dx) | 0xff000000u;
                }
            }
        }
    } else {
        for (int y=0;y<h;++y) {
            if (!(y&15) && stop && int(*stop)) return false;
            const QRgb *p=reinterpret_cast<const QRgb*>(src+(flipY?h-1-y:y)*stride);
            QRgb *out=dst+y*pitch;
            for (int x=0;x<w;++x) out[x]=p[flipX?w-1-x:x] | 0xff000000u;
        }
    }
    return true;
}
#ifdef Q_OS_SYMBIAN
#include "gosclock.h"
#include <imageconversion.h>
#include <icl/icl_propertyuids.h>
#include <icl/imagecodecdata.h>
#include <IclExtJpegApi.h>
#include <icl/imageconversionextension.h>
#include <fbs.h>
#ifdef Q_OS_SYMBIAN
#include <coecntrl.h>
#endif
#include <e32base.h>
// Timeouts belong to one conversion. Rail, grid and viewer create distinct
// decoder instances. A failed thumbnail must never disable the viewer.
static TInt galleryConvert(CImageDecoder *dec,CFbsBitmap *bmp,const QAtomicInt *stop)
{
    if (stop && int(*stop)) return KErrCancel;
    RTimer timer;
    const TInt err=timer.CreateLocal();
    if (err!=KErrNone) return err; // no Convert without a watchdog
    GosClock elapsed; elapsed.start();
    TRequestStatus st;
    dec->Convert(&st,*bmp);
    TInt result=KErrNone;
    // Allow ordinary 4.19 s photos to finish. Also cap the poll count
    // independently of the platform clock. A completion wins a timer race.
    for (int tick=1; ; ++tick) {
        TRequestStatus wake;
        timer.After(wake,50000);
        User::WaitForRequest(st,wake);
        if (st!=KRequestPending) {
            // Account for the second signal even at the deadline.
            if (wake==KRequestPending) timer.Cancel();
            User::WaitForRequest(wake);
            result=st.Int(); break;
        }
        const bool stopped=stop && int(*stop);
        if (stopped || tick>=90 || elapsed.elapsed()>=4500 || wake.Int()!=KErrNone) {
            result=stopped ? KErrCancel : (wake.Int()!=KErrNone ? wake.Int() : KErrTimedOut);
            if (result==KErrTimedOut) GLOG("GAL ICL timeout -> cancel");
            // Both request statuses and the bitmap must outlive cancellation.
            dec->Cancel();
            User::WaitForRequest(st);
            break;
        }
    }
    timer.Close();
    return result;
}
// An extended decoder may be absent even when an ordinary ICL plugin
// advertises hardware JPEG. Only open an implementation by its exact UID.
static CImageDecoder *galleryHardware(RFs &fs,const TDesC &name,CImageDecoder::TOptions opt,
                                     TInt &error)
{
    CImageDecoder *decoder=0;
    const TUid keys[]={KImageTypeJPGUid,KUidHwCodec};
    RUidDataArray matches;
    TRAP(error,CImageDecoder::GetInterfaceImplementationsL(keys,2,matches));
    if (error==KErrNone) {
        error=KErrNotFound;
        for(int i=0;i<matches.Count() && i<4 && !decoder;++i) {
            const TUid uid=matches[i];
            if (uid.iUid==0) continue;
            TRAP(error,decoder=CImageDecoder::FileNewL(fs,name,opt,KImageTypeJPGUid,KNullUid,uid));
            if (decoder && decoder->ImplementationUid().iUid!=uid.iUid) {
                delete decoder;decoder=0;error=KErrNotFound;
            }
        }
    }
    matches.Close();
    return decoder;
}

// ICL does not report its consumed position. An ordinary EOI can be
// checked before Convert. A possible trailer goes through Qt, which
// knows the actual end. Retry an exclusive open once after ICL closes.
static int galleryJpegTail(const QString &path)
{
    try {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return -1;
        return jpegReadEnded(file,file.size()) ? 1 : 0;
    } catch (...) { return -1; }
}

static QImage symbianNativeJpegDecode(const QString &path,const QSize &target,int *errOut,
    int *stageOut,int pixelLimit,const QAtomicInt *stop,
    bool grid,int orientation,bool trace,bool original,GalleryPause &pause,PcamPhotoRegion *region,
    bool jpeg,bool &noRetry)
{
    QImage out; int stage=0, route=0;
    GosClock clock;
    qint64 opened=0, converted=0;
    if (trace) clock.start();
    if ((stop && int(*stop)) || target.width() <= 0 || target.height() <= 0) return out;
    QString npath = path; npath.replace('/', '\\');   // 2026-12-25：Symbian RFs/CImageDecoder要反斜杠路径；Qt QString路径是'/'，原生找不到文件会返回KErrNotFound(-1)
    RFs fs; if (fs.Connect() != KErrNone) return out;
    const TInt fbsConn = RFbsSession::Connect(fs);   // 2026-12-25：QThread没有主线程FBS会话，必须先连接RFbsSession，否则CFbsBitmap::Create报-34(KErrNoMemory)
    // Only the ICL bitmap paths require FBS. The direct JPEG path writes
    // into a QImage and can still use the file server on its own.
    const bool haveFbs=fbsConn==KErrNone;
    CImageDecoder *dec = 0; CFbsBitmap *bmp = 0; TInt err = KErrNone;
    const bool photo=trace && !grid;
    const bool full=photo && original;
    // FrameClaim already accounts for both the bitmap and the output.
    const bool tight=photo && !PcamPhotoPixels::room(16*1048576);
    const TPtrC name((const TText*)npath.utf16());
    const CImageDecoder::TOptions opt=CImageDecoder::EOptionAlwaysThread;
    TInt hw=KErrNotFound,registry=KErrNotFound;
    stage=1;
    if (haveFbs && !tight && !(stop && int(*stop))) {
        TRAP(hw,dec=CExtJpegDecoder::FileNewL(CExtJpegDecoder::EHwImplementation,fs,name,opt));
        if (dec) route=2;
        if (!dec && full && !(stop && int(*stop))) {
            dec=galleryHardware(fs,name,opt,registry);
            if (dec) route=8;
        }
    }
    if (full && !haveFbs) {
        GLOG(QString("GAL FBS connect err=%1, skip ICL").arg(fbsConn));
    } else if (full) {
        GLOG(QString("GAL hardware ext=%1 registry=%2 uid=%3 tight=%4")
             .arg(hw).arg(registry).arg(dec?dec->ImplementationUid().iUid:0).arg(tight?1:0));
    }
    // Qt has already checked the raw size. A supported baseline stream
    // needs neither a second software codec open nor a system bitmap.
    if (full && (haveFbs || jpeg) && !dec && !(stop && int(*stop))) {
        stage=7;
        opened=clock.elapsed();
        qint64 waitMs=0,bytes=0,cpuMs=-1;
        TTimeIntervalMicroSeconds before,after;
        const TInt cpuStart=RThread().GetCpuTime(before);
        out=GalleryJpeg::decode(fs,name,target.width(),target.height(),orientation,stop,waitMs,bytes,pause,region,&noRetry);
        pause.end();
        if (cpuStart==KErrNone && RThread().GetCpuTime(after)==KErrNone && after.Int64()>=before.Int64())
            cpuMs=(after.Int64()-before.Int64())/1000;
        GLOG(QString("GAL direct full ok=%1 openMs=%2 jpegMs=%3 cpuMs=%4 waitMs=%5 bytes=%6 stop=%7")
             .arg(out.isNull()?0:1).arg(opened).arg(clock.elapsed()-opened).arg(cpuMs)
             .arg(waitMs).arg(bytes).arg(stop && int(*stop)?1:0));
    }
    const int tail=haveFbs && out.isNull() && photo && jpeg && !tight && !noRetry &&
        !(stop && int(*stop)) ? galleryJpegTail(path) : 1;
    if (stop && int(*stop)) err=KErrCancel;
    else if (noRetry || !tail) err=KErrGeneral;
    else if (out.isNull() && !haveFbs) err=fbsConn;
    else if (out.isNull() && tight) err=KErrNoMemory;
    else if (out.isNull()) {
    TRAP(err, {
        if (!dec) {
            stage=2;
            TRAP_IGNORE(dec=CExtJpegDecoder::FileNewL(CExtJpegDecoder::ESwImplementation,fs,name,opt));
            if (dec) route=4;
        }
        if (!dec) { stage=21; dec=CImageDecoder::FileNewL(fs,name,opt); route=6; }
        if (!dec) User::Leave(KErrNotFound);
        stage=3;
        const TFrameInfo &fi = dec->FrameInfo(0);
        TSize orig = fi.iFrameSizeInPixels;
        if (orig.iWidth <= 0 || orig.iHeight <= 0) orig = fi.iOverallSizeInPixels;
        if (orig.iWidth <= 0 || orig.iHeight <= 0) User::Leave(KErrGeneral);
        stage = 4;
        const TInt rf = dec->ReductionFactor(orig, TSize(target.width(), target.height()));
        TSize reduced(0, 0);
        User::LeaveIfError(dec->ReducedSize(orig, rf, reduced));
        if (reduced.iWidth <= 0 || reduced.iHeight <= 0) reduced = orig;
        if (pixelLimit > 0 && (qint64)reduced.iWidth * reduced.iHeight > pixelLimit) User::Leave(KErrTooBig);
        // For a grid underfill use the next DCT step only inside the existing tile pixel cap.
        if (grid && pixelLimit > 0 && rf > 0 && (reduced.iWidth < target.width() || reduced.iHeight < target.height())) {
            TSize larger(0,0);
            if (dec->ReducedSize(orig, rf - 1, larger) == KErrNone && larger.iWidth > 0 && larger.iHeight > 0 &&
                (qint64)larger.iWidth * larger.iHeight <= pixelLimit &&
                (qint64)larger.iWidth * larger.iHeight <= 420000) reduced = larger;
        }

        // Never publish a reduction below the photo request. Grid and
        // rail retain their own independent thumbnail rules.
        if (photo && (reduced.iWidth<target.width() || reduced.iHeight<target.height())) {
            if (!full || orig.iWidth!=target.width() || orig.iHeight!=target.height()) User::Leave(KErrTooBig);
            reduced=orig;
        }
        if (stop && int(*stop)) User::Leave(KErrCancel);
        {
            bmp = new(ELeave) CFbsBitmap();
            stage = 5;
            User::LeaveIfError(bmp->Create(reduced, EColor16MU));
            stage=6;
            if (trace) {
                opened=clock.elapsed();
                GLOG(QString("GAL ICL convert route=%1 size=%2x%3 openMs=%4")
                     .arg(route).arg(reduced.iWidth).arg(reduced.iHeight).arg(opened));
            }
            const TInt status=galleryConvert(dec,bmp,stop);
            if (trace) converted=clock.elapsed();
            User::LeaveIfError(status);
        }
    });
    }
    if (errOut) *errOut = err; if (stageOut) *stageOut = stage;
    if (err!=KErrNone) out=QImage();
    if (err == KErrNone && bmp && !(stop && int(*stop))) {
        const TSize sz = bmp->SizeInPixels();
        // Complete allocations before locking the bitmap. Even on allocation
        // failure release the decoder, bitmap and both native sessions below.
        const bool turn=orientation>=5 && orientation<=8;
        try { out = QImage(turn?sz.iHeight:sz.iWidth,turn?sz.iWidth:sz.iHeight,QImage::Format_RGB32); }
        catch (...) { out = QImage(); }
        if (!out.isNull()) {
            QRgb *dst=reinterpret_cast<QRgb*>(out.bits());
            const int pitch=out.bytesPerLine()/4;
            bmp->LockHeap(true);
            const TUint8 *base = (const TUint8*)bmp->DataAddress();
            const int stride = bmp->DataStride();
            const bool copied=galleryCopyRgb(base,stride,sz.iWidth,sz.iHeight,orientation,dst,pitch,stop);
            bmp->UnlockHeap(true);
            if (!copied || (stop && int(*stop))) out = QImage();
        }
    }
    delete bmp; delete dec; if (haveFbs) RFbsSession::Disconnect(); fs.Close();
    if (tail<0 && !out.isNull() && galleryJpegTail(path)!=1) {
        out=QImage();
        if (errOut) *errOut=KErrGeneral;
    }
    if (trace && stage==6)
        GLOG(QString("GAL ICL route=%1 err=%2 openMs=%3 convertMs=%4 copyCloseMs=%5")
            .arg(route).arg(err).arg(opened).arg(converted-opened).arg(clock.elapsed()-converted));
    return out;
}
#endif

// Old preview derivatives are only referenced for deletion and cleanup.
static QString galPreviewCacheDir() { return HP("E:/Pcam/previewcache"); }


// 冲图只处理当前照片。先分块读入压缩数据，解码期间不占用原片、成片或 .nr0 的文件句柄。
// 对比原片走与定稿相同的 Qt JPEG 解码，避免额外的系统整图位图和等待原生 Convert。
// 素材库仍沿用独立的原生解码流程。
// Qt JPEG 先解到 1/1、1/2、1/4 或 1/8，再缩到请求尺寸。预算按实际中间图和两个目标帧检查。
static QSize devZoomQtTarget(const QSize &raw, QSize request, qint64 budget)
{
    if (raw.isEmpty() || request.isEmpty() || budget <= 0) return QSize();
    for (int div = 1; div <= 8; div *= 2) {
        const int w = raw.width() / div, h = raw.height() / div;
        if (!w || !h) return QSize();
        if (request.width() > w || request.height() > h)
            request = QSize(w, h);
        if (div < 8 && raw.width() / request.width() >= div*2 &&
                       raw.height() / request.height() >= div*2) continue;
        const qint64 decoded = (qint64)((raw.width()+div-1)/div) * ((raw.height()+div-1)/div);
        const qint64 scaled = (qint64)request.width() * request.height();
        if (decoded * 4 + scaled * 8 <= budget) return request;
    }
    return QSize();
}

// 两机堆上限同为 256 MiB。JPEG 按窗口读取，另给系统、解码行缓冲和编码器留余量。
static qint64 devZoomBudget(qint64 available, qint64 allocated, qint64 bytes, bool writing)
{
    const qint64 mb = Q_INT64_C(1048576);
    const qint64 left = qMin(available, 256 * mb - allocated) - bytes - (writing ? 72 : 24) * mb;
    return qMax<qint64>(0, qMin<qint64>(90 * mb, left));
}

static bool devZoomFullSize(const QSize &size, qint64 budget)
{
    const qint64 n = (qint64)size.width() * size.height();
    // 不缩放、不旋转，一张 RGB32。仅用于与冲图同一尺寸范围的 JPEG。
    return !size.isEmpty() && n <= Q_INT64_C(12000000) && n * 4 <= budget;
}

// A single worker owns the handle and one 64 KiB read-through window. Qt JPEG may seek
// back after probing the header. Never expose a QFile to the plug-in or let it bypass stop.
class DevZoomStream : public QIODevice
{
public:
    DevZoomStream(QFile &file, qint64 length, const QAtomicInt &stop, QAtomicInt &closed)
        : m_file(file), m_length(length), m_stop(stop), m_closed(closed),
          m_first(0), m_count(0), m_bad(false) {}
    bool start() {
        m_cache.resize((int)qMin<qint64>(65536, m_length));
        return QIODevice::open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }
    qint64 size() const { return m_length; }
    bool seek(qint64 offset) {
        return !cancelled() && !m_bad && offset >= 0 && offset <= m_length && QIODevice::seek(offset);
    }
    bool failed() const { return m_bad; }

    // Compare the capture receipt in the same read window as the JPEG.
    // Small files have one sample. Large files have the first and last 1 KiB.
    bool sameCapture(const QByteArray &sample,bool head) {
        if (sample.isEmpty()) return true;
        const int n=jpegSampleEdge(m_length);
        if (m_length==n) return !head || peek(n)==sample;
        if (sample.size()!=2*n) return false;
        return head ? peek(n)==sample.left(n) :
            (seek(m_length-n) && read(n)==sample.right(n));
    }
    // Follow marker lengths rather than assuming APP1 must be in the first block.
    // Give jpegmeta only the first EXIF segment, even for unusually large JPEG headers.
    int orientation() {
        char h[4];
        if (read(h, 2) != 2 || (uchar)h[0] != 0xff || (uchar)h[1] != 0xd8) return 1;
        while (pos() + 4 <= m_length && !cancelled()) {
            if (read(h, 4) != 4 || (uchar)h[0] != 0xff) break;
            const int marker = (uchar)h[1];
            if (marker == 0xda || marker == 0xd9) break;
            if (marker == 0xff || marker == 1 || (marker >= 0xd0 && marker <= 0xd8)) {
                if (!seek(pos() - (marker == 0xff ? 3 : 2))) break;
                continue;
            }
            const int len = (int)(uchar)h[2] * 256 + (uchar)h[3];
            if (len < 2 || pos() + len - 2 > m_length) break;
            if (marker == 0xe1 && len >= 8) {
                QByteArray exif(len + 4, '\0');
                exif[0] = char(0xff); exif[1] = char(0xd8);
                memcpy(exif.data() + 2, h, 4);
                if (read(exif.data() + 6, len - 2) != len - 2) break;
                if (!memcmp(exif.constData() + 6, "Exif\0\0", 6)) return jpegExifOrientation(exif);
            } else if (!seek(pos() + len - 2)) break;
        }
        return 1;
    }
protected:
    qint64 readData(char *dst, qint64 length) {
        if (cancelled() || m_bad) return -1;
        qint64 at = pos(), done = 0;
        const qint64 wanted = qMin(length, m_length - at);
        while (done < wanted) {
            if (cancelled()) return -1;
            if (at < m_first || at >= m_first + m_count) {
                m_first = at; m_count = 0;
                if (m_file.pos() != at && !m_file.seek(at)) { m_bad = true; return -1; }
                const int block = (int)qMin<qint64>(m_cache.size(), m_length - at);
                while (m_count < block) {
                    const int got = (int)m_file.read(m_cache.data() + m_count, block - m_count);
                    if (cancelled()) return -1;
                    if (got <= 0 || m_file.error() != QFile::NoError) { m_bad = true; return -1; }
                    m_count += got;
                }
            }
            const int n = (int)qMin(wanted - done, m_first + m_count - at);
            memcpy(dst + done, m_cache.constData() + (int)(at - m_first), n);
            done += n; at += n;
        }
        return done;
    }
    qint64 writeData(const char *, qint64) { return -1; }
private:
    bool cancelled() {
        if (!int(m_stop)) return false;
        if (m_file.isOpen()) m_file.close();
        m_closed.fetchAndStoreRelease(1);
        return true;
    }
    QFile &m_file;
    qint64 m_length;
    const QAtomicInt &m_stop;
    QAtomicInt &m_closed;
    QByteArray m_cache;
    qint64 m_first;
    int m_count;
    bool m_bad;
};

class DevZoomDec : public QThread
{
public:
    DevZoomDec(const QString &path, int mult, bool original = false, bool writing = false, bool flushing = false, const QSize &upgrade = QSize())
        : m_path(path), m_mult(mult), m_original(original), m_writing(writing), m_flushing(writing && flushing), m_stop(0), m_closed(0),
          m_orientation(1), m_native(false), m_upgrade(upgrade) {}
    void expectOriginal(const QString &stamp,const QByteArray &sample) {
        m_expected=stamp; m_sample=sample;
    }
    QString originalStamp() const { return m_origin; }
    QSize pendingNative() const { return m_pendingNative; }
    bool writing() const { return m_writing; }
    bool nativeSize() const { return m_native; }
    QSize sourceSize() const { return m_sourceSize; }
    void requestStop() { m_stop.fetchAndStoreRelease(1); }
    bool stopped() const { return int(m_stop) != 0; }
    bool reading() const { return int(m_closed) == 0 && isRunning(); }
    QImage image() const { return m_image; }
    int orientation() const { return m_orientation; }
protected:
    void run()
    {
        // Only the opportunistic overlap can yield to another large read.
        // The regular post-commit path must always remain available.
        try {
            const QString key=m_original && (m_mult>=4 || !m_expected.isEmpty()) ?
                PcamPhotoPixels::fileStamp(m_path) : QString();
            if (!m_expected.isEmpty() && key!=m_expected) {
                GLOG("DEV zoom rejected changed capture");
            } else if (m_writing) {
                PcamResources::LargeRead permit(PcamResources::ExtraDetail);
                if (permit.granted()) { PcamResources::Active hi(PcamResources::Detail); decode(); }
            } else {
                PcamResources::Active hi(PcamResources::Detail);
                decode();
            }
            if (!stopped() && !key.isEmpty()) {
                if (key!=PcamPhotoPixels::fileStamp(m_path)) requestStop();
                else if (m_mult>=4 && m_native && PcamPhotoPixels::room(72*1048576)) m_origin=key;
            }
        } catch (...) { m_image = QImage(); }
        m_closed.fetchAndStoreRelease(1);
        if (stopped()) m_image = QImage();
    }
private:
    QString m_path, m_origin, m_expected;
    QByteArray m_sample;
    int m_mult;
    bool m_original, m_writing, m_flushing;
    QAtomicInt m_stop, m_closed;
    int m_orientation;
    bool m_native;
    QSize m_sourceSize, m_upgrade, m_pendingNative;
    QImage m_image;

    qint64 memoryBudget(qint64 bytes) const
    {
        // No compressed file-sized allocation. The temporary APP1 is gone before pixel allocation.
        // Keep 72 MiB while encoding, 32 MiB while writing already-allocated bytes, 24 MiB idle.
        const qint64 windowBytes = qMin<qint64>(65536, bytes) + ((m_flushing || !m_upgrade.isEmpty()) ? 8 * 1048576 : 0);
#ifdef Q_OS_SYMBIAN
        qint64 qtBudget = Q_INT64_C(16777216);
        TInt biggest = 0, ram = 0, allocated = 0;
        const TInt heap = User::Available(biggest);
        User::AllocSize(allocated);
        if (HAL::Get(HALData::EMemoryRAMFree, ram) == KErrNone && ram >= 0 && allocated > 0) {
            // Yield only extra reads during save. The regular post-commit
            // full-size read keeps the same budget, target and retry path.
            const qint64 pending=m_writing ? qint64(PcamResources::plannedKiB())*1024 : 0;
            qtBudget = devZoomBudget((qint64)qMax(0, (int)heap) + ram, allocated, windowBytes+pending, m_writing && !m_flushing);
        } else if (!m_upgrade.isEmpty() || m_writing || bytes > 8 * 1024 * 1024) {
            GLOG(QString("DEV zoom defer memory query writing=%1 src=%2").arg(int(m_writing)).arg(bytes));
            return 0;
        }
#else
        const qint64 qtBudget = devZoomBudget(Q_INT64_C(268435456), 0, windowBytes, m_writing && !m_flushing);
#endif
        return qtBudget;
    }
    void decode()
    {
        if (stopped()) return;
        // One optional upgrade only. Check on this thread before opening the JPEG.
        // The preview stays resident. Reserve an extra 8 MiB above the idle floor.
        if (!m_upgrade.isEmpty() && !devZoomFullSize(m_upgrade, memoryBudget(65536))) return;
        QFile file(m_path);
        if (!file.open(QIODevice::ReadOnly)) return;
        const qint64 bytes = file.size();
        if (bytes < 4 || bytes > Q_INT64_C(25165824)) return;
#ifdef PCAM_TARGET_N8
        int cap = 3000000;
#else
        int cap = 6000000;
#endif
        const qint64 qtBudget = memoryBudget(bytes);
        if (qtBudget < 12 * 300000) {
            GLOG(QString("DEV zoom defer budget=%1 writing=%2 src=%3").arg(qtBudget).arg(int(m_writing)).arg(bytes));
            return;
        }
        cap = qMin(cap, (int)(qtBudget / 12));
        DevZoomStream input(file, bytes, m_stop, m_closed);
        if (!input.start() || !input.sameCapture(m_sample,true)) return;
        const int orient = input.orientation();
        if (stopped() || !input.seek(0)) return;
        QImageReader rd(&input, "JPEG");
        const QSize raw = rd.size();
        if (!raw.isValid() || raw.isEmpty() || (qint64)raw.width() * raw.height() > Q_INT64_C(12000000)) return;
        const int longSide = qMax(raw.width(), raw.height()), shortSide = qMin(raw.width(), raw.height());
        m_sourceSize = raw;
        if (stopped() || input.failed()) return;
        const bool fits = devZoomFullSize(raw, qtBudget);
        if (!m_upgrade.isEmpty() && (raw != m_upgrade || !fits)) return;
        if (m_writing && !fits) {
            GLOG(QString("DEV zoom defer budget=%1 writing=1 src=%2 need=%3")
                 .arg(qtBudget).arg(bytes).arg((qint64)raw.width() * raw.height() * 4));
            return;
        }
        if (m_original && m_mult >= 10 && fits) {
            // 最大档不再先限到 480×360 的整数倍，EXIF 由画笔在当前视区处理。
            // 解码器必须真的交回 JPEG 头声明的原尺寸，否则释放后走降档。
            {
                QImage full;
                if (stopped()) return;
                PcamResources::FrameClaim detailFrame(raw.width(),raw.height());
                try { full = rd.read(); } catch (...) { full = QImage(); }
                if (stopped() || input.failed()) return;
                if (!full.isNull() && full.size() == raw) {
                    if (!GalleryJpeg::complete(input,full,&m_stop) || input.failed() ||
                        !input.sameCapture(m_sample,false)) return;
                    m_orientation = orient; m_image = full; m_native = true;
                    return;
                }
            }
            if (m_writing || !m_upgrade.isEmpty()) return;
        }
        QSize target(longSide, shortSide);
        if (longSide > 480 * m_mult || shortSide > 360 * m_mult)
            target.scale(480 * m_mult, 360 * m_mult, Qt::KeepAspectRatio);
        if ((qint64)target.width() * target.height() > cap) {
            int low = 1, high = target.width();
            while (low < high) {
                const int mid = (low + high + 1) / 2;
                if ((qint64)mid * qMax(1, mid * shortSide / longSide) <= cap) low = mid;
                else high = mid - 1;
            }
            target = QSize(low, qMax(1, low * shortSide / longSide));
        }
        if (raw.height() > raw.width()) target.transpose();
        if (stopped() || target.isEmpty()) return;
        const QSize safeSize = devZoomQtTarget(raw, target, qtBudget);
        if (safeSize.isEmpty() || stopped()) return;
        if (!input.seek(0)) return;
        QImageReader fallback(&input, "JPEG");
        if (m_mult == 2) fallback.setQuality(49);
        fallback.setScaledSize(safeSize);
        PcamResources::FrameClaim scaledFrame(safeSize.width(),safeSize.height());
        QImage frame = fallback.read();
        if (stopped() || input.failed() || frame.isNull() || !jpegReadEnded(input) ||
            (qint64)frame.width() * frame.height() > cap || !input.sameCapture(m_sample,false)) return;
        m_native = safeSize == raw && frame.size() == raw;
        // 大图在绘制当前视区时才转方向，避免整幅旋转的第二份像素和停顿。
        if (orient != 1 && (qint64)frame.width() * frame.height() <= 3000000)
            frame = jpegOrientImage(frame, orient);
        else m_orientation = orient;
        if (!stopped()) {
            m_image = frame;
            if (m_original && m_mult >= 10 && !fits && !m_native && !frame.isNull())
                m_pendingNative = raw;
        }
    }
};

static QString railThumbCachePathFor(const QString &src);
static QString galThumbCachePathFor(const QString &src);
static QImage galThumbCacheLoad(const QString &stamp);
static void galThumbCacheStore(const QString &stamp, const QImage &im);

// Each optional task transfers ownership only when accepted. No queue,
// synchronous fallback or leaked shallow image when the pool is busy.
static void tryGalleryTask(QThreadPool &pool,QRunnable *job)
{
    if (!job) return;
    try { if (pool.tryStart(job)) return; } catch (...) {}
    delete job;
}

#include "gallerydecode_p.h"
#include "galleryindex_p.h"

// 当前首行、下一行、上一行、下两行，最多四行。超出者优先淘汰。
// 素材库的点击、可见行、缩略图预热和绘制共用同一个逻辑坐标系。
struct GalleryLayout {
    bool tall;
    int w, h, cols, cw, ch, stepX, stepY;
    explicit GalleryLayout(bool portrait) : tall(portrait), w(tall ? 360 : 640), h(tall ? 640 : 360),
        cols(tall ? 2 : 3), cw(tall ? 168 : 196), ch(tall ? 158 : 185),
        stepX(cw + (tall ? 8 : 16)), stepY(ch + 8) {}
    QRect screen() const { return QRect(0, 0, w, h); }
    QRect grid() const { return QRect(0, 46, w, h - 46); }
    QSize fit() const { return QSize(w - 40, h - 100); }
    int limit(int count) const { return qMax(0, (count + cols - 1) / cols * stepY + 44 - h); }
    // Both thumb and hitbox live in the logical grid, outside the photo area.
    // The track has no painted background and never takes a whole column of taps.
    int thumbTravel(int maximum) const {
        const int track=h-58;
        const int view=h-46;
        const qint64 total=qint64(view)+maximum;
        return maximum<=0 ? 0 : track-qMax(42,int((qint64(track)*view+total/2)/total));
    }
    QRect thumb(int maximum,int scroll) const {
        const int travel=thumbTravel(maximum);
        if (travel<=0) return QRect();
        const int offset=int((qint64(qBound(0,scroll,maximum))*travel+maximum/2)/maximum);
        return QRect(w-7,52+offset,6,h-58-travel);
    }
    bool thumbHit(const QPoint &pt,int maximum,int scroll) const {
        return maximum>0 && pt.x()>=w-14 && pt.x()<w &&
            thumb(maximum,scroll).adjusted(-7,-4,1,4).contains(pt);
    }
    int thumbPosition(int maximum,int origin,int dy) const {
        const int travel=thumbTravel(maximum);
        if (travel<=0) return 0;
        // Keep the unrounded press position. Tiny reversals on long lists
        // must not accumulate a row of drift or change the initial grip.
        const qint64 pos=qint64(origin)*travel+qint64(dy)*maximum;
        if (pos<=0) return 0;
        if (pos>=qint64(maximum)*travel) return maximum;
        return int((pos+travel/2)/travel);
    }
    int row(int scroll) const { return qMax(0, scroll / stepY); }
    int ahead() const { return tall ? 5 : 3; }   // 含首尾两行局部露出的最坏情况
    int rank(int index, int cur) const {
        const int d = index / cols - cur;
        if (tall) return d >= 0 && d < ahead() ? d : ahead() + qAbs(d);   // 当前 5 行优先于上一行
        return 2 * qAbs(d) - (d > 0 ? 1 : 0);
    }
    QRect cell(int i, int scroll) const {
        const int x = (w - cw - (cols - 1) * stepX) / 2 + (i % cols) * stepX;
        return QRect(x, 52 + (i / cols) * stepY - scroll, cw, ch);
    }
    QRect photo(const QRect &r) const {
        return tall ? QRect(r.x() + 6, r.y() + 23, 156, 104) : QRect(r.x() + 7, r.y() + 27, 182, 122);
    }
    QRect action(int off = 0) const { return QRect(w - 80, 6 - off, 72, 34); }
    int headerKey(const QPoint &p,int off,bool choosing) const {
        if (off>=46) return 0;
        if (action(off).contains(p)) return choosing ? 1 : 2;
        return !choosing && color(off).contains(p) ? 3 : 0;
    }
    bool actionAligned(const QPoint &down,const QPoint &up,int off,bool choosing,int pressed,bool arrows) const {
        const QRect back(0,-off,80,44);
        if (off<44 && back.contains(down)!=back.contains(up)) return false;
        if (arrows && (arrow(false).contains(down)!=arrow(false).contains(up) ||
                       arrow(true).contains(down)!=arrow(true).contains(up))) return false;
        return pressed==headerKey(up,off,choosing) && pressed==headerKey(down,off,choosing);
    }
    QRect color(int off = 0) const { return QRect(w - 194, 6 - off, 108, 34); }
    // A fresh press on a painted photo can navigate and zoom immediately.
    // Keep Delete outside this path. Both native and mouse taps use it.
    bool photoInput(const QPoint &p,int off,bool choosing) const {
        if (off>=46) return screen().contains(p); // header is fully off-screen
        return grid().contains(p) || (choosing ? action(off) : color(off)).contains(p);
    }
    QRect arrow(bool right) const {
        const int left = tall ? 6 : 36;
        return QRect(right ? w - left - 44 : left, h / 2 - 14, 44, 44);
    }
};

// Thumb keys include the same bounded source sample as the viewer.
// Rail requests use metadata on the UI thread. The worker adds the source sample.
static QString galThumbSrcPrefix(const QString &src)
{
    const QByteArray h = QCryptographicHash::hash(QFileInfo(src).absoluteFilePath().toUtf8(), QCryptographicHash::Sha1).toHex();
    return QString::fromLatin1(h.left(20));
}
static QString galThumbCacheDir() { return HP("E:/Pcam/thumbcache"); }
static QString railThumbCachePathFor(const QString &src)
{
    const QFileInfo fi(src); if (!fi.isFile()) return QString();
    return HP("E:/Pcam/railcache") + "/" + galThumbSrcPrefix(src) + "_rail_" + QString::number(fi.size()) + "_" + QString::number(fi.lastModified().toMSecsSinceEpoch()) + ".jpg";
}
static QString galThumbCachePathFor(const QString &src)
{
    QFileInfo fi(src);
    if (!fi.isFile()) return QString();
    return PcamPhoto::Frame::tileKey(galThumbCacheDir()+"/"+galThumbSrcPrefix(src),fi,
                                     PcamPhoto::Frame::readSample(src));
}
// A changed JPEG can have exactly the same name, size and timestamp.
// Invalidate the old tile using its own sample, not the new contents.
static QString galSampledTile(const QString &src,const QByteArray &sample)
{
    return PcamPhoto::Frame::tileKey(galThumbCacheDir()+"/"+galThumbSrcPrefix(src),QFileInfo(src),sample);
}
// Both callers hold the auxiliary storage permit and a committed receipt.
// Reject button-only images, drafts, replaced sources and existing cards.
static void cacheVerifiedGrid(const QString &dst,const QString &key,const QImage &card)
{
    if ((card.size()==QSize(512,384) || card.size()==QSize(384,512) ||
         card.size()==QSize(500,375) || card.size()==QSize(375,500)) &&
        !key.isEmpty() && !QFileInfo(key).isFile() &&
        key==galThumbCachePathFor(dst) && !PcamResources::cachePressure()) {
        galThumbCacheStore(key,card);
        if (!QFileInfo(dst).isFile()) QFile::remove(key);
        else if (QFileInfo(key).isFile()) GLOG("GAL saved verified grid tile");
    }
}
// Worker only. A button cache never feeds the grid, zoom, or a future save.
static void cacheSavedRail(const QString &dst,const QString &stamp,const QByteArray &sample,const QImage &card)
{
    PcamResources::Storage permit(PcamResources::Tile);
    if (!permit.granted() || sample.isEmpty() || stamp.isEmpty()) return;
    const QString key=galSampledTile(dst,sample);
    const QString rail=railThumbCachePathFor(dst);
    if (rail.isEmpty() || key.isEmpty() || PcamPhotoPixels::fileStamp(dst)!=dst+"|"+stamp || key!=galThumbCachePathFor(dst)) return;
    const QImage sq=GalDec::railSquare(card);
    if (!PcamResources::cachePressure() && GalDec::storeRail(GalDec::railFile(rail,key),sq))
        GLOG("RAIL saved verified button tile");
    if (!PcamResources::interruptSweep()) cacheVerifiedGrid(dst,key,card);
}

// The worker only receives small, upright cards after the keep choice.
// A busy pool, an immediate next shot or slow media cannot gate confirmation.
class KeptTiles : public QRunnable
{
public:
    PcamPhotoPixels shots[2];
    void run() {
        try {
            PcamResources::Storage permit(PcamResources::Tile);
            if (!permit.granted()) return;
            for (int i=0;i<2;++i) {
                if (PcamResources::cachePressure()) return;
                const PcamPhotoPixels &p=shots[i];
                if (!p.image.isNull()) cacheVerifiedGrid(p.path,p.stamp,p.image);
            }
        } catch (...) {}
    }
};

void PCamWindow::rememberSavedCard(const QString &dst,const QString &key,const QImage &card)
{
    if (m_galThumbs.size()>=12 && !m_galThumbs.contains(dst)) {
        const QString old=m_galThumbs.constBegin().key();
        m_galThumbs.remove(old); m_galThumbStamps.remove(old);
    }
    m_galThumbStamps.insert(dst,key);
    m_galThumbs.insert(dst,card);
    m_galQuickTiles.remove(dst);
}

void PCamWindow::cacheKeptShots(int choice,const QByteArray &outputSample)
{
    m_keptTiles.reset();
    if (!m_fg || !m_lutWorker) return;
    try {
        QScopedPointer<KeptTiles> task(new KeptTiles);
        if (!task) return;
        int count=0;
        for (int i=0;i<2;++i) {
            const bool raw=i==0;
            if (choice==(raw?1:2)) continue;
            PcamPhotoPixels &p=task->shots[i];
            p.image=m_lutWorker->shotCard(m_devPath,m_devRawStamp,m_devJobId,m_devOutNr,raw);
            if (p.image.isNull()) continue;
            p.path=raw?m_devPath:m_devOut;
            p.stamp=galSampledTile(p.path,raw?m_devRawSample:outputSample);
            if (p.stamp.isEmpty()) { p.image=QImage(); continue; }
            rememberSavedCard(p.path,p.stamp,p.image);
            ++count;
        }
        GLOG(QString("GAL kept cards=%1 ram").arg(count));
        // Keep the optional disk copies out of the return to the camera.
        // They are already available in RAM for an immediate gallery visit.
        if (count) m_keptTiles.reset(task.take());
    } catch (...) {} // A card cannot change a completed save.
}
static QImage galThumbCacheLoad(const QString &stamp)
{
    // Qt 4 tries every image suffix if a filename is absent. A cache
    // miss must never probe or accept a different file such as .jpg.png.
    QFile file(stamp);
    if (!file.open(QIODevice::ReadOnly)) return QImage();
    QImageReader reader(&file,"JPG");
    const QSize size=reader.size();
    // Don't allocate a full-size image for a damaged or replaced thumbnail.
    if (!size.isValid() || size.isEmpty() || qint64(size.width())*size.height()>640*480*2) return QImage();
    // Our own cache files always end in EOI. Qt can return a partially
    // grey tile after a short read. Treat this as a cache miss.
    const QImage tile=reader.read();
    if (tile.isNull() || file.error()!=QFile::NoError || !jpegReadEnded(file,file.size())) return QImage();
    return tile;
}
static void galThumbCacheStore(const QString &stamp, const QImage &im)
{
    if (stamp.isEmpty() || im.isNull()) return;
    // Sweep stale copies in the normal maintenance pass, never enumerate the folder for each write.
    QDir d(galThumbCacheDir()); if (!d.exists()) QDir().mkpath(galThumbCacheDir());
    const QString tmp = stamp + ".tmp";
    QFile::remove(tmp);
    if (im.save(tmp, "JPG", 82)) { QFile::remove(stamp); if (!QFile::rename(tmp, stamp)) QFile::remove(tmp); }
    else QFile::remove(tmp);
}
static void galThumbCacheRemove(const QString &stamp)
{
    // Only the legacy names lack the 16-digit source sample.
    const QString key=QFileInfo(stamp).fileName();
    if (key.mid(20,6)!="_t640_" || key.mid(42,1)!="_" || !key.endsWith(".jpg") || stamp!=galThumbCacheDir()+"/"+key) return;
    const QString prefix=key.left(20), suffix=key.mid(43);
    QFile::remove(stamp);
    QFile::remove(galPreviewCacheDir()+"/v2_"+prefix+"_p_"+suffix);
    const QString rail=HP("E:/Pcam/railcache")+"/"+prefix+"_rail_";
    QFile::remove(rail+key.mid(26));
    QFile::remove(rail+suffix);
}

// 扫描只持有本次的文件属性。缓存条目复用目录枚举得到的 QFileInfo，超过配额才按时间排序。
// After the original has been removed, the gallery drops the memory
// entries immediately. Only derived files for this exact old key go to
// the existing single-worker pool. Never queue a second file operation.
class RemovedGalleryCache : public QRunnable
{
    QString key;
    explicit RemovedGalleryCache(const QString &k) : key(k) {}
    void run() {
        try { galThumbCacheRemove(key); } catch (...) {}
    }
public:
    static void discard(QThreadPool &pool,const QString &key) {
        if (key.isEmpty()) return;
        // The regular sweep collects orphaned files if this worker is busy.
        try { tryGalleryTask(pool,new RemovedGalleryCache(key)); } catch (...) {}
    }
};

// Sweep by metadata only. Never open all originals to rebuild the keep
// list. Older revisions with the same metadata still count against quota.
static QString galSweepName(const QString &name)
{
    if (name.mid(20,6)!="_t640_" && name.mid(20,6)!="_rail_") return name;
    if (name.mid(42,1)!="_") return QString();
    return name.left(26)+name.mid(43);
}
static void galSweepCacheDir(const QDir &dir, const QSet<QString> &keep, const GalDec *job)
{
    if (job->wasStopped() || PcamResources::interruptSweep()) return;
    const QFileInfoList entries = dir.entryInfoList(QStringList() << "*.jpg" << "*.jpg.tmp", QDir::Files, QDir::Unsorted);
    const qint64 quota = Q_INT64_C(64) * 1024 * 1024;
    qint64 total = 0;
    // Accept only this cache's own sampled and legacy filenames, both for
    // stale entries and for quota eviction. A shared suffix is not ownership.
    const QString folder=dir.dirName();
    QString pattern;
    if (folder=="thumbcache") pattern="[0-9a-f]{20}_t640_([0-9a-f]{16}_)?";
    else if (folder=="railcache") pattern="[0-9a-f]{20}_rail_([0-9a-f]{16}_)?";
    else if (folder=="previewcache") pattern="v2_[0-9a-f]{20}_p_";
    else return;
    const QRegExp owned(pattern+"[0-9]+_-?[0-9]+[.]jpg([.]tmp)?");
    for (int i = 0; i < entries.size(); ++i) {
        if (job->wasStopped() || PcamResources::interruptSweep()) return;
        const QFileInfo &fi = entries.at(i);
        if (!owned.exactMatch(fi.fileName())) continue;
        if (!keep.contains(galSweepName(fi.fileName()))) { QFile::remove(fi.filePath()); continue; }   // keep 仅含本次生成的 .jpg，排除 .tmp 和旧版本
        total += fi.size();
    }
    if (total <= quota) return;
    QList<QPair<qint64, QString> > olds;
    for (int i = 0; i < entries.size(); ++i) {
        if (job->wasStopped() || PcamResources::interruptSweep()) return;
        const QFileInfo &fi = entries.at(i);
        if (owned.exactMatch(fi.fileName()) && keep.contains(galSweepName(fi.fileName())))
            olds.append(qMakePair(fi.lastModified().toMSecsSinceEpoch(), fi.filePath()));
    }
    qSort(olds.begin(), olds.end());
    for (int i = 0; i < olds.size() && total > quota; ++i) {
        if (job->wasStopped() || PcamResources::interruptSweep()) return;
        const QString &file = olds.at(i).second;
        const qint64 sz = QFileInfo(file).size();
        if (QFile::remove(file)) total -= sz;
    }
}

// Sweep only cached copies, using a read-only snapshot. Never touch source photographs.
static void galThumbCacheSweep(const QStringList &liveFiles, const GalDec *job)
{
    if (job->wasStopped() || PcamResources::interruptSweep()) return;
    const QDir thumbs(galThumbCacheDir()), previews(galPreviewCacheDir());
    const bool sweep = thumbs.exists();
    const bool preview = previews.exists();
    const QDir buttons(HP("E:/Pcam/railcache"));
    const bool rail=buttons.exists();
    if (!sweep && !preview && !rail) return;
    QSet<QString> keep, keepPreview, keepRail;
    for (int i = 0; i < liveFiles.size(); ++i) {
        const QString &src = liveFiles.at(i);
        if (job->wasStopped() || PcamResources::interruptSweep()) return;
        const QFileInfo fi(src);
        if (!fi.isFile()) continue;
        const QString prefix = QString::fromLatin1(QCryptographicHash::hash(fi.absoluteFilePath().toUtf8(), QCryptographicHash::Sha1).toHex().left(20));
        const QString suffix = QString::number(fi.size()) + "_" + QString::number(fi.lastModified().toMSecsSinceEpoch()) + ".jpg";
        const QString name = prefix + "_t640_" + suffix;
        if (sweep) keep.insert(name);
        if (rail) keepRail.insert(prefix+"_rail_"+suffix);
        if (preview) keepPreview.insert("v2_" + prefix + "_p_" + suffix);
    }
    if (sweep) galSweepCacheDir(thumbs, keep, job);
    if (rail) galSweepCacheDir(buttons,keepRail,job);
    if (preview && !job->wasStopped()) {

        galSweepCacheDir(previews, keepPreview, job);
    }
}

class GalSweep : public GalDec
{
public:
    explicit GalSweep(const QStringList &paths) : GalDec(QString(), -2, QSize()), m_files(paths) {}
protected:
    void run()
    {
        // A sweep is best-effort. On OOM leave the remaining cache intact.
        PcamResources::Storage permit(PcamResources::Sweep);
        if (!permit.granted()) { requestStop(); return; }
        try { runSweep(); } catch (...) {}
        if (PcamResources::interruptSweep()) requestStop();
    }
private:
    void runSweep()
    {
        const qint64 start=QDateTime::currentMSecsSinceEpoch();
        galThumbCacheSweep(m_files,this);
        GLOG(QString("GAL sweep files=%1 stopped=%2 ms=%3").arg(m_files.size()).arg(int(wasStopped()))
             .arg(QDateTime::currentMSecsSinceEpoch()-start));
    }
private:
    QStringList m_files;
};


