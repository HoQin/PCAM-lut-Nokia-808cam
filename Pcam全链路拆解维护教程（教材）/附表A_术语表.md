# 附表 A 术语表

> 全表不含历史产品版号。遇到教材/源码注释里的旧修订代号，一律理解成“历史上某次修订”，不用背数字；本文只保留术语与用途。

## A.1 平台与系统

| 术语/缩写 | 英文/全称 | 通俗解释 | 在 Pcam 里管什么/常见误会 |
|---|---|---|---|
| Symbian / Belle | 诺基亚塞班系统 / Belle 界面 | 目标手机操作系统与界面代际 | Pcam 是它的原生应用；不是 Android/Linux；系统路径/权限/active object 都受它约束 |
| 808 / N8 | Nokia 808 PureView / Nokia N8 | 两个目标机型 | 相机能力不同：808有`CCameraROI`、物理ND；N8无ROI/可能无ND，AF兜底不同；不可互刷包 |
| 符号 `F:` / `E:` | 存储卡/手机内存盘符 | 照片优先存卡 `F:\DCIM\Pcam`；无卡/满回退 `E:\DCIM\Pcam` | 设置/日志/LUT在 `E:\Pcam`；双盘查重；用户可能把卡离线，LUT/相册要处理 |
| 容量存储模式 | USB Mass Storage | USB连接电脑后手机存储被电脑占用 | 拍照检测`storageBlocked()`，不能写盘时提示占用而不是拍失败 |
| UID / UID3 | Symbian 应用/组件身份 | 安装/权限/组件识别用；Pcam TARGET.UID3=`0xE0DC0A03` | 不是显示名；Pcam_LUTs曾因不同UID共用数据目录导致更新失败，已停发 |
| 能力（Capability） | TARGET.CAPABILITY / GOS_CAPS | Symbian 权限声明；当前 Pcam 的 GOS_CAPS = `PowerMgmt MultimediaDD ReadDeviceData WriteDeviceData SvEvent NetworkServices LocalServices ReadUserData WriteUserData Location SurroundingsDD UserEnvironment`（与官方 cameraapp 同权限） | 安装能否接受取决于签名/设备策略；旧文档“仅用户级”是历史基线。SysDump 的 AllFiles 等仍是独立工具权限 |
| SIS / PKG | Symbian Installation File / package description | 安装包及 makesis 打包描述；签名后安装 | `app_zh.pkg` 是 UTF-16LE+BOM；签名私钥不能泄露；内置/无内置是两套打包内容 |
| qmake / make | Qt 工程生成/构建工具 | 由 `.pro` 生成 Makefile，再交叉编译出可执行文件 | `.pro` 里 UID/优化/库；环境变量/路径错会构建失败 |
| GCCE / toolchain | Symbian GNU-C++ 交叉工具链 | 生成 ARM 目标码 | 不是 Windows 本机 VC；必须有 SDK/Qt/工具链路径；`-march=armv6 -O2`等 |
| ECam / CCamera | Symbian Camera API/Service | 原生相机客户端与相机服务 | Pcam 的 `CamEngine` 调用；必须相机线程；`CCamera::New2L`、Reserve、PowerOn、Prepare、StartViewFinder等 |
| Active Object / AO | Symbian 异步活动对象 | Symbian 事件循环机制，用于异步原生回调 | 原生相机对象/回调、watchdog等在此体系；Qt event loop 与 Symbian事件/线程交互需正确迁移 |
| Cxe / ICamEngine | 参考的官方相机引擎接口/反汇编编号 | 不是 Pcam 直接链接源码；用于对照官方 still 对焦流程 | 官方关键：1×1 ROI、ReferenceSize=显示矩形、Single一次、结果后约100ms抓拍；N8不能照搬 |
| 字模/字体资源 | rsc/mif/ttf等 | 界面文字/图标 | N8打包字体到`E:\Pcam\fonts`；808不用同套字体；字体缺/加载错会方块/错位 |

## A.2 Qt / 线程 / 事件

