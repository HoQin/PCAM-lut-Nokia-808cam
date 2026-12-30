# 附表 C 函数与符号索引

> 808 的 `window_*.inc` 由 `pcamwindow.cpp` 包含。N8 的同类逻辑大多直接在 `pcamwindow.cpp`，对照第 02 章的索引。查找时先限定一台手机的源码目录。

## C.1 入口、线程与生命周期

| 符号/函数 | 文件 | 职责 | 章 |
|---|---|---|---|
| `DcApp` / `symbianEventFilter` | main.cpp | QApplication子类；接Symbian focus lost/gained→`setForeground` | 04 |
| `main()` | main.cpp | 初始化日志/图形系统/窗口/事件循环；启动日志 | 04 |
| `PCamWindow::PCamWindow` | pcamwindow.cpp | 初始化成员/定时器/信号连接；创建相机线程并moveToThread | 02/04 |
| `PcamStartup::run`、`onStartupReady`、`restoreStartupSnapshot` | startup_p.h、pcamwindow.cpp、window_lut_library.inc | 启动准备、快照交付和相机启动条件 | 04 |
| `PcamResources`、`PcamIdleWork`、`PcamPageGuard` | resources_p.h、idlework_p.h、pages_p.h | 可选工作让路与页面输入保护时钟 | 09、14 |
| `~PCamWindow` | pcamwindow.cpp | 停线程/worker/释放；注意退出wait风险 | 04/14 |
| `CamEngine::CamEngine` | camengine.cpp | 初始化选项、状态、timers；UI线程预计算屏幕land mode；move到相机线程 | 04 |
| `~CamEngine` | camengine.cpp | blockSignals、等CapWriter、teardown、delete d | 04 |
| `moveToThread` / `m_camThread` / `QThread::finished→deleteLater` | pcamwindow.cpp | 相机对象线程归属与销毁顺序 | 04 |
| `CamEngine::setState/fail` | camengine.cpp | 状态切换/错误记录/失败teardown | 04/05 |
| `CamEngine::teardown/close/open` | camengine.cpp | 拆除/关闭/发起打开（New2L等）；alreadyCancelled闸门 | 04/05/06 |
| `CamEngine::onPowered(serial)` | camengine.cpp | 枚举、applyAll、Prepare、JPEG 质量、按需 VF、能力和 Ready。preHint 在 open 的 Reserve 之前 | 05 |
| `CamEngine::startVf` / `setVfPaused` | camengine.cpp | 启动、暂停、恢复取景 | 05 |
| `CamEngine::setVfPaused` / `vfPaused` | camengine.h/.cpp | 暂停意图，跨teardown保留 | 04/05 |
| `PCamWindow::closeEngines/openEngine/openEngineDeferred` | window_camera.inc | UI侧关闭/打开/延迟打开；m_openPending/reopen | 04 |
| `PCamWindow::onCamState(int)` | window_camera.inc | 状态槽；Opening/Closed/Ready/Failed处理 | 04 |
| `PCamWindow::setForeground(bool)` | window_foreground.inc | 前后台停/恢复定时器、Tone reset、关闭/重开、键捕获 | 04 |
| `captureKeys(bool)` | window_camera.inc | Symbian捕获相机键；m_keys/m_keyH；重复调用幂等 | 04/12 |
| `opts`/`opt*` CamEngine | camengine.h/.cpp | 打开策略实验（方向/hint/format等）；别随意启用 | 05 |

## C.2 命令、信号、快照

