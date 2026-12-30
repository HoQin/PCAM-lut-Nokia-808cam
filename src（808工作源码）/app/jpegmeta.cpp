// jpegmeta.cpp - JPEG EXIF Orientation read/write (no pixel re-encode) + display rotation.
// 用于 808 竖拍：相机始终给横向像素，方向由 APP1/EXIF IFD0 的 0x0112 标签表达。
#include "jpegmeta.h"
#include <QFile>
#include <QImage>
#include <QTransform>
#include <QList>
#include <string.h>

static inline int jm16(const QByteArray &j, int p, bool le)
{
    const uchar *d = (const uchar *)j.constData() + p;
    return le ? ((int)d[0] | ((int)d[1] << 8)) : (((int)d[0] << 8) | (int)d[1]);
}
static inline quint32 jm32(const QByteArray &j, int p, bool le)
{
    const uchar *d = (const uchar *)j.constData() + p;
    if (le) return (quint32)d[0] | ((quint32)d[1] << 8) | ((quint32)d[2] << 16) | ((quint32)d[3] << 24);
    return ((quint32)d[0] << 24) | ((quint32)d[1] << 16) | ((quint32)d[2] << 8) | (quint32)d[3];
}
static inline void jmPut16(QByteArray &j, int p, int v, bool le)
{
    uchar *d = (uchar *)j.data() + p;
    if (le) { d[0] = (uchar)(v & 255); d[1] = (uchar)((v >> 8) & 255); }
    else { d[0] = (uchar)((v >> 8) & 255); d[1] = (uchar)(v & 255); }
}
static inline void jmPut32(QByteArray &j, int p, quint32 v, bool le)
{
    uchar *d = (uchar *)j.data() + p;
    if (le) { d[0]=(uchar)(v&255); d[1]=(uchar)((v>>8)&255); d[2]=(uchar)((v>>16)&255); d[3]=(uchar)((v>>24)&255); }
    else { d[0]=(uchar)((v>>24)&255); d[1]=(uchar)((v>>16)&255); d[2]=(uchar)((v>>8)&255); d[3]=(uchar)(v&255); }
}

// Keep the marker cursor across reads. Only the file path has a prefix cap;
// an existing in-memory JPEG remains valid to the end of its own buffer.
struct JmHeader {
    enum { MaxBytes=262144 };
    QByteArray data;
    QFile *file;
    int limit;
    explicit JmHeader(const QByteArray &j) : data(j),file(0),limit(j.size()) {}
    explicit JmHeader(QFile &f,int cap=MaxBytes) : file(&f),limit(cap) {}
    bool need(int n) {
        const int old=data.size();
        if (n<=old) return true;
        if (!file || n>limit) return false;
        int goal=qMin(limit,qMax(n,old+4096));
        if (goal==limit-1) goal=limit;
        data.resize(goal);
        const int got=int(file->read(data.data()+old,goal-old));
        if (got!=goal-old) {
            limit=old+qMax(0,got);
            data.resize(limit);
        }
        return n<=data.size();
    }
};

// find the first APP1 Exif segment; returns its 0xFF position and the TIFF payload offset/length
static bool jmFindExif(JmHeader &head, int *segPos, int *tpos, int *tlen)
{
    const QByteArray &j=head.data;
    if (!head.need(4) || (uchar)j[0] != 0xFF || (uchar)j[1] != 0xD8) return false;
    int p = 2;
    while (p<=head.limit-4 && head.need(p+4) && (uchar)j[p] == 0xFF) {
        const int m = (uchar)j[p + 1];
        if (m == 0xFF) { ++p; continue; }
        if (m == 0xD8) { p += 2; continue; }
        if (m == 0xDA || m == 0xD9) break;
        if (m == 0x01 || (m >= 0xD0 && m <= 0xD7)) { p += 2; continue; }
        const int len = ((int)(uchar)j[p + 2] << 8) | (int)(uchar)j[p + 3];
        if (len<2 || len>head.limit-p-2 || !head.need(p+2+len)) break;
        if (m == 0xE1 && len >= 8 && !memcmp(j.constData() + p + 4, "Exif\0\0", 6)) {
            if (segPos) *segPos = p;
            if (tpos) *tpos = p + 10;
            if (tlen) *tlen = len - 8;
            return true;
        }
        p += 2 + len;
    }
    return false;
}

