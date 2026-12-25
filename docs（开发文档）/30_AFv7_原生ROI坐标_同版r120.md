# AF v7：ROI 改用原生取景帧坐标（640x480）——修正 r29 以来的基础映射错误（同版 r120）

> 11:17 v6 日志：CAF 确认窗后 12 个 confirmed 仍被用户判“糊片绿色”；不再小修 CAF，回查 ROI 基准。
> **v7 只改 ROI 坐标系**：screen→visible display→**native frame (640x480)** 后用 `iReferenceSize=fw x fh`。v5/v6 的 480x360 是“显示区缩放坐标”，不是摄像头原生取景帧。SDK注释通常 reference size 用 viewfinder size；若808固件按原生640x480解释，旧代码的实际焦点会在屏幕点的**左上**：x偏-80、y偏-60（屏幕中心点击实际对到 (239,179)）。这就是“有点对上/绿了却糊”的候选根因，也解释为什么改CAF/状态/变焦都只是打转。
> **这是假设不是证明**（FOCUS LOCK regions 一直 -5，无回读；只有新日志能验证）。然而它是从 r29 起从未改过的基础项，优先于继续改状态机。

## v1 改动（pcamwindow.cpp startAf 的选点映射）
- 原：`dx=pt.x()-left, dy=pt.y()-top; setFocusPoint(dx,dy,vw,vh)`，4:3时 vw=480,vh=360。
- v7：`fw=fr.width(), fh=fr.height()`（实测 VF 640x480）；
  `fx=dx*fw/vw; fy=dy*fh/vh; setFocusPoint(fx,fy,fw,fh)`。
  16:9 若 fr=640x360，则保持不变（已匹配）。
- ROI半宽：baseHalf=qMax(48,min(refW,refH)/6)=80（640x480）；minHalf=baseHalf/2=40；仍按 m_zoom/m_maxZoom 线性 80→40，保持与v5的60→30相同比例（原480的25%→12.5%）。
- `FOCUS AREA` 日志现在应显示 `/ref=640x480`（4:3），替代旧480x360。

## v6 的11:17日志（未改善）
- 顶层51：Single成功9，失败42；CAF42启动：15 candidate，12 confirmed，4 timeout，0 negative；Normal2成?1败?，Hyper1 +1。转终 24 LOCKED / 47。**12个 confirmed 绿色用户仍说糊** → 400ms稳定窗不能证明光学对焦，问题不在CAF瞬时态。
- 6次 `AF cancelled: zoom changed during focus`（v6变焦取消生效）；但“点哪都不准”仍存 → 指向 ROI 映射本身。
- “明暗闪烁”：logs无亮度数据；EV/WB/imageAdjust均0；AF灯10:30关闭后未再1，非灯；v5 CAF及Off扰动AE仍是假设；v6本版没有改亮度/对比（用户明确临时辅助不可入成片）。
## 复核/风险
- 未真机。若这版反而更差 → 回退；该假设的检验就是日志 `ref=640x480` 及同一目标点按后是否真准/清晰。不要再用“绿框多”当成功标准；必须看实际成片清晰。
- v6 没处理明暗/闪烁、没处理按快门待拍变焦边界之外的残余 ticket。

## 新包 v7
|包|大小|SHA256|
|---|---:|---|
|Pcam_v1.22-内置lut版.sis|14,036,288|`67DF98D300CF9AC31B7B5B925F3124CF2FE13490E7F92FA523BA7273F7E26DAB`|
|Pcam_v1.22-无内置.sis|365,920|`9298AF55ED58F2A434543A1E7C138BDE1234D5838583D24DB78EFE0535755EEE`|
