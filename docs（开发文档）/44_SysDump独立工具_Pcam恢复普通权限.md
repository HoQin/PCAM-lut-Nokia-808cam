# SysDump 独立工具 + Pcam v22 恢复普通权限
- 按用户要求拆开：**Pcam v22 已彻底删除 exportSysDump**（代码/声明/设置里的第2按钮/tap分支全部删除），GOS_CAPS恢复原权限（无 AllFiles）。Pcam设置→最后一项只剩「导出日志」。
- 新建独立 **SysDump** Qt app（pcam-beta-r120-lut\sysdump\）：UI一个按钮「导出系统文件（Z: → E:/Pcam/sysdump）」，y、点后：
   * 试着复制 cameraapp.exe、cxengine.dll、MediaGallery2.exe、ecam*、图库/相机资源与注册文件；
   * 递归 Z:/ 全盘清单最多60000条写 `zall.txt`（绝对路径+大小）；
   * 写 `sysdump_log.txt`（Z存在/sysbin文件数/复制数/清单条数）；
   * 显示结果。
- SysDump 的 GOS_CAPS含 **AllFiles**；UID3=0xE0DC0B01；独立图标复用Pcam，名字SysDump。安装包 D:\app\Pcam_SysDump.sis 13,316 B，签名同Pcam证书。
- SysDump 不是后台、不常驻、不联网；仅点按钮才读Z:；若AllFiles未被授予则QDir列表空→报告0不崩溃(主Pcam已不再请求该权限)。
- 用户需要安装两个包：Pcam v22 + Pcam_SysDump.sis。
## 新包
|文件|大小|SHA256|
|---|---:|---|
|Pcam_v1.22-内置lut版.sis|14,030,800|`DC40E700FF0C821347159545C8D0E5E314CCDED568388C3AAC4551C6C708FBA8`|
|Pcam_v1.22-无内置.sis|360,436|`B981CD5322E2EB89386D05D1ADF4F8115CEB6BEB1E150C2F80A3A5F60371275E`|
|Pcam_SysDump.sis|13,316|`12ED3974F87A19B614D753771EB9C30747AA55976F975DF0FEC208B1F0ED04EF`|
