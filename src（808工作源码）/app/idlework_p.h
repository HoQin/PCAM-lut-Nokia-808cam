#ifndef PCAM_IDLEWORK_P_H
#define PCAM_IDLEWORK_P_H
#include "gosclock.h"

// Window-owned, used only on the GUI thread. No timer, queue, lock or worker
// of its own. Called only when there is actual optional work to dispatch.
class PcamIdleWork
{
public:
    PcamIdleWork() : m_afterMotion(0), m_afterLight(0), m_probeAt(0), m_low(false) {
        m_since[0] = m_since[1] = -1;
        m_clock.start();
    }

    bool defer(bool prepare, bool capture, bool moving, bool competing) {
        const qint64 now = m_clock.elapsed();
        if (capture || moving) {
            m_afterMotion = now + 120;
            return true;
        }
        if (now < m_afterMotion || (!prepare && now < m_afterLight)) return true;

        // Do not walk the heap or query RAM on every 50 ms tick. An unavailable
        // reading is a pacing hint only. The existing image allocation guards
        // still decide whether a particular full image can be processed.
        if (now >= m_probeAt) {
            m_probeAt = now + 1000;
#ifdef Q_OS_SYMBIAN
            TInt ram = 0;
            m_low = HAL::Get(HALData::EMemoryRAMFree, ram) != KErrNone || ram < 36 * 1048576;
#endif
        }
        qint64 &since = m_since[prepare ? 1 : 0];
        if (m_low || competing) {
            if (since < 0) since = now;
            // A held contact, slow decoder or missing RAM reading must not
            // starve all the pending work. Explicit saves bypass this policy.
            if (now - since < (prepare ? 1600 : 800)) return true;
        }
        since = -1;
        // Share one light slot between both LUT builders and gallery prefetch.
        if (!prepare) m_afterLight = now + 45;
        return false;
    }

private:
    GosClock m_clock;
    qint64 m_afterMotion, m_afterLight, m_probeAt, m_since[2];
    bool m_low;
};
#endif
