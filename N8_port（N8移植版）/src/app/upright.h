// Pcam portrait layout. Camera buffers stay in landscape; all edges are pixel-aligned.
#ifndef PCAM_UPRIGHT_H
#define PCAM_UPRIGHT_H
#include <QRect>
#include <QPoint>
#include <QSize>
#include <QTransform>

// The same logical rectangles drive painting, original/effect comparison
// and both buttons. The handset can rotate without changing the image cache.
struct LutPreviewLayout {
    QRect photo, original, toggle, hint, originalHit, toggleHit;
    bool vertical;
    LutPreviewLayout(bool upright, const QSize &card)
        : vertical(card.height()>card.width()) {
        if (vertical) {
            const int mid=upright ? 191 : 202;
            // Rotate the landscape 150 / 28 / 76 layout into a column.
            // The hint sits outside the centred photo + 22 px gutter + keys.
            const int left=(upright ? 465 : 466)-(card.width()+22+34)/2;
            photo=QRect(left,mid-card.height()/2,card.width(),card.height());
            const int side=left+card.width()+22;
            toggle=QRect(side,mid-127,34,150);
            hint=QRect(side+36,mid-97,16,90);
            original=QRect(side,mid+51,34,76);
            // Extend toward the blank gutter. The hint is not a switch.
            toggleHit=toggle.adjusted(-20,-6,2,6);
            originalHit=original.adjusted(-20,-6,2,6);
        } else {
            photo=QRect(295,52,340,222);
            const int y=upright ? 282 : 296;
            original=originalHit=QRect(338,y,76,34);
            toggle=QRect(442,y,150,34);
            toggleHit=QRect(434,y-8,166,48);
            hint=QRect(442,upright?318:335,150,18);
        }
    }
};

// A separate hysteresis band for the UI. Do not switch when the handset is flat.
struct UiTilt {
    int pose, pending;
    qint64 since, last;
    UiTilt() : pose(1), pending(0), since(0), last(0) {}
    bool sample(int angle, bool flat, qint64 now) {
        const int a = qAbs(angle);
        const int next = flat ? 0 : a <= 340 ? 6 : a >= 1460 ? 8 : a >= 560 && a <= 1240 ? 1 : 0;
        if (now < last || now-last > 700) pending = 0;
        last = now;
        if (!next || next == pose) { pending = 0; return false; }
        if (pending != next) { pending = next; since = now; return false; }
        if (now-since < 280) return false;
        pose = next; pending = 0; return true;
    }
};

