# 附表 A 术语表

读到陌生缩写时，用搜索框输入符号原名。先看它属于相机、图像、窗口还是文件层，再跳回具体章节。

## A.1 平台与系统

| 术语/缩写 | 英文/全称 | 通俗解释 | 在 Pcam 里管什么/常见误会 |
|---|---|---|---|
| Symbian / Belle | 诺基亚塞班系统 / Belle 界面 | 目标手机操作系统与界面代际 | Pcam 是它的原生应用；不是 Android/Linux；系统路径/权限/active object 都受它约束 |
| 808 / N8 | Nokia 808 PureView / Nokia N8 | 两个目标机型 | 相机能力不同：808有`CCameraROI`、物理ND；N8无ROI/可能无ND，AF兜底不同；不可互刷包 |
| `F:` / `E:` | 储存卡默认盘符和手机盘 | 自动存储优先卡，空间或可写性不足时可回退手机盘 | 设置和日志在 `E:\Pcam`，固定卡模式不能按自动模式处理 |
| 容量存储模式 | USB Mass Storage | USB连接电脑后手机存储被电脑占用 | 拍照检测`storageBlocked()`，不能写盘时提示占用而不是拍失败 |
| UID / UID3 | Symbian 应用/组件身份 | 安装/权限/组件识别用；Pcam TARGET.UID3=`0xE0DC0A03` | 不是显示名；Pcam_LUTs曾因不同UID共用数据目录导致更新失败，已停发 |
| 能力（Capability） | 系统权限 | 从工程的 `TARGET.CAPABILITY` 查声明，再对照程序头及签名。程序声明某权限并不保证设备允许安装。 |
| SIS / PKG | Symbian Installation File / package description | 安装包及 makesis 打包描述；签名后安装 | `app_zh.pkg` 是 UTF-16LE+BOM；签名私钥不能泄露；内置/无内置是两套打包内容 |
| qmake / make | Qt 工程生成/构建工具 | 由 `.pro` 生成 Makefile，再交叉编译出可执行文件 | `.pro` 里 UID/优化/库；环境变量/路径错会构建失败 |
| GCCE / toolchain | Symbian GNU-C++ 交叉工具链 | 生成 ARM 目标码 | 不是 Windows 本机 VC；必须有 SDK/Qt/工具链路径；`-march=armv6 -O2`等 |
| ECam / CCamera | Symbian Camera API/Service | 原生相机客户端与相机服务 | Pcam 的 `CamEngine` 调用；必须相机线程；`CCamera::New2L`、Reserve、PowerOn、Prepare、StartViewFinder等 |
| Active Object / AO | Symbian 异步活动对象 | Symbian 事件循环机制，用于异步原生回调 | 原生相机对象/回调、watchdog等在此体系；Qt event loop 与 Symbian事件/线程交互需正确迁移 |
| Cxe / ICamEngine | 参考的官方相机引擎接口/反汇编编号 | 不是 Pcam 直接链接源码；用于对照官方 still 对焦流程 | 官方关键：1×1 ROI、ReferenceSize=显示矩形、Single一次、结果后约100ms抓拍；N8不能照搬 |
| 字模与字体 | rsc、mif、ttf | 界面文字和图标 | 两机在 `E:\Pcam\fonts` 安装三份 TTF，字重和实际字体匹配要分开查。 |

## A.2 Qt / 线程 / 事件

