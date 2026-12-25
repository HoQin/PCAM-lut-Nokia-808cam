# v20：系统导出扩展为全盘清单（不只是相机安装包）
- 用户：只导出安装包意义不大，要看其它文件/整个系统。
- v20 的 exportSysDump 增加：
  - `zall.txt`：递归遍历 `Z:/` 最多60000个文件，写 absolutePath + size（全盘目录清单；分1MB缓冲写）。
  - 额外尝试复制 `Z:/resource/apps/*camera|gallery|photo|media*.rsc/.ini/.txt` 与 `Z:/private/10003a3f/import/apps/*` 相关注册文件；加 MediaGallery2.exe。
  - 开始日志 `SYSDUMP begin: Z exists=.. listable=..` 与 `SYSDUMP zall files=...`.
- 仍是手动动作，不改系统；导出会阻塞UI一段时间（全盘遍历），不参与取景/对焦路径。
## AllFiles 权限与稳定性
- v19 pcam.pro GOS_CAPS 加 AllFiles；重新签名成功。AllFiles 只是安装时cap，不是运行时弹窗。
- **如果签名/安装器不授予，安装会失败（或安全错误），不会安装成功后才crash**。运行时我们所有对Z:的QDir/QFile都查 exists/可打开失败就跳过，不 dereference；没有cap时最多copied=0，已从v17实测不崩。
- 该cap只给整个Pcam扩大读权限，短期为调试接受；若担心，后续可拆成独立“SysDump”工具，主线Pcam去掉AllFiles（未做）。
- 未加Tcb。若AllFiles仍0，需要Tcb/固件路线。
## 新包 v20
|包|大小|SHA256|
|---|---:|---|
|Pcam_v1.22-内置lut版.sis|14,036,288|`67DF98D300CF9AC31B7B5B925F3124CF2FE13490E7F92FA523BA7273F7E26DAB`|
|Pcam_v1.22-无内置.sis|365,920|`9298AF55ED58F2A434543A1E7C138BDE1234D5838583D24DB78EFE0535755EEE`|
