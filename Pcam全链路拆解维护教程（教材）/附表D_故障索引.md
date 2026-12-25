# 附表 D 故障索引

> 从症状出发的快速检索表。只列通用问题与排查路径，不写历史产品版号。详细原理读对应章节；不要只看一条就下结论。

## D.1 启动/运行环境

| 症状 | 优先看什么 | 常见原因/动作 |
|---|---|---|
| 应用无法安装 | 包机型/签名/旧版同UID/程序管理占用 | 808包不能装N8，反之亦然；停发的外置LUT安装器先卸载；核对包哈希/大小 |
| 安装报更新失败 | UID冲突/旧组件残留 | 程序管理卸载Pcam_LUTs/旧Pcam后重装；同UID升级应正常；备份数据 |
| 启动黑屏/卡启动 | `STARTUP`日志、`STATE Opening/Failed`、`FAIL` | 原生打开失败/资源缺失/运行库不匹配；日志看卡在哪一步 |
| 打开失败提示错误 | `ERROR/FAIL`、`onPowered`、`info/sizes/ADV/ROI` | 异常错误码、准备失败、levers问题；查是否baseline fallback重试；别先重装 |
| 启动慢 | STARTUP耗时、日志每一步 | 首次资源/LUT/字体/首帧；对比正常日志找哪段异常；不是“加延时”能治 |
| 退出卡住 | 无 `exit rc`、WD、线程日志 | 高负载解码/NR/写盘未结束，退出wait无超时（有意的安全取舍）；已知风险见第14章 |

## D.2 相机/取景

| 症状 | 优先看什么 | 常见原因/动作 |
|---|---|---|
| 相机永远打不开/一直Opening | `STATE/OPEN/FOREGROUND`、m_openPending逻辑 | 状态pending卡死；后台切换时序；旧Opening清/置pending错误；查代码04/16与日志 |
| 后台回来没相机 | FOREGROUND、STATE Closed/Opening/Ready、`openSize...` | closeEngines/Restart未恢复；回前台250ms openEngine；检查snapshot/pending/实际状态 |
| 后台仍在拍照/对焦 | FOREGROUND、AF start/STOP | 后台Ready副作用/afRelock未guard；检查后提前台/afRetargetStart guard |
| 取景黑屏/无帧 | `VF start bitmaps ... error`、`VF first frame`、VF frames avg fps、surf | VF启动失败/暂停未恢复/相机未Ready/旧帧被清/绘制异常；检查`setVfPaused/resumeVf/wasVfPausedPage` |
| 取景卡住不刷新 | VF frames/fps、WD、CPU负载 | 高负载/事件循环阻塞；实时LUT预览/NR/图库；检查`frameConsumed`/ack/帧队列 |
| 切回主界面闪旧画面 | 日志SURF/帧日志；代码`wasVfPausedPage/onFrame` | 离开静态页旧帧未清/旧缓存未失效；camera Opening清帧；所有曾暂停页返回都清 |
| 提示“相机未就绪，已取消拍摄” | `SHOOT ABORTED`、state/devBusy/devPending | 倒计时/对焦等待结束恰逢相机非Ready/冲洗busy；不能忽略，查什么占用/何时恢复 |
| 启动后尺寸不是预期 | `OPEN want/INFO/SIZES/PREPARE/RESIZE` | 保存/自动尺寸/能力过滤/尺寸校正失败；检查resFor/m_capSizeSnap |
| ND/闪光/对焦档等不生效 | `SET ... readback`、能力位、`applyAll` | 不支持值/未重放/能力门控；init残留值；查第05/08章 |
| 相机Failed后反复重试 | STATE Failed、FALLBACK日志 | baseline lever fallback/tries；若持续失败查原生错误而非无限重试 |

## D.3 快门/拍照/文件

