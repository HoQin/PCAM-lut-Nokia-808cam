﻿﻿﻿﻿﻿﻿﻿# 88：稳定性修复（已直接并入稳定版）— 素材库扫描防误删 / 后台定稿定时器 / 后台AF / CAPWRITER覆盖

日期：2026-12-22。按用户指示“直接编稳定版”：以下四项修复已直接编入并同名覆盖稳定四包、同步正常源码快照；不保留单独BETA测试阶段。

## 一、四项高置信问题与修复

### P0-1【数据丢失，最优先】素材库扫描误删用户 `DCM_*_H*.JPG` 照片
- **核实**：808/N8 `ISHDRTEMPNAME` 旧判据只判 `STARTSWITH("DCM_") + 含 "_H" + ENDSWITH(".JPG")`；`SCANGALLERY` 对 `ENTRYLIST(DCM_*_H*.JPG)` 匹配项直接 `QFILE::REMOVE` 并过滤显示。`DCM_0001_HOLIDAY.JPG`、`DCM_0001_HDR.JPG`、`DCM_0001_H.JPG`、`DCM_0001_HH.JPG`、`DCM_2024_HDR.JPG`、`DCM_0001_HOME.JPG`、`DCM_123_H1.JPG`、`DCM_0001_H1.JPEG` 等用户照片会被误删。
- **最终采用的平衡修复（两树 `PCAMWINDOW.CPP`）**：**仅严格精确匹配旧版HDR临时名 `DCM_XXXX_HN.JPG` 才清理**（4位数字 + `_H`/`_H` + 1位以上数字 + `.JPG`/`.JPG`，大小写不敏感）；其余任何文件一律不删、不隐藏。`SCANGALLERY` 的 `ENTRYLIST(DCM_*_H*.JPG/.JPG)` 候选仍由严格的 `ISHDRTEMPNAME` 二次判定才 `QFILE::REMOVE`；`FL` 列表循环同样只对精确旧式样过滤隐藏。
- 说明：曾评估“扫描绝不删盘、精确式样也只隐藏”的更保守方案，但会让旧HDR临时文件永久残留且不可见、需用户手动清理，偏极端；采用报告最初建议的**精确才清理**：既持续清理旧残留，又不会误删 `HOLIDAY/HDR/H/HH/HOME` 等正常用户命名。精确旧式样（如 `DCM_0001_H1.JPG`）本就是旧HDR系统保留临时名，正常用户照片不采用该命名。
- **验证用例**：精确旧式样 `DCM_0001_H1.JPG`、`DCM_0001_H12.JPG`、`DCM_0001_H1.JPG` 会被清理；`DCM_0001_HDR.JPG`/`_H`/`_HH`/`_HOLIDAY`/`_HOME`/`DCM_123_H1.JPG`/`.JPEG`/`.JPG.OLD` 等全部保留磁盘且正常显示。历史快照 `PCAM_审查资料包_给智谱` 不动。

### P1-1【耗电/唤醒】后台 `M_DEVFINALT` 1秒自续
- **核实**：`SETFOREGROUND(FALSE)` 未停 `M_DEVFINALT`；`SUBMITDEVFINAL()` 在 `!M_FG` 时 `M_DEVFINALT->START(1000)` 自续。冲洗页渐显/预览完成延时期间切后台会进入后台1HZ轮询。
- **修复（两树 `PCAMWINDOW.H/.CPP`）**：
  1. 新增并初始化 `BOOL M_DEVFINALBGPENDING=FALSE`。
  2. `SETFOREGROUND(FALSE)`：若 `M_DEVFINALT->ISACTIVE()` → `STOP()` + `M_DEVFINALBGPENDING=TRUE`，日志 `BG FINAL DEFERRED (TIMER STOPPED IN BACKGROUND)`；后续 `CLOSEENGINES()` 等原有逻辑不变。
  3. `SUBMITDEVFINAL()`：`IF(!M_FG){ M_DEVFINALBGPENDING=TRUE; IF(M_DEVFINALT->ISACTIVE()) M_DEVFINALT->STOP(); GLOG("BG FINAL DEFERRED (SUBMIT IGNORED IN BACKGROUND)"); RETURN; }` 不再后台每秒重排。
  4. `SETFOREGROUND(TRUE)`：若 PENDING，先清 PENDING；仅当 `M_SURF==SDEV && M_FG && M_DEVFILEREADY && !M_DEVBUSY && !M_DEVCONFIRMWAIT && !M_DEVFINALIZING && M_DEVOUT.ISEMPTY()` 才 `M_DEVFINALT->START(650)`并记 `BG FINAL DEFERRED -> RESCHEDULE ON FOREGROUND`；否则记 `BG FINAL PENDING CLEARED (NOT ELIGIBLE)...`，由既有预览完成/文件就绪路径再排，防在BUSY/已有成片/在途定稿时重复或提前提交。
  5. `OPENSURFACE` 离开 SDEV（WASDEV块）额外 `M_DEVFINALBGPENDING=FALSE`，旧会话待办不继承。`ONCAPTURED` 既有 STAGE2+FILEREADY 补交路径保留；`M_TICK` 10S心跳不动。

