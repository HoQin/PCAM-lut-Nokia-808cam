# v23/v24：设置左右列独立滚动；0xe2对焦键总重新AF；glx.exe 真多媒体资料；SysDump覆写修复
## 2026-12-19 最新反馈与修复
- **设置滚动**：v18整屏平移导致“滑左列右列选项也走，选中最后一项时右列被挡”。v23：
  * 右列选项/描述固定 y（不再减m_setScroll），只左列滚动。
  * 滑动只在左列区(x<140)；右列点击用原始屏幕坐标；左列用滚动后坐标。
- **0xe2 对焦键总重新对焦**：v19只在m_af0/3时启动，锁定/对焦中按下去无声→用户以为失效。v23 改成任何状态按e2都 startAf（m_af1走preempt，m_af2新开一轮；never shutter）。0xb4系统导航继续忽略。
- **系统多媒体资料**：14:46日志 `GALLERY -> MediaGallery2.exe via RApaLsSession err=error -1`，sysdump zall证实此固件没有 MediaGallery2.exe；实际有 `Z:/sys/bin/glx.exe` (121247B)+glx_reg.rsc → v24改启动glx.exe。
- **系统导出其实已成功**：E:\Pcam\sysdump中有79个文件 + zall.txt 15355行（sysbin_files=4833）。cameraapp.exe 733572 是解压版；cxengine.dll 98837（本机固件版）；QtGallery等。这是Pcam v20在AllFiles下成功导出的。
  * 独立SysDump第一次 coped=0 failed=77：因为目标文件已存在且来自只读Z:（只读属性）→ QFile::remove未清掉。v2修复：先QFile::setPermissions(ReadOwner|WriteOwner)再remove；并把todo里MediaGallery2改glx.exe。独立SysDump现在有AllFiles，Pcam已无。
  * 所以无需再担心能否读Z：AllFiles有效；zall有15355文件可查。
## 新包
- Pcam v24 (内置) 14,030,788 / `8CF27DC609876B44C81A6BB321999FCCB29FE98F4F7FC2B7166F55C37C10F562`
- Pcam v24 (无内置) 360,424 / `501AAE2747C8091E40FC4B91EBB68DCC2C2424B5DE5625E9217BD8F113D22DCF`
- Pcam_SysDump.sis v2 13,344 / `E52BD14A67AECC4A00D3F86F11F6DCE60C6CDF795736FA7766B9F9F1880052D9`
