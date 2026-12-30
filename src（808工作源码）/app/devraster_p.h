#ifndef PCAM_DEVRASTER_P_H
#define PCAM_DEVRASTER_P_H

#include <QImage>
#include <QPainter>

#ifdef Q_OS_SYMBIAN
#include "galleryphoto_p.h"
#endif

// One stable screen raster. Keep no reference to the full source.
class DevPhotoRaster {
    qint64 input, output;
    int view, bits, rows;
    QRect coverage;
    QImage held;
public:
    DevPhotoRaster() : input(0), output(0), view(0), bits(0), rows(0) {}
    void forget() { input=output=0; rows=0; held=QImage(); }
    // While the zoom sampler needs scratch, park the existing 1x image.
    // A return still has to match the source, pose, depth and coverage.
    void hold(QImage &scratch, const QImage &photo, int pose) {
        if (view!=pose) { forget(); return; }
        // Keep the canvas across a compare tap at rest. Its old key stays
        // intact until prepare() repaints it or draw() rejects the mismatch.
        if (!held.isNull()) return;
        if (input!=photo.cacheKey()) { forget(); return; }
        if (!output || scratch.isNull() || scratch.cacheKey()!=output) { forget(); return; }
#ifdef Q_OS_SYMBIAN
        if (PcamResources::cachePressure() || !PcamPhotoPixels::room(PcamResources::reserve(20)+1048576)) {
            forget(); return;
        }
#endif
        held=scratch;
        scratch=QImage();
    }

    // A compare tap while returning invalidates the parked 1x image.
    // Reuse only that canvas, finishing any remaining rows at 1x.
    void prepare(QPainter &p,const QImage &photo,const QRect &area,int pose) {
        if (held.isNull() || (input==photo.cacheKey() && !rows) || view!=pose ||
            bits!=p.device()->depth() || p.testRenderHint(QPainter::Antialiasing) ||
            photo.format()!=QImage::Format_RGB32 || !held.isDetached() ||
            (area.width()>=area.height() && photo.height()>photo.width())) return;
        QSize size=photo.size();
        size.scale(area.size(),Qt::KeepAspectRatio);
        if (size!=coverage.size()) return;
        // The first frame also repaints the compare button and controls.
        if (input!=photo.cacheKey()) { input=photo.cacheKey(); rows=0; }
        if (!render(p,held,photo,coverage,96)) forget();
    }

    bool draw(QPainter &p, QImage &scratch, const QImage &photo, const QRect &area, int pose, QSize &fit)
    {
        const int depth=p.device()->depth();
        if (photo.format()!=QImage::Format_RGB32 || (depth!=16 && depth!=32) ||
            p.testRenderHint(QPainter::Antialiasing)) {
            forget(); return false;
        }
        const qint64 key=photo.cacheKey();
        const bool rotate=area.width()>=area.height() && photo.height()>photo.width();
        QSize size=photo.size();
        if (rotate) size.transpose();
        size.scale(area.size(),Qt::KeepAspectRatio);
        if (size.isEmpty() || (!rotate && size==photo.size())) return false;
        const QRect dr(area.left()+(area.width()-size.width())/2,
                       area.top()+(area.height()-size.height())/2,size.width(),size.height());
        QRect visible=dr;
        if (p.hasClipping()) {
            // Raster sampling can restart at a clip boundary with a different
            // fixed-point phase. Reproduce the same clip for marquee updates.
            const QRegion clip=p.clipRegion();
            if (clip.rectCount()!=1) return false;
            visible=dr.intersected(clip.boundingRect());
            if (visible.isEmpty()) { fit=size; return true; }
        }
        const QRect glass=p.worldTransform().mapRect(visible);
        if (!QRect(0,0,640,360).contains(glass)) return false;
        if (input!=key || view!=pose || bits!=depth || coverage!=visible) {
            // Partial HUD updates must not evict a complete 1x frame.
            if (visible!=dr) return false;
            input=key; view=pose; bits=depth; output=0; rows=0; coverage=visible;
            held=QImage();
        } else if (!held.isNull()) {
            scratch=held; held=QImage();
        }
        const bool cached=output && !scratch.isNull() && output==scratch.cacheKey();
        if (!cached) rows=0;
        if (!cached || rows) {
            // Preserve physical pixel coordinates. Scaling first and rotating later
            // changes Qt 4's bilinear rounding, particularly on 16:9 content.
            const QImage::Format fmt=depth==16 ? QImage::Format_RGB16 : QImage::Format_RGB32;
            if (scratch.size()!=QSize(640,360) || scratch.format()!=fmt || !scratch.isDetached()) {
                rows=0; scratch=QImage();
                try { scratch=QImage(640,360,fmt); } catch (...) { return false; }
                if (scratch.isNull()) return false;
            }
            QImage src=rotate ? photo.transformed(QTransform().rotate(-90)) : photo;
            if (src.isNull()) return false;
            if (!render(p,scratch,src,dr,0)) { forget(); return false; }
        }
        p.save();
        p.setWorldTransform(QTransform());
        p.drawImage(glass.topLeft(),scratch,glass);
        p.restore();
        const QColor edge(255,255,255,110);
        p.fillRect(QRect(dr.left(),dr.top(),dr.width(),1),edge);
        p.fillRect(QRect(dr.left(),dr.bottom(),dr.width(),1),edge);
        p.fillRect(QRect(dr.left(),dr.top(),1,dr.height()),edge);
        p.fillRect(QRect(dr.right(),dr.top(),1,dr.height()),edge);
        fit=size;
        return true;
    }
private:
    bool render(QPainter &p,QImage &canvas,const QImage &src,const QRect &dr,int limit) {
        // Always start at the leftmost physical pixel. Clipping a logical
        // row in portrait changes Qt 4's fixed-point interpolation phase.
        const QTransform world=p.worldTransform();
        const QRect glass=world.mapRect(dr);
        const int next=limit ? qMin(rows+limit,glass.height()) : glass.height();
        const QRect band(glass.left(),glass.top()+rows,glass.width(),next-rows);
        const QRect part=world.inverted().mapRect(band);
        QPainter layer(&canvas);
        if (!layer.isActive()) return false;
        layer.setWorldTransform(world);
        layer.setClipRect(part);
        layer.fillRect(part,QColor(10,10,10));
        layer.setRenderHint(QPainter::SmoothPixmapTransform,true);
        layer.drawImage(dr,src);
        if (!layer.end()) return false;
        output=canvas.cacheKey();
        rows=next==glass.height()?0:next;
        return true;
    }
};
#endif
