# 05 CamEngine 与相机硬件接口

**《Pcam 全链路拆解与维护教程》第 05 章**　Nokia 808 与 N8

[教材目录](README.md) · [源码地图与模块职责](02_源码地图与模块职责.md) · [日志、诊断与故障排查](13_日志、诊断与故障排查.md)

> 跟踪 CCamera 从申请到交付 JPEG 的完整路径。808 先读 `camengine.h/.cpp`、`camtransitions_p.h` 和 `cameraops_p.h`，再查 `window_camera.inc`、`window_capture.inc`、`window_shoot.inc`。N8 从本机 `camengine.h/.cpp`、`camtransitions_p.h` 和 `pcamwindow.cpp` 进入。先核对两机各自的 `PcamPreparePlan` 与 `PcamDetachedWrite`，再看界面如何接收能力和文件信号。每一步都须单独验证，取景有画面只能说明帧已到达。

## 5.1 角色分工 · PCamWindow、CamEngine、CamEnginePriv、CCamera

```
PCamWindow (UI线程)                    CamEngine (相机线程)                 Symbian
  camSend(Cmd*) ──queued invoke──▶ camCmd(int op,...)
                                         │
                                         ├─ open/close/teardown
                                         ├─ setIso/setWb/... ──▶ CCamera::CCameraAdvancedSettings 等
                                         ├─ startAf/cancelAf ──▶ 设置 AF 类型/ROI/高级设置
                                         ├─ capture ──▶ CaptureImage()
                                         └─ onPowered → continuePrepare / onCaptureWritten
                                                 ▲
                                    CamEnginePriv : 原生回调接口（HandleEvent/ViewFinderReady/ImageBufferReady...）
                                                 ▲
                                             ECam / CCamera
```

- `CamEnginePriv` 保存原生对象。`d->cam` 由 `CCamera::New2L` 创建，`d->adv` 提供对焦、ISO、EV 等高级设置，`d->roi` 负责对焦区域，`d->ip` 负责图像处理，`d->uo` 处理可选的方向控制，`d->snap` 负责硬件快照。是否创建成功要逐项查看设备返回。
- `CamEngine` 管理打开和拍摄代次、写线程列表及对外信号。`d` 记录缓冲是否到达、交给了哪一次写入、准备计划及释放镜头后的待办动作。打开、准备、对焦、采集、写入、取景与恢复定时器都以引擎为父对象。第 04 章解释了它们与空实现的主线程看门狗的区别。
- UI 接收值或可复制的 Qt 参数。`frameReady` 传送一帧 QImage，`frameConsumed()` 只归还通知额度。两机都由 `captured` 报告路径、字节、错误及耗时，808 另带 `rawSample` 供窗口核验原片身份。UI 不跨线程读取 `d->cam`。

## 5.2 打开相机 · open → Reserve → PowerOn → prepare → VF

### 5.2.1 `open(wantSize)`

下面按 808 的调用顺序摘编。N8 同样先处理 `deferOpen`，但没有 `d->afTemporary`。第一行使脱离相机后仍在写入的原片能够等到回执，见 5.5 节。

```cpp
if (d->detached.deferOpen(wantSize)) return;
if (d->cam) teardown();
m_want = wantSize;
m_frames = 0; d->vfErrLogged = 0;
d->vfReturned = d->vfSkipped = d->vfReports = d->vfChecked = 0;
d->afTemporary = false;
m_frame = QImage();              // 新一代清最后一帧（在引擎内部）
for (int i=0;i<3;i++) m_frameRing[i]=QImage(); m_frameWriteSlot=0;  // 三槽取景环复位
m_openSerial++;                  // 打开代次
m_state = Closed;
setState(Opening);
m_delivered = QSize();
TRAPD(e, d->cam = CCamera::New2L(*d, optCamIndex, optPriority));
if (e != KErrNone || !d->cam) { d->cam=0; fail("New2L", e?e:KErrGeneral); return; }
```

**代次能防住什么？** `m_openSerial` 在每次打开时递增。`HandleEvent` 将当时的代次随排队工作送给 `onPowered` 等，处理前再比一次，可以丢弃排队期间已经过期的工作。原生 `TECAMEvent` 本身没有应用的代次字段。一个旧硬件事件若到达观察者时已是新对象，不能仅凭这个整数识别来源。还需核对对象、状态和当前动作资格，尤其不能把任意一个 Ready 当成 −18 恢复完成。

