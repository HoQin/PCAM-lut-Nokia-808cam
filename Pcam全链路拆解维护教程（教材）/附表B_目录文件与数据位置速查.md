# 附表 B 目录、文件与数据位置速查

只需记住两层。电脑上的源码决定程序做什么，手机上的设置与文件决定这次运行用什么。

## B.1　先找到正确的源码目录

| 目录 | 中文含义 | 放什么 | 能否改 |
|---|---|---|---|
| `Pcam全链路拆解维护教程（教材）` | 本教材 | 导学、章节、附表、审校记录、hash | 只维护教材 |
| `docs（开发文档）` | 工程资料 | 双机对照、回归和使用指南 | 写清实际覆盖 |
| `src（808工作源码）` | 808 工作源码 | app 下有源码、图标和字体 | 对照构建树后逐项同步 |
| `N8_port（N8移植版）` | N8 应用目录 | `src/app`、`build_all.py`、N8 两包 | 独立编译并回归。切勿用 808 的窗口实现整树覆盖 |
| `scripts（构建脚本）` | 仓库构建工具 | 编译、打包与校验入口 | 分机型核对，签名材料另存 |

**找文件的小技巧**　先用设备名限制搜索范围，再找函数的定义、实际调用和收到结果的地方。若在两台设备的同名文件同时搜索，容易把不同实现拼到一起。生成的 `moc_`、`qrc_` 文件可用来检查构建结果，不作为手工修改入口。
## B.2 808源码目录 `src（808工作源码）/app` 文件职责

| 文件/目录 | 作用 | 是否手改热点 |
|---|---|---|
| `main.cpp` | 入口、Symbian焦点事件→setForeground、日志、窗口显示 | 改启动/前后台入口要小心 |
| `pcamwindow.h/.cpp` 和 `window_*.inc` | 构造、信号连接与按功能拆分的窗口实现 | 先看第 02 章，再用下表按动作定位 |
| `startup_p.h`、`resources_p.h`、`pages_p.h`、`idlework_p.h` | 启动快照、共享负荷、页面时钟和空闲工作 | 看任务何时可以开始，何时应放弃 |
| `cameraops_p.h`、`shotnames_p.h` | 拍摄路径、补拍资格、变焦票据及名称选择 | 逐次核对请求与回执 |
| `galleryindex_p.h`、`galleryjobs_p.h`、`gallerydecode_p.h`、`galleryphoto_p.h` | 索引、任务寿命、读图与单图状态 | 首屏和放大分开计时 |
| `developworker_p.h`、`devfinal_p.h`、`devcommit_p.inc`、`devcleanup_p.inc` | 图像后台任务、回执、文件提交和清理 | 另核对路径、任务号、撤销和实际文件 |
| `camengine.h/.cpp` | 相机状态机/原生接口/打开/参数/AF/拍照/写盘/超时/ROI/ND | 相机线程唯一；改前读04–08章 |
| `lut.h/.cpp` | `.cube`解析/定点表/四面体插值/缓存 | 改前读11章 |
| `noisered.h/.cpp` | 质感/降噪：负档guided、正档USM+颗粒、内存安全 | 改前读12章 |
| `jpegmeta.h/.cpp` | JPEG EXIF Orientation读写/最小EXIF/像素旋转 | 方向/文件格式问题 |
| `tone.h/.cpp` | MdaAudio提示音/快门声/对焦声/音量/reset | 声音问题 |
| `senslevel.h/.cpp` | 加速度计方向 | 竖拍EXIF/旋转问题 |
| `glog.h/.cpp` | 日志初始化/滚动/线程安全 | 日志诊断基础设施 |
| `wd.h/.cpp` | 全局看门狗接口 | 空实现。定位停顿另查 `vfWatch`、快门和写盘回执 |
| `gosclock.h` | Symbian单调时钟（用户tick/HAL、原子缓存） | 时间/性能测量；不要读错时钟导致跳变 |
| `camsys.h`、`camsys_symbian.cpp`、`hostpath.h` | 平台适配和路径 | 构建移植与测试 |
| `pcam.pro` | qmake工程：目标/UID/能力/优化/库 | 构建/权限 |
| `moc_camengine.cpp`、`moc_pcamwindow.cpp`、`moc_senslevel.cpp` | Qt元对象生成源码 | 对应头文件signal/slot变化需重新生成并同步 |
| 构建树下 `src/app/builtin_luts/` | 内置版 36 份 cube 原料 | 工作源码 app 下没有这些表 |
| `icons/`、`pcam.qrc`、构建树 `assets/` | 位图、资源别名、SVG | 预览图别名和实际文件名不同 |
| `upright.h`、`upright.inc` | 姿态、布局与映射 | 同时检查绘制和输入 |

> 两机都用 Qt Widgets、QRC 和独立安装的字体。`qrc_pcam.cpp` 为资源生成物。官方 QML 资料用于理解交互，不代表 Pcam 依赖该 QML 页面。

