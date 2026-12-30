# 在 Windows 构建 Pcam

808 和 N8 使用不同的 Qt 工具链。先在仓库外准备 Symbian Belle SDK、GCCE、主机端 Perl 和 MinGW 工具，再准备你有权使用的签名证书及配套私钥。证书和私钥应放在仓库外。构建脚本沿用各自工程的应用编号、权限声明和安装位置。

## 配置

以下路径只作示例。请按实际安装位置修改。建议把工具链和临时目录放在同一盘，使用简短、无空格的 ASCII 路径。仓库本身可以保留中文目录名。

~~~powershell
$env:PCAM_SDK      = 'D:\Symbian\BelleSDK'
$env:PCAM_GCCE     = 'D:\Symbian\gcce'
$env:PCAM_QT       = 'D:\Symbian\Qt808'
$env:PCAM_HOST_CPP = 'D:\Host\mingw\bin\cpp.exe'
$env:PCAM_WORK     = 'D:\PcamTemp'
$env:PCAM_OUT      = 'D:\PcamOutput'
$env:PCAM_CERT     = 'D:\Signing\pcam.cer'
$env:PCAM_KEY      = 'D:\Signing\pcam.key'
$env:Path          = "D:\Host\mingw\bin;D:\Host\Qt\bin;D:\Host\perl\bin;$env:Path"
~~~

- `PCAM_SDK` 下应有 `bin\qmake.exe` 与 `epoc32\tools`。N8 直接使用其中的 Qt。808 另用 `PCAM_QT` 下的 qmake、头文件和库。
- `PCAM_GCCE` 指向包含 `bin` 与 `arm-none-symbianelf` 的交叉编译器目录。
- `PCAM_HOST_CPP` 只用于处理 Symbian 界面资源。若 SDK 自带的 cpp 可以正常处理资源，可省略此项。编译 `Pcam.rsg` 时遇到进程异常，优先检查此设置。
- `PCAM_WORK` 是临时构建目录，省略时使用系统临时目录。`PCAM_OUT` 是必填的独立输出目录。二者都必须位于仓库外。
- 签名参数由 `PCAM_CERT` 和 `PCAM_KEY` 指定。若两台手机对应不同证书，请在切换机型时重新设置。

## 编译、打包和签名

在仓库根目录打开 PowerShell，使用安装好的 Python 运行对应入口。以下命令会分别生成内置 36 个 LUT 和无内置 LUT 两种安装包。

~~~powershell
python -B -X utf8 ".\scripts（构建脚本）\build_all_qt481.py" --both
python -B -X utf8 ".\N8_port（N8移植版）\build_all.py" --both
~~~

省略 `--both` 时默认只生成内置包。只生成无内置包时设置 `$env:PCAM_NO_BUILTIN_LUT = '1'`，恢复内置包时设为 `'0'`。公共构建逻辑在 [build_all.py](build_all.py)，直接运行该文件会选择 808。两个机型共享仓库内的应用图标，各自使用独立源码、字体和色表目录。

## 核对结果

| 机型 | 内置 LUT | 无内置 LUT |
|---|---|---|
| 808 | `Pcam-808-builtin.sis` | `Pcam-808-nolut.sis` |
| N8 | `Pcam-N8-builtin.sis` | `Pcam-N8-nolut.sis` |

脚本在编译成功后调用 makesis 和 signsis，将签名包放入 `PCAM_OUT`，并打印对应的 SHA-256。重复构建会替换输出目录下的同名包。仓库原有下载文件保持不变。

~~~powershell
Get-ChildItem -LiteralPath $env:PCAM_OUT -Filter '*.sis' | Get-FileHash -Algorithm SHA256
~~~

[项目校验清单](../SHA256SUMS.txt)用于核对下载文件。编译时间戳、证书和签名都会影响自行构建的整包摘要。两机共用应用编号，安装时只选匹配机型的一包。