### 5.2.2 申请配置、方向/hint 实验开关

打开前的配置影响相机固件选用的模式。先看 `OPEN want` 与 `OPEN hintidx`，再看 `PRE-RESERVE`。默认值可在 `CamEngine` 构造函数复核。

| 选项 | 正常值 | 解释 |
| --- | --- | --- |
| `optCamIndex / optPriority` | 0 / 0 | 后置主相机、默认优先级 |
| `optOrientOverride / optOrientMode` | true / −1 | 采用 UI 线程预先获取的横屏模式。它不决定 UI 按钮方向和 JPEG 的 EXIF |
| `optUseCaseHint / optHintIdx` | true / −1 | 申请相机前提示将要使用的照片尺寸。强制指定时 hint 索引优先于 `optSizeIdx` |
| `optUsageOrient / optAutoRot` | false / −1 | 默认不主动配置 UsageOrientation 和自动旋转 |
| `optFormat / optSizeIdx` | 0 / −1 | 使用自动格式和正常选档 |
| `optVf / optPrepareAfterVf / optBurst` | true / false / 0 | 先准备照片，再按需启动取景。常规单拍 |
| `optDirect / optVfGate` | false / false | 位图取景，取景门控关闭 |

`New2L` 成功后才有对象可用。`preHint` 优先选 `EFormatExif`，否则试 `EFormatJpeg`，检查最多 64 个枚举位置。808 自动提示跳过超过 12,000,000 像素的档位。N8 的提示优先精确匹配，否则可能提示枚举到的最大档。最终能拍哪档取决于后面的 Prepare 和 N8 的硬限制。仅凭提示行不能断言启用了大图。

随后启动 20 秒打开计时器并 `Reserve()`。`ReserveComplete` 成功才请求 `PowerOn()`。上电成功再排 `onPowered(serial)`，申请或上电失败走 `onAsyncFail`，被抢占走 `onLost`。若第一次普通失败允许基线降级，UI 会用 `CmdDisableBaselineLevers` 关闭方向覆盖、UsageOrientation 和使用场景提示后再试。保留 `OPEN` 的前后两组参数，才能判断哪次打开用了哪种策略。

### 5.2.3 `onPowered(serial)` 中先回放参数，再准备照片

1. 先要求代次仍匹配、`d->cam` 非空、状态仍为 Opening。读取 `CameraInfo` 提供的闪光、白平衡、场景和照片格式。按本次格式重新枚举，保留有效尺寸及对应的设备原始下标 `m_sizeIdx`。中间若有无效档，列表行号与设备下标已经不同。
2. 探测 ROI、高级设置和图像处理能力。`ADV iso`、`evSteps`、`focusRanges`、`afTypes`、`SupportedAFAssistantLight` 和 `ROI supported` 用于解释可见选项。可选接口缺失时只撤销依赖它的能力。按请求和机型约束选首选尺寸。
3. **先 `applyAll()`**，再处理实验性自动旋转、连拍和强制索引。默认没有提前启动 VF。提交 `PrepareImageCaptureL(d->fmt, m_sizeIdx[i])`，优先尝试请求档，接着按第 5.6 节回退。
4. 两机都将尺寸顺序交给 `PcamPreparePlan::begin`，最多记录四项，每项最多五次。`continuePrepare()` 只在相机有效、处于 Opening 且计划属于当前代时执行。`PREPARE … try 0` 为第一次。`KErrNotReady`（−18）和 `KErrInUse`（−14）均启动 500 ms 单次定时器并立刻返回，换档前的最后一次临时错误也要等。其他错误可以直接进入下一档。下一次执行重新取得相机指针，关闭时停表并清除计划。这里没有嵌套事件循环，也没有快门补拍。
5. 所有备选尺寸耗尽后调用 `fail("prepare", d->prepare.lastError())`。若先关闭或触发打开超时，旧计划直接作废。排查时将 `OPEN`、每次 `PREPARE`、关闭和 20 秒打开计时放在一起。四个备选尺寸各试五次是计划的容量上限，不能据此预言实际耗时。
6. 记下真正准备成功的 `m_capSize`，设置并读回 JPEG 质量。`optVf && !m_vfPaused` 时启动 VF 及其看门狗。另行探测 `CCameraSnapshot` 的 JPEG 480×360 快照，失败可以继续。快照、连续 VF、全尺寸 JPEG 是三条路径。
7. 停打开看门狗，发出 `focusInfo` 和 `readyInfo`，N8 另发专有能力，最后 `setState(Ready)`。取景启动失败不会令准备成功的尺寸自动失效。遇到 Ready 无图先查当前页面及取景日志。

