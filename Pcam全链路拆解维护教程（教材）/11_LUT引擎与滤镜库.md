# 11 LUT 引擎与滤镜库

**《Pcam 全链路拆解与维护教程》第 11 章**

> 本章目标：从“.cube 文件到底是什么”讲到 Pcam 如何在 ARM11 软浮点设备上把它变成可用的实时/成片色彩映射；掌握 `Lut::load`、定点四面体插值、缓存、LUT 扫描/选择/置顶、取景预览及注意事项。

## 11.1 什么是 LUT / `.cube`

**LUT（Look-Up Table，查找表）**：预先计算好的输入→输出颜色映射。Pcam 用 **3D LUT**：输入一个 RGB 点，输出一个 RGB 点。`.cube` 是文本格式：

```
TITLE "My Look"
LUT_3D_SIZE 33
DOMAIN_MIN 0.0 0.0 0.0
DOMAIN_MAX 1.0 1.0 1.0
0.000000 0.000000 0.000000
0.010000 0.000000 0.000000
...（按红/绿/蓝网格顺序共 N^3 行）
```

- `LUT_3D_SIZE N`：每个轴有 N 个采样点；Pcam 当前支持 **2..65**（`m_data` 大小 = N³×3 个 `quint16`）。常见33；N越大越平滑越占内存/越慢。
- 每行是输出 R G B 三个数，通常0..1；也支持0..255形式（自动判别阈值，见下）。
- `DOMAIN_MIN/DOMAIN_MAX`：输入范围；可每轴分别；旧式 `LUT_3D_INPUT_RANGE` 也支持（解析后统一为 dmin/dmax）。默认0..1。
- 其它行如 `LUT_1D_SIZE`、注释、`TITLE` 等：Pcam 主要读 `LUT_3D_SIZE`、`TITLE`、DOMAIN、网格数据；**不是完整 cube 规范解释器**（不做1D LUT/组合/复杂语法）。
- `.cube` 文本**不是图片**，不能双击查看；用文本编辑器可看。

### 11.1.1 Pcam 支持/限制速查