| 术语 | 解释 | 用途/注意 |
|---|---|---|
| QWidget / QPainter | Qt窗口部件/绘图器 | PCamWindow全屏，自绘640×360界面；paintEvent分支 |
| QThread | Qt线程 | 相机线程、LutWorker、GalDec、CapWriter、Tone线程等 |
| camera-owner | 相机引擎归相机线程所有 | UI只发命令/收信号；不要在UI直接调原生；moveToThread/finished deleteLater |
| moveToThread | 把QObject事件归属迁到线程 | 在合适线程创建/使用QTimer/QObject；迁移前UI线程创建的timer等要遵守Qt规则 |
| queued invoke / QueuedConnection | 跨线程异步调用/信号连接 | `camSend`用`QMetaObject::invokeMethod(cam,"camCmd",Qt::QueuedConnection,...)`；参数复制 |
| value signal | 值信号 | `frameReady(QImage)`、`captured(QString,int,int,int)`等跨线程只传可复制值，不传指针/引用 |
| QImage implicit sharing | 隐式共享（copy-on-write） | 跨线程复制QImage安全，但不要引用worker成员；生产者写回仍被共享的缓冲区会detach深拷贝（取景帧用三槽ring避免）；`Lut::applyInto`同图自别名也要detach |
| QAtomicInt | Qt原子整数 | `g_jobAbort`、`m_stop`(GalDec)、`m_frameNotifyPending`等；不要用普通int跨线程 |
| QTimer / singleShot | Qt定时器/一次性延时 | 大量延迟动作来源；重排用成员timer；回调必须校验状态/代次/页面/前台 |
| QEventLoop / processEvents | 嵌套事件循环/处理事件 | `waitMs`内processEvents可重入；超时路径统一去掉afterCapture即是消除这类重入 |
| signal/slot | Qt信号槽 | stateChanged/afDone/captured/lutStage等；跨线程自动queued；槽要快、不能做重IO |
| QMutex / QMutexLocker | Qt互斥锁 | LutWorker队列/commit gate/glog等；不要在UI持锁等待相机线程；锁内不做耗时I/O |
| QThread::wait / terminate | 等线程/强杀线程 | wait无超时是安全取舍，防UAF；terminate已禁，可能坏锁/内存 |
| 重入（reentrancy） | 同一函数/事件循环未返回又被进入 | waitMs/processEvents、同步信号、系统回调易触发；Pcam很多偶发由其产生 |
| 竞态（race） | 两个事件先后不确定导致结果不确定 | 用pending/代次/状态机/串行化解决；不要靠“加延时更稳” |
| 死锁/卡死 | 彼此等锁/事件永不发生 | UI锁等worker、pending永不清、未回调都可卡死；看日志最后事件/WD |
| 看门狗/WD | Watchdog/面包屑 | `wdStart/wdMsSinceQtTick/wdVfFramesSinceQtTick`等记录事件间隔/关键路径；不是都正在启用 |
| generation / serial / attempt / jobId | 代次/序号 | 判断异步回包是否仍属于当前操作：captureSerial、afAttemptId/m_afAttemptSnap、m_devJobId、openSerial、GalDec path/index |
| 单飞（in-flight） | 同一时间只允许一个在途 | 变焦`m_zoomInFlight`、拍照pending、图库单槽HiDec、AF retarget pending |
| pending / gate | 在途闸门 | bool标志阻止重复发起；`m_openPending、m_captureCmdPending、m_openSizeAfterReady`等 |

## A.3 相机功能缩写

