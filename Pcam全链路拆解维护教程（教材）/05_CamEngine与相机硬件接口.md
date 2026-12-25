# 05 CamEngine 与相机硬件接口

**《Pcam 全链路拆解与维护教程》第 05 章**

> 本章目标：看懂相机线程里究竟发生了什么。`CamEngine` 不是简单的“set/get 包装”，它管理着 Symbian ECam 生命周期、异步 active object 回调、能力枚举、尺寸/格式选择、参数重放和取景器；任何错误都可能表现为打开失败、画面卡住、拍照无响应或参数不生效。

## 5.1 角色分工：PCamWindow、CamEngine、CamEnginePriv、CCamera

```
PCamWindow (UI线程)                    CamEngine (相机线程)                 Symbian
  camSend(Cmd*) ──queued invoke──▶ camCmd(int op,...)
                                         │
                                         ├─ open/close/teardown
                                         ├─ setIso/setWb/... ──▶ CCamera::CCameraAdvancedSettings 等
                                         ├─ startAf/cancelAf ──▶ 设置 AF 类型/ROI/高级设置
                                         ├─ capture ──▶ CaptureImage()
                                         └─ onPowered/onCaptureWritten...
                                                 ▲
                                    CamEnginePriv : 原生回调接口（HandleEvent/ViewFinderReady/ImageBufferReady...）
                                                 ▲
                                             ECam / CCamera
```

- `CamEngine` 的 PIMPL `d`（`CamEnginePriv*`）持有原生对象：
  - `d->cam`（`CCamera*`，open成功时 New2L 创建）；
  - `d->roi`（`CCameraROI*` / `MCameraROI` 相关，按设备支持创建；N8 可能不支持 ROI，见第07章）；
  - `d->uo`（`CCameraUsageOrientation*`，实验性方向控制）；
  - `d->ip`（图像处理接口，按需）；
  - `d->adv`（`CCamera::CCameraAdvancedSettings*`，AF类型/焦段/ISO/EV/闪光等高级参数）；
  - active objects/timers：open/af/cap/vf 定时器、gateTimer 等。
- `CamEngine` 的信号全为值类型；UI 用它更新快照。**UI 永远不读 `d->cam`**。

## 5.2 打开相机：open → Reserve → PowerOn → prepare → VF

### 5.2.1 `open(wantSize)`

```cpp
if (d->cam) teardown();
m_want = wantSize;
m_frames = 0; d->vfErrLogged = 0; d->vfBadMode = false;
m_frame = QImage();              // 新一代清最后一帧（在引擎内部）
for (int i=0;i<3;i++) m_frameRing[i]=QImage(); m_frameWriteSlot=0;  // 三槽取景环复位
m_openSerial++;                  // 打开代次
m_state = Closed;
setState(Opening);
m_delivered = QSize();
TRAPD(e, d->cam = CCamera::New2L(*d, optCamIndex, optPriority));
if (e != KErrNone || !d->cam) { d->cam=0; fail("New2L", e?e:KErrGeneral); return; }
```

**为什么 `m_openSerial` 重要**：`ReserveComplete/PowerOnComplete/PrepareComplete` 等原生 active object 事件可能迟到；回调 `onPowered(serial)` 等会先比较 serial==m_openSerial，再检查 `d->cam`/`m_state`。若旧相机的 PowerOnComplete 晚到，绝不能拿来驱动新相机。

### 5.2.2 申请配置、方向/hint 实验开关

CamEngine 内的 `opt*` 是“打开策略”：

