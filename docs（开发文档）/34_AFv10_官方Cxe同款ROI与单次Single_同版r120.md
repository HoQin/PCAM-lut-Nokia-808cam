# AF v10：搬官方 Cxe 对焦流程（1×1 point ROI + 显示尺寸参考 + 单次 Single 无自动阶梯） — 同版 r120

依据：已解压/反汇编的官方 cameraapp.exe + cxengine.dll（见 reverse_af/）。
## 官方到底做什么
- cameraapp 是 Qt/QML + 私有 Cxe 引擎。Cxe 内部仍用 ECam：`SetFocusRange(); SetAutoFocusType(1=Single)`；AFTypeOff=0；只有 Continuous 模式(5/6)才 SetAutoFocusType(2)。
- **官方 still 单张只发 Single 一次**：OptimalFocus事件 err==0 → 成功state2；err!=0 → 失败state8。无轮询、无重试、无 CAF 确认窗、无 Normal/Hyper 自动兜底。
- **官方没有硬件AutoFocusLock**（ECam imports无SetAutoFocusLockOn；Qt的focusLocked只写本地bool）。
- **官方 ROI 的矩形是一个 1×1 点框**：0x14bec: iTl=(x,y), TSize(1,1), SetSize → 矩形(x,y,x+1,y+1)；iReferenceSize=取景显示矩形宽高（如640×360、4:3约480×360）；iPriority=0, iType=EROIFocus。不缩放、不居中、不校范围。QML 坐标为屏幕像素。
- Cxe 0x16c50参数: FocusMode + bool + TPoint(x,y)；输入点仅存内部；真 ROI 通过 CCameraROI::SetROIL；ResetROIs(1)清 Focus ROI。SupportedROISettings 仅检查 bit0=EFocusROI。
- 强制重触发：若上一状态特定（state4=AFType2）→先 Off 等 event AFType2→再设 Single。

## v10 改动（相对 v9）
1. `CamEngine::setFocusPoint` 按官方改为 **1×1 point 矩形** `TRect(TPoint(cx,cy),TPoint(cx+1,cy+1))`，iReferenceSize=传入 refW/H。**删掉 half=baseHalf/zoom shrink 的大框**。
2. `startAf` 映射恢复 **屏幕坐标→可见显示区坐标**（vw×vh；4:3 480×360, 16:9 640×360），不再用 native frame 640×480。即 v7 反向撤回（有官方证据）。
3. `onAfDone`：单次 Single 失败后 **不自动 CAF/Normal/Hyper**（官方无阶梯）；失败即红，m_afRetry=0、灯灭。用户要可再点。
4. v8 同点连点保护（CAF阶段）/两色框、v9 SetAutoFocusLockOn 保留（不过官方从来没用lock；v10 没删，只为满足之前锁焦诉求）。CAF 不再被调用。
5. 保留原生其他改动。

## 预期（待真机）
- 日志 `FOCUS AREA point x=.. y=.. ref=.. rect=1x1`
- 一次 tap 一个 AF start（无 Continuous retry / Normal / hyperfocal fallback）；失败红不抽。
- 若成功率高/真清晰：证明关键是1x1 ROI。
- 风险：官方点框可能固件自己放大；若某处1px ROI太小? 官方即如此。若仍不佳，则官方优势不在这条硬件路径，而在Cxe其它模块（未发现）。

## 新包 v10
|包|大小|SHA256|
|---|---:|---|
|Pcam_v1.22-内置lut版.sis|14,036,288|`67DF98D300CF9AC31B7B5B925F3124CF2FE13490E7F92FA523BA7273F7E26DAB`|
|Pcam_v1.22-无内置.sis|365,920|`9298AF55ED58F2A434543A1E7C138BDE1234D5838583D24DB78EFE0535755EEE`|
