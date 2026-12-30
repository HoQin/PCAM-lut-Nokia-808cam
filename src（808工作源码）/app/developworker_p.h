#include "devfinal_p.h"
#include "galleryphoto_p.h"
#include "texturepreview_p.h"
class DevDetailFrames
{
public:
    QAtomicInt writeJob;
    DevDetailFrames() : writeJob(0), m_allowOriginal(true), zeroReady(0), adjustedReady(0), m_id(-1), m_nr(0), m_orientation(1) {}
    // Retain only immutable, pre-LUT pixels of this exact capture. Never
    // take a frame from an earlier job as evidence that output is ready.
    void clear(const QString &keep=QString()) {
        QImage a,b,old;
        QMutexLocker lock(&m_lock);
        m_zeroCard=QImage(); m_adjustedCard=QImage();
        if (keep.isEmpty() || keep!=m_original.stamp) {
            old=m_original.image; m_original=PcamPhotoPixels(); m_rawCard=QImage();
        }
        zeroReady.fetchAndStoreRelease(0); adjustedReady.fetchAndStoreRelease(0);
        a = m_zero; b = m_adjusted; m_zero = m_adjusted = QImage();
        m_id = -1; m_src.clear();
    }
    QImage originalFrame(const QString &src,const QString &stamp,int &orientation) {
        QImage copy;
        if (!m_lock.tryLock()) return copy;
        if (m_original.matches(src,stamp)) {
            copy=m_original.image; orientation=m_original.orientation;
        }
        m_lock.unlock();
        return copy;
    }
    bool rememberOriginal(const QString &src,const QString &stamp,const QImage &img,int orientation) {
        if (img.isNull() || src.isEmpty() || stamp.size()<=src.size()+1 ||
            !stamp.startsWith(src+"|") || !m_lock.tryLock()) return false;
        if (!m_allowOriginal) { m_lock.unlock(); return false; }
        QImage previous=m_original.image;
        m_rawCard=QImage();
        m_original.path=src; m_original.stamp=stamp;
        m_original.image=img; m_original.orientation=orientation;
        m_lock.unlock();
        return true;
    }
    void originalForeground(bool fg) {
        QImage old;
        QMutexLocker lock(&m_lock);
        m_allowOriginal=fg;
        if (!fg) { old=m_original.image; m_original=PcamPhotoPixels(); m_rawCard=QImage(); }
    }
    void publish(const QString &src, int id, int nr, int orientation, const QImage &pixels) {
        if (pixels.isNull()) return;
        QImage priorZero,priorAdjusted;
        QMutexLocker lock(&m_lock);
        if (!nr) {
            adjustedReady.fetchAndStoreRelease(0);
            priorZero=m_zero; priorAdjusted=m_adjusted;
            m_adjusted=QImage(); m_nr=0;
            m_id = id; m_src = src; m_orientation = orientation;
            m_zero = pixels; zeroReady.fetchAndStoreRelease(id);   // 与 worker 的 LUT 底图共享，后续 NR 在已分离的图上做
        } else if (m_id == id && m_src == src) {
            priorAdjusted=m_adjusted; m_nr = nr; m_adjusted = pixels; adjustedReady.fetchAndStoreRelease(id);
        }
    }
    QImage get(const QString &src, int id, int nr, int &orientation) {
        // No blocking wait from paint or gesture delivery. On a publication
        // boundary use the existing preview for this pass. Completion and
        // devZoomChanged schedule another paint with the current result.
        // No mutex operation on an unpublished level, including the whole
        // period where a new adjustment is waiting for zero to finish.
        if (id<=0 || (nr ? adjustedReady : zeroReady).fetchAndAddAcquire(0)!=id) return QImage();
        if (!m_lock.tryLock()) return QImage();
        QImage result;
        if (m_id==id && !src.isEmpty() && m_src==src && (!nr || m_nr==nr)) {
            orientation=m_orientation;
            result=nr ? m_adjusted : m_zero;
        }
        m_lock.unlock();
        return result;
    }
    // Keep the small copies under exactly the same identity as the zoom frames.
    // Only the worker builds them, and never while holding the publication lock.
    void publishCard(const QImage &pixels,const QImage &card,bool raw,int nr) {
        QMutexLocker l(&m_lock);
        const QImage &full=raw ? m_original.image : nr ? m_adjusted : m_zero;
        if (full.isNull() || pixels.cacheKey()!=full.cacheKey()) return;
        (raw ? m_rawCard : nr ? m_adjustedCard : m_zeroCard)=card;
    }
    QImage card(const QString &src,const QString &stamp,int job,int nr,bool raw) {
        if (!m_lock.tryLock()) return QImage();
        QImage result;
        if (raw) {
            if (m_original.matches(src,stamp)) result=m_rawCard;
        } else if (job>0 && job==m_id && src==m_src && (!nr || nr==m_nr)) {
            result=nr ? m_adjustedCard : m_zeroCard;
        }
        m_lock.unlock();
        return result;
    }
    bool dropOriginal() {
        QImage old;
        QMutexLocker lock(&m_lock);
        old=m_original.image; m_original=PcamPhotoPixels(); m_rawCard=QImage();
        return !old.isNull() && old.isDetached();
    }
    void trim() {
#ifdef Q_OS_SYMBIAN
        if (!PcamPhotoPixels::room(48*1048576)) dropOriginal();
        TInt ram = 0;
        if (HAL::Get(HALData::EMemoryRAMFree, ram) != KErrNone || ram < 36 * 1024 * 1024) {
            QImage last;
            QMutexLocker lock(&m_lock);
            adjustedReady.fetchAndStoreRelease(0);
            last = m_adjusted; m_adjusted = QImage();
        }
#endif
    }
private:
    QMutex m_lock;
    PcamPhotoPixels m_original;
    bool m_allowOriginal;
    QAtomicInt zeroReady, adjustedReady;
    int m_id, m_nr, m_orientation;
    QString m_src;
    QImage m_zero, m_adjusted;
    QImage m_rawCard, m_zeroCard, m_adjustedCard;
};

// 每个窗口最多一个冷读任务；LUT 路径元数据、解析和预览套色均在工作线程。
// 不读写窗口、全尺寸任务及其取消标志，只有完成后交给主线程的隐式共享副本。
static QImage lutPreviewCardFrom(const QImage &src);
class LutQuickJob : public QThread
{
public:
    unsigned serial;
    QString path;
    qint64 size, mtime, baseKey;
    Lut lut;
    QImage base, card, graded;
    QAtomicInt stopped;
    bool ok, cached;
    LutQuickJob(unsigned id, const QString &file, const QImage &image)
        : serial(id), path(file), size(-1), mtime(-1), baseKey(image.cacheKey()),
          base(image), stopped(0), ok(false), cached(false) {}
    void requestStop() { stopped.fetchAndStoreRelease(1); }
    void run() {
        PcamResources::Active preview(PcamResources::QuickLut);
        try { render(); } catch (...) { ok = false; }  // 低内存或文件异常也走正常完成通知
    }
private:
    void render() {
        if (stopped) return;
        const QFileInfo before(path);
        if (!before.isFile() || before.size() <= 0) return;
        const qint64 bytes = before.size(), stamp = before.lastModified().toMSecsSinceEpoch();
        if (stopped) return;
        cached = lut.isValid() && lut.path() == path && size == bytes && mtime == stamp && lut.sourceCurrent();
        if (!cached) {
            graded = QImage(); lut = Lut();
            if (!lut.load(path) || !lut.isValid() || stopped) return;
            const QFileInfo after(path);
            if (!after.isFile() || after.size() != bytes || after.lastModified().toMSecsSinceEpoch() != stamp) return;
            size = bytes; mtime = stamp;
        }
        if (stopped) return;
        if (!base.isNull() && graded.isNull()) {
            if (card.isNull()) card = base.size() == lutPreviewSize(base.size()) ? base : lutPreviewCardFrom(base);
            if (card.isNull() || stopped) return;
            lut.applyInto(card, graded, &stopped);
            if (graded.isNull()) return;
        }
        ok = !stopped;
    }
};

#include "capturedecode_p.h"

// Defined in window_decode.inc after the developer helpers.
static bool galleryCopyRgb(const uchar *,int,int,int,int,QRgb *,int,const QAtomicInt *);

// Picked photos belong to a selection, not to a LUT or a camera job.
// Locked methods require the existing worker queue mutex. Only the worker
// touches decoded pixels, outside that mutex. One worker consumes one ticket
// at a time, so a cancelled read cannot be rearmed while it is unwinding.
class DevPickSource
{
    Q_DISABLE_COPY(DevPickSource)
public:
    struct Ticket {
        QString src, stamp;
        QByteArray sample;
        QImage upright;
        int orientation;
        Ticket() : orientation(0) {}
        bool matches(const QString &path,const QString &key) const {
            return !key.isEmpty() && src==path && stamp==key;
        }
        void clear() { src.clear(); stamp.clear(); sample.clear(); upright=QImage(); orientation=0; }
    };
    // One cancelled handoff and its replacement can await worker disposal.
    // No heap allocation in cancelLocked(), even under memory pressure.
    struct Retired { QImage first,second; };
    DevPickSource() : m_stop(1), m_drop(false) {}

