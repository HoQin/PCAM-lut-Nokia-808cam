# 附表 C 函数与符号索引

> 本索引按“职责→函数/变量→所在文件→所在章”组织，供自学时反查。源码行号会变，不提供行号；用编辑器/`rg`搜名字。历史版号/修订代号不在本表出现。

## C.1 入口、线程与生命周期

| 符号/函数 | 文件 | 职责 | 章 |
|---|---|---|---|
| `DcApp` / `symbianEventFilter` | main.cpp | QApplication子类；接Symbian focus lost/gained→`setForeground` | 04 |
| `main()` | main.cpp | 初始化日志/图形系统/窗口/事件循环；启动日志 | 04 |
| `PCamWindow::PCamWindow` | pcamwindow.cpp | 初始化成员/定时器/信号连接；创建相机线程并moveToThread | 02/04 |
| `~PCamWindow` | pcamwindow.cpp | 停线程/worker/释放；注意退出wait风险 | 04/14 |
| `CamEngine::CamEngine` | camengine.cpp | 初始化选项、状态、timers；UI线程预计算屏幕land mode；move到相机线程 | 04 |
| `~CamEngine` | camengine.cpp | blockSignals、等CapWriter、teardown、delete d | 04 |
| `moveToThread` / `m_camThread` / `QThread::finished→deleteLater` | pcamwindow.cpp | 相机对象线程归属与销毁顺序 | 04 |
| `CamEngine::setState/fail` | camengine.cpp | 状态切换/错误记录/失败teardown | 04/05 |
| `CamEngine::teardown/close/open` | camengine.cpp | 拆除/关闭/发起打开（New2L等）；alreadyCancelled闸门 | 04/05/06 |
| `CamEngine::onPowered(serial)` | camengine.cpp | 能力枚举/pre-reserve/prepare/startVf/applyAll/Ready | 05 |
| `CamEngine::startVf` / `stopVf`(若存在) / `setVfPaused` | camengine.cpp | 启停处理取景器/暂停 | 05 |
| `CamEngine::setVfPaused` / `vfPaused` | camengine.h/.cpp | 暂停意图，跨teardown保留 | 04/05 |
| `PCamWindow::closeEngines/openEngine/openEngineDeferred` | pcamwindow.cpp | UI侧关闭/打开/延迟打开；m_openPending/reopen | 04 |
| `PCamWindow::onCamState(int)` | pcamwindow.cpp | 状态槽；Opening/Closed/Ready/Failed处理 | 04 |
| `PCamWindow::setForeground(bool)` | pcamwindow.cpp | 前后台停/恢复定时器、Tone reset、关闭/重开、键捕获 | 04 |
| `captureKeys(bool)` | pcamwindow.cpp | Symbian捕获相机键；m_keys/m_keyH；重复调用幂等 | 04/12 |
| `opts`/`opt*` CamEngine | camengine.h/.cpp | 打开策略实验（方向/hint/format等）；别随意启用 | 05 |

## C.2 命令、信号、快照