### P2-1【行为错误】后台迟到AF结果仍被接受
- **核实**：两树 `ONAFDONE` 在 RETARGET/ATTEMPT 校验后直接写 `M_AF=OK?2:3`、播 `G_FOCUSTONE`、发AF灯命令，没有前台/相机状态判断。
- **修复（两树 `ONAFDONE`）**：在既有两条校验之后、写状态/响音/发灯命令之前加：
  `IF (!M_FG || M_CAMSTATE != CAMENGINE::READY) { GLOG(QSTRING("AF RESULT IGNORED (BACKGROUND/NOT READY) FG=%1 CAM=%2 OK=%3").ARG(M_FG?1:0).ARG((INT)M_CAMSTATE).ARG(OK?1:0)); RETURN; }`
  后台/非READY旧结果不写状态、不响提示音、不发灯；正常READY AF（含快门触发成功后100MS `AFTERAFCAPTURE`）不受影响；N8失败重试既有 `!M_FG` 闸保留。

### P2-2【低概率数据丢失】CAPWRITER重名覆盖先删旧再改名
- **核实**：两树 `CAMENGINE.CPP` `CAPWRITER::RUN` 在目标已存在时先 `QFILE::REMOVE(M_PATH)` 再 `RENAME(TMP,M_PATH)`；失败再删TMP → 旧新双失。
- **修复（两树 `CAMENGINE.CPP`）**：目标存在时：先删遗留 `.OLD`（仅 DST 存在时旧.OLD无价值）→ `RENAME(M_PATH, M_PATH+".OLD")` 保留旧片；旧片挪不走则 `RC=KERRACCESSDENIED`（旧片原位保留）；`RENAME(TMP,M_PATH)` 成功才删 `.OLD`；新片RENAME失败则尝试 `RENAME(OLD,M_PATH)` 回滚并置失败；回滚失败记 `CAPWRITE ROLLBACK FAILED, KEEP .OLD -> ...` 并保留 `.OLD`；TMP仍由既有失败清理删除。目标不存在时直接 RENAME，路径不变。`.OLD` 不会被素材库 `*.JPG` 显示。

### 本轮未纳入（P3）
墙钟计时、808死代码、808 `.CUBE` 上限对齐N8、N8重复初始化、GLOG轮转结果检查、VIEWFINDERREADY零尺寸防御等按审查报告保留为后续/记录，不改热路径。

## 二、当前稳定四包（已覆盖）

| 稳定包 | 字节 | SHA-256 |
|---|---:|---|
| 808 内置 LUT `PCAM_V1.22-808-内置LUT版.SIS` | 14,633,948 | `AD21DA03E1CA9C5E34B38A4BC519D8BDF28F36EA0899C6862578A4D92489B099` |
| 808 无内置 `PCAM_V1.22-808-无内置.SIS` | 963,584 | `B9A98DC4390CB91CCA6C6E24B8CD5213BB5204E36174896C19E444FA69AFBAEC` |
| N8 内置 LUT `PCAM_R125-N8-内置LUT版.SIS` | 14,556,488 | `0B106893A07D1B915444F7B3664D7E92C49B6B8872156A451828595D5AB9B613` |
| N8 无内置 `PCAM_R125-N8-无内置版.SIS` | 886,124 | `87F9CB6D2F93DDC91BF226D21F1E2153AAACD14833129333E354F6F38ECE3B16` |