static bool jmFindExif(const QByteArray &j, int *segPos, int *tpos, int *tlen)
{
    JmHeader head(j);
    return jmFindExif(head,segPos,tpos,tlen);
}

// parse TIFF header (byte order, magic 42, IFD0 offset/count); validates IFD0 bounds
static bool jmTiffBase(const QByteArray &j, int tp, int tl, bool *le, int *ifd, int *count)
{
    if (tl < 8) return false;
    if (j[tp] == 'I' && j[tp + 1] == 'I') *le = true;
    else if (j[tp] == 'M' && j[tp + 1] == 'M') *le = false;
    else return false;
    if (jm16(j, tp + 2, *le) != 42) return false;
    *ifd = (int)jm32(j, tp + 4, *le);
    if (*ifd < 8 || (qint64)*ifd + 2 > tl) return false;
    *count = jm16(j, tp + *ifd, *le);
    if ((qint64)*ifd + 2 + (qint64)*count * 12 + 4 > tl) return false;
    return true;
}

static int jmOrientation(const QByteArray &jpeg,int tp,int tl)
{
    bool le; int ifd, n;
    if (!jmTiffBase(jpeg, tp, tl, &le, &ifd, &n)) return 1;
    for (int i = 0; i < n; i++) {
        const int e = tp + ifd + 2 + i * 12;
        if (jm16(jpeg, e, le) == 0x0112) {
            const int type = jm16(jpeg, e + 2, le);
            const quint32 cnt = jm32(jpeg, e + 4, le);
            if (type == 3 && cnt >= 1) {
                const int v = jm16(jpeg, e + 8, le);
                return (v >= 1 && v <= 8) ? v : 1;
            }
            return 1;
        }
    }
    return 1;
}

int jpegExifOrientation(const QByteArray &jpeg)
{
    int tp,tl;
    return jmFindExif(jpeg,0,&tp,&tl) ? jmOrientation(jpeg,tp,tl) : 1;
}

static QByteArray jmMinimalExif(int orientation)
{
    QByteArray s(36, '\0');
    uchar *d = (uchar *)s.data();
    d[0]=0xFF; d[1]=0xE1; d[2]=0; d[3]=0x22;          // JPEG APP1, len 34
    memcpy(d + 4, "Exif\0\0", 6);
    d[10]='I'; d[11]='I'; d[12]=0x2A; d[13]=0; d[14]=8; d[15]=0; d[16]=0; d[17]=0;
    d[18]=1; d[19]=0;                                  // IFD0 count 1
    d[20]=0x12; d[21]=0x01; d[22]=3; d[23]=0;          // tag 0x0112, SHORT
    d[24]=1; d[25]=0; d[26]=0; d[27]=0;                // count 1
    d[28]=(uchar)(orientation & 255); d[29]=(uchar)((orientation >> 8) & 255);
    return s;
}

