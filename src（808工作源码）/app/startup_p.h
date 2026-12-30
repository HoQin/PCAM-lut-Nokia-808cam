#ifndef PCAM_STARTUP_P_H
#define PCAM_STARTUP_P_H
#include "lutcatalog_p.h"
#include "lut.h"
#include "gosclock.h"

// Owned by main() from just after QApplication construction until the window
// shuts down. No widget, pixmap, camera or reference to live settings here.
// Files/dirs, LUT and card form one snapshot consumed only after settled().
class PcamStartup : public PcamLutCatalog
{
    Q_DISABLE_COPY(PcamStartup)
    QAtomicInt stopped;
public:
    QString drive, savedPath;
    bool enabled;
    int savedIndex;
    Lut table;
    QImage base, card, graded;
    GosClock age;
    PcamStartup():stopped(0),enabled(false),savedIndex(-1) {}
    void launch() {
        age.start();
        try { start(QThread::LowPriority); } catch (...) {}
        // A failed thread creation produces no finished signal on Symbian.
        if (!isRunning() && !isFinished()) {
            run();
        }
    }
    void requestStop() { stopped.fetchAndStoreRelease(1); cancel(); }
    bool stopping() { return stopped.fetchAndAddAcquire(0)!=0; }
    void releaseSnapshot() {
        clear(); table=Lut(); base=card=graded=QImage();
    }
protected:
    void run();
};
#endif
