#ifndef PCAM_GALLERYPHOTO_P_H
#define PCAM_GALLERYPHOTO_P_H
#include <QImage>
#include <QThreadPool>
#include <QRunnable>
#include <QCryptographicHash>
#include <QString>
#include "gosclock.h"
#include "jpegmeta.h"

#include "resources_p.h"
#include <QFileInfo>
#include <QFile>
#include <QAtomicInt>
#include <QPainter>
#include <QMutex>
#include <QSharedPointer>
#include <QRectF>
#include <QDateTime>
#ifdef Q_OS_SYMBIAN
#include <hal.h>
#endif

// Immutable once published. Keys refer to the file, never a grading job.
// A gallery frame can be scaled. A developer original must be native size.
class PcamPhotoPixels
{
public:
    QString path, stamp;
    QImage image;
    int orientation;
    PcamPhotoPixels() : orientation(1) {}
    bool matches(const QString &file,const QString &key) const {
        return !image.isNull() && !file.isEmpty() && !key.isEmpty() && path==file && stamp==key;
    }
    static QString fileStamp(const QString &file) {
        const QFileInfo fi(file);
        if (!fi.isFile() || fi.size()<=0) return QString();
        return file+"|"+QString::number(fi.size())+"|"+QString::number(fi.lastModified().toMSecsSinceEpoch());
    }
    static bool room(qint64 extra,qint64 minimum=0) {
#ifdef Q_OS_SYMBIAN
        TInt ram=0, allocated=0;
        User::AllocSize(allocated);
        const qint64 need=qMax(minimum,extra+qint64(PcamResources::plannedKiB())*1024);
        return HAL::Get(HALData::EMemoryRAMFree,ram)==KErrNone && allocated>0 &&
               ram>=need && qint64(allocated)+need<=256*1048576;
#else
        Q_UNUSED(extra); Q_UNUSED(minimum);
        return true;
#endif
    }
};

