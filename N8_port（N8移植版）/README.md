# Pcam N8 移植版（r125-n8）

Nokia N8-00 的 Pcam 移植版，与 808 同源；2026-12-25 同版修订，尚未真机复测。

## 下载

- [内置 LUT 版](<Pcam_r125-n8-内置lut版.sis>) · [无内置 LUT 版](<Pcam_r125-n8-无内置版.sis>)
- 内置版含 36 个 LUT；N8 与 808 包不可混装。安装前请备份。
- 校验值见上级 [SHA256SUMS.txt](<../SHA256SUMS.txt>)。

## 源码

`src/app/` 为 N8 源码与资源；`build_all.py` 一键构建（`PCAM_NO_BUILTIN_LUT=1` 为无内置版；SDK 路径按本机修改）。  
详见 [docs（开发文档）](<../docs（开发文档）/>) 与 [主 README](<../README.md>)。