| 症状 | 优先看什么 | 常见原因/动作 |
|---|---|---|
| 按快门没反应 | RELEASE/surf/pid、SHOOT ABORTED、m_af、pending | 相机非Ready/正在打开/拍照在途/冲洗busy/存储占用/倒计时已开；按代码路径逐项查 |
| 快门按了在等不拍 | AF日志、`m_shootAfterAf/m_af` | 正等待对焦完成（m_af==1）；若AF永不回来看AF timeout/OptimalFocus |
| 拍照后一直保存/无结果 | STATE Capturing、CAPTURE buffer、CAPTURE timeout、writer | 45s超时/写盘失败/取消；看后续Closed/Opening/Ready与captured err |
| 拍照超时后异常/串拍 | CAPTURE timeout、STATE顺序、旧buffer | 历史修复：超时先timeout通知不Ready、同线程close/open；若仍现查是否旧包/其它路径仍waitMs |
| 拍完不进冲洗页 | m_devPending、captured err、LUT适用 | 写盘失败错误路径清pending；LUT无效/像素超12MP/未开；看日志DEV/LUT |
| 提示SD卡已满/内存已满 | STORE dir/sdFree/eFree、free检查 | 20MB余量；卡满回退E；E满拒拍；固定卡不自动回退；USB占用storageBlocked |
| 文件名异常/DCM编号错 | CAPTURE路径、m_fileNo、双盘exists | 4位回绕/查重；派生文件遗留低概率；看日志生成路径 |
| 拍完照片打不开/花 | CAPTURE buffer err/MISMATCH、写盘rc、文件大小 | 缓冲错误/写盘不完整/尺寸不符/存储卡问题；备份坏文件并保留日志 |
| 成片方向错/竖拍横 | SHOT ORIENT、EXIF日志、jpegmeta | SENSOR方向/EXIF写入/显示规则（冲洗页不随EXIF旋转是产品设定）；成片方向回拷历史项 |
| 存储卡照片和E盘照片冲突 | STORE/CAPTURE路径、双盘 | 自动优先F，满/无卡E；双盘同名查重；排查用户手动复制导致同名 |

## D.4 对焦/AF

| 症状 | 优先看什么 | 常见原因/动作 |
|---|---|---|
| 点按不绿/一直对焦 | AF start、OptimalFocus、AF timeout、m_af | 低光低反差、物体太近/焦段限制、ROI未设/被拒、原生失败、旧结果被代次丢 |
| 红框很久/用户说一直红 | AF FAILED、重试策略（808单次/N8阶梯）、m_afRetry | 808失败结束正常；N8会用Normal/Hyper兜底；低光可开辅助灯/换纹理点 |
| 成功后拍仍是糊 | AF LOCKED日志、焦点距离、变焦/拍后复位 | 锁住后被变焦/拍摄后状态误清或未重新确认；用户手抖/场景变化；看是否旧锁残留 |
| 拍前对焦失败仍拍 | `AF failed (shoot pending) -> capture after official 100ms delay` | 设计如此：失败不重找，约100ms后强制拍当前；若用户不满应改产品策略而非当成bug |
| 连点/抢占后旧点结果覆盖 | `AF preempt/retarget/pending`、stale日志 | 300ms排空/attempt拦截；乱加/删延时/guard会制造旧结果污染；不要伪造绿框 |
| 变焦后AF异常/不重对 | `AF locked kept across zoom`、`cancelAfForZoomChange`、ZOOM日志 | 已锁保留/在飞撤销的设计；看m_af状态分支、变焦是否结束、shootAfter承诺 |
| 辅助灯不亮/常亮/抢眼 | m_afLight、afLightDesired、SET afLight readback | 设置开关/夜景模式/临时灯恢复；说明文案旧说法与实际不同；不是单纯硬件坏 |
| N8对焦完全对不上 | 能力日志ROI supported=0x0、N8 retry日志 | N8无ROI，走兜底；不要把808点ROI方案照搬；检查RD/退回重试是否被误删 |
| 808想用N8兜底/两者行为不一致 | 日志/构建宏；第07章 | 808走官方单次，N8兜底是不同的有意设计；不能混刷/混源码 |
| 预对焦/拍后一直等对焦 | afRelock计时、m_af、shootAfter | 900ms/600ms延迟、m_af==1未结、afterAfCapture未触发；检查队列/时间 |