## B.3 手机端路径（运行时）

| 路径 | 内容 | 备注 |
|---|---|---|
| `E:\Pcam\pcam.ini` | `screenOrientation`、`viewHistogram`、`grainEnabled`、`logEnabled`、`saveLoc` 等 | 改前备份。前三项缺省为 0、0、1 |
| `E:\Pcam\diag\pcam.log` | 当前运行日志（追加） | 每次启动 `Pcam ... starting` 分段；最新bug先看这里 |
| `E:\Pcam\diag\pcam.log.old` | 上一段滚动日志 | 导出时一并带 |
| `E:\Pcam\diag\pcam_diag_YYYYMMDD_HHMMSS.log` | 导出诊断（当前+旧+状态快照） | **可能是旧副本**；先核时间/内容是否最新；最新动态仍在pcam.log |
| `E:\Pcam\luts\` | `.cube`用户/内置LUT目录（含`默认lut`） | 内置包会装36个到默认lut；无内置包不装；可自建子目录 |
| `E:\Pcam\lutcache\` | 二进制缓存 | 有清扫逻辑，不能由缓存恢复所有源表 |
| `E:\Pcam\thumbcache\` | 网格缩略 JPEG | 冷缓存和已命中分组测量 |
| `E:\Pcam\previewcache\` | 可复用的单图预览 | 旧缓存可能存在。不能凭目录存在推断当前图使用了磁盘预览，按 `GAL paint` 与缓存读回记录核实 |
| `E:\Pcam\railcache\` | 主页面右栏方形图 | 与网格、单图各用自己的键。三个缓存目录均不得保存用户原片 |
| `E:\Pcam\icon_backup\` | 图标备份/说明 | 安装包附带模板；不参与相机运行 |
| `E:\Pcam\fonts\` | 双机安装的三份 TTF | 核对 PKG 清单和程序装载结果 |
| `F:\DCIM\Pcam\` | 存储卡路径示例，实际盘符查 `m_sdDrive`。包含原片/成片/nr0 | 有卡优先（自动/固定卡模式） |
| `E:\DCIM\Pcam\` | 手机内存上的照片 | 无卡或卡满回退；固定卡时不可回退 |
| `E:\Pcam\diag` 其他 | `pcam.log.old`、之前的导出文件 | 日志解析不要误当照片 |

### 照片目录文件名

| 名称模式 | 类型 | 说明 |
|---|---|---|
| `DCM_0000.jpg` 至 `DCM_9999.jpg` | 原片 | 核对盘符和避重名选择。不能因编号相同就认定是同一次拍摄 |
| `DCM_xxxx_LUT.jpg` 或带避让序号的路径 | 成片 | 以任务实际输出路径为准，另存入口也须保护来源 |
| `DCM_xxxx_LUT.jpg.tmp<jobId>` | 成片临时 | 仅在写；失败/中止只清自己；启动清扫旧残留 |
| `DCM_xxxx_LUT.jpg.nr0` | 质感零档成片 | 已套色，辅助归零恢复。不要把它当唯一原片或手动批删 |
| `DCM_xxxx_LUT.jpg.nr0.tmp<jobId>` | 0档临时 | 写0档时用；同gate提交 |
| `*.old` / `*.nr0.old` | 旧替换备份 | `devCleanupFiles/devSweepStaleAux`会识别清理，别手删正在使用/用户文件 |

## B.4 源码符号→文件速查（按问题）

下列文件名按 808 工作树定位。N8 的对应窗口实现主要在该机 `pcamwindow.cpp`，两机均有 `gridinput_p.inc`、`devgesture_p.inc`。

| 你要找的问题 | 先看文件 | 先搜符号 |
|---|---|---|
| 环境/前后台入口 | main.cpp | `DcApp`、`setForeground`、`symbianEventFilter` |
| 相机线程/命令队列 | pcamwindow.cpp、window_appearance.inc、camengine.cpp/.h | `camSend`、`CamCmdOp`、`camCmd`、`m_camThread`、`moveToThread` |
| 相机打开/失败 | camengine.cpp | `open`、`onPowered`、`setState`、`fail`、`teardown`、`startVf` |
| 能力/尺寸快照 | window_camera.inc、pcamwindow.h | `onReadyInfo`、`readyInfo`、`m_sizesSnap`、`m_capSizeSnap`、`resFor` |
| 快门/拍照 | window_shoot.inc、window_capture.inc、cameraops_p.h | `shutter`、`shootNow`、`captureOne`、`onCaptured`、`m_captureCmdPending` |
| 写盘与超时 | camengine.cpp | `ImageBufferReady`、`onCaptureWritten`、`afterCapture`、`onCaptureTimeout`、`onWriteTimeout`、`m_captureSerial`、`CapWriter` |
| AF/对焦 | window_focus.inc、window_texture.inc、window_zoom.inc、camengine.cpp | `startAf`、`onAfDone`、`afRetargetStart`、`afRelock`、`cancelAfForZoomChange`、`attempt` |
| 变焦 | window_zoom.inc、cameraops_p.h | `onZoomSend`、`onZoomApplied`、`m_zoomTransfer`、`PcamZoomTransfer` |
| 参数设置 | window_camera.inc、camengine.cpp | `applyPhotoSettings`、`applyAll`、`setIso/Ev/Wb/Flash/Zoom/...` |
| 页面/输入 | window_navigation.inc、window_wheel.inc、window_pointer.inc、window_events.inc、window_hardware_keys.inc | `openSurface`、`openOpt`、`mousePressEvent/mouseMoveEvent/mouseReleaseEvent`、`event(QEvent*)`、`hwKey`、`m_pressId` |
| 尺寸页空白 | window_camera.inc、window_wheel.inc | `m_openSizeAfterReady`、`OPTOPEN(6)`、`onCamState`、`openEngineDeferred`、`m_openPending` |
| 绘制 | window_frame.inc、window_overlays.inc、window_*_view.inc、window_wheel.inc | `paintEvent`、`drawVf`、`drawOverlays`、`drawLuts`、`drawDev`、`drawGallery`、`drawOpt`、`drawSettings` |
| 冲洗/成片 | window_lut_library.inc、developworker_p.h、window_develop_controls.inc、window_develop_result.inc、devcleanup_p.inc、devcommit_p.inc | `applyLutTo`、`LutWorker`、`submitDevFinal`、`confirmDev`、`lutDone`、`devCleanupFiles`、`lutGateCommit` |
| LUT | lut.cpp/.h、window_lut_library.inc | `Lut::load`、`applyInto`、`applyAbortable`、`lutCacheLoad/Save`、`setLut`、`scanLuts`、`m_lutPreview` |
| 降噪 | noisered.cpp/.h | `nrApplyCore`、`PairedBoxWindow`、`buildVarianceTable`、`r/eps/rc`、`refWidth`、`g_jobAbort` |
| 素材库 | window_gallery_session.inc、window_gallery_queue.inc、window_gallery_view.inc、gallerydecode_p.h、galleryphoto_p.h、window_decode.inc | `scanGallery`、`onGalTick`、`drawGallery`、`GalDec`、`PcamPhoto`、`PcamPhoto::finalTarget` |
| 拍后两张卡 | developworker_p.h、window_decode.inc、window_gallery_session.inc | `prepareShotCard`、`cacheKeptShots`、`onRailDecDone` |
| 反横屏文字 | window_appearance.inc、window_preferences_view.inc | `transformedText`、`uiInk` |
| 删除后旧图 | galleryphoto_p.h、window_gallery_session.inc、window_rail.inc | `deleteNeedsFrame`、`deleteGalleryCurrent`、`clearRailImage` |
| 图像方向/EXIF | jpegmeta.cpp、senslevel.cpp | `jpegExifOrientation`、`jpegSetExifOrientation`、`jpegOrientImage`、`orientation` |
| 声音 | tone.cpp/.h、pcamwindow.cpp | `Tone::prepare/ready/play/reset`、`m_sound/m_afSound` |
| 日志/诊断 | glog.cpp/.h、window_diagnostics.inc、wd.cpp | `GLOG`、`glogInit`、`exportDiagLog`、`wdMsSinceQtTick` |
| 构建 | pcam.pro、build脚本 | `TARGET/UID3/CAPABILITY`、`PCAM_NO_BUILTIN_LUT`、`makesis/signsis` |

## B.5　安装色表与同名冲突

内置 LUT 会写入默认目录。若以前手工放过同名色表，应先复制到安全位置并比较内容。遇到安装冲突，先核对已安装的色表组件、目标目录与安装器原文。不要删除整个色表目录，也不要在没有备份时卸载应用。

## B.6 数据备份速查（改前/救砖）

| 备份项 | 内容 | 恢复注意 |
|---|---|---|
| 同机型以前的安装包 | 对应轮次目录或 `rollback（回滚备份）` | 核对包型、字节与 SHA-256，避免混用 808 和 N8 的包 |
| 设置 | `E:\Pcam\pcam.ini` | 退出应用后再复制。核对键名和值域，重开确认设置生效 |
| 照片 | `E:\DCIM\Pcam`、`F:\DCIM\Pcam` | 备份原片+`_LUT`成片；`.nr0/tmp`是派生可不要但影响恢复 |
| LUT | `E:\Pcam\luts` | 源cube必须；`lutcache`可删重建 |
| 诊断 | `E:\Pcam\diag\pcam.log*`、导出diag | 复现后立刻备份；崩溃可能丢最后未flush日志 |
| 字体备份 | `E:\Pcam\icon_backup`/字体 | 改主题/重装时保留 |

---

[返回总目录](README.md) · [第03章 构建](03_构建、签名、安装与四包.md) · [第15章 发布](15_维护流程、测试与发布.md) · [附表D 故障索引](附表D_故障索引.md)