| 术语 | 解释 | 用途/注意 |
|---|---|---|
| QWidget / QPainter | Qt窗口部件/绘图器 | PCamWindow全屏，自绘640×360界面；paintEvent分支 |
| QThread | Qt 线程 | 相机线程、LutWorker、GalDec、CapWriter、SettingsWriter 等，异步音频不等于单独的 Qt 工作线程。 |
| camera-owner | 相机引擎归相机线程所有 | UI只发命令/收信号；不要在UI直接调原生；moveToThread/finished deleteLater |
| moveToThread | 把QObject事件归属迁到线程 | 在合适线程创建/使用QTimer/QObject；迁移前UI线程创建的timer等要遵守Qt规则 |
| queued invoke / QueuedConnection | 跨线程异步调用/信号连接 | `camSend`用`QMetaObject::invokeMethod(cam,"camCmd",Qt::QueuedConnection,...)`；参数复制 |
| value signal | 可复制的信号参数 | 808 的 Qt 连接使用 `frameReady(QImage)`、`captured(QString,int,int,int,QByteArray)`。跨线程排队会为接收方保留参数，原型可以使用常量引用。N8 的拍摄回执少最后一项。 |
| QImage implicit sharing | 隐式共享（copy-on-write） | 跨线程复制QImage安全，但不要引用worker成员；生产者写回仍被共享的缓冲区会detach深拷贝（取景帧用三槽ring避免）；`Lut::applyInto`同图自别名也要detach |
| QAtomicInt | Qt原子整数 | `g_jobAbort`、`m_stop`(GalDec)、`m_frameNotifyPending`等；不要用普通int跨线程 |
| QTimer / singleShot | Qt定时器/一次性延时 | 大量延迟动作来源；重排用成员timer；回调必须校验状态/代次/页面/前台 |
| QEventLoop / processEvents | 事件循环与主动处理事件 | 旧实现的嵌套等待可能导致重入。808 拍摄后取景启动失败时检查 `resumeTimer` 的 300 ms 异步重试。 |
| signal/slot | Qt信号槽 | stateChanged/afDone/captured/lutStage等；跨线程自动queued；槽要快、不能做重IO |
| QMutex / QMutexLocker | Qt互斥锁 | LutWorker队列/commit gate/glog等；不要在UI持锁等待相机线程；锁内不做耗时I/O |
| QThread::wait | 等待线程结束 | 外层退出与内部等待要分开查。CamEngine 析构内部可等待 writer，强行终止有锁与资源风险。 |
| 重入 | 操作未收尾又被进入 | 系统回调、同步信号或嵌套循环均可能引发。检查状态变化、代次和重复完成。 |
| 竞态（race） | 两个事件先后不确定导致结果不确定 | 用pending/代次/状态机/串行化解决；不要靠“加延时更稳” |
| 无响应 | 触点停止、状态未释放、执行阻塞要分开 | 同时查最后输入、GUI 心跳、绘制和工作线程。后台解码耗时不能直接替代停顿时长。 |
| WD | 全局看门狗接口 | 两机的 WD 和 WDHOT 都是空实现。请用实际取景、写盘和窗口回调定位。 |
| generation / serial / attempt / jobId | 代次 | 拍摄序号、AF 尝试号和成片任务号分别用于认领结果。不能互换。 |
| 单飞（in-flight） | 同一时间只允许一个在途 | 变焦在途状态在 808 看 `m_zoomTransfer.pending()`，N8 看 `m_zoomInFlight`。808 将当前整图与网格、入口分开调度。 |
| pending / gate | 在途闸门 | bool标志阻止重复发起；`m_openPending、m_captureCmdPending、m_openSizeAfterReady`等 |

## A.3 相机功能缩写

