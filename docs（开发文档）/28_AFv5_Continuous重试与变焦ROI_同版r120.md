# AF v5：Single→Continuous→Normal→Hyper + 变焦缩 ROI（同版 r120，2026-12-18 深夜）

> 用户 02:56 日志：v4 后仍“拉风箱/跑焦/屏幕晃动”，且称低像素容易、12/9/8MP 必失败。
> 流程：读新日志 → 3 位只读智能体（CAF设计/ROI设计/UI卡屏线索）+ 我改 → af-v5-review（抓1 P1修）→ 编译。**未真机。**

## 1. v4 日志结论（025633.log，02:45:10 起，去旧段）

- v4 状态修复有效：17 次变焦结束后 0 次自动中心 AF（v3.2 是 24/28）；12 次点按抢占、6 次 drain done、2 次旧代迟到被 tooSoon 忽略。
- 但 **顶层对焦 103：首轮真成功 56，Normal 4，Hyper 40** → 真点焦约58%，仍大量失败。
- **不是分辨率**：4000x3000 zoom0 4/4、zoom20 9/10、zoom40 29/53、zoom60 **3/15**、zoom100 1/5；低像素样本几乎全在 zoom60（2592:3/4、3840:4/5、4000x2248:0/3）→ 混淆变量，不能证明分辨率。
- 失败仍是 ECam `OptimalFocus -12104`，不是 App 超时；v4 已无 zoom 自动回中心，所以**残留根因是高倍变焦下 Single AF 本身大量失败**。
- RSP paint：中位89、P90 207、max646ms，≥500ms 6次（旧日志0次）；VF fps 640x480 中位约10、8000x3000最低5.4；v4 无逐帧/清屏日志。UI 卡/花屏另列后续（局部刷新与 getFrame 新帧可能错位，需截图确认）。
- 用户 quote: 官方相机对焦后稳定；第三方 CameraPro 有 continuous；808官方宣称 continuous autofocus；Qt Mobility源码也是 SetAutoFocusType(Single/Continuous)。
- 808 focusModes=0x1 无manual、focusDistance始终0 → 无法用开源 对比度爬山算法自行驱镜。

## 2. v5 改动

### 2.1 真正的 Continuous retry（Single 失败后同ROI第二次）

旧 r34 曾 Single→Continuous→Hyper，但 Continuous 收到第一 OptimalFocus 后没关 AF type → 持续事件/假绿白框，r35撤回。**startAfContinuous 源码一直在但不再调用**。

v5 阶梯（window）：
- 首轮 Single 失败（retry0→1）：**不再立刻切 Normal**；`m_afFallback=false`（CAF 同 ROI/焦段，成功是真正的点对焦→绿），150ms 后 `afFallbackStart()` 调 `m_cam->startAfContinuous()`。
- CAF 失败（retry1→2）：`m_afFallback=true`，150ms后新槽 `afNormalStart()`：`setFocusRange(0x02)+startAf()`。
- Normal 失败（retry2→3）：set 0x20 + startAf（原 Hyper 兜底）。
- Hyper 成功（retry≥3 且 wasFallback）：琥珀；Manual 不支持则log skip。
- 原阈值 `m_afRetry>=2` 改 `>=3`；`afWillRetry` 灯保持改 `<=2`。
- `m_afFallback` 在 CAF 期间保持false → CAF 成功 is green，不会被设 fallbackOk。

### 2.2 CamEngine CAF 收尾

- 新增 `m_afContinuous`。startAf置false；startAfContinuous置true、超时 **1500ms**（原2500）；cancel/teardown清零；cancelAf先清pending/stop/id++再指针判断。
- `HandleEvent OptimalFocus` 连续分支：dt<100ms 的早到事件只log+return（不清pending、不Off、不emit）；dt>=100 才清 pending/continuous & stop timer；**先 `SetAutoFocusType(Off)` 并读回 AutoFocusType 打日志，再 emit afDone(cafOk, attemptId)**；CAF error0⇒ok=true，-12104⇒false。
- 因先 Off 再 emit 不改 attempt id，窗口 `attemptId==afAttemptId()` 仍过；emit 内若 `shootAfter` 调 captureOne 也安全（Off 已发）。
- `onAfTimeout`：CAF先 Off 再 timeout emit false（Single 原逻辑）。
- 仍怕取消后迟到事件≥100ms误认CAF——无接口 attempt token；日志无timeout，上一Single失败事件已消费，此风险属残留但无法彻底消。

### 2.3 变焦 ROI（缩小看样框）

`CamEngine::setFocusPoint`：
```
baseHalf = max(48, min(refW,refH)/6) = 60
if m_zoom>0 && m_maxZoom>0:
  z=qBound(0,m_zoom,m_maxZoom)
  shrink=((baseHalf-30)*z + m_maxZoom/2)/m_maxZoom
  half=qMax(30, baseHalf-shrink)
```
zoom=0 时与原值完全相同；zoom从0→max时 half 60→30（121²→61²，约49%→25%面积）。假说：高倍时原框把前景/背景混合导致 -12104；此前无ROI大小回读，日志只能证“值得试”，不能证因果。
- `FOCUS AREA` 日志扩展：`x y ref=WxH half=<half> zoom=<m_zoom>/<m_maxZoom> -> err`，便于验收两版区别。
- 其它ROI坐标、ref、ROI类型/priority/Reset时序不变；重试不重设ROI。

## 3. 复核

`af-v5-review` 复核 v5：无P0；抓1 P1：CAF dt<100 早到事件虽log ignored却仍清pending/Off/emit false→会误杀；已改 **dt<100 直接 return（保留 pending/timer）** 后重编译。复审称早到P1闭；仍提醒 ≥100ms 旧err0可冒认 CAF的错误（接口无token，残余）。
- UI卡/花屏：`af-v5-ui-glitch` 查：新RSP≥500 6次旧0；疑似 2488/2582-84 局部侧条刷新 + paint从新帧取图(2836-82/2924-78) 有新老拼接撕裂；camengine m_frame memcpy无锁但同线程…尚需截图/录像确认，本轮未改UI。

## 4. 新包（v5）

| 包 | 大小 | SHA-256 |
|---|---:|---|
| `Pcam_v1.22-内置lut版.sis` | **14,036,288** | `67DF98D300CF9AC31B7B5B925F3124CF2FE13490E7F92FA523BA7273F7E26DAB` |
| `Pcam_v1.22-无内置.sis` | **365,920** | `9298AF55ED58F2A434543A1E7C138BDE1234D5838583D24DB78EFE0535755EEE` |

## 5. 新日志验收（真机）

- `AF failed -> ...then Continuous retry (same ROI)` 出现；
- `AF CAF result ok=...dt=...`、`AF CAF stop -> AutoFocusType readback=0x0` 出现；连续AF后不再有大量 OptimalFocus（若仍有→Off失败）。
- CAF成功显示绿（auto）；失败→`AF failed -> normal range retry (after CAF)` →正常→Hyper琥珀。
- `FOCUS AREA ... half=... zoom=...`：zoom0应half60；zoom60应约?；确认日志有。
- 若CAF仍很差/更慢：可回到Single→Normal→Hyper，但不要恢复v4以上已知错。
## 6. 未做/风险

- 未真机；ROI缩小可能使弱光/低对比更差；CAF可能产生多个OptimalFocus/首结果可信性未知（dt<100丢弃只处理时间，非真代次）。
- 本轮没有修UI卡/花屏（仅查线索）。
- N8尚未合v5。