bool jpegSetExifOrientation(QByteArray &jpeg, int orientation)
{
    if (orientation < 1 || orientation > 8) return false;
    int seg = -1, tp = -1, tl = -1;
    const bool found = jmFindExif(jpeg, &seg, &tp, &tl);
    if (found) {
        bool le; int ifd, n;
        if (jmTiffBase(jpeg, tp, tl, &le, &ifd, &n)) {
            for (int i = 0; i < n; i++) {
                const int e = tp + ifd + 2 + i * 12;
                if (jm16(jpeg, e, le) == 0x0112) {
                    // rewrite this 12-byte entry as SHORT count 1, value=orientation
                    jmPut16(jpeg, e + 2, 3, le); jmPut32(jpeg, e + 4, 1, le);
                    jmPut16(jpeg, e + 8, orientation, le); jmPut16(jpeg, e + 10, 0, le);
                    return true;
                }
            }
            // Orientation tag missing: append a copy of IFD0 at the end of TIFF with the new entry
            if (n < 65000) {
                const int oldBlock = 2 + n * 12 + 4;
                QByteArray block = jpeg.mid(tp + ifd, oldBlock);
                jmPut16(block, 0, n + 1, le);
                QByteArray ent(12, '\0');
                jmPut16(ent, 0, 0x0112, le); jmPut16(ent, 2, 3, le); jmPut32(ent, 4, 1, le);
                jmPut16(ent, 8, orientation, le); jmPut16(ent, 10, 0, le);
                block = block.left(2 + n * 12) + ent + block.mid(2 + n * 12);
                const int pad = tl & 1;
                const int newLen = tl + 8 + pad + block.size();   // new APP1 segment length field
                if (newLen <= 65535) {
                    jmPut32(jpeg, tp + 4, (quint32)(tl + pad), le);  // TIFF header -> new IFD0
                    jmPut16(jpeg, seg + 2, newLen, false);           // JPEG length field is big-endian
                    QByteArray add; if (pad) add.append('\0');
                    add += block; jpeg.insert(tp + tl, add);
                    return true;
                }
            }
        }
    }
    // No valid Exif: replace a broken Exif APP1 with a minimal one (or insert before existing segments)
    const QByteArray mini = jmMinimalExif(orientation);
    if (found) jpeg.replace(seg, tl + 10, mini);   // whole segment: marker(2)+len(2)+Exif(6)+TIFF
    else jpeg.insert(2, mini);
    return true;
}