| 项 | 值 | 位置/说明 |
|---|---|---|
| 网格 N | 2..65；缓存读入上限按65³ | `isValid()`、`lutCacheLoad` |
| 源文件大小 | ≤ 64MB（808 `Lut::load` 硬上限） | `f.size() > 64LL*1024*1024` 拒绝；N8 的上限不同（历史审计称N8在cache前8MB限制，改前要核对N8源码） |
| 输出表项 | `quint16`（0..65535）全表 | 无浮点逐像素 |
| 文件缓存 | `E:/Pcam/lutcache/<djb2hash>.bin`，以源文件 size+mtime 校验 | 缓存只增；哈希是路径/内容的弱校验，碰撞极低但设计上非强哈希 |
| 可接受数值 | 整数/小数/指数（有防 `0e999999` 死循环、NaN/domain坏缓存复位） | `lutCubeFixed`、cacheLoad |
| 三重缓存格式版本 | 魔数 `PCLUT109`；domain/大小/计数校验 | 版本变化时要同步load/save |
| 内置 | 36 个 `.cube` 随内置包放 `E:\Pcam\luts\默认lut\` | 构建校验36，见第03章 |

## 11.2 LUT 库扫描、文件夹、置顶与选择

### 扫描 `scanLuts()`
- 扫描 `E:/Pcam/luts`（含子目录）的 `.cube` 文件；目录枚举→ `m_lutFiles`、`m_lutDirs`、`m_lutFolderSel` 等；GLOG `LUTS ... found, ... dirs`。
- `scanLuts` 在进入 SLut 时调用、`setLut`/置顶/重新扫描后可能重建可见列表 `rebuildLutVis()`。
- 当前选中按**完整路径**保持：文件增加/重排后尽可能找到同一个 `m_lutPath`；如果目录离线/找不到：
  - 全部列表空且原来在使用：日志 `LUT path unavailable at scan -> turn OFF until volume is back`，清 `m_lutOn`、`m_lutGraded`，但保留路径以便卷回来后恢复（注意：若此时`saveSettings`，可能把off持久化——历史风险，见第14章）；
  - 其它文件存在但找不到选中：清选中/`m_lutOn=false/m_lut=空/m_lutGraded=空`。
- 置顶：`m_lutPins`保存完整路径列表；`星标`只toggle置顶，不改当前选用；顺序：最新置顶在前，其余按名称；`saveSettings()`写 `lutpins`。
- 选择：`setLut(idx)`：
  - 同一张已选/已on/有效 → 只日志 skip reload（避免重读1.65MB）；
  - idx<0或不合法→清空Lut/on=false/path空/缓清；
  - `m_lut.load(path)`成功→`m_lutOn=true; m_lutSel=idx; m_lutPath=...; m_lutGraded=m_carBase.copy();`（若示例图base存在则 `apply` 生成右侧/实时示例效果）
  - 失败→清空+提示 `LUT 加载失败`；`saveSettings(); dirtyAll()`。
- 选择不发生相机重开（LUT只影响后处理/预览绘制）；主界面顶部胶囊显示 `LUT · 关` 或名称。
- `lutApplies()`：`m_lutOn && m_lut.isValid()`且 `m_capSizeSnap` 有效且像素 ≤12,000,000（5/9/12MP适用；38MP不适用）。`m_capSizeSnap`来自相机实际，不是用户选的文字。

### 取景预览开关（`m_lutPreview`）
- 默认true（ini `lutpreview`）。LUT库页：`QRect(442,290,150,44)`按钮切换 `m_lutPreview`；不重开相机（早先旧代码会 close/open 耗时约1秒，已删除）；`saveSettings(); dirtyAll()`。
- 开：回到主界面后 `drawLiveFrame`在主线程对取景帧套LUT（半分辨率/预览近似）；关：取景只显示未套LUT画面，但成片冲洗仍会用当前LUT。
- 界面已加小字提示 `【注：开启将致界面卡顿】` 于按钮下方；实时逐帧套LUT很耗CPU（特别是808软浮点/内存带宽），不要随意改成默认强制开或每次都全尺寸。
- 套LUT预览路径：`Lut::applyInto(src,dst,0)`（abortFlag=0主线程不被后台取消影响），与冲洗后台 `applyAbortable`（检查g_jobAbort）区分；避免旧g_jobAbort值把实时预览误伤（已有修复）。
- 预览与成片色彩：预览用小图/近似增益；最终色彩以全尺寸成片为准（预览≠成片，但算法相同尽可能一致）。负档预览半径下限已设为1，正是为避免“预览比成片更糊”。

## 11.3 `.cube` 加载流水（`Lut::load`）

1. 计时 t0；`m_size=0; m_data.clear(); m_name=QFileInfo(path).baseName(); dmin=0,dmax=1`。
2. **尝试缓存** `lutCacheLoad(path,cn,cdmin,cdmax,cd)`：读 `E:/Pcam/lutcache/<djb2>.bin`；
   - 校验大小（≥56，≤56+65³×3×2）、magic `PCLUT109`、nn2..65、cnt==nn³×3、源文件size+mtime匹配、domain有限且max>min（坏值重置0..1）；
   - 命中且 `isValid()` → 输出 `LUTLOADCACHE` 日志并返回 true。缓存只省解析（文件读+数值转换），不验证内容哈希（仅mtime/size），改同名同mtime不同内容属低概率缓存陈旧风险。
3. 打开源文件：空/大于64MB拒绝并 `LUTLOAD ... rejected size=...`。
4. `readAll()` 读整文本（808限制64MB，读完解析）；快速扫描头部找 `LUT_3D_SIZE`/`TITLE`，找DOMAIN/LUT_3D_INPUT_RANGE；解析网格数据。
5. 数字解析 `lutCubeFixed(const char*&,end)`：自己写的小数/指数到定点（`kOne=257*65536` ≈ 65536*257，足够15位小数）；避免软浮点；对 `e`指数做上界/防死循环；输入可以是0..255或0..1。
6. 判断 scaled：统计显著>1.5的数量（`nBig*64>qs.size()`等）决定是否是0..255表；把每值转为16bit：`scaled ? (q+32768)>>16 : min(65535,(q*255+32768)>>16)`；最终 `m_data` = `size³*3` 个quint16。
7. 检查 `isValid()`；`lutCacheSave(path,expected,dmin,dmax,m_data)` 写二进制缓存（临时名 `cp.tmp`→删旧→rename；**未检查全部返回值**，低风险历史项）；GLOG `LUTLOAD ... n=... bytes=... read/tok/scan/conv/total/...`。
8. 返回valid；失败时调用方清空状态并提示。

### 日志样例解读

```
LUTLOAD ... n=33 bytes=... read=... tok=... scan=... conv=... total=...
LUTLOADCACHE ... n=33 bytes=... read=... total=...
```
首次加载（无缓存）慢；后续缓存读1.65MB左右，明显快。若每次都很慢：检查缓存目录是否可写/缓存是否失效（文件mtime/size变化）、表是否太大、存储卡慢。

## 11.4 整数定点四面体插值（核心算法）

### 11.4.1 为什么不用浮点

808 的 Qt/GCCE 环境为软浮点（`-msoft-float`）；对12MP图片逐像素三次乘加做浮点会非常慢。Pcam 用**15位小数定点 + 32位整数乘法**（ARM11整数快）：diff≤65535，frac≤32767，乘积在int32内（约2.1e9），不需64位乘法。

### 11.4.2 轴表 axis[256]

为输入每个8bit值预计算其在LUT网格中的位置：

```cpp
axis[i] = (base << 15) | frac15;   // base=0..n-1, frac=0..32767
```
- 由 `u = (i/255 - dmin)/(dmax-dmin)` 缩放，clamp到0..n-1；`base=floor(u)`，`frac`为15位小数。
- 只256项预计算一次每帧/每表，逐像素查表，不做浮点除法。
- DOMAIN_MIN/MAX逐轴不同，别假设0..1。

### 11.4.3 四面体插值步骤（概念）

一个立方体（8个顶点）按输入点在RGB空间相对大小被分成6个四面体；插值只需4个顶点线性组合，比三线性8点更省更符合某些色彩模型。Pcam 的注释流程：
1. 读入像素 `(r,g,b)`，查 axis 得各轴 `base` 与 `frac`；
2. 取相邻网格两层的顶点值（R/G/B各自输出通道值）；
3. 计算各轴差值 `dr,dg,db`；
4. 排序决定 `r>=g>=b` 等6种顺序（排序网络/分支），选四面体顶点；
5. 输出 = v0 + sum(diff * frac products)，15位小数定点，最后右移/舍入 + clamp到0..255；
6. 写回 ARGB32/RGB32像素（保持alpha，或按实现）。

**维护注意**：
- 不要凭直觉改定点位数/移位；改要重新证明不溢出、不偏色、兼容N8（N8有不同架构/编译，但算法沿用）。
- `src` 与 `dst` 可以是同一缓冲（自别名）；现在在循环前加 `dst.detach()`，防止 `dst.scanLine()` detach后 src已取行指针悬垂。改行指针获取顺序要谨慎。
- 非RGB32/ARGB32输入先转RGB32；`dst`为空/分配失败要保留旧帧并日志，不能写空指针。
- `applyAbortable` 每行/定期检查 `g_jobAbort`，被中止即返回；`applyInto` 的abortFlag由调用方传（主线程预览传0=永不中止）。

## 11.5 示例图、主界面胶囊、LUT库布局

- `m_carBase`：固定的示例车图（资源加载），用于 LUT 库右侧预览；`m_lutGraded` 是 `m_carBase.copy()` 套LUT后的图，显示右侧或缩略。
- 页面组成（`drawLuts`）：左列文件夹（全部+各目录）、中列可见 `m_lutVis` 行、右侧预览图340×222 + 当前LUT名/原生 + 底部按钮（原生、取景预览、警告小字）。
- 行渲染优化：`m_lutRows`缓存行QImage、`m_lutBuildT`后台逐行构建、`m_lutWarmT`预热、`m_lutMarqT`长名跑马灯；滚动用整屏update防Symbian raster局部花屏。
- 内置36LUT在 `E:\Pcam\luts\默认lut`；用户可另建子目录；扫描会合并且按目录分组。无内置包安装不写内置目录，需用户自备。
- 备份/迁移LUT：直接复制 `E:/Pcam/luts` 目录和 `E:/Pcam/lutcache`（可删缓存重建）；ini里的 `lutpath/lutsel/lutpins/lutpreview` 需对应。

### 11.5.1 当前稳定版：择图套色 / 原生来回切换 / 竖图260宽同级预览

- **入口与状态**：`m_lutPickPath`（自选图；空=默认示例图）、`m_lutPickBase`（预览底图，RGB32）、`m_lutPickGallery`（LUT库主动择图：单图右上「确认」）、`m_lutFromGallery`（素材库「择色套图」来源：保存后立即回素材库）、`m_lutPickSaving/m_lutPickSaveId/m_lutPickDst/m_lutPickNote`。两条入口：① LUT库右上「择图套色」→素材库择图→单图右上确认→回LUT库；② 素材库单图正常右上「择色套图」→进LUT库。两者都在进入时自动 `setLut(-1)` 原生。
- **预览底图**：素材库单图已解码全图（`m_galFull`/`m_galFullCache`；不退回150×100缩略图）经 `lutPickPreviewBase()`：宽>480则按比例缩到480、竖图（height>width）`QTransform().rotate(-90)`逆时针横显、转RGB32。横图通常346×260（16:9约462×260）。
- **竖图260宽同级底图**：点【确认】/【择色套图】时若原图竖图，启动 `startLutPickHiRes()`：独立 `GalDec`（目标 `QSize(260,2000)` KeepAspectRatio、fast=true）从源图按宽260生成竖图预览——4:3→**260×346**，16:9→260×462；`lutPickPreviewBase` 逆时针横显后为346×260/462×260，与横图缓存同规格。线程低优先级，完成由 `onLutPickHiTick` 收割；只有路径仍匹配、未在保存、像素面积更大才替换 `m_lutPickBase`，并按当前LUT重算 `m_lutGraded`（原生对比态更新m_lutPrevGraded）；横图不启动。取消/返回/离LUT页/开始保存 `cancelLutPickHiRes()`；后台停轮询、回前台续收、析构wait；旧线程未完切新图用pending接续。
- **保存效果**：右上 `startLutPickSave()`：源图存在、≤12MP、`uniqueLutPickPath`另取新名（`_LUT.jpg`存在则`_LUT2.jpg…`，绝不覆盖源图/旧成片）；设置saving后临时NormalPriority、abort/clear旧worker任务、提交 `pickSave=true`（nr=0、无nr0、当前JPEG质量、提前EXIF段+LUT备注、原子提交）；`notifyFinal`把全尺寸定稿回调分流到 `onLutPickSaveDone`（正常拍照仍lutDone）。来源素材库时提交后立即`openSurface(SGallery)`回同一单图锁定「保存中...」；留在LUT库时成功后回默认示例图/当前LUT保留、提示「已保存：文件名」在LUT名同位置15px金色5秒后恢复LUT名；失败在LUT库模式**保留自选图/当前LUT/预览可重试**，素材库返回模式清pick恢复按钮并底部提示。
- **原生来回切换**：有LUT时点底部「原生」→备份 `m_lutPrev`(Lut)/`m_lutPrevGraded`/idx/path到prev，`setLut(-1)`显示原样；再点→按path重定位索引并直接恢复，不重读文件，清prev释放内存；选其它LUT、确认新图、保存成功、离开LUT页清prev。原生状态与设置off一致，恢复后写回LUT选择。
- **性能协作**：择图/保存时 `m_lutWarmT`停、`m_lutBuildT`仅补当前可见空行不预建屏外行、`m_lutMarqT`冻结；保存中LUT页/素材库页点击/划返/切页锁定；素材库保存中不新起相邻/全尺寸预解码。日志关键词：`LUTPICK confirm / base-hi start/ready / save submit/done/OK/FAILED/STALE`、`LUTCOLOR enter/cancel/save -> return gallery`、`GAL reopen single target`。

## 11.6 常见 LUT 故障与原因

| 症状 | 可能原因 | 检查 |
|---|---|---|
| 选择LUT失败/提示加载失败 | 文件>64MB、格式不支持、LUT_3D_SIZE缺失/网格数据不够、NaN/坏值 | 日志 `LUTLOAD ... rejected` /解析行号；先验证小cube33 |
| 首次慢后来快 | 缓存；或一直没命中 | `LUTLOADCACHE`日志；目录是否可写；mtime/size是否稳定 |
| 画面套色但成片没套 | `lutApplies()`像素门槛、m_capSizeSnap无效、LUT无效/关闭、m_resAuto/U尺寸 | 主界面胶囊; 日志SETLUT/LUT job; capSize |
| 预览卡顿 | 实时LUT每帧成本；高分辨率/大表；QT绘制 | 关取景预览看是否恢复；小字警告已提示 |
| 成片颜色异常/花屏 | 算法溢出/缓存损坏/domain坏/LUT文件不符 | 清 `E:/Pcam/lutcache` 重载；换标准cube验证；对照预览/成片 |
| 选LUT后相机重启慢/灯闪 | 旧实现会 close/open，现在不应如此 | 当前setLut不重开；查是否其他参数触发openEngine |
| E盘拔掉/LUT消失 | 卷离线；当前选中路径保留/关闭on；保存设置后可能持久化off | 日志 `LUT path unavailable...`；重新插卡再选 |

### 历史审计低风险项（未强改，记录于此）
- 缓存只增不清、键仅源size/mtime；临时名固定 `.tmp`；写缓存未全部检查返回值。
- `.cube` 三元组解析对空格/逗号/局部异常容忍有限；不是通用cube解析器。
- E盘卷离线自动关on后，后续saveSettings可能持久化off，卷回来自动不恢复（需用户/代码修复）。
- `LUT缓存/主线程预览` 内存/性能与N8 8MB限制不同，跨树不要直接照抄。
- 实测“LUT加载后第一次套用慢”受`.cube`文本大小/网格/token影响；优化要保留正确性验证。

---

下一章：[12 降噪、素材库、解码与内存](12_降噪、素材库、解码与内存.md) · 返回 [总目录](README.md)
