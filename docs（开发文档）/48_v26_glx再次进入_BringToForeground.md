# v26：glx 多媒体资料再次进入修复（BringToForeground）
- 14:58日志：第一次 GALLERY -> glx.exe via RApaLsSession err=0 → FOREGROUND0→0.2s FOREGROUND1（glx闪回）；之后每次 StartApp仍err0，但Pcam立刻回前台→用户看无法进入。
- 根因疑点：glx第一次启动后留在后台；StartApp(existing app)不保证切前台。
- v26：RApaLsSession 先 GetAllApps 找 glx.exe 的 UID；用 CCoeEnv::Static()->WsSession() 的 TApaTaskList::FindApp(uid)；若 task.Exists() -> BringToForeground()（不重新StartApp）；如果不在运行才StartApp(glx.exe)，再找task BringToForeground。
- 保留 v25 0xe2轻触快门、0xb4忽略。
- 新包 v26
|包|大小|SHA256|
|---|---:|---|
|Pcam_v1.22-内置lut版.sis|14,031,200|`A786790A737AC2338151023B584E04D7AD4698FF66DCE226F9F134D60EEAAFBC`|
|Pcam_v1.22-无内置.sis|360,832|`66F85E9B19FF64E02E8D22119559D5A936274FF81ADE849D251ED0F8A5E0537C`|
## 官方 clue
- cameraapp未调用RApaLsSession，而是 import glxmediamodel.dll，用 glxItemIndex/glxFocusIndex/glxUri/externalSnapshotChanged等，内嵌Glx媒体浏览。这才是官方"拍后入口"。我们的glx.exe外跳是权宜，不是官方做法。