| 符号 | 文件 | 职责 | 章 |
|---|---|---|---|
| `CamEngine::CamCmdOp` | camengine.h | UI→相机线程命令枚举（Open/Close/Set*/AF/Capture/VfPaused/NdSet等） | 02/04 |
| `camSend(...)` | window_appearance.inc(static) | 同线程直调/跨线程Queued invoke camCmd；统一命令入口 | 02/04 |
| `CamEngine::camCmd(...)` | camengine.cpp | 中央switch→方法；CmdCapture拒绝emit captured(KErrNotReady) | 02/04 |
| `stateChanged(int)` | camengine signals | 状态值信号；UI onCamState | 04 |
| `frameReady(QImage)` | camengine signals | 三槽ring已发射槽的QImage浅引用；onFrame更新m_frameSnap；frameConsumed ack后才发射下一帧/轮换写槽 | 02/04/05 |
| `m_afAttemptSnap/m_afPendingAttempt/afDone(bool,int)` | window_focus.inc、camengine.cpp | 808 窗口先分配尝试号，引擎保留并回传。N8 另查 `afAttemptChanged` | 07 |
| `focusInfo(int,int)`、`zoomApplied(int,int,int,int)` | camengine signals | 焦点信息，变焦请求值、实际值、执行状态、票据 | 07、08 |
| `readyInfo(...)` | camengine signals | 能力/尺寸/capSize/vfDirect等打包 | 05 |
| `errorText(QString)` | camengine signals | Failed错误文本→m_lastErrorSnap | 05 |
| `captured(path,bytes,err,ms,rawSample)` | camengine.h | 808 拍照终态带原片样本，N8 的信号为四参数 | 06 |
| `imageBufferReady(path,jpeg)` | camengine signals | JPEG缓冲到内存即发，供提前预览 | 06/10 |
| `PCamWindow::onCamState/onFrame/onAfDone/onCaptured/onImageBuffer` | window_camera.inc、window_focus.inc、window_capture.inc | UI侧各信号槽 | 04/06/07 |
| `onReadyInfo(...)` | window_camera.inc | 更新m_sizesSnap/m_isoRatesSnap/m_evStepsSnap等能力快照 | 05 |
| `m_camState` | pcamwindow.h | UI本地相机状态快照；不等于worker即时state | 04 |
| `m_openPending` | pcamwindow.h | 打开在途/防重入；Opening到清、Ready/Failed/close清 | 04 |
| `m_reopenAfterSizeChange` | pcamwindow.h | 切尺寸先Close后Open保护 | 04 |
| `m_captureCmdPending` | pcamwindow.h | 命令发出后的保护，状态或结果到达时可清除，例如 Capturing | 06 |
| `m_openSizeAfterReady` | pcamwindow.h | 重开期间点尺寸条→Ready后自动开页意图 | 04/09 |
| `m_sizesSnap/m_capSizeSnap/m_*Snap` | pcamwindow.h | 构造函数初始化，能力和状态通知更新 UI 快照 | 04、05 |
| `PcamCaptureRecovery::registerShot/acceptResult/consume` | cameraops_p.h | 记录在途路径、一次认领和补拍资格 | 06 |
| `PcamZoomTransfer::request/complete` | cameraops_p.h、window_zoom.inc | 变焦票据、过期回执与最新请求 | 08 |

## C.3 相机应用层（PCamWindow 主流程）

