// jpegmeta.h - JPEG EXIF Orientation read/write (no re-encode) + display orientation
#ifndef JPEGMETA_H
#define JPEGMETA_H
#include <QByteArray>
#include <QString>
#include <QImage>
#include <QFile>

// Keep the capture receipt and the file reader identical. Small JPEGs
// can share both metadata and end blocks despite different image data.
inline int jpegSampleEdge(qint64 bytes)
{
    return bytes<=32*1024 ? int(bytes) : 1024;
}

// Qt 4's JPEG handler may manufacture an end marker at EOF and return
// a grey-padded frame as a success. Its seekable input is positioned just
// after the consumed JPEG, including when unrelated bytes follow the EOI.
// DevJpegSource and DevZoomStream normally still hold these two bytes.
inline bool jpegReadEnded(QIODevice &input,qint64 at=-1)
{
    if (at<0) at=input.pos();
    char end[2];
    return at>=4 && input.seek(at-2) && input.read(end,2)==2 &&
        uchar(end[0])==0xff && uchar(end[1])==0xd9;
}

// Qt 4 QFile::writeData flushes the native file before each block >16 KiB.
// Open normally first so Symbian retains its native write-behind cache. Then
// bypass only Qt's small buffer. The owner still must flush, close and verify
// its temporary file before any rename. Only for sequential binary output.
class PcamJpegFile : public QFile
{
public:
    explicit PcamJpegFile(const QString &name) : QFile(name) {}
    bool openForBlocks(QIODevice::OpenMode mode) {
        if (!QFile::open(mode)) return false;
        setOpenMode(openMode() | QIODevice::Unbuffered);
        return true;
    }
};

// 1..8 (EXIF Orientation); invalid/missing -> 1
int jpegExifOrientation(const QByteArray &jpeg);
bool jpegSetExifOrientation(QByteArray &jpeg, int orientation);
int jpegExifOrientationFile(const QString &path);
// Return an upright camera thumbnail if verified. Always report the full image orientation.
QImage jpegViewerPreview(const QString &path, int *orientation);
// 读取原片完整 Exif APP1 段（包含拍摄时间/曝光/ISO/机型/缩略图等）；无则空。
QByteArray jpegExifSegmentFromFile(const QString &path, int *orientation = 0);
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