| 术语/缩写 | 全称/中文 | 在 Pcam 的用途/注意 |
|---|---|---|
| VF / Viewfinder | 取景器 | 位图VF（`StartViewFinderBitmapsL`）；帧写三槽`m_frameRing`的独立写槽，单飞成功时`m_frame`浅引用该槽经`frameReady(QImage)`回UI并轮换；direct分支禁用；`m_vfPaused`暂停意图跨teardown保留 |
| ROI | Region of Interest | AF对焦区域；808用1×1点ROI，超焦/无穷远不设点；N8无ROI接口 |
| AF | Auto Focus | 自动对焦；入口触摸/半按/快门/预对焦；状态m_af 0/1/2/3；attempt代次 |
| AF-S / Single | 单次自动对焦 | 官方Cxe同款、一次请求；808失败结束不自动阶梯；与CAF/Continuous区分 |
| CAF / Continuous | 连续自动对焦 | 旧探索阶梯使用过、808主流程已不用；引擎仍有`startAfContinuous` API；AUX不要重新打开自动CAF |
| AF-S 半按 | 相机键第一段 | Pcam `EStdKeyApplication1E`；按住半按、松开按条件保持/取消/补确认；与0xe2轻触拍照不同 |
| 辅助对焦灯 | AF Assistant Light | `setAfLight` 0 off/2 auto等；`m_afLight`设置开关、`m_afLightTmp`临时亮；每次AF都可能亮，夜景可能常亮 |
| 焦段 / Focus Range | 对焦范围 | 自动0/特写/超焦/无穷远等；值如0x20/0x40为特殊位；超焦/无穷远不点ROI；改变后需恢复用户设置 |
| AE / AWB / EV | 自动曝光/自动白平衡/曝光补偿 | EV通常×100整数，档位由相机支持位；预览增益近似；参数由ISP进原片 |
| ISO | 感光度 | 0=自动，其他由相机报告；UI ISO页倒序 |
| WB | White Balance | 自动/日光/阴天/白炽灯/荧光灯等；支持位m_wbModesSnap |
| ND | Neutral Density Filter 中性密度滤镜 | 808物理ND；UI自动/关/开（0x01/0x02/0x20）；自定义接口；N8能力门控 |
| Flash / 去红眼 | 闪光模式 | 关/自动/开/去红眼；影响进入冲洗页延时（无闪约300ms，有闪约1100ms的旧时序，具体以当前源码为准） |
| JPEG Quality | JPEG画质 | 标准/高等/超精细（80/90/100）；直接设置相机直出质量；成片编码/质量另参 |
| EXIF | Exchangeable Image File Format | JPEG内元数据（Orientation等）；`jpegmeta`读/写；方向1/3/6/8；成片方向回拷是历史项 |
| Orientation | 方向 | EXIF值1正常、3转180、6转90、8转270；SensLevel加速度计；冲洗页产品规则不随EXIF旋转等 |
| ORIENT | 方向枚举/预计算 | 在UI线程构造时预计算横屏mode（历史修过不能相机线程访问CCoeEnv） |
| AE lock / 曝光锁定 | 自动曝光锁 | 实验API `setAeLock`；不是当前主要功能；不要误当AF锁 |
| MF / Manual Focus | 手动对焦扫描 | `startMfSweep/mfSweepStep/...`；低优先/备用，多焦段全失败的重活兜底；按快门等扫描完 |
| Touch AF | 触摸对焦 | 点取景→startAf；点按不等于按钮；红/绿/米白/琥珀框语义见07/09章 |
| Focus distance | 对焦距离 | `focusDistance()`读回，UI快照m_focusDistSnap；仅诊断/辅助，不是用户精确测距 |

## A.4 图像/算法/文件

