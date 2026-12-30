#ifndef PCAM_GALLERYINDEX_P_H
#define PCAM_GALLERYINDEX_P_H
// Read-only worker. All inputs belong to this job. Read results only after wait().
class GalleryIndex : public QThread
{
public:
    GalleryIndex(const QStringList &dirs, const QString &card, const QString &target,
                 const QStringList &resident)
        : roots(dirs), cardRoot(card), reopen(target), cached(resident),
          count(0), ok(false), stopped(0) {}
    const QStringList roots;
    const QString cardRoot, reopen;
    const QStringList cached;
    QStringList files;
    QHash<QString,QString> stamps;
    int count;
    bool ok;
    void requestStop() { stopped.fetchAndStoreOrdered(1); }
    bool cancelled() { return stopped.fetchAndAddOrdered(0)!=0; }
protected:
    void run() {
        try {
            // Pick the card copy on collisions. A saved file explicitly requested
            // for reopening has priority. Sort unique names once across both drives.
            QHash<QString,QString> paths;
            for (int r=0; r<roots.size(); ++r) {
                if (cancelled()) return;
                QDir dir(roots.at(r));
                if (!dir.exists()) continue;
                const QStringList names=dir.entryList(QStringList()<<"*.jpg"<<"*.JPG",
                                                       QDir::Files,QDir::Unsorted);
                for (int i=0; i<names.size(); ++i) {
                    if (cancelled()) return;
                    const QString &name=names.at(i);
                    if (roots.at(r)==cardRoot || !paths.contains(name))
                        paths.insert(name,dir.filePath(name));
                    ++count;
                }
            }
            if (cancelled()) return;
            if (!reopen.isEmpty() && QFileInfo(reopen).isFile()) {
                const QString name=QFileInfo(reopen).fileName();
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
                if (files.contains(key)) stamps.insert(key,galThumbCachePathFor(key));
            }
            ok=!cancelled();
        } catch (...) { ok=false; }
    }
private:
    QAtomicInt stopped;
};
#endif
