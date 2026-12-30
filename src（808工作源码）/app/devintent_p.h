#ifndef PCAM_DEVINTENT_P_H
#define PCAM_DEVINTENT_P_H
#include <QString>
// UI-thread, single-use consent for this capture only. The camera may post the
// preview buffer after the user's explicit discard, advancing the job once.
class DevCaptureIntent {
public:
    enum Action { None, Save, Drop };
    DevCaptureIntent() : m_action(None), m_job(0) {}
    void clear() { m_action=None; m_path.clear(); m_job=0; }
    bool active() const { return m_action!=None; }
    bool request(Action a,const QString &path,int job) {
        if (active() || a==None || path.isEmpty() || job<=0) return false;
        m_action=a; m_path=path; m_job=job; return true;
    }
    void preview(const QString &path,int job) {
        if (m_action==Drop && path==m_path && job==m_job) ++m_job;
    }
    Action take(const QString &path,int job,bool valid) {
        const Action a=(valid && job==m_job && path==m_path) ? m_action : None;
        clear();
        return a;
    }
private:
    Action m_action;
    int m_job;
    QString m_path;
};
#endif