### 5.2.4 `startVf()` · 位图取景器

- 若 `m_vfPaused` 为真直接返回 false（**暂停意图优先于任何恢复**）。若 `ViewFinderActive()` 已true直接返回。
- 根据 `vfRequest` 和拍摄画幅 `m_capSize` 调整宽高比。宽高取偶 `TSize(w&~1,h&~1)`。
- `optDirect` 当前为 false（direct viewfinder 在 Symbian 上未采用）。生产走 `StartViewFinderBitmapsL(TSize)`。
- 两机都在 `ViewFinderReady` 入口核对错误和实际缓冲地址。出错时归还非空缓冲，不解引用空地址。只有 Ready 或 Capturing 继续。若页面暂停，或 `m_frameNotifyPending` 表示上次通知还没归还，执行 `Release`，增加 `vfReturned` 和 `vfSkipped` 后直接返回，不去锁住位图堆。
- 正常路径调用 `BitmapL(0)`，按显示模式选 RGB32 或 RGB16。宽高均须大于 0 且不超过 16,384。先准备写槽、目标首地址和行距。每行有效字节为宽度乘 4 或乘 2，源和目标行距都要达到这个长度。再 `BeginDataAccess`，逐行复制有效字节，`EndDataAccess`，归还原生缓冲后才记录诊断或通知 Qt。无效模式、地址或分配失败要查 `VF copy dropped`。
- 三个槽分离界面当前帧、排队中的帧和可写帧。`emitFrameReady` 取得通知额度时让 `m_frame` 浅引用该槽并轮换写槽。若发射时抛异常则清回额度。完整拍照走独立的 `ImageBufferReady`，不得按这条取景节流规则省略写盘。
- 两机的 `onFrame` 都先保存快照、递增帧号并调用 `frameConsumed()`，再决定是否重绘。即使页面不画这帧也要应答。808 还要看参数页转场、首绘和滑动快照。测试时让 UI 短暂繁忙，再进出静态页，检查返回后帧号能否继续增加。

### 5.2.5 怎样区分相机慢、UI 慢与有意暂停

`VF start bitmaps req` 记录请求与返回的尺寸，`VF first frame` 表示已经有位图。`VfRateWindow::sample` 只在 Ready 且未暂停时计时。状态切换、暂停恢复或新开位图取景都会使采样重新起步。首窗从第 1 帧到第 30 帧，跨 **29 个间隔**，此后每 600 个间隔再记一次。按 `active fps = spanFrames × 1000 / spanMs` 验算。若仅有较短片段，没有第二个采样点很正常。从启动算起的全程平均数会受停在静态页的时长影响。

| 场景 | 808 | N8 |
| --- | --- | --- |
| 主取景 | 允许实时更新 | 允许实时更新。另查 `VFUI` 的主界面采样，区分相机回调和 UI 收到的频率 |
| `SOpt` 参数页 | 保留实时取景，转场期间避免每帧重复重绘 | 使用灰底，暂停取景。不能把 808 的重绘分支直接覆盖到这里 |
| 冲图、素材库、LUT 库、设置 | 暂停 | 暂停 |
| 离开暂停页 | `resumeVf` 重新核对前台与页面，排 `CmdSetVfPaused(false)` | 同样核对。还要覆盖从 SOpt 返回主界面的路径 |

`m_vfPaused` 表示页面的暂停意图，跨 teardown 保留。新相机在静态页 Ready 时允许没有首帧。若停在主取景，按以下判据诊断。