| 符号 | 文件 | 职责 | 章 |
|---|---|---|---|
| `CamEngine::CamCmdOp` | camengine.h | UI→相机线程命令枚举（Open/Close/Set*/AF/Capture/VfPaused/NdSet等） | 02/04 |
| `camSend(...)` | pcamwindow.cpp(static) | 同线程直调/跨线程Queued invoke camCmd；统一命令入口 | 02/04 |
| `CamEngine::camCmd(...)` | camengine.cpp | 中央switch→方法；CmdCapture拒绝emit captured(KErrNotReady) | 02/04 |
| `stateChanged(int)` | camengine signals | 状态值信号；UI onCamState | 04 |
| `frameReady(QImage)` | camengine signals | 三槽ring已发射槽的QImage浅引用；onFrame更新m_frameSnap；frameConsumed ack后才发射下一帧/轮换写槽 | 02/04/05 |
| `afAttemptChanged(int)`/`afDone(bool,int)` | camengine signals | AF代次提前通知/结果带attempt | 07 |
| `focusInfo(int,int)`/`zoomApplied(int,int)` | camengine signals | 对焦模式距离/变焦请求+实际值回执 | 07/08 |
| `readyInfo(...)` | camengine signals | 能力/尺寸/capSize/vfDirect等打包 | 05 |
| `errorText(QString)` | camengine signals | Failed错误文本→m_lastErrorSnap | 05 |
| `captured(path,bytes,err,ms)` | camengine signals | 拍照终态（成功/取消/超时/写盘错误/拒绝） | 06 |
| `imageBufferReady(path,jpeg)` | camengine signals | JPEG缓冲到内存即发，供提前预览 | 06/10 |
| `PCamWindow::onCamState/onFrame/onAfDone/onCaptured/onImageBuffer` | pcamwindow.cpp | UI侧各信号槽 | 04/06/07 |
| `onReadyInfo(...)` | pcamwindow.cpp | 更新m_sizesSnap/m_isoRatesSnap/m_evStepsSnap等能力快照 | 05 |
| `m_camState` | pcamwindow.h | UI本地相机状态快照；不等于worker即时state | 04 |
| `m_openPending` | pcamwindow.h | 打开在途/防重入；Opening到清、Ready/Failed/close清 | 04 |
| `m_reopenAfterSizeChange` | pcamwindow.h | 切尺寸先Close后Open保护 | 04 |
| `m_captureCmdPending` | pcamwindow.h | CmdCapture排队到onCaptured之间闸门 | 06 |
| `m_openSizeAfterReady` | pcamwindow.h | 重开期间点尺寸条→Ready后自动开页意图 | 04/09 |
| `m_sizesSnap/m_capSizeSnap/m_*Snap` | pcamwindow.h | UI能力/状态快照； konstruktor初始化；Ready时更新（Opening不要清） | 04/05 |

## C.3 相机应用层（PCamWindow 主流程）

| 符号/函数 | 职责 | 章 |
|---|---|---|
| `applyPhotoSettings()` | UI把当前参数排队给camCmd（重放） | 04/08 |
| `resFor()/defaultRes()/lutApplies()` | 目标尺寸/默认尺寸/LUT适用判断（像素≤12MP） | 05/08/11 |
| `loadSettings()/saveSettings()` | ini读取/保存各用户设置 | 08/15 |
| `shutter()` | 快门入口：倒计时/取消/状态闸门→shootNow | 06 |
| `onCountdown()/shootNow()/captureOne()` | 倒计时/拍前对焦等待/存储路径/命名/发CmdCapture/冲洗预置 | 06 |
| `startAf(pt,shootPending,fromTap)` | AF总入口：抢占/pending/attempt/ROI/灯/启动 | 07 |
| `onAfDone(bool,int)` | 结果校验（pending/stale/attempt）；状态/重试/拍后继续；N8/808差异 | 07 |
| `afRetargetStart()/afRelock()/afterAfCapture()` | 排空后新AF/空闲预对焦/拍前100ms后抓拍 | 07 |
| `afFallbackStart()/afNormalStart()/startMfSweep...` | 历史/兜底/手动扫描；808多为dead、N8部分活；勿乱删 | 07/14 |
| `onZoomSend()/onZoomApplied(int,int)/cancelAfForZoomChange()` | 变焦单飞/25ms节流/回执/与AF交互 | 08 |
| `setMode(int)`/`flashCycle/evCycle/wbCycle/isoCycle/ndCycle` | 参数循环/模式切换 | 08 |
| `openSurface(Surface)` | 页面总入口与统一清理/缓存清理/中止job/暂停恢复 | 09/10 |
| `closeGallery()` | 离图库清缓存/停止3个decoder/停timer | 12 |
| `openOpt(int)/optTap/optScrollMax/drawOpt` | 选项页（含尺寸页）数据/命中/绘制/滚动 | 09 |
| `barTap/leftHit/railHit/adjHit/adjPosToStep/adjPick`等 | 主界面/调整面板hit与参数换算 | 08/09 |
| `drawLiveFrame/drawVf/drawOverlays/prescaleVf/drawCompOverlay` | 主取景帧绘制/增益预览/叠加层/烘焙 | 09 |
| `applyPreview/previewGainRGB/isoGain16/applyGain16/applyAdjPreview` | UI曝光/ISO/白平衡/调节的近似预览 | 08/09 |
| `buildBar/buildRail/barValue` | 顶栏/左右栏缓存位图与值显示 | 09 |
| `onTick()/refreshInfo()/setMsg()/msgClear()` | 周期刷新/剩余空间/提示条 | 09 |
| `setForeground` 细节 | 前后台边界；见C.1 | 04 |
| `openGlxGallery()/openLatestShot()` | 可能的系统/最新照片入口（历史/设置）；按当前设置和源码 | 09/12 |
| `exportDiagLog()` | 导出日志+状态快照到diag | 13 |

