#ifndef PCAM_DEVFADE_P_H
#define PCAM_DEVFADE_P_H
#include <QPainter>
#include <QImage>
#ifdef Q_OS_SYMBIAN
#include <hal.h>
#endif

// GUI-only. Cache two display-sized endpoints for a slow negative-to-positive
// transition. Never a source for pinch, an edit, saved output or the final frame.
class PcamFadePair {
    Q_DISABLE_COPY(PcamFadePair)
    qint64 a,b,observedFrom,observedTo;
    int previous,late;
    QSize shape;
    bool failed;
    QImage first,last;
    // Qt 4 raster, RGB32 downsampling. 16.16 pixel centres and sixteen
    // weights per axis, with a single truncation after both interpolations.
    // Packed red/blue never cross lanes (255 * 16 * 16 < 65536).
    static void shrink(QImage &dst,const QImage &src) {
        const int w=dst.width(), h=dst.height();
        // Match the one-unit sampling bias of Qt's raster engine, including
        // exact half-pixels on odd-sized fits.
        QTransform scale,offset;
        scale.scale(qreal(w)/src.width(),qreal(h)/src.height());
        offset.translate(1.0/65536,1.0/65536);
        const QTransform inv=(offset*scale).inverted();
        const int step=int(inv.m11()*65536);
        const int left=int((inv.m11()*qreal(.5)+inv.dx())*65536)-32768;
        for (int y=0;y<h;++y) {
            const int fy=int(((y+qreal(.5))*inv.m22()+inv.dy())*65536)-32768;
            const QRgb *a=(const QRgb*)src.constScanLine(fy>>16);
            const QRgb *b=(const QRgb*)src.constScanLine((fy>>16)+1);
            QRgb *d=(QRgb*)dst.scanLine(y);
            const unsigned v=(fy>>12)&15;
            int fx=left;
            for (int x=0;x<w;++x,fx+=step) {
                const int i=fx>>16;
                const unsigned u=(fx>>12)&15;
                const unsigned p=a[i], q=a[i+1], r=b[i], s=b[i+1];
                const unsigned rb=0xff00ffu, g=0xff00u;
                const unsigned hi=(p&rb)*(16-u)+(q&rb)*u, lo=(r&rb)*(16-u)+(s&rb)*u;
                const unsigned gh=(p&g)*(16-u)+(q&g)*u, gl=(r&g)*(16-u)+(s&g)*u;
                d[x]=0xff000000u | (((hi*(16-v)+lo*v)>>8)&rb) | (((gh*(16-v)+gl*v)>>8)&g);
            }
        }
    }
    static bool raster(QImage &dst,const QImage &src,const QSize &fit) {
        dst=QImage(fit,QImage::Format_RGB32);
        if (dst.isNull()) return false;
        if (src.width()>fit.width() && src.height()>fit.height() &&
            src.width()<=1024 && src.height()<=1024 && fit.width()>=16 && fit.height()>=16) {
            shrink(dst,src); return true;
        }
        QPainter p(&dst);
        if (!p.isActive()) return false;
        p.setRenderHint(QPainter::SmoothPixmapTransform,true);
        p.drawImage(dst.rect(),src);
        return p.end();
    }
    static bool room() {
#ifdef Q_OS_SYMBIAN
        TInt ram=0;
        return HAL::Get(HALData::EMemoryRAMFree,ram)==KErrNone && ram>=48*1048576;
#else
        return true;
#endif
    }
public:
    PcamFadePair():a(0),b(0),observedFrom(0),observedTo(0),previous(-1),late(0),failed(false){}
    // A negative may arrive a few paints before its matching graded preview.
    // Prepare just this endpoint during the wait, once per image and size.
    void prime(const QImage &left,const QSize &fit) {
        if (a==left.cacheKey() && shape==fit && !b) return;
        clear();
        if (left.format()!=QImage::Format_RGB32 || fit.isEmpty() ||
            fit.width()>480 || fit.height()>360 || left.byteCount()<fit.width()*fit.height()*6) return;
        a=left.cacheKey(); shape=fit;
        failed=!room() || !raster(first,left,fit);
    }
    bool behind(const QImage &from,const QImage &to,int elapsed) {
        const bool same=from.cacheKey()==observedFrom && to.cacheKey()==observedTo && elapsed>=previous;
        const bool primed=a && !b && !failed && a==from.cacheKey();
        if (!same) {
            if (!primed) clear();
            observedFrom=from.cacheKey(); observedTo=to.cacheKey();
        }
        // One slow event (e.g. a button press) is not sustained pressure.
        late=same && elapsed-previous>=42 ? qMin(2,late+1) : 0;
        const bool expensive=primed || (same && (late>=2 || (a && b)));
        previous=elapsed;
        return expensive;
    }
    void clear() {
        if (previous<0 && !failed && !a) return;
        previous=-1; late=0; observedFrom=observedTo=0;
        a=b=0; failed=false; first=QImage(); last=QImage();
    }
    const QImage &start() const { return first; }
    const QImage &end() const { return last; }
    bool prepare(const QImage &left,const QImage &right,QSize fit,int remaining,QImage &scratch) {
        if (left.isNull() || left.size()!=right.size() || left.format()!=QImage::Format_RGB32 ||
            right.format()!=QImage::Format_RGB32 || fit.isEmpty() ||
            fit.width()>480 || fit.height()>480 || fit.width()*fit.height()>480*360 ||
            left.byteCount()<fit.width()*fit.height()*6) return false;
        if (a==left.cacheKey() && b==right.cacheKey() && shape==fit) return !failed;
        if (remaining<360) return false;
        if (failed || a!=left.cacheKey() || shape!=fit) first=QImage();
        last=QImage();
        a=left.cacheKey(); b=right.cacheKey(); shape=fit; failed=true;
        if (!room()) { first=QImage(); return false; }
        // Retire the large blend buffer first. Never hold both working sets.
        scratch=QImage();
        if ((first.isNull() && !raster(first,left,fit)) || !raster(last,right,fit)) {
            first=QImage(); last=QImage(); return false;
        }
        failed=false; return true;
    }
};
#endif
