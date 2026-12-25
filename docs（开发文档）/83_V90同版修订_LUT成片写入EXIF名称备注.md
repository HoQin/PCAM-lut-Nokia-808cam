# 83：V90 同版修订 — 为使用 LUT 的成片写入 EXIF 名称备注（在 EXIF 段准备阶段注入，不对已编码 JPEG 追加）

日期：2026-12-22。版号仍封顶 V90，包名不变、同版覆盖并更新哈希。**用户真机反馈：新改动已生效（2026-12-22）。**

## 一、需求

用户希望“使用 LUT 的照片属性里加上 LUT 名称备注”。追加要求：**在套用 LUT/准备 EXIF 段时注入，不要对已编码 JPEG 追加**，避免额外搬运整张压缩后的 JPEG 数据，浪费性能。

- 只影响 LUT 冲洗输出的 `*_LUT.jpg`（以及内部 `.nr0` 备份），不能改相机直出原片 `DCM_xxxx.jpg`。
- 备注应在常见照片属性中可读，并兼容中文 LUT 名称。
- 写入失败不能影响照片保存（元数据是附加备注，不是成片是否成功的条件）。

## 二、实现（两树 jpegmeta.h/.cpp、pcamwindow.cpp）

### 2.1 写入字段

在 LUT 成片的 EXIF **IFD0** 中追加/替换：

| 字段 | Tag | 类型 | 内容 |
|---|---|---|---|
| ImageDescription（图像描述/标题兼容字段） | 0x010E | ASCII（UTF-8字节，含NUL） | `LUT: <名称>` |
| XPTitle（Windows 标题） | 0x9C9B | BYTE（UTF-16LE含NUL） | `LUT: <名称>` |
| XPComment（Windows 备注/评论） | 0x9C9C | BYTE（UTF-16LE含NUL） | `LUT: <名称>` |

- LUT 名称来自当前作业的 `Lut::name()`：优先 `.cube` 的 `TITLE`，否则文件基名；`simplified()` 压空白，最多80字符；名称为空则不写。文本前缀固定 `LUT: `。
- ImageDescription 用 UTF-8 字节；Windows XP 系列标签用 UTF-16LE。Windows资源管理器会显示到“标题/主题/备注”等属性；不同查看器可能使用不同的属性名或忽略部分字段。

### 2.2 安全改写 EXIF（`jpegSetExifLutNote`）

- 只处理 APP1 Exif 段 / TIFF IFD0，不重编码图像；保留原片拍摄时间、曝光、ISO、机型、方向、缩略图等全部现有 EXIF。
- 保留原 IFD0 的其它条目和 next-IFD 指针；如已有旧 `ImageDescription/XPTitle/XPComment`，先移除再按新名称插入（排序tag升序）。
- 新值统一追加在原 TIFF 数据末尾，不移动原有数据/偏移；新的数据与IFD0块追加在APP1段尾，更新 TIFF header 的 IFD0 指针与 APP1 长度。原IFD/ExifIFD/缩略图偏移均不变。
- 原片无 EXIF 时新建最小 IFD0（上述三字段）；有方向时构造带 Orientation 的最小EXIF后追加字段。
- 结构损坏/APP1 长度或计数越界/超65535 → 返回false，调用方只记日志并沿用原 EXIF，**仍按原流程保存成片**，不中断、不丢照片。
- 原片 `DCM_xxxx.jpg` 完全未打开改写。

### 2.3 注入时机（避免对已编码 JPEG 追加）

用户先按“保存后再追加备注”实现过；后改为：

