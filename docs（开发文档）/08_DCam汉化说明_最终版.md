# 界面语言与文字排查

[双机维护与验证](双机维护与验证.md) · [现行交付与实测](双机交付与实测记录.md)

两机均包含尺寸固定字图。808 查窗口分文件，N8 查主窗口。动态文字仍要验证字形、缓存、旋转与命中。

## 工程记录原文

以下结论限定于记录中的设备、输入和实测环境。

**尺寸页例外**　晚间 `ink` 候选有一份中英文固定字图。修改翻译后，检查 `window_wheel.inc` 的 `kSizeLabels` 是否覆盖 `window_strings.inc` 中相应译名，重建 `size_labels.png`。完整步骤见[开发与回归手册](<130_808第155轮开发与回归手册.md>)。

## 修改一句提示时要跟到哪里

808 工作源码从 [window_strings.inc](<../src（808工作源码）/app/window_strings.inc>) 开始。`kUiTr` 的 177 个中英文对应项按中文键的 UTF-8 字节序排列。`uiTr` 用 `strcmp` 二分查找。`U` 在中文时从 UTF-8 构造字符串，在英文模式下尝试查表，未命中回退中文。只加一句中文而漏掉英文、把新行直接追加到末尾、改了省略号或换行，都可能让一部分英语页面回退中文。

1. 先从实际页面找到调用点。检查文本是否由 `U`、动态文件名、独立语言分支或缓存图像生成。`window_preferences.inc` 从 `pcam.ini` 的 `lang` 读取偏好，语言切换与持久化分别检查。
2. 修改键值时保留占位符、换行和有意义的空格。验证中文键唯一、按字节递增、英文参数位置能正确替换。不要翻译日志关键字、文件扩展名、应用标识或配置项名。
3. 查 `window_appearance.inc` 的 `fntForText`、`uiInk` 和 `txt`。区分中文、纯拉丁文本、计数和混排。`window_preferences_view.inc` 还处理说明换行、滚动列表和选中状态。字体文件来自安装包，源目录里存在字体不能证明手机成功加载。
4. 先读正横屏的同一页，再旋转 180° 对照，最后检查两个竖向方向。逐一看标题、设置说明、较长的英文提示、按钮和文件名。选项和实际点按热区也要对齐。重启后复核语言和字体载入日志。

## 例子　区分丢字和文案已移除

- 「请稍后再点删除」已从这份 808 单图交互中撤下。未到可删除状态时按钮灰显，防止旧提示遮住「加载中…」。不要再把旧句补进翻译表来修复所谓的丢字。
- 若横握换边后标题、设置说明、按钮文字一同消失，应检查 `transformedText` 对半周旋转的判断。Qt 可能把 180° 变换视为双轴负缩放。当前路径先生成正向字形图，再随界面变换绘制。
- 702 与 703 号真机记录的同一设置页经 180° 对齐后，最大单通道差为 12。704 号另外核查网格、单图标题区域、计数及文件名。这是中文指定页面样本，不涵盖每个英文句子和所有页面。

英文界面可按 `Gallery` 寻找图库入口，`Orientation` 寻找屏幕方向，`Pick LUT` 是素材库择色套图，`Save LUT` 是保存效果。查[当前操作](<06_使用说明_最终版.md>)和[第三方来源](<../THIRD_PARTY_NOTICES.md>)。

[现版操作](<06_使用说明_最终版.md>) · [持续优化记录](<129_808持续优化与真机复核_142至155.md>) · [开发与回归手册](<130_808第155轮开发与回归手册.md>) · [源码与包核对](<附表_155_双机源码入口与交付核对.md>)

## 更早的原始记录

从 ΔCam 汉化开始——DCam 汉化说明

> **最终版（v1.22 r120 定稿）**

本文是 P cam 的「源流档案」：记录项目从开源相机 **ΔCam 0.9.3 beta** 的简体中文汉化起步的过程，并在末尾补上「后话：从汉化版到 Pcam」。这里写的是汉化阶段的 ΔCam；本最终交付软件是 **P cam v1.22 r120**，两者不要混为一谈。

## 一、缘起