## D.5 变焦/参数/设置

| 症状 | 优先看什么 | 常见原因/动作 |
|---|---|---|
| 变焦拖动卡/跳/最后不生效 | ZOOM send first、ZOOM -> sends/maxAck、m_zoomInFlight/Sent | 单飞回执/25ms；另见docs/81：每拍三条GLOG同步flush拖慢；现已每手势摘要；若maxAck大查相机回执/引擎合并 |
| 变焦后AF锁丢/反复对焦 | cancelAfForZoomChange、AF日志 | 设计：成功锁保留；若错误取消看m_af分支/改坏；不要退回旧的“完全 no-op”做法 |
| 变焦百分比显示但画面没变 | OPEN后maxZoom、ZOOM raw/applied、maxZoomSnap | maxZoom=0/未就绪、raw计算、旧相机重置；日志raw和applied |
| 闪光/EV/WB/ISO等改不动 | 能力快照、选项页命中、SET日志、applyAll | 选项没显示/点击坐标错、相机不支持、值未下发/重放；N8能力门控 |
| 对焦档选了超焦/无穷远但框显示在点 | m_afPt/m_afHasPoint、ROI日志、roiAllowed | 特殊焦段不设ROI；应清点/不画触点点；若还画查分支 |
| 尺寸页空白/缺选项/点不动 | SURF/OPT tap/RSP paint、openOpt deferred日志、m_sizesSnap | 过渡态建页被延迟修复；空快照防御；页面已关闭回主；隐藏行误点修复；先确认新包日志 |
| 尺寸切换后自动变回 | RESIZE/SIZE CHOICE/m_resChoice/resFor/m_capSizeSnap | 保存值不支持/N8尺寸校正/自动档记忆/resize尝试；看Ready日志 |
| 快速切尺寸后相机卡死/打不开 | OPEN/STATE/SURF、pending | 旧Opening/pending死锁；重复打开/DEFERRED/后台竞态；查日志+源码第04/09章 |
| 画质/调整滑块无效果/卡顿 | CmdSetJpegQuality/CmdSetImageAdjust、SET日志、m_adjPaintT | 未发、被覆盖、预览近似不是成片；拖动合并定时器；看当前是否处于调整面板 |
| 设置滚动后误触/点不到 | 代码滚动门、RELEASE坐标 | 设置页需要m_setScroll==m_scroll0才settingsTap；滚动后回手防误触；检查节点 |
| 屏幕常亮仍自动变暗/耗电 | applyScreenBoost/onBoostTick/m_boostT | 只防息屏，不提高亮度；后台停止；查看系统自动亮度/省电 |
| 构图线无效/画进照片 | drawCompOverlay与绘制层 | 只在取景叠层，不进照片；检查设置值/开关 |
| 夜景/拍照模式异常 | m_mode、setMode/openEngine、setScene日志 | 切换需要重开/重放；夜景不改尺寸（旧说法不成立）；看当前模式/能力 |

## D.6 冲洗/LUT/NR