## C.4 CamEngine 功能

| 符号/函数 | 文件 | 职责 | 章 |
|---|---|---|---|
| `setIso/setEv/setWb/setFlash/setScene/setFocusRange/setZoom/setJpegQuality/setImageAdjust/setAfLight` | camengine.cpp | 参数setter（无cam时缓存；applyAll重放） | 05/08 |
| `setFocusPoint/resetFocusPoint` | camengine.cpp | 1×1 ROI设置/重置（N8没有ROI） | 07 |
| `startAf/startAfContinuous/cancelAf/onAfTimeout` | camengine.cpp | AF原生Single/CAF API/取消/超时 | 07 |
| `focusMode/focusDistance/setFocusMode/setFocusDistance` | camengine.cpp | 对焦模式/距离诊断/手动扫描 | 07 |
| `capture(path,orient)` | camengine.cpp | 拍照入口：serial/state/capTimer/CaptureImage | 06 |
| `ImageBufferReady(buffer,err)` | camengine.cpp(CamEnginePriv) | JPEG缓冲校验/复制/方向写入/发信号/写盘 | 06 |
| `onCaptureWritten(serial,path,bytes,rc,ms)` | camengine.cpp | 写盘结果校验/afterCapture | 06 |
| `afterCapture()` | camengine.cpp | 恢复VF/状态/发captured；曾含waitMs风险 | 06/14 |
| `onCaptureTimeout()` | camengine.cpp | 45s超时→timeout信号→同线程close/open重建 | 06 |
| `rebuildAfterCaptureTimeout()` | camengine.cpp | 旧超时重建slot，保留历史，当前路径不依赖 | 06/14 |
| `onOpenTimeout/onAfTimeout/onLost/onAsyncFail` | camengine.cpp | 打开超时/AF超时/相机丢失/异步失败（按serial）；onLost的Failed不消耗基线降级，由UI一次m_postLossRecovery无降级重开 | 04/05 |
| `m_triedBaseline/m_postLossRecovery/m_resizeTries/m_resizeGaveUp` | pcamwindow.h/.cpp | 基线降级一次性标记/onLost自愈窗口/尺寸自校正次数与放弃封顶（尺寸匹配或手动选尺寸复位） | 04/05 |
| `ndQuery/ndSet` | camengine.cpp | 808 ND自定义接口；N8门控 | 05/08 |
| `probe/expInfo/setShutter/setExposureMode/setAeLock/setAfLock` | camengine.cpp | 实验/诊断/未接生产；setAfLock仅声明无实现(808) | 14 |
| `focusInfo/emitFocusInfo/afLightReadback` | camengine.cpp | 对焦/灯回读诊断 | 07 |
| `readyInfo`拼装/emits | camengine.cpp | onPowered末尾发能力 | 05 |
| `m_openSerial/m_captureSerial/m_afAttemptId/m_afPendingAttempt` | camengine.h | 引擎代次 | 04/06/07 |
| `CapWriter` | camengine.cpp/相关 | 后台写JPEG文件，serial回调 | 06 |
| `gated/optVfGate/gateTimer/gateTick/onVfGate*` | camengine.cpp | 旧VF门控（未启用/历史死代码） | 14 |

## C.5 相机辅助/基础

| 符号 | 文件 | 职责 | 章 |
|---|---|---|---|
| `GosClock` | gosclock.h | Symbian单调时钟；vTickPeriod原子缓存 | 04/14 |
| `glogInit/GLOG/glogFlush/glogRotateLocked` | glog.cpp | 文件日志/滚动/flush/线程锁 | 13 |
| `wdStart/wdMsSinceQtTick/wdVfFramesSinceQtTick/wdStalls/wdCrumbText` | wd.cpp | 看门狗/面包屑 | 13/14 |
| `SensLevel::start/DataReceived/orientation` | senslevel.cpp | 加速度计方向→EXIF | 04/12 |
| `Tone::prepare/ready/play/setVolumePercent/reset` | tone.cpp | MdaAudio声音/会话重建 | 12 |
| `jpegDims/exifExposure/exifExposure`(静态) | camengine.cpp | JPEG尺寸/曝光信息日志 | 06 |
| `jpegExifOrientation/jpegSetExifOrientation/jpegOrientImage` | jpegmeta.cpp | EXIF方向读写/像素旋转 | 10/12 |
| `jpegExifOrientationFile/jpegSetExifOrientationFile` | jpegmeta.cpp | 文件级EXIF方向（历史方向问题用） | 12 |

