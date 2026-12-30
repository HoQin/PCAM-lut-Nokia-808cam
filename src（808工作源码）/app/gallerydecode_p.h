#include "galleryphoto_p.h"
class GalDec : public QThread
{
public:
    struct JobTime {
        GosClock age;
        int start,prepare,decode,end;
        JobTime() : start(0),prepare(0),decode(0),end(0) {}
        QString report(int row,int wake,int check) const {
            return QString("GAL job idx=%1 queueMs=%2 prepMs=%3 decodeMs=%4 afterMs=%5 wakeMs=%6 checkMs=%7")
                .arg(row).arg(start).arg(prepare-start).arg(decode-prepare).arg(end-decode).arg(wake-end).arg(check-wake);
        }
    } time;
    GalDec(const QString &path, int idx, const QSize &target, bool fast = false) : m_path(path), m_idx(idx), m_target(target), m_final(false), m_wantTile(false), m_afterDelete(false), m_qtOriginal(false), m_noRetry(false), m_orientation(1), m_fast(fast), m_grid(false), m_stop(0), m_skipExtras(0), m_cardChecked(0), m_activeSlot(0), m_altIndex(-1), m_draft(false) {}
    void setGridThumbnail() { m_grid=true; }
    enum Use { Normal, Grid, Rail, Final, FinalWithDraft, FinalCheck, FinalAfterDelete };
    // Snapshot candidates before start. No file list or UI pointers cross threads.
    struct GridPlan {
        typedef QPair<int,QString> Tile;
        QList<Tile> extra;
        QStringList cold;
        QString deferred;
        int bypass,scroll;
        bool tall, optional;
        QStringList pictured; // transient EXIF cards already on screen
        QThreadPool *writer;
        GridPlan() : bypass(0), scroll(0), tall(false), optional(false), writer(0) {}
    };
    // UI reads only immutable request fields while running. A scroll never
    // cancels the original row's normal near-viewport retention policy.
    bool draft() const { return m_draft; }
    QImage railGrid() const { return m_card; } // after join, before square crop
    bool optionalGrid() const { return m_grid && m_plan.optional; }
    void restrictGrid(int scroll,bool tall) {
        if (m_plan.scroll!=scroll || m_plan.tall!=tall) m_skipExtras.fetchAndStoreRelease(1);
    }
    // Result identity may differ from the request. Read these only after finish.
    int thumbIndex() const { return m_altIndex<0 ? m_idx : m_altIndex; }
    QString thumbPath() const { return m_altIndex<0 ? m_path : m_altPath; }
    void passGridHints(GridPlan &next) const {
        next.cold=m_plan.cold;
        if (m_altIndex>=0) next.deferred=m_path;
        next.bypass=m_altIndex<0 ? 0 : m_plan.bypass+1;
    }
    // Qt 4 can return from start() with neither running nor finished set.
    // No slot ever owns a thread which was not actually started.
    static GalDec *launch(const QString &path, int index, const QSize &target, bool fast,
                          Priority priority, Use use=Normal, const QString &cache=QString(),
                          QObject *receiver=0, const char *slot=0, const GridPlan *plan=0,
                          const PcamPhoto::Frame *card=0) {
        GalDec *job=0;
        try {
            job=new GalDec(path,index,target,fast);
            if (!job) return 0;
            if (card && card->valid() && card->path==path && use==Normal) {
                job->m_card=card->image;
                job->m_displaySize=card->source;
                job->m_sourceKey=card->stamp;
                job->m_sample=card->sample;
            }
            if (use==Grid) { job->setGridThumbnail(); if (plan) job->m_plan=*plan; }
            job->m_afterDelete=use==FinalAfterDelete;
            job->m_final=(use==Final || use==FinalWithDraft || use==FinalCheck || job->m_afterDelete);
            if (job->m_final) {
                job->time.age.start();
                job->m_wantTile=cache.isEmpty();
                job->m_draft=use==FinalWithDraft || (job->m_afterDelete && !cache.isEmpty());
                if (use==FinalCheck || job->m_draft) job->m_checkKey=cache;
                job->m_fast=false;
                try { job->m_region=QSharedPointer<PcamPhotoRegion>(new PcamPhotoRegion); } catch (...) {}
            }
            if (use==Rail) {
                job->m_rail=cache;
                if (plan) job->m_plan.writer=plan->writer;
                if (card && card->path==path && !card->stamp.isEmpty() && !card->image.isNull()) {
                    job->m_card=card->image;
                    job->m_sourceKey=card->stamp;
                }
                if (!receiver || !slot || !connect(job,SIGNAL(finished()),receiver,slot,Qt::QueuedConnection)) {
                    delete job; return 0;
                }
            }
            // A finished signal can save the remainder of a 50 ms poll.
            // The timer remains the fallback if the thread has not joined.
            if ((job->m_final || job->m_grid) && receiver && slot)
                connect(job,SIGNAL(finished()),receiver,slot,Qt::QueuedConnection);
            job->start(priority);
        } catch (...) {}
        if (job && (job->isRunning() || job->isFinished())) return job;
        delete job;
        return 0;
    }
    QSharedPointer<PcamPhotoRegion> region() const { return m_region; }
    QString thumbStamp() const { return m_stamp; }
    // The key is immutable from launch. No GUI access to worker pixels.
    bool checkedCard(const QString &key,QByteArray &sample) {
        // Paired with the release after the final reader's sole sample write.
        if (!m_cardChecked.fetchAndAddAcquire(0) || key.isEmpty() || key!=m_checkKey) return false;
        sample=m_sample;
        return !sample.isEmpty();
    }
#ifdef Q_OS_SYMBIAN
    bool pauseDirect() {
        if (m_region) m_region->reset();
        return m_final && m_pause.pause();
    }
    bool resumeDirect() { return m_final && m_pause.resume(); }
    bool waitingForRead() const { return int(m_pause.waitingRead)!=0; }
#endif
    // A navigation or lifecycle cancellation wins over a late source check.
    // All readers still treat either value as a stop.
    enum { SourceChanged=2 };
    bool sourceChanged() const { return int(m_stop)==SourceChanged; }
    void requestStop(bool changed=false) {
        if (changed) m_stop.testAndSetOrdered(0,SourceChanged);
        else m_stop.fetchAndStoreRelease(1);
#ifdef Q_OS_SYMBIAN
        m_pause.cancel();
#endif
    }   // r101：析构时协作停止；v38 跨线程用原子
    bool wasStopped() const { return int(m_stop) != 0; }
    bool noRetry() const { return m_noRetry; } // Read only after join.
    QImage result() const { return m_img; }
    QString requestPath() const { return m_path; }
    QString path() const {
        // The deletion guard needs the actual file in use. The row-retention
        // guard uses requestPath() instead. Candidates are immutable after start.
        if (m_grid) {
            const int slot=m_activeSlot.fetchAndAddOrdered(0);
            if (slot>0) return m_plan.extra.at(slot-1).second;
        }
        return m_path;
    }
    int index() const { return m_idx; }
    QSize target() const { return m_target; }
    PcamPhoto::Frame frame() const {
        PcamPhoto::Frame f;
        f.path=m_path; f.stamp=m_sourceKey; f.source=m_displaySize; f.sample=m_sample;
        f.viewport=m_target; f.image=m_img;
        f.orientation=m_orientation; f.qtOriginal=m_qtOriginal;
        return f;
    }

protected:
    void run()
    {
        if (m_final) time.start=int(time.age.elapsed());
        // An exception must never leave a QThread entry point. A failed decode
        // returns an empty result. Only explicit requestStop() means cancelled.
        try {

            PcamResources::Active read(m_grid ? PcamResources::Thumb :
                    m_rail.isEmpty() ? PcamResources::Visible : PcamResources::Rail);
            if (!m_card.isNull() && m_rail.isEmpty()) {
                // The GUI can leave the viewer immediately. No full-size resize on tap.
                if (!wasStopped() && sourceStamp()==m_sourceKey) {
                    m_img=m_card.scaled(m_target,Qt::KeepAspectRatio,Qt::SmoothTransformation);
                    if (wasStopped() || sourceStamp()!=m_sourceKey) m_img=QImage();
                }
                m_card=QImage();
            } else runDecode();
            // A picker card can come from RAM or a second JPEG reader.
            // Recheck its source in the worker before handing pixels to the UI.
            if (!m_final && !m_grid && m_rail.isEmpty() && !m_img.isNull() &&
                !wasStopped() && !PcamPhoto::Frame::unchanged(m_path,m_sample))
                m_img=QImage();
        } catch (...) { m_img=QImage(); }
        if (m_final) time.end=int(time.age.elapsed());

    }
private:
    QString m_rail;
    QSharedPointer<PcamPhotoRegion> m_region;