    bool hasRequestLocked() const { return !m_pending.src.isEmpty(); }
    bool dropRequestedLocked() const { return m_drop || !m_retired.first.isNull(); }
    bool takeDropLocked(Retired &retired) {
        retired=m_retired; m_retired=Retired();
        const bool drop=m_drop; m_drop=false; return drop;
    }
    void finishedLocked() { m_active.clear(); }
    void cancelLocked() {
        retirePendingLocked();
        m_stop.fetchAndStoreRelease(1);
    }
    void clearLocked() { cancelLocked(); m_drop=true; }
    bool requestLocked(const QString &src,const QString &stamp,
                       const QByteArray &sample=QByteArray(),const QImage &upright=QImage(),int orientation=0) {
        if (src.isEmpty() || stamp.isEmpty()) return false;
        // An offer supersedes a disk prime, never the reverse.
        if ((m_pending.matches(src,stamp) && (!orientation || (m_pending.orientation && m_pending.sample==sample))) ||
            (!stopped() && m_active.matches(src,stamp) && (!orientation || (m_active.orientation && m_active.sample==sample)))) return false;
        cancelLocked();
        if (orientation && !m_retired.second.isNull()) return false;
        m_pending.src=src; m_pending.stamp=stamp; m_pending.sample=sample;
        m_pending.upright=upright; m_pending.orientation=orientation;
        return true;
    }
    void submitLocked(bool pick,const QString &src,const QString &stamp=QString()) {
        if (!pick) { clearLocked(); return; }
        // While A is stopping, B may already be pending. Only A should be
        // revoked when B's first save arrives. Never cancel B on A's behalf.
        if (hasRequestLocked() && (m_pending.src!=src || (!stamp.isEmpty() && m_pending.stamp!=stamp)))
            retirePendingLocked();
        if (!m_active.src.isEmpty() && (m_active.src!=src || (!stamp.isEmpty() && m_active.stamp!=stamp)))
            m_stop.fetchAndStoreRelease(1);
    }
    Ticket startLocked() {
        const Ticket next=m_pending;
        m_active.src=next.src; m_active.stamp=next.stamp; m_active.sample=next.sample; m_active.orientation=next.orientation;
        m_pending.clear();
        m_stop.fetchAndStoreOrdered(0);
        return next;
    }

    // Worker only, never under the submission lock.
    void dropPixels() { m_pixels=QImage(); m_key.clear(); m_cachedSample.clear(); }
    bool empty() const { return m_pixels.isNull(); }
    bool reuse(const QString &src,const QString &stamp,const QByteArray &sample,QImage &dst,QImage *effect=0) const {
        if (empty() || !m_key.matches(src,stamp) || sample!=m_cachedSample) return false;
        // A turned offer requires a separate graded frame. Under pressure
        // take the ordinary raw-file path, which may grade in place.
        if (m_key.orientation>1 && effect) {
            if (!PcamPhotoPixels::room(qint64(m_pixels.byteCount())+PcamResources::reserve(64))) return false;
            // A free-memory count cannot guarantee a contiguous heap block.
            // Acquire it before committing to reuse, never allocate it twice.
            QSize size=m_pixels.size();
            if (m_key.orientation>=5) size.transpose();
            try { *effect=QImage(size,QImage::Format_RGB32); }
            catch (...) { return false; }
            if (effect->isNull()) return false;
        }
        dst=m_pixels;
        return true;
    }
    bool retain(const QString &src,const QString &stamp,const QByteArray &sample,const QImage &pixels,int orientation=1) {
        if (src.isEmpty() || stamp.isEmpty() || pixels.format()!=QImage::Format_RGB32 ||
            !spare(pixels.size(),1)) { dropPixels(); return false; }
        m_key.src=src; m_key.stamp=stamp; m_key.orientation=orientation; m_cachedSample=sample; m_pixels=pixels;
        return true;
    }
    bool grade(const Lut &lut,QImage &img,QAtomicInt &abortFlag,QImage &effect) {
        if (empty()) return false;
        if (lut.isValid() && (!effect.isNull() || spare(img.size(),1))) {
            lut.applyInto(img,effect,&abortFlag,m_key.orientation);
            if (!abortFlag && !effect.isNull()) { img=effect; effect=QImage(); return true; }
        }
        // Never feed an upright image to the in-place encoder fallback.
        if (m_key.orientation>1) img=QImage();
        if (abortFlag) return false;
        // A failed optional allocation must never force an extra full-frame
        // detach before the fallback in-place LUT pass.
        dropPixels();
        return false;
    }
    void primeSource(Ticket &ticket,bool cameraFree) {
        if (stopped() || !cameraFree) return;
        if (ticket.stamp!=lutInputStamp(ticket.src)) { dropPixels(); return; }
        const QByteArray sample=PcamPhoto::Frame::readSample(ticket.src);
        // A replacement may keep the same filename, time and size. Never
        // bind an earlier viewer buffer to a sample read after the handoff.
        if (sample.isEmpty() || (ticket.orientation && ticket.sample!=sample)) { dropPixels(); return; }
        if (!empty() && m_key.matches(ticket.src,ticket.stamp) && sample==m_cachedSample) return;
        dropPixels();
        if (ticket.orientation) {
            const int o=ticket.orientation;
            const QSize size=ticket.upright.size();
            if (o<1 || o>8 || ticket.upright.format()!=QImage::Format_RGB32 ||
                size.isEmpty() || size.width()>8192 || size.height()>8192 ||
                qint64(size.width())*size.height()>kLutMaxPixels) return;
            // Cache the immutable viewer frame. Restore sensor order during
            // grading instead of materialising another full-size original.
            if (stopped() || !PcamPhotoPixels::room(qint64(ticket.upright.byteCount())+PcamResources::reserve(64)) ||
                !retain(ticket.src,ticket.stamp,sample,ticket.upright,o)) return;
            ticket.upright=QImage();
            if (stopped()) { dropPixels(); return; }
            GLOG(QString("LUTPICK gallery source %1x%2 exif=%3 (no decode)")
                .arg(m_pixels.width()).arg(m_pixels.height()).arg(o));
            return;
        }
        Input input(ticket.src,m_stop);
        if (stopped() || !input.start() || input.size()>24*1024*1024 || !input.pickedJpeg()) return;
        QImageReader reader(&input,"jpg");
        const QSize size=reader.size();
        QImage pixels;
        {
            PcamResources::FrameClaim lookahead(size.width(),size.height());
            if (stopped() || input.failed() || !spare(size,2,lookahead.competing())) return;
            GLOG(QString("LUTPICK prime start %1x%2").arg(size.width()).arg(size.height()));
            if (stopped() || !reader.read(&pixels) || stopped() || input.failed() ||
                !GalleryJpeg::complete(input,pixels,&m_stop) || input.failed()) return;
        }
        if (pixels.isNull() || pixels.size()!=size || ticket.stamp!=lutInputStamp(ticket.src) ||
            stopped() || !retain(ticket.src,ticket.stamp,sample,pixels)) return;
        if (stopped()) { dropPixels(); return; }
        GLOG(QString("LUTPICK prime ready %1x%2").arg(size.width()).arg(size.height()));
    }
private:
    void retirePendingLocked() {
        // Defer the final release of a cancelled gallery frame to run().
        if (!m_pending.upright.isNull()) {
            if (m_retired.first.isNull()) m_retired.first=m_pending.upright;
            else m_retired.second=m_pending.upright;
        }
        m_pending.clear();
    }
    class Input : public DevJpegSource {
        QAtomicInt &m_flag;
    public:
        Input(const QString &src,QAtomicInt &stop) : DevJpegSource(src,0), m_flag(stop) {}
    protected:
        qint64 readData(char *p, qint64 n) {
            // A speculative pick uses job 0, so its own stop must also
            // release the source before Qt finishes handling a short read.
            if (m_flag.fetchAndAddAcquire(0)) { cancelled(true); return -1; }
            return DevJpegSource::readData(p,n);
        }
    };
    bool stopped() { return m_stop.fetchAndAddAcquire(0)!=0; }
    static bool spare(const QSize &sz,int frames,qint64 other=-1) {
        const qint64 pixels=qint64(sz.width())*sz.height();
        if (sz.isEmpty() || pixels>kLutMaxPixels) return false;
#ifdef Q_OS_SYMBIAN
        TInt ram=0;
        return HAL::Get(HALData::EMemoryRAMFree,ram)==KErrNone &&
            qint64(ram)>=pixels*4*frames+PcamResources::reserve(64)+
                (other<0?qint64(PcamResources::plannedKiB())*1024:other);
#else
        Q_UNUSED(frames); Q_UNUSED(other);
        return true;
#endif
    }
    QAtomicInt m_stop;
    QByteArray m_cachedSample;
    bool m_drop;
    Ticket m_pending,m_active,m_key;
    Retired m_retired;
    QImage m_pixels;
};

class LutWorker : public QThread
{
public:
    struct Job { Lut lut; QString src, dst, captureStamp; bool only; int quality; int nr; bool finalStep; int jobId; QByteArray data; bool wantNr0; bool pickSave; bool pickPrep; int adjBright; int adjContrast; int adjSat; bool grainEnabled; };   // pickPrep：选LUT即时预执行（temp），与pickSave共用全尺寸路径但回调/用途不同   // beta pickSave：择图套色保存任务，回调onLutPickSaveDone
    typedef void (*SavedThumbnail)(const QString &,const QString &,const QByteArray &,const QImage &);
    LutWorker(QObject *owner,SavedThumbnail thumbnail=0) : QThread(owner), m_publishId(0), m_retirePick(0), m_thumbnail(thumbnail), m_renderJob(0), m_fileReleased(0), m_skipNr0(0),
        m_owner(owner), m_quit(false), m_draining(false), m_busy(false), m_dropDecode(false), m_clearDevBase(false) {}
    QImage detailFrame(const QString &src, int job, int nr, int &orientation) {
        return m_detail.get(src,job,nr,orientation);
    }
    QImage originalFrame(const QString &src,const QString &stamp,int &orientation) {
        return m_detail.originalFrame(src,stamp,orientation);
    }
    bool rememberOriginal(const QString &src,const QString &stamp,const QImage &frame,int orientation) {
        return m_detail.rememberOriginal(src,stamp,frame,orientation);
    }
    void originalForeground(bool fg) { m_detail.originalForeground(fg); if (!fg) expectPickRender(0); }
    QImage shotCard(const QString &src,const QString &stamp,int job,int nr,bool raw) {
        return m_detail.card(src,stamp,job,nr,raw);
    }
    bool detailWriting(int job) {
        return job > 0 && m_detail.writeJob.fetchAndAddAcquire(0) == job;
    }
private:
    DevDetailFrames m_detail;
    PcamFinalInbox m_finalInbox, m_pickInbox;
public:
    PcamTexturePreview texture;

