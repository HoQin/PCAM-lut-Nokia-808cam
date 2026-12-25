# v27：官方式 GlxMediaModel 内嵌相册（第一次实现，未经真机）
- 从 glxmediamodel.fixed.dll 反汇编：109 exports无名； factory ordinal53(无参,VA0xa830) 返回 GlxMediaModel*(QAbstractItemModel子类)；官方cameraapp只import这一函数，写入contextProperty("capturedMediaModel")后用QML ListView。
- 类有 QAbstractListModel: rowCount/data; signals rowsInserted etc; official设置roleNames role0x25 glxItemIndex,0x101 glxFocusIndex,0x203 glxUri; setData 0x301=3 / 0x105=0.
- v27 的 openGlxGallery():
   * RLibrary Load("glxmediamodel.dll"); Lookup(53); 调用 factory → QAbstractItemModel*；存入 static（与进程同寿）。
   * 建 QWidget overlay: 顶部QPushButton「返回相机」+ QListView(IconMode,Static,Adjust,icon120,grid150x165) setModel。
   * show时 setGeometry(rect())+raise。
   * 失败(load/row0/非Symbian) → 回退 v26 的 glx.exe bring-to-front 或最新jpg。
   * m_galleryTarget==1 改为调用 openGlxGallery()。
- 未做 roleNames/setData 官方细节；未验证factory需要的GlxModelParm初始化（官方0xe8栈结构）；可能返回0/崩溃/空列表。如果异常，请发日志 `GLXMODEL ...`.
- 需要 glxmediamodel.dll 在 Z:/sys/bin（有）；Pcam 无 AllFiles，只是UI模型，应该无需。
## 新包 v27
|包|大小|SHA256|
|---|---:|---|
|Pcam_v1.22-内置lut版.sis|14,032,968|`F0C0CE79184152DA9F2171E826D488F55B5866DAE614E0B85795EE0E5C25029C`|
|Pcam_v1.22-无内置.sis|362,604|`304BFAEA5B1CE979DCDD2B8EF19B10305C6024D02932FEBB60FE01D586BE1740`|
