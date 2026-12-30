#ifndef PCAM_DEVFINAL_P_H
#define PCAM_DEVFINAL_P_H
#include <QtCore/QMutex>
#include <QtCore/QString>

// One LutWorker produces results serially. Only the currently armed photo
// may publish. The GUI takes a copy once, either on the wake event or on
// the existing watchdog tick. No file I/O, painting or signal under lock.
struct PcamFinalReceipt {
    int id;
    bool ok, skipped;
    QString source, output, stamp;
    PcamFinalReceipt() : id(0), ok(false), skipped(false) {}
};
class PcamFinalInbox {
    Q_DISABLE_COPY(PcamFinalInbox)
    QMutex mutex;
    int wanted;
    PcamFinalReceipt reply;
public:
    PcamFinalInbox() : wanted(0) {}
    void arm(int id) {
        QMutexLocker lock(&mutex);
        wanted=id; reply=PcamFinalReceipt();
    }
    bool post(const PcamFinalReceipt &r) {
        QMutexLocker lock(&mutex);
        if (!r.id || wanted!=r.id || reply.id) return false;
        reply=r;
        return true;
    }
    bool take(int id,PcamFinalReceipt &r) {
        QMutexLocker lock(&mutex);
        if (!id || wanted!=id || reply.id!=id) return false;
        r=reply; wanted=0; reply=PcamFinalReceipt();
        return true;
    }
};
#endif
