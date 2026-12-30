#ifndef PCAM_GALLERYINDEX_P_H
#define PCAM_GALLERYINDEX_P_H
// Single reader for the main-page thumbnail. No window, camera or RFs
// session crosses threads. Keep only the current winner, never a sorted list.
class RailIndex : public QThread
{
public:
    RailIndex(const QString &phone, const QString &card)
        : phoneRoot(phone), cardRoot(card), ok(false), stopped(0) {}
    const QString phoneRoot, cardRoot;
    QString newest;
    bool ok;
    void requestStop() { stopped.fetchAndStoreOrdered(1); }
    bool cancelled() { return stopped.fetchAndAddOrdered(0)!=0; }
protected:
    void run() {
        PcamResources::Active scanning(PcamResources::Index);
        try {
            qint64 newestMs = -1;
            const QStringList filters=QStringList()<<"*.jpg"<<"*.JPG";
            for (int drive=0; drive<2; ++drive) {
                if (cancelled()) return;
                const QString &root=drive?cardRoot:phoneRoot;
                if (root.isEmpty() || (drive && root==phoneRoot)) continue;
                QDirIterator it(root,filters,QDir::Files);
                QString name;
                qint64 modified=-1;
                while (!cancelled() && it.hasNext()) {
                    if (cancelled()) return;
                    it.next();
                    const QFileInfo file=it.fileInfo();
                    const QDateTime time=file.lastModified();
                    if (!time.isValid() || file.size()<=0) continue;
                    // Qt 4 QDir::Time truncates sub-second differences. Only
                    // identical file times should fall back to file name.
                    const qint64 at=time.toMSecsSinceEpoch();
                    if (name.isEmpty() || at>modified || (at==modified && file.fileName()<name)) {
                        name=file.fileName();
                        modified=at;
                    }
                }
                if (cancelled()) return;
                if (!name.isEmpty() && modified>newestMs) {
                    newestMs=modified;
                    newest=QDir(root).absoluteFilePath(name);
                }
            }
            ok=!cancelled();
        } catch (...) { ok=false; }
    }
private:
    QAtomicInt stopped;
};

// Read-only worker. All inputs belong to this job. Read results only after wait().
class GalleryIndex : public QThread
{
public:
    GalleryIndex(const QStringList &dirs, const QString &card, const QString &target,
                 const QStringList &resident)
        : roots(dirs), cardRoot(card), reopen(target), cached(resident),
          count(0), ok(false), checking(false), stopped(0) {}
    // Resume checks share the index worker slot but never enumerate folders.
    // The result contains only stale revisions from the submitted snapshot.
    GalleryIndex(const QHash<QString,QString> &tiles,const QString &active,const QString &stamp,
                 const QByteArray &sample=QByteArray())
        : reopen(active), cached(tiles.keys()), stamps(tiles), count(0), ok(false),
          checking(true), activeStamp(stamp), activeSample(sample), stopped(0) {}
    // Sorted by unique basename, descending and case-sensitive. Deletion
    // preserves this order. Equal basenames on E: and F: are not interchangeable.
    // Report an insertion point only for a genuinely new basename.
    // A collision across volumes must go through the directory scan.
    static int row(const QStringList &files,const QString &path,int *vacant=0) {
        if (vacant) *vacant=-1;
        const QStringRef key=path.midRef(path.lastIndexOf('/')+1);
        int first=0, end=files.size();
        while (first<end) {
            const int mid=first+(end-first)/2;
            const QString &item=files.at(mid);
            const int cmp=item.midRef(item.lastIndexOf('/')+1).compare(key);
            if (!cmp) return item==path ? mid : -1;
            if (cmp>0) first=mid+1;
            else end=mid;
        }
        if (vacant) *vacant=first;
        return -1;
    }
    const QStringList roots;
    const QString cardRoot, reopen;
    const QStringList cached;
    QStringList files;
    QHash<QString,QString> stamps;
    int count;
    bool ok;
    const bool checking;
    QString activeStamp, replacedTile;
    const QByteArray activeSample;
    void requestStop() { stopped.fetchAndStoreOrdered(1); }
    bool cancelled() { return stopped.fetchAndAddOrdered(0)!=0; }
protected:
    void run() {
        PcamResources::Active scanning(PcamResources::Index);
        try {
            if (checking) {
                if (cancelled()) return;
                if (!activeStamp.isEmpty() && PcamPhotoPixels::fileStamp(reopen)==activeStamp) {
                    if (PcamPhoto::Frame::unchanged(reopen,activeSample)) activeStamp.clear();
                    else replacedTile=stamps.value(reopen);
                }
                for (int i=0; i<cached.size(); ++i) {
                    if (cancelled()) return;
                    const QString &path=cached.at(i);
                    if (path==reopen && !replacedTile.isEmpty()) continue;
                    if (galThumbCachePathFor(path)==stamps.value(path)) stamps.remove(path);
                }
                ok=!cancelled();
                return;
            }
            // Pick the card copy on collisions. A saved file explicitly requested
            // for reopening has priority. Sort unique names once across both drives.
            QHash<QString,QString> paths;
            for (int r=0; r<roots.size(); ++r) {
                if (cancelled()) return;
                QDir dir(roots.at(r));
                if (!dir.exists()) continue;
                QDirIterator it(dir.path(),QStringList()<<"*.jpg"<<"*.JPG",QDir::Files);
                while (it.hasNext()) {
                    if (cancelled()) return;
                    it.next();
                    if (it.fileInfo().size()<=0) continue;
                    const QString name=it.fileName();
                    if (roots.at(r)==cardRoot || !paths.contains(name))
                        paths.insert(name,dir.filePath(name));
                    ++count;
                }
            }
            if (cancelled()) return;
            const QFileInfo target(reopen);
            if (!reopen.isEmpty() && target.isFile() && target.size()>0) {
                const QString name=target.fileName();
                if (paths.contains(name)) paths.insert(name,reopen);
            }
            QStringList keys=paths.keys();
            qSort(keys.begin(),keys.end(),qGreater<QString>());
            for (int i=0; i<keys.size(); ++i) {
                if (cancelled()) return;
                files.append(paths.value(keys.at(i)));
            }
            for (int i=0; i<cached.size(); ++i) {
                if (cancelled()) return;
                const QString &key=cached.at(i);
                if (paths.value(key.mid(key.lastIndexOf('/')+1))==key) stamps.insert(key,galThumbCachePathFor(key));
            }
            ok=!cancelled();
        } catch (...) { ok=false; }
    }
private:
    QAtomicInt stopped;
};
#endif