// One mailbox per selection. Only the decoder reads its unfinished
// destination. The GUI receives a separate, complete native-resolution
// rectangle including the sampling border. Never publish a partial scanline.
class PcamPhotoRegion {
    Q_DISABLE_COPY(PcamPhotoRegion)
    QMutex lock;
    QAtomicInt pending,notice,posted;
    QImage card,partial,scan;
    QString tileKey;
    // Only the worker touches scan and its counters.
    bool cold;
    int copied,nextPercent;
    QRectF wanted;
    QImage pixels;
    QSize source;
    QRect coverage;
    QString path,stamp;
    QByteArray signature;
    GosClock lastCopy;
    static QRectF scale(QRectF unit,QSize s) {
        return QRectF(unit.left()*s.width(),unit.top()*s.height(),
                      unit.width()*s.width(),unit.height()*s.height());
    }
    static QRect bounds(const QRectF &r,QSize s) {
        return r.toAlignedRect().adjusted(-2,-2,2,2).intersected(QRect(QPoint(),s));
    }
public:
    PcamPhotoRegion():pending(0),notice(0),posted(0),cold(false),copied(0),nextPercent(10) {}
    // Called by the worker before the first input window.
    void bind(const QString &file,const QString &version,const QByteArray &edges) { path=file; stamp=version; signature=edges; }
    bool changed() { return notice.fetchAndStoreOrdered(0)!=0; }
    void needScan() { cold=true; }
    // Completed, upright previews only. The GUI owns the bounded cache.
    void postTile(const QImage &image,const QString &key,bool cacheOnly=false,bool draft=false) {
        if (image.isNull() || key.isEmpty()) return;
        QMutexLocker guard(&lock);
        card=image;tileKey=key;partial=QImage();
        if (!draft) cold=false; // worker now has a complete card
        // A tile made from an already decoded frame is for later revisits.
        // Keep it out of the viewer until the matching full frame is ready.
        posted.fetchAndStoreRelease(cacheOnly?2:(draft?3:1));
    }
    bool takeTile(QImage &image,QString &key,bool finished,bool *draft=0) {
        if (!int(posted)) return false;
        QMutexLocker guard(&lock);
        if (!int(posted) || (!finished && int(posted)==2)) return false;
        if (draft) *draft=int(posted)==3;
        posted.fetchAndStoreOrdered(0);
        image=card;key=tileKey;card=QImage();tileKey.clear();
        return !image.isNull() && !key.isEmpty();
    }
    QImage progress(QString &version,QByteArray &edges) {
        QMutexLocker guard(&lock);
        if (!partial.isNull()) { version=stamp; edges=signature; }
        return partial;
    }
    // No disk or camera preview. Take a bounded sample of newly completed
    // JPEG strips, never pixels the decoder has yet to initialise. At most
    // four snapshots, using the same read as the full-resolution result.
    void sample(const QImage &image,int orientation,int rows) {
        const bool turn=orientation>=5;
        const int w=image.width(),h=image.height(),extent=turn?w:h;
        if (rows>=extent || nextPercent>85 || rows*100<extent*nextPercent) return;
        nextPercent+=25;
        if (image.format()!=QImage::Format_RGB32 || extent<32 || stamp.isEmpty() ||
            PcamPhotoPixels::fileStamp(path)!=stamp) { cold=false;return; }
        const bool reverse=orientation==3 || orientation==4 || orientation==6 || orientation==7;
        const int step=(qMax(w,h)+511)/512;
        if (scan.isNull()) {
            scan=QImage((w+step-1)/step,(h+step-1)/step,QImage::Format_RGB32);
            if (scan.isNull()) { cold=false;return; }
            scan.fill(0xff2a2a2au);
        }
        const int total=turn?scan.width():scan.height();
        const int count=rows/step-1; // leave one step for rounding at reversed edges
        if (count<=copied) return;
        const int lo=reverse?total-count:copied,hi=reverse?total-copied:count;
        const int x0=turn?lo:0,x1=turn?hi:scan.width();
        const int y0=turn?0:lo,y1=turn?scan.height():hi;
        uchar *bits=scan.bits(); // detach away from the last GUI snapshot
        if (!bits) { cold=false;return; }
        for (int y=y0;y<y1;++y) {
            const QRgb *src=reinterpret_cast<const QRgb*>(image.constScanLine(qMin(h-1,y*step+step/2)));
            QRgb *dst=reinterpret_cast<QRgb*>(bits+y*scan.bytesPerLine());
            for(int x=x0;x<x1;++x) dst[x]=src[qMin(w-1,x*step+step/2)];
        }
        copied=count;
        QMutexLocker guard(&lock);
        partial=scan;notice.fetchAndStoreRelease(1);
    }
    void reset() {
        QMutexLocker guard(&lock);
        pixels=QImage(); coverage=QRect(); wanted=QRectF();
        pending.fetchAndStoreRelease(0);notice.fetchAndStoreRelease(0);
        posted.fetchAndStoreRelease(0);card=partial=QImage();tileKey.clear();
    }
    // GUI thread. Copy handles only. No file access or pixel copies here.
    bool get(QRectF unit,QImage &out,QRectF &area) {
        QMutexLocker guard(&lock);
        if (unit.isEmpty()) { wanted=QRectF(); pending.fetchAndStoreRelease(0); return false; }
        if (!pixels.isNull()) {
            const QRectF r=scale(unit,source);
            if (coverage.contains(bounds(r,source))) {
                area=r.translated(-coverage.left(),-coverage.top());out=pixels;
                wanted=QRectF();pending.fetchAndStoreRelease(0);return true;
            }
        }
        wanted=unit;pending.fetchAndStoreRelease(1);return false;
    }
    // Worker thread. 'rows' counts decoded source rows after deferred
    // chroma interpolation and EXIF placement, before the next strip.
    void offer(const QImage &image,int orientation,int rows) {
        if (cold) {
            try { sample(image,orientation,rows); } catch (...) { cold=false; }
        }
        if (!int(pending) || (lastCopy.isValid() && lastCopy.elapsed()<100)) return;
        QRectF unit;
        { QMutexLocker guard(&lock); unit=wanted; }
        if (unit.isEmpty()) return;
        const QSize s=image.size();
        const bool turn=orientation>=5;
        const bool reverse=orientation==3 || orientation==4 || orientation==6 || orientation==7;
        if (rows<=0 || rows>=(turn?s.width():s.height())) return;
        const QRect done=turn ? QRect(reverse?s.width()-rows:0,0,rows,s.height()) :
                                QRect(0,reverse?s.height()-rows:0,s.width(),rows);
        const QRect need=bounds(scale(unit,s),s);
        if (need.isEmpty() || !done.contains(need)) return;
        const int limit=1280*1024;
        if (qint64(need.width())*need.height()>limit) return;
        QRect take=need.adjusted(-96,-96,96,96).intersected(done);
        if (qint64(take.width())*take.height()>limit) take=need;
        lastCopy.start();
        // A failed optional copy must never disrupt the original decode.
        try {
            QImage ready=image.copy(take);
            if (ready.isNull() || stamp.isEmpty() || PcamPhotoPixels::fileStamp(path)!=stamp) return;
            QMutexLocker guard(&lock);
            if (wanted.isEmpty() || !take.contains(bounds(scale(wanted,s),s))) return;
            source=s;coverage=take;pixels=ready;
            pending.fetchAndStoreRelease(0);notice.fetchAndStoreRelease(1);
        } catch (...) {}
    }
};