struct UprightUi {
    int pose, requested, sensor, mode;
    int preferred() const { return mode==1?1:mode==2?6:sensor; }
    void readMode(int value) { mode=(value>=0 && value<=2)?value:0; }
    bool mapping, touch, mouse, scheduled;
    int panelFinger;
    QPoint start, logical, focus;
    QPoint slideOffset, mouseOffset, touchOffset;
    QRect slideBody;
    // Physical rail and live camera do not move with the control strips.
    int travel;
    int shift(int span) const { return (travel * span + 72) / 144; }
    // OutQuad for page and pose motion. Keep the 192 ms deadline independent of frame count.
    static int remaining(qint64 elapsed) {
        const int ms=192;
        if (elapsed<0 || elapsed>=ms) return 0;
        const int u=ms-int(elapsed);
        return qMax(1,(144*u*u+ms*ms/2)/(ms*ms));
    }
    static int wheelRemaining(qint64 elapsed) {
        const int ms=192, span=ms+10, cube=span*span*span;
        if (elapsed<0 || elapsed>=ms) return 0;
        const int u=ms-int(elapsed);
        return qMax(1,(144*u*u*u+cube/2)/cube);
    }
    UprightUi() : pose(1), requested(1), sensor(1), mode(0), mapping(false), touch(false), mouse(false), scheduled(false), panelFinger(-1), travel(0) {}
    bool tall() const { return pose == 6 || pose == 8; }
    QTransform transform() const {
        if (pose == 6) return QTransform(0,-1,1,0,0,360);
        if (pose == 8) return QTransform(0,1,-1,0,640,0);
        return QTransform();
    }
    QPointF display(const QPointF &p) const {
        if (pose == 6) return QPointF(359-p.y(),p.x());
        if (pose == 8) return QPointF(p.y(),639-p.x());
        return p;
    }
    // uiPoint delivers display-space deltas. Recover the physical -Y component.
    int zoomDelta(const QPoint &delta) const {
        return pose==6 ? delta.x() : pose==8 ? -delta.x() : -delta.y();
    }
    bool zoomIntent(const QPoint &delta,int threshold) const {
        if (tall() && start.x()<18) return false;
        const int along=qAbs(zoomDelta(delta));
        return along>threshold && along>qAbs(tall()?delta.y():delta.x());
    }
    int barOffset() const { return pose == 8 ? 204 : 120; }
    // Both short entries stay on the edge opposite the physical shutter.
    int top() const { return pose == 8 ? 607 : 7; }
    QRect pill(int n) const { return QRect(9+176*n,top(),166,26); }
    QRect adj() const { return QRect(322,barOffset()+152,34,56); }
    static QRect compare() { return QRect(6,500,134,50); }
    static QRect choice(int n) { return QRect(6+146*((n+1)%2),500+70*((n+1)/2),134,50); }
    static QRect accept() { return QRect(296,495,60,60); }
    static QRect cancel() { return QRect(296,565,60,60); }
    static QPoint devControl(const QPoint &p, bool modal) {
        if (modal) return p + QPoint(140,-140);
        if (compare().contains(p)) return QPoint(559,37);
        for (int i=0;i<3;++i) if (choice(i).contains(p)) return QPoint(559,105+68*i);
        if (accept().contains(p)) return QPoint(521,314);
        if (cancel().contains(p)) return QPoint(599,314);
        return QPoint(640,400);
    }
    // A single offset is retained through each list drag, including travel across the preview.
    static QPoint lutPoint(const QPoint &p) {
        if (p.y()<47) {
            if (p.x()>=240) return p + QPoint(280,0);
            if (p.x()<80) return p;
            return QPoint(320,p.y());
        }
        if (p.y()<340) {
            if (p.x()<34 || p.x()>=326) return QPoint(p.x()<18?p.x():300,47);
            return p-QPoint(34,0);
        }
        if (p.y()<353) return QPoint(300,47);
        // One translation for the entire preview, including the bottom of a
        // portrait photo. Each layout accounts for its own button positions.
        return p+QPoint(285,-302);
    }
    // Map each sample directly to one of 101 steps. No accumulation at the end stops.
    static int adjustX(int x) {
        const int index=(qBound(0,x-20,320)*100+160)/320;
        return 150+(index*340+50)/100;
    }
    static QPoint adjustPoint(const QPoint &p) {
        const int index=qBound(0,(p.y()-134)/122,2);
        const int d=p.y()-(207+122*index);
        const int row=118+82*index;
        if (d>=-68 && d<-26) return QPoint(30,row);
        if (qAbs(d)<=26) return QPoint(adjustX(p.x()),row+d);
        return QPoint(540,0);
    }
    // Catch only the exposed moving edges outside the final hit boxes.
    // The shutter rail, the resting hit boxes and the focus area keep their old coordinates.
    QPoint mainEdgeOffset(const QPoint &raw) const {
        if (!travel || raw.x()>=524) return QPoint();
        const QPoint p=display(raw).toPoint();
        const int y=p.y()-(tall()?barOffset():0)-25;
        QPoint delta;
        if (p.x()<6 && p.x()+shift(48)>=6 && y>=0 && y<310 && y%54<40)
            delta=QPoint(-shift(48),0);
        else {
            const int dy=tall()?(pose==8?1:-1)*shift(28):-shift(26);
            for (int i=0;i<2;++i) {
                const QRect r=tall()?pill(i):QRect(114+212*i,1,200,26);
                if (!r.contains(p) && r.translated(0,dy).contains(p)) delta=QPoint(0,dy);
            }
        }
        return transform().map(delta)-transform().map(QPoint());
    }
    QPoint mainPoint(const QPoint &p, const QPoint &raw) const {
        if (raw.x()>=526) return raw;
        for (int i=0;i<2;++i)
            if (pill(i).adjusted(-3,-2,3,2).contains(p)) return QPoint(214+212*i,14);
        if (adj().adjusted(-6,-14,6,14).contains(p)) return QPoint(320,339);
        const QPoint row=p-QPoint(0,barOffset());
        if (row.x()>=6 && row.x()<62 && row.y()>=25 && row.y()<335) return row;
        return QPoint(320,180); // Focus is taken from the physical camera coordinate.
    }
};
#endif