1. `onVfWatch` 每 3 秒检查。没有对象、尚未 Ready、关闭 VF、已暂停、处于 gated 或直出模式均跳过。两机都读取 `vfProgress() = m_frames + vfSkipped`，只要取得进展就重置重试数及停滞标志。没有新复制帧且通知仍在途时，检查 `VF waiting UI`。原生源仍在交帧，此时禁止清除通知标记或重启硬件。
2. 两机在无进展且屏幕亮着时重新查 `ViewFinderActive()`。若仍 active，标记 `m_vfStalled`，避免调用可能卡死的 Stop。连续 active 等待不消耗重启次数，下一次检查仍会查询。转为 inactive 后清除 stalled，在五次预算内才执行 `startVf` 并计一次。即使启动次数已满，也继续识别 active 无帧，便于后续暂停和拆机避开硬停。两机都限制了等待和无进展诊断的重复输出，没再打印同一行不能单独证明恢复。
3. 若引擎帧数增长而画面不变，先查通知、应答和页面重绘。素材库加载中仍有输入与心跳时先查解码、手势和目标图，不要重启已经暂停的相机。

### 5.2.6 案例 · 每个缓冲都归还了吗？

若看到取景帧数小于归还数，先找同一相机会话的 `VF flow`。一次 808 退出时记录如下。

```text
VF flow frames=306 released=310 skipped=4 uiTicks=41 afId=5 uiAf=5
```

- 此次成功复制 306 帧，主动跳过 4 帧，合计与归还的 310 个缓冲相符。同一组计数可能在关闭和析构时再次打印，不能累加。
- 这次相等不是通用公式。带错误的非空缓冲、状态不符或复制失败也会归还，排查差额须看 `VF frame error`、`VF copy dropped` 和状态变化。
- `uiTicks` 由窗口 `onTick` 更新。它不等于画面帧数。`afId` 记录引擎的尝试号，`uiAf` 由窗口进入 `onAfDone` 时先登记。两个号相同只证明窗口见过这个编号。还要检查它是否因过时而被拒绝。
- 遇到 `VF watchdog active without progress`，按时间对齐 `queued`、`painting`、`uiTicks`、前后台与屏幕状态。单个日志停点无法判明相机、存储、窗口服务或整机冻结的责任。

**换到 N8 时怎样取证。** 在本机的 `onVfWatch` 对照 `VF waiting UI` 的 `frames`、`skipped` 和 `afId`。若出现 `active without progress`，再比较 `released` 和 `queued`。在窗口 `onFrame` 找 `N8 VFUI` 的平均与最大间隔。N8 不打印上面的 808 退出汇总，不能把缺少 `uiTicks` 或 `uiAf` 当作没有心跳或对焦失败。

**取景有图，快照却报错。** 在一次 808 拍摄中，`SNAPSHOT jpeg format unsupported` 和随后的 `CAPTURE buffer` 成功同时出现。前者只说明硬件快照格式不可用，后者报告交付 4000×3000 和 9,590,433 字节。继续检查 `CAPWRITE` 和目标文件，才能确认原片是否保存。

**用一次打开过程验证判断**

圈出同一个 `OPEN want` 到 `VF first frame` 的片段。把第一次读取能力的时间定为零，分开看接口返回、尺寸准备和第一帧。

| 距第一次读取能力 | 观察 | 判读 |
|---|---|---|
| 0 至 5 ms | ROI 为 0x1，AF 辅助灯支持 0x3，ISO 列表 6 项、EV 列表 25 项 | 只说明本次设备报告的能力。列表项数与 ISO 和 EV 当前值分开记 |
| 96 至 98 ms | `PREPARE 3840x2160 idx 5 try 0` 成功，JPEG 质量 100 读回 100 | 第一档第一次准备成功。要证明实际交付还须看拍摄后的 JPEG |
| 116 ms | 位图取景请求与返回均为 640×360 | 有尺寸，尚未见帧 |
| 130 至 209 ms | UI 记 Ready，随后 ND 自动档设置成功，最后记到 `VF first frame` | 两条日志相距 79 ms，不能拿这个差值表示完整启动时间，也无法据此认定已完成屏幕刷新 |

以上是一次 808 设备观测。再分别注入临时错误、关闭打断和迟到帧，核对失败分支不会沿用前一次的尺寸或把旧帧当成新首帧。

## 5.3 相机能力如何变成 UI 选项

在两机的 `continuePrepare` 成功分支跟进 `emitReadyInfo()`。它先发 `readyInfo(...)`，窗口 `onReadyInfo` 将各字段解析为本地快照。N8 随后还发 `n8Caps`，两种通知都排在 Ready 状态之前。