| 术语/缩写 | 全称/中文 | 在 Pcam 的用途/注意 |
|---|---|---|
| VF / Viewfinder | 取景器 | 位图VF（`StartViewFinderBitmapsL`）；帧写三槽`m_frameRing`的独立写槽，单飞成功时`m_frame`浅引用该槽经`frameReady(QImage)`回UI并轮换；direct分支禁用；`m_vfPaused`暂停意图跨teardown保留 |
| ROI | Region of Interest | AF对焦区域；808用1×1点ROI，超焦/无穷远不设点；N8无ROI接口 |
| AF | Auto Focus | 自动对焦；入口触摸/半按/快门/预对焦；状态m_af 0/1/2/3；attempt代次 |
| AF-S / Single | 单次自动对焦 | 808 对点区域的首次尝试失败时可按条件扩框再发 Single。一次用户动作可能包括两次尝试。 |
| CAF / Continuous | 连续自动对焦 | 早期尝试过的对焦方式。当前 808 请从 `startAf` 跟踪本次请求及回执，不能按旧接口名推断持续追焦。 |
| AF-S 半按 | 相机键第一段 | Pcam `EStdKeyApplication1E`；按住半按、松开按条件保持/取消/补确认；与0xe2轻触拍照不同 |
| 辅助对焦灯 | AF Assistant Light | `setAfLight` 0 off/2 auto等；`m_afLight`设置开关、`m_afLightTmp`临时亮；每次AF都可能亮，夜景可能常亮 |
| 焦段 / Focus Range | 对焦范围 | 自动0/特写/超焦/无穷远等；值如0x20/0x40为特殊位；超焦/无穷远不点ROI；改变后需恢复用户设置 |
| AE / AWB / EV | 自动曝光/自动白平衡/曝光补偿 | EV通常×100整数，档位由相机支持位；预览增益近似；参数由ISP进原片 |
| ISO | 感光度 | 0=自动，其他由相机报告；UI ISO页倒序 |
| WB | White Balance | 自动/日光/阴天/白炽灯/荧光灯等；支持位m_wbModesSnap |
| ND | Neutral Density Filter 中性密度滤镜 | 808物理ND；UI自动/关/开（0x01/0x02/0x20）；自定义接口；N8能力门控 |
| Flash | 闪光灯 | 不再按有无闪光固定等待 300 或 1100 ms 才进冲图。先生成占位，再调用 `enterDevNow` 检查入页条件。 |
| JPEG Quality | JPEG画质 | 标准/高等/超精细（80/90/100）；直接设置相机直出质量；成片编码/质量另参 |
| EXIF | 照片中的元数据 | 用 `jpegmeta` 读取方向。常见方向值为 1、3、6、8。结合像素是否已转动，避免重复旋转。 |
| Orientation | 方向 | EXIF 1、3、6、8 分别表示常规、180°、顺时针 90°、顺时针 270°。占位、像素方向和 UI 布局分别核对。 |
| ORIENT | 方向枚举 | 在界面线程取得方向信息。检查绘制与触点的变换是否配对。 |
| AE lock / 曝光锁定 | 自动曝光锁 | 实验API `setAeLock`；不是当前主要功能；不要误当AF锁 |
| MF / Manual Focus | 手动对焦扫描 | N8 超焦补救成功、未在等拍并支持相应模式等条件下的后续路径。不能概括为所有焦段失败后的兜底。 |
| Touch AF | 触摸对焦 | 点取景→startAf；点按不等于按钮；红/绿/米白/琥珀框语义见07/09章 |
| Focus distance | 对焦距离 | `focusDistance()`读回，UI快照m_focusDistSnap；仅诊断/辅助，不是用户精确测距 |

## A.4 图像/算法/文件

