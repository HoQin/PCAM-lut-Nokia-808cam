#ifndef PCAM_DEVVIEWPORT_P_H
#define PCAM_DEVVIEWPORT_P_H
#include <QImage>
#include <QPainter>

// Sample only the visible window. The painter sees a GUI-owned, unscaled tile,
// never a fractional crop of a frame also being used by the encoder. No image
// or raw pointer escapes this call. Source and destination must be independent.
class PcamDevViewport {
    struct Axis {
        int n, step;
        void flip(const QRgb *&origin) { origin+=(n-1)*step;step=-step; }
    };
    struct Span { int a, b; unsigned frac; };
    static inline QRgb mix(QRgb a,QRgb b,unsigned f) {
        const unsigned m=0xff00ffu, g=256-f;
        return 0xff000000u | ((((a&m)*g+(b&m)*f)>>8)&m) |
               ((((a>>8&255)*g+(b>>8&255)*f))&0xff00u);
    }
    static inline Span sample(const Axis &axis,int x,qreal left,qreal span,bool move) {
        const qreal v=(x+0.5-left)*axis.n/span-(move ? 0.0 : 0.5);
        const qreal clamped=qBound(qreal(0),v,qreal(axis.n-1));
        const int a=int(clamped);
        Span s={a*axis.step,qMin(axis.n-1,a+1)*axis.step,unsigned((clamped-a)*256)};
        return s;
    }
    // For movement keep the same centre samples, but walk the original
    // in storage order. A 90 degree device turn and an EXIF turn can
    // cancel. In that case read and write contiguous scanlines directly.
    static bool motion(QPainter &p,const QRgb *origin,const Axis &u,const Axis &v,
                       const QRect &clip,int x,int y,qreal left,qreal top,qreal w,qreal h) {
        const QTransform map=p.worldTransform();
        const int turn=map==QTransform(0,-1,1,0,0,360) ? -1 : map==QTransform(0,1,-1,0,640,0) ? 1 : 0;
        const bool reverse=map==QTransform(-1,0,0,-1,640,360);
        if (!turn && !reverse && !map.isIdentity()) return false;
        const QRect box=map.mapRect(clip);
        const int width=box.width(),height=box.height();
        int xs[480],ys[480];
        int *col=turn ? ys:xs,*row=turn ? xs:ys;
        for (int i=0;i<clip.width();++i)
            col[reverse ? width-1-i : turn<0 ? height-1-i:i]=sample(u,x+i,left,w,true).a;
        for (int j=0;j<clip.height();++j)
            row[reverse ? height-1-j : turn>0 ? width-1-j:j]=sample(v,y+j,top,h,true).a;
        const bool transpose=qAbs(turn?v.step:u.step)!=1;
        const int extent=transpose?width:height,lines=qMin(extent,16);
        QImage band;
        try { band=QImage(transpose?lines:width,transpose?height:lines,QImage::Format_RGB32); }
        catch (...) { return false; }
        if (band.isNull()) return false;
        if (turn || reverse) { p.save(); p.setWorldTransform(QTransform()); }
        for (int base=0;base<extent;base+=lines) {
            QRgb *dst=band.isDetached()?reinterpret_cast<QRgb*>(band.bits()):0;
            if (!dst) { if (turn || reverse) p.restore(); return false; }
            const int count=qMin(lines,extent-base);
            if (transpose) {
                for (int i=0;i<count;++i) {
                    const QRgb *src=origin+xs[base+i];
                    for (int j=0;j<height;++j) dst[j*lines+i]=src[ys[j]];
                }
                p.drawImage(box.topLeft()+QPoint(base,0),band,QRect(0,0,count,height));
            } else {
                for (int j=0;j<count;++j) {
                    const QRgb *src=origin+ys[base+j];
                    for (int i=0;i<width;++i) dst[i]=src[xs[i]];
                    dst+=width;
                }
                p.drawImage(box.topLeft()+QPoint(0,base),band,QRect(0,0,width,count));
            }
        }
        if (turn || reverse) p.restore();
        return true;
    }
public:
    static bool draw(QPainter &p,QImage &scratch,const QImage &source,const QRect &area,
                     const QSize &fit,const QPointF &pan,qreal zoom,bool moving,int orientation) {
        if (source.isNull() || source.format()!=QImage::Format_RGB32 || source.width()>16384 ||
            source.height()>16384 || source.bytesPerLine()<4*source.width() ||
            source.bytesPerLine()>131072 || area.isEmpty() || area.width()>480 || area.height()>480 ||
            fit.isEmpty() || fit.width()>480 || fit.height()>480 ||
            !(zoom>=0.89 && zoom<=10.51 && qAbs(pan.x())<6000 && qAbs(pan.y())<6000)) return false;
        const QRgb *origin=reinterpret_cast<const QRgb*>(source.constBits());
        if (!origin || (!scratch.isNull() && scratch.constBits()==source.constBits())) return false;
        Axis u={source.width(),1},v={source.height(),source.bytesPerLine()/4};
        if (orientation>=5 && orientation<=8) qSwap(u,v);
        if (orientation==2 || orientation==3 || orientation==6 || orientation==7) u.flip(origin);
        if (orientation==3 || orientation==4 || orientation==7 || orientation==8) v.flip(origin);
        if (area.width()>=area.height() && v.n>u.n) {u.flip(origin);qSwap(u,v);}
        const qreal w=fit.width()*zoom,h=fit.height()*zoom;
        const qreal left=(area.width()-w)*0.5+pan.x(),top=(area.height()-h)*0.5+pan.y();
        const int x=qMax(0,qRound(left)),y=qMax(0,qRound(top));
        const int cols=qMin(area.width(),qRound(left+w))-x;
        const int rows=qMin(area.height(),qRound(top+h))-y;
        if (cols<=0 || rows<=0) return true;
        if (moving && (!p.worldTransform().isIdentity() || qAbs(u.step)!=1) &&
            motion(p,origin,u,v,QRect(area.topLeft()+QPoint(x,y),QSize(cols,rows)),x,y,left,top,w,h)) return true;
        // Reuse the existing 1x/fade buffer. At most 480*360*4 bytes on either pose.
        if (scratch.size()!=area.size() || scratch.format()!=QImage::Format_RGB32 || !scratch.isDetached()) {
            scratch=QImage();
            try { scratch=QImage(area.size(),QImage::Format_RGB32); } catch (...) { return false; }
        }
        if (scratch.isNull()) return false;
        QRgb *out=reinterpret_cast<QRgb*>(scratch.bits());
        if (!out) return false;
        const int stride=scratch.bytesPerLine()/4;
        Span xs[480];
        for (int i=0;i<cols;++i) xs[i]=sample(u,x+i,left,w,moving);
        for (int j=0;j<rows;++j) {
            const Span yy=sample(v,y+j,top,h,moving);
            const QRgb *r0=origin+yy.a,*r1=origin+yy.b;
            if (moving) {
                for (int i=0;i<cols;++i) out[i]=r0[xs[i].a];
            } else {
                for (int i=0;i<cols;++i) {
                    const Span &xx=xs[i];
                    out[i]=mix(mix(r0[xx.a],r0[xx.b],xx.frac),mix(r1[xx.a],r1[xx.b],xx.frac),yy.frac);
                }
            }
            out+=stride;
        }
        p.drawImage(area.topLeft()+QPoint(x,y),scratch,QRect(0,0,cols,rows));
        return true;
    }
};
#endif
