# 77：V90 同版修订 — 取景帧三槽 ring（避免 QImage 逐帧 detach 深拷贝）

日期：2026-12-22。版号仍封顶 V90，包名不变、同版覆盖并更新哈希。**本改动已编译进四包；2026-12-22 用户真机反馈“流畅度提升明显”（性能改善已验证）。其它性能项未改。**

## 一、依据

- 用户反馈：正常使用中确实有小卡。
- 性能审查核验：`CamEnginePriv::ViewFinderReady()` 长期复用同一个 `m_frame`，每帧 `scanLine()`/memcpy 写入；`emitFrameReady()` 把同一 QImage 浅引用发给 UI，UI 的 `m_frameSnap` 持有上一帧；下一帧非 const `scanLine()` 触发 Qt 隐式共享 detach：重新分配并拷贝整幅旧帧。日志中 VF 首帧均为 640×480 / 640×360 / 636×358、displaymode 11（每帧约 0.9–1.2MB），avg fps 多数约 7–13；单帧开销不大，但逐帧分配+深拷贝是真实的持续开销，与用户小卡反馈吻合，值得做一次隔离优化。
- 其它调查项（每条 glog flush、cover 调节链、rail 扫描、启动清扫、fade 33ms、SOpt 背景缓存等）本轮均未动；日志分级缓冲/rail 异步等要有测量/回归窗口再做，避免同包混太多变量。

## 二、实现（808/N8 两树，仅 camengine.h / camengine.cpp）

1. **三槽 QImage ring**：`QImage m_frameRing[3]; int m_frameWriteSlot;`
   - `ViewFinderReady()` 不再写单 `m_frame`，而是写 `m_frameRing[m_frameWriteSlot]`；维度/格式不符时只重建该槽；memcpy 到该槽独立存储。首帧日志仍只在 `m_frames==0` 打一次（不会因三槽各建一次而重复三条）。
   - `emitFrameReady()`：
     - `m_frameNotifyPending.testAndSetAcquire(0,1)` 成功（取得单飞名额）时，`m_frame = m_frameRing[m_frameWriteSlot]`（仅浅引用，不拷贝像素），`emit frameReady(m_frame)`，随后 `m_frameWriteSlot=(m_frameWriteSlot+1)%3`。
     - 单飞名额已被占用时**不发射、写槽不动**：期间新到帧只覆盖当前未共享的同一写槽（scratch），不碰 UI/待处理事件仍持有的帧。
   - 三槽轮换下，任一时刻：UI 可能持有“上一已处理槽”、事件队列持有“本次发射槽”，相机只写第三个空闲槽；UI 消费后才放行下一次发射。因此写入槽始终独立引用，不触发 detach，也不覆盖 UI 仍持有的旧帧。
2. **保持兼容别名/接口**：保留 `QImage m_frame` 作为最后一次成功发射帧的引用别名；`frame()` 返回值、信号签名、UI `onFrame`/`frameConsumed`/`m_frameSnap` 均不改。host-only `hostFrame()` 改为自己做单飞发射（仅桌面渲染用，真机包不编译该分支）。
3. **重新打开清空**：`open()` 中在清 `m_frame` 同时清三槽并把写指针复位0（新一代相机不能显示旧帧）。待处理的旧信号仍持有自己的 QImage 共享引用，清槽不会破坏它；`m_frameNotifyPending` 语义未改。
4. **不改**：`PCamWindow`、UI 绘制/缩放/JPEG/LUT/AF/快门、CapWriter、`camengine.cpp` 的相机参数/打开流程/超时等。仅取景帧存储与发射轮换。

## 三、风险与验证

- 潜在风险：若存在本核验遗漏的长期持有 `CamEngine::frame()` 引用（只读调试用，当前源码无调用者/无外部消费者），或 Qt 跨线程 QImage 引用计数行为与预期不同，ring 可能导致数据覆盖/闪烁。已确认所有消费者是 `emit frameReady`/`onFrame` 的浅引用与单飞 ack；`frame()` 无生产调用。若真机出现取景闪烁/撕裂/残帧/变慢，应优先回退此版（仅回退 camengine.h/.cpp 两文件）。
- **2026-12-22 用户真机反馈：取景三槽 ring 后“流畅度提升明显”（性能改善已验证）**。该反馈证明流畅度改善；连续取景、切尺寸/模式、前后台恢复、拍照取景的常规稳定性仍按第15章回归矩阵覆盖；异常回退路径不变（仅 camengine 两文件）。
- 四包全量编译通过；808/N8 工作树与最终快照已同步 camengine.*（moc 未变仍同步）。

## 四、最新四包（同版覆盖）

| 包 | 字节 | SHA-256 |
|---|---:|---|
| 808 内置LUT `Pcam_v1.22-808-内置lut版.sis` | 14,373,520 | `293AC6B140CB5699C2E397DD7F12FD9B761B47C5CE29D3CAD9D39BB0D7A06924` |
| 808 无内置 `Pcam_v1.22-808-无内置.sis` | 703,152 | `5F2073562EEBDFBF562F4C79836124D614442079141A5196C9A1F8873E26543E` |
| N8 内置LUT `Pcam_r125-n8-内置lut版.sis` | 14,370,276 | `AC9F3051AEFB180CEED2B2D8A96617788BB414A36A60E08C2A3F9757DB7BB09C` |
| N8 无内置 `Pcam_r125-n8-无内置版.sis` | 699,920 | `79565EDAB8D1ECD33E600D2CDDEC344515036664B9392F57FCB119029127BE30` |
