# 附表 B 目录、文件与数据位置速查

> 本表不使用历史产品版号；文件名/旧文档标题里可能带旧编号，引用时以当前实际文件名/源码为准。

## B.1 交付根目录（当前重命名后）

| 目录 | 中文含义 | 放什么 | 能否改 |
|---|---|---|---|
| `Pcam全链路拆解维护教程（教材）` | 本教材 | 导学、章节、附表、审校记录、hash | 只维护教材 |
| `docs（开发文档）` | 历史/现行开发文档 | 编号01起的开发/审查/使用文档；808构建脚本副本 | 查；新文档写这里，不改旧事实 |
| `src（808工作源码）` | 808源码快照 | `app/`源码、资源、内置LUT；`assets/` | 改源码应改工作树并同步；不是直接构建目录 |
| `N8_port（N8移植版）` | N8移植输出与源码 | `src/app` N8源码/moc；`build_all.py`；N8两包 | N8改动后同步工作树/moc |
| `reverse_af（对焦逆向资料）` | 官方相机逆向材料 | notes/ref_src/tools/originals/decompressed；Cxe关键结论 | 只读证据 |
| `rollback（回滚备份）` | 回滚包/旧备份 | 旧正常版包等 | 只读保命 |
| `beta（测试候选版）` | 候选实验版本 | beta候选/状态缓存实验 | 不冒充正常版 |
| `scripts（构建脚本）` | 脚本副本 | `build_all.py` | 仅参考/按需同步 |
| `sysdump_from_phone（手机系统文件转储）` | 手机系统导出证据 | `808系统文件夹内容提取/` 等；上千系统目录 | 只读；**不要批量改内部目录名** |
| `原始文档存档（历史资料）` | 最早原文存档 | 历史原始说明等 | 只读 |

根目录文件：
- 四个正常版SIS（两个808包在根，两个N8包在`N8_port（N8移植版）`子目录）；
- `Pcam_SysDump.sis`（独立系统导出工具，不是相机正常包；详见docs41–46）；
- `phone_diag*`、`reverse_af_backup.zip`等辅助文件；
- `README.md`（最新状态/哈希/索引，版本号写法以根README现状为准；教材不复述版号）。

## B.2 808源码目录 `src（808工作源码）/app` 文件职责

| 文件/目录 | 作用 | 是否手改热点 |
|---|---|---|
| `main.cpp` | 入口、Symbian焦点事件→setForeground、日志、窗口显示 | 改启动/前后台入口要小心 |
| `pcamwindow.h/.cpp` | UI、事件、绘制、页面、拍照、AF调度、冲洗、素材库、LUT扫描、设置、内部`LutWorker/GalDec`等 | 最大热点；改前读第09/10/14章 |
| `camengine.h/.cpp` | 相机状态机/原生接口/打开/参数/AF/拍照/写盘/超时/ROI/ND | 相机线程唯一；改前读04–08章 |
| `lut.h/.cpp` | `.cube`解析/定点表/四面体插值/缓存 | 改前读11章 |
| `noisered.h/.cpp` | 质感/降噪：负档guided、正档USM+颗粒、内存安全 | 改前读12章 |
| `jpegmeta.h/.cpp` | JPEG EXIF Orientation读写/最小EXIF/像素旋转 | 方向/文件格式问题 |
| `tone.h/.cpp` | MdaAudio提示音/快门声/对焦声/音量/reset | 声音问题 |
| `senslevel.h/.cpp` | 加速度计方向 | 竖拍EXIF/旋转问题 |
| `glog.h/.cpp` | 日志初始化/滚动/线程安全 | 日志诊断基础设施 |
| `wd.h/.cpp` | 看门狗/事件间隔/面包屑 | 卡顿/卡死证据 |
| `gosclock.h` | Symbian单调时钟（用户tick/HAL、原子缓存） | 时间/性能测量；不要读错时钟导致跳变 |
| `camsys.h/.cpp`、`hostpath.h` | Symbian/主机适配、路径 | 构建移植/测试 |
| `pcam.pro` | qmake工程：目标/UID/能力/优化/库 | 构建/权限 |
| `moc_camengine.cpp`、`moc_pcamwindow.cpp`、`moc_senslevel.cpp` | Qt元对象生成源码 | 对应头文件signal/slot变化需重新生成并同步 |
| `builtin_luts/` | 36内置.cube | 内置包才打包；脚本校验数量 |
| `icons/`、`assets/` | 位图/图标/SVG、图标备份等 | 资源/主题/构建 |

