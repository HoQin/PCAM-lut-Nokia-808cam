// jpegmeta.h - JPEG EXIF Orientation read/write (no re-encode) + display orientation
#ifndef JPEGMETA_H
#define JPEGMETA_H
#include <QByteArray>
#include <QString>
#include <QImage>

// 1..8 (EXIF Orientation); invalid/missing -> 1
int jpegExifOrientation(const QByteArray &jpeg);
bool jpegSetExifOrientation(QByteArray &jpeg, int orientation);
int jpegExifOrientationFile(const QString &path);
// 读取原片完整 Exif APP1 段（包含拍摄时间/曝光/ISO/机型/缩略图等）；无则空。
QByteArray jpegExifSegmentFromFile(const QString &path);
// 把完整 Exif APP1 段塞进已编码 JPEG（替换已有 Exif 或插在 SOI 后）。
bool jpegApplyExifSegment(QByteArray &jpeg, const QByteArray &exifSeg);
bool jpegSetExifOrientationFile(const QString &path, int orientation);
// 同版修订：给 LUT 成片追加/替换 IFD0 备注：ImageDescription(0x010E UTF-8 ASCII标签) + XPTitle(0x9C9B) + XPComment(0x9C9C)
// 文本为 "LUT: <名称>"；保留其它 EXIF 与缩略图，失败返回 false 不改动 jpeg。
bool jpegSetExifLutNote(QByteArray &jpeg, const QString &lutName);
// 同版修订：在LUT作业准备EXIF段时注入备注（只在小的APP1段上操作，不触碰已编码JPEG大缓冲）；
// srcExifSeg可为空：按orientation与note新建最小EXIF段。失败返回false，outSeg不改。
bool jpegMakeExifLutNoteSegment(const QByteArray &srcExifSeg, int orientation, const QString &lutName, QByteArray *outSeg);
// rotate/flip a decoded image so it displays upright (EXIF 1..8)
QImage jpegOrientImage(const QImage &src, int orientation);
#endif