1. LutWorker 在加载原片后先取 `exifO = jpegExifOrientationFile(j.src)` 与 `exifSeg = jpegExifSegmentFromFile(j.src)`。
2. 在 `j.lut.applyAbortable(img)` 之前，用 `jpegMakeExifLutNoteSegment(exifSeg, exifO, j.lut.name(), &noted)` 构造带备注的 **EXIF 段**：
   - 合成极小的 `SOI + srcExifSeg + EOI` 临时 JPEG（只几KB~几十KB的EXIF段，**不复制大图/已编码成片**），复用 `jpegSetExifLutNote` 对 IFD0 的安全改写与校验；
   - 若源 EXIF 段不存在且方向≠1，先建带Orientation的最小EXIF再写入备注；
   - 从临时小 JPEG 取回新的 APP1 Exif 段（`outSeg`）；成功就替换内存中的 `exifSeg`；
   - 返回false（名称为空/源段损坏/超限）时保留原 `exifSeg` 并记 `LUT note EXIF prepare failed, save continues without note: ...`，不阻断。
3. `j.lut.applyAbortable(img)` → 后续LUT/NR/JPEG编码；`saveJpegWithExif(img,tmp,j.quality,exifSeg,exifO)` 按**原签名**把已经带备注的 exifSeg 一次性随成片写入（`jpegApplyExifSegment` 原有的一次插入流程）。
4. NR 的 `.nr0` 备份（`wantNr0`）也使用同一个带备注的 exifSeg；它只是内部备份。
5. `saveJpegWithExif` **不再接收lutName参数、不再在编码后的JPEG上调用备注函数**；全尺寸成片/NR0保存均为原有一次EXIF插入，不新增整图append/memmove、不增加整图内存峰值。

注：原有保存流程本来就会把 `exifSeg` 插入编码后的 JPEG 一次；用户要求消除的是“备注功能额外再对已编码JPEG追加一次”。现在已消除。预览/即时预览不落盘、不写EXIF；非LUT原片直出不经过备注路径。

## 三、验证与风险

- 四包全量编译通过；两树 jpegmeta/pcamwindow 源码/moc同步。
- 结构验证（Python 镜像同一算法 + Pillow）：带既有 EXIF 的 JPEG（Orientation=6、Make/Model/DateTimeOriginal/ExifIFD 等）追加备注后原字段全部保留、旧描述/标题/备注被替换、无EXIF可生成最小字段、旧备注可替换；使用中文LUT名「温暖」生成的样本在 **Windows 资源管理器文件属性**的 Title/Subject/Comments 均显示 `LUT: 温暖`。该验证是主机结构验证，尚未用真实808带缩略图/MakerNote的原片实测。
- **用户真机反馈：新改动已生效（2026-12-22）**。带名称LUT成片备注与提前注入在真机实测中正常；原片/既有EXIF回归仍需按常规观察。若指定厂商图库需显示其它字段，可回传查看器名/截图再补 UserComment 等。
- 残余风险：不同查看器字段显示不一致；ImageDescription是ASCII类型，中文按UTF‑8写入在严格ASCII解码器(Pillow等)可能乱码，但 Windows XPTitle/XPComment 的UTF‑16LE可正常显示；真实机身EXIF结构比测试样本复杂，元数据失败已兜底不影响存照。备注只影响成片属性，不影响画面/LUT/颜色/提交/取消/原片。

## 四、最新四包（同版覆盖；含运行日志开关、USM/颗粒、变焦日志去抖等）

| 包 | 字节 | SHA-256 |
|---|---:|---|
| 808 内置LUT `Pcam_v1.22-808-内置lut版.sis` | 14,385,748 | `95BC16B4130E340A664B40B83940A4BFA9328361E1D6628BFA078DA1E03773F2` |
| 808 无内置 `Pcam_v1.22-808-无内置.sis` | 715,388 | `F08CF9E43FA21A0B14AAA5A9669F208BAE0DB7239418B3AAC2FA484130BA214A` |
| N8 内置LUT `Pcam_r125-n8-内置lut版.sis` | 14,381,744 | `26D7A97C8F1B66C57DEC2AEFB60E274CA456041594ADD160B2E6B14B241C96A7` |
| N8 无内置 `Pcam_r125-n8-无内置版.sis` | 711,380 | `667A5610AE1FFC8E6326BE7E54E82FBD28F84351B5392FB9811A00C2D78D4523` |
