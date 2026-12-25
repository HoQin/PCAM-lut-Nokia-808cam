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
      m_candidateMs(0), m_lastMs(0), m_rawX(0), m_rawY(0), m_rawZ(0), m_channel(0)
{
}

SensLevel::~SensLevel()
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
    m_ok = false; m_orient = 1; m_candidate = 0; m_candidateMs = 0; m_lastMs = 0; m_angle = 0;
    TRAPD(err, {
        CSensrvChannelFinder *finder = CSensrvChannelFinder::NewL();
        CleanupDeletePushL(finder);
        // TSensrvChannelInfo 构造函数符号未从 DSO 导出：用原始内存零填充替代构造
        unsigned char buf[sizeof(TSensrvChannelInfo)];
        Mem::FillZ(buf, sizeof(buf));
        TSensrvChannelInfo &search = *reinterpret_cast<TSensrvChannelInfo *>(buf);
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
void SensLevel::DataReceived(CSensrvChannel &aChannel, TInt aCount, TInt)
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
    m_lastMs = now;
    m_rawX = d.iAxisX; m_rawY = d.iAxisY; m_rawZ = d.iAxisZ;
    const double h2 = (double)m_rawX * m_rawX + (double)m_rawY * m_rawY;
    const double t2 = h2 + (double)m_rawZ * m_rawZ;
    if (t2 <= 0.0 || h2 * 4.0 < t2) {              // 平放 / 不可判 → 回默认横屏
        m_candidate = 0; m_orient = 1; return;
    }
    const int ang = (int)(atan2((double)m_rawX, (double)m_rawY) * 1800.0 / 3.14159265358979323846);
    m_angle = ang;
    int u = (ang + 3600) % 3600;
    const int q = ((u + 450) % 3600) / 900;
    static const int om[4] = { 6, 1, 8, 3 };        // 0°->6, +90°->1, 180°->8, -90°->3
    const int want = om[q];
    if (want == m_orient) { m_candidate = 0; return; }
    if (want == m_candidate) {
        if (now - m_candidateMs >= 1200) { m_orient = want; m_candidate = 0; }
    } else { m_candidate = want; m_candidateMs = now; }
}

int SensLevel::orientation() const
{
    if (!m_ok) return 1;
    if (m_lastMs == 0 || QDateTime::currentMSecsSinceEpoch() - m_lastMs > 1500) return 1;  // 旧数据/停更 → 1
    return m_orient;
}

void SensLevel::DataError(CSensrvChannel &, TSensrvErrorSeverity aError)
{
    m_candidate = 0;
    if (aError == ESensrvErrorSeverityFatal) { m_ok = false; m_orient = 1; m_lastMs = 0; }
}

void SensLevel::GetDataListenerInterfaceL(TUid, TAny *&aInterface)
{
    aInterface = this;
}
