class GalDec : public QThread
{
public:
    GalDec(const QString &path, int idx, const QSize &target, bool fast = false) : m_path(path), m_idx(idx), m_target(target), m_fast(fast), m_grid(false), m_stop(0) {}
    void setGridThumbnail() { m_grid=true; }
    bool cacheOnly() const { return !m_preview.isEmpty(); }
    enum Use { Normal, Grid, Rail, Preview };
    // Qt 4 can return from start() with neither running nor finished set.
    // No slot ever owns a thread which was not actually started.
    static GalDec *launch(const QString &path, int index, const QSize &target, bool fast,
                          Priority priority, Use use=Normal, const QString &cache=QString(),
                          QObject *receiver=0, const char *slot=0) {
        GalDec *job=0;
        try {
            job=new GalDec(path,index,target,fast);
            if (!job) return 0;
            if (use==Grid) job->setGridThumbnail();
            if (use==Preview) job->m_preview=cache;
            if (use==Rail) {
                job->m_rail=cache;
                if (!receiver || !slot || !connect(job,SIGNAL(finished()),receiver,slot,Qt::QueuedConnection)) {
                    delete job; return 0;
                }
            }
            job->start(priority);
        } catch (...) {}
        if (job && (job->isRunning() || job->isFinished())) return job;
        delete job;
        return 0;
    }
    QString thumbStamp() const { return m_stamp; }
    void requestStop() { m_stop.fetchAndStoreRelease(1); }   // r101：析构时协作停止；v38 跨线程用原子
    bool wasStopped() const { return int(m_stop) != 0; }
    QImage result() const { return m_img; }
    QString path() const { return m_path; }
    int index() const { return m_idx; }
    QSize target() const { return m_target; }
protected:
    void run()
    {
        // An exception must never leave a QThread entry point. A failed decode
        // returns an empty result. Only explicit requestStop() means cancelled.
        try {
            if (int(m_stop)) return;
            m_stamp=galThumbCachePathFor(m_path);
            if (m_stamp.isEmpty() || int(m_stop)) return;
            if ((!m_rail.isEmpty() && m_rail!=galCacheSibling(m_stamp,true)) ||
                (cacheOnly() && m_preview!=galCacheSibling(m_stamp,false))) { requestStop(); return; }
            runDecode();
            if (int(m_stop) || m_stamp!=galThumbCachePathFor(m_path)) {
                requestStop();
                m_img=QImage();
            }
        }
        catch (...) { m_img = QImage(); }
    }
private:
    QString m_preview,m_rail;
    void readPreview() {
        QFile preview(m_preview);
        if (!preview.open(QIODevice::ReadOnly)) return;
        QImageReader reader(&preview,"JPG");
        const QSize size=reader.size();
        if (size.isEmpty() || qint64(size.width())*size.height()>2*640*1080 ||
            m_target.isEmpty() || int(m_stop)) return;
        QImage frame=reader.read();
        if (int(m_stop) || frame.isNull()) return;
        const qreal error=qAbs(qreal(frame.width())/m_target.width()-qreal(frame.height())/m_target.height());
        if (frame.width()>=m_target.width()*3/5 && frame.height()>=m_target.height()*3/5 && error<=0.03)
            m_img=frame;
    }
    void readRail() {
        // The key is fixed before start. A late worker cannot write an old
        // thumbnail to the new generation's key even if the file is replaced.
        {
            QFile rail(m_rail);
            QImageReader cached(&rail,"JPG");
            if (rail.open(QIODevice::ReadOnly) && cached.size()==QSize(64,64) && !int(m_stop)) {
                m_img=cached.read();
                if (!m_img.isNull()) return;
            }
        }
        decode();
        if (int(m_stop) || m_img.isNull()) return;
        QImage sq=m_img.scaled(64,64,Qt::KeepAspectRatioByExpanding,Qt::SmoothTransformation);
        if (sq.width()<64 || sq.height()<64) { m_img=QImage(); return; }
        m_img=sq.copy((sq.width()-64)/2,(sq.height()-64)/2,64,64);
        if (m_img.isNull() || int(m_stop) || m_stamp!=galThumbCachePathFor(m_path)) return;
        try {
            QDir().mkpath(QFileInfo(m_rail).absolutePath());
            const QString tmp=m_rail+".tmp";
            if (m_img.save(tmp,"JPG",85) && !int(m_stop)) {
                QFile::remove(m_rail);
                if (QFile::rename(tmp,m_rail)) return;
            }
            QFile::remove(tmp);
        } catch (...) {} // A cache error must not discard the decoded thumbnail.
    }
    void runDecode()
    {
        if (int(m_stop)) return;
        if (cacheOnly()) { readPreview(); return; }
        if (!m_rail.isEmpty()) { readRail(); return; }
        if (!m_grid) { decode(); return; }
        // Only the grid uses the JPEG thumbnail cache. The quick/full and rail decoders stay independent.
        const qint64 started = QDateTime::currentMSecsSinceEpoch();
        m_img = galThumbCacheLoad(m_stamp);
        const bool hit = !m_img.isNull();
        if (!hit && !int(m_stop)) decode();
        if (!hit && !int(m_stop) && !m_img.isNull() && m_stamp == galThumbCachePathFor(m_path))
            galThumbCacheStore(m_stamp, m_img);
        GLOG(QString("GAL thumb worker idx=%1 hit=%2 size=%3x%4 ms=%5").arg(m_idx).arg(int(hit))
             .arg(m_img.width()).arg(m_img.height()).arg(QDateTime::currentMSecsSinceEpoch()-started));
    }
private:
    void decode()
    {
        if (int(m_stop)) return;
        const int exifO = jpegExifOrientationFile(m_path);
        QImageReader rd(m_path);
        QSize sz = rd.size();
        if (int(m_stop)) return;
        if (!sz.isEmpty() && !m_target.isEmpty()) {
            const bool swap = (exifO == 5 || exifO == 6 || exifO == 7 || exifO == 8);
            QSize t(swap ? sz.height() : sz.width(), swap ? sz.width() : sz.height());
            t.scale(m_target, Qt::KeepAspectRatio);          // 显示方向目标
            if (swap) t = QSize(t.height(), t.width());       // 换回原图raw解码尺寸
            if (t.isEmpty()) return;
            if (m_fast) rd.setQuality(49);                     // Qt JPEG: <50 => JDCT_IFAST + 不做 fancy upsampling/平滑二次缩放
            rd.setScaledSize(t);
#ifdef Q_OS_SYMBIAN
            int nerr = 0, nstage = 0;
            bool nativeOk = false;
            // Preserve the existing 2x-area allowance, but reject an oversized
            // DCT result before CFbsBitmap + QImage allocation and EXIF rotation.
            // The largest permitted 6 MP target still gets the same allowance.
            const qint64 area = (qint64)m_target.width() * m_target.height();
            const int nativeLimit = (int)(2 * qMin<qint64>(area, Q_INT64_C(6000000)));
            m_img = symbianNativeJpegDecode(m_path, t, m_fast, &nerr, &nstage, 0, nativeLimit, &m_stop);   // 2026-12-25：CExtJpegDecoder HW→SW + ReductionFactor（照反汇编Gallery），失败回退Qt
            if (int(m_stop)) { m_img = QImage(); return; }   // 取消时不再进入 Qt 的第二遍解码
            if (!m_img.isNull()) {
                nativeOk = true;
                GLOG(QString("GAL DEC native idx=%1 req=%2x%3 got=%4x%5 fast=%6 (AlwaysThread, EXIF handled by decoder)").arg(m_idx).arg(t.width()).arg(t.height()).arg(m_img.width()).arg(m_img.height()).arg(m_fast ? 1 : 0));
            } else {
                GLOG(QString("GAL DEC native failed idx=%1 req=%2x%3 err=%4 stage=%5 (1HW/2SW/3FrameInfo/4Reduce/5Create/6Convert) -> Qt fallback").arg(m_idx).arg(t.width()).arg(t.height()).arg(nerr).arg(nstage));
                m_img = rd.read();
            }
#else
            bool nativeOk = false;
            m_img = rd.read();
#endif
            if (int(m_stop)) { m_img = QImage(); return; }   // v43：读中取消 → 不旋转/不交结果，并立即释放读出的全尺寸QImage（原先会留在thread对象里占46MB）
            // 审计修复：native/异常解码结果若远超目标（如 ReductionFactor 回退为1），先缩回目标再旋转/缓存/交付，防单张12MP缩略图36MB入缓存
            if (!m_img.isNull() && m_target.isValid() && (qint64)m_img.width() * m_img.height() > (qint64)m_target.width() * m_target.height() * 2) {
                const QSize rawTarget = swap ? QSize(m_target.height(), m_target.width()) : m_target;
                m_img = m_img.scaled(rawTarget, Qt::KeepAspectRatio, Qt::FastTransformation);
                GLOG(QString("GAL DEC clamped oversize result idx=%1 -> %2x%3 (target %4x%5)").arg(m_idx).arg(m_img.width()).arg(m_img.height()).arg(m_target.width()).arg(m_target.height()));
            }
            if (int(m_stop)) { m_img = QImage(); return; }
            if (!m_img.isNull() && exifO != 1) m_img = jpegOrientImage(m_img, exifO);   // 2026-12-24 P0：AlwaysThread不自动转EXIF，native/Qt都必须按EXIF转正
            if (int(m_stop)) { m_img = QImage(); return; }   // v43：旋转期间取消也立即释放全尺寸结果
            // A grid worker already publishes its own JPEG. Only viewer/rail
            // decodes may also publish the full preview, never a grid-sized alias.
            if (!m_img.isNull() && m_fast && !m_grid && m_img.width() >= 300 && m_img.height() >= 300 && int(m_stop) == 0) {   // 2026-12-25：大预览持久缓存(仿原生ThumbnailManager)，后台线程写盘
                const QString cp = galCacheSibling(m_stamp,false);
                if (!cp.isEmpty() && !QFile::exists(cp) && m_stamp==galThumbCachePathFor(m_path)) { QMutexLocker pwl(&g_galPreviewWriteMutex); QDir().mkpath(galPreviewCacheDir()); const QString ct = cp + ".tmp"; QFile::remove(ct); if (!m_img.save(ct, "JPG", 86) || !QFile::rename(ct, cp)) QFile::remove(ct); }
            }
        }
    }
private:
    QString m_path;
    int m_idx;
    QSize m_target;
    bool m_fast, m_grid;
    QString m_stamp;
    QImage m_img;
    QAtomicInt m_stop;
};