// 同版修订：LUT 成片属性备注。仅改 IFD0 尾部追加的元数据，不移动原 EXIF/缩略图数据。
static void jmAppend16(QByteArray &b, quint16 v, bool le)
{
    if (le) { b.append((char)(v & 255)); b.append((char)((v >> 8) & 255)); }
    else { b.append((char)((v >> 8) & 255)); b.append((char)(v & 255)); }
}
static void jmAppend32(QByteArray &b, quint32 v, bool le)
{
    if (le) { b.append((char)(v & 255)); b.append((char)((v >> 8) & 255)); b.append((char)((v >> 16) & 255)); b.append((char)((v >> 24) & 255)); }
    else { b.append((char)((v >> 24) & 255)); b.append((char)((v >> 16) & 255)); b.append((char)((v >> 8) & 255)); b.append((char)(v & 255)); }
}
static QByteArray jmMakeIfdEntry(quint16 tag, quint16 type, quint32 count, quint32 value, bool le)
{
    QByteArray e(12, '\0');
    jmPut16(e, 0, tag, le); jmPut16(e, 2, type, le); jmPut32(e, 4, count, le); jmPut32(e, 8, value, le);
    return e;
}
static QByteArray jmUtf16le(const QString &s)
{
    QByteArray b; b.reserve((s.size() + 1) * 2);
    for (int i = 0; i < s.size(); i++) { const ushort u = s.at(i).unicode(); b.append((char)(u & 255)); b.append((char)((u >> 8) & 255)); }
    b.append('\0'); b.append('\0');
    return b;
}
bool jpegSetExifLutNote(QByteArray &jpeg, const QString &lutName)
{
    QString nm = lutName.simplified();
    if (nm.size() > 80) nm = nm.left(80);
    if (nm.isEmpty()) return false;
    const QString note = QString::fromLatin1("LUT: ") + nm;
    QByteArray desc = note.toUtf8();
    if (desc.size() > 800) { int cut = 800; while (cut > 0 && (((uchar)desc[cut]) & 0xC0) == 0x80) cut--; desc = desc.left(cut); }
    desc.append('\0');
    const QByteArray u16 = jmUtf16le(note);
    if (jpeg.size() < 4 || (uchar)jpeg[0] != 0xFF || (uchar)jpeg[1] != 0xD8) return false;
    int seg = -1, tp = -1, tl = -1;
    if (!jmFindExif(jpeg, &seg, &tp, &tl)) {
        // 原片无 EXIF（或 exifO==1 且无兜底 Exif）：新建最小 IFD0(ImageDescription/XPTitle/XPComment)
        const int n = 3;
        const int dataStart = 8 + 2 + n * 12 + 4;
        QByteArray data = desc; if (data.size() & 1) data.append('\0');
        const quint32 offDesc = dataStart, offXp = dataStart + data.size();
        data += u16; if (data.size() & 1) data.append('\0');
        QByteArray tiff; tiff.append('I'); tiff.append('I'); jmAppend16(tiff, 42, true); jmAppend32(tiff, 8, true);
        jmAppend16(tiff, n, true);
        tiff += jmMakeIfdEntry(0x010E, 2, desc.size(), offDesc, true);
        tiff += jmMakeIfdEntry(0x9C9B, 1, u16.size(), offXp, true);
        tiff += jmMakeIfdEntry(0x9C9C, 1, u16.size(), offXp, true);
        jmAppend32(tiff, 0, true); tiff += data;
        const int newLen = tiff.size() + 8; if (newLen > 65535) return false;
        QByteArray sg; sg.append((char)0xFF); sg.append((char)0xE1); jmAppend16(sg, (quint16)newLen, false);
        sg += "Exif"; sg.append('\0'); sg.append('\0'); sg += tiff;
        jpeg.insert(2, sg);
        return true;
    }
    bool le = false; int ifd = 0, n = 0;
    if (!jmTiffBase(jpeg, tp, tl, &le, &ifd, &n)) return false;   // 不接坏 EXIF，原样返回 false
    if (n > 64000) return false;
    QList<QByteArray> entries;
    for (int i = 0; i < n; i++) {
        const QByteArray e = jpeg.mid(tp + ifd + 2 + i * 12, 12);
        if (e.size() != 12) return false;
        const int tag = jm16(e, 0, le);
        if (tag == 0x010E || tag == 0x9C9B || tag == 0x9C9C) continue;   // 旧描述/旧Windows标题/备注由新LUT名称替换
        entries.append(e);
    }
    // 新值统一追加在原 TIFF 数据末尾（原 IFD/ExifIFD/缩略图偏移不变）
    const int dataStart = tl + (tl & 1);
    QByteArray newData; const quint32 offDesc = dataStart;
    newData += desc; if (newData.size() & 1) newData.append('\0');
    const quint32 offXp = dataStart + newData.size();
    newData += u16; if (newData.size() & 1) newData.append('\0');
    const quint32 newIfdOff = dataStart + newData.size();
    entries.append(jmMakeIfdEntry(0x010E, 2, desc.size(), offDesc, le));
    entries.append(jmMakeIfdEntry(0x9C9B, 1, u16.size(), offXp, le));
    entries.append(jmMakeIfdEntry(0x9C9C, 1, u16.size(), offXp, le));
    // 标题/备注是BYTE数组（Windows XP元数据，UTF-16LE含NUL）；描述是ASCII/UTF-8含NUL
    for (int i = 1; i < entries.size(); i++) {
        const QByteArray e = entries[i]; int j = i - 1;
        while (j >= 0 && (quint16)jm16(entries[j], 0, le) > (quint16)jm16(e, 0, le)) { entries[j + 1] = entries[j]; --j; }
        entries[j + 1] = e;
    }
    QByteArray block; jmAppend16(block, (quint16)entries.size(), le);
    for (int i = 0; i < entries.size(); i++) block += entries[i];
    block += jpeg.mid(tp + ifd + 2 + n * 12, 4);   // 保留 next IFD 指针
    const int newTiffLen = newIfdOff + block.size();
    const int newLen = newTiffLen + 8;
    if (newLen > 65535) return false;   // APP1长度上限：失败就保照片，不写坏Exif
    QByteArray add; if (tl & 1) add.append('\0');
    add += newData; add += block;
    jpeg.insert(tp + tl, add);
    jmPut32(jpeg, tp + 4, newIfdOff, le);          // TIFF header IFD0 -> 新IFD
    jmPut16(jpeg, seg + 2, newLen, false);         // JPEG APP1 length 大端
    return true;
}

