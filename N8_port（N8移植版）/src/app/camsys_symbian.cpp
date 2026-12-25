#include "camsys.h"
#include <e32std.h>
#include <e32property.h>
#include <f32file.h>
#include <coemain.h>
#include <hwrmpowerstatesdkpskeys.h>

// 与系统电量同步：HWRM 电源服务发布的 P&S 属性（实时更新，充电状态 + 电量档位）
int camBatteryPct(int *charging)
{
    TInt level = -1, chg = -1;
    TInt e1 = RProperty::Get(KPSUidHWRMPowerState, KHWRMBatteryLevel, level);
    TInt e2 = RProperty::Get(KPSUidHWRMPowerState, KHWRMChargingStatus, chg);
    if (charging) *charging = (e2 == KErrNone && (chg == EChargingStatusCharging || chg == EChargingStatusAlmostComplete
                                                  || chg == EChargingStatusChargingComplete || chg == EChargingStatusChargingContinued)) ? 1 : 0;
    if (e1 != KErrNone || level < 0 || level > 7) return -1;
    return level * 100 / 7;     // 0..7 系统档位 → 百分比（与系统电池格同步）
}

// one RFs::Volume call through the session the UI framework already has (no connect, no file access)
qint64 camFreeBytes(QChar drive)
{
    CCoeEnv *env = CCoeEnv::Static();
    if (!env) return -1;
    const int d = drive.toUpper().unicode() - 'A';
    if (d < 0 || d > 25) return -1;
    TVolumeInfo vi;
    if (env->FsSession().Volume(vi, EDriveA + d) != KErrNone) return -1;
    return (qint64)vi.iFree;
}