汉化对象是 [deltaos-team/dcam](https://github.com/deltaos-team/dcam) 的 ΔCam（也写作 DCam）：一款给 Nokia 808 PureView（Symbian Belle、Qt 4.7）做的相机应用。汉化轮次试图在不改动逻辑、图标、资源的前提下，把界面变成简体中文，作为后续自己改造的起点。

## 二、汉化了什么

### 2.1 主程序界面

主要改动 `dcam-zh/src/app/dcamwindow.cpp`：全部用户可见字符串由英文译为简体中文，例如：

| 原文 | 汉化 |
|---|---|
| PHOTO / VIDEO / NIGHT / BURST / TIMELAPSE / PUREVIEW | 照片 / 视频 / 夜景 / 连拍 / 延时 / 无损变焦 |
| LOOK / FLASH / TIMER / SIZE / MANUAL | 滤镜 / 闪光灯 / 定时 / 尺寸 / 手动 |
| FPS / BITRATE / VIDEO SHUTTER / COLOUR / SOUND | 帧率 / 码率 / 视频快门 / 色彩 / 声音 |
| EXPOSURE / EV COMPENSATION / WHITE BALANCE / FOCUS / SHUTTER SOUND | 曝光 / 曝光补偿 / 白平衡 / 对焦 / 快门声音 |
| AUTO / ON / OFF / SUNNY / CLOUDY / TUNGSTEN / MACRO / TOUCH … | 自动 / 开 / 关 / 日光 / 阴天 / 白炽灯 / 微距 / 触摸 … |
| MODES / CURRENT / BACK / CLOSE / ACTIVE | 模式 / 当前 / 返回 / 关闭 / 使用中 |
| RECORDING… / NO SPACE LEFT / CAPTURE FAILED … | 录像中… / 存储空间不足 / 拍照失败 … |
| LOOKS · swipe ←→, tap to pick | 滤镜 · 左右滑动选择，点按切换 |

保留摄影/视频领域的国际通用术语：ISO、EV、FPS、AAC、Mbit/s、Cine、Log、B&W、Super 8 等。

### 2.2 滤镜（Looks）名称与描述

- `dcam-zh/src/app/looks.cpp` 的 `kKnown[]` 兜底名称/描述已汉化；
- `dcam-zh/looks/` 下 **29 个 `info.txt`**（每个滤镜的名称 + 说明）已汉化。

例如 `night/info.txt`：`Night / Lifted shadows and longer exposure for photos` → `夜景 / 照片模式下提亮阴影并延长曝光`。

### 2.3 没改的部分

只改了**字符串字面量**（`U("…")`、`const char*` 数组、`info.txt`）和显示这些字符串的汉化源码；逻辑、图标、资源没有改动，`GLOG` 日志与网络协议应答仍是英文（内部调试信息，不影响界面）。应用名保留品牌「ΔCam」；如要 App 管理器里显示中文名，可在 PKG 里把 `&EN` / `#{"ΔCam"}` 改成 `&ZH` / `#{"ΔCam 相机"}`。

## 三、汉化阶段的文件清单

以下文件名只属于**汉化阶段的历史工作区**，最终 v1.22 整理目录（`docs/`、`src/`、`scripts/`、`Pcam_v1.22.sis`）不再附带这些中间产物：

```
dcam-zh/                  汉化后的完整源码树（可直接编译）
  src/app/                主程序（含已汉化的 dcamwindow.cpp、looks.cpp）
  looks/                  29 个滤镜的 info.txt（已汉化）
  assets/、README.md 等    原样
dcam-zh.patch             dcam-main → dcam-zh 的统一 diff（31 个文件，供审查/存档）
build/
  app_zh.pkg              SIS 打包描述文件（模板）
  build_zh.sh             容器内一键打包脚本（参考原 inner_app.sh）
DCam_v0.9.3_beta.sis      原始英文安装包（下载备份）
DCam_Looks_v0.9_beta.sis  原始滤镜安装包（下载备份）
```

## 四、汉化版如何编译成 SIS

汉化当时本机还没有 Symbian SDK，所以那一轮先交的是源码与编译说明；之后工具链到位，Symbian 构建才成为日常流程。以下保留汉化阶段的构建方法，供了解来路。

### 4.1 前置条件

1. **Symbian^3 SDK**（Nokia Belle / Anna SDK，含 Qt 4.7.4 与 GCCE 工具链 `qmake`、`make`、`makesis`、`signsis`）。原项目在 Linux 容器里用 `symbian-gcce` spec 编译。
2. **中文字体（关键，缺一不可）**：原 UI 使用自带的 `DeltaGrid-Vector-*.ttf` 拉丁像素字体，**不含汉字字形**；不替换的话，汉化后所有中文都会显示成方块。
   - 做法：把一款含 CJK 字形的 TrueType 字体放到 `dcam-zh/src/app/` 下，命名为 `DeltaGrid-Vector-Regular.ttf` 和 `DeltaGrid-Vector-Bold.ttf`（替换原字体）；
   - 推荐：Noto Sans CJK / 思源黑体 / DroidSansFallbackFull / 微软雅黑（转 ttf）。
   - 若想保留原 Δ 像素风格同时支持中文，可在 `main.cpp` 的 `loadFonts()` 里额外注册一款 CJK 字体作为回退（Qt 会在主字体缺字时回退）。

### 4.2 编译步骤（容器内，参考 `build/build_zh.sh`）

```bash
cd dcam-zh/src/app
qmake -spec <SDK>/mkspecs/symbian-gcce "ICON=DCam_icon.svg" dcam.pro \
      -after "DEPLOYMENT.display_name=ΔCam"
make -j2
makesis app.pkg unsigned.sis
signsis unsigned.sis DCam_zh.sis dcam_team.cer dcam_team.key   # 自签名证书即可
```

> `app.pkg` 需为 **UTF-16LE + BOM** 编码（因含「Δ」等非 ASCII 字符）；`build_zh.sh` 已用 iconv 处理。

### 4.3 自签名证书（signsis 用）

Symbian SDK 自带 `makekeys`（推荐）：

```bash
makekeys -cert -expdays 3650 -len 2048 dcam_team.key dcam_team.cer
```

或用 OpenSSL 生成：

```bash
openssl req -x509 -newkey rsa:2048 -keyout dcam_team.key -out dcam_team.cer -days 3650 -nodes
```

原项目 README 说明：ΔCam 主程序仅需 user 权限，自签名证书即可正常安装；若安装器拒绝，把「设置 → 安装 → 软件安装」改为「全部」。

> 注意：上面是 **ΔCam 汉化版**的构建与证书说明，不是当前 P cam 的构建步骤。P cam 的最终构建入口是 `scripts/build_all.py`（见 `01_README_最终版.md`），自签证书/私钥不随最终目录分发。

## 五、安装说明（汉化版，历史口径）

1. 把汉化出的 `DCam_zh.sis` 拷到手机（Nokia 808，Belle FP1 / Refresh）。
2. 安装（可装到任意盘）。
3. 滤镜包 `DCam_Looks_*.sis` 为可选，原项目要求破解版 Install Server（TCB 权限）。

## 六、说明与局限

- 只改了字符串字面量，未改逻辑、图标、资源。
- 汉化后的中文能否正常显示，**完全取决于是否提供了 CJK 字体**（见 4.1）。
- 日志（`GLOG`）与网络协议应答仍为英文；应用名仍是「ΔCam」。
- 这是汉化阶段的产物，不是最终 P cam；不要把 ΔCam 的滤镜包/安装方式套到 P cam 上。

## 七、后话：从汉化版到 Pcam

汉化稿是 P cam 的起点。后续开发以 ΔCam 汉化版源码为底继续改造，先后形成早期 P cam（v1.1.x）；**v1.1 之后，P cam 已独立成另一款软件**，不再是 ΔCam 的汉化分支。

从 v1.2-beta 起，开发另开独立工作区（`pcam-beta`），版本经 v1.2-beta、v1.2.1、v1.22 一路迭代到 **v1.22 r120**。独立后的 P cam 走了完全不同的方向：

- 只做**纯拍照**：主界面只保留「拍照 / 夜景」两种模式，去掉录像、连拍等视频/多模式分支；界面改为黑金配色、左侧六个拍照参数按钮、右侧素材库/快门/设置、底部「调整」；
- 自建 **LUT 滤镜库**与拍后冲洗流程（`.cube`、取景预览开关、置顶、成片/原片对比、全部保留/仅存成片/仅存原片）；
- 新增 **质感调节**（降噪 ↔ 锐化 + 胶片颗粒）、**饱和度/对比度/亮度调整**、触摸对焦 ROI、构图辅助线、延时拍照、屏幕常亮、素材库路径标题、诊断日志等；
- 重做色彩与稳定性管线：整数 LUT 解析与缓存、12MP 流式质感引擎、原子写盘、多轮稳定性审查与修复。

最终成品是 `Pcam_v1.22.sis`（336,040 字节，v1.22 r120；SHA-256 `0A92853861FC711790E25BD56C6810DEE1A6C116A256D5A30A5EDD495BA125F1`）。它的功能、使用与修改请看 `01_README_最终版.md`、`06_使用说明_最终版.md`、`02_开发修改完全指南_最终版.md`；完整来路见 `03_更新说明_完整迭代史_DCam汉化至r120.md`。上游 ΔCam 是 ΔOS team 的作品（GPLv3），这份汉化记录和 P cam 都保留对上游的致谢。