| 符号/函数 | 职责 | 章 |
|---|---|---|
| `applyPhotoSettings()` | UI把当前参数排队给camCmd（重放） | 04/08 |
| `resFor()/defaultRes()/lutApplies()` | 目标、默认和套色尺寸限制，808 至多 1200 万像素，N8 至多 900 万像素 | 05、08、11 |
| `loadSettings()/saveSettings()` | ini读取/保存各用户设置 | 08/15 |
| `shutter()` | 快门入口：倒计时/取消/状态闸门→shootNow | 06 |
| `onCountdown()/shootNow()/captureOne()` | 倒计时/拍前对焦等待/存储路径/命名/发CmdCapture/冲洗预置 | 06 |
| `startAf(pt,shootPending,fromTap)` | AF总入口：抢占/pending/attempt/ROI/灯/启动 | 07 |
| `onAfDone(bool,int)` | 结果与代次校验，重试和对焦后继续拍摄 | 07 |
| `afRetargetStart()/afRelock()/afterAfCapture()` | 排空后新AF/空闲预对焦/拍前100ms后抓拍 | 07 |
| `postAfCommand/startAf/afRetargetStart/onAfDone` | 808 的尝试号、起焦、改点和回执。早期阶梯对焦的函数不直接套用 | 07、14 |
| `onZoomSend()/onZoomApplied(int,int,int,int)/cancelAfForZoomChange()` | 变焦在途、票据、状态、回执和 AF | 08 |
| `setMode(int)`/`flashCycle/evCycle/wbCycle/isoCycle/ndCycle` | 参数循环/模式切换 | 08 |
| `openSurface(Surface)` | 页面总入口与统一清理/缓存清理/中止job/暂停恢复 | 09/10 |
| `closeGallery()` | 清选择、缩放和惯性。保留有界缩略图，按条件让同图读取供择色接续。尚未结束的读取继续定时回收 | 12 |
| `openOpt(int)/optTap/optScrollMax/drawOpt` | 选项页（含尺寸页）数据/命中/绘制/滚动 | 09 |
| `barTap/leftHit/railHit/adjHit/adjPosToStep` | 主界面、调整面板和滑块坐标换算 | 08、09 |
| `drawLiveFrame/drawVf/drawOverlays/prescaleVf/drawCompOverlay` | 主取景帧绘制/增益预览/叠加层/烘焙 | 09 |
| `evGain16/previewGainRGB/isoGain16/applyImageAdjustOnly` | 曝光与 ISO 近似预览和调整。查 window_preview_color.inc、window_frame.inc 和 window_develop_io.inc | 08、09 |
| `buildBar/buildRail/barValue` | 顶栏/左右栏缓存位图与值显示 | 09 |
| `onTick()/setMsg()/msgClear()` | 周期维护和提示条。不要把容量查询塞回每个周期 | 09 |
| `setForeground` 细节 | 前后台边界；见C.1 | 04 |
| `openGlxGallery()/openLatestShot()` | 核对系统图库和最新照片入口，先看图库设置 | 09/12 |
| `exportDiagLog()` | 导出日志+状态快照到diag | 13 |

## C.4 CamEngine 功能

| 符号/函数 | 文件 | 职责 | 章 |
|---|---|---|---|
| `setIso/setEv/setWb/setFlash/setScene/setFocusRange/setZoom/setJpegQuality/setImageAdjust/setAfLight` | camengine.cpp | 参数setter（无cam时缓存；applyAll重放） | 05/08 |
| `setFocusPoint/setFocusBox/resetFocusPoint` | camengine.cpp | 808 点区域、扩框和重置，N8 不照搬 | 07 |
| `startAf/cancelAf/onAfTimeout` | camengine.cpp | `CmdStartAfContinuous` 由 `startAf` 的第二参数表示。先查实际命令来源 | 07 |
| `focusMode/focusDistance/setFocusMode/setFocusDistance` | camengine.cpp | 对焦模式/距离诊断/手动扫描 | 07 |
| `capture(path,orient)` | camengine.cpp | 拍照入口：serial/state/capTimer/CaptureImage | 06 |
| `ImageBufferReady(buffer,err)` | camengine.cpp(CamEnginePriv) | JPEG缓冲校验/复制/方向写入/发信号/写盘 | 06 |
| `onCaptureWritten(serial,path,bytes,rc,ms)` | camengine.cpp | 先核序号，再发 captured，通常转 Ready，写入期间失去相机则转 Failed | 06 |
| `afterCapture()` | camengine.cpp | 恢复取景。启动失败时由 `resumeTimer` 安排 300 ms 异步重试 | 06、14 |
| `onCaptureTimeout()` | camengine.cpp | 45 秒采集超时，通知超时后重建 | 06 |
| `onWriteTimeout()` | camengine.cpp | 独立的 60 秒写盘超时 | 06 |
| `rebuildAfterCaptureTimeout()` | camengine.cpp | 检查调用点。当前拍照超时不依赖此槽 | 06/14 |
| `onOpenTimeout/onAfTimeout/onLost/onAsyncFail` | camengine.cpp | 打开超时/AF超时/相机丢失/异步失败（按serial）；onLost的Failed不消耗基线降级，由UI一次m_postLossRecovery无降级重开 | 04/05 |
| `m_triedBaseline/m_postLossRecovery/m_resizeTries/m_resizeGaveUp` | pcamwindow.h/.cpp | 基线降级一次性标记/onLost自愈窗口/尺寸自校正次数与放弃封顶（尺寸匹配或手动选尺寸复位） | 04/05 |
| `ndQuery/ndSet` | camengine.cpp | 808 ND自定义接口；N8门控 | 05/08 |
| `probe/expInfo/setShutter/setExposureMode/setAeLock/setAfLock` | camengine.cpp | 实验/诊断/未接生产；setAfLock仅声明无实现(808) | 14 |
| `focusInfo/emitFocusInfo/afLightReadback` | camengine.cpp | 对焦/灯回读诊断 | 07 |
| `readyInfo`拼装/emits | camengine.cpp | onPowered末尾发能力 | 05 |
| `m_openSerial/m_captureSerial/m_afPendingAttempt` | camengine.h | 引擎代次。808 窗口查 `m_afAttemptSnap` | 04、06、07 |
| `CapWriter` | camengine.cpp/相关 | 后台写JPEG文件，serial回调 | 06 |
| `gated/optVfGate/gateTimer/gateTick/onVfGate*` | camengine.cpp | 取景门控接口。先查启用条件和实际回调 | 14 |