| 信号字段 | UI快照 | 用途 |
|---|---|---|
| `sizes`（以分号分隔多个 `WxH`） | `m_sizesSnap` | `openOpt(6)` 按机型过滤，808 为 5–12 MP，N8 为 5–9 MP。`resFor()` 也使用本表 |
| `isoRates`（逗号分隔） | `m_isoRatesSnap` | 组装 ISO 可用档位 |
| `evSteps`（逗号分隔） | `m_evStepsSnap` | 构造设备实际支持的 EV 列表 |
| `maxZoom` | `m_maxZoomSnap` | 变焦滑条上限/缩放值 |
| `flash/wb/scene/focusRanges/focusModes/afLightSup` | 对应 `m_*Snap` | 显示/启用哪些选项。不支持项隐藏或复位 |
| `capSize`（WxH） | `m_capSizeSnap` | 当前实际拍摄尺寸，`resFor`校正、LUT适用性、UI显示 |
| `vfDirect` | `m_vfDirectSnap` | 标识直出模式。默认位图模式为 0，−18 恢复须再等可用帧 |
| 独立信号 `errorText` | `m_lastErrorSnap` | 在 Failed 状态前抵达，区分被抢占与普通失败 |
| N8 的 `n8Caps → onN8Caps` | `m_hasAfSnap / m_ndAvailSnap / m_adjMaskSnap / m_capsKnownSnap` | 决定 AF、ND 和图像调整控件是否可用 |

**尺寸页为什么要等 Ready**

1. 构造窗口时显式初始化快照，尤其是数字和布尔字段。区分“还没有能力报告”和“已经报告不支持”。N8 还要看 `m_capsKnownSnap`。
2. 若在 Opening 时清空 `m_sizesSnap`，会导致尺寸页没有选项。保留旧表也不足以保证表中尺寸仍可用。两机都在等待重开时推迟建页，等能力报告更新并完成 Ready 的尺寸校正。
3. 比较 `resFor()` 与 `m_capSizeSnap`。两者有效却不同，最多再安排三次延迟打开。仍不匹配时，`m_resizeGaveUp` 阻止反复重开，保留实际准备成功的档。尺寸匹配或用户手动选择时恢复预算。
4. N8 还会检查上次保存的尺寸是否在新枚举中。出现 `SIZE FIX` 时一起核对新旧尺寸、画幅及设置文件。

## 5.4 参数设置与重放 `applyAll/applyPhotoSettings`

按时间分三次检查同一组参数。

1. `PCamWindow::applyPhotoSettings` 在打开前先排 UI 参数。还没有相机对象时 setter 可以只存意图。808 的 `CmdSetZoom` 将设置重放的编号放入参数 c，实时拖动用 b。相机未建时先记 `zoomPreset`，`applyAll` 使用一次后清空。N8 的设置重放不附 808 的 c 编号，拖动则用本机的 `m_zoomTicket`。打开之后仍须按新上限在 Ready 重放。
2. `CamEngine::applyAll` 在 Prepare **之前**按闪光、白平衡、场景、ISO、EV、对焦范围、变焦、图像调整、辅助灯的顺序回放。辅助灯为非负模式才主动写。Prepare 成功以后另设 JPEG quality。切换场景可能改变其他自动值，必须把 `SET` 的返回码、读回值和最终照片一起看。
3. UI 收到新 Ready 后依据新能力再同步。`lutSoftwareAdjust()` 为真时，把硬件亮度、对比度和饱和度发成零，软件套色后再应用三项。否则按 UI 值的两倍发硬件。N8 的三个位分别为亮度 1、对比度 2、饱和度 4。低三位不全，即 `(mask & 7) != 7`，会关闭调整面板、运行值归零并发零清除旧效果。N8 目标将 ND 支持值明确置为假，切勿把 808 的 ND 命令列入 N8 必达日志。

**复验**　固定测试卡、光源和尺寸，依次测试无 LUT、有效 LUT、切换尺寸重开、后台重建。两机查 `SET`、`JPEG quality set` 与实际照片，808 另查 `CMD ndSet`。若重开后颜色过重，先检查旧硬件值是否清空，再查软件是否重复应用。

