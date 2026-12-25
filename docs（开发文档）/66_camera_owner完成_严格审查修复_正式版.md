# 66：camera-owner 完成 + 严格审查修复（正式正常版）

日期：2026-12-21。本版把此前 beta 的 camera-owner 单线程重构完成、修完审查问题后，**以正常版文件名保存**，不再使用 beta 目录。

## 结论

- UI 仍是唯一交互线程；所有 CCamera 的创建、打开、设置、对焦、拍照、取景回调统一在**一个** CamEngine 相机线程里顺序执行。
- 界面不再直接读相机对象；状态、取景帧、对焦信息、能力参数由信号回传，界面使用本地快照。
- 不改原生 AF 流程、不改按键行为、不改 45 秒拍照超时强制重建逻辑。
- 四包全量编译通过；本文件记录的是代码审查与构建结果，最终版本仍请装载后按实际体验确认。

## 这版的关键修复

### camera-owner 线程与异步接口

- `CamEngine` moveToThread 到独立 QThread；UI→相机通过 `camSend`/`CamCmdOp`/`camCmd` 排队；同线程时仍直接调用，保持旧时序。
- 新增状态/帧/对焦代次/能力/错误/变焦回执信号：`stateChanged`、`frameReady(QImage)`、`afAttemptChanged`、`focusInfo`、`readyInfo`、`errorText`、`zoomApplied(requested, applied)`；N8 另有 `n8Caps`。
- 取景帧合并：`QAtomicInt m_frameNotifyPending` 保证同一时刻最多一帧待通知，防 UI 忙时 QImage 队列积压。
- 取消在 UI 线程创建的旧 gate 定时器（`gateTimer=0`）；退出时相机线程 `finished→deleteLater` 销毁 CamEngine（不再在 UI 线程 delete 属于相机线程的 QObject），并先 BlockingQueued 执行关闭。

### 严格审查发现并修掉的问题

- **变焦滑块卡顿**：原拖动每 25ms 向相机线程塞 `setZoom`，命令积压会一顿一顿/拉过头。改为同一时刻只在一档在飞，处理完凭 `zoomApplied(requested, applied)` 回执，再按原 25ms 节流定时器发最新档位；不补发中间旧档。回执带回请求值，钳制/旧回执不会卡死；Opening/Ready/Failed 复位在飞状态。相机线程优先级从 LowPriority 改回 NormalPriority，避免取景/变焦被 UI 压住。
- **异步 open 竞态**：新增 `m_openPending`、`m_reopenAfterSizeChange`；前台 Closed 仅在无在途 open 时走 50ms 兜底重开；切尺寸先关后开不会被旧 Closed 清掉待开标记。
- **异步 capture 竞态**：新增 `m_captureCmdPending` 锁，快门/对焦/AF 报拍/冲洗入口都加 openPending/captureCmdPending 门禁；相机线程拒绝 `cmdCapture` 时通过 `captured(path,0,KErrNotReady,0)` 走原失败路径，不会界面已进冲洗页却等不到结果。
- **AF 代次**：`afAttemptChanged` 在 startAf/startAfContinuous/cancelAf 的 m_afAttemptId 递增后**立刻**发出（所有提前失败/无 AF 分支都会发，且在相机调用之前），修掉 UI m_af 卡在“对焦中”。AF 抢占/变焦重对时把 m_afAttemptSnap 置无效，并加 `m_afRetargetPending` 期间的旧 afDone 拒绝挡板，防止旧结果覆盖新对焦意图。
- **方向覆盖回归**：相机线程里 `CCoeEnv::Static()` 为空导致 `ORIENT no CCoeEnv` 跳过；改为在 UI 线程构造 CamEngine 时预枚举横屏模式编号，相机线程只用该编号调 `SetOrientationModeL`。
- **旧帧/旧回调**：Opening 时清 UI 的 m_frameSnap/m_framesSnap/缩放缓存；`ViewFinderReady` 只接受 Ready/Capturing 状态，防迟到旧帧写回。
- 清理 808 重复的 `emitFocusInfo()`；N8 补超时 Ready 的 focusInfo；去掉手动对焦扫描里读发命令前旧快照的错误回读；`frameConsumed()` 加空指针保护。
- 导出日志说明删除了“系统文件（Z:/ 全盘清单）请用独立 SysDump 工具。”一句。

### 素材库单图清晰速度

- 仍按源图全像素目标解码，不降分辨率、不封顶。
- 两段式：全尺寸先走快速 DCT 解码快速上屏（仍完整 4000×3000 像素），随后后台再同尺寸最高质量解码 refine，成功后无缝替换；refine 失败保留快速全尺寸图。
- 日志：`GAL hi-res quick full ready ... (fast DCT pass)`、`GAL hi-res refine start ...`、`GAL hi-res refine ready ...`。

## 正常版文件与哈希（已覆盖 v49 正常版文件名；旧包备份在 rollback）

| 包 | 大小（字节） | SHA-256 |
|---|---:|---|
| 808 内置 LUT（`D:\Pcam_v1.22_final\Pcam_v1.22-qt481-内置lut版.sis`） | 14,369,632 | `AE245C175A0FE4446D09E41873D358FC8CA0BE42B9BC827F59C2BE62711E62F9` |
| 808 无内置（`D:\Pcam_v1.22_final\Pcam_v1.22-qt481-无内置.sis`） | 699,268 | `B57AF65E112ED82264CE08B2CCD9E26ED029A98069875320359E4DE85F5BA2BC` |
| N8 内置 LUT（`D:\Pcam_v1.22_final\N8_port\Pcam_r125-n8-内置lut版.sis`） | 14,366,076 | `1E1B8B841E4DBA36E188A719012BF05F01D23E4901A3951F8732C44AF7E86A0C` |
| N8 无内置（`D:\Pcam_v1.22_final\N8_port\Pcam_r125-n8-无内置版.sis`） | 695,720 | `35986E7F66A3F30792491663AE5EA0DA7331594AE45D5C1F257B5031DAD879F4` |

旧 v49 四包已备份到 `D:\Pcam_v1.22_final\rollback\v49_*.sis`。

## 构建与同步

- 808：`pcam-beta-r120-lut\build_all_qt481.py`（内置/无内置各一次）。
- N8：`D:\Pcam_v1.22_final\N8_port\build_all.py`（内置/无内置各一次；moc 由构建重新生成）。
- N8_port `src\app` 的 camengine/pcamwindow/tone/lut/noisered/main 源码与 `moc_camengine.cpp`、`moc_pcamwindow.cpp`、`moc_senslevel.cpp` 已从当前 N8 工作区同步。
- 正常版四包直接来自本轮最终构建（`D:\app`），不是之前 beta 目录的旧文件。