> N8源码树有额外QML/字体/QRC（如`qrc_pcam.cpp`）与N8专用`#ifdef`差异；两树分别读。

## B.3 手机端路径（运行时）

| 路径 | 内容 | 备注 |
|---|---|---|
| `E:\Pcam\pcam.ini` | 设置：声音/音效/定时/闪光/ISO/EV/WB/对焦/LUT/saveLoc/构图/等 | 改ini前备份；缺失用默认；安装模板FN不覆盖 |
| `E:\Pcam\diag\pcam.log` | 当前运行日志（追加） | 每次启动 `Pcam ... starting` 分段；最新bug先看这里 |
| `E:\Pcam\diag\pcam.log.old` | 上一段滚动日志 | 导出时一并带 |
| `E:\Pcam\diag\pcam_diag_YYYYMMDD_HHMMSS.log` | 导出诊断（当前+旧+状态快照） | **可能是旧副本**；先核时间/内容是否最新；最新动态仍在pcam.log |
| `E:\Pcam\luts\` | `.cube`用户/内置LUT目录（含`默认lut`） | 内置包会装36个到默认lut；无内置包不装；可自建子目录 |
| `E:\Pcam\lutcache\` | LUT二进制缓存 `<hash>.bin` | 派生，可清重建；只增；弱键风险 |
| `E:\Pcam\icon_backup\` | 图标备份/说明 | 安装包附带模板；不参与相机运行 |
| `E:\Pcam\fonts\`（N8） | N8字体（小米兰亭/Vision/Vision-Bold） | N8构建字体；808不用同套 |
| `F:\DCIM\Pcam\` | 储存卡上的原片/成片/nr0 | 有卡优先（自动/固定卡模式） |
| `E:\DCIM\Pcam\` | 手机内存上的照片 | 无卡或卡满回退；固定卡时不可回退 |
| `E:\Pcam\diag` 其他 | `pcam.log.old`、历史导出 | 日志解析不要误当照片 |

### 照片目录文件名

| 名称模式 | 类型 | 说明 |
|---|---|---|
| `DCM_0000.jpg`…`DCM_9999.jpg` | 原片 | 4位编号；双盘查重；不覆盖旧照；派生查重历史遗漏 |
| `DCM_xxxx_LUT.jpg` | 成片（全尺寸） | 套LUT/NR后的最终输出；由临时文件+gate提交 |
| `DCM_xxxx_LUT.jpg.tmp<jobId>` | 成片临时 | 仅在写；失败/中止只清自己；启动清扫旧残留 |
| `DCM_xxxx_LUT.jpg.nr0` | 0档备份 | 降噪=0结果/恢复基准；不是垃圾；离开冲洗页/新拍清理当前；启动严格清扫 |
| `DCM_xxxx_LUT.jpg.nr0.tmp<jobId>` | 0档临时 | 写0档时用；同gate提交 |
| `*.old` / `*.nr0.old` | 旧替换备份 | `devCleanupFiles/devSweep`会识别清理，别手删正在使用/用户文件 |

## B.4 源码符号→文件速查（按问题）

| 你要找的问题 | 先看文件 | 先搜符号 |
|---|---|---|
| 环境/前后台入口 | main.cpp | `DcApp`、`setForeground`、`symbianEventFilter` |
| 相机线程/命令队列 | pcamwindow.cpp、camengine.cpp/.h | `camSend`、`CamCmdOp`、`camCmd`、`m_camThread`、`moveToThread` |
| 相机打开/失败 | camengine.cpp | `open`、`onPowered`、`setState`、`fail`、`teardown`、`startVf` |
| 能力/尺寸快照 | pcamwindow.cpp/.h | `onReadyInfo`、`readyInfo`、`m_sizesSnap`、`m_capSizeSnap`、`resFor` |
| 快门/拍照 | pcamwindow.cpp | `shutter`、`shootNow`、`captureOne`、`onCaptured`、`m_captureCmdPending` |
| 写盘/超时 | camengine.cpp | `ImageBufferReady`、`onCaptureWritten`、`afterCapture`、`onCaptureTimeout`、`alreadyCancelled`、`captureSerial`、`CapWriter` |
| AF/对焦 | pcamwindow.cpp、camengine.cpp | `startAf`、`onAfDone`、`afRetargetStart`、`afRelock`、`cancelAfForZoomChange`、`afNormalStart`、`attempt` |
| 变焦 | pcamwindow.cpp | `m_zoomT`、`onZoomSend`、`onZoomApplied`、`m_zoomInFlight`、`m_zoomSentZoom` |
| 参数设置 | pcamwindow.cpp、camengine.cpp | `applyPhotoSettings`、`applyAll`、`setIso/Ev/Wb/Flash/Zoom/...` |
| 页面/输入 | pcamwindow.cpp | `openSurface`、`openOpt`、`mousePressEvent/Move/ReleaseEvent`、`event(QEvent*)`、`hwKey`、`m_pressId` |
| 尺寸页空白 | pcamwindow.cpp | `m_openSizeAfterReady`、`OPTOPEN(6)`、`onCamState`、`openEngineDeferred`、`m_openPending` |
| 绘制 | pcamwindow.cpp | `paintEvent`、`drawVf`、`drawOverlays`、`drawLuts`、`drawDev`、`drawGallery`、`drawOpt`、`drawSettings` |
| 冲洗/成片 | pcamwindow.cpp | `applyLutTo`、`LutWorker`、`submitDevFinal`、`confirmDev`、`lutDone`、`devCleanupFiles`、`lutGateCommit` |
| LUT | lut.cpp/.h、pcamwindow.cpp | `Lut::load`、`applyInto`、`applyAbortable`、`lutCacheLoad/Save`、`setLut`、`scanLuts`、`m_lutPreview` |
| 降噪 | noisered.cpp/.h | `nrApplyCore`、`guarded/BoxWindow`、`atab`、`r/eps/rc`、`refWidth`、`g_jobAbort` |
| 素材库 | pcamwindow.cpp | `scanGallery`、`onGalTick`、`drawGallery`、`GalDec`、`galleryHiTargetFor`、`m_galZoomIdx/m_galHiRefinePending` |
| 图像方向/EXIF | jpegmeta.cpp、senslevel.cpp | `jpegExifOrientation`、`jpegSetExifOrientation`、`jpegOrientImage`、`orientation` |
| 声音 | tone.cpp/.h、pcamwindow.cpp | `Tone::prepare/ready/play/reset`、`m_sound/m_afSound` |
| 日志/诊断 | glog.cpp/.h、pcamwindow.cpp、wd.cpp | `GLOG`、`glogInit`、`exportDiagLog`、`wdMsSinceQtTick` |
| 构建 | pcam.pro、build脚本 | `TARGET/UID3/CAPABILITY`、`PCAM_NO_BUILTIN_LUT`、`makesis/signsis` |

## B.5 旧外置LUT安装器警告

- `Pcam_LUTs` 独立安装器已停发：与内置主程序共用 `E:/Pcam/luts/默认lut/*.cube`，UID不同；卸载主程序后重装可能报“更新失败”。详见docs26（历史文档）。不要装/分发；要LUT直接装内置版。中招：在程序管理卸载 “P cam LUTs” 后再装主程序。

## B.6 数据备份速查（改前/救砖）

| 备份项 | 内容 | 恢复注意 |
|---|---|---|
| 四包旧正常版 | 根目录旧包/`rollback（回滚备份）` | 核对文件大小/SHA后安装，别混808/N8 |
| 设置 | `E:\Pcam\pcam.ini` | 恢复前退出应用/对应版本兼容；不要删后说“设置丢了” |
| 照片 | `E:\DCIM\Pcam`、`F:\DCIM\Pcam` | 备份原片+`_LUT`成片；`.nr0/tmp`是派生可不要但影响恢复 |
| LUT | `E:\Pcam\luts` | 源cube必须；`lutcache`可删重建 |
| 诊断 | `E:\Pcam\diag\pcam.log*`、导出diag | 复现后立刻备份；崩溃可能丢最后未flush日志 |
| 字体备份 | `E:\Pcam\icon_backup`/字体 | 改主题/重装时保留 |

---

[返回总目录](README.md) · [第03章 构建](03_构建、签名、安装与四包.md) · [第15章 发布](15_维护流程、测试与发布.md) · [附表D 故障索引](附表D_故障索引.md)
