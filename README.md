# Pcam

Nokia 808 PureView / N8 的纯拍照相机（Symbian Belle）  
不录像 · 不联网 · 只拍静态照片

**当前版本**：808 `v1.22` · N8 `r125-n8`（2026-12-26 N8 性能适配）  
**状态**：构建与静态校验通过，尚未真机复测。

## 下载

- **808**：[内置 LUT](<Pcam_v1.22-808-内置lut版.sis>) · [无内置 LUT](<Pcam_v1.22-808-无内置.sis>)
- **N8**：[内置 LUT](<N8_port（N8移植版）/Pcam_r125-n8-内置lut版.sis>) · [无内置 LUT](<N8_port（N8移植版）/Pcam_r125-n8-无内置版.sis>)

内置版含 36 个 LUT，无内置版不含。808 与 N8 包不可混装；安装前请备份，自签 SIS 能否安装取决于设备签名策略。  
- **2026-12-26 N8 专属性能适配**：仅重编 N8 两包（取景/点按响应、选项页转场、冲图预览与 NR 即时预览减负）；808 源码与包未改。详见 [docs/94](<docs（开发文档）/94_N8专属性能适配_仅N8_点击与冲图响应优化.md>)。
校验值：[SHA256SUMS.txt](<SHA256SUMS.txt>) · [Releases](https://github.com/HoQin/PCAM-lut-Nokia-808cam/releases)

## 仓库

- `src（808工作源码）/` — 808 源码
- `N8_port（N8移植版）/` — N8 源码、构建脚本、安装包
- `scripts（构建脚本）/` — 构建脚本
- `docs（开发文档）/` — [文档索引](<docs（开发文档）/00_文档索引.md>)
- `Pcam全链路拆解维护教程（教材）/` — [维护教程](<Pcam全链路拆解维护教程（教材）/README.md>)

许可与署名见 [THIRD_PARTY_NOTICES.md](<THIRD_PARTY_NOTICES.md>)。N8 说明见 [N8_port/README.md](<N8_port（N8移植版）/README.md>)。
