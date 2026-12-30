#ifndef PCAM_LUTBACKDROP_P_H
#define PCAM_LUTBACKDROP_P_H
#include <QPainter>
#include <QImage>
#include <QString>

// Physical, opaque 640x360 backing only. No references to source photos, LUT
// data, widgets or asynchronous jobs. First use and changing effects paint
// directly. A repeated state earns one raster in the device's native depth.
class PcamLutBackdrop {
    Q_DISABLE_COPY(PcamLutBackdrop)
public:
    struct Key {
        int pose,flags;
        QRect photo;
        qint64 source;
        QString caption;
        Key(int p=0,int f=0,QRect r=QRect(),qint64 s=0,const QString &c=QString())
            :pose(p),flags(f),photo(r),source(s),caption(c){}
        bool same(const Key &k) const {
            return pose==k.pose && flags==k.flags && photo==k.photo &&
                   source==k.source && caption==k.caption;
        }
    };
    PcamLutBackdrop():depth(0),ready(false){}
    void release(){ raster=QImage(); key=Key(); depth=0; ready=false; }
    bool replay(QPainter &target,QPainter &layer,const Key &current,const QTransform &expected){
        if (!target.isActive() || target.worldTransform()!=expected ||
            target.opacity()!=qreal(1) || target.compositionMode()!=QPainter::CompositionMode_SourceOver)
            return false;
        const int bits=target.device()->depth();
        if (bits!=16 && bits!=32) return false;
        if (!key.same(current) || depth!=bits) {
            key=current; depth=bits; ready=false;
            return false;
        }
        if (ready) { blit(target); return true; }
        const QImage::Format fmt=depth==16?QImage::Format_RGB16:QImage::Format_RGB32;
        if (raster.format()!=fmt) {
            raster=QImage();
            raster=QImage(640,360,fmt);
        }
        if (raster.isNull() || !layer.begin(&raster)) return false;
        layer.setWorldTransform(expected);
        return false;
    }
    void finish(QPainter &target,QPainter &layer,bool complete){
        ready=layer.end() && complete;
        blit(target);
    }
private:
    void blit(QPainter &target) const {
        target.save(); target.setWorldTransform(QTransform());
        target.drawImage(0,0,raster);
        target.restore();
    }
    QImage raster;
    Key key;
    int depth;
    bool ready;
};
#endif