// 同版修订（用户要求“在套用LUT时注入、不要对已编码JPEG追加”）：只在小型EXIF段上构造备注。
// 合成 SOI+srcExifSeg+EOI 临时JPEG只是为了复用本文件的IFD0改写校验；全程仅几KB~几十KB，不复制大图。
bool jpegMakeExifLutNoteSegment(const QByteArray &srcExifSeg, int orientation, const QString &lutName, QByteArray *outSeg)
{
    if (!outSeg) return false;
    const QString nm = lutName.simplified();
    if (nm.isEmpty()) return false;
    QByteArray tmp; tmp.reserve(srcExifSeg.size() + 1024);
    tmp.append((char)0xFF); tmp.append((char)0xD8);
    if (!srcExifSeg.isEmpty()) tmp += srcExifSeg;
    tmp.append((char)0xFF); tmp.append((char)0xD9);
    int s0 = -1, t0 = -1, l0 = -1;
    const bool hasExif = jmFindExif(tmp, &s0, &t0, &l0);
    if (!hasExif && orientation >= 1 && orientation <= 8 && orientation != 1) jpegSetExifOrientation(tmp, orientation);   // 无Exif时先保方向
    if (!jpegSetExifLutNote(tmp, nm)) return false;
    int seg = -1, tp = -1, tl = -1;
    if (!jmFindExif(tmp, &seg, &tp, &tl)) return false;
    *outSeg = tmp.mid(seg, tl + 10);
    return true;
}

QByteArray jpegExifSegmentFromFile(const QString &path, int *orientation)
{
    if (orientation) *orientation = 1;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QByteArray();
    const QByteArray j = f.read(262144);
    f.close();
    if (orientation) *orientation = jpegExifOrientation(j);
    int seg = -1, tp = -1, tl = -1;
    if (!jmFindExif(j, &seg, &tp, &tl)) return QByteArray();
    const int total = tl + 10;   // FFE1(2)+length(2)+Exif\\0\\0(6)+TIFF(tlen)
    if (seg < 0 || total > j.size() - seg) return QByteArray();
    return j.mid(seg, total);
}

bool jpegApplyExifSegment(QByteArray &jpeg, const QByteArray &exifSeg)
{
    if (exifSeg.size() < 12 || jpeg.size() < 4) return false;
    if ((uchar)exifSeg[0] != 0xFF || (uchar)exifSeg[1] != 0xE1) return false;
    if (memcmp(exifSeg.constData() + 4, "Exif\0\0", 6) != 0) return false;
    if ((uchar)jpeg[0] != 0xFF || (uchar)jpeg[1] != 0xD8) return false;
    int seg = -1, tp = -1, tl = -1;
    if (jmFindExif(jpeg, &seg, &tp, &tl)) {
        jpeg.replace(seg, tl + 10, exifSeg);
    } else {
        jpeg.insert(2, exifSeg);
    }
    return true;
}

int jpegExifOrientationFile(const QString &path)
{
    QFile f(path);
    // Avoid the extra 16 KiB QIODevice read-ahead. Symbian retains its
    // normal read cache on a read-only file.
    if (!f.open(QIODevice::ReadOnly|QIODevice::Unbuffered)) return 1;
    JmHeader head(f);
    int tp,tl;
    return jmFindExif(head,0,&tp,&tl) ? jmOrientation(head.data,tp,tl) : 1;
}

// Check the two JPEG headers independently. Never let an embedded size
// trigger an unbounded Qt allocation or follow a second APP1/scan.
static QSize jmPreviewSize(JmHeader &head,int p,int end,int exif)
{
    const QByteArray &j=head.data;
    if (end-p<4 || !head.need(p+4) || jm16(j,p,false)!=0xffd8) return QSize();
    QSize size;
    bool quant=false,huffman=false;
    for (p+=2;p+4<=end;) {
        if (!head.need(p+4) || uchar(j[p])!=255) break;
        const int m=uchar(j[p+1]), n=jm16(j,p+2,false);
        if (n<2 || n>end-p-2 || !head.need(p+n+2)) break;
        // A refill may move the storage. Never retain b across a read.
        const uchar *b=reinterpret_cast<const uchar*>(j.constData());
        if (m==0xc0) {
            if (size.isValid() || n!=17 || b[p+4]!=8 || b[p+9]!=3) break;
            size=QSize(jm16(j,p+7,false),jm16(j,p+5,false));
        } else if (m==0xda) {
            if (size.isEmpty() || n!=12 || b[p+4]!=3 || !quant || !huffman || p+n+2>=end) break;
            if (exif>=0) return head.need(p+n+3) ? size : QSize();
            if (end-p-n-4<qint64(size.width())*size.height()/256) break;
            // Qt may silently complete a truncated JPEG. Require a single
            // entropy scan, no nested headers, and its own terminal EOI.
            for (int i=p+n+2;i<end;++i) if (b[i]==255) {
                if (++i==end) break;
                if (b[i]==217 && i+1==end) return size;
                if (b[i]!=0 && (b[i]<208 || b[i]>215)) break;
            }
            break;
        } else if (m==0xdb) quant=true;
        else if (m==0xc4) huffman=true;
        else if (m==0xe0) {
            if (n!=16 || memcmp(b+p+4,"JFIF\0",5)) break;
        } else if (!(m==0xdd && n==4) && !(m==0xe1 && p==exif)) break;
        p+=n+2;
    }
    return QSize();
}