| 术语 | 解释 | 用途/注意 |
|---|---|---|
| LUT | Look-Up Table查找表 | 3D RGB映射；`.cube`文本；支持N=2..65；64MB源上限（N8可能不同）；>12MP不套LUT |
| `.cube` | 3D LUT文本格式 | `LUT_3D_SIZE`、`TITLE`、`DOMAIN_MIN/MAX`/`LUT_3D_INPUT_RANGE`、N³行RGB；Pcam非全规范解析器 |
| 3D LUT / 1D LUT | 三维/一维查找表 | Pcam采用3D；未实现1D/组合/lut1D等 |
| Domain | 输入范围 | dmin/dmax每轴；轴表按`(i/255-dmin)/(dmax-dmin)`缩放；默认0..1 |
| Tetrahedral interpolation | 四面体插值 | 立方体分6个四面体，选4顶点线性插值；比三线性省；整数定点实现防软浮点慢 |
| Fixed-point / 定点 | 用整数表示小数 | 15位小数（frac≤32767），diff×frac在int32范围；不要盲改移位/位数 |
| `PCLUT109` | 缓存魔数/版本 | LUT二进制缓存格式；改动缓存结构要换magic/同步校验 |
| LutCache | LUT二进制缓存 | `E:\Pcam\lutcache\<hash>.bin`；源size/mtime校验；只增；弱键（非强哈希）历史风险 |
| guided filter | 导向滤波 | 保边降噪；负档质感用；整数版atab查表/BoxWindow流式；eps/r随档位 |
| BoxWindow | 盒式窗口滑动和 | 计算窗口均值/方差；r大时和溢出u16→quint32；流式降内存 |
| USM / Unsharp Mask | 反锐化蒙版锐化 | 正档质感增强：亮度3×3 USM+胶片颗粒；不是降噪 |
| 胶片颗粒 | Film Grain | 正档模拟颗粒噪声；与锐化一起做质感增强 |
| NR / Noise Reduction | 降噪 | Pcam叫“质感”滑块；负档减噪、正档增强；`nrApply`后台/`nrApplyNoAbort`预览 |
| `refWidth` | 原图宽参数 | 负档预览半径按w/refWidth缩放，下限1；eps不缩放；正档不读 |
| RGB32 / ARGB32 | Qt图像格式 | 每像素4字节；LUT/NR处理前统一格式；非此格式先convert |
| YCbCr / Y Cb Cr | 亮度/色度分量 | NR分亮度和彩噪处理；CbCr偏移128；不同半径 |
| DCT / scaled decode | JPEG离散余弦变换/缩放解码 | 素材库`QImageReader::setScaledSize`/quality=49(jdct ifast)；quick全尺寸仍完整源像素；setQuality<50可加速 |
| fast / quick pass | 快速解码 | GalDec fast=true用低质量DCT，快速全尺寸上屏；非最终refine质量 |
| refine | 精修/最高质量refine | 同全尺寸再解码fast=false替换quick；只在放大（zoom>1.01）时启动以省内存 |
| thumbnail | 缩略图 | `m_galThumbs`/m_thumbDec；缓存上限约100、淘汰最远 |
| 600 base | 600宽基准全图 | `m_galDec` fast=true target(600,260)；`m_galFullCache`最多4张；先快速显示 |
| full size | 全尺寸 | 按EXIF转正后源图宽高（不封顶）；不是把缩略图放大 |
| EXIF orientation reader | JPEG方向读取 | `jpegExifOrientationFile`；目标尺寸按转正后宽高；旋转在解码后做 |
| BoxWindow / buffer / heap precheck | 缓冲/堆预检 | 大图NR前估算`need`与可用堆；不足日志NR skipped保持旧图 |
| atomically replace | 原子替换 | 同目录temp写完整→rename覆盖；不能跨卷；旧有效成片不能被失败/中止破坏 |
| `.nr0` | 降噪0备份 | 0档/重算/恢复用；不是垃圾；离开冲洗清当前；启动sweep只清严格派生 |
| `.tmp<jobId>` | 冲洗临时文件 | 同dst目录、带jobId防互写；失败/中止只删自己的；gate提交才改名 |
| jobId / m_devJobId | 冲洗任务代次 | 每次submit递增；所有lutStage/lutDone/预览校验；迟到旧job丢弃 |
| commit gate / lutGate | 提交闸门 | mutex下仅允许最新job commit；abort/revoke后旧temp不能覆盖有效成片 |
| devCleanupFiles | 派生清理 | false=清nr0/temp保留原片/成片；true=连成片一起清（仅存原片等明确操作） |
| 原片 | Original | 相机直出JPEG `DCM_xxxx.jpg`；拍摄参数已烘焙；不被NR/LUT覆写；仅存成片选择才删 |
| 成片 | Graded result | `DCM_xxxx_LUT.jpg` 全尺寸套LUT/NR结果；由gate提交；不是预览小图 |
| Pcam_LUTs | 停发的独立LUT安装包 | 与内置主程序同目录不同UID，更新失败风险；不要安装/分发 |
| DCM_xxxx.jpg | 照片命名 | 四位号0000-9999回绕并双盘查重；派生后缀不在查重范围是历史低概率项 |
| lutApplies | LUT适用判断 | m_lutOn&&valid&&capSize有效&&像素≤12,000,000；38MP不套 |