## C.5 相机辅助/基础

| 符号 | 文件 | 职责 | 章 |
|---|---|---|---|
| `GosClock` | gosclock.h | Symbian单调时钟；vTickPeriod原子缓存 | 04/14 |
| `glogInit/glogAsync/GLOG/glogFlush/glogShutdown` | glog.cpp、glog.h | 打开、异步入队、刷新与停止 | 13 |
| `wdStart/wdStalls` | wd.cpp | 兼容占位。空实现或返回零不能证明未卡顿 | 13、14 |
| `SensLevel::start/DataReceived/orientation` | senslevel.cpp | 加速度计方向、UI 姿态与 EXIF | 04、08 |
| `Tone::prepare/ready/play/setVolumePercent/reset` | tone.cpp | MdaAudio声音/会话重建 | 12 |
| `jpegDims/exifExposure` | camengine.cpp | JPEG 尺寸与曝光信息 | 06 |
| `jpegExifOrientation/jpegSetExifOrientation/jpegOrientImage` | jpegmeta.cpp | EXIF方向读写/像素旋转 | 10/12 |
| `jpegExifOrientationFile/jpegSetExifOrientationFile` | jpegmeta.cpp | 检查文件中的 EXIF 方向与实际像素关系 | 12 |

## C.6 LUT / NR

| 符号 | 文件 | 职责 | 章 |
|---|---|---|---|
| `Lut::load/isValid/apply/applyInto/applyAbortable` | lut.cpp/.h | 加载/有效性/原地/读写/可中止套色 | 11 |
| `lutCachePath/lutCacheLoad/lutCacheSave` | lut.cpp | 缓存路径/读/写（PCLUT121） | 11 |
| `lutCubeFixed/lutBuildAxis/lutParseFloats` | lut.cpp | .cube数值定点解析/轴表/浮点头部解析 | 11 |
| `LutWorker::submit/stop/abortJob/clearQueue/run` | developworker_p.h | 冲洗后台队列/取消/gate作业 | 10/11 |
| `lutGateAllow/Revoke/Allows/Commit` | devcommit_p.inc | 文件提交闸门（全局mutex+jobId） | 10 |
| `nrApply/nrApplyPreviewCancelable/nrApplyNoAbort/nrApplyCore` | noisered.cpp/.h | 定稿与各机型预览的质感处理 | 12 |
| `PairedBoxWindow/buildVarianceTable/enhanceRows` | noisered.cpp | 负档窗口统计、方差表和正档三行锐化 | 12 |
| `g_jobAbort` | noisered.h | QAtomicInt，长任务中止 | 10/12 |
| `refWidth/sf/r/rc/eps/atab` | noisered.cpp | 预览比例缩放与强度参数 | 12 |