    QString sourceStamp() const {
        return PcamPhotoPixels::fileStamp(m_path);
    }
    // Keep the file-backed size probe for the Qt fallback. Stop further disk
    // reads on a swipe. Qt may still return a partial frame after EOF, so the
    // caller checks the stop flag again before rotation and publication.
    class InputFile : public QFile {
        const GalDec &owner;
    public:
        InputFile(const QString &path,const GalDec &job) : QFile(path),owner(job) {}
    protected:
        qint64 readData(char *data,qint64 len) {
            return owner.wasStopped() ? -1 : QFile::readData(data,len);
        }
    };
public:
    static QString railFile(const QString &rail,const QString &key) {
        if (rail.isEmpty() || key.isEmpty()) return QString();
        return QFileInfo(rail).absolutePath()+"/"+QFileInfo(key).fileName().replace(20,6,"_rail_");
    }
    static QImage railSquare(const QImage &tile) {
        QImage sq=tile.scaled(64,64,Qt::KeepAspectRatioByExpanding,Qt::SmoothTransformation);
        if (sq.width()<64 || sq.height()<64) return QImage();
        return sq.copy((sq.width()-64)/2,(sq.height()-64)/2,64,64);
    }
    static bool storeRail(const QString &cache,const QImage &image) {
        if (image.size()!=QSize(64,64)) return false;
        QDir().mkpath(QFileInfo(cache).absolutePath());
        const QString tmp=cache+".tmp";
        if (image.save(tmp,"JPG",85)) {
            QFile::remove(cache);
            if (QFile::rename(tmp,cache)) return true;
        }
        QFile::remove(tmp);
        return false;
    }
private:
    // Do not put optional JPEG compression or a slow cache rename between
    // decoding a visible image and publishing it. No window pointer escapes.
    class CacheCopy : public QRunnable {
        QString source,key,buttonFile;
        QImage pixels;
    public:
        CacheCopy(const QString &p,const QString &k,const QImage &image,const QString &rail)
            : source(p),key(k),buttonFile(rail),pixels(image) {}
        void run() {
            try {
                PcamResources::Storage permit(PcamResources::Tile);
                if (!permit.granted() || key.isEmpty() || key!=galThumbCachePathFor(source)) return;
                GosClock elapsed; elapsed.start();
                if (PcamResources::cachePressure()) return;
                if (buttonFile.isEmpty()) galThumbCacheStore(key,pixels);
                else storeRail(buttonFile,pixels);
                // Never recompute a destination from a possibly ejected card.
                // Only the sampled cache for this revision can be stale.
                if (!QFileInfo(source).exists()) QFile::remove(buttonFile.isEmpty()?key:buttonFile);
                if (elapsed.elapsed()>=200) GLOG(QString("GAL cache copy ms=%1").arg(elapsed.elapsed()));
            } catch (...) {} // Optional storage failure never invalidates a displayable card.
        }
    };
    void persist(const QString &key,const QImage &pixels,const QString &button=QString()) {
        if (int(m_stop) || key.isEmpty() || pixels.isNull() || !PcamResources::canStart(PcamResources::Tile)) return;
        try {
            if (!m_plan.writer) { CacheCopy(m_path,key,pixels,button).run(); return; }
            // The pool admits one shallow copy. On contention retain the
            // live tile in RAM and leave the disk cache cold.
            tryGalleryTask(*m_plan.writer,new CacheCopy(m_path,key,pixels,button));
        } catch (...) {}
    }
    void readRail() {
        // A grid hit already has its EXIF orientation. Use it only to
        // supply the button, keeping both cache keys on the same revision.
        if (int(m_stop) || m_rail!=railThumbCachePathFor(m_path)) { requestStop(); return; }
        const QString key=galThumbCachePathFor(m_path);
        if (key.isEmpty() || int(m_stop)) return;
        m_stamp=key;
        if (!m_card.isNull() && m_sourceKey==key && qMin(m_card.width(),m_card.height())>=64) {
            m_img=railSquare(m_card);
            if (!m_img.isNull()) {
                if (int(m_stop) || key!=galThumbCachePathFor(m_path)) {
                    requestStop(); m_img=QImage();
                } else GLOG("RAIL reuse verified RAM tile");
                return;
            }
        }
        m_card=QImage();
        const QString cache=railFile(m_rail,key);
        {
            QFile rail(cache);
            QImageReader cached(&rail,"JPG");
            if (rail.open(QIODevice::ReadOnly) && cached.size()==QSize(64,64) && !int(m_stop)) {
                m_img=cached.read();
                if (rail.error()!=QFile::NoError || !jpegReadEnded(rail,rail.size())) m_img=QImage();
                if (!m_img.isNull()) {
                    if (int(m_stop) || key!=galThumbCachePathFor(m_path)) {
                        requestStop(); m_img=QImage();
                    }
                    if (!int(m_stop)) GLOG("RAIL button cache hit");
                    return;
                }
            }
        }
        if (int(m_stop)) return;
        bool fresh=false;
        m_img=galThumbCacheLoad(key);
        if (!m_img.isNull() && qMin(m_img.width(),m_img.height())>=64) {
            m_card=m_img;
            GLOG("RAIL reuse grid tile");
        } else {
            m_img=QImage();
            // Only verified 808 originals can use their embedded camera preview.
            // A processed JPEG may still carry the original's EXIF thumbnail.
            if (!int(m_stop) && QFileInfo(m_path).fileName().size()==12) {
                int orientation=1;
                const QImage thumb=jpegViewerPreview(m_path,&orientation);
                if (qMin(thumb.width(),thumb.height())>=64) {
                    m_img=thumb;
                    GLOG("RAIL reuse camera EXIF");
                }
            }
            if (m_img.isNull() && !int(m_stop)) {
                GLOG("RAIL cold grid decode");
                decode();
                if (!m_img.isNull() && !int(m_stop)) { m_card=m_img; fresh=true; }
            }
        }
        if (int(m_stop) || key!=galThumbCachePathFor(m_path) ||
            m_rail!=railThumbCachePathFor(m_path)) {
            requestStop(); m_img=QImage(); return;
        }
        if (m_img.isNull()) return;
        m_img=railSquare(m_img);
        if (m_img.isNull() || int(m_stop)) return;
        if (fresh) persist(key,m_card);
        else if (m_card.isNull() && !cache.isEmpty()) persist(key,m_img,cache);
    }
    // A camera EXIF thumbnail is a temporary grid layer only. It never
    // enters the stamped full tile cache, deletion or export paths.
    QImage draftFor(const QString &file) {
        if (m_plan.optional || m_plan.pictured.contains(file) || int(m_stop) ||
            QFileInfo(file).fileName().size()!=12) return QImage();
        int orientation=1;
        return jpegViewerPreview(file,&orientation);
    }
    // One cheap lookup for both the head and other visible cells. An EXIF
    // preview is never persisted as a decoded tile.
    QImage gridPreview(const QString &file,const QString &key,bool extra,bool &draft) {
        QImage image;
        if (!extra || QFileInfo(key).isFile()) image=galThumbCacheLoad(key);
        if (image.isNull() && !(extra && int(m_skipExtras))) {
            image=draftFor(file);
            draft=!image.isNull();
        }
        return image;
    }
    // Extra cells never start an original decode. Keep the actual path
    // visible to deletion from the first stamp read through validation.
    void tryVisibleHit() {
        if (m_plan.bypass>=9) return;
        try {
            for (int n=0;n<m_plan.extra.size();++n) {
                const GridPlan::Tile &tile=m_plan.extra.at(n);
                if (m_plan.cold.contains(tile.second)) continue;
                m_activeSlot.fetchAndStoreOrdered(n+1);
                if (m_stop.fetchAndAddOrdered(0) || int(m_skipExtras)) break;
                const QString key=galThumbCachePathFor(tile.second);
                if (int(m_stop) || int(m_skipExtras)) break;
                if (!key.isEmpty()) {
                    bool draft=false;
                    const QImage image=gridPreview(tile.second,key,true,draft);
                    if (int(m_stop) || int(m_skipExtras)) break;
                    if (!image.isNull()) {
                        m_altPath=tile.second; m_altIndex=tile.first;
                        m_stamp=key; m_img=image; m_draft=draft;
                        return;
                    }
                }
                if (m_plan.cold.size()<10) m_plan.cold.append(tile.second);
            }
        } catch (...) {} // A miss or allocation failure still allows the head.
        m_activeSlot.fetchAndStoreOrdered(0);
    }
    void runDecode()
    {
        if (int(m_stop)) return;
        if (!m_rail.isEmpty()) { readRail(); return; }
        if (!m_grid) { decode(); return; }
        // Only the grid uses the JPEG thumbnail cache. The quick/full and rail decoders stay independent.
        const qint64 started = QDateTime::currentMSecsSinceEpoch();
        // A deferred head was cold in the immediately preceding dispatch.
        // Do not keep opening its missing cache file for each subsequent hit.
        const bool deferred=!m_plan.extra.isEmpty() && m_plan.deferred==m_path;
        if (deferred) tryVisibleHit();
        if (m_img.isNull()) {
            if (int(m_stop)) return;
            m_stamp = galThumbCachePathFor(m_path);
            if (int(m_stop)) return;
            if (m_stamp.isEmpty()) { requestStop(true); return; }
            m_img=gridPreview(m_path,m_stamp,false,m_draft);
            if (!deferred && m_img.isNull() && !m_plan.extra.isEmpty()) tryVisibleHit();
        }
        const bool hit = !m_img.isNull();
        if (!hit && !int(m_stop)) {
            decode();
        }
        if (int(m_stop) || m_stamp != galThumbCachePathFor(thumbPath())) {
            requestStop(true); m_img=QImage(); return; // discard a late result if its source changed
        }
        if (!hit) persist(m_stamp,m_img);
        GLOG(QString("GAL thumb worker idx=%1 hit=%2 size=%3x%4 ms=%5").arg(thumbIndex()).arg(m_draft ? 2 : int(hit))
             .arg(m_img.width()).arg(m_img.height()).arg(QDateTime::currentMSecsSinceEpoch()-started));
    }
private:
    void decode()
    {
        if (int(m_stop)) return;
        // Take the identity before reading any bytes, never attach a newly
        // replaced file's cache key to an earlier frame. Grid and rail jobs
        // have separate stamped keys and their own publication checks.
        const bool viewer=!m_grid && m_rail.isEmpty();
        GosClock decodeClock;
        if (viewer || m_grid) decodeClock.start();
        if (viewer) m_sourceKey=sourceStamp();
        if (int(m_stop)) return;
        if (m_final && m_sourceKey.isEmpty()) return;
        if (m_final || m_grid) GLOG(QString("GAL file header idx=%1 grid=%2").arg(m_idx).arg(int(m_grid)));
        int exifO=1;
        QString tileKey=m_checkKey;
        bool needSample=m_draft && m_region && !tileKey.isEmpty(),haveOrientation=false;
        if (m_final && m_wantTile && m_region) {
            try {
                tileKey=galThumbCachePathFor(m_path);
                if (wasStopped()) return;
                QImage preview=tileKey.isEmpty()?QImage():galThumbCacheLoad(tileKey);
                if (wasStopped()) return;
                needSample=preview.isNull();
                if (needSample) {
                    preview=jpegViewerPreview(m_path,&exifO);
                    haveOrientation=true;
                }
                if (wasStopped()) return;
                if (!preview.isNull() && !tileKey.isEmpty()) {
                    if (sourceStamp()!=m_sourceKey || tileKey!=galThumbCachePathFor(m_path)) {
                        requestStop(true);return;
                    }
                    m_region->postTile(preview,tileKey,false,needSample);
                    GLOG(QString("GAL selected preview idx=%1 from=%2 ms=%3 size=%4x%5")
                        .arg(m_idx).arg(needSample?"exif":"disk").arg(decodeClock.elapsed())
                        .arg(preview.width()).arg(preview.height()));
                } else m_region->needScan();
            } catch (...) {}
        }
        if (!haveOrientation && !wasStopped()) exifO=jpegExifOrientationFile(m_path);
        m_orientation=exifO;
        if (wasStopped()) return;
        InputFile file(m_path,*this);
        if (!file.open(QIODevice::ReadOnly)) return;
        if (viewer) {
            // Reuse the worker's probe handle. Leave byte zero available for Qt.
            m_sample=PcamPhoto::Frame::sampleFile(file);
            if (m_final && m_sample.isEmpty()) { requestStop(true); return; }
            if (!tileKey.isEmpty()) {
                const QString suffix=PcamPhoto::Frame::tileKey(QString(),QFileInfo(m_path),m_sample);
                if (suffix.isEmpty() || !tileKey.endsWith(suffix)) { requestStop(true); return; }
                if (!m_checkKey.isEmpty()) m_cardChecked.fetchAndStoreRelease(1);
            }
            if (wasStopped()) return;
            if (file.pos()!=0 && !file.seek(0)) return;
            if (m_region) m_region->bind(m_path,m_sourceKey,m_sample);
        }
        QImageReader rd(&file);
        QSize sz = rd.size();
        if (int(m_stop)) return;
        if (!sz.isEmpty() && !m_target.isEmpty()) {
            const QByteArray format=rd.format().toLower();
            const bool jpeg=format=="jpeg" || format=="jpg";
            const bool swap = (exifO == 5 || exifO == 6 || exifO == 7 || exifO == 8);
            QSize t(swap ? sz.height() : sz.width(), swap ? sz.width() : sz.height());
            if (viewer && !m_sourceKey.isEmpty()) m_displaySize=t;
            QSize target=m_target;
            if (m_final) {
                target=PcamPhoto::finalTarget(t,m_target);
                if (target.isEmpty()) return;
            }
            if (m_final) t=target;
            else t.scale(target, Qt::KeepAspectRatio);
            if (swap) t = QSize(t.height(), t.width());       // 换回原图raw解码尺寸
            if (t.isEmpty()) return;
            if (m_fast) rd.setQuality(49);                     // Qt JPEG: <50 => JDCT_IFAST + 不做 fancy upsampling/平滑二次缩放
            PcamResources::FrameClaim galleryFrame(t.width(),t.height(),8);
            if (t!=sz) rd.setScaledSize(t);
            if (m_final) time.prepare=int(time.age.elapsed());
            bool nativeOk = false, direct = false;
#ifdef Q_OS_SYMBIAN
            int nerr = 0, nstage = 0;
            // Preserve the existing 2x-area allowance, but reject an oversized
            // DCT result before CFbsBitmap + QImage allocation and EXIF rotation.
            // The largest permitted 6 MP target still gets the same allowance.
            const qint64 area = (qint64)target.width() * target.height();
            const int nativeLimit = (int)(2 * qMin<qint64>(area, Q_INT64_C(6000000)));
            if (m_final || m_grid)
                GLOG(QString("GAL file ICL idx=%1 raw=%2x%3 headerMs=%4").arg(m_idx)
                     .arg(sz.width()).arg(sz.height()).arg(decodeClock.elapsed()));
            // A native plugin may require its own sharing mode. Relinquish
            // Qt's probe handle before the full image opens with the server.
            if (m_final) { rd.setDevice(0); file.close(); }
            if (m_final) m_pause.source(m_path,m_sourceKey,m_stop,m_sample);
            // The 808 offers a 500 x 375 DCT level for these 12 MP files.
            // Do not lower any other size or route a full photo through this path.
            const bool tile=m_grid || !m_rail.isEmpty();
            const bool eighth=jpeg && (sz==QSize(4000,3000) || sz==QSize(3000,4000));
            // Only the automatically selected successor, only on a cache miss.
            // EXIF and partial scans can never authorise Delete. A whole,
            // validated tile goes through the normal paint and release checks.
            if (m_afterDelete && needSample && eighth && !tileKey.isEmpty() &&
                !wasStopped() && PcamPhotoPixels::room(2*1048576)) {
                try {
                    QImage card=GalleryJpeg::thumbnail(m_path,sz.width(),sz.height(),&m_stop);
                    if (wasStopped()) return;
                    if (!card.isNull() && exifO!=1) card=jpegOrientImage(card,exifO);
                    if (!card.isNull()) {
                        if (sourceStamp()!=m_sourceKey || tileKey!=galThumbCachePathFor(m_path)) {
                            requestStop(true); return;
                        }
                        if (wasStopped()) return;
                        m_region->postTile(card,tileKey);
                        needSample=false;
                        GLOG(QString("GAL successor idx=%1 ms=%2 size=%3x%4").arg(m_idx)
                            .arg(decodeClock.elapsed()).arg(card.width()).arg(card.height()));
                    }
                } catch (...) {
                    // A failed optional tile must not take down the final read.
                }
                if (wasStopped()) return;
            }
            if (tile && eighth && m_target==QSize(640,480)) {
                GosClock watch; watch.start();
                m_img=GalleryJpeg::thumbnail(m_path,sz.width(),sz.height(),&m_stop);
                if (wasStopped()) { m_img=QImage(); return; }
                nstage=9;
                GLOG(QString("GAL eighth idx=%1 ok=%2 ms=%3").arg(m_idx).arg(!m_img.isNull()).arg(watch.elapsed()));
            }
            if (m_img.isNull()) m_img=symbianNativeJpegDecode(m_path,t,&nerr,&nstage,
                                         nativeLimit,&m_stop,tile,m_final ? exifO : 1,m_final || tile,t==sz,
                                         m_pause,m_region.data(),jpeg,m_noRetry);
            if (int(m_stop)) { m_img = QImage(); return; }   // 取消时不再进入 Qt 的第二遍解码
            if (m_noRetry) {
                if (m_region) m_region->reset();
                GLOG("GAL direct read interrupted or premature JPEG end");
                return;
            }
            if (m_final && !m_img.isNull() &&
                (m_img.width()<target.width() || m_img.height()<target.height())) {
                GLOG("GAL under target -> file reader");
                m_img=QImage();
            }
            if (!m_img.isNull()) {
                nativeOk = true;
                direct = nstage==7;
                GLOG(QString("GAL DEC native idx=%1 req=%2x%3 got=%4x%5 fast=%6 path=%7").arg(m_idx).arg(t.width()).arg(t.height()).arg(m_img.width()).arg(m_img.height()).arg(m_fast ? 1 : 0).arg(direct ? "direct" : nstage==9 ? "eighth" : "ICL"));
            } else {
                if (m_final) {
                    if (wasStopped() || !file.open(QIODevice::ReadOnly)) return;
                    rd.setDevice(&file);
                    if (t!=sz) rd.setScaledSize(t);
                }
                GLOG(QString("GAL DEC native failed idx=%1 req=%2x%3 err=%4 stage=%5 -> Qt fallback").arg(m_idx).arg(t.width()).arg(t.height()).arg(nerr).arg(nstage));
            }
#endif
            if (!nativeOk && !wasStopped()) {
                m_img=rd.read();
                if ((jpeg && !m_img.isNull() && !(m_final && t==sz && m_img.size()==sz
                     ? GalleryJpeg::complete(file,m_img,&m_stop) : jpegReadEnded(file))) || file.error()!=QFile::NoError)
                    m_img=QImage();
                // The Qt fallback must consume the complete JPEG. Never pass
                // a recovered partial image to the developer.
                if (jpeg && m_final && t==sz && m_img.size()==sz && !wasStopped() &&
                    m_img.format()==QImage::Format_RGB32 && file.pos()==file.size()) {
                    char soi[2];
                    m_qtOriginal=file.seek(0) && file.read(soi,2)==2 && file.error()==QFile::NoError &&
                        uchar(soi[0])==255 && uchar(soi[1])==216;
                }
            }
            if (int(m_stop)) { m_img = QImage(); return; }   // v43：读中取消 → 不旋转/不交结果，并立即释放读出的全尺寸QImage（原先会留在thread对象里占46MB）
            const bool oriented=nativeOk && m_final;
            // 审计修复：native/异常解码结果若远超目标（如 ReductionFactor 回退为1），先缩回目标再旋转/缓存/交付，防单张12MP缩略图36MB入缓存
            if (!m_img.isNull() && target.isValid() && (qint64)m_img.width() * m_img.height() > (qint64)target.width() * target.height() * 2) {
                const QSize rawTarget = swap && !oriented ? QSize(target.height(), target.width()) : target;
                m_img = m_img.scaled(rawTarget, Qt::KeepAspectRatio, Qt::FastTransformation);
                GLOG(QString("GAL DEC clamped oversize result idx=%1 -> %2x%3 (target %4x%5)").arg(m_idx).arg(m_img.width()).arg(m_img.height()).arg(target.width()).arg(target.height()));
            }
            if (int(m_stop)) { m_img = QImage(); return; }
            // EXIF 5/7 normally rotate and then mirror, keeping three
            // large buffers live. Transpose directly with the FBS copier.
            if (!oriented && !m_img.isNull() && exifO!=1) {
                if (m_final && exifO>=5 && exifO<=8 && m_img.format()==QImage::Format_RGB32) {
                    QImage turn(m_img.height(),m_img.width(),QImage::Format_RGB32);
                    if (turn.isNull() || !galleryCopyRgb(m_img.constBits(),m_img.bytesPerLine(),
                        m_img.width(),m_img.height(),exifO,reinterpret_cast<QRgb*>(turn.bits()),
                        turn.bytesPerLine()/4,&m_stop)) { m_img=QImage(); return; }
                    m_img=turn;
                } else m_img=jpegOrientImage(m_img,exifO);
            }
            if (int(m_stop)) { m_img = QImage(); return; }   // v43：旋转期间取消也立即释放全尺寸结果
            if (m_final) time.decode=int(time.age.elapsed());
            if (m_final)
                GLOG(QString("GAL decode idx=%1 ms=%2 native=%3 direct=%4 source=%5x%6 pixels=%7x%8")
                     .arg(m_idx).arg(decodeClock.elapsed()).arg(nativeOk && !direct?1:0).arg(direct?1:0)
                     .arg(m_displaySize.width()).arg(m_displaySize.height()).arg(m_img.width()).arg(m_img.height()));
            // Direct baseline decoding uses Qt 4.8's full-size chroma IDCT.
            // ICL, scaled images and frames without a source sample stay out.
            const bool exactDirect=direct && m_final && !m_fast && t==sz && jpeg && !m_sample.isEmpty();
            m_qtOriginal=((m_qtOriginal && !nativeOk) || exactDirect) && m_img.size()==m_displaySize &&
                m_img.format()==QImage::Format_RGB32 && exifO>=1 && exifO<=8;
            if (needSample && !tileKey.isEmpty() && !m_img.isNull() && !wasStopped()) {
                // Keep an upright card for revisits even when the full frame
                // is too large to retain. No extra JPEG pass or cache write.
                try {
                    QImage smallCard=m_img;
                    if (qMax(m_img.width(),m_img.height())>512)
                        smallCard=m_img.scaled(512,512,Qt::KeepAspectRatio,Qt::FastTransformation);
                    if (!wasStopped() && !smallCard.isNull() && sourceStamp()==m_sourceKey &&
                        tileKey==galThumbCachePathFor(m_path)) m_region->postTile(smallCard,tileKey,true);
                } catch (...) {}
            }
            if (viewer && !m_sourceKey.isEmpty() && sourceStamp()!=m_sourceKey) {
                requestStop(true); m_img=QImage(); return;
            }
        }
    }
private:
    QString m_path;
    int m_idx;
    QSize m_target;
    QSize m_displaySize;
    QString m_sourceKey;
    QByteArray m_sample;
    QImage m_card;
    QString m_checkKey;
    bool m_final, m_wantTile, m_afterDelete, m_qtOriginal, m_noRetry;
    int m_orientation;
    bool m_fast, m_grid;
    QString m_stamp;
    QImage m_img;
    QAtomicInt m_stop, m_skipExtras, m_cardChecked;
#ifdef Q_OS_SYMBIAN
    GalleryPause m_pause;
#endif
    mutable QAtomicInt m_activeSlot;
    GridPlan m_plan;
    int m_altIndex;
    bool m_draft;
    QString m_altPath;
};