## A.5 UI/事件/状态

| 术语 | 解释 | 用途/注意 |
|---|---|---|
| Surface / SMain/SLut/SModes/SDev/SGallery/SOpt/SSettings | 页面枚举 | m_surf决定输入/绘制；SModes旧遗留；SOpt透明悬浮；SDev冲洗；SGallery图库 |
| SDev | 冲洗页 | 原片→成片/LUT/NR/保留选项；页面进入/离开必须初始化/清理dev状态 |
| SOpt | 选项页 | 普通六项滚轮/尺寸画质；`m_optKind`区分；尺寸页kind6特别容易受相机重开过渡影响 |
| 控件hit / 热区 | 点击命中矩形 | draw与hit必须一致；滚动后offset/可见性；隐藏行不可点；`m_setScroll==m_scroll0`防滚动回手 |
| m_pressId | 按下时命中ID | 主界面按钮按按下点灵敏度；pid1..3 rail，10..15左栏，21..23滑块，31 NR，41/42顶栏，43调整 |
| m_drag / tapDist | 拖动/点按距离 | 列表阈值5px，其它14px；主界面点按<=16px；拖动/滚轮不应误触发 |
| m_scroll0 | 按下时滚动位置 | 判断这一按是否滚过；滚动过→惯性/吸附，不当作点按；N8设置滚动门 |
| 触控/鼠标双发 | Symbian SDK触摸与合成鼠标 | m_touchScrolledList/m_touchTapHandled等防双处理；不能只改一条输入路径 |
| 边缘返回 | 左缘滑动 | m_press.x()<18 && dx>90；SDev读秒/等待特殊；Main上回桌面/minimize历史行为 |
| 惯性滚动 onKin | 列表惯性/吸附动画 | m_kinT/ m_kinSurf/ m_kinSpeed；普通选项吸附到中心线并应用值；尺寸页惯性 |
| 滚轮选项 | SOpt普通kind | 中心线大字、58px间距、optWheelFontPx；中心值应用；`startOptWheelSnap` |
| 透明悬浮 | SOpt绘制 | m_optBg缓存（静止重绘背景），无独立不透明底板；相机Opening时可能无帧用深色背景 |
| 过渡态 | Opening/重开在途/旧快照 | 不应构造依赖能力或帧的新页面；尺寸页空白事故核心；延后到Ready再建 |
| Open pending / openEngineDeferred | 打开闸门 | m_openPending防重复开/快拍/AF；10ms deferred包装保持锁；Opening不再把pending置真 |
| capture pending | 拍照闸门 | m_captureCmdPending从发CmdCapture到onCaptured；防异步窗口重复快门 |
| afRetargetPending | AF排空闸门 | 取消旧AF后等旧事件排空，期间onAfDone返回；成员timer重排取消旧等待 |
| halfDown / afterShotHalf | 半按状态 | 实体键半按保持；拍后松键补重新确认；只对被阻挡的release清除afterShotHalf，不能无条件清 |
| m_openSizeAfterReady | 尺寸页延迟意图 | 重开期间点尺寸条记true；Ready后自动打开；openSurface/openOpt(other)/后台/Failed清；会话内不跨页保留 |
| drawVf/drawOverlays/drawLuts/drawDev/drawGallery/drawOpt/drawSettings | 各页绘制 | paintEvent分发；局部/整屏更新按实现；图标/文字均为QPainter自绘 |
| m_barDirty/m_railDirty/m_lutRows/m_optRows | 绘制缓存脏标志 | 重建缓存的标志；改动数据后要置脏；否则显示旧缓存/不刷新 |
| m_optBg/m_bar/m_rail | 页面缓存图 | SOpt背景/顶栏/右栏位图；尺寸/屏幕变化要失效 |
| RSP paint | 响应绘制日志 | 输入后耗时/surf；用于证明页面是否仍在/重绘延迟 |
| 空白页 | 尺寸页内容缺失 | 可能m_optSizes空、页面已关闭回主、或相机不够Ready；用日志区分 |