## C.7 冲洗/成片/文件事务

| 符号/函数 | 文件 | 职责 | 章 |
|---|---|---|---|
| `applyLutTo(path)` | window_lut_library.inc | 提交LUT/NR job、预览/定稿调度 | 10 |
| `nrReprocess()/nrRestore0()` | window_texture.inc | 质感变化重算/回0恢复nr0 | 10 |
| `submitDevFinal()` | window_develop_controls.inc、window_texture.inc | lutStage 依底图缓存取 650 或 0 ms。预览先到时，也可能在原片就绪后提交 | 10 |
| `confirmDev()` | window_develop_controls.inc | 确定/返回；等定稿/按choice删除/离开 | 10 |
| `devTap/devUiReady/devButtonsReady/devCancelAllowed` | window_develop_controls.inc、pcamwindow.h | 808 逐项检查按钮、一般交互和撤销条件 | 10 |
| `drawDev(p)` | window_develop_view.inc | 冲洗页绘制（负片/渐显/成片/按钮/进度） | 10 |
| `enterDevNow/makeDevPlaceholder/onDevPreviews/lutStage/lutDone` | window_capture.inc、window_texture.inc、window_develop_result.inc | 入页、灰阶占位、预览与定稿 | 10 |
| `onAnim()/onCancelTick()/onNrPaintTick()` | window_motion.inc、window_discard.inc、window_zoom.inc | 冲洗渐显动画/删除读秒/滑块刷新 | 10 |
| `m_dev*`系列成员 | pcamwindow.h | 冲洗状态/图像缓存/路径/jobId/flags；devDiscardAll/openSurface wasDev清m_devPending/m_devFileReady/m_devPreviewStarted；m_closeAfterCapturePending为拍摄在途延迟关相机标志 | 10 |
| `devCleanupFiles/devCleanupLutFiles/devSweepStaleAux/devDiscardAll` | devcleanup_p.inc、window_discard.inc | 派生清理/启动清扫/全部丢弃 | 10 |
| `devLutPathOf/safeReplaceFile/copyDevBackup` | devcommit_p.inc、jpegout_p.h | 808 成片路径、替换与备份复制 | 10 |
| `takeFinal/takePickReceipt` | developworker_p.h | 定稿与选图保存分别取回结果 | 10、11 |
| `m_nr/m_nrAtPress/m_nr0Path/m_devChoice/m_devFinalNr` | pcamwindow.h | NR值/选择/备份/定稿参数 | 10 |

## C.8 素材库