| 症状 | 优先看什么 | 常见原因/动作 |
|---|---|---|
| LUT选择失败/提示加载失败 | LUTLOAD rejected、文件大小/格式 | >上限、格式不支持、N不是2..65、网格缺失；用标准cube排查 |
| LUT加载很慢/第二次不变快 | LUTLOADCACHE/缓存目录 | 缓存未命中/mtime-size变/缓存目录不可写/存储慢；缓存只增/键弱历史项 |
| 取景套LUT与否/成片是否套色 | m_lutPreview、lutApplies、SETLUT、DEV/LUT FINAL | 预览开关只影响取景；成片仍用LUT；像素>12MP/无效不套；区分预览/成片 |
| 取景套LUT很卡 | 小字提示、关闭预览测试、CPU | 实时逐帧套LUT成本高；关预览仍成片套；不要直接改成常开/更大图 |
| 成片颜色不对/花屏/偏色 | LUTLOAD/缓存/domain、最终文件、NR | 坏cube/缓存坏/算法溢出/预览≠成片；清lutcache、换标准LUT对比；检查成片是否全尺寸 |
| 降噪很弱/很强/预览与成片不一致 | noisered参数、refWidth、nrApply/预览/成片 | 负档成片强度与预览半径下限不同（预览下限1）；eps/r/rc范围；不要只改预览或成片一边；内存不足跳过会有日志 |
| 冲洗页卡住/转圈不停 | dev日志、lutDone/ok、jobId、m_devFinalizing/ConfirmWait | 旧job迟到、失败无回调、等待定稿、取消/离开未清busy；查FINAL提交/结束/错误清理 |
| 确定/返回没反应或卡 | confirmDev条件、m_devBusy/finalizing/confirmWait/fileReady、DEV confirm日志 | 定稿中应等待；文件未ready/读秒/异常；只有符合条件才继续；别把等待当死锁 |
| 成片被删/原片没了 | DEV confirm choice、devCleanupFiles、返回/读秒日志 | 用户选only成片/原片、旧choice残留（已修）、取消倒计时误删（已修）；保护数据先备份/复现日志 |
| 冲洗页留下nr0/tmp或残留占空间 | devCleanupFiles/离开SDev、启动sweep日志 | 未正常离开/被杀；启动严格清扫；只清派生不碰原片/最终成片；离开清理路径 |
| 新照片继承旧成片/.nr0 | DCM编号、派生文件、devCleanup | 查重只查原片名（历史低概率）；手动删除成片派生/修代码需同时保护用户数据 |
| 外置LUT安装器冲突 | 程序管理、Pcam_LUTs | 已停发；卸载后重装；不要分发；用内置版或手动cube |
| E盘离线后LUT自动关且不恢复 | LUT scan日志、m_lutOn/m_lutPath、ini | 离线时防假装启用而turn off，save可能持久化；插回/重选LUT；改进需设计不误保存 |

## D.7 素材库

| 症状 | 优先看什么 | 常见原因/动作 |
|---|---|---|
| 素材库一直灰格/thumb不出来 | GAL日志、m_galThumbs、m_galBad、线程 | 大量图/超100淘汰、线程在跑/坏图、退出未回收、OOM；查历史修复记录 |
| 图很糊/放大才清楚 | 当前倍率、GAL quick/full/refine、m_galZoom>1.01 | 600基准先显示；放大才触发全尺寸/refine；1×只quick全尺寸是资源取舍；quick失败可能停600（历史） |
| 放大卡顿/内存暴涨/OOM | GAL hi-res日志、线程数量、zoom、原图尺寸 | 全尺寸RGBA~48MB；quick+refine峰值大；只在放大时refine；OOM检查/释放旧图；单槽不可中断 |
| 切图闪错图/旧图覆盖 | GAL日志、idx/path校验、m_galHiDec | 线程迟到结果未校验；当前结果检查path/index/zoom；refine路径校验；不要删守卫 |
| 退出素材库卡/内存不降 | closeGallery/requestStop/m_galT、线程finished | read不可立即取消；读出后清图；停止全部 decoder；等线程回收；不要terminate |
| >100张后部分永不加载 | 缓存上限/淘汰/坏图重试 | m_galThumbs限制约100、超限淘汰最远；坏图m_galBad防无限重试；检查逻辑 |
| 竖拍旋转方向错/裁剪 | EXIF orientation、galleryHiTargetFor、jpegOrientImage | 目标尺寸/缩放按转正后；读/旋转后stop要丢图；显示规则另有冲洗页产品约定 |
| 删除/保存与库计数不一致 | galleryTap删除逻辑、派生文件、scanGallery | 删除是否清派生、是否只在原片；扫描过滤派生；重扫描同步列表；低概率历史项 |