- 上一稳定四包备份到 `ROLLBACK（回滚备份）\上一稳定版_20261222_计数恢复_稳定性修复前\`（哈希：808内置 `C3C5F194…` 14,401,840；808无内置 `739AC85B…` 731,472；N8内置 `F35B837D…` 14,400,072；N8无内置 `CFE08E4D…` 729,716），需要时回滚重装。另：`ROLLBACK（回滚备份）\上一稳定版_20261222_仅过滤不删盘_备用\` 是“过于极端、不删盘中间版”的备份（哈希1525975B…/311B5976…/6F2D63EC…/81DFD404…），**不是当前稳定版**，仅作历史备用。
- 808稳定包在交付根；N8稳定包在 `N8_PORT（N8移植版）\`。
- **2026-12-24 06:05（808+N8 双树均重建）**：按 `00-双AI协作交接区-智能体优先必读！\审计_20261224_三流程深挖.MD` 完成 U1–U30 修复；808 两包 05:48 重建，N8 两包 06:05 独立修改并重建（保留 N8 自身竖图目标 720×480/320×2000 等差异，非跨树整文件拷贝），四包均同名覆盖、两树快照同步，`VERIFY_HANDOFF.PY` 全通过；仅静态/构建/校验验证，未真机验证。旧四包备份于 `ROLLBACK（回滚备份）\上一稳定版_20261224_0548_三流程深挖U1-U30修复前\`。GITHUB RELEASE 未同步。验收边界（U13 解码不可抢占、U30 预览/成片同源但非逐像素相同、U5 零字节占名等）见审计文档与 HANDOFF.JSON。

## 三、构建/核验

- 两树分别修改（未跨树拷贝）：808工作树 `PCAM-BETA-R120-LUT\PCAM-ZH-QT481\SRC\APP`、N8工作树 `PCAM-BETA\PCAM-ZH\SRC\APP`，文件 `PCAMWINDOW.H`、`PCAMWINDOW.CPP`、`CAMENGINE.CPP`。
- 四变体全量编译通过；产出哈希与稳定包一致。正常源码快照已同步：808 `SRC（808工作源码）\APP`（PCAMWINDOW.H/.CPP、CAMENGINE.CPP、MOC_PCAMWINDOW.CPP、PCAM.RSS、PCAM_REG.RSS）、N8 `N8_PORT（N8移植版）\SRC\APP`（PCAMWINDOW.H/.CPP、CAMENGINE.CPP、MOC_PCAMWINDOW.CPP）；快照与工作树共有源码哈希一致，保留N8既有`VISION-BOLD.TTF`。
- 静态断言两树全部PASS：仅严格精确匹配旧HDR临时名才清理（ISHDRTEMPNAME 精确判据）；其余文件不删不隐藏；`M_DEVFINALBGPENDING`初始化/后台停TIMER置PENDING/前台条件补排/SUBMIT不再START(1000)/离SDEV清PENDING、`ONAFDONE` FG+READY闸、CAPWRITER `.OLD`备份→成功删旧/失败回滚或保留。P0-1规则用用例表验证。
- 未同步 `PCAM_审查资料包_给智谱` 历史快照；未做P3；GITHUB仍401不推送。

## 四、真机回归重点

1. **P0-1**：备份后向 `E:/DCIM/PCAM` 与卡的 `DCIM/PCAM` 放 `DCM_0001_H1.JPG`、`DCM_0001_H12.JPG`、`DCM_0001_HDR.JPG`、`DCM_0001_H.JPG`、`DCM_0001_HH.JPG`、`DCM_0001_HOLIDAY.JPG`、`DCM_123_H1.JPG`、`DCM_0001_H1.JPEG`、`DCM_2024_HDR.JPG`、`DCM_0001_HOME.JPG`；进素材库再退出。**仅精确旧式样（`DCM_0001_H1.JPG`、`DCM_0001_H12.JPG`）被清掉**，其余文件全部仍在磁盘且正常显示。
2. **P1-1**：开LUT→拍一张→冲洗页渐显/预览等待中按HOME停10S+：日志不得反复 `LUT FINAL JOB SUBMITTED` 或刷屏 `BG FINAL DEFERRED (SUBMIT IGNORED...)`；回前台≤1.5S应出现一次 `BG FINAL DEFERRED -> RESCHEDULE ON FOREGROUND` 和一次 `LUT FINAL JOB SUBMITTED`，正常完成成片/选项。另测等待/已有成片/在途定稿时不误补交（`PENDING CLEARED (NOT ELIGIBLE)`）。
3. **P2-1**：点按对焦后立刻HOME：应出现 `AF RESULT IGNORED (BACKGROUND/NOT READY)`且**无提示音**；回前台对焦/拍照正常，N8同测。
4. **P2-2**：正常拍照/连拍逐张 `CAPWRITE ... RC=0`，无TMP/OLD残留；重名覆盖路径代码审查（先备份.OLD，新片就位才删OLD，失败回滚或保留OLD）。
5. **常规冒烟**：前后台切换；拍照→冲洗→NR滑块→确定/仅成片/仅原片/取消；LUT择图套色/竖图260×346/计数/返回素材库；素材库浏览删除；系统多媒体资料返回；退出重开。

（本说明与实际稳定代码/包一致；历史BETA目录`LUT择图套色_BETA_20261222`仍为更早转正时归档，不包含本轮稳定性修复。）

## 附：2026-12-26 N8 专属性能适配（仅 N8 包更新；808 未变）

- N8 两包更新为 14,556,488 `0B106893A07D1B915444F7B3664D7E92C49B6B8872156A451828595D5AB9B613` / 886,124 `87F9CB6D2F93DDC91BF226D21F1E2153AAACD14833129333E354F6F38ECE3B16`；808 两包、808 源码/快照均未变。改动与验证详见 `docs（开发文档）\94_N8专属性能适配_仅N8_点击与冲图响应优化.md`（工作目录路径按本机相对）。**未真机复测**。

## 附二：2026-12-26 808 负片渐显改 1.2 秒（仅 808 包更新）

- 808 两包更新为 14,633,948 `AD21DA03E1CA9C5E34B38A4BC519D8BDF28F36EA0899C6862578A4D92489B099` / 963,584 `B9A98DC4390CB91CCA6C6E24B8CD5213BB5204E36174896C19E444FA69AFBAEC`；N8 两包/源码未动（仍 14,556,488 / 886,124）。仅改 808 `pcamwindow.cpp` 渐显节奏：黑白模糊占位后，等正片预览就绪才起播完整 1.2 秒负片→正片（原 3s 计时从 base 到达起、只剩 0.25s）。日志依据、改动与锁屏键评估见 `docs（开发文档）\95_808负片渐显1.2秒与锁屏键映射评估.md`。**未真机复测**。
