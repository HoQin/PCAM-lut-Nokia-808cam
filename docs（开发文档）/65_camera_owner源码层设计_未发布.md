# camera-owner 线程重构 — 源码层设计（未发布，不刷版本）

> 2026-12-21；仅设计/分析，不改源码、不出包。
> 约束：不改 AF 时序；UI 线程保持唯一，不按页面开线程；全部 CCamera 调用只在相机线程执行。

## 1. 现状（pcamwindow.cpp 对 m_cam 直接调用统计）

159 处直接调用，37 个 CamEngine 方法：

| 次数 | 方法 | 现在用法 |
|---:|---|---|
| 29 | state() | 立即同步读 |
| 19 | setAfLight() | 立即调用 |
| 14 | setFocusRange() | 立即调用 |
| 10 | cancelAf() | 立即调用 |
| 8 | setVfPaused() | 同步 Stop/Start，最危险 |
| 6 | frame() | 返回 const QImage&，每帧绘制直接读 |
| 5 | captureSize() | 立即同步读 |
| 4 | setZoom() / 4 maxDigitalZoom() | 读+写 |
| 3 | resetFocusPoint() / startAf() / open() / sizes() / setIso/ setWb/ setEv/ setFlash/ lastError()/supportedFocusModes()/ndSet() | 混合同步读/写 |
| 2 | focusMode/focusDistance/afAttemptId/setFocusMode/setFocusDistance/setImageAdjust/setJpegQuality/close | |
| 1 | capture(), startAfContinuous(), setFocusPoint(), setScene(), frameCount(), vfDirect(), focusRanges(), isoRates(), evSteps() | capture 返回 bool |

关键事实：
- `CamEngine` 构造（UI 线程）创建 QTimer，并 `CPeriodic::NewL` 的 gateTimer（当前 optVfGate 恒 false，不工作）；CCamera 是 `open()` 里 `CCamera::New2L` 创建，因此要在相机线程创建相机，就需在相机线程调用 `open()`。
- `CamEngine` 的信号 `stateChanged/frameReady/afDone/captured/imageBufferReady` 现由 UI 线程直接发出/连接；迁线程后自动变 QueuedConnection，参数是值类型。
- `frame()` 返回 `const QImage&`，由 UI 的 onFrame/paint 直接读；若 worker 写 `m_frame` 会数据竞争。必须改成跨线程快照读。
- 不少 getter 的返回值被 UI 立刻用于条件/分支（state 29 处、captureSize 5 处等）；不能简单改成 queued invoke 无返回值。
- 正常相机调用顺序必须保持：`open` → `onPowered`（reserve/power/prepare/startVf）→ `setState Ready` → 设置 → 快门/对焦 → `teardown`。

## 2. 建议分层

### CamWorker（运行在专用 QThread）
- 在 worker 线程创建/拥有：`CamEngine`、CCamera、active objects、所有 QTimer/CPeriodic。
- 所有方法只允许本线程调用（由 Qt queued 命令进入）。
- 发送值信号：`stateChanged(int)`、`frameReady(QImage)`、`afDone(bool,int)`、`captured(QString,int,int,int)`、`imageBufferReady(QString,QByteArray)`。
- 关闭时：UI 发 `requestClose` → worker执行 teardown → worker事件循环 quit/线程 join。

### CamFacade / CamSnapshot（UI 线程）
UI 的 PCamWindow 不再持有 `CamEngine*`，只持有：
- 缓存快照：`state`、`captureSize`、`sizes`、`isoRates/evSteps`、`lastError`、`lastFrame`、`vfPaused`、`afAttemptId` 等。
- 这些由 worker 的值信号更新；读取仍同步从 UI 本地快照，不等 worker。
- fire-and-forget 命令：setXxx/startAf/cancelAf/setVfPaused/open/close 通过 queued invoke/signal 发给 worker；返回值不等待。
- 需要结果的调用要改成“请求+信号”：
  - `capture` bool → 改为 `captureRequested(path,orient)`，结果由现有 captured/timeout 信号表达；
  - `focusDistance/focusMode/ndSet/expInfo` → 改为请求 id + 结果信号，或按使用场景取消同步要求；
  - `setVfPaused` → 请求，不等待；UI 用自己 `desiredPaused` 状态防重复。
- 不得在 UI 线程放一把互斥锁等 worker（否则相机卡住 UI 仍卡）。

## 3. 迁移顺序（每步都可回退可编译）
1. **读/缓存层**：把 state/captureSize/sizes 等改从 UI 快照读；保留 CamEngine 在 UI 线程，先验证无行为变化。
2. **命令队列**：建立 CamThread + 在 worker 创建 CamEngine；void setters/startAf 等排队。状态/信号改 queued。
3. **frame 快照**：worker 发 QImage 值副本，UI 保留 `m_frameSnap`；去掉对 m_frame 的跨线程引用。
4. **返回值改造**：capture bool、ndSet、focusDistance 等改成请求/结果。
5. **VF 生命周期全部仅 worker 执行**；UI 的 desired state 发送可合并/去重，不再直接调用 Stop/Start/PowerOff/Release。
6. **45s timeout rebuild** 逻辑移入 worker 内部（v49 的 close+open 在 worker 执行）。
7. 完成四包编译、静态审查、对照原生源码与真机测试。

## 4. 未解决/不能拍脑袋的点
- `m_frame` 被以 29~30fps 推送；QImage implicit-share 跨线程复制安全，但 UI 端需要锁或信号排队；Qt 4.8 Symbian queued signal 高帧率内存/延迟需实机验证。
- `CamEngine` 内部 `waitMs()`（processEvents）若在 worker 线程调用会启动嵌套 worker 事件循环；迁移后必须删除或改成内部定时器，不能沿用（否则会递归处理队列/改变顺序）。
- `CapWriter` 现从 worker 发信号回 UI；迁移后仍应回 UI 或直接由 worker 管理，需要检查 QPointer<CamEngine> 生命周期。
- 此设计不改 AF 算法、不新增延时、不按页面拆线程。