    // A single producer (the window) and one writer. A completed pick is a
    // ticket, not permission to move any file with the same temporary name.
    typedef QString (*PickName)(const QString &, const QString &);
private:
    struct PickPublish {
        int id;
        QString src, tmp, stamp, drive;
        QByteArray sample;
        PickName selectName;
        PickPublish() : id(0), selectName(0) {}
    };
    PickPublish m_publish;
    QByteArray m_preparedInput;
    DevShotSource m_preparedFile; // physical file and sample taken before rename
    PcamFinalInbox m_publishInbox;
    QAtomicInt m_publishId; // +id pending, -id inside irreversible rename, 0 idle
    PcamFinalReceipt m_prepared; // worker only, readable on shutdown after join
    int m_retirePick; // protected by m_mutex; actual filesystem work stays on the worker
    // The UI ticket keeps its logical name even when a previous stage, an
    // unfinished write, or a recovery file already occupies that name.
    static QString freePickStage(const QString &name,const QString &tail) {
        for (int i=0;i<3;++i) {
            const QString stage=i ? name+QString(".%1.%2").arg(QDateTime::currentMSecsSinceEpoch()).arg(i) : name;
            if (!QFile::exists(stage) && !QFile::exists(stage+".old") &&
                !QFile::exists(stage+tail) && !QFile::exists(stage+tail+".exif")) return stage;
        }
        return QString();
    }
    void forgetPrepared(bool remove) {
        const DevShotSource file=m_preparedFile;
        m_prepared=PcamFinalReceipt(); m_preparedFile=DevShotSource();
        if (!remove || file.path.isEmpty() || file.sample.isEmpty() || file.retireOutput() ||
            QThread::currentThread()!=this) return;
        // A short-lived reader may still have the stage open. Retry only
        // this receipt, before the next job can reuse the name. New work
        // interrupts the idle wait. Never wait during shutdown or on the UI.
        QMutexLocker lock(&m_mutex);
        if (!m_busy && !m_quit && !m_draining && !m_publish.id && m_queue.isEmpty() &&
            !m_pick.hasRequestLocked() && !m_retirePick) m_cond.wait(&m_mutex,160);
        lock.unlock();
        file.retireOutput();
    }
    // One optional tile from the exact encoder input. No destination until
    // the worker has committed the matching prepared JPEG under its new name.
    const SavedThumbnail m_thumbnail;
    bool canThumbnail() {
        QMutexLocker lock(&m_mutex);
        return m_thumbnail && !m_quit && !m_draining && !g_jobAbort &&
               !m_publish.id && m_queue.isEmpty() && !m_pick.hasRequestLocked();
    }
    // Exact 1:8 area reduction for 12 MP. Each channel sum fits in 14
    // bits. Accumulate red/blue in separate lanes and round only once.
    // The capture worker releases the reference at the next strip on abort.
    void prepareShotCard(const Job &j,bool raw,int nr) {
        if (!canThumbnail() || !PcamPhotoPixels::room(24*1048576) ||
            !m_detail.card(j.src,j.captureStamp,j.jobId,nr,raw).isNull()) return;
        int orientation=1;
        const QImage full=raw ? m_detail.originalFrame(j.src,j.captureStamp,orientation)
                              : m_detail.get(j.src,j.jobId,nr,orientation);
        if (full.format()!=QImage::Format_RGB32 || orientation<1 || orientation>8 ||
            (full.size()!=QSize(4000,3000) && full.size()!=QSize(3000,4000))) return;
        QImage tile(full.width()/8,full.height()/8,QImage::Format_RGB32);
        if (tile.isNull()) return;
        const int stride=full.bytesPerLine()/4;
        for (int y=0;y<tile.height();++y) {
            if (!(y&7) && (!canThumbnail() || PcamResources::active(PcamResources::Capture))) return;
            const QRgb *row=reinterpret_cast<const QRgb*>(full.constScanLine(8*y));
            QRgb *out=reinterpret_cast<QRgb*>(tile.scanLine(y));
            for (int x=0;x<tile.width();++x) {
                unsigned rb=0x200020u,g=0x2000u;
                for (int v=0;v<8;++v) {
                    const QRgb *p=row+v*stride+8*x;
                    for (int u=0;u<8;++u) {
                        const unsigned c=p[u];
                        rb+=c&0x00ff00ffu; g+=c&0x0000ff00u;
                    }
                }
                out[x]=0xff000000u|((rb>>6)&0x00ff00ffu)|((g>>6)&0xff00u);
            }
        }
        const QImage card=jpegOrientImage(tile,orientation);
        if (!card.isNull() && canThumbnail()) m_detail.publishCard(full,card,raw,nr);
    }
    struct PickCard {
        PcamFinalReceipt ticket;
        QString outputStamp;
        QByteArray outputSample;
        QImage image,rendered;
        int orientation;
        PickCard() : orientation(1) {}
    } m_card; // m_mutex
    int m_renderJob;
    bool discardRenderLocked() const {
        return !m_card.rendered.isNull() && m_card.ticket.id!=m_renderJob;
    }
    void preparePickCard(const Job &j,const QString &stamp,const QImage &img,int orientation) {
        if (img.isNull() || orientation<1 || orientation>8 || lutJobStale(j.jobId) ||
            !PcamPhotoPixels::room(PcamResources::reserve(20)+3*1048576)) return;
        const QImage small=qMax(img.width(),img.height())>512 ?
            img.scaled(512,512,Qt::KeepAspectRatio,Qt::FastTransformation) : img.copy();
        PickCard card;
        card.image=jpegOrientImage(small,orientation);
        if (card.image.isNull() || lutJobStale(j.jobId)) return;
        card.ticket.id=j.jobId; card.ticket.source=j.src;
        card.ticket.stamp=stamp; card.ticket.output=j.dst;
        card.orientation=orientation;
        const bool share=img.format()==QImage::Format_RGB32 &&
            qint64(img.width())*img.height()<=kLutMaxPixels && PcamPhotoPixels::room(112*1048576);
        PickCard retired;
        QMutexLocker lock(&m_mutex);
        if (share && m_renderJob==j.jobId) card.rendered=img;
        retired=m_card; m_card=card;
    }
public:
    ~LutWorker() {
        // Window shutdown joins the producer and may publish its last result
        // synchronously before QObject releases the worker.
        if (!isRunning()) forgetPrepared(true);
    }
    void retirePick(int id) {
        if (id<=0) return;
        QMutexLocker lock(&m_mutex);
        // One writer and monotonic window IDs. A second quick cancellation
        // can arrive before the first completed stage has been retired.
        m_retirePick=qMax(m_retirePick,id);
        m_cond.wakeOne();
    }
    void expectPickRender(int id) {
        QMutexLocker lock(&m_mutex);
        m_renderJob=id;
        if (discardRenderLocked()) m_cond.wakeOne();
    }
    bool publishPick(int id, const QString &src, const QString &tmp, const QString &stamp,
                     const QString &drive, PickName selectName, const QByteArray &sample, bool afterDrain=false) {
        if (id<=0 || src.isEmpty() || tmp!=src+".pickprep" || stamp.isEmpty() || sample.isEmpty() || !selectName) return false;
        QMutexLocker lock(&m_mutex);
        if (m_quit || m_publish.id || !m_queue.isEmpty() || m_publishId.fetchAndAddAcquire(0)) return false;
        if (afterDrain ? (!m_draining || !isFinished()) : (m_draining || !isRunning())) return false;
        m_publish.src=src; m_publish.tmp=tmp; m_publish.stamp=stamp;
        m_publish.sample=sample; m_publish.drive=drive; m_publish.selectName=selectName; m_publish.id=id;
        m_publishInbox.arm(id);
        m_publishId.fetchAndStoreRelease(id);
        // After join there is no event loop or concurrent writer. Keep the
        // same identity checks, exclusive name, rollback and one receipt.
        if (afterDrain) {
            const PickPublish ticket=m_publish;
            m_publish=PickPublish();
            lock.unlock();
            publishNow(ticket);
        } else m_cond.wakeOne();
        return true;
    }
    bool takePublished(int id, PcamFinalReceipt &r) { return m_publishInbox.take(id,r); }
    QImage takePickCard(int id,const QString &src,const QString &stamp,const QString &dst,QString &outputStamp,
                        QImage *rendered=0,int *orientation=0,QByteArray *sample=0) {
        const bool share=rendered && orientation && PcamPhotoPixels::room(112*1048576);
        QMutexLocker lock(&m_mutex);
        const PcamFinalReceipt &r=m_card.ticket;
        if (!r.ok || r.id!=id || r.source!=src || r.stamp!=stamp ||
            r.output!=dst || m_card.outputStamp.isEmpty()) return QImage();
        outputStamp=m_card.outputStamp;
        if (sample) *sample=m_card.outputSample;
        const QImage image=m_card.image;
        if (share && m_renderJob==id && !m_card.rendered.isNull()) {
            *rendered=m_card.rendered;
            *orientation=m_card.orientation;
        }
        m_card.ticket.ok=false; m_card.image=QImage();
        m_renderJob=0;
        if (discardRenderLocked()) m_cond.wakeOne();
        return image;
    }
    bool cancelPublished(int id) { return id>0 && m_publishId.testAndSetOrdered(id,0); }
private:
    bool preparedMatches(int id, const QString &src, const QString &tmp) const {
        return m_prepared.id==id && m_prepared.ok && m_prepared.source==src &&
            m_prepared.output==tmp && !m_prepared.stamp.isEmpty() && m_prepared.stamp==lutInputStamp(m_preparedFile.path);
    }
public:
    bool takePickReceipt(int id,PcamFinalReceipt &out) { return m_pickInbox.take(id,out); }
    bool takeFinal(int id,PcamFinalReceipt &out) { return m_finalInbox.take(id,out); }
private:
    // Only the worker owns pixel storage. An aborted reader may spend time
    // unwinding inside libjpeg after the last source handle is already closed.
    QAtomicInt m_fileReleased;
    class DiscardInput : public DevJpegSource {
        QAtomicInt &m_released;
    public:
        DiscardInput(const QString &src, int id, QAtomicInt &r)
            : DevJpegSource(src,id), m_released(r) {}
    protected:
        qint64 readData(char *p, qint64 n) {
            const qint64 got = DevJpegSource::readData(p,n);
            // cancelled() closes the file and permanently latches cancellation.
            if (got < 0 && cancelled()) m_released.fetchAndStoreRelease(1);
            return got;
        }
    };