| 符号/函数 | 文件 | 职责 | 章 |
|---|---|---|---|
| `GalDec::launch/run/decode/gridPreview/readRail` | gallerydecode_p.h | 按用途启动、后台读图、源身份复核 | 12 |
| `GalleryIndex/RailIndex/PcamGalleryJob` | galleryindex_p.h、galleryjobs_p.h | 网格与右栏分开索引，停止和销毁分开处理 | 12 |
| `PcamPhoto::target/finalTarget` | galleryphoto_p.h | 当前 808 的有界尺寸计算和最终选择。N8 的 `galleryHiTargetFor` 在另一棵树 | 12 |
| `scanGallery()` | window_gallery_session.inc、galleryindex_p.h | 扫描两盘可用 JPG 含成片，同名通常优先卡，重开路径可优先 | 12 |
| `onGalTick()` | window_gallery_queue.inc | 当前图、网格、重试和待删处理，核对返回结果与选中项 | 12 |
| `drawGallery(p)` | window_gallery_view.inc | 格子/全图/缩放平移绘制/状态 | 12 |
| `galleryTap(pt)` | window_gallery_tap.inc | 缩略图选择/全图点击/双击/手势入口 | 12 |
| `closeGallery()` | window_navigation.inc | 离页停止无关读取，有条件保留同一个选图任务 | 12 |
| `m_galFiles/m_galView/m_galZoom/m_galPan/m_galThumbs/m_photo/m_galDec/m_thumbDec` | pcamwindow.h | 图库数据/缓存/线程 | 12 |
| `PcamPhoto::verifiedCard/deleteNeedsFrame/deleteBlocked` | galleryphoto_p.h | 网格卡证据、实际绘制、防连触与延期删除的样本复核 | 09、12 |
| `deleteGalleryCurrent/clearRailImage` | window_gallery_session.inc、window_rail.inc | 核当前文件，移除后不再画旧入口 | 12 |
| `confirmedMissing/removeFileChecked` | window_develop_io.inc | 区分文件查无与媒体访问失败 | 10、14 |
| `prepareShotCard/publishCard` | developworker_p.h | 工作线程从有效全尺寸图生成并登记小卡 | 10、12 |
| `rememberSavedCard/cacheKeptShots/cacheVerifiedGrid` | window_decode.inc | 按保留选择交接已核小卡，落盘前复查身份 | 10、12 |
| `retirePickedReader` | window_gallery_queue.inc | 接收同图读取的合格结果，按资格交给套色线程 | 11、12 |
| `transformedText/uiInk` | window_appearance.inc | 处理半转和竖屏的字形渲染 | 09 |

## C.9 绘制与UI

| 符号 | 文件 | 职责 | 章 |
|---|---|---|---|
| `paintEvent` | window_frame.inc | 页面绘制分发；局部/整屏 | 09 |
| `drawLuts/drawDev/drawGallery/drawSettings/drawOpt/drawVf/drawOverlays/drawAdjPanel` | window_*_view.inc、window_wheel.inc、window_frame.inc、window_overlays.inc | 各页面/层绘制 | 09 |
| `txt/uiInk/plate/plateAmber/drawIconButton/plateFlat` | window_appearance.inc、window_icons.inc | 文字、色块与按钮 | 09 |
| `buildBar/buildRail/barValue` | window_bars.inc、window_navigation.inc | 顶部/左右栏缓存 | 09 |
| `onKin/listScroll` | window_pointer.inc | 惯性/吸附/统一滚动 | 09 |
| `mousePressEvent/mouseMoveEvent/mouseReleaseEvent/event(QEvent*)` | window_pointer.inc、window_events.inc | 触摸/鼠标/手势路由 | 09 |
| `hwKey/keyPressEvent/keyReleaseEvent` | window_hardware_keys.inc | 实体键扫描码路由、半按和直接拍摄 | 06、07 |
| `openOpt/drawOpt/optTap/optScrollMax/startOptWheelSnap` | window_wheel.inc、window_wheel_animation.inc | 选项页/尺寸页 | 09 |
| `sizeCaption`、`kSizeLabels` | 808 的 `window_wheel.inc`，N8 的 `pcamwindow.cpp` | 按尺寸页文案查字图，配合 `icons/size_labels.png` 和 qrc 检查显示 |
| `hasLabelPixels` | 808 的 `window_appearance.inc`，N8 的 `pcamwindow.cpp` | 检查生成的文字图是否有可见像素，定位文字转换与缓存问题 |
| `drawSettings/settingsTap/exportDiagLog` | window_preferences_view.inc、window_diagnostics.inc | 设置页/诊断导出 | 08/13 |
| `m_optKind/m_optSizes/m_optLabels/m_optVals/m_optSel/m_optScroll` | pcamwindow.h | 选项数据/当前位置 | 09 |
| `m_optBg/m_bar/m_rail` | pcamwindow.h | 页面/栏位位图缓存 | 09 |

