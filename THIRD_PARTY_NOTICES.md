# 项目来源、修改记录与第三方声明

## 程序与许可证

Pcam 基于 [ΔOS team](https://github.com/4n1team) 的 [ΔCam（DCam）](https://github.com/4n1team/dcam) 英文原版源码开发。原仓库地址为 `deltaos-team/dcam`。简体中文界面及滤镜说明由 Pcam 项目自行翻译。Pcam 由本项目独立维护，问题请提交到 [Pcam 仓库](https://github.com/HoQin/PCAM-lut-Nokia-808cam/issues)。

Pcam 应用程序及其对 ΔCam 的修改按 **GNU 通用公共许可证第三版（GPLv3）** 发布。原作者和其他贡献者保留各自的著作权。复制、修改或分发程序时，请保留适用的版权和许可声明，附上[许可证全文](LICENSE)，标明修改及日期，并按许可证向二进制接收者提供对应源码。程序按许可证约定提供，不附带担保。

Pcam is an independently maintained modification of ΔCam by the ΔOS team. The Pcam program, including its modifications, is distributed under the [GNU General Public License, version 3](LICENSE), without warranty. Third-party assets have separate terms.

## 修改记录

| 日期 | Pcam 项目的改动 |
|---|---|
| 2026-12-30 | 在早期汉化与改造的基础上，同步 Nokia 808 PureView 和 N8 的拍摄、素材库、拍后冲图及保存流程，整理双机源码、构建说明和操作指南。 |
| 2026-12-31 | 补充上游来源、源码比对口径和许可证全文，移除未参与构建的旧字体副本，更新输入清单。四份 SIS 保持不变。 |

[上游源码及许可](https://github.com/4n1team/dcam/tree/b7a43bf1c840f1b449b3c45e548b47ec3de720ca) · [808 源码](<src（808工作源码）/app>) · [N8 源码](<N8_port（N8移植版）/src/app>) · [双机构建说明](<scripts（构建脚本）/README.md>) · [安装包摘要](SHA256SUMS.txt)

## 字体和其他素材

程序的 GPLv3 声明不授予第三方素材的额外使用权。[上游说明](https://github.com/4n1team/dcam#readme)对 ΔCam 名称、图标、界面设计和 DeltaGrid 字体另有说明。Pcam 的安装脚本没有使用 DeltaGrid 字体。

| 文件或素材 | 来源与使用范围 |
|---|---|
| `XiaoMiLanTingPro.ttf`、`XiaoMiLanTingPro-full.ttf` | 字体内部标识为 MI Lan Pro Normal，版权信息指向北京北大方正电子有限公司。SIS 仅安装前者，用于显示中文。 |
| `Vision.ttf`、`Vision-Bold.ttf` | SIS 安装这两份字体，用于英文和数字。源码目录另有 OTF 文件。字体名称本身无法证明文件出处或许可范围。 |
| LUT、图标、示例图片、声音及其他素材 | 权利归各自权利人所有。再分发前请逐项核实来源、许可范围与署名要求。 |

目前未在仓库中找到上述在用字体的完整再分发授权文件。发布者应分别核实字体文件公开下载、修改或精简、随应用安装的权限。无法确认授权时，请先取得许可，或使用获准分发的替代字体并复查排版。