## D.8 界面/输入/物理键

| 症状 | 优先看什么 | 常见原因/动作 |
|---|---|---|
| 半按/全按实体相机键不灵敏或失灵 | HWKEY日志、m_keys/captureKeys、foreground、页面/面板 | 后台切换后键捕获漏恢复；半按粘滞；页面过滤；当前已在前后台/Ready补；0xe2/0xb4角色 |
| 半按松手后拍后不重对 | m_afterShotHalf、hwKey release分支 | 历史修复：不可在hwKey顶部无条件清afterShotHalf；只在被页面/adj拦截释放时清；正常路径保留 |
| 按住半键切页再回来异常 | hwKey keyBlocked、openSurface、m_halfDown | 释放事件被拦截；顶半按复位+越页清；注意与afterShotHalf区别 |
| 触摸与鼠标双触发/列表回弹 | m_touchScrolledList / m_touchTapHandled / event触摸 | Symbian SDK双发；Touch滚动后合成Mouse不得拉回；切页清去重标志 |
| 页面选项点击错/点不动 | draw/hit坐标、滚动offset、可见性、m_drag/tapDist、m_scroll0 | 隐藏行误点修过；滚动后回手防误触；draw/hit不一致；列表惯性期间不点 |
| 页面自动关闭/找不到 | SURF/OPT tap/SURF日志 | 多数是用户点空白/边缘返回；区分是否真的自动；transition延后页 |
| 提示条/文字不刷新 | m_msgT/dirtyAll/update区域 | 局部更新漏区/Symbian raster不稳；按页整屏/缓存脏标志 |
| 画面调整滑块卡/不跟手 | m_adjPaintT、m_adjOpen、触摸路径 | 拖动合并25ms；面板打开时隔离其它按钮；动效/绘制负载 |
| 屏幕常亮不生效/自动亮度 | applyScreenBoost/onBoostTick、系统 | 只防息屏，不控亮度；设置说明历史不符 |
| 导出日志失败/找到旧文件 | exportDiagLog、diag路径、pcam.log最新会话 | 无法写diag提示；旧diag是副本；先看pcam.log新会话/日志增长 |

## D.9 声音/诊断/构建/发布