    DevPickSource m_pick;
public:
    void offerPick(const QString &src,const QString &stamp,const QByteArray &sample,
                   const QImage &upright,int orientation) {
        if (sample.isEmpty() || orientation<1 || orientation>8 || upright.format()!=QImage::Format_RGB32 ||
            qint64(upright.width())*upright.height()>kLutMaxPixels) return;
        QMutexLocker l(&m_mutex);
        if (!m_quit && !m_draining && m_queue.isEmpty() && isRunning() &&
            m_pick.requestLocked(src,stamp,sample,upright,orientation)) m_cond.wakeOne();
    }
    void primePick(const QString &src,const QString &stamp) {
        QMutexLocker l(&m_mutex);
        if (!m_quit && !m_draining && m_queue.isEmpty() && isRunning() &&
            m_pick.requestLocked(src,stamp)) m_cond.wakeOne();
    }
    // Only for discard after abortJob. Keep busy() truthful for every other user.
    bool busyForDiscard() {
        QMutexLocker l(&m_mutex);
        return !m_queue.isEmpty() || (m_busy && !(g_jobAbort.fetchAndAddOrdered(0)
            && m_fileReleased.fetchAndAddAcquire(0)));
    }
public:
    bool busy() { QMutexLocker l(&m_mutex); return m_busy; }   // r87：锁内读（与 run 的置位互斥）
    bool submit(const Lut &lut, const QString &src, const QString &dst, bool only, int quality, int nr, bool finalStep = false, int jobId = 0, const QByteArray &data = QByteArray(), bool wantNr0 = false, bool pickSave = false, bool pickPrep = false, int adjBright = 0, int adjContrast = 0, int adjSat = 0, bool grainEnabled = true, const QString &captureStamp = QString())
    {
        Job j; j.lut = lut; j.src = src; j.dst = dst; j.only = only; j.quality = quality; j.nr = nr; j.finalStep = finalStep; j.jobId = jobId; j.data = data; j.wantNr0 = wantNr0; j.pickSave = pickSave; j.pickPrep = pickPrep; j.adjBright = adjBright; j.adjContrast = adjContrast; j.adjSat = adjSat;
        j.captureStamp = captureStamp; j.grainEnabled = grainEnabled;   // Snapshot the choice on the GUI thread before enqueueing.
        // Camera overlap uses path|size|mtime. Gallery selection already
        // supplies size|mtime. Only strip an exact, nonempty source prefix.
        if (pickPrep && !src.isEmpty() && captureStamp.size()>src.size()+1 &&
            captureStamp.startsWith(src+"|")) j.captureStamp=captureStamp.mid(src.size()+1);
        QMutexLocker l(&m_mutex);
        if (m_quit || m_draining || !isRunning() || isFinished()) { GLOG(QString("LutWorker submit REJECTED (draining=%1 finished=%2) id=%3").arg(m_draining ? 1 : 0).arg(isFinished() ? 1 : 0).arg(jobId)); return false; }
        m_pick.submitLocked(pickSave,src,j.captureStamp);
        try { m_queue.append(j); } catch (...) { return false; }
        if (!pickPrep || m_renderJob!=jobId) m_renderJob=0;
        m_pickInbox.arm(finalStep && pickPrep ? jobId : 0);
        m_finalInbox.arm(finalStep && !pickSave && !pickPrep ? jobId : 0);
        lutGateAllow(jobId);   // r88：锁内放行最新 jobId（更早 job 的提交随之失效）
        m_cond.wakeOne();
        return true;
    }
    // The window identifies only an unconfirmed picker preview. Never abort
    // an explicit save, a pending publication or a different camera final.
    void beginDrain(int unusedPrep=0)
    {
        QMutexLocker l(&m_mutex);
        if (m_draining) return;
        m_pick.cancelLocked(); m_draining = true;
        // Keep the last final in place. Draining must not allocate a new job.
        while (!m_queue.isEmpty() && (!m_queue.last().finalStep ||
               (m_queue.last().pickPrep && m_queue.last().jobId==unusedPrep))) m_queue.removeLast();
        while (m_queue.size()>1) m_queue.removeFirst();
        const int keep=m_queue.isEmpty() ? 0 : m_queue.first().jobId;
        if (keep) lutGateAllow(keep);
        else if (unusedPrep>0 && m_busy && !m_publish.id && !m_publishId.fetchAndAddAcquire(0) &&
                 lutGateAllows(unusedPrep)) g_jobAbort.fetchAndStoreRelease(1);
        GLOG(QString("LutWorker beginDrain busy=%1 keepFinal=%2").arg(int(m_busy)).arg(keep));
        m_cond.wakeOne();
    }
    void stop() { QMutexLocker l(&m_mutex); m_finalInbox.arm(0); m_pickInbox.arm(0); m_pick.cancelLocked(); m_quit = true; m_queue.clear(); if (m_busy) g_jobAbort = true; lutGateRevoke(); m_cond.wakeOne(); }   // r87/r88：退出中止在跑 job + 撤销提交闸门
    void abortJob(bool discard=false) {
        QMutexLocker l(&m_mutex);
        m_finalInbox.arm(0); m_pickInbox.arm(0);
        m_queue.clear();
        // A discard also retires an idle thumbnail waiting for storage.
        // Ordinary navigation may still keep the committed result.
        if (m_busy || discard) g_jobAbort.fetchAndStoreRelease(1);
        m_dropDecode=true;
        if (discard) devCommit.requestDiscard();
        else lutGateRevoke();
        m_cond.wakeOne();
    }
    void clearQueue() { QMutexLocker l(&m_mutex); m_finalInbox.arm(0); m_pickInbox.arm(0); m_queue.clear(); m_dropDecode=true; lutGateRevoke(); m_cond.wakeOne(); }   // r84/r88：丢弃排队旧 job；闸门由紧接着的 submit() 重新放行
    void clearDevBaseCache() { QMutexLocker l(&m_mutex); m_clearDevBase = true; m_cond.wakeOne(); }   // 离开冲洗页/换图：worker空闲后释放全尺寸LUT底图
    void clearPickBaseCache() { QMutexLocker l(&m_mutex); m_pick.clearLocked(); m_cond.wakeOne(); }   // 2026-12-23：离开LUT择图流程释放全尺寸源图缓存（~48MB）
    void setSkipNr0(bool skip) { m_skipNr0.fetchAndStoreOrdered(skip ? 1 : 0); }   // 2026-12-23：用户已确认离开→跳过不再需要的.nr0（防白做pre-NR Q100保存/2.8s复制）
    void detachOwner() { QMutexLocker l(&m_ownerMutex); m_owner = 0; }   // r101：析构超时解绑（之后 worker 不再回调窗口）
private:
    // Only the optional pre-NR copy may be skipped. Allow two RGB32 frames
    // plus EXIF and allocation overhead. Final writes still check every block.
    static bool roomForZero(const QString &dst, const QImage &img) {
#ifdef Q_OS_SYMBIAN
        if (dst.isEmpty()) return false;
        const int drive=dst.at(0).toUpper().unicode()-'A';
        RFs fs;
        if (drive<0 || drive>25 || fs.Connect()!=KErrNone) return false;
        TVolumeInfo volume;
        const int rc=fs.Volume(volume,EDriveA+drive);
        fs.Close();
        return rc==KErrNone && qint64(volume.iFree)>=qint64(img.width())*img.height()*8+256*1024;
#else
        Q_UNUSED(dst);
        Q_UNUSED(img);
        return true;
#endif
    }
    // Worker-only receipt. A later adjustment may use the already committed
    // zero JPEG only with the identical source, LUT base, settings and quality.
    struct ZeroOutput {
        QString path, stamp;
        int quality;
        ZeroOutput() : quality(-1) {}
        void clear() { path.clear(); stamp.clear(); quality=-1; }
        bool matches(const Job &j) const {
            return !stamp.isEmpty() && path==j.dst && quality==j.quality && stamp==lutInputStamp(path);
        }
    } m_zeroOutput;
    QAtomicInt m_skipNr0;   // 主线程在confirmDev置位；worker在NR前备份/nr=0复制前读取（只跳过辅助.nr0，不跳过成片）
    // v1.22 r120 修订：worker 线程「判空 m_owner + invokeMethod」与主线程 detachOwner 用专用锁互斥
    //            （原 QPointer 无锁读 → 退出时 worker 在跑可能 UAF/TOCTOU）
    bool callOwner(const char *method,
                   const QGenericArgument &a1 = QGenericArgument(), const QGenericArgument &a2 = QGenericArgument(),
                   const QGenericArgument &a3 = QGenericArgument(), const QGenericArgument &a4 = QGenericArgument(),
                   const QGenericArgument &a5 = QGenericArgument())
    {
        QMutexLocker l(&m_ownerMutex);
        if (!m_owner) return false;
        return QMetaObject::invokeMethod(m_owner, method, Qt::QueuedConnection, a1, a2, a3, a4, a5);
    }
    // beta：全尺寸定稿完成回调分流——择图套色保存走onLutPickSaveDone，正常拍照冲洗仍走lutDone。
    void publishNow(const PickPublish &task,PickCard *tile=0)
    {
        PcamFinalReceipt r;
        r.id=task.id; r.source=task.src; r.stamp=task.stamp;
        QString dst;
        try {
            if (m_publishId.fetchAndAddAcquire(0)==task.id && lutGateAllows(task.id) &&
                task.sample==m_preparedInput && task.stamp==lutInputStamp(task.src) && preparedMatches(task.id,task.src,task.tmp)) {
                // The name is a hint. The same-volume, no-replace rename
                // makes the new file visible without an empty placeholder.
                dst=task.selectName(task.src,task.drive);
                if (!dst.isEmpty() && task.stamp==lutInputStamp(task.src) &&
                    preparedMatches(task.id,task.src,task.tmp) && lutGateAllows(task.id) &&
                    PcamPhoto::Frame::unchanged(task.src,task.sample) &&
                    PcamPhoto::Frame::unchanged(m_preparedFile.path,m_preparedFile.sample) &&
                    m_publishId.testAndSetOrdered(task.id,-task.id)) {
                    r.output=dst;
                    r.ok=safeReplaceFile(m_preparedFile.path,dst,false,true,QString(),m_prepared.stamp);
                }
            }
        } catch (...) { r.ok=false; }
        {
            QImage retired;
            QMutexLocker lock(&m_mutex);
            const PcamFinalReceipt &p=m_card.ticket;
            if (r.ok && p.id==r.id && p.source==r.source && p.stamp==r.stamp && p.output==task.tmp) {
                m_card.ticket=r;
                m_card.outputStamp=m_prepared.stamp;
                m_card.outputSample=m_preparedFile.sample;
                // Keep only the small upright card after the UI takes its receipt.
                if (tile && m_thumbnail && !m_draining && !m_quit) {
                    tile->ticket=r; tile->image=m_card.image;
                    tile->outputStamp=m_card.outputStamp; tile->outputSample=m_card.outputSample;
                }
            } else { retired=m_card.rendered; m_card=PickCard(); }
        }
        if (r.ok) forgetPrepared(false);
        // Once the move starts, a timeout must never report failure or permit
        // another save until the durable result is available (also on exit).
        m_publishInbox.post(r);
        m_publishId.testAndSetOrdered(-task.id,0);
        m_publishId.testAndSetOrdered(task.id,0);
        try { callOwner("onLutPickSaveWatch"); } catch (...) {}
    }
    void notifyFinal(const Job &j, bool ok, bool nrSkipped = false)
    {
        // A revoked pick can also fail by exception before the next read.
        if ((j.pickSave || j.pickPrep) && lutJobStale(j.jobId)) return;
        bool queued=false;
        if (j.pickPrep) {
            // Keep the exact completed pick apart from camera finals. A lost
            // queued wake must not leave a valid file waiting for 90 seconds.
            PcamFinalReceipt r;
            r.id=j.jobId; r.source=j.src; r.output=j.dst; r.ok=ok;
            if (ok) {
                r.stamp=m_preparedFile.stamp;
                ok=r.ok=!r.stamp.isEmpty() && !m_preparedFile.sample.isEmpty();
            }
            m_prepared=r;
            const bool posted=m_pickInbox.post(r);
            if (!ok || !posted) {
                // The worker will retire this frame outside the queue lock.
                // A subsequent selection may already have a different id.
                QMutexLocker lock(&m_mutex);
                if (m_renderJob==j.jobId) m_renderJob=0;
                if (!posted) return;
            }
            try { queued=callOwner("onLutPickPrepDone", Q_ARG(QString, j.src), Q_ARG(QString, j.dst), Q_ARG(bool, ok), Q_ARG(int, j.jobId)); }
            catch (...) { queued=false; }
        }
        else if (j.pickSave) queued=callOwner("onLutPickSaveDone", Q_ARG(QString, j.src), Q_ARG(QString, j.dst), Q_ARG(bool, ok), Q_ARG(int, j.jobId));
        else {
            PcamFinalReceipt r;
            r.id=j.jobId; r.source=j.src; r.output=j.dst; r.ok=ok; r.skipped=nrSkipped;
            if (ok) {
                try {
                    const QString stamp=lutInputStamp(j.dst);
                    if (!stamp.isEmpty()) r.stamp=j.dst+"|"+stamp;
                } catch (...) { r.stamp.clear(); }
            }
            if (!m_finalInbox.post(r)) return;
            // The durable result precedes the wake. A missing wake cannot lose it.
            try { queued=callOwner("onDevFinalReady",Q_ARG(int,j.jobId)); }
            catch (...) { queued=false; }
        }
        GLOG(QString("FINAL wake id=%1 queued=%2 pick=%3").arg(j.jobId).arg(queued?1:0).arg(j.pickSave||j.pickPrep?1:0));
    }
    // 缩放预览图回传主线程（主线程零解码，动画不卡）；src 用于主线程校验任务身份，防止陈旧回调踩踏新任务
    bool sendPreviews(const QString &src, const QImage &base, const QImage &neg, const QImage &graded, int jobId)
    {
        return callOwner("onDevPreviews", Q_ARG(QString, src), Q_ARG(QImage, base), Q_ARG(QImage, neg), Q_ARG(QImage, graded), Q_ARG(int, jobId));
    }
protected:
    void run()
    {
        PickCard tile;
        int deferrals=0;
        for (;;) {
            Job j; bool haveJob = false; bool lockHeld = false;   // 审计修复：异常路径也要知道当前 job/锁状态并回传终态
            try {
            m_mutex.lock(); lockHeld = true;
            m_busy = false; m_pick.finishedLocked(); m_fileReleased.fetchAndStoreOrdered(0);
            // r87：只在锁内、只在 idle 时清中止位（主线程 abortJob 也在锁内 → 置位/清零不再互相吞）。
            //      r79 的「g_jobAbort 一直 true → 主界面实时 LUT 预览首行 return 定格」仍被这里覆盖。
            if (g_jobAbort && !tile.image.isNull()) tile=PickCard();
            g_jobAbort = false;
            while (!m_retirePick && !m_publish.id && m_queue.isEmpty() && !m_quit && !m_draining && !m_clearDevBase && !m_pick.dropRequestedLocked() && !m_dropDecode && !m_pick.hasRequestLocked() && !discardRenderLocked()) {
                if (tile.image.isNull()) { m_cond.wait(&m_mutex); continue; }
                // Only use an idle slot after posting the result. A new task or
                // drain wakes the same condition immediately, without polling.
                // Leave the first turn to the post-save scene change and settings.
                if (deferrals<2 || !PcamResources::canStart(PcamResources::Tile) ||
                    PcamResources::active(PcamResources::Auxiliary)) {
                    if (++deferrals<=32) { m_cond.wait(&m_mutex,200); continue; }
                } else {
                    lockHeld=false; m_mutex.unlock();
                    try {
                        if (canThumbnail()) m_thumbnail(tile.ticket.output,tile.outputStamp,tile.outputSample,tile.image);
                    } catch (...) {}
                    m_mutex.lock(); lockHeld=true;
                }
                tile=PickCard();
            }
            if (!tile.image.isNull() && (m_quit || m_draining || m_publish.id ||
                !m_queue.isEmpty() || m_pick.hasRequestLocked())) tile=PickCard();
            if (tile.image.isNull()) deferrals=0;
            if (m_retirePick) {
                const int id=m_retirePick; m_retirePick=0;
                lockHeld=false; m_mutex.unlock();
                if (m_prepared.id>0 && m_prepared.id<=id &&
                    (m_prepared.id==id || !lutGateAllows(m_prepared.id))) forgetPrepared(true);
                continue;
            }
            if (discardRenderLocked()) {
                const QImage retired=m_card.rendered;
                m_card.rendered=QImage();
                lockHeld=false; m_mutex.unlock();
                continue;
            }
            if (m_clearDevBase || m_pick.dropRequestedLocked() || m_dropDecode) {
                const bool dropDecode = m_dropDecode || m_clearDevBase;
                m_dropDecode=false;
                DevPickSource::Retired retired;
                const bool dropDev=m_clearDevBase, dropPick=m_pick.takeDropLocked(retired);
                // openSurface releases the source before the UI takes the published tile.
                QImage retiredRender;
                if ((dropPick || dropDecode) && !m_card.ticket.ok) {
                    retiredRender=m_card.rendered; m_card=PickCard();
                }
                m_clearDevBase=false;
                lockHeld=false; m_mutex.unlock();
                // These caches are worker-owned. Never make a user gesture wait
                // on a full-frame free. Recheck stop/drain/new requests afterward.
                if (dropDecode) m_captureDecode.clear();
                if (dropDev) {
                    m_detail.clear(); m_devBase=QImage(); m_devBaseSrc.clear();
                    m_zeroOutput.clear(); m_devBaseStamp.clear(); m_devBaseLut.clear(); m_devBaseFilter=Lut();
                }
                if (dropPick) m_pick.dropPixels();
                continue;
            }
            if (!m_quit && m_publish.id) {
                const PickPublish ticket=m_publish;
                m_publish=PickPublish();
                m_busy=true;
                lockHeld=false; m_mutex.unlock();
                PcamResources::Active active(PcamResources::PickSave);
                publishNow(ticket,&tile);
                continue;
            }
            if (m_draining && m_queue.isEmpty()) { lockHeld = false; m_mutex.unlock(); GLOG("LutWorker drain complete"); break; }
            if (!m_quit && m_pick.hasRequestLocked()) {
                DevPickSource::Ticket ticket=m_pick.startLocked();
                m_busy=true;
                lockHeld=false; m_mutex.unlock();
                if (ticket.orientation) {
                    PcamResources::Active prime(PcamResources::PickPrime);
                    m_pick.primeSource(ticket,m_devBase.isNull());
                    continue;
                }
                PcamResources::LargeRead permit(PcamResources::PickOriginal);
                if (permit.granted()) {
                    PcamResources::Active prime(PcamResources::PickPrime);
                    m_pick.primeSource(ticket,m_devBase.isNull());
                }
                continue;
            }
            if (m_queue.isEmpty() && !m_quit) { lockHeld = false; m_mutex.unlock(); continue; }
            if (m_quit) { lockHeld = false; m_mutex.unlock(); break; }
            j = m_queue.takeFirst();
            m_busy = true; haveJob = true;
            lockHeld = false; m_mutex.unlock();
            PcamResources::Active job(!j.finalStep ? PcamResources::Preview :
                (j.pickSave || j.pickPrep) ? PcamResources::PickSave : PcamResources::Develop);
            const bool captureFinal=j.finalStep && !j.pickSave && !j.pickPrep;
            m_detail.clear(captureFinal && PcamPhotoPixels::room(72*1048576) ? j.captureStamp : QString());

            bool ok = false;
            QImage img;
            QImage early = m_captureDecode.take(j.src, j.dst, j.jobId,
                j.finalStep && !j.pickSave && !j.pickPrep, j.captureStamp);

            if (j.finalStep) {
                // r88：定稿只写自己的临时文件（同目录同卷）→ 全链成功且提交闸门仍允许才 rename 成最终名。
                //      任何 abort/失败都只删自己的 temp，绝不再碰上一版有效的 *_LUT.jpg。
                const bool preparing=j.pickPrep && j.dst==j.src+".pickprep";
                if (j.pickPrep) forgetPrepared(true);
                const QString tail=QString(".tmp%1").arg(j.jobId);
                QString stage=j.dst, tmp=stage+tail;
                const QString nr0 = j.dst + ".nr0";
                const QString tmp0=nr0+tail;
                // Preview data is the encoded frame. A camera final carries only
                // the small writer receipt, never a second copy of the JPEG.
                DevShotSource raw;
                if (captureFinal) {
                    raw.path=j.src; raw.stamp=j.captureStamp; raw.sample=j.data;
                    if (!devCommit.noteTemps(j.jobId,j.dst,raw)) continue;
                }
                if (!preparing) { QFile::remove(tmp); QFile::remove(tmp0); }
                if (!lutGateAllows(j.jobId)) { GLOG(QString("JOB FINAL skipped (stale) id=%1").arg(j.jobId)); continue; }   // 已被更新的任务/清理作废 → 不必算
                // 2026-12-23：全尺寸LUT底图缓存。同一冲洗会话（同src+同LUT）只解原图+套LUT一次；
                // 后续NR改动/定稿复用m_devBase，只做NR(若有)+编码保存，不再重复解码/LUT。
                const QString inputStamp = lutInputStamp(j.src);
                if (captureFinal && j.captureStamp!=j.src+"|"+inputStamp) m_detail.clear();
                if (!early.isNull() && j.captureStamp != j.src + "|" + inputStamp) early=QImage();
                if (inputStamp.isEmpty() || !raw.current(inputStamp) || (j.pickPrep && !j.captureStamp.isEmpty() && j.captureStamp!=inputStamp)) { notifyFinal(j, false); haveJob = false; continue; }
                if (j.pickSave) {
                    m_preparedInput=PcamPhoto::Frame::readSample(j.src);
                    if (m_preparedInput.isEmpty()) { notifyFinal(j,false); haveJob=false; continue; }
                }
                QImage original;
                bool reusedBase = false;
                if (!j.pickSave && !m_devBase.isNull() && m_devBaseSrc == j.src && m_devBaseLut == j.lut.path()
                    && m_devBaseStamp == inputStamp && m_devBaseFilter.dataKey() == j.lut.dataKey()
                    && m_devBaseSat == j.adjSat && m_devBaseContrast == j.adjContrast && m_devBaseBright == j.adjBright) {
                    img = m_devBase;
                    reusedBase = true;
                    GLOG(QString("JOB FINAL reuse cached full-size LUT base id=%1 (no decode/LUT)").arg(j.jobId));
                    callOwner("lutStage", Q_ARG(QString, j.src), Q_ARG(int, 98), Q_ARG(int, j.jobId));   // 再次确认主线程缓存标志（防st98在旧jobId下被丢弃后永远为false）
                } else {
                    m_zeroOutput.clear();
                    QImage pickEffect;
                    if (j.pickSave && m_pick.reuse(j.src,inputStamp,m_preparedInput,img,&pickEffect)) {   // 2026-12-23：选LUT即时预执行：同一源图复用全尺寸解码底图，只重套新LUT
                        reusedBase = true;
                        GLOG(QString("LUTPICK reuse cached full-size source id=%1 (no decode)").arg(j.jobId));
                        if (g_jobAbort || !lutGateAllows(j.jobId)) continue;
                    } else {
                        if (!early.isNull()) {
                            img = early;
                            early = QImage(); // no copy-on-write alias during LUT
                            GLOG(QString("DEV overlap hit id=%1 skip file decode").arg(j.jobId));
                        } else {
                            // 先问同一个解码器尺寸，尽量避免为超限图片分配整帧。无尺寸时保留实际解码后的复核。
                            const bool cameraDev = !j.pickSave && !j.pickPrep;
                            if (!cameraDev) {
                                // Cache miss. Release the previous image before allocating a new frame.
                                m_pick.dropPixels();
                            }
                            DiscardInput input(j.src, j.jobId, m_fileReleased);
                            QImageReader reader;
                            if (!input.start()) {
                                if (!input.cancelled()) notifyFinal(j, false);
                                haveJob = false; continue;
                            }
                            const bool useJpeg = cameraDev || input.pickedJpeg();
                            if (!useJpeg && (input.cancelled() || input.failed())) {
                                if (!input.cancelled()) notifyFinal(j, false);
                                haveJob = false; continue;
                            }
                            if (useJpeg) {
                                reader.setDevice(&input);
                                reader.setFormat("jpg");
                            } else reader.setFileName(j.src);
                            const QSize header = reader.size();
                            if (input.cancelled()) { haveJob = false; continue; }
                            if (header.isValid() && (qint64)header.width() * header.height() > kLutMaxPixels) {
                                GLOG(QString("JOB FINAL REJECTED header %1x%2 limit=%3 id=%4").arg(header.width()).arg(header.height()).arg(kLutMaxPixels).arg(j.jobId));
                                notifyFinal(j, false); haveJob = false; continue;
                            }
                            if (g_jobAbort || !lutGateAllows(j.jobId)) continue;
#ifdef Q_OS_SYMBIAN
                            // The gallery's advisory dimensions may be absent at save time.
                            // Recheck the actual image after releasing any previous base.
                            if (j.pickPrep && header.isValid() && !lutPickMemoryOk((qint64)header.width()*header.height())) {
                                notifyFinal(j,false); haveJob=false; continue;
                            }
#endif
                            PcamResources::FrameClaim decoding(header.width(),header.height());
                            const bool decoded = reader.read(&img) && (!useJpeg || GalleryJpeg::complete(input,img,&g_jobAbort));
                            // JPEG 插件在提早 EOF 时可能返回“成功”和半张图，绝不将其缓存、套色或提交。
                            if (input.cancelled()) {
                                GLOG(QString("DEV final decode cancelled id=%1").arg(j.jobId));
                                haveJob = false; continue;
                            }
                            if (!decoded || img.isNull() || input.failed()
                                || (!cameraDev && inputStamp != lutInputStamp(j.src))) {
                                notifyFinal(j, false); haveJob = false; continue;
                            }
                        }
                        if (g_jobAbort || !lutGateAllows(j.jobId)) continue;
                        GLOG(QString("JOB FINAL decode done %1x%2 id=%3").arg(img.width()).arg(img.height()).arg(j.jobId));
                        // U24：以实际解码像素为准，而不是只信请求尺寸/EXIF头。
                        if ((qint64)img.width() * img.height() > kLutMaxPixels) {
                            GLOG(QString("JOB FINAL REJECTED actual decode %1x%2 limit=%3 id=%4%5").arg(img.width()).arg(img.height()).arg(kLutMaxPixels).arg(j.jobId).arg(j.pickSave ? " (pick)" : ""));
                            if (j.pickSave) m_pick.dropPixels();
                            notifyFinal(j, false); haveJob = false;
                            continue;
                        }
                        // Reserve the second frame only if the system still has headroom.
                        if (j.pickSave && m_pick.retain(j.src,inputStamp,m_preparedInput,img)) {
                            GLOG(QString("LUTPICK full-size source cached id=%1 (%2x%3)").arg(j.jobId).arg(img.width()).arg(img.height()));
                        } else if (j.pickSave) {
                            GLOG(QString("LUTPICK source cache bypassed for memory id=%1 (%2x%3)").arg(j.jobId).arg(img.width()).arg(img.height()));
                        }
                    }
                    if ((qint64)img.width() * img.height() > kLutMaxPixels) {   // 复用缓存也做同一实测闸
                        GLOG(QString("JOB FINAL REJECTED actual decode %1x%2 limit=%3 id=%4").arg(img.width()).arg(img.height()).arg(kLutMaxPixels).arg(j.jobId));
                        notifyFinal(j, false); haveJob = false; continue;
                    }
                    // No open source handles across the pixel loop. After revoke
                    // never reopen the source, including for EXIF.
                    m_fileReleased.fetchAndStoreOrdered(1);
                    bool graded=j.pickSave && m_pick.grade(j.lut,img,g_jobAbort,pickEffect);
                    if (img.isNull()) { notifyFinal(j,false); haveJob=false; continue; }
                    // Grade directly into the required LUT destination. No
                    // deep copy, re-encoding or second read for original zoom.
                    // Leave space for the next NR result and JPEG scratch.
                    if (captureFinal && j.captureStamp==j.src+"|"+inputStamp &&
                        img.format()==QImage::Format_RGB32 && j.lut.isValid() && !g_jobAbort &&
                        PcamPhotoPixels::room(qint64(img.byteCount())*2+64*1048576)) {
                        QImage effect;
                        try { j.lut.applyInto(img,effect,&g_jobAbort); }
                        catch (...) { effect=QImage(); }
                        if (!effect.isNull() && !g_jobAbort) {
                            original=img; img=effect; graded=true;
                        }
                    }
                    if (!graded && !g_jobAbort) j.lut.applyAbortable(img);
                    if (g_jobAbort || !lutGateAllows(j.jobId)) continue;
                    // 在底图共享前完成相机调节，避免 0 档大图因写时复制额外分配一整帧。
                    if (j.adjSat != 0 || j.adjContrast != 0 || j.adjBright != 0) { applyImageAdjustOnly(img, j.adjSat, j.adjContrast, j.adjBright); GLOG(QString("JOB FINAL software adjust sat=%1 contrast=%2 bright=%3 post-LUT").arg(j.adjSat).arg(j.adjContrast).arg(j.adjBright)); }
                    if (g_jobAbort || !lutGateAllows(j.jobId)) continue;
                    if (!j.pickSave) {
                        m_devBaseStamp = inputStamp; m_devBaseFilter = j.lut;
                        m_devBaseSat = j.adjSat; m_devBaseContrast = j.adjContrast; m_devBaseBright = j.adjBright;
                        m_devBase = img; m_devBaseSrc = j.src; m_devBaseLut = j.lut.path();
                        GLOG(QString("DEV full-size LUT base cached id=%1 (%2x%3)").arg(j.jobId).arg(img.width()).arg(img.height()));
                        callOwner("lutStage", Q_ARG(QString, j.src), Q_ARG(int, 98), Q_ARG(int, j.jobId));
                    }
                }
                m_fileReleased.fetchAndStoreOrdered(0);
                if (g_jobAbort || !lutGateAllows(j.jobId)) continue;
                int exifO = 1;   // 原片方向，写入成片 EXIF（不转像素）
                QByteArray exifSeg = jpegExifSegmentFromFile(j.src, &exifO);   // 原片完整Exif，套LUT后原样保留（含方向）
                // 同版修订：在LUT作业准备EXIF段时注入名称备注（只改小段；之后随exifSeg一次性随成片写入，不再追加已编码JPEG）
                if (!j.lut.name().trimmed().isEmpty()) {
                    QByteArray noted;
                    if (jpegMakeExifLutNoteSegment(exifSeg, exifO, j.lut.name(), &noted)) exifSeg = noted;
                    else GLOG(QString("LUT note EXIF prepare failed, save continues without note: %1").arg(j.lut.name()));
                }
                if (g_jobAbort || !lutGateAllows(j.jobId)) continue;
                if (!original.isNull()) {
                    if (j.captureStamp==PcamPhotoPixels::fileStamp(j.src) && !lutJobStale(j.jobId) &&
                        m_detail.rememberOriginal(j.src,j.captureStamp,original,exifO))
                        GLOG(QString("DEV original from decode job=%1 size=%2x%3").arg(j.jobId)
                             .arg(original.width()).arg(original.height()));
                    original=QImage();
                }
                if (!j.pickSave && !j.pickPrep) m_detail.publish(j.src, j.jobId, 0, exifO, img);
                GLOG(reusedBase ? "JOB FINAL lut done (reused cached base)" : "JOB FINAL lut done");
                const bool skipNr0 = (m_skipNr0.fetchAndAddOrdered(0) != 0);   // 2026-12-23：确认离开时.nr0不再需要
                const bool keepZero=j.nr!=0 && j.wantNr0 && !skipNr0 && reusedBase &&
                    !j.pickSave && !j.pickPrep && m_zeroOutput.matches(j) &&
                    devCommit.holdZero(j.jobId,j.dst,m_zeroOutput.stamp);
                if (keepZero) {
                    GLOG("NR0 reused committed zero in place until adjusted commit");
                    callOwner("lutStage", Q_ARG(QString, j.src), Q_ARG(int, 99), Q_ARG(int, j.jobId));
                } else if (j.nr != 0 && j.wantNr0 && skipNr0) {
                    GLOG("NR0 backup skipped: user confirmed leaving (pre-NR save no longer needed)");
                } else if (j.nr != 0 && j.wantNr0 && !roomForZero(j.dst,img)) {
                    GLOG("NR0 backup skipped: reserve free space for final JPEG");
                } else if (j.nr != 0 && j.wantNr0) {   // r78：NR 之前的 0 档结果（LUT 后）存一份 .nr0（0 档定稿被中止也能恢复）
                    const bool ok0=!lutJobStale(j.jobId) && !m_skipNr0.fetchAndAddOrdered(0) &&
                        saveJpegWithExif(img,tmp0,j.quality,exifSeg,exifO,j.jobId,0,&m_skipNr0);
                    if (!ok0) {
                        if (m_skipNr0.fetchAndAddOrdered(0) || lutJobStale(j.jobId)) GLOG("NR0 optional save withdrawn");
                        else GLOG("NR0 save FAILED");
                    }
                    if (inputStamp != lutInputStamp(j.src) || !raw.current(inputStamp)) {
                        QFile::remove(tmp); if (!preparing) QFile::remove(tmp0); notifyFinal(j, false); haveJob = false; continue;
                    }
                    const int c0 = ok0 ? lutGateCommit(j.jobId, tmp0, nr0) : -1;   // r88：临时文件写完才原子提交
                    if (c0 != 1) QFile::remove(tmp0);
                    GLOG(QString("NR0 backup (pre-NR stage) ok=%1%2").arg(c0 == 1 ? 1 : 0).arg(c0 == 0 ? QString(" (aborted)") : QString("")));
                    if (c0 == 1) callOwner("lutStage", Q_ARG(QString, j.src), Q_ARG(int, 99), Q_ARG(int, j.jobId));   // 提前通知主线程：pre-NR .nr0 已可用来保存0档，不必等剩余NR/成片保存
                    if (c0 == 0) { QFile::remove(tmp); continue; }   // 闸门已撤销 = 本 job 作废，别再往下算
                }
                bool nrOk = true;
                const quint32 nrSeed = nrSeedFor(j.src, j.nr);
                if (j.nr != 0) {
                    nrOk = nrApply(img, j.nr, 0, j.quality, nrSeed, j.grainEnabled);
                    // Only retry when releasing the optional zoom cache actually
                    // freed its frame. The unchanged LUT input stays available.
                    if (!nrOk && captureFinal && !lutJobStale(j.jobId) && m_detail.dropOriginal())
                        nrOk = nrApply(img, j.nr, 0, j.quality, nrSeed, j.grainEnabled);
                }   // U30：按源路径+档位固定 seed；成片颗粒按实际宽度+JPEG质量自适应
                if (g_jobAbort || !lutGateAllows(j.jobId)) continue;
                if (!nrOk) {
                    // A zero-level JPEG cannot satisfy a nonzero request. Leave
                    // the original and the previous public output untouched.
                    GLOG("JOB FINAL texture unavailable, keep previous output");
                    notifyFinal(j,false,true); haveJob=false; continue;
                }
                if (j.nr && captureFinal) m_detail.publish(j.src, j.jobId, j.nr, exifO, img);
                GLOG("JOB FINAL nr done");
                const qint64 tSave0 = QDateTime::currentMSecsSinceEpoch();   // r103：分段计时（「保存很久」到底慢在哪）
                if (preparing) {
                    stage=freePickStage(j.dst,tail);
                    if (stage.isEmpty()) { notifyFinal(j,false); haveJob=false; continue; }
                    tmp=stage+tail;
                }
                ok = saveJpegWithExif(img, tmp, j.quality, exifSeg, exifO, j.jobId,
                                      (j.pickSave || j.pickPrep) ? 0 : &m_detail.writeJob, 0,
                                      !j.pickSave && !j.pickPrep && j.nr>0 && j.quality==100,
                                      j.pickPrep && j.quality==100 && img.byteCount()>=16*1048576 &&
                                      PcamPhotoPixels::room(128*1048576),preparing);   // 完整EXIF随成片一次写入（LUT备注已在exifSeg中注入，不追加已编码JPEG）
                DevShotSource published;
                if (ok && j.pickPrep) {
                    published.stamp=lutInputStamp(tmp);
                    published.sample=PcamPhoto::Frame::readSample(tmp);
                    if (preparing) published.path=tmp;
                    if (published.stamp.isEmpty() || published.sample.isEmpty()) {
                        ok=false; // No receipt to authorize removing a pick temp.
                    }
                }
                if (!ok && !preparing) QFile::remove(tmp);
                const qint64 tSave1 = QDateTime::currentMSecsSinceEpoch();
                GLOG(QString("JOB FINAL img.save %1ms ok=%2").arg(tSave1 - tSave0).arg(ok ? 1 : 0));
                // Explicit backup requests only. Ordinary zero jobs use the committed file above.
                if (ok && j.nr == 0 && j.wantNr0 && m_skipNr0.fetchAndAddOrdered(0) != 0) {
                    GLOG("NR0 backup skipped: user confirmed leaving (nr0 copy no longer needed)");
                } else if (ok && j.nr == 0 && j.wantNr0) {
                    QFile::remove(tmp0);
                    bool ok0 = copyDevBackup(tmp, tmp0, j.jobId, m_skipNr0);
                    if (ok0) {   // 审计修复：复制出的 .nr0 也 flush/fsync/error/size 后再提交
                        ok0 = flushAndSyncExistingFile(tmp0) && QFileInfo(tmp0).size() == QFileInfo(tmp).size();
                        if (!ok0) { QFile::remove(tmp0); GLOG("NR0 backup FAILED sync/size verify (nr=0 worker copy)"); }
                    }
                    if (ok0) {
                        if (inputStamp != lutInputStamp(j.src) || !raw.current(inputStamp)) {
                            QFile::remove(tmp); if (!preparing) QFile::remove(tmp0); notifyFinal(j, false); haveJob = false; continue;
                        }
                        const int c0 = lutGateCommit(j.jobId, tmp0, nr0);
                        if (c0 == 0) { QFile::remove(tmp0); QFile::remove(tmp); continue; }   // 闸门撤销 → 整个 job 不再提交
                        if (c0 < 0) { ok0 = false; QFile::remove(tmp0); }
                    }
                    GLOG(QString("NR0 backup (nr=0 worker copy) ok=%1").arg(ok0 ? 1 : 0));
                }
                if (g_jobAbort || !lutGateAllows(j.jobId)) {
                    if (preparing) published.retireOutput();
                    else QFile::remove(tmp);
                    continue;
                }
                if (ok) {
                    if (inputStamp != lutInputStamp(j.src) || !raw.current(inputStamp)) {
                        if (preparing) published.retireOutput();
                        else { QFile::remove(tmp); QFile::remove(tmp0); }
                        notifyFinal(j, false); haveJob = false; continue;
                    }
                    const int c=lutGateCommit(j.jobId,tmp,stage,&published);
                    if (c==1 && j.pickPrep) {
                        // Record ownership before optional thumbnail work or a
                        // cancellation can suppress the queued notification.
                        m_prepared.id=j.jobId;
                        m_preparedFile=published;
                        if (preparing) m_preparedFile.path=stage;
                    }
                    if (c == 0) {
                        GLOG(QString("JOB FINAL commit skipped (stale) id=%1").arg(j.jobId));
                        if (preparing) published.retireOutput();
                        else QFile::remove(tmp);
                        continue;
                    }
                    if (c < 0) ok = false;
                    if (c == 1) {
                        // The main temp has moved. Verify optional backup/EXIF
                        // leftovers here, outside the commit lock and off the UI.
                        // A failed optimization cannot undo a published photo.
                        if (!j.pickSave && !j.pickPrep) {
                            try {
                                if (!QFile::exists(tmp0) && !QFile::exists(tmp+".exif") &&
                                    !QFile::exists(tmp0+".exif"))
                                    devCommit.retireTemps(j.jobId,j.dst);
                            } catch (...) { /* keep the journal entry */ }
                        }
                        m_zeroOutput.clear();
                        if (!j.pickSave && !j.pickPrep && j.nr==0 && !j.wantNr0) {
                            try {
                                m_zeroOutput.path=j.dst; m_zeroOutput.quality=j.quality;
                                m_zeroOutput.stamp=lutInputStamp(j.dst);
                            } catch (...) { m_zeroOutput.clear(); } // optional, result already committed
                        }
                    }
                }
                GLOG(QString("JOB FINAL save done ok=%1 (save %2ms, commit %3ms)").arg(ok ? 1 : 0).arg(tSave1 - tSave0).arg(QDateTime::currentMSecsSinceEpoch() - tSave1));
                m_detail.trim();
                if (ok && j.pickPrep) {
                    try { preparePickCard(j,inputStamp,img,exifO); }
                    catch (...) {} // The committed JPEG never depends on an optional tile.
                }
                notifyFinal(j, ok); haveJob = false;
                if (ok && captureFinal && !published.sample.isEmpty() && canThumbnail()) {
                    try {
                        tile.ticket.output=published.path;
                        tile.outputStamp=published.stamp;
                        tile.outputSample=published.sample;
                        tile.image=jpegOrientImage(img.scaled(256,256,Qt::KeepAspectRatio,Qt::FastTransformation),exifO);
                    } catch (...) { tile=PickCard(); }
                    try {
                        GosClock clock; clock.start();
                        prepareShotCard(j,false,j.nr);
                        prepareShotCard(j,true,0);
                        if (j.nr) prepareShotCard(j,false,0);
                        GLOG(QString("DEV shot cards job=%1 ms=%2").arg(j.jobId).arg(clock.elapsed()));
                    } catch (...) {}
                }
                continue;
            }

            // ============ r28：快速预览管线（800 宽小图 → 预览上屏即解锁） ============
            QSize os;
            // r45：nr==0 的首次预览直接缩到 480 显示宽（原来 800 宽做 LUT 再缩 → 白做一倍像素的 LUT/缩放）
#ifdef PCAM_TARGET_N8
            const int prevW = 480;   // 2026-12-26 N8性能：按实际480×360图区解码/预览，减少解码、LUT、NR、缩放像素量
#else
            const int prevW = 820;   // 2026-12-23：预览解码统一820宽，配合460高显示框
#endif
            const qint64 tpv0 = QDateTime::currentMSecsSinceEpoch();
            QString pvMode;
            QImage pv = pcamPreviewDecode(j.src, prevW, &os, j.data, &pvMode);   // j.data 非空=用内存缓冲（还没写盘）
            m_fileReleased.fetchAndStoreOrdered(1); // Preview tail only works on RAM.
            if (g_jobAbort) { haveJob=false; continue; }
            const qint64 tpv1 = QDateTime::currentMSecsSinceEpoch();
            if (pv.isNull()) {
                callOwner("lutDone", Q_ARG(QString, j.src), Q_ARG(QString, j.dst), Q_ARG(bool, false), Q_ARG(int, j.jobId), Q_ARG(bool, false)); haveJob = false;
                continue;
            }
            const int fullW = (os.isValid() && os.width() > 0) ? os.width() : pv.width();
            GLOG(QString("JOB preview decoded %1x%2 (full %3) id=%4 decode=%5ms mode=%6").arg(pv.width()).arg(pv.height()).arg(fullW).arg(j.jobId).arg(tpv1 - tpv0).arg(pvMode));
            QImage pvBase = pv.scaled(kDevPreviewFit.width(), kDevPreviewFit.height(), Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
            QImage pvNeg = pvBase.copy();
            for (int y = 0; y < pvNeg.height(); y++) {
                QRgb *line = (QRgb *)pvNeg.scanLine(y);
                for (int x = 0; x < pvNeg.width(); x++) {
                    const QRgb px = line[x];
                    line[x] = qRgb(255 - qRed(px), 255 - qGreen(px), 255 - qBlue(px)) | (px & 0xff000000);
                }
            }
            if (pvBase.isNull() || pvNeg.isNull() ||
                !sendPreviews(j.src, pvBase, pvNeg, pvNeg, j.jobId) ||
                !callOwner("lutStage", Q_ARG(QString, j.src), Q_ARG(int, 1), Q_ARG(int, j.jobId))) {
                callOwner("lutDone", Q_ARG(QString, j.src), Q_ARG(QString, j.dst), Q_ARG(bool, false), Q_ARG(int, j.jobId), Q_ARG(bool, false));
                haveJob=false; continue;
            }
            QImage pvGraded = pv;
            pv = QImage();   // LUT 原地写，释放最后一个不再读取的预览别名
            j.lut.applyAbortable(pvGraded);
            if (j.adjSat != 0 || j.adjContrast != 0 || j.adjBright != 0) applyImageAdjustOnly(pvGraded, j.adjSat, j.adjContrast, j.adjBright);
            if (j.nr != 0) nrApply(pvGraded, j.nr, fullW, j.quality, nrSeedFor(j.src, j.nr), j.grainEnabled);   // U30：预览/成片共享同一确定性 seed；空间尺度仍按显示比例缩放
            QImage pvGradedD = pvGraded.scaled(kDevPreviewFit.width(), kDevPreviewFit.height(), Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
            if (!j.nr && !pvGradedD.isNull()) texture.remember(j.src,pvGradedD,fullW);
            if (pvGradedD.isNull() || !sendPreviews(j.src, pvBase, pvNeg, pvGradedD, j.jobId)) {
                callOwner("lutDone", Q_ARG(QString, j.src), Q_ARG(QString, j.dst), Q_ARG(bool, false), Q_ARG(int, j.jobId), Q_ARG(bool, false));
                haveJob=false; continue;
            }
            haveJob=false;
            GLOG("JOB preview graded done");
            // The writer and preview already share the final JPEG. Start decode
            // after posting the graded preview. No output before the writer receipt.
            if (!j.data.isEmpty() && !j.pickSave && !j.pickPrep &&
                m_devBase.isNull() && m_pick.empty() && !g_jobAbort) {
                GLOG(QString("DEV overlap start preview=%1 bytes=%2").arg(j.jobId).arg(j.data.size()));
                pvGraded=QImage(); pvBase=QImage(); pvNeg=QImage(); pvGradedD=QImage();
                PcamResources::LargeRead permit(PcamResources::CameraCopy);
                if (permit.granted()) m_captureDecode.decode(j.data,j.src,j.dst,j.jobId);
                GLOG(QString("DEV overlap end preview=%1").arg(j.jobId));
            }
            } catch (...) {
                if (lockHeld) { lockHeld = false; m_mutex.unlock(); }   // 先释放锁/复位 busy，再写日志，防 OOM 二次抛出时仍持锁/线程死亡卡死主线程
                { QMutexLocker lk(&m_mutex); m_busy = false; }
                try { GLOG("LutWorker exception caught (per-job cleanup, terminal callback, continue)"); } catch (...) {}
                if (haveJob) {   // 审计修复：异常不能让 prep/final 静默消失（否则 pick 保存要等 90s / 预览永久转圈）
                    try {
                        const QString etmp = j.dst + QString(".tmp%1").arg(j.jobId);
                        const QString etmp0 = j.dst + QString(".nr0.tmp%1").arg(j.jobId);
                        if (j.finalStep && !j.pickPrep && !j.dst.isEmpty()) { QFile::remove(etmp); QFile::remove(etmp0); }
                        if (j.finalStep) notifyFinal(j, false);
                        else callOwner("lutDone", Q_ARG(QString, j.src), Q_ARG(QString, j.dst), Q_ARG(bool, false), Q_ARG(int, j.jobId), Q_ARG(bool, false));
                        try { GLOG(QString("LutWorker exception terminal callback posted id=%1 final=%2").arg(j.jobId).arg(j.finalStep ? 1 : 0)); } catch (...) {}
                    } catch (...) { try { GLOG("LutWorker exception terminal callback FAILED"); } catch (...) {} }
                }
            }
        }
    }
private:
    QPointer<QObject> m_owner;   // r101：QPointer → 窗口销毁后自动变空，detach 后 invokeMethod 判空跳过
    QMutex m_ownerMutex;         // v1.22 r120 修订：保护 m_owner（worker 读写 vs detachOwner）
    QMutex m_mutex;
    QWaitCondition m_cond;
    QList<Job> m_queue;
    bool m_quit;
    bool m_draining;              // U1：析构排空，不再接收新 job，但不中止在跑 final/保留末个 final
    volatile bool m_busy;
    DevCaptureDecode m_captureDecode;
    bool m_dropDecode;
    QImage m_devBase;         // 2026-12-23：全尺寸、已套LUT的底图（同一会话NR改动复用；仅worker线程读写）
    QString m_devBaseSrc;     // 该底图对应的原片路径
    QString m_devBaseStamp;
    Lut m_devBaseFilter;     // 隐式共享，持有原表使同路径重载后的 dataKey 不会被误认
    int m_devBaseSat, m_devBaseContrast, m_devBaseBright;
    QString m_devBaseLut;     // 该底图对应的LUT名（冲洗会话内不变）
    bool m_clearDevBase;      // 主线程请求离开/换图后释放底图（mutex保护）
};