**添加相机参数时怎样检查**
- 在 `CamCmdOp` 增加操作，在 `camCmd` 分派给参数设置函数。缓存目标值，补上 `applyAll` 重放。若界面依赖硬件能力，再扩充 `readyInfo` 和窗口快照。UI 不能直接调用 `d->adv`。
- 在 `open()` 前修改参数，此时设置函数只缓存目标值。跟进准备拍摄时的调用和返回值，核实命令真正到达硬件。启动时没报错不足以确认设置生效。
- 在 Ready 时换到另一个有效尺寸，检查相机重建后是否重放参数。再选一次同样的尺寸作对照。若辅助灯不亮、ND 未恢复或焦段丢失，分别核对 `m_vfPaused`、`afLight` 和参数重放顺序。

## 5.5 原生异步回调与错误处理

对照原生回调和引擎内部的定时槽，先决定是谁触发了当前动作。

| 回调 | 作用/注意 |
|---|---|
| `HandleEvent(event)` | 处理 Reserve、PowerOn、失去相机、AF 等原生事件。结合状态和实际排队的槽读 `ECAM event` |
| `CamEnginePriv::ViewFinderReady` | 核对状态和缓冲。获准复制时检查位图尺寸、格式与行距，写入独立槽，归还原生缓冲后才尝试发出 Qt 通知 |
| `ImageBufferReady(buffer,err)` | 先分辨取消、重复和状态。处理有效回调时，复制后释放原生缓冲，确认写线程接手或直接给出失败终态，才能解除采集看门狗 |
| `CamEngine::onVfWatch` 定时槽 | 位图取景保守恢复，按 5.2.5 区分 active 和 inactive。取景门控默认关闭 |

**读懂失败的先后顺序**

- `fail(what,err)` 保存错误、输出日志并 teardown，`setState(Failed)` **先发 `errorText`，再发 `stateChanged`**。把顺序交换会使 UI 用上一次的错误选择恢复策略。
- `onLost(serial)` 排除旧代、已关、无对象或正在脱离的工作。没有正在写入的有效 JPEG 时拆机并报告 `camera taken by another app`。若 Capturing、`writerHasJpeg`、写入代次和写入定时器都吻合，先 `detach()` 并 `teardown(true)`，释放 ECam，留下唯一文件回执。
- 两机都用 `PcamDetachedWrite` 保存回执到达前的最后意图。默认 `ReportLoss`，此时先发 `captured` 再进入 Failed。期间请求关闭改为 `StayClosed`，请求打开则记 `Reopen` 及目标尺寸。按最后一次请求收尾，覆盖顺序要双向测。退出整个应用另有 `shutdownForExit`，见第 04 章。
- `onAsyncFail` 处理排队的申请或上电失败。UI 的重开预算见[第 04 章](04_启动、相机线程与生命周期.md)。引擎 Prepare 重试、UI 尺寸校正、被抢占后重开和一次 −18 补拍各有自己的触发条件。两机都检查 `willAutoReopen`，无法自动重开就撤销待补拍。808 在失去有效相机状态时还会中止待发读秒和等焦快门。N8 需另看 `onCamState` 的 AF 清理和 `setForeground` 的读秒取消。

### 5.5.1 用三个故障区分接口责任

| 现场 | 应查的第一处 | 维护动作 |
| --- | --- | --- |
| 没有 `CAPTURE start` | 先看 `CmdCapture` 是否排入队列。808 查 `CAPTURE command not queued`，N8 查 `CAMCMD invoke failed` | 808 在投递失败时清等待，N8 的 `captureOne` 没有检查 `posted`。若命令已到引擎但被拒，两机都会回报 `KErrNotReady`，无需再等原生缓冲 |
| `CAPTURE failure stage=callback` 且 `native=-18` | 拍摄回调直接报告未就绪，核对 `serial`、`open`、帧数和字节数 | 两机都先检查实际缓冲地址。空地址不能取数或释放。即使回调迟到或重复，也要归还非空缓冲 |
| `stage=data` 或 `CAPTURE writer unavailable before file open` | 区分 `DataL`、复制分配与线程启动 | 两机都把错误直接交给 `onCaptureWritten`，避免为报告失败再建线程。先找原生错误和本地结果，再查存储，不能把所有零字节结果都判为盘满 |

在替身中分别喂入原生错误、取数异常、复制失败、写线程未启动和重复回调。每次只允许一个终态，无效数据不启动正常写盘。写线程通知丢失后的处理见[第 06 章](06_快门、拍摄、落盘与超时.md)。

