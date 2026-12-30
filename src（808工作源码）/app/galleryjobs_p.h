#ifndef PCAM_GALLERYJOBS_P_H
#define PCAM_GALLERYJOBS_P_H
#include <QThread>

// One GUI-owned lane. A cancelled worker keeps its place until Qt releases
// the thread, even across page close/reopen. Never transfer a live worker,
// delete it on cancel, or block an event handler waiting for completion.
template<class Job>
class PcamGalleryJob
{
    Q_DISABLE_COPY(PcamGalleryJob)
    Job *job;
    Job *release() { Job *old=job; job=0; return old; }
public:
    explicit PcamGalleryJob(Job *initial=0) : job(initial) {}
    ~PcamGalleryJob() { Q_ASSERT(!job); }
    operator Job*() const { return job; }
    Job *operator->() const { return job; }

    // Callers start work only in empty slots. A non-null assignment never
    // replaces an in-flight job; cancel/retire remain explicit operations.
    void operator=(Job *next) {
        Q_ASSERT(!job);
        if (!job) job=next;
    }
    void cancel() { if (job) job->requestStop(); }
    bool ready() const { return job && job->isFinished() && job->wait(0); }
    bool retire() {
        if (!job) return true;
        if (!ready()) return false;
        delete release();
        return true;
    }
    Job *takeStopped() { return job && !job->isRunning() ? release() : 0; }
    void shutdown(void (*join)(QThread *,const char *), const char *label) {
        if (!job) return;
        cancel();
        join(job,label); // destructor only, same bounded shutdown as camera
        delete release();
    }
};
#endif