| 选项 | 含义 | 当前状态 |
|---|---|---|
| `optOrientOverride` / `optOrientMode` | 用 MCameraUIOrientationOverride 等影响横屏/全尺寸枚举 | 历史实验；baseline lever fallback 可关闭 |
| `optUseCaseHint` / `optHintIdx` | MCameraUseCaseHint::HintStillCaptureL 等；用于让原生枚举/准备选到正确 still 尺寸 | 默认开；日志 `HINT ...` |
| `optUsageOrient` / `optAutoRot` | CCameraUsageOrientation::SetCameraUsageOrientation/自动旋转 | 实验；baseline fallback 可关 |
| `optPriority` / `optCamIndex` | New2L优先级/相机索引（0主摄） | 默认0 |
| `optFormat` / `optSizeIdx` | 强制格式/尺寸索引；0/-1表示自动 | 调试用 |
| `optVf` / `optPrepareAfterVf` / `optBurst` | 无VF盲拍/先VF后prepare/burst实验 | 生产关闭/默认路径；**不能随手打开，808实测有坑** |

日志 `OPEN want=... cam=... priority=... orient=... hint=...` 与 `OPEN hintidx=... format=... sizeidx=... vf=... prepareaftervf=...` 是复现场景时第一手证据。基线策略失败时 UI 会 `CmdDisableBaselineLevers` 关闭方向/hint实验后重试（`FALLBACK: open failed with levers`）。

### 5.2.3 `onPowered(serial)`：能力枚举与准备

要点（结合当前源码）：

1. 校验 serial/`d->cam`/`m_state==Opening`，不符直接返回。
2. `TCameraInfo ci; cam->CameraInfo(ci);` 读取：
   - `iFlashModesSupported`→`m_flashModes`、`iWhiteBalanceModesSupported`→`m_wbModes`、`iExposureModesSupported`→`m_sceneModes`、`iMaxDigitalZoom`→`m_maxZoom`等；
   - `iImageFormatsSupported` 决定默认格式：优先 `CCamera::EFormatExif`，否则 Jpeg（`optFormat`可覆盖）。
3. `EnumerateCaptureSizes(s,i,d->fmt)` 列出尺寸（限制 i<64 防无限）；只保留宽高>0；记 `m_sizes`/`m_sizeIdx`。
4. **预保留 (PRE-RESERVE)**：日志列出 `sizes n=...`；用 hint 尝试把目标 `m_want` 匹配到 size index；决定 prepare 目标。
5. `Reserve()`、`PowerOn()`、`PrepareImageCaptureL`（顺序受 `optPrepareAfterVf` 等影响）；若 prepare 失败可能 retry/fallback。
6. 获取高级设置接口：`CCamera::CCameraAdvancedSettings`（`d->adv`）、ROI、AF 辅助灯能力等；读取支持位图：
   - `ADV focusModes=0x.. SupportedAFAssistantLight=0x.. current=...`
   - `ADV iso=... evSteps=... focusRanges=... afTypes=... flashAdv=...`
   - `ROI supported=0x.. focus=..` / `ROI maxfocus=...`
7. 选择实际拍摄尺寸 `m_capSize`；`startVf()`；`applyAll()` 把用户设置重放到新相机（很多设置在 Opening/Closed 时只缓存，现在才真正下发）。
8. 组装 `readyInfo(...)` 字符串（尺寸列表、ISO档、EV档、各支持位图、最大变焦、实际 capSize、vfDirect等）发给 UI；然后 `setState(Ready)`。
9. 任何一步 `TRAPD` 捕获 Symbian Leave/失败 → `fail(what,err)`：记录 `FAIL <what> <errName>`；teardown；Failed；UI收到 errorText/stateChanged(Failed)。

### 5.2.4 `startVf()`：位图取景器

