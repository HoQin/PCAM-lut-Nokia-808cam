#ifndef PCAM_CAMERAOPS_P_H
#define PCAM_CAMERAOPS_P_H
#include <QString>

// GUI-thread owner. No timer, file, lens or window access. The reopen fence
// survives cancellation so a retiring Ready cannot reactivate a closed camera.
class PcamCaptureRecovery
{
public:
    enum Decision { Ignore, Cancel, PollFrame, NoFrame, Shoot };
    enum Cancellation { Unchanged, CancelWait, CancelFocus };
    // Starting a countdown or pressing the half key while a tap is
    // already being focused does not grant ownership of that scan.
    enum FocusOwner { Independent, HalfKey, Countdown };
    FocusOwner focusOwner;
    PcamCaptureRecovery() : focusOwner(Independent), m_state(Idle), m_awaitOpen(false), m_checks(0) {}
    bool active() const { return m_state!=Idle; }
    bool waiting() const { return m_state==Waiting; }
    bool awaitingOpen() const { return m_awaitOpen; }
    int frameChecks() const { return m_checks; }
    bool registerShot(const QString &path, bool eligible) {
        const bool superseded=waiting();
        if (superseded) finish();
        m_request=path;
        m_source=(m_state==Idle && eligible) ? path : QString();
        return superseded;
    }
    // The native request can outlive both foreground and retry eligibility.
    // Do not let a late notification cancel a different user-issued shot.
    bool acceptResult(const QString &path) {
        if (m_request.isEmpty() || path!=m_request) return false;
        m_request.clear();
        return true;
    }
    void notPosted() { m_request.clear(); retireSource(); }
    void retireSource() { m_source.clear(); }
    bool consume(const QString &path, int error, int bytes, bool eligible) {
        const bool retry=eligible && error==-18 && bytes==0 &&
                         m_state==Idle && !m_source.isEmpty() && path==m_source;
        retireSource();
        return retry;
    }
    void reopen(bool retry) {
        retireSource();
        m_state=retry ? Waiting : Idle;
        m_checks=0; m_awaitOpen=true;
    }
    void opening() { m_awaitOpen=false; }
    void failed(bool autoReopen) {
        m_awaitOpen=false;
        if (!waiting() || !autoReopen) finish();
    }
    void finish() { m_state=Idle; }
    Cancellation cancel(bool inCamera) {
        if (!active() || (m_state==Retaking && inCamera)) return Unchanged;
        const bool focus=m_state==Retaking;
        finish();
        return focus ? CancelFocus : CancelWait;
    }
    Decision advance(bool canShoot, bool haveFrame) {
        if (!waiting()) return Ignore;
        if (!canShoot || awaitingOpen()) { finish(); return Cancel; }
        if (!haveFrame) {
            if (m_checks<4) { ++m_checks; return PollFrame; }
            finish(); return NoFrame;
        }
        m_state=Retaking; // Disarm before invoking the camera or AF.
        return Shoot;
    }
    void dispatched(bool accepted) {
        if (!accepted && m_state==Retaking) finish();
    }
private:
    enum State { Idle, Waiting, Retaking };
    State m_state;
    bool m_awaitOpen;
    int m_checks;
    QString m_request, m_source;
};

// Distinguish a requested zoom from an applied one. Only a matching nonzero
// ticket completes the current command. Camera replacement retains the sequence.
class PcamZoomTransfer
{
public:
    enum Result { Stale, Retired, SendLatest, Settled };
    explicit PcamZoomTransfer(int lastTicket=0)
        : m_ticket(lastTicket), m_sent(-1), m_correction(-1), m_pending(false), m_unsent(false) {}
    bool pending() const { return m_pending; }
    int ticket() const { return m_ticket; }
    int correction() const { return m_correction; }
    void reset() { m_pending=m_unsent=false; m_sent=m_correction=-1; }
    // Presets can be posted before opening. Do not make the UI wait for
    // them as if a finger were dragging the zoom. A later gesture wins.
    int preset(int raw) {
        if (m_pending || m_correction>=0) return 0;
        m_sent=raw;
        return nextTicket();
    }
    int request(int raw) {
        if (m_pending || (m_correction>=0 && raw==m_sent)) return 0;
        m_pending=true; m_unsent=false; m_sent=raw; m_correction=-1;
        return nextTicket();
    }
    // A shutter may overtake a drag timer or the receipt for a previous
    // step. Commands already queued will execute in order. Retire only the
    // obsolete receipt, never post a duplicate zoom to the camera.
    int beforeCapture(int raw, bool scheduled) {
        if (m_pending) {
            if (m_sent==raw) return 0;
            m_pending=false;
        } else if (!scheduled && !m_unsent) return 0;
        return request(raw);
    }
    // A failed post has no receipt. Preserve the target for the next
    // gesture or exposure without continuously retrying a broken queue.
    void rejected(int ticket) {
        if (m_pending && ticket==m_ticket) { m_pending=false; m_unsent=true; }
    }
    Result complete(int ticket, int requested, int applied, int status,
                    int maximum, int &percent, bool ready, bool foreground, bool dragging) {
        if (ticket<0) {
            if (ticket!=-m_ticket || m_pending || m_sent!=requested || !ready || dragging ||
                    maximum*percent/100!=requested) return Stale;
            m_sent=-1;
        } else {
            if (!ticket || ticket!=m_ticket || !m_pending || requested!=m_sent) return Stale;
            m_pending=false;
            if (!ready) return Retired;
            if (maximum*percent/100!=requested) {
                m_unsent=true;
                return foreground ? SendLatest : Retired;
            }
        }
        m_unsent=false;
        if ((status || applied!=requested) && applied>=0 && applied<=maximum && maximum>0) {
            const int step=(applied*100+maximum-1)/maximum;
            if (foreground && dragging) m_correction=step;
            else percent=step;
        }
        return Settled;
    }
    void release(int maximum, int &percent, bool unscheduled=false) {
        // Backgrounding can stop a pending UI timer before the drag posts.
        if (unscheduled && (!m_pending || maximum*percent/100!=m_sent)) m_unsent=true;
        if (!m_pending && m_correction>=0 && maximum*percent/100==m_sent)
            percent=m_correction;
        m_correction=-1;
    }
private:
    int nextTicket() {
        m_ticket=m_ticket>=0x7fffffff ? 1 : m_ticket+1;
        return m_ticket;
    }
    int m_ticket, m_sent, m_correction;
    bool m_pending, m_unsent;
};
#endif