static QImage jmCameraPreview(JmHeader &head,int orientation,int tp,int tl,const QSize &raw,qint64 bytes)
{
    const QByteArray &j=head.data;
    int ifd,count;
    bool le;
    if (!jmTiffBase(j,tp,tl,&le,&ifd,&count)) return QImage();
    if (raw.width()<1024 || raw.width()>8192 || raw.height()<640 || raw.height()>8192) return QImage();

    // Camera files have IFD0 -> ExifIFD and IFD0.next -> IFD1. The LUT
    // writer preserves the old IFD1 verbatim, even after renaming a photo.
    int dirs[3]={ifd,0,0}, ends[3], offset=0,length=0;
    bool make=false,model=false,iso=false,jpeg=false;
    QSize sensor,declared;
    for (int d=0;d<3;++d) {
        const int pos=dirs[d];
        if (pos<8 || pos>tl-2) return QImage();
        count=jm16(j,tp+pos,le);
        ends[d]=pos+6+12*count;
        if (!count || count>128 || ends[d]>tl) return QImage();
        for (int a=0;a<d;++a) if (pos<ends[a] && dirs[a]<ends[d]) return QImage();
        const int next=int(jm32(j,tp+ends[d]-4,le));
        if (!d) dirs[2]=next;
        else if (next) return QImage();
        quint16 tags[128];
        for (int i=0;i<count;++i) {
            const int e=tp+pos+2+12*i, tag=jm16(j,e,le), kind=jm16(j,e+2,le);
            for (int k=0;k<i;++k) if (tags[k]==tag) return QImage();
            tags[i]=quint16(tag);
            const quint32 n=jm32(j,e+4,le), v=jm32(j,e+8,le);
            static const uchar width[]={0,1,1,2,4,8,1,1,2,4,8,4,8};
            if (!kind || kind>12 || !n || n>quint32(tl)) return QImage();
            const int bytes=int(n)*width[kind];
            if (bytes>4 && (v<8 || qint64(v)+bytes>tl)) return QImage();
            const int val=n==1 && (kind==3 || kind==4) ? (kind==3 ? jm16(j,e+8,le) : int(v)) : -1;
            if (tag==0x010e || (tag>=0x9c9b && tag<=0x9c9f)) return QImage();
            if (tag==0x0112 && (kind!=3 || val!=orientation)) return QImage();
            if (tag==0x0131 || tag==0x010f || tag==0x0110) {
                if (d || kind!=2 || n<2 || n>64) return QImage();
                QByteArray text=j.mid(bytes>4 ? tp+int(v) : e+8,bytes);
                if (text.at(bytes-1)!=0) return QImage();
                text.chop(1); text=text.trimmed().toLower();
                if (tag==0x010f) {
                    if (make || text!="nokia") return QImage();
                    make=true;
                } else if (tag==0x0110) {
                    if (model || (text!="nokia 808 pureview" && text!="808 pureview" && text!="nokia 808")) return QImage();
                    model=true;
                } else {
                    if (text.size()<5 || text.count('.')!=2 || text.startsWith('.') ||
                        text.endsWith('.') || text.contains("..")) return QImage();
                    for (int k=0;k<text.size();++k)
                        if (text[k]!='.' && (text[k]<'0' || text[k]>'9')) return QImage();
                }
            } else if (!d && tag==0x8769) {
                if (dirs[1] || kind!=4 || val<8) return QImage();
                dirs[1]=val;
            } else if (d==1 && tag==0x8827) iso=kind==3 && val>0;
            else if (d==1 && tag==0xa002) sensor.setWidth(val);
            else if (d==1 && tag==0xa003) sensor.setHeight(val);
            else if (d==2 && tag==0x100) declared.setWidth(val);
            else if (d==2 && tag==0x101) declared.setHeight(val);
            else if (d==2 && tag==0x103) jpeg=kind==3 && val==6;
            else if (d==2 && (tag==0x201 || tag==0x202)) {
                int &field=tag==0x201 ? offset : length;
                if (field || kind!=4 || val<=0 || val>tl) return QImage();
                field=val;
            }
        }
    }
    if (!make || !model || !iso || !jpeg || sensor!=raw ||
        offset<ends[2] || length<128 || length>tl-offset) return QImage();
    for (int d=0;d<2;++d) if (offset<ends[d] && dirs[d]<offset+length) return QImage();
    const QSize thumb=jmPreviewSize(head,tp+offset,tp+offset+length,-1);
    if (thumb.width()<96 || thumb.width()>640 || thumb.height()<54 || thumb.height()>480 ||
        (declared!=QSize() && declared!=thumb) ||
        qAbs(thumb.width()*raw.height()-thumb.height()*raw.width())>raw.width()) return QImage();
    // Only a verified camera candidate warrants seeking to the real EOI.
    // Extra bytes after EOI disqualify the shortcut, never the full reader.
    if (bytes==j.size()) {
        if (jm16(j,j.size()-2,false)!=0xffd9) return QImage();
    } else if (j.size()>JmHeader::MaxBytes-2 || !jpegReadEnded(*head.file,bytes)) return QImage();
    head.file->close();
    const QImage image=QImage::fromData(reinterpret_cast<const uchar*>(j.constData()+tp+offset),length,"JPG");
    return image.size()==thumb ? jpegOrientImage(image,orientation) : QImage();
}