## C.10 快捷查错索引（按符号）

- 看到 `m_openPending`：查第04章；疑点后台卡死/切尺寸/重复打开。
- 看到 `m_captureCmdPending`或`captured`：查第06章；疑点重按快门/超时/取消/写盘。
- 看到 `m_af...`或`AF result ignored`：查第07章；不要加延时。
- 从 808 的 `m_zoomTransfer` 或 N8 的 `m_zoomInFlight` 查第 08 章，对照请求值、实到值、状态和票据。
- 看到 `m_openSizeAfterReady`/`OPTOPEN(6)`：查09/16；尺寸页过渡态问题。
- 从 `m_devJobId`、`lutGateCommit` 查第 10 章，重点看旧结果和文件替换。
- 看到 `PCLUT121/dst.detach()`：查第11；缓存/自别名。
- 看到 `NR skipped/refWidth`：查第12；内存/预览半径。
- 看到 `STATE/FAIL/SURF/OPT tap/RSP paint`：查第13；先还原时序。

---

## C.11 按现象找到双机入口

| 现象 | 按顺序搜索 | 观察点 | 章节 |
|---|---|---|---|
| 输入与回顶 | `galleryGridEvent` → `observeGridPointer` → `expireGridStroke` → `galleryTap` | 先看哪根手指、是否还有旧点，再看最后处理的是网格、标题还是返回。 | 09、12 |
| 主界面转向 | `slideCanMove` → `drawUiSlide` → `drawPortrait` → `drawUiPage` | 先核准备条件，再看固定层和移动层。 | 08、09 |
| 侧键与起滑 | `drawLiveFrame` → `onOptTransTick` → `drawOptTransition` → `drawViewHistogram` | 对照新帧、局部重绘和首段位移。 | 08、09 |
| 新拍缩略图 | `refreshRailLatest` → `onRailDecDone` → `m_railLatestHint` | 确认最新目标、迟到结果和按钮更新。 | 12 |
| LUT 快选 | `cancelLutQuick` → `launchLutQuick` → `onLutQuickTick` → `finishLutQuick` | 最新意图、超时、底图身份和保存保护。 | 11 |
| 冲图初始状态 | `captureOne` → `makeDevPlaceholder` → `enterDevNow` → `onImageBuffer` → `onCaptured` | 分开查占位、预览与落盘。 | 06、10 |
| 高清与复原 | `devZoomEvent` → `devZoomPixels` → `devZoomReading` → `devZoomChanged` → `devZoomRelease` | 显示倍率、来源、解码和手势收尾。 | 10 |
| 质感与文件 | `m_grainEnabled` → `nrApplyPreviewCancelable` 或 `nrApply` → `submitDevFinalNr` → `lutGateCommit` | 比较采样种子、质量、档位和最终提交身份。 | 10–12 |
| 删除与超时 | `retryDevDiscard` → `onDevFinalWatch` → `devSweepStaleAux` | 区分取消请求、任务空闲和文件实际清理。 | 10、14 |
| 失败补拍 | 808 的 `m_recovery` 或 N8 的 `m_retrySource` → `cancelPendingRetry` → `retryCaptureAfterReopen` | 跟随失败路径、打开序号、首帧和取消条件。 | 06 |
| 单图清晰得慢 | `galleryTap` → `onGalTick` → `GalDec::launch` → `drawGallery` | 先查图像身份与缓存，再分开测量首张网格、目标整图与缩放绘制。 | 09、12、13 |
| 日志导出 | `glogAsync` → `glogFlush` → `exportDiagLog` → `onDiagExportFinished` | 普通写入、点击快照和后台结果分别检查。 | 13 |

[返回总目录](README.md) · [第13章 日志诊断](13_日志、诊断与故障排查.md) · [附表D 故障索引](附表D_故障索引.md)
