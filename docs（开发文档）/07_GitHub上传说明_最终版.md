# 更新仓库中的源码和安装包

本仓库保留四个固定下载地址。维护时在对应路径替换文件，同时更新源码、说明和校验清单。无需创建新的 Release、标签或额外下载目录。

## 1　先核对来源

1. 按[构建脚本说明](<../scripts（构建脚本）/README.md>)准备 SDK 和本机签名环境。分别检查 [808 源码](<../src（808工作源码）/app/>) 和 [N8 源码](<../N8_port（N8移植版）/src/app/>)，保留两台设备各自的工程和资源。
2. 对照[使用说明](<06_使用说明_最终版.md>)中的四个链接确定机型和 LUT 配置。确认同一机型的一对安装包使用同一份程序，内置包有 36 个 LUT，不附带 LUT 的包没有默认色表。
3. 用本地打包工具核对应用 UID、目标机型、程序文件、资源、依赖、签名及安装目标。只看 SIS 的名称或大小无法判断内容是否放对。
4. 记录桌面检查、拆包检查和实际手机操作各自的结果。参照[开发与回归指南](<02_开发修改完全指南_最终版.md>)列出没有在对应机型完成的步骤。

## 2　核对文件和说明

- [项目首页](<../README.md>)、[N8 入口](<../N8_port（N8移植版）/README.md>)和使用说明里的下载地址必须一致。保持现有文件名、目录层级、大小写和中文标点。
- 同步[更新说明](<../更新说明.md>)和根目录的 [SHA-256 清单](<../SHA256SUMS.txt>)。按四个原路径更新摘要，保留每行摘要与路径之间的两个空格。不要用通配符把本地测试安装包加入清单。
- 若修改了[教材](<../Pcam全链路拆解维护教程（教材）/README.md>)，同时更新教材目录内的摘要。教材摘要与 SIS 摘要独立。
- 核对[第三方声明](<../THIRD_PARTY_NOTICES.md>)。只提交有权公开的源码和资源。排除签名私钥、口令、本机证书目录、私人照片、原始设备日志、系统转储、SDK、构建中间文件和个人路径。

在仓库根目录运行以下 PowerShell 命令，检查清单中是否有四个不同的 SIS 路径，且文件字节与摘要相符。检查过程只读。

```powershell
$lines = @(Get-Content -LiteralPath '.\SHA256SUMS.txt' -Encoding UTF8)
if ($lines.Count -ne 4) { throw '清单应有四条记录' }
$seen = @{}
foreach ($line in $lines) {
    if ($line -notmatch '^([0-9A-Fa-f]{64})  (.+\.sis)$') { throw '摘要格式错误' }
    $expected = $Matches[1]
    $path = $Matches[2]
    if ($seen.ContainsKey($path)) { throw "重复路径 $path" }
    $seen[$path] = $true
    $hash = Get-FileHash -Algorithm SHA256 -LiteralPath $path -ErrorAction Stop
    if ($hash.Hash -ne $expected) { throw "文件不匹配 $path" }
    Write-Output "已核对 $path"
}
```

## 3　同步前后

提交前检查 `git status --short`、`git diff --stat` 和 `git diff --check`。逐项核对待提交文件，特别留意新增文件和二进制文件。保留可恢复的完整源码、四个安装包及其清单，避免回退后程序和文档指向不同内容。

同步后从下载入口取回四个文件，与清单逐个比对。若浏览器保存的是网页或下载内容仍旧，先查实际链接和返回文件。摘要只证明所取文件与清单一致，签名验证和真机测试仍须单独完成。