// One final image for every zoom. Only the GUI publishes a completed frame.
// Only explicit selections decode. While paging, retain at most one
// already decoded original. No speculative neighbour reads.
class PcamPhoto
{
public:
    struct Raster {
        QImage pixels;
        QRectF rect,crop;
        QTransform world;
        qint64 key;
        int rows,depth;
        Raster() : key(0),rows(0),depth(0) {}
    };
    struct Frame : PcamPhotoPixels {
        // Immutable request viewport. A rotation can reuse these pixels
        // without changing the maximum decode already completed for them.
        QSize viewport, source;
        // Export uses Qt's JPEG interpolation. A display-only decoder can
        // give different colour samples even at exactly the same size.
        bool qtOriginal;
        // A copied or edited photo can keep both FAT time and size. Compare
        // all small files and both ends of large files. This is not a digest.
        QByteArray sample;
        Frame() : qtOriginal(false) {}
        static QByteArray sampleFile(QFile &file) {
            const qint64 bytes=file.size();
            if (bytes<=0) return QByteArray();
            const int n=jpegSampleEdge(bytes);
            QByteArray end;
            if (bytes>n) {
                if (!file.seek(bytes-n)) return QByteArray();
                end=file.read(n);
                if (!file.seek(0) || end.size()!=n) return QByteArray();
            }
            const QByteArray head=file.peek(n);
            return head.size()==n ? head+end : QByteArray();
        }
        static QString tileKey(const QString &prefix,const QFileInfo &fi,const QByteArray &sample) {
            if (sample.isEmpty() || !fi.isFile()) return QString();
            const QByteArray tag=QCryptographicHash::hash(sample,QCryptographicHash::Sha1).toHex().left(16);
            return prefix+"_t640_"+QString::fromLatin1(tag)+"_"+QString::number(fi.size())+
                "_"+QString::number(fi.lastModified().toMSecsSinceEpoch())+".jpg";
        }
        // Selection and queued card publication already have an exact
        // path from their owner. Do not open a JPEG on the GUI thread.
        static bool tileAt(const QString &name,const QString &tile) {
            const QFileInfo fi(name);
            return !tile.isEmpty() && fi.isFile() && tile.endsWith("_"+QString::number(fi.size())+
                "_"+QString::number(fi.lastModified().toMSecsSinceEpoch())+".jpg");
        }
        static QByteArray readSample(const QString &name) {
            QFile file(name);
            return file.open(QIODevice::ReadOnly | QIODevice::Unbuffered)
                ? sampleFile(file) : QByteArray();
        }
        static bool unchanged(const QString &name,const QByteArray &prior) {
            return prior.isEmpty() || readSample(name)==prior;
        }
        bool currentFile(const QString &name,const QString &key) const {
            return matches(name,key) && unchanged(name,sample);
        }
        bool canRetainOriginal() const {
            return valid() && !sample.isEmpty() && source==image.size() &&
                image.byteCount()<=48000000 && PcamPhotoPixels::room(112*1048576);
        }
        bool valid() const {
            return !image.isNull() && !source.isEmpty() && !viewport.isEmpty() &&
                   !stamp.isEmpty() && !path.isEmpty();
        }
    };
    enum { Zoom=10 };
    // The worker can lend the actual RGB buffer passed into the encoder.
    // This is a display-only layer, never the JPEG, a base or an export.
    void offerRender(const QString &file,const QString &version,const QImage &raw,int exif) {
        if (file.isEmpty() || version.isEmpty() || exif<1 || exif>8 ||
            raw.isNull() || raw.format()!=QImage::Format_RGB32 ||
            qint64(raw.width())*raw.height()>12000000 || !PcamPhotoPixels::room(112*1048576)) return;
        render.path=file;render.stamp=version;render.image=raw;render.orientation=exif;
        render.source=raw.size();
        if (exif>=5) render.source.transpose();
    }
    const Frame &rendered() const { return render; }
    // Rotate the viewport instead of allocating a second 48 MB full image.
    void paintRender(QPainter &p,const QRectF &dst,const QRectF &visibleArea) const {
        const QImage &raw=render.image;
        QTransform matrix;
        switch (render.orientation) {
        case 2: matrix.scale(-1,1);break;
        case 3: matrix.rotate(180);break;
        case 4: matrix.scale(1,-1);break;
        case 5: matrix.scale(-1,1);matrix.rotate(90);break;
        case 6: matrix.rotate(90);break;
        case 7: matrix.scale(-1,1);matrix.rotate(270);break;
        case 8: matrix.rotate(270);break;
        }
        const QRectF bounds=matrix.mapRect(QRectF(raw.rect()));
        if (bounds.isEmpty() || dst.isEmpty()) return;
        const QTransform xf=matrix*QTransform::fromTranslate(-bounds.x(),-bounds.y())
            *QTransform::fromScale(dst.width()/bounds.width(),dst.height()/bounds.height())
            *QTransform::fromTranslate(dst.x(),dst.y());
        const QRectF src=xf.inverted().mapRect(visibleArea).intersected(QRectF(raw.rect()));
        if (src.isEmpty()) return;
        p.save();p.setWorldTransform(xf,true);p.drawImage(src,raw,src);p.restore();
    }
    static QSize fitted(QSize source,QSize viewport) {
        if (source.isEmpty() || viewport.isEmpty()) return QSize();
        source.scale(viewport,Qt::KeepAspectRatio);
        return source;
    }
    static QSize target(QSize source, QSize viewport, int level) {
        if (source.isEmpty() || viewport.isEmpty() || level<=0) return QSize();
        QSize fit=fitted(source,viewport);
        QSize t(qMin(source.width(),fit.width()*level),qMin(source.height(),fit.height()*level));
        while (qint64(t.width())*t.height()>6000000)
            t=QSize(t.width()*3/4,t.height()*3/4);
        return t;
    }
    static QSize finalTarget(QSize source,QSize viewport) {
        if (source.isEmpty() || viewport.isEmpty()) return QSize();
        if (qint64(source.width())*source.height()<=12000000) return source;
        // Larger files keep the old bounded zoom target. For some rotated pictures
        // the old intermediate request was larger than the nominal last one.
        const QSize a=target(source,viewport,6), b=target(source,viewport,Zoom);
        return qint64(a.width())*a.height()>qint64(b.width())*b.height() ? a : b;
    }
    PcamPhoto() : row(-1), shown(0), headerDown(-1), headerFinger(-1), cardKey(0), pressKind(0), loadingMs(0), pinchPending(false), fitPress(false), pendingCard(false), successor(false), timedInk(false) {}
    bool selected(int index,const QString &file) const {
        return index>=0 && index==row && file==path;
    }
    bool matches(int index,const QString &file,QSize port) const {
        return selected(index,file) && port==viewport;
    }
    // Keep the first down of a native/mouse pair even if the final
    // animation frame arrives before its twin or either release.
    void notePress(bool touch,bool fitting=false,bool paired=false) {
        const int kind=touch?1:2;
        if (!paired || kind==pressKind) fitPress=fitting;
        if (!down.isValid() || kind==pressKind || down.elapsed()>100) down.start();
        pressKind=kind;
    }
    bool pressedDuringFit() const { return fitPress; }
    void commitPress() { press=down; down=GosClock(); }
    void loading() {
        if (row>=0 && !shown && !loadingClock.isValid()) loadingClock.start();
    }
    // The delete button stays in the same place when the next file opens.
    // Reject a double contact and wait for a frame or an explicit read error.
    void deleted() { removal.start(); successor=row>=0; }
    bool afterDelete() const { return successor; }
    bool coolingDown() const { return removal.isValid() && removal.elapsed()<450; }
    // A pan may paint only the photo. Only the tick can retire a timed tint.
    void paintedGuard() { timedInk=true; }
    bool refreshGuard(bool changingPage) {
        if (!timedInk || changingPage || coolingDown()) return false;
        timedInk=false;
        return true;
    }
    // A button moving underneath a held finger never acquires that press.
    // A paired mouse report may revoke the original target, never replace it.
    void armHeader(int key,bool paired,int finger=-1) {
        headerDown=key && paired && key!=headerDown ? -1 : key;
        if (!paired || finger>=0) headerFinger=finger;
    }
    bool ownsContact(int finger) const { return finger>=0 && headerFinger==finger; }
    bool nativeHeader(bool includePhoto=false) const {
        return headerFinger>=0 && (headerDown>0 || (includePhoto && headerDown==0));
    }
    int takeHeader(int released=-1) {
        const int key=headerDown>0 && released!=headerFinger ? -1 : headerDown;
        headerDown=headerFinger=-1;
        return key;
    }
    enum { ErrorShown=64, CardShown=128 };
    // Only a complete grid tile, sampled for this selection and actually
    // painted on the window, may stand in for a still-running full read.
    // EXIF drafts, partial scans and offscreen page caches never qualify.
    void forgetCard() {
        if ((shown&CardShown) && headerDown==2) headerDown=-1;
        shown&=~CardShown;
        cardKey=0; cardSample.clear(); cardStamp.clear();
    }
    void verifiedCard(const QImage &im,const QByteArray &sample,const QString &key) {
        if (ready() || im.isNull() || sample.isEmpty() || key.isEmpty()) return;
        if (cardKey!=im.cacheKey() || sample!=cardSample || cardStamp!=key) forgetCard();
        cardKey=im.cacheKey(); cardSample=sample; cardStamp=key;
    }
    bool paintCard(const QImage &im) {
        if (ready() || pendingCard || (shown&CardShown) || cardSample.isEmpty() ||
            im.cacheKey()!=cardKey || im.isNull()) return false;
        shown|=CardShown;
        return true;
    }
    const QByteArray &deleteSample() const {
        return ready()?active.sample:((shown&CardShown)?cardSample:failedSample);
    }
    bool hasDeleteSample() const { return !deleteSample().isEmpty(); }
    bool deleteNeedsFrame() const {
        return !hasDeleteSample() || !(shown&(ready()?2:(ErrorShown|CardShown)));
    }
    bool deleteBlocked(bool deferred=false) const {
        return coolingDown() || deleteNeedsFrame() ||
               (deferred && queuedSample!=deleteSample());
    }
    bool changedCard(const QString &key,const QByteArray &sample) const {
        return (shown&CardShown) && (cardStamp!=key || cardSample!=sample);
    }
    void deferDelete() { queuedSample=deleteSample(); }
    void failedRead(const Frame &frame) {
        forgetCard();
        // Even an undecodable image has an identity. An exhausted
        // thread start or a missing file cannot arm Delete by itself.
        shown&=~ErrorShown;
        failedStamp=frame.stamp;
        failedSample=frame.sample;
    }
    void replacementShown() { if (!failedStamp.isEmpty()) shown|=ErrorShown; }
    void clearFailure() {
        failedStamp.clear();failedSample.clear();shown&=~ErrorShown;
    }
    void resetTiming() {
        forgetCard();
        pinchPending=false;queuedSample.clear();
        press=loadingClock=GosClock(); loadingMs=0;
    }
    // Display rasters belong to this viewport. They never travel with
    // decoded pixels to a spare slot, an export job or another thread.
    struct FirstPaint {
        QImage pixels;
        QTransform world;
        QRectF rect;
        QRect box;
        qint64 key;
        int rows,work,peak,alloc;
        bool used;
        FirstPaint() { reset(); }
        void reset() { key=0; rows=work=peak=alloc=0; used=false; }
        void clear() { reset(); pixels=QImage(); }
        bool reserve(int depth) {
            if (!pixels.isNull()) return pixels.depth()==depth;
            if ((depth!=16 && depth!=32) || !PcamPhotoPixels::room(6*1048576)) return false;
            pixels=QImage(640,360,depth==16 ? QImage::Format_RGB16 : QImage::Format_RGB32);
            return !pixels.isNull();
        }
        bool complete() const { return rows>0 && rows==box.height() && !pixels.isNull(); }
        bool matches(const QImage &im,const QTransform &t,const QRectF &dr,const QRect &v) const {
            return key==im.cacheKey() && world==t && rect==dr && box==v;
        }
    } first;
    int motionDepth(bool back) const { return (back ? homeRaster : doubleRaster).depth; }
    void clearRasters() { first.clear(); homeRaster=Raster(); doubleRaster=Raster(); }
    bool rememberOriginal(const Frame &frame) {
        if (!frame.canRetainOriginal()) return false;
        spare=frame; return true;
    }
    void waitForCard(bool wait) { pendingCard=wait; }
    bool waitingForCard() const { return pendingCard; }
    void leave(bool paging=false) {
        successor=timedInk=pendingCard=false;
        clearRasters();
        clearFailure();retry=GosClock();headerDown=-1;
        render=Frame();
        resetTiming();
        if (ready()) {
            if (active.image.byteCount()<=12*1048576) spare=active;
            else if (!paging || !rememberOriginal(active)) spare=Frame();
        } else if (!paging && spare.image.byteCount()>12*1048576) spare=Frame();
        progressStamp.clear(); progressSample.clear(); region.clear(); active=Frame(); row=-1; shown=0; path.clear(); viewport=QSize();
        zoomTime=GosClock();
    }
    void clear() { leave(); spare=Frame(); }
    void removeCurrent(const QString &next) {
        // Never retain the deleted original. The previous slot may already
        // contain the successor; select() revalidates it before displaying.
        active=Frame();
        const Frame previous=spare.path==next ? spare : Frame();
        leave();
        spare=previous;
    }
    void forgetPrevious() { spare=Frame(); render=Frame(); }
    // Only a failed full read under pressure may consume the large
    // return slot. The slot is empty on retry, so there is no loop.
    bool reclaimPrevious() {
        if ((spare.image.byteCount()<=12*1048576 && render.image.byteCount()<=12*1048576) ||
            PcamPhotoPixels::room(112*1048576)) return false;
        forgetPrevious(); return true;
    }
    // A resume check can arrive after selection, rotation or a fresh read.
    // Drop only the original revision, preserving selection and navigation.
    bool invalidate(const QString &file,const QString &stamp,const QByteArray &prior=QByteArray()) {
        if (spare.matches(file,stamp) && (prior.isEmpty() || spare.sample==prior)) spare=Frame();
        if (!active.matches(file,stamp) || (!prior.isEmpty() && active.sample!=prior)) return false;
        clearRasters(); active=Frame(); shown=0; resetTiming(); opened.start(); zoomTime=GosClock();
        return true;
    }
    void select(int index,const QString &file,QSize port) {
        if (matches(index,file,port)) return;
        if (index<0 || file.isEmpty() || port.isEmpty()) {
            // A return to this grid may keep one verified original in the
            // existing paging slot. A real surface exit still clears it.
            leave(index==-1 && ready() && !active.sample.isEmpty());
            return;
        }
        if (selected(index,file)) {
            // A turn is still the same selection. Keep the press, loading
            // and first-paint clocks even if the decoder is still working.
            shown&=~CardShown;
            clearRasters(); viewport=port; headerDown=-1; pinchPending=false; resetZoom();
            if (ready() && !usable(active,file,port)) {
                active=Frame(); shown=0;
            }
            return;
        }
        Frame hit;
        if (usable(spare,file,port)) hit=spare;
        else if (usable(active,file,port)) hit=active;
        leave(true);
        opened.start(); row=index; path=file; viewport=port;
        active=hit;
        if (ready() && spare.path==path) spare=Frame();
    }
    bool accept(int index,const Frame &frame) {
        if (!matches(index,frame.path,frame.viewport) || !usable(frame,frame.path,viewport)) return false;
        if ((shown&ErrorShown) || (ready() && (active.stamp!=frame.stamp || active.sample!=frame.sample))) {
            headerDown=-1;
            shown&=~(2|4);
        }
        if ((shown&CardShown) && headerDown==2 && cardSample==frame.sample &&
            Frame::tileAt(frame.path,cardStamp)) shown&=~CardShown;
        forgetCard();
        pendingCard=false;
        clearRasters(); clearFailure();render=Frame(); progressStamp.clear(); progressSample.clear(); region.clear(); active=frame;
        if (spare.path==path) spare=Frame();
        return true;
    }
    bool ready() const { return !active.image.isNull(); }
    const Frame &base() const { return active; }
    const QImage &visible() const { return active.image; }
    // Cache the raster for 1x. The optional central 2x crop is prepared
    // only after a first tap; a swipe or pinch does not ask for it.
    static QRectF cropFor(const QImage &image,const QRectF &dr,const QRectF &vis) {
        return QRectF((vis.left()-dr.left())*image.width()/dr.width(),
                      (vis.top()-dr.top())*image.height()/dr.height(),
                      vis.width()*image.width()/dr.width(),vis.height()*image.height()/dr.height());
    }
    void planFit(QPainter &p,const QRectF &where) {
        if (ready()) fitTarget(homeRaster,p,where,QRectF(active.image.rect()),active.image);
    }
    void planDouble(QPainter &p,const QRectF &dr,const QRect &bounds) {
        const QRectF vis=dr.intersected(QRectF(bounds));
        if (ready() && !vis.isEmpty())
            fitTarget(doubleRaster,p,vis,cropFor(active.image,dr,vis),active.image);
    }
    bool needsFit() const {
        const Raster &r=homeRaster;
        return r.rows>=0 && !r.rect.isEmpty() && r.key==active.image.cacheKey() &&
               r.rows<r.world.mapRect(r.rect.toAlignedRect()).height();
    }
    void warmFit(bool home,int lines=64) {
        Raster &r=home ? homeRaster : doubleRaster;
        if (r.rect.isEmpty() || r.rows<0 || r.key!=active.image.cacheKey()) return;
        if (!home && r.pixels.isNull() && !PcamPhotoPixels::room(4*1048576)) return;
        if (!fillFit(r,active.image,lines)) { r.pixels=QImage(); r.rows=-1; }
    }
    bool paintFit(QPainter &p,const QRectF &dr,const QRectF &vis,const QImage &image,bool twice,bool &hit) {
        Raster &r=twice ? doubleRaster : homeRaster;
        if (twice && r.pixels.isNull()) return false;
        const QRectF crop=twice ? cropFor(image,dr,vis) : QRectF(image.rect());
        if (!fitTarget(r,p,vis,crop,image) || (twice && r.pixels.isNull())) return false;
        const QRect box=r.world.mapRect(vis.toAlignedRect());
        const bool cached=r.rows==box.height();
        if (!cached && !fillFit(r,image,0)) {
            r.pixels=QImage(); r.rows=-1; return false;
        }
        p.save();
        p.setWorldTransform(QTransform());
        p.setRenderHint(QPainter::SmoothPixmapTransform,false);
        p.drawImage(box.topLeft(),r.pixels,box);
        p.restore();
        hit=cached;
        return true;
    }
private:
    static bool fitTarget(Raster &r,QPainter &p,const QRectF &where,const QRectF &crop,const QImage &image) {
        const QTransform world=p.worldTransform();
        const int depth=p.device() ? p.device()->depth() : 0;
        if (where.isEmpty() || image.isNull() || image.hasAlphaChannel() ||
            (depth!=16 && depth!=32) ||
            (!world.isIdentity() && world!=QTransform(-1,0,0,-1,640,360) &&
             world!=QTransform(0,-1,1,0,0,360) && world!=QTransform(0,1,-1,0,640,0)) ||
            !QRect(0,0,640,360).contains(world.mapRect(where.toAlignedRect()))) return false;
        if (r.crop!=crop || r.rect!=where || r.world!=world ||
            r.depth!=depth || r.key!=image.cacheKey()) {
            r.pixels=QImage(); r.rows=0;
            r.rect=where; r.crop=crop; r.world=world;
            r.key=image.cacheKey(); r.depth=depth;
        }
        return r.rows>=0;
    }
    static bool fillFit(Raster &r,const QImage &image,int rows) {
        const QRectF where=r.rect;
        const QRect box=r.world.mapRect(where.toAlignedRect());
        const int y=r.rows;
        if (y==box.height()) return true;
        QImage &img=r.pixels;
        if (img.isNull()) {
            try { img=QImage(640,360,r.depth==16 ? QImage::Format_RGB16 : QImage::Format_RGB32); }
            catch (...) { return false; }
            if (img.isNull()) return false;
        }
        const int n=rows ? qMin(rows,box.height()-y) : box.height()-y;
        const QRect band(box.left(),box.top()+y,box.width(),n);
        QPainter f(&img);
        if (!f.isActive()) return false;
        f.setClipRect(band);
        f.fillRect(band,QColor(0x2A,0x2A,0x2A));
        f.setWorldTransform(r.world);
        f.setRenderHint(QPainter::SmoothPixmapTransform,true);
        f.drawImage(where,image,r.crop);
        if (!f.end()) return false;
        r.rows=y+n;
        return true;
    }
public:
    // A failed thread start belongs only to this selection. Give the OS
    // one retry after releasing spare pixels, then show a recoverable error.
    bool launchDelayed() const { return retry.isValid() && retry.elapsed()<500; }
    bool retryLaunch() {
        if (retry.isValid()) return false;
        spare=Frame(); retry.start(); return true;
    }
    void observe(const QSharedPointer<PcamPhotoRegion> &job) { clearFailure();retry=GosClock();region=job; }
    bool newRegion() { return region && region->changed(); }
    bool takeTile(QImage &image,QString &key,bool finished=true,bool *draft=0) {
        return !ready() && region && region->takeTile(image,key,finished,draft);
    }
    QImage progress() { return !ready() && region ? region->progress(progressStamp,progressSample) : QImage(); }
    bool staleProgress(const QString &version,const QByteArray &sample) const {
        return (!progressStamp.isEmpty() && (progressStamp!=version || progressSample!=sample)) ||
            (!failedStamp.isEmpty() && (failedStamp!=version || (!failedSample.isEmpty() && failedSample!=sample)));
    }
    QString progressPainted() {
        if (row<0 || ready() || (shown&16)) return QString();
        shown|=16;
        if (loadingClock.isValid()) loadingMs=loadingClock.elapsed();
        return QString("GAL scan paint idx=%1 pressMs=%2 loadingMs=%3")
            .arg(row).arg(press.isValid()?press.elapsed():-1).arg(loadingMs);
    }
    bool detail(const QRectF &unit,QImage &out,QRectF &area) {
        return !ready() && region && region->get(unit,out,area);
    }
    QString detailPainted(QSize size,qreal zoom) {
        if (row<0 || ready() || (shown&8)) return QString();
        shown|=8;
        return QString("GAL region idx=%1 pixels=%2x%3 zoom100=%4 pressMs=%5 zoomMs=%6")
            .arg(row).arg(size.width()).arg(size.height()).arg(qRound(zoom*100))
            .arg(press.isValid()?press.elapsed():-1).arg(zoomTime.isValid()?zoomTime.elapsed():-1);
    }
    // Keep a pending zoom separate from the controls on a blank page.
    // An already painted tile can be zoomed just like the final frame.
    bool hasFrame() const { return ready() || (shown & 1); }
    void noFrame() {
        if ((shown&CardShown) && headerDown==2) headerDown=-1;
        shown&=~(1|ErrorShown|CardShown);
    }
    qreal navigationZoom(qreal zoom) const { return hasFrame() ? zoom : qreal(1); }
    void watchPinchRelease(bool watch) { pinchPending=watch; }
    bool watchPinchRelease() const { return pinchPending; }
    static bool validPinchPair(const QPointF &a,const QPointF &b,QSize bounds) {
        return !a.isNull() && !b.isNull() && a!=b &&
               a.x()>=0 && a.x()<bounds.width() && a.y()>=0 && a.y()<bounds.height() &&
               b.x()>=0 && b.x()<bounds.width() && b.y()>=0 && b.y()<bounds.height();
    }
    void zoomIntent() { if (!zoomTime.isValid()) zoomTime.start(); }
    void resetZoom() { zoomTime=GosClock(); shown &= ~(4|8); }
    bool displayed(int index,const QString &file) const { return (shown&1) && selected(index,file); }
    QString painted(const QImage &img,qreal zoom) {
        if (row<0 || img.isNull()) return QString();
        const bool full=ready() && img.cacheKey()==active.image.cacheKey();
        const bool developed=!full && !render.image.isNull() && img.cacheKey()==render.image.cacheKey();
        const int flags=1 | (full ? 2 : 0) | (full && zoom>1.01 ? 4 : 0) | (developed ? 32 : 0);
        const int changed=flags & ~shown;
        if (!changed) return QString();
        if (!shown && loadingClock.isValid()) loadingMs=loadingClock.elapsed();
        shown|=flags;
        return QString("GAL paint idx=%1 layer=%2 ms=%3 size=%4x%5 zoom100=%6 new=%7 zoomMs=%8 pressMs=%9 loadingMs=%10")
            .arg(row).arg(full?"final":developed?"render":"tile").arg(opened.elapsed())
            .arg(developed?render.source.width():img.width()).arg(developed?render.source.height():img.height())
            .arg(qRound(zoom*100)).arg(changed).arg(zoomTime.isValid()?zoomTime.elapsed():-1)
            .arg(press.isValid()?press.elapsed():-1).arg(loadingMs);
    }
private:
    static bool usable(const Frame &f,const QString &file,QSize port) {
        if (f.path!=file || !f.valid()) return false;
        const QSize need=finalTarget(f.source,port);
        return !need.isEmpty() && f.image.width()>=need.width() && f.image.height()>=need.height();
    }
    Frame render;
    int row,shown,headerDown,headerFinger;
    QString path;
    QSize viewport;
    Frame active,spare;
    Raster homeRaster,doubleRaster;
    QSharedPointer<PcamPhotoRegion> region;
    qint64 cardKey;
    QString cardStamp;
    QByteArray cardSample;
    QString progressStamp,failedStamp;
    QByteArray progressSample,failedSample,queuedSample;
    GosClock opened,zoomTime,down,press,loadingClock,removal,retry;
    int pressKind;
    qint64 loadingMs;
    bool pinchPending,fitPress,pendingCard,successor,timedInk;
};
#endif