| 术语 | 解释 | 用途/注意 |
|---|---|---|
| LUT | 颜色查找表 | 两机单个 cube 源限制 8 MiB，边长 2 至 65。全尺寸处理另有像素上限，808 为 1200 万，N8 为 900 万。 |
| `.cube` | 3D LUT文本格式 | `LUT_3D_SIZE`、`TITLE`、`DOMAIN_MIN/MAX`/`LUT_3D_INPUT_RANGE`、N³行RGB；Pcam非全规范解析器 |
| 3D LUT / 1D LUT | 三维/一维查找表 | Pcam采用3D；未实现1D/组合/lut1D等 |
| Domain | 输入范围 | dmin/dmax每轴；轴表按`(i/255-dmin)/(dmax-dmin)`缩放；默认0..1 |
| Tetrahedral interpolation | 四面体插值 | 立方体分6个四面体，选4顶点线性插值；比三线性省；整数定点实现防软浮点慢 |
| Fixed-point | 定点运算 | LUT 按四个权重累加，权重和 32640。最终通道只舍入一次。 |
| `PCLUT121` | 当前 LUT 二进制缓存魔数 | 两机 `lut.cpp` 的 `kLutCacheMagic`。文件头还须符合长度、源身份和表规格。 |
| LutCache | LUT 二进制缓存 | 808 在 `E:\Pcam\lutcache` 按路径摘要命名。缓存头还核来源路径和样本。大小不超过 3072 字节的表读全文，更大的表取首、中、尾各 1024 字节。勿套用照片的采样规则。 |
| guided filter | 导向滤波 | 保边降噪；负档质感用；整数版atab查表/BoxWindow流式；eps/r随档位 |
| BoxWindow | 盒式窗口滑动和 | 计算窗口均值/方差；r大时和溢出u16→quint32；流式降内存 |
| USM / Unsharp Mask | 反锐化蒙版锐化 | 正档质感增强：亮度3×3 USM+胶片颗粒；不是降噪 |
| 胶片颗粒 | Film grain | 正档的可选颗粒。`grainEnabled` 缺省 1，关掉仍有锐化。 |
| NR / Noise Reduction | 降噪 | 负档减噪、正档增强。808 即时预览走 `nrApplyPreviewCancelable`，N8 仍用 `nrApplyNoAbort`。 |
| `refWidth` | 参考宽度 | 正数指预览，用按显示方向计算的原图宽。零指全图。正档预览增益按成片基础值折算，不再重复按宽度削弱。 |
| RGB32 / ARGB32 | Qt图像格式 | 每像素4字节；LUT/NR处理前统一格式；非此格式先convert |
| YCbCr / Y Cb Cr | 亮度/色度分量 | NR分亮度和彩噪处理；CbCr偏移128；不同半径 |
| DCT / scaled decode | JPEG 解码 | 目标适配框限制显示层需要的像素，源文件仍保留原尺寸。 |
| fit | 适屏框 | 取照片方向、长宽比和内容区域，计算完整画面在当前屏幕上的大小。 |
| 高清显示目标 | 当前照片需要解到的尺寸 | 808 为选中照片请求最终目标。N8 单独限制显示内存。不要从窗口像素反推文件尺寸。 |
| `PcamPhoto` / `GAL paint` | 808 当前图片与绘制事件 | 看实际图层、尺寸和第一次 `layer=final`。每次选图单列，缩放引起的重绘不重复计入。 |
| thumbnail / card | 缩略图或网格卡 | 64×64 是入口。网格卡可以是 500×375 等大小。`draft` 仅作过渡，已核验的完整卡还要在当前页画出才能参与删除。 |
| base / render | 当前帧与新成片暂显 | 当前解码结果可在身份有效时复用。`render` 是处理结果的显示层。不要据此判断磁盘 JPEG 已重读。 |
| full size / final | 源尺寸与本次最终目标 | 808 有效来源不超过 1200 万像素时按源尺寸。超出时按有界目标，见 `finalTarget`。N8 按本机实现。 |
| EXIF orientation | 存储方向 | 核对像素矩阵和方向标签。屏幕转动、文件转正和点按映射分别检查。 |
| `pressMs` / `loadingMs` | 两个计时起点 | 前者从按下计到本次画出，−1 表示缺少对应按下。后者记录加载字样到第一幅图之间的时间。 |
| `prepId` | 预处理任务标识 | 保存时查看是否沿用本次准备。重复使用同一照片路径并不能保证色表和参数相同。 |
| 启动标记 | 区分进程 | 先找到本次启动行和包摘要，避免把重启前的任务号当成新请求。 |
| BoxWindow / buffer / heap precheck | 缓冲/堆预检 | 大图NR前估算`need`与可用堆；不足日志NR skipped保持旧图 |
| atomically replace | 原子替换 | 同目录temp写完整→rename覆盖；不能跨卷；旧有效成片不能被失败/中止破坏 |
| `.nr0` | 零档成片备份 | 已经套 LUT 的零档结果，不等同于原始 JPEG。仅在匹配的会话和文件事务中处理。 |
| `.tmp<jobId>` | 冲洗临时文件 | 同dst目录、带jobId防互写；失败/中止只删自己的；gate提交才改名 |
| jobId / m_devJobId | 冲洗任务代次 | 每次submit递增；所有lutStage/lutDone/预览校验；迟到旧job丢弃 |
| `lutGateCommit` | 提交检查 | 取消或撤销后，旧临时文件不能凭名字覆盖有效成片。 |
| devCleanupFiles | 派生清理 | false=清nr0/temp保留原片/成片；true=连成片一起清（仅存原片等明确操作） |
| 原片 | Original | 相机产生的 JPEG。仅存成片、确认全部删除或明确的图库删除均可能移除它。 |
| 成片 | Graded result | `DCM_xxxx_LUT.jpg` 全尺寸套LUT/NR结果；由gate提交；不是预览小图 |
| Pcam_LUTs | 停发的独立LUT安装包 | 与内置主程序同目录不同UID，更新失败风险；不要安装/分发 |
| `DCM_xxxx.jpg` | 照片命名 | 四位号回绕，查两盘原片和 .jpg.old。成片另查正式目标及 .old、.nr0、.nr0.old。 |
| `lutApplies` | 适用判断 | 表需开启且有效，尺寸也要满足限制。808 至多 12,000,000 像素，N8 至多 9,000,000 像素。 |