- 若 `m_vfPaused` 为真直接返回 false（**暂停意图优先于任何恢复**）。若 `ViewFinderActive()` 已true直接返回。
- 根据 `vfRequest` 和拍摄画幅 `m_capSize` 调整宽高比；宽高取偶 `TSize(w&~1,h&~1)`。
- `optDirect` 当前为 false（direct viewfinder 在 Symbian 上未采用）；生产走 `StartViewFinderBitmapsL(TSize)`。
- 帧回调：`ViewFinderReady` 取位图 → 写入 `m_frameRing[m_frameWriteSlot]`（独立写槽；不再写被 UI 共享的单个 m_frame）→ `emitFrameReady()`；`m_frameNotifyPending` 单飞 ack（`frameConsumed()`）防 UI 未处理完堆积。发射成功时 `m_frame` 仅浅引用当前槽并 emit，然后写槽轮换到下一槽；单飞被占用期间不发射、写槽保持不动，新帧只覆盖未共享的写槽。UI 旧快照/待处理帧/写槽分离，避免每帧隐式 detach 深拷贝（用户真机反馈优化后流畅度提升明显）。
- 视角：`StartViewFinderBitmapsL` 是否支持/返回尺寸、错误码会记日志 `VF start bitmaps req ... -> ...`；首帧 `VF first frame ...`；`VF frames=... avg fps=...` 周期日志可看卡顿。

**取景暂停/恢复**：
- UI `camSend(CmdSetVfPaused,true/false)` → `setVfPaused(bool)`：更新 `m_vfPaused`，停/起 VF（通过原生 StopViewFinder/StartViewFinderBitmapsL 等，参考实现）；暂停时不再产帧。
- 恢复不是立刻乱抢：UI `resumeVf()` 用 `m_resumeT` 延迟并清缓存；非主界面/静态页不恢复；进入主界面才恢复。
- 设计约定：暂停意图跨 teardown 保留；重新打开相机后若 `m_vfPaused` 仍true不会被恢复。N8 选项页 SOpt 也可能暂停并需要清旧帧（离开暂停页时统一清旧帧）。

## 5.3 相机能力如何变成 UI 选项

`onPowered` 通过 `readyInfo(...)` 发给 UI，`PCamWindow::onReadyInfo` 解析成成员快照：

| 信号字段 | UI快照 | 用途 |
|---|---|---|
| `sizes`（`WxH;WxH...`） | `m_sizesSnap` | 尺寸页 `openOpt(6)` 过滤 5–12MP 生成选项；`resFor()` |
| `isoRates`（逗号/分号） | `m_isoRatesSnap` | ISO 选项页倒序显示 |
| `evSteps` | `m_evStepsSnap` | EV 选项页降序 |
| `maxZoom` | `m_maxZoomSnap` | 变焦滑条上限/缩放值 |
| `flash/wb/scene/focusRanges/focusModes/afLightSup` | 对应 `m_*Snap` | 显示/启用哪些选项；不支持项隐藏或复位 |
| `capSize`（WxH） | `m_capSizeSnap` | 当前实际拍摄尺寸，`resFor`校正、LUT适用性、UI显示 |
| `vfDirect` | `m_vfDirectSnap` | 仅日志/模式提示；当前direct不可用 |
| `errorText` | `m_lastErrorSnap` | Failed/错误提示 |

**初始化/清理教训**：
- 重要修复：这些快照成员必须在构造函数中全部初始化（`QList::clear`、unsigned=0、`QPoint`/QSize等）；否则首次 Ready 前读取是未定义行为（UB）。
- 历史上曾错误地在 `Opening` 清空快照（包括 `m_sizesSnap`），导致重开期间打开尺寸页用空列表。随后撤销了清空；本轮同版修订又发现仅保留旧列表不够，改为直接在重开窗口延迟页面打开。因此**能力快照应在 Ready 用 readyInfo 替换，Opening 不清空；需要防陈旧应另设标志或失败路径处理，而不是在过渡态清空正在被UI依赖的数据。**
- `onCamState Ready` 的 `resFor()`/尺寸自校正：拿 `want` 与 `m_capSizeSnap` 比较；若不一致且未放弃 → `++m_resizeTries`，≤3 时设 `m_openPending=true` + deferred open 等下一次 Ready；>3 时置 `m_resizeGaveUp=true` 只记一次日志并继续本次 Ready 收尾。放弃后不再计数/刷日志/自动重开；尺寸匹配或用户手动选尺寸时清 `m_resizeTries=0; m_resizeGaveUp=false` 重新给预算。

## 5.4 参数设置与重放 `applyAll/applyPhotoSettings`