QImage jpegViewerPreview(const QString &path,int *orientation)
{
    if (orientation) *orientation=1;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly|QIODevice::Unbuffered)) return QImage();
    try {
        const qint64 bytes=f.size();
        if (bytes<4) return QImage();
        const int end=int(qMin<qint64>(bytes,JmHeader::MaxBytes));
        JmHeader head(f,end);
        int seg,tp,tl;
        if (!jmFindExif(head,&seg,&tp,&tl)) return QImage();
        const int o=jmOrientation(head.data,tp,tl);
        if (orientation) *orientation=o;
        // Only PCam capture names. In particular DCM_0001_LUT*.jpg must
        // never show a source-camera thumbnail as a developed photograph.
        const QString name=path.mid(qMax(path.lastIndexOf('/'),path.lastIndexOf('\\'))+1).toLower();
        if (name.size()!=12 || !name.startsWith("dcm_") || !name.endsWith(".jpg")) return QImage();
        for (int k=4;k<8;++k) if (name.at(k)<'0' || name.at(k)>'9') return QImage();
        const QSize raw=jmPreviewSize(head,0,end,seg);
        if (raw.isEmpty() || head.limit!=end || f.error()!=QFile::NoError) return QImage();
        return jmCameraPreview(head,o,tp,tl,raw,bytes);
    } catch (...) { return QImage(); }
}

bool jpegSetExifOrientationFile(const QString &path, int orientation)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QByteArray j = f.readAll(); f.close();
    if (!jpegSetExifOrientation(j, orientation)) return false;
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    const bool ok = (f.write(j) == j.size()); f.close();
    return ok;
}

QImage jpegOrientImage(const QImage &src, int orientation)
{
    if (src.isNull()) return src;
    switch (orientation) {
    case 2: return src.mirrored(true, false);
    case 3: return src.transformed(QTransform().rotate(180));
    case 4: return src.mirrored(false, true);
    case 5: return src.transformed(QTransform().rotate(90)).mirrored(true, false);
    case 6: return src.transformed(QTransform().rotate(90));
    case 7: return src.transformed(QTransform().rotate(270)).mirrored(true, false);
    case 8: return src.transformed(QTransform().rotate(270));
    default: return src;
    }
}