## C.6 LUT / NR

| 符号 | 文件 | 职责 | 章 |
|---|---|---|---|
| `Lut::load/isValid/apply/applyInto/applyAbortable` | lut.cpp/.h | 加载/有效性/原地/读写/可中止套色 | 11 |
| `lutCachePath/lutCacheLoad/lutCacheSave` | lut.cpp | 缓存路径/读/写（PCLUT109） | 11 |
| `lutCubeFixed/lutBuildAxis/lutParseFloats` | lut.cpp | .cube数值定点解析/轴表/浮点头部解析 | 11 |
| `LutWorker::submit/stop/abortJob/clearQueue/run` | pcamwindow.cpp | 冲洗后台队列/取消/gate作业 | 10/11 |
| `lutGateAllow/Revoke/Allows/Commit` | pcamwindow.cpp | 文件提交闸门（全局mutex+jobId） | 10 |
| `nrApply/nrApplyNoAbort/nrApplyCore` | noisered.cpp/.h | 后台/主线程预览NR核心 | 12 |
| `BoxWindow/boxSum8/nrApplyCore`内部 | noisered.cpp | 流式窗口均值/方差/atab查表 | 12 |
| `g_jobAbort` | noisered.h | QAtomicInt，长任务中止 | 10/12 |
| `refWidth/sf/r/rc/eps/atab` | noisered.cpp | 预览比例缩放与强度参数 | 12 |

## C.7 冲洗/成片/文件事务

| 符号/函数 | 文件 | 职责 | 章 |
|---|---|---|---|
| `applyLutTo(path)` | pcamwindow.cpp | 提交LUT/NR job、预览/定稿调度 | 10 |
| `nrReprocess()/nrRestore0()` | pcamwindow.cpp | 质感变化重算/回0恢复nr0 | 10 |
| `submitDevFinal()` | pcamwindow.cpp | 全尺寸定稿提交；650ms延迟/确认等待 | 10 |
| `confirmDev()` | pcamwindow.cpp | 确定/返回；等定稿/按choice删除/离开 | 10 |
| `devTap(pt)`/`devCancelAllowed()` | pcamwindow.cpp/.h | 冲洗页触摸（选项/滑块/双击/读秒）；devCancelAllowed仅在m_devFileReady且busy/confirmWait时允许点取消，初始写盘阶段仍锁定 | 10 |
| `drawDev(p)` | pcamwindow.cpp | 冲洗页绘制（负片/渐显/成片/按钮/进度） | 10 |
| `enterDevNow()/grabVfNeg()/onDevPreviews/lutStage/lutDone` | pcamwindow.cpp | 进冲洗/负片/预览/阶段/最终完成槽 | 10 |
| `onAnim()/onCancelTick()/onNrPaintTick()` | pcamwindow.cpp | 冲洗渐显动画/删除读秒/滑块刷新 | 10 |
| `m_dev*`系列成员 | pcamwindow.h | 冲洗状态/图像缓存/路径/jobId/flags；devDiscardAll/openSurface wasDev清m_devPending/m_devFileReady/m_devPreviewStarted；m_closeAfterCapturePending为拍摄在途延迟关相机标志 | 10 |
| `devCleanupFiles/devCleanupLutFiles/devSweepStaleAux/devDiscardAll` | pcamwindow.cpp | 派生清理/启动清扫/全部丢弃 | 10 |
| `devLutPathOf/lutAuxTempName/safeReplaceFile/devAtomicCopy` | pcamwindow.cpp | `_LUT`路径/临时名识别/原子复制 | 10 |
| `m_nr/m_nrAtPress/m_nr0Path/m_devChoice/m_devFinalNr` | pcamwindow.h | NR值/选择/备份/定稿参数 | 10 |

## C.8 素材库

