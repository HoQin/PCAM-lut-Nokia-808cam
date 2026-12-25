# 官方 Cxe / ECam 对焦流程（cxe-api-reverse 反汇编结论）

VA 以 cxengine codeBase 0x8000 为准。材料：decompressed/cxengine.uncompressed.dll（153,660B）；decompressed/cameraapp.uncompressed.exe。

## 官方 still 的实际流程（重要）
1. cameraapp QML 的 CxqStillCaptureControl -> CxeFocusControl。Qt 层 startAutofocus 允许 mode 0/2/3；连续对焦 mode 5/6 走 updateContinuousFocus。
2. CxeFocusControlPrivate::start (0x16c50)：参数 r1=FocusMode(0..6), r2=bool(是否触发外部 capture 状态流程), r3=TPoint(x,y)。
   - 0=Auto,1=Hyperfocal,2=Full,3=Macro,4=Infinity,5=ContinuousFull,6=ContinuousMacro。
   - 先检查 iface+0x6c !=0，否则 return5；ROI!=(-1,-1) 时只允许 mode∉{0,2,3} 的拒绝条件（即普通 mode 可以带 ROI）。
3. 0x16b84：
   - mode5: SetFocusRange(0); SetAutoFocusType(2 Continuous)
   - mode6: SetFocusRange(3); SetAutoFocusType(2)
   - 其他: SetFocusRange(0x13404转换mode); SetAutoFocusType(1 Single)。
     0x13404映射: 0/2→0 Auto; 1→0x20 Hyperfocal; 3→1 Macro; 4→0x40 Infinity。
4. still 默认是 Single，**没有 CAF 确认窗、没有 retry，也没有 Normal→Hyper 自动阶梯**。
5. 成功/失败：OptimalFocus 事件 UID 0x1027375C 被映射为 Event 3。event3:
   - mode 5/6 忽略
   - error!=0 → setState(8)（失败）
   - error==0 → setState(2)（成功；0x16f3a→0x179c8 发 public stateChanged(2,error)）
   没有 OptimalFocus 查询/轮询/二次确认。Continuous 的完成不是 OptimalFocus：Event4(AFType2) 到且 mode5/6 时 setState(2)。
6. Off：reset 0x16f3e 调 iface->SetAutoFocusType(0)。重触发：若 start 前 state==4(AFType2) → 先 Off、置等待，收到 event AFType2 后回 0x16ce2 分支再 0x16b84 重设。
7. **没有硬件 AF lock**：cxengine 的 ecamadvsettings imports 中无 AutoFocusLockOn/SetAutoFocusLockOn；cameraapp focusLocked 只写本地成员 [this+0x21] 并发 Qt 信号，不传给 Cxe/ECam。
   → Pcam v9 的 SetAutoFocusLockOn 不是官方做法（不保证有效）。

## ROI（关键、已搬到 v10）
函数 0xb72c→0x14bec（SetROI，point）；0xb740→0x14c7e（Reset）。
- 0x14bec: 先 CCameraROI::SupportedROISettings 只检查 bit0(=EFocusROISupported=1)。
- 将传入 (x,y) 设 iTl，再 TSize(1,1)+SetSize → iRectangle=(x,y,x+1,y+1)，**是 1×1 点框，不是大矩形**。
- iReferenceSize = [iface+0x64, iface+0x68] = 构造时= -1；0x1509c 写为传入 viewfinder 窗口 TRect 的宽高。**是显示矩形尺寸**：16:9 640×360，4:3约480×360。不是 native frame 640×480。
- iPriority=0, iType=EROIFocus=1。无缩放/居中/夹范围。SetROIL 返回 void；不 TRAP 错误（可能 leave）。
- ResetROIsL(1) 只 reset focus ROI；缓存 x,y 清为 -1。
- 官方 QML 用屏幕像素：(0..width,0..height)；width=取景显示宽、height=360；只挡越界外。

## 与 Pcam 之前做法的差异（v5–v9）
- 我们曾用 cx±half 大对焦框（121×121）、随 zoom 缩、参考 native640×480、CAF 400ms确认、Single→CAF→Normal→Hyper 阶梯——官方全没有。
- **v10 开始照官方：1×1 point ROI + 显示尺寸参考 + 一次 Single，无阶梯/无CAF自动重试**。
- 官方仍用 ECam：cxe imports ecamadvsettings/ecamroi/ecam 等。
- 0x16c50 的 r2(bool)=cameraapp startAutofocus 恒1；它仅影响 event3 成功后是否调 0x124ec([this+0x34])，以及 cameraapp 100ms 后 startCapture 的延时；不是 ECam 限制。
- 相机app 0x10f8e updateFocusState：state2或8且[this+0x20]!=0→ Qt QTimer::singleShot(100, startCapture())；100ms是Qt层延时拍照，不是对焦。

## 尚未证明
- 官方 1×1 ROI 为什么可能扩大为硬件默认AF区，未知。它如何与我们的 SIS 交互需真机验证。
- 官方总体比 Pcam 好仅用户感知；我们没有官方实测对比。
- 无 Cxe 的 startFocus/锁定额外状态来自未知模块（已看的部分没有）。
- 相关反汇编注释：cxe_focus_private_annot.txt / cxe_focus_sm_annot.txt / cxe_focus_16f30.txt / cxe_ecam_calls.txt / cxe_camiface_annot.txt。