## A.6 构建/发布/证据

| 术语 | 解释 | 用途/注意 |
|---|---|---|
| 内置 LUT 包 / 无内置包 | 是否打包36个内置cube | 同程序；无内置不写默认lut；LUTs停发；安装前核对包名/机型/哈希 |
| 输出目录 D:\app | 构建脚本默认输出 | 输出名可能与最终正常包名不同；需复制/改名/校验；D:\app旧文件可能误导 |
| PCAM_NO_BUILTIN_LUT | 构建环境变量 | `'1'`=无内置；其它/空=内置；四包全量要按四组合构建 |
| SHA-256 / 字节数 | 文件校验 | 判重/确认安装的包；不等于功能正确；教材/README记录当前正常四包 |
| 正常包 / 回滚包 / 候选beta | 交付分类 | 正常四包在根/N8_port；rollback保命；beta为候选不当发布 |
| 版号封顶 | 产品版本号规则 | 教材不写具体号；维护时**不再新增产品版号**，同版修订/同包名覆盖并更新哈希/文档 |
| 历史修订代号 | 旧注释里的 rNN/vNN | 只是考古标签；教材统一删除；被后来推翻的旧方案不可照搬 |
| 真机反馈 | 用户实际安装测试结果 | 版本/时间/操作限定；不能借用到别的包/未验证修复 |
| 日志证据 | pcam.log/diag | 必要证据：时间、事件、状态；与用户操作对齐；旧导出可能不含最新会话 |
| 【源码已核】等证据标签 | 教材事实等级 | 见第00章；写报告必须区分确定/推断/待验证 |
| 版本证据卡/发布检查单 | 交付记录 | 四包哈希、测试结果、待验证项、回滚；第15章 |
| Git main / n8 | 远端分支 | 同步交付物/文档；中文目录名改变时需更新repo路径/过滤/旧808包名删除；网络失败如实记录 |

## A.7 常见误会（快问快答）

- **“LUT预览关了，拍照就不套LUT了吧？”** 错；取景预览开关只影响实时取景，成片仍套当前LUT。
- **“缓存是LUT的一部分，删缓存会把LUT删了？”** 错；`E:\Pcam\lutcache`是派生二进制，可清；`.cube`源在`E:\Pcam\luts`。
- **“NR滑块改了原片就变了吧？”** 错；原片保持相机直出，NR/LUT生成成片文件；成片文件名`_LUT.jpg`。
- **“写入成片的地方只有一处，所以不用临时名/gate？”** 错；预览/定稿/重拖NR/取消都会并发；必须临时名+jobId+gate。
- **“Ready就代表可以随便建任何UI / 发任何命令了吧？”** 还不够：UI快照可能滞后、pending可能仍挡、尺寸自校正可能再重开；用状态门槛+deferred+意图标志。
- **“加个300ms延时应该就稳。”** 错；可能引入新竞态/更糟；先找代次/重入/闸门根因。
- **“rNN被写在源码注释里，肯定是必须遵守的功能版本。”** 错；多数是历史批次/已废方案；读当前代码逻辑与当前文档。
- **“编译通过、哈希变了就是修好了。”** 错；缺真机回归/相应日志；未验证只能写待验证。
- **“死代码可以一键清光。”** 错；808/N8差异/活路径要逐树确认；删前查N8 `#ifdef`、回调引用。
- **“用户给的文件就是最新日志。”** 错；导出diag可能是旧副本；同一目录`pcam.log`可能已有更新会话，先看mtime/时间/start行。

---

[返回总目录](README.md) · [第00章 导读](00_导读与证据规则.md) · [第15章 维护与发布](15_维护流程、测试与发布.md)