- UI 的 `applyPhotoSettings()` 把当前用户参数排队给相机（闪光、ISO、EV、WB、场景、对焦档、JPEG质量、图像调整亮度/对比度/饱和、对焦灯）。
- `CamEngine::onPowered` 末尾 `applyAll()` 把在引擎内缓存的值真正应用到 `d->adv`/`d->cam`：
  - 闪光模式、白平衡、场景/曝光模式、ISO（自动/固定）、EV、对焦范围等；
  - JPEG quality；图像调整（bright/contrast/sat 乘2存入等，按源码 `setImageAdjust`）。
  - 很多 setter 在 `!d->cam`/Opening 时仅保存值，不报错。
- 对焦灯：`setAfLight(mode)` 有 -1 leave/0 off/2 auto 等约定；UI `afLightDesired()` 综合设置开关、模式、对焦瞬间临时灯等。
- 日志形如 `SET flash 0x2 -> error 0 (readback 0x2)`、`SET iso 0 -> error 0`，可用于验证原生调用是否成功；读回常证明硬件确实变更。

**维护注意**：
- 不要在 UI 直接调 `d->adv`；新增参数必须加 `CamCmdOp` + `camCmd` + setter + 缓存值 + `applyAll`重放 + `readyInfo`/能力显示（如需要）。
- 参数在 `open()` 前的 setter 只缓存，不要因“app启动后立刻设置没报错”就认为已下发；未Ready日志里无SET/Cmd可能正常。
- 每次相机尺寸切换都会 teardown/重建；参数重放与 `m_vfPaused`、`afLight` 状态都要考虑，否则“切尺寸后灯不亮/ND没恢复/焦点档丢失”。

## 5.5 原生异步回调与错误处理

`CamEnginePriv` 的回调（按当前源码/文档）：

| 回调 | 作用/注意 |
|---|---|
| `HandleEvent(event)` | ECam 事件分发：Reserve/Power/Prepare/StillCapture/等；记 `ECAM event 0x... err ...`；可能触发 `onPowered`/`afterCapture`/失败等 |
| `ViewFinderReady` | 取得 VF bitmap → 写入三槽 ring 的当前独立写槽 → emitFrameReady（成功的单飞发射由 `m_frame` 别名带出并轮换写槽）；检查尺寸/格式；帧计数统计 |
| `ImageBufferReady(buffer,err)` | 拍照结果缓冲到达：先校验 `captureCancelled`/`m_state==Capturing`，再 `capTimer->stop()`；`b.DataL(0)` 取 JPEG payload；`m_delivered`、EXIF曝光/ISO等；`b.Release()`；发 `imageBufferReady`（预览）与创建 `CapWriter` 写盘；完整路径见第06章 |
| Gate/watch timer | `gateTick/onVfWatch`等；gate当前禁用，watch只记录/保守处理 |

**错误路径**：
- `fail(what,err)` 记录可读错误（`errName` 映射如 KErrNoMemory/KErrInUse 等）并 teardown→Failed→errorText信号。
- `onLost(serial)`：相机丢失事件，仅当 serial 当前才处理（防旧相机丢失事件杀新相机）；置 `m_lastError="camera taken by another app"`、teardown→Failed→errorText。UI 侧该错误不消耗 `m_triedBaseline`：一次无降级自愈重开，恢复失败只报错并保留 levers（见04章）。
- `onAsyncFail(serial)`：异步失败同样按serial校验。
- **所有异步回调第一件事应验证 serial / state / d->cam**；否则旧事件可以破坏新相机状态。

## 5.6 相机尺寸、格式、画质与 Exif

