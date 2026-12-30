#ifndef PCAM_TEXTURE_PREVIEW_P_H
#define PCAM_TEXTURE_PREVIEW_P_H
#include <QThread>
#include <QMutex>
#include <QWaitCondition>
#include <QAtomicInt>
#include <QImage>
#include <QString>
#include "resources_p.h"
#include "noisered.h"

// The LUT thread remembers the dimensions it already decoded (after EXIF).
// No path is opened on the preview thread. Only 820 x 460 previews enter
// this queue. Replacing a request never touches the final writer's abort bit.
class PcamTexturePreview : public QThread
{
    Q_DISABLE_COPY(PcamTexturePreview)
    struct Request {
        QString src;
        QImage image;
        qint64 base;
        int level, width, quality;
        quint32 seed;
        unsigned ticket;
        bool grain;
        Request():base(0),level(0),width(0),quality(0),seed(0),ticket(0),grain(false){}
    };
    QMutex mu;
    QWaitCondition work;
    QAtomicInt abortPreview;
    unsigned latest;
    bool closing, pending, finishedResult, computing;
    QString source;
    qint64 sourceKey;
    int displayWidth;
    Request next, result;
    void invalidate() {
        if (!++latest) ++latest;
        abortPreview.fetchAndStoreRelease(1);
        pending=finishedResult=false;
        next=Request(); result=Request();
    }
public:
    PcamTexturePreview():abortPreview(0),latest(0),closing(false),pending(false),
        finishedResult(false),computing(false),sourceKey(0),displayWidth(0){}
    ~PcamTexturePreview() { shutdown(); wait(); }
    void shutdown() {
        QMutexLocker lock(&mu);
        closing=true; invalidate(); work.wakeOne();
    }
    void cancel() {
        QMutexLocker lock(&mu);
        invalidate();
    }
    void remember(const QString &path,const QImage &base,int width) {
        QMutexLocker lock(&mu);
        invalidate(); source=path; sourceKey=base.cacheKey(); displayWidth=width;
    }
    bool submit(const QString &path,const QImage &base,int level,int quality,quint32 seed,bool grain) {
        QMutexLocker lock(&mu);
        invalidate();
        if (closing || !level || base.isNull() || source!=path || sourceKey!=base.cacheKey() ||
            displayWidth<=0 || qint64(base.width())*base.height()>820*460) return false;
        if (!isRunning()) {
            try { start(QThread::NormalPriority); } catch (...) { return false; }
            if (!isRunning()) return false;
        }
        next.src=path; next.base=sourceKey; next.image=base; next.width=displayWidth;
        next.level=level; next.quality=quality; next.seed=seed; next.grain=grain; next.ticket=latest;
        pending=true; work.wakeOne();
        return true;
    }
    enum State { Waiting, Applied, Retired, Failed };
    State poll(const QString &path,const QImage &base,int level,int quality,bool grain,QImage &out) {
        Request r;
        {
            QMutexLocker lock(&mu);
            if (!finishedResult) return (pending || computing) && isRunning() ? Waiting : Retired;
            r=result; result=Request(); finishedResult=false;
            if (r.ticket!=latest || base.isNull() || r.src!=path || r.base!=base.cacheKey() ||
                r.level!=level || r.quality!=quality || r.grain!=grain) return Retired;
        }
        if (r.image.isNull()) return Failed;
        out=r.image;
        return Applied;
    }
protected:
    virtual void run() {
        for (;;) {
            Request r;
            {
                QMutexLocker lock(&mu);
                while (!closing && !pending) work.wait(&mu);
                if (closing) return;
                r=next; next=Request(); pending=false; computing=true;
                abortPreview.fetchAndStoreRelease(0);
            }
            {
                PcamResources::Active load(PcamResources::Preview);
                if (!nrApplyPreviewCancelable(r.image,r.level,r.width,r.quality,r.seed,r.grain,&abortPreview))
                    r.image=QImage();
            }
            {
                QMutexLocker lock(&mu);
                computing=false;
                if (!closing && latest==r.ticket) { result=r; finishedResult=true; }
            }
        }
    }
};
#endif
