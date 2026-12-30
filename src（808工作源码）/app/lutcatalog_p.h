#ifndef PCAM_LUTCATALOG_P_H
#define PCAM_LUTCATALOG_P_H
#include <QThread>
#include <QAtomicInt>
#include <QDirIterator>
#include <QSet>
#include <QStringList>
#include "resources_p.h"

// Files and folders are a single snapshot. Only the GUI uses it, after wait(0).
// No window pointer is ever passed to the worker.
class PcamLutCatalog : public QThread {
    Q_DISABLE_COPY(PcamLutCatalog)
    QAtomicInt stopped;
    QString folder;
    static bool less(const QString &a,const QString &b) { return QString::localeAwareCompare(a,b)<0; }
public:
    QStringList files,dirs;
    bool valid;
    unsigned revision;
    PcamLutCatalog():stopped(0),valid(false),revision(0){}
    // Symbian wait(0) still waits a scheduler tick on a live thread.
    bool settled() { return !isRunning() && wait(0); }
    void cancel(){ stopped.fetchAndStoreRelease(1); }
    void clear(){ files.clear(); dirs.clear(); valid=false; }
    void begin(const QString &root,unsigned page){
        clear(); folder=root; revision=page; stopped.fetchAndStoreRelease(0);
        try { start(QThread::LowPriority); } catch (...) { cancel(); }
    }
    void scan(const QString &root) {
        clear();
        QSet<QString> found;
        QDirIterator it(root,QStringList()<<"*.cube"<<"*.CUBE",QDir::Files,QDirIterator::Subdirectories);
        while (!stopped.fetchAndAddAcquire(0) && it.hasNext()) {
            const QString path=it.next();
            files<<path;
            const int mark=path.indexOf("luts/",0,Qt::CaseInsensitive);
            const QString rel=mark>=0 ? path.mid(mark+5) : QFileInfo(path).fileName();
            const int slash=rel.lastIndexOf('/');
            const QString name=slash>0 ? rel.left(slash) : QString();
            if (!found.contains(name)) { found.insert(name); dirs<<name; }
        }
        if (stopped.fetchAndAddAcquire(0)) return;
        qSort(files.begin(),files.end(),less);
        qSort(dirs.begin(),dirs.end(),less);
        valid=!stopped.fetchAndAddAcquire(0);
    }
protected:
    void run() {
        PcamResources::Active active(PcamResources::Index);
        try { scan(folder); } catch (...) { clear(); }
    }
};
#endif