另做一组已完成写入但通知丢失的回放。先让 `CapWriter::receipt` 可读，再分别只放行普通通知、线程完成通知、写入超时槽。三种路线都应在同一序号和路径上只消费一次。窗口收到的参数个数不同，不影响引擎侧回执保护。

## 5.6 相机尺寸、格式、画质与 Exif

读尺寸问题应依次核对 `resFor()` 的请求、`PREPARE` 成功档、`m_capSizeSnap` 和 JPEG 实际交付的 `m_delivered`。VF 只是一张等比例小图，不能用于断言文件像素数。

| 选择阶段 | 808 | N8 |
| --- | --- | --- |
| 尚未收到枚举 | 有有效的保存尺寸就先用它。否则自动且非夜景先请求 3840×2160，其余传 0×0 交给引擎 | 保存尺寸须通过 `n8SizeOk`，其余先请求 4000×2248 |
| 明确手选 | 要求仍在枚举列表中。正常页面列 5–12 MP | 还要通过 5–9 MP 过滤 |
| 自动选择 | `defaultRes` 在正常范围找宽幅、最靠近 8 MP 的备选尺寸。夜景自动或未选有效尺寸时跳过这个优先项 | 同样寻找宽幅、接近 8 MP 的合法档。`nightSmall=false` |
| 常规选档失败 | 先按当前画幅，再忽略画幅。宽高比大于 1.6 视为宽幅。若 LUT 开启且有效或 `nightSmall` 成立，这一步只找 5,000,000 至 5,200,000 像素。仍失败才取不超过 12,000,000 的最大档 | 回退仍受 `n8SizeOk` 限制，最后一步同样不能跳过 |
| 原生 Prepare | 排除超过 12,000,000 像素的档位。首选后，先查 5–12 MP，最后才考虑更小档位，备选尺寸总数受 5.2.3 限制 | `n8CaptureSizeOk` 再保证 5–9 MP，不能因准备失败放开 12 MP |

因此，打开 LUT 本身不保证自动换成 5 MP。明确手选和常用默认尺寸都在小图搜索之前。修改尺寸策略要同步检查 ini 校验、`openOpt(6)`、`defaultRes`、`resFor` 和引擎上限。若仅放开 UI，会在 Ready 后反复校正，最终放弃。

- 默认选 `EFormatExif`，不支持再试 `EFormatJpeg`。`jpegq` 接受 80、90、100，缺失或不合法时回到 80。这是窗口从设置读出的值。`CamEngine` 构造时的暂存值为 808 的 95、N8 的 90，正常启动由 `CmdSetJpegQuality` 覆盖。检查 `JPEG quality set` 的请求与读回值，不能把构造值当作用户档位。
- 快门采样照片方向，`ImageBufferReady` 中用 `jpegSetExifOrientation` 写入复制出来的 JPEG。检查 `CAPTURE orient write FAILED`，同时对照原片及冲图方向。锁定 UI 方向不能直接改写已有照片。
- `CmdOpen` 传入 640×360 或 640×480 的 VF 边界。`startVf` 再按实际采集比例缩入这个矩形，宽高取偶。不能把构造时的默认 `vfRequest` 或快照的 480×360 当作常规 VF 交付尺寸。

### 5.6.1 能枚举的尺寸为何没有出现在菜单

808 的尺寸枚举可能包含 7152×5368 和 7728×4354。桌面让合成 JPEG 经过回调、方向处理、保存和缩放读取，只能说明取得缓冲之后的链条可接受这种样本。按 7152×5368 计算，两张 32 位整图约需 293 MiB，还没计编码、界面和设备占用。先查 `m_sizes`，再查菜单过滤与原生 Prepare 上限。808 的拍摄上限为 12 MP，N8 另查 5–9 MP 的本机约束。

还要分清两类 JPEG。相机原片来自 ECam，套色后重新编码由应用负责。一次 808 独立编码测试中，系统默认 ICL 能编码，显式硬件选项返回 −5。Q100 量化表指纹与 Qt 不同，不能据此宣布启用硬件加速或同质提速。实验工具与产品包分开，读法见[第 17 章](17_工具手册与用途.md)。

## 5.7 ND、ROI、AF辅助等设备特殊接口