## A.5 UI/事件/状态

| 术语 | 解释 | 用途/注意 |
|---|---|---|
| Surface | 页面枚举 | `m_surf` 决定输入和绘制。SOpt 在 808 保持取景，N8 暂停。 |
| SDev | 冲洗页 | 原片→成片/LUT/NR/保留选项；页面进入/离开必须初始化/清理dev状态 |
| SOpt | 选项页 | 普通六项滚轮/尺寸画质；`m_optKind`区分；尺寸页kind6特别容易受相机重开过渡影响 |
| 控件hit / 热区 | 点击命中矩形 | draw与hit必须一致；滚动后offset/可见性；隐藏行不可点；`m_setScroll==m_scroll0`防滚动回手 |
| `m_pressId` | 按下命中编号 | 结合当前页面解读。冲图质感横滑用 32，31 仍见于兼容判断。 |
| `m_drag` 与点击距离 | 一次手势如何分类 | 不同页面、机型和输入来源有不同阈值。先看第 08、09 章，再查相应的按下与松开分支。 |
| m_scroll0 | 按下时滚动位置 | 判断这一按是否滚过；滚动过→惯性/吸附，不当作点按；N8设置滚动门 |
| 触控/鼠标双发 | Symbian SDK触摸与合成鼠标 | m_touchScrolledList/m_touchTapHandled等防双处理；不能只改一条输入路径 |
| 边缘返回 | 从左边缘向内滑动 | 在冲图等待、删除读秒等状态下先检查操作是否被允许。离开页面后再确认保留项。 |
| `onKin` | 列表惯性与吸附 | 普通参数轮松手先应用，视觉吸附另行完成。尺寸列表有自己的滚动路径。 |
| 选项滚轮 | 逻辑步进与排版 | 逻辑步进为 50 px。`optWheelOffsetY` 从中心向外依次按 68、56、38 排列，58 是数字最大字号。 |
| `m_optBg` | 选项页背景 | 静止时可复用同帧结果。移动镜头后须核对新帧是否能进。N8 的选项页路径另查。 |
| 过渡态 | Opening/重开在途/旧快照 | 不应构造依赖能力或帧的新页面；尺寸页空白事故核心；延后到Ready再建 |
| Open pending / openEngineDeferred | 打开闸门 | m_openPending防重复开/快拍/AF；10ms deferred包装保持锁；Opening不再把pending置真 |
| `m_captureCmdPending` | 相机命令在途 | 从发出 CmdCapture 到状态或结果通知清除。仍在拍摄与否还要看相机状态。 |
| `m_afRetargetPending` | AF 重定向等待 | 取消后等旧事件排空，期间忽略不应处理的结果。 |
| `m_halfDown` / `m_afterShotHalf` | 实体半按状态 | 按住、拍后仍保持半按和松手是不同情况，要核对实际事件顺序。 |
| `m_openSizeAfterReady` | 尺寸页延后意图 | 重开期间记录，尺寸稳定后再显示。换页、转后台或最终失败时清除，允许自动重开的分支可保留。 |
| drawVf/drawOverlays/drawLuts/drawDev/drawGallery/drawOpt/drawSettings | 各页绘制 | paintEvent分发；局部/整屏更新按实现；图标/文字均为QPainter自绘 |
| 缓存和脏标志 | 两类不同对象 | `m_barDirty` 和 `m_railDirty` 指示需要重建。`m_lutRows` 和 `m_optRows` 是缓存本体。 |
| m_optBg/m_bar/m_rail | 页面缓存图 | SOpt背景/顶栏/右栏位图；尺寸/屏幕变化要失效 |
| RSP paint | 响应绘制日志 | 输入后耗时/surf；用于证明页面是否仍在/重绘延迟 |
| 空白页 | 尺寸页内容缺失 | 可能m_optSizes空、页面已关闭回主、或相机不够Ready；用日志区分 |

## A.6 构建/发布/证据