| 症状 | 优先看什么 | 常见原因/动作 |
|---|---|---|
| 无快门声/对焦声 | tone日志、m_sound/m_afSound、USB大容量/后台 | MdaAudio会话需reset；音量档位/系统静音；Tone::prepare/ready竞争；别用旧initialized状态 |
| 对焦音/快门声时有时无 | FOREGROUND、Tone reset、log | 切后台/USB后需重建；播放时prepare/ready/replay状态；查Tone实现 |
| 日志丢失/旧 | glog rotate、导出时机 | rotate/锁写入；崩溃未flush；复现后立即导出当前+old；多线程时序 |
| 无法复现 | 日志时间/包/操作/环境 | 先核哈希/新包/是否旧diag；做操作录像/记录精确时间/多次；别把未复现当已修 |
| 构建qmake/make失败 | SDK/QTDIR/PATH/.pro/工作树/返回码 | 环境路径；旧exe删除；完整错误输出；moc不同步；两树条件编译 |
| 内置LUT数量校验失败 | builtin_luts/*.cube数量 | 内置需36；无内置变量是否正确；别把脚本失败当成功 |
| 包大小/哈希不对 | OUT路径/旧文件/混淆内置无内置 | 复制改名到正式名；四包全量；mtime/hash/exe；不要旧包冒充 |
| N8字体缺失/构建退出 | fonts目录/三个字体文件 | 缺一脚本退出；N8额外字体；源路径/工作树 |
| 装错/旧包复现 | 包名/大小/哈希/安装时间/新日志标志 | 808/N8/内置/无内置核对；卸载重装；反馈最新日志；不假设用户已装新包 |

## D.10 近期同版修订速查

| 症状 | 优先看什么 | 当前行为/动作 |
|---|---|---|
| 拍照后立即锁屏/切后台丢片或假失败 | `FOREGROUND LOST during capture`、`BG_CAPTURE terminal`、`SHOT_BG`、CAPWRITE、captured err | 当前版本拍摄在途延迟关相机；后台终态保留原片（跳过LUT/预览/定稿），回前台前已终态则正常流程；验证日志顺序与图库原片 |
| 冲洗页返回取景卡“加载传感器”1–2秒且整体卡 | `SURF 3 -> 0` 到 `RAIL latest thumb` 间隔、VF first frame、RSP paint | 已知主因：refreshRailLatest同步全目录Time排序+缩略图解码阻塞UI；当前用 m_railLatestHint 直接取最新jpg避免扫描，全删/删除/首次走回退；详见docs/79 |
| 5MP正档质感颗粒/锐化比12MP明显粗硬 | `NR grain size=... usmGain=...`日志、正档+50对比 | 正档颗粒格距与USM增益均按w/4000缩放、按Q80/90/100微调；负档减噪不动；详见docs/80 |
| 想关日志/日志影响取景变焦性能 | 设置→运行日志→启用/关闭；pcam.ini logEnabled | 关闭时GLOG宏先判原子开关再求值，无锁短路；不开文件/不写启动日志；已有日志保留、下次按上次选择；导出提示先启用；详见docs/82 |
| 想知道LUT成片用了哪个LUT | DCM_xxxx_LUT.jpg 的属性/EXIF（ImageDescription/标题/备注） | 当前LUT成片写 `LUT: <名称>`（IFD0 ImageDescription+XPTitle+XPComment，中文UTF-16LE）；原片不写；详见docs/83 |
| 正常使用取景小卡 | `VF first frame`/avg fps、`RSP paint`、`camengine`帧路径 | 取景帧三槽 ring 避免每帧 detach；2026-12-22 用户反馈“流畅度提升明显”；异常只回退 camengine 两文件 |
| 冲洗中/保存高清成片时完全无法退出 | `m_devBusy/m_devConfirmWait/m_devFileReady`、取消图标亮度 | 原片落盘前取消仍暗（不碰CapWriter）；落盘后即使忙/等定稿也可点取消进5秒读秒；读秒期间lutDone不抢跑确认/离页 |
| 被其它App抢相机后打开行为变差/方向优化永久没了 | `CAMERA LOST`、`camera taken by another app`、`m_triedBaseline` | 已修：onLost 不消耗唯一基线降级，改为一次600ms无降级自愈；恢复失败只报错不降级；其它Failed仍一次降级 |
| `RESIZE: giving up` 一直刷 | `m_resizeTries/m_resizeGaveUp`、尺寸匹配/手动选尺寸 | 已修：到上限只记一次并封顶；尺寸匹配或手动选尺寸清标志重给预算 |
| 冲洗读秒中已删照片又出现 | `DEV cancel requested`、`CAPTURE buffer/CAPWRITE`、`DEV cleanup` | 若原片写盘途中被取消可触发CapWriter迟到rename；当前devCancelAllowed要求m_devFileReady，不要在写盘途中开放取消，除非引擎实现正式取消serial协议 |

## D.11 处理优先级速记

- 先保数据：别删原片/成片/ini/LUT；备份后再复现。
- 先抓证：日志/包哈希/操作时间线；不凭“应该”判断。
- 先找层级：UI/状态/相机/写盘/冲洗/图库/资源/构建。
- 先做最小单变量修复；不靠加延时；修后自查和真机回归；文档写“待验证”不夸大。

---

[返回总目录](README.md) · [第13章 日志诊断](13_日志、诊断与故障排查.md) · [第15章 维护发布](15_维护流程、测试与发布.md)