- **ND。** 808 通过 `MGosCameraAdvancedSettings5` 的 `GetSupportedNDFilterL`、`GetNDFilterL` 和 `SetNDFilterL` 查询或设置滤镜。`ndCycle()` 在 0x01 自动、0x02 关闭和 0x20 开启之间切换。查看 `CMD ndSet` 结果。N8 的 `PCAM_TARGET_N8` 分支跳过这个私有接口，能力快照报告不可用。
- **ROI。** 两机先探测 `CCameraROI` 及 `EFocusROISupported`。支持时首次点焦请求为 1×1。若看到 `ROI supported=0x0`，引擎会释放接口，触摸位置仍可作为界面提示。N8 另查是否支持 Single AF，不使用 808 的 `CmdSetFocusBox`。详见第 07 章。
- **辅助对焦灯。** `afLightDesired()` 根据用户设置、夜景和临时需要决定请求，`setAfLight` 经高级设置下发。核对 `SET afLight` 和 `afLightReadback()`，N8 无 AF 时不发。
- **对焦模式和手动距离。** `setFocusMode`、`setFocusDistance`、`focusMode` 和 `focusDistance` 提供低层设置与读取。N8 另查支持位和 `m_hasAf`。存在调用接口不能证明用户一定能选择手动对焦。
- **实验接口**　看到 `setAeLock`、`ndQuery` 等名称时，逐一核对头文件、实现、命令分发、调用点和设备返回。不能由函数声明（例如 `setAfLock`）推断当前产品已提供该功能。

## 5.8 日志里的 CamEngine 关键事件

| 日志 | 含义 | 排查用途 |
|---|---|---|
| `STATE Opening/Ready/Closed/Capturing/Failed` | 引擎状态变化 | 用于排列关键事件 |
| `OPEN want` / `PRE-RESERVE sizes` / `ADV` | 请求、提示备选尺寸、设备能力 | 先按打开代次分组，查是否在降级路径 |
| `PREPARE … idx … try` / `JPEG quality set` | 设备索引、尝试次数、质量读回 | 分清提示档与真正成功的档 |
| `VF start bitmaps req` / `VF first frame` / `VF frames=… active fps=…` | 请求、首帧、活跃时间窗口 | 对比页面、暂停状态和采样间隔 |
| `SET iso`、`SET ev`、`SET wb`、`SET flash` | 部分记录错误码，部分另有读回值 | 逐个核对设备支持、实际请求和照片 EXIF |
| `AF start / AF LOCKED / AF FAILED / AF timeout` + `FOCUS LOCK regions err` | AF流程 | 对焦失败定位 |
| `CAPTURE start/orient/buffer err/...MATCH` | 拍照关键路径 | 尺寸不匹配、写盘错误 |
| `STATE`后大量ECAM event | 原生事件流 | 与状态对照 |
| `STATE Capturing` 后的 `captured` 终态与后续状态 | 采集、写入及恢复 | 最终结果以错误、字节、文件为准。旧 Ready 也可能紧随 −18，不能推断拍照成功 |
| `FAIL` / `CAPTURE failure stage=…` | 打开失败或拍摄回调、取数失败 | 对照 `serial`、`open`、`frames` 与 `af`，再按第 06 章判重试资格 |

**验收练习**

1. 在两机各做一次横竖握冷启动、尺寸切换、设置返回、参数页进出。记录每次目标尺寸、实际档、VF 暂停意图、Ready、首帧与活跃帧率。N8 另检查无 ND 不下发命令，图像调整能力不全时只发清零值。
2. 在两机各自的桌面替身中给首选尺寸连续返回五次 −18，在第五次等待内插入关闭和重新打开。检查旧计划不能把第二个尺寸发给新对象。去掉关闭再跑，第二档的尝试编号必须从零开始。
3. 先让帧计数不动，模拟两次 active、一次 inactive，再给新帧。预期前两次没有硬停，第三次只重启一次，帧到达清计数。另做一次分配失败和一次通知异常，确认缓冲和通知额度都能归还。
4. 已交给写线程后模拟相机被抢占，先关闭再打开、先打开再关闭各一次。每张原片只能有一份终态，下一次打开不能继承上张照片的失败。桌面可验证顺序和次数，真机负责验证取景、镜头、闪光与文件。

---

下一章　[06 快门、拍摄、落盘与超时](06_快门、拍摄、落盘与超时.md) · 返回 [总目录](README.md)
