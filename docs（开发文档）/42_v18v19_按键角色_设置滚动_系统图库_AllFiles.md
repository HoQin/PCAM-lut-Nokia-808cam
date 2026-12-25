# v18/v19：按键角色纠错 + 设置滚动 + 系统图库 MediaGallery2 + AllFiles权限
## v18：0xe2/0xb4 角色纠正（根据13:49-53日志与用户描述）
- 0xe2 = 轻触对焦键：只发起 AF，绝不 shutter；AF中/已锁时只忽略。 v18已加。
- 0xb4 = 系统导航键（中间返回/长按切后台）：v16错把它当快门→14:11:02 b4→shutter→CAPTURE af=FAILED（用户说系统导航键按下拍照并失败）。v18改成完全忽略。
- 旧0xe7半按/0xab全按保留（机器未见）。
- v16“0xb4当拍照键”撤销。
## v18：设置页可滑动
- 恢复 kSetIH=38,kSetGap=8（9项总高414，可视约306），像LUT库那样上下滑。
- 新增 m_setScroll；进入设置重置0；按下记录 m_scroll0；拖动更新0..116；松手滚动过不触发tap；点击坐标 yy=pt.y()+m_setScroll。
- drawSettings：clip (0,50,360,310)并整体yy0=kSetY0-m_setScroll；右说明仍固定。
## v19：系统多媒体资料入口
- 搜索结果：Symbian「多媒体资料/Gallery」UID 0x101F8599，执行文件 Z:\sys\bin\MediaGallery2.exe。
- v19 通过 RApaLsSession::Connect; CApaCommandLine NewLC SetCommandL(EApaCommandOpen) SetExecutableNameL(_L("MediaGallery2.exe")) StartApp → 直接拉起整个系统相册；不再只打开最新jpg。
- 失败才fallback到 v14 的最新jpg QDesktopServices。已加 include apgcli.h/apacmdln.h + LIBS -lapparc -lapgrfx。
## v19：sysdump=0 排查：给Pcam加 AllFiles 权限
- v17的 log: `SYSDUMP copied=0 failed=0 bytes=0 files=` —— QDir列表空或没权限（不是文件大/失败）。`app_zh.pkg`没有就没什么cap。
- pcam.pro GOS_CAPS 追加 AllFiles（读Z:/sys需要 AllFiles或Tcb）；重新签名成功。**未装真机验证**；若安装被拒/仍0，可能需Tcb或其它方法（改固件等）。
## 新包 v19
|包|大小|SHA256|
|---|---:|---|
|Pcam_v1.22-内置lut版.sis|14,036,288|`67DF98D300CF9AC31B7B5B925F3124CF2FE13490E7F92FA523BA7273F7E26DAB`|
|Pcam_v1.22-无内置.sis|365,920|`9298AF55ED58F2A434543A1E7C138BDE1234D5838583D24DB78EFE0535755EEE`|