| 术语 | 解释 | 用途/注意 |
|---|---|---|
| 内置 LUT 包 / 无内置包 | 是否打包36个内置cube | 同程序；无内置不写默认lut；LUTs停发；安装前核对包名/机型/哈希 |
| SHA-256 | 文件内容摘要 | 核对完整下载文件。大图首尾取样只用于快速识别，不能替代全文件校验。 |
| `PCAM_NO_BUILTIN_LUT` | 构建环境变量 | `1` 用于无内置包。按本次交付机型分别核对两种包型。 |
| SHA-256 / 字节数 | 文件校验 | 核对手中安装包与根清单。内容相同不能证明某个功能已经通过真机验收。 |
| 包型 | 是否内置 LUT | 先选择机型，再按需选择是否预置色表。 |
| 真机反馈 | 真实设备上的观察 | 包含机型、方向、动作、实际画面与文件状态。 |
| 日志证据 | pcam.log/diag | 必要证据：时间、事件、状态；与用户操作对齐；旧导出可能不含最新会话 |
| 【源码已核】等证据标签 | 教材事实等级 | 见第00章；写报告必须区分确定/推断/待验证 |
| 复测单 | 重复排查的记录 | 一行记录同一操作，写明测试条件、预期、实际结果和证据。 |
| Git main / n8 | 远端分支 | 同步交付物/文档；中文目录名改变时需更新repo路径/过滤/旧808包名删除；网络失败如实记录 |

## A.7 常见误会（快问快答）

- **“关闭取景预览就不套 LUT 了吗？”** 取景和调整预览与成片判定分开。要看表的开启、有效性、尺寸及机型能力。需要停用 LUT 时选原生。
- **“缓存是LUT的一部分，删缓存会把LUT删了？”** 错；`E:\Pcam\lutcache`是派生二进制，可清；`.cube`源在`E:\Pcam\luts`。
- **“NR滑块改了原片就变了吧？”** 错；原片保持相机直出，NR/LUT生成成片文件；成片文件名`_LUT.jpg`。
- **“写入成片的地方只有一处，所以不用临时名/gate？”** 错；预览/定稿/重拖NR/取消都会并发；必须临时名+jobId+gate。
- **“Ready就代表可以随便建任何UI / 发任何命令了吧？”** 还不够：UI快照可能滞后、pending可能仍挡、尺寸自校正可能再重开；用状态门槛+deferred+意图标志。
- **“加个300ms延时应该就稳。”** 错；可能引入新竞态/更糟；先找代次/重入/闸门根因。
- **“编译通过、哈希变了就是修好了。”** 错；缺真机回归/相应日志；未验证只能写待验证。
- **“死代码可以一键清光。”** 错；808/N8差异/活路径要逐树确认；删前查N8 `#ifdef`、回调引用。
- **“末尾看到昨天的事件，说明今天没有写进去。”** 先核对快照首尾，再按 HISTORY、CURRENT 和启动行划分会话。老格式会把旧段放在后面。

---

[返回总目录](README.md) · [第00章 导读](00_导读与证据规则.md) · [第15章 维护与发布](15_维护流程、测试与发布.md)

## A.8 把容易混淆的词放在一起

|术语|通俗理解|在 Pcam 中怎么区分|
|---|---|---|
|姿态、玻璃坐标、EXIF|人看到的方向、手指落点、照片朝向|方向锁定只指定界面的布局。对焦看物理落点，照片方向看采集时的记录。|
|主指、次指、触点 ID|把同一根手指的动作串起来|不要靠数组下标认手指，抬手与另一指按下可能在同一批到达。|
|合成鼠标|Qt 把触摸转换成鼠标事件|同一段位移可能到两次，累计一次。旧坐标也不能覆盖真实移动。|
|首帧准备、帧间隔、显示帧率|先等多久、动作中最久停多久、屏幕实际显了多少帧|前两项可查应用日志，第三项须有设备端显示证据。|
|原片、零档、成片|相机 JPEG、无质感的套色结果、选定档位的输出|零档可能已经套色。看原片时要核对路径与实际解码尺寸。|
|提交、确认|文件正式生效、用户决定保留哪一份|用户点击时后台可能未完成。来回切换选项不等于文件立即删除。|
|票据与重放|命令的编号与恢复旧设置|变焦回执有四个参数，票据 0 用于设置回放，避免迟到回执覆盖新拖动。|
|快照和轮转|某一时刻的状态、达到条件后换日志文件|多次快照可部分重叠。按手机会话去重，再分析先后关系。|
