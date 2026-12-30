// senslevel.cpp - 加速度计拍照方向：Sensor Framework 加速度计通道 + 去抖。
// 重力 X/Y 方向→EXIF Orientation：0°=竖拍正立(6)、+90°=横屏正(1)、180°=倒竖(8)、−90°=横屏反(3)。
#include "senslevel.h"
#include <QDateTime>
#include <e32base.h>
#include <math.h>
#include <sensrvchannelfinder.h>
#include <sensrvchannel.h>
#include <sensrvaccelerometersensor.h>
#include <sensrvtypes.h>

SensLevel::SensLevel(QObject *parent)
    : QObject(parent), m_ok(false), m_angle(0), m_orient(1), m_candidate(0),
      m_candidateMs(0), m_axisMs(0), m_lastMs(0), m_rawX(0), m_rawY(0), m_rawZ(0), m_channel(0)
{
}

SensLevel::~SensLevel()
{
    closeChannel();
}

void SensLevel::closeChannel()
{
    if (m_channel) {
        m_channel->StopDataListening();
        m_channel->CloseChannel();
        delete m_channel;
        m_channel = 0;
    }
}

void SensLevel::start()
{
    closeChannel();
    m_uiTilt = UiTilt();
    m_rawX = m_rawY = m_rawZ = 0;
    m_axisMs = 0;
    m_ok = false; m_orient = 1; m_candidate = 0; m_candidateMs = 0; m_lastMs = 0; m_angle = 0;
    TRAPD(err, {
        CSensrvChannelFinder *finder = CSensrvChannelFinder::NewL();
        CleanupDeletePushL(finder);
        // The default constructor (including both descriptor fields) lives
        // in sensrvutil, separate from the channel finder in sensrvclient.
        TSensrvChannelInfo search;
        search.iChannelType = KSensrvChannelTypeIdAccelerometerXYZAxisData;
        RSensrvChannelInfoList list;
        CleanupClosePushL(list);
        finder->FindChannelsL(list, search);
        CSensrvChannel *ch = 0;
        for (TInt i = 0; i < list.Count() && !ch; i++) {
            if (list[i].iChannelType != KSensrvChannelTypeIdAccelerometerXYZAxisData) continue;
            ch = CSensrvChannel::NewLC(list[i]);
            ch->OpenChannelL();
            ch->StartDataListeningL(this, 5, 20, 200);
            CleanupStack::Pop(ch);
        }
        CleanupStack::PopAndDestroy(&list);
        CleanupStack::PopAndDestroy(finder);
        m_channel = ch;
        m_ok = (ch != 0);
    });
    (void)err;
}

// 回调由客户端 Active Scheduler 在 GUI 线程派发，和读取 orientation() 同线程，无需锁。
void SensLevel::DataReceived(CSensrvChannel &aChannel, TInt aCount, TInt aDataLost)
{
    TSensrvAccelerometerAxisData d;
    TPckg<TSensrvAccelerometerAxisData> p(d);
    bool got = false;
    for (TInt i = 0; i < aCount; i++) {           // 全部排空，只取最后一条（否则保留旧样本）
        if (aChannel.GetData(p) != KErrNone) break;
        got = true;
    }
    if (!got) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    // A gap must not complete a pre-suspend candidate or revive an old pose.
    const qint64 gap = now - m_lastMs;
    if (aDataLost || gap < 0 || gap > 700) { m_candidate = 0; m_uiTilt.pending = 0; }
    if (!m_lastMs || gap < 0 || gap > 1500) m_orient = 1;
    m_rawX = d.iAxisX; m_rawY = d.iAxisY; m_rawZ = d.iAxisZ;
    const double h2 = (double)m_rawX * m_rawX + (double)m_rawY * m_rawY;
    const double t2 = h2 + (double)m_rawZ * m_rawZ;
    // Sky or ground: a live sensor can have no reliable roll. Keep the
    // last stable physical orientation. A zero vector cannot renew it.
    if (t2 > 0.0) m_lastMs = now;
    if (t2 <= 0.0 || h2 * 4.0 < t2) {
        m_uiTilt.sample(0, true, now);
        m_candidate = 0; return;
    }
    const int ang = (int)(atan2((double)m_rawX, (double)m_rawY) * 1800.0 / 3.14159265358979323846);
    m_angle = ang;
    if (m_uiTilt.sample(ang, false, now)) emit uiPose(m_uiTilt.pose);
    int u = (ang + 3600) % 3600;
    const int q = ((u + 450) % 3600) / 900;
    static const int om[4] = { 6, 1, 8, 3 };        // 0°->6, +90°->1, 180°->8, -90°->3
    const int want = om[q];
    if (want == m_orient) { m_candidate = 0; return; }
    // Match UiTilt's 34-degree core and 280 ms dwell. The UI lock never enters this decision.
    // Crossing a diagonal resets only the short dwell. Keep the original
    // 1200 ms fallback for a sustained oblique grip in the same quadrant.
    const bool nearAxis = qAbs(((u + 450) % 900) - 450) <= 340;
    if (want != m_candidate) {
        m_candidate = want; m_candidateMs = now; m_axisMs = 0;
    }
    if (!nearAxis) m_axisMs = 0;
    else if (!m_axisMs) m_axisMs = now;
    if ((m_axisMs && now - m_axisMs >= 280) || now - m_candidateMs >= 1200) {
        m_orient = want; m_candidate = 0;
    }
}

int SensLevel::orientation() const
{
    if (!m_ok) return 1;
    const qint64 age = QDateTime::currentMSecsSinceEpoch() - m_lastMs;
    if (!m_lastMs || age < 0 || age > 1500) return 1;
    return m_orient;
}

void SensLevel::DataError(CSensrvChannel &, TSensrvErrorSeverity aError)
{
    m_candidate = 0;
    if (aError == ESensrvErrorSeverityFatal) { m_uiTilt = UiTilt(); emit uiPose(1); m_ok = false; m_orient = 1; m_lastMs = 0; }
}

void SensLevel::GetDataListenerInterfaceL(TUid, TAny *&aInterface)
{
    aInterface = this;
}
