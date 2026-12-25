# AF v6：CAF确认窗 + 变焦取消在飞AF（同版 r120）

> v5 用户反馈: CAF 后假绿更多、低对比抽搐、预览明暗闪烁。本版未做亮度调整（仅研究）；**临时明暗对比只可AF用，不改成片**。

## 改
1. CAF 不再“首个 OptimalFocus=0 就绿”：camengine 增加 m_afCafCandidate。首个 dt>=100ms 的 err0 只算候选，停原1500ms timeout并重挂400ms；400ms内再收到 err0只log；收到 -12104/其他非0→立即失败+Off+emit false；400ms到点仍在候选→Off+emit true (`AF CAF confirmed stable after 400ms`)。期间取消/新点/zoom/cancel 清candidate。
2. 变焦即时取消在飞AF：`cancelAfForZoomChange()` 在 onZoomSend 和 mouseRelease final send(setZoom后)调用。m_af==1: cancel/restore/灯/清状态/清m_afPt；m_af==2成功锁不动（数字变焦不改焦平面）；m_af==3若在150ms retry wait，清retry/fallback/restore/清点，阻止 afFallbackStart/afNormalStart 再以旧点起AF。
3. 待拍+变焦 P1：若 m_shootAfterAf，取消旧AF但保留待拍，m_af=1+m_afRetargetPending → afRetargetStart 在 zoomT active/m_zoomSwApp 时每100ms重试，停后再 startAf(m_afPt, shoot=true)；m_afRetargetPending 时再来zoom不会重复取消，但会重新挂300ms（待拍）。
4. 变焦中若已有 tap preempt pending（非待拍）→取消pending并清afPt。
5. 以上只改 AF；亮度/EV/ISO/imageAdjust 未改；UI花屏/明暗闪烁未在本版处理。
## 复核
af-v6-review: 修过 P1①「shootAfter待拍变焦没取消/重对」与②「m_af3重试wait被zoom绕过」；之前 v5 CAF早到P1已闭合。还提出「取消后旧事件可迟到~239ms，300ms+100ms门不是绝对」的接口无attempt token残险，v4复核时已接受为观测上界。
## 新包
|包|大小|SHA256|
|---|---:|---|
|Pcam_v1.22-内置lut版.sis|14,036,288|`67DF98D300CF9AC31B7B5B925F3124CF2FE13490E7F92FA523BA7273F7E26DAB`|
|Pcam_v1.22-无内置.sis|365,920|`9298AF55ED58F2A434543A1E7C138BDE1234D5838583D24DB78EFE0535755EEE`|
## 未做
- 真机未验。未加亮度采样；未改预览闪烁；未做 temp EV/contrast。