| 符号/函数 | 文件 | 职责 | 章 |
|---|---|---|---|
| `GalDec`（构造/requestStop/wasStopped/run/result/path/index/target） | pcamwindow.cpp | 后台缩放/方向/快解码线程 | 12 |
| `galleryHiTargetFor(path)` | pcamwindow.cpp | 高清目标=EXIF转正后源宽高不封顶 | 12 |
| `scanGallery()` | pcamwindow.cpp | 扫描原片文件、过滤派生、排序/重置列表 | 12 |
| `onGalTick()` | pcamwindow.cpp | 驱动缩略图/600基准/quick/refine解码状态/回收 | 12 |
| `drawGallery(p)` | pcamwindow.cpp | 格子/全图/缩放平移绘制/状态 | 12 |
| `galleryTap(pt)` | pcamwindow.cpp | 缩略图选择/全图点击/双击/手势入口 | 12 |
| `closeGallery()` | pcamwindow.cpp | 离页释放/停止三个解码器 | 12 |
| `m_galFiles/m_galView/m_galZoom/m_galPan/m_galThumbs/m_galFullCache/m_galHi/m_galHiDec/m_galDec/m_thumbDec` | pcamwindow.h | 图库数据/缓存/线程 | 12 |
| `m_galHiFinal/m_galHiRefining/m_galHiRefinePending/m_galZoomIdx/m_galFullBad` | pcamwindow.h | 解码阶段/失败/代次守卫 | 12 |

## C.9 绘制与UI

| 符号 | 文件 | 职责 | 章 |
|---|---|---|---|
| `paintEvent` | pcamwindow.cpp | 页面绘制分发；局部/整屏 | 09 |
| `drawLuts/drawDev/drawGallery/drawSettings/drawOpt/drawVf/drawOverlays/drawAdjPanel` | pcamwindow.cpp | 各页面/层绘制 | 09 |
| `txt/box/plate/plateAmber/glossShutter/roundBtn/gico等` | pcamwindow.cpp(static) | QPainter辅助绘图/控件外观 | 09 |
| `buildBar/buildRail/barValue` | pcamwindow.cpp | 顶部/左右栏缓存 | 09 |
| `onKin/listScroll` | pcamwindow.cpp | 惯性/吸附/统一滚动 | 09 |
| `mousePressEvent/mouseMoveEvent/mouseReleaseEvent/event(QEvent*)` | pcamwindow.cpp | 触摸/鼠标/手势路由 | 09 |
| `hwKey/keyPressEvent/keyReleaseEvent` | pcamwindow.cpp | 实体键扫描码路由/半按/0xe2/0xb4等 | 07/12 |
| `openOpt/drawOpt/optTap/optScrollMax/startOptWheelSnap` | pcamwindow.cpp | 选项页/尺寸页 | 09 |
| `drawSettings/settingsTap/exportDiagLog` | pcamwindow.cpp | 设置页/诊断导出 | 08/13 |
| `m_optKind/m_optSizes/m_optLabels/m_optVals/m_optSel/m_optScroll` | pcamwindow.h | 选项数据/当前位置 | 09 |
| `m_optBg/m_bar/m_rail` | pcamwindow.h | 页面/栏位位图缓存 | 09 |

## C.10 快捷查错索引（按符号）

- 看到 `m_openPending`：查第04章；疑点后台卡死/切尺寸/重复打开。
- 看到 `m_captureCmdPending`或`captured`：查第06章；疑点重按快门/超时/取消/写盘。
- 看到 `m_af...`或`AF result ignored`：查第07章；不要加延时。
- 看到 `m_zoomInFlight`：查第08章；回执 requested/applied。
- 看到 `m_openSizeAfterReady`/`OPTOPEN(6)`：查09/16；尺寸页过渡态问题。
- 看到 `m_devJobId/lutGate`：查第10；旧job/成片覆盖。
- 看到 `PCLUT109/dst.detach()`：查第11；缓存/自别名。
- 看到 `NR skipped/refWidth`：查第12；内存/预览半径。
- 看到 `STATE/FAIL/SURF/OPT tap/RSP paint`：查第13；先还原时序。

---

[返回总目录](README.md) · [第13章 日志诊断](13_日志、诊断与故障排查.md) · [附表D 故障索引](附表D_故障索引.md)