- 枚举格式默认选 `EFormatExif`（能带 EXIF）优先 Jpeg；`optFormat`实验可强制。
- 画质 `setJpegQuality(q)`：UI提供标准80/高等90/超精细100，默认 ini 的 m_jpegQ。
- 实际拍摄尺寸 `m_capSize` 是 EnumerateCaptureSizes 选中的档位；界面只显示 5–12MP（不会显示38MP全分辨率——全像素已从 UI 选项移除，减少处理/内存/时间）。高分辨率38MP即使枚举存在也不会用于正常拍照，用户文档与 `openOpt(6)` 过滤一致。
- 照片 EXIF 方向：`SensLevel::orientation()` 在拍照时传入 `capture(path, exifOrientation)`；引擎在 ImageBufferReady 内把方向写入 JPEG（`jpegSetExifOrientation(payload, m_captureOrient)`），若失败日志 `CAPTURE orient write FAILED`。
- 照片尺寸与 VF 画幅相关：`vfRequest` 在 `CmdOpen` 时由 UI `vfReq` 传入（横屏、按m_aspect选择640×360或640×480）；引擎内部按 m_capSize 调宽高比。

## 5.7 ND、ROI、AF辅助等设备特殊接口

- **ND**：808 的物理 ND 滤镜通过自定义 UID 接口 `MGosCameraAdvancedSettings5` 访问（`GetSupportedNDFilterL/GetNDFilterL/SetNDFilterL`）；UI `ndCycle()` 只给 0x01(auto)/0x02(off)/0x20(on) 三档；`ndSet(mode)` 返回 leave code；N8 另有 `m_ndAvailSnap` 门控，**无ND不向808私有接口发**。日志 `CMD ndSet 0x1 -> error 0`。
- **ROI**：808 有 `CCameraROI`，UI点对焦用 1×1 点 ROI（官方 Cxe同样）；N8 `ROI supported=0x0`、无 `CCameraROI`，用焦段重试/混合策略（不能用808方式强制ROI）。详见第07章。
- **辅助对焦灯**：`setAfLight(mode)` 通过高级设置；读回 `afLightReadback()`；UI按设置开关/夜景/临时对焦决定 `afLightDesired()`；日志 `SET afLight ... readback ...`。
- **对焦模式/手动距离**：`setFocusMode`（1 auto/2 fixed/4 manual）、`setFocusDistance`、`focusMode/focusDistance` 用于手动对焦扫描/辅助逻辑；属于实验/备用路径，不能随意改自动流程。
- **实验 API**：`probe/expInfo/ndQuery/setShutter/setExposureMode/setAeLock/setAfLock` 等多为诊断/历史实验接口；生产 UI 未必调用。`setAfLock` 在808头文件曾有声明但无实现/硬件无官方AF锁，属于死API名单（不要依赖）。

## 5.8 日志里的 CamEngine 关键事件

| 日志 | 含义 | 排查用途 |
|---|---|---|
| `STATE Opening/Ready/Closed/Capturing/Failed` | 引擎状态变化 | 时序主脊椎 |
| `OPEN want=640x... cam=...` / `INFO sizes=...` / `SIZES ...` | 打开请求/能力枚举 | 尺寸不符、设备能力缺失 |
| `PRE-RESERVE ...` / `HINT ...` / `PREPARE ... try` | prepare 重试/策略 | 打开失败、图像尺寸错误 |
| `VF start bitmaps req ... -> ... error 0` / `VF first frame ...` | 取景器启动/首帧 | 黑屏/卡帧 |
| `SET iso/ev/wb/flash/... readback` | 原生设置结果 | 参数不生效 |
| `AF start / AF LOCKED / AF FAILED / AF timeout` + `FOCUS LOCK regions err` | AF流程 | 对焦失败定位 |
| `CAPTURE start/orient/buffer err/...MATCH` | 拍照关键路径 | 尺寸不匹配、写盘错误 |
| `STATE`后大量ECAM event | 原生事件流 | 与状态对照 |
| `STATE Capturing`后 `STATE Ready` | 成功返回/取消/超时的状态 | 超时/取消区别需看 captured 日志 |
| `FAIL <what> <err>` | 打开/异步失败原因 | Failed根因 |


---

下一章：[06 快门、拍摄、落盘与超时](06_快门、拍摄、落盘与超时.md) · 返回 [总目录](README.md)
