// Pcam portrait layout. Camera buffers stay in landscape; all edges are pixel-aligned.
#ifndef PCAM_UPRIGHT_H
#define PCAM_UPRIGHT_H
#include <QRect>
#include <QPoint>
#include <QSize>
#include <QTransform>
#include <QImage>
#include <QTouchEvent>
#include <QScopedPointer>
#include <QDateTime>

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
        const int next = flat ? 0 : a <= 340 ? 6 : a >= 1460 ? 8 : a >= 560 && a <= 1240 ? (angle<0 ? 3 : 1) : 0;
        if (now < last || now-last > 700) pending = 0;
        last = now;
        if (!next || next == pose) { pending = 0; return false; }
        if (pending != next) { pending = next; since = now; return false; }
        if (now-since < 280) return false;
        pose = next; pending = 0; return true;
    }
};

// Observe edges only. WSERV can end a contact before Qt retires the ID.
// An orphaned release must never qualify another contact for a button.
struct PcamNativeRelease {
    enum Phase { Down, Drag, End };
    enum { Slots=8 }; // TAdvancedPointerEvent::EMaximumWServNumberOfPointers
    PcamNativeRelease() { reset(); }
    void reset() {
        active=ended=0;
        for (int i=0;i<Slots;++i) started[i]=0;
    }
    // The native Down already arrived before this Qt TouchBegin.
    void beginQt() { ended=0; }
    void refresh(int id) {
        if (valid(id)) ended&=~(1u<<id);
    }
    bool retired(int id) const { return valid(id) && (ended&(1u<<id)); }
    void observe(int id,Phase phase,qint64 stamp) {
        if (!valid(id)) return;
        const unsigned bit=1u<<id;
        if (phase==End) {
            if (!(active&bit) || (stamp && started[id] && stamp<started[id])) return;
            active&=~bit;
            ended|=bit;
        } else {
            ended&=~bit;
            if (phase==Down) { active|=bit; started[id]=stamp; }
        }
    }
private:
    static bool valid(int id) { return id>=0 && id<Slots; }
    unsigned active,ended;
    qint64 started[Slots];
};

// Qt on S60 may append an old Stationary point to every new contact.
// In that case both edges are TouchUpdate. Keep the real IDs so an
// intentionally fixed first finger can still anchor a normal pinch.
class PcamTouchContacts {
    typedef QTouchEvent::TouchPoint Point;
    int a,b,ignored,anchor,other,quiet,restored;
    bool local,unsafe,revived;
    qreal excursion;
    QPointF fixed,down,origin;
    QPoint echoAt;
    qint64 echoMs;
    // Qt may synthesize the mouse for a different ID than the first point
    // in a release batch. Store only physical release positions for one pair.
    int peerCount;
    QPoint peerAt[PcamNativeRelease::Slots];
    qint64 peerMs;
    void notePeers(const QTouchEvent &ev) {
        if (ev.type()==QEvent::TouchBegin || (ev.touchPointStates()&Qt::TouchPointPressed)) peerCount=0;
        const QList<Point> &pts=ev.touchPoints();
        if (pts.size()<2 || !(ev.touchPointStates()&Qt::TouchPointReleased)) return;
        peerCount=0;
        for (int i=0;i<pts.size() && peerCount<PcamNativeRelease::Slots;++i)
            if (pts.at(i).state()==Qt::TouchPointReleased)
                peerAt[peerCount++]=pts.at(i).pos().toPoint();
        peerMs=QDateTime::currentMSecsSinceEpoch();
    }
    bool owns(int id) const { return id>=0 && (id==a || id==b); }
    void clearTrial() { anchor=other=-1;quiet=0;excursion=0; }
public:
    PcamNativeRelease native;
    PcamTouchContacts() : echoMs(-1),peerCount(0),peerMs(-1) { reset(); }
    // A whole synthesized pair can trail the native end, even after
    // that end selected another row. A mirrored panel contact can
    // differ by a pixel per axis after Qt rounds its coordinates.
    bool mouseEcho(QPoint p,qint64 now,int tolerance=0) {
        if (echoMs<0 && !peerCount) return false;
        const qint64 dt=now-echoMs;
        // A split lift can produce the mouse just after the last finger.
        // Only join release batches which themselves fit the same 24 ms.
        const bool recent=dt>=0 && dt<=24;
        const qint64 age=(recent ? echoMs : now)-peerMs;
        echoMs=-1;
        const int n=peerCount;
        peerCount=0;
        if (age>=0 && age<=24)
            for (int i=0;i<n;++i) if ((p-peerAt[i]).manhattanLength()<=tolerance) return true;
        if (!recent) return false;
        return (p-echoAt).manhattanLength()<=tolerance ||
               ((!n || (age>=0 && age<=24)) && (p-origin.toPoint()).manhattanLength()<=tolerance);
    }
    // Cancellation may have cleared the active ID before its late tail.
    void interruptedEnd(const QTouchEvent &end) {
        if (end.touchPoints().isEmpty()) return;
        origin=end.touchPoints().first().pos();
        echoAt=origin.toPoint();
        echoMs=QDateTime::currentMSecsSinceEpoch();
    }
    void reset(bool fresh=false) {
        a=b=ignored=restored=-1;local=unsafe=revived=false;clearTrial();
        if (fresh) native.beginQt(); else native.reset();
    }
    bool repairing() const { return restored>=0; }
    bool actionUnsafe() const { return unsafe; }
    int excluded() const { return ignored; }
    // After a pinch the stationary point may be a real anchor. A new
    // tap may navigate, never commit. If the grip actually moves, give
    // both zoom handlers the original spacing before the first delta.
    QTouchEvent *resumeGrip(const QTouchEvent &ev) {
        if (!local || restored<0 || ignored<0 || native.retired(ignored) ||
            ev.type()!=QEvent::TouchUpdate) return 0;
        const QList<Point> &p=ev.touchPoints();
        if (p.size()!=2) return 0;
        const int i=p.at(0).id()==ignored ? 0 : 1;
        Point held=p.at(i),fresh=p.at(1-i);
        if (held.id()!=ignored || fresh.id()!=restored ||
            (held.state()!=Qt::TouchPointStationary && held.state()!=Qt::TouchPointMoved) ||
            fresh.state()==Qt::TouchPointPressed ||
            (held.pos()==fixed && (fresh.pos()-origin).manhattanLength()<=16)) return 0;
        held.setState(Qt::TouchPointStationary);held.setPos(fixed);
        fresh.setState(Qt::TouchPointPressed);fresh.setPos(origin);
        a=ignored;b=ignored=restored=-1;clearTrial();
        QList<Point> pair;pair<<held<<fresh;
        QTouchEvent *start=new QTouchEvent(QEvent::TouchUpdate,ev.deviceType(),ev.modifiers(),
            Qt::TouchPointStationary|Qt::TouchPointPressed,pair);
        start->setWidget(ev.widget());
        return start;
    }
    // Map the physical stream once before any page or rotation sees it.
    // The replacement is owned by the caller only for the current dispatch.
    enum Result { Pass, Drop, Changed, NewStroke, Reclaimed };
    Result route(QTouchEvent *raw,QScopedPointer<QTouchEvent> &mapped,bool single=false,bool button=true) {
        QList<Point> clean;
        // An invalid native end must not gain a second chance via its
        // synthetic mouse copy. Do not import a previous page's press.
        // A coalesced or incomplete update can retire the ID before the
        // real end. Still suppress its late, synthetic mouse pair.
        const bool ownEnd=single && raw->type()==QEvent::TouchEnd;
        notePeers(*raw);
        const int kind=filter(*raw,clean);
        // Even an ordinary release can be followed by a complete mouse
        // pair on a different row, or after the header has moved back in.
        if (single && raw->type()==QEvent::TouchBegin)
            origin=raw->touchPoints().isEmpty() ? QPointF(-1,-1) : raw->touchPoints().first().pos();
        if ((kind==QEvent::TouchEnd && clean.size()==1) ||
            (!kind && ownEnd)) {
            echoAt=kind ? clean.first().pos().toPoint() :
                (raw->touchPoints().isEmpty() ? origin : raw->touchPoints().first().pos()).toPoint();
            echoMs=QDateTime::currentMSecsSinceEpoch();
            // A coalesced drag may end back on Delete or Save. Only a
            // matching physical history can veto a button, never arm it.
            const QList<Point> &points=kind ? clean : raw->touchPoints();
            if (button && points.size()==1 && points.first().state()==Qt::TouchPointReleased) {
                const Point &pt=points.first();
                const QPoint start=pt.startScreenPos().toPoint(), last=pt.lastScreenPos().toPoint();
                const QPoint end=pt.screenPos().toPoint();
                const QRect screen(0,0,640,360);
                if (!start.isNull() && !last.isNull() && !end.isNull() &&
                    screen.contains(start) && screen.contains(last) && screen.contains(end) &&
                    (start-origin.toPoint()).manhattanLength()<=2 && (end-echoAt).manhattanLength()<=2 &&
                    (last-start).manhattanLength()>16) unsafe=true;
            }
        }
        if (!kind) return revived ? Reclaimed : Pass;
        raw->accept();
        if (kind<0) return Drop;
        Qt::TouchPointStates states;
        for (int i=0;i<clean.size();++i) states|=clean.at(i).state();
        mapped.reset(new QTouchEvent(QEvent::Type(kind),raw->deviceType(),raw->modifiers(),states,clean));
        mapped->setWidget(raw->widget());
        return kind==QEvent::TouchBegin ? NewStroke : Changed;
    }
private:
    // 0 passes the unmodified event. Negative consumes an orphan's own tail.
    int filter(const QTouchEvent &ev,QList<Point> &out) {
        const QList<Point> &pts=ev.touchPoints();
        const bool begin=ev.type()==QEvent::TouchBegin;
        revived=false;
        if (begin || pts.isEmpty()) { reset(begin && !pts.isEmpty()); echoMs=-1; }
        int held=-1,fresh=-1,old=-1,released=-1,nh=0,nf=0,nm=0;
        for (int i=0;i<pts.size();++i) {
            const Point &pt=pts.at(i);
            if (pt.id()<0) { reset(); return 0; }
            if (pt.state()==Qt::TouchPointPressed || pt.state()==Qt::TouchPointMoved)
                native.refresh(pt.id());
            if (pt.id()==ignored) old=i;
            switch (pt.state()) {
            case Qt::TouchPointStationary: held=i;++nh;break;
            case Qt::TouchPointPressed: fresh=i;++nf;break;
            case Qt::TouchPointMoved: ++nm;break;
            case Qt::TouchPointReleased: released=i;break;
            default: reset();return 0;
            }
        }
        if (old>=0 && (pts.at(old).state()==Qt::TouchPointPressed ||
                       pts.at(old).state()==Qt::TouchPointMoved)) {
            // A real finger reclaimed the supposedly stale ID. It may pan
            // or pinch, but cannot inherit the other finger's button press.
            revived=unsafe=true;
            ignored=old=restored=-1;clearTrial();
        }
        // A single jitter update from finger B is still part of the trial.
        // The anchor itself must stay stationary. Crossing the tolerance once
        // cancels the evidence even when the release returns to the origin.
        const bool tracking=other>=0 && nm==1 && pts.size()==2;
        if (!begin && !revived && ignored<0 && restored<0 && nh==1 && (!nm || tracking) && pts.size()<=3) {
            const Point &p=pts.at(held);
            if (anchor!=p.id() || fixed!=p.pos()) clearTrial();
            const bool tail=other<0 && excursion>16 && pts.size()==2 && nf==1;
            const bool ended=native.retired(p.id());
            if (nf && (!owns(p.id()) || quiet>=2 || tail || ended)) {
                local=owns(p.id()) && !ended;fixed=p.pos();
                ignored=p.id();old=held;clearTrial();
            } else if (pts.size()==2 && nf==1 && p.id()!=pts.at(fresh).id()) {
                anchor=p.id();fixed=p.pos();other=pts.at(fresh).id();down=pts.at(fresh).pos();
                excursion=0;
            } else if (pts.size()==2 && other>=0 && pts.at(1-held).id()==other) {
                excursion=qMax(excursion,(pts.at(1-held).pos()-down).manhattanLength());
                if (released>=0) {
                    quiet=excursion<=4 ? quiet+1 : 0;
                    other=-1;
                }
            } else if (pts.size()!=1) clearTrial();
        } else clearTrial();
        // S60 sometimes omits the stationary ID from a lone release update.
        const bool filtered=old>=0 || restored>=0;
        if (old>=0 && pts.at(old).state()==Qt::TouchPointReleased) ignored=-1;
        if (old>=0 && pts.at(old).pos()!=fixed) unsafe=local=true;
        // An End is evidence about the old point only. Never convert it
        // into a Qt release, or commit a press already in progress.
        const bool retired=old>=0 && native.retired(ignored) && nf==1 &&
            pts.at(old).state()==Qt::TouchPointStationary && pts.at(old).pos()==fixed;
        if (retired) local=false;
        const bool active=a>=0 && !(retired && a==ignored && b<0);
        int first=-1,second=-1;
        bool lifted=false;
        for (int i=0;i<pts.size();++i) {
            if (i==old) continue;
            const Point &pt=pts.at(i);
            if (pt.state()==Qt::TouchPointReleased) {
                if (owns(pt.id())) lifted=true;
                else if (filtered) { unsafe=true; continue; }
            } else if (begin || pt.state()==Qt::TouchPointPressed || owns(pt.id()) ||
                       pt.state()==Qt::TouchPointMoved) {
                if (first<0) first=pt.id(); else second=pt.id();
            }
            if (filtered) out.append(pt);
        }
        if (filtered && out.isEmpty()) return -1;
        a=first;b=second;
        if (ev.type()==QEvent::TouchEnd && !filtered) reset();
        if (!filtered) return 0;
        if (nf && (!active || (out.size()==1 && nf==1))) {
            restored=first;origin=out.first().pos();echoMs=-1;
            // A genuine held anchor can look like an orphan. Only a
            // single clean new ID against a pre-existing orphan may act.
            unsafe=local || active || nf!=1 || out.size()!=1 || pts.size()!=2 ||
                   old<0 || pts.at(old).state()!=Qt::TouchPointStationary ||
                   out.first().state()!=Qt::TouchPointPressed || first==ignored;
            return QEvent::TouchBegin;
        }
        if (out.size()!=1 || out.first().id()!=restored || out.first().pos()!=origin ||
            out.first().state()==Qt::TouchPointMoved || nm || nf) unsafe=true;
        if (first<0) {
            restored=-1;
            return active && lifted ? QEvent::TouchEnd : -1;
        }
        return QEvent::TouchUpdate;
    }
};

struct UprightUi {
    PcamTouchContacts contacts;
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
    UprightUi() : pose(1), requested(1), sensor(1), mode(0), mapping(false), touch(false), mouse(false), scheduled(false), panelFinger(-1), travel(0) {}
    bool tall() const { return pose == 6 || pose == 8; }
    QTransform transform() const {
        if (pose == 3) return QTransform(-1,0,0,-1,640,360);
        if (pose == 6) return QTransform(0,-1,1,0,0,360);
        if (pose == 8) return QTransform(0,1,-1,0,640,0);
        return QTransform();
    }
    QPointF display(const QPointF &p) const {
        if (pose == 3) return QPointF(639-p.x(),359-p.y());
        if (pose == 6) return QPointF(359-p.y(),p.x());
        if (pose == 8) return QPointF(p.y(),639-p.x());
        return p;
    }
    QPoint slideVector(int dx) const {
        return tall() ? QPoint(0,pose==6?-dx:dx) : QPoint(pose==3?-dx:dx,0);
    }
    // Landscape zoom follows the displayed slider. Portrait keeps the physical -Y axis.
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
    // The animated page and its input bridge share a single physical layout.
    // Gallery header and develop controls remain outside the moving target.
    QRect slideLayout(bool gallery, bool develop) {
        const QTransform map=transform();
        const int w=tall()?360:640, h=tall()?640:360;
        QRect body(0,0,w,h), fixed;
        if (gallery) {
            fixed=QRect(0,0,w,46);
            body=QRect(0,46,w,h-46);
        } else if (develop) {
            fixed=tall()?QRect(0,480,360,160):QRect(480,0,160,360);
            body=tall()?QRect(0,0,360,480):QRect(0,0,480,360);
        }
        slideBody=map.mapRect(body);
        const int dx=shift(36);
        slideOffset=slideVector(dx);
        return map.mapRect(fixed);
    }
    QPoint slidePress(const QPoint &pos,bool main,bool native) const {
        if (travel && (!slideOffset.isNull() || main)) {
            if (main) return mainEdgeOffset(pos);
            return slideBody.contains(pos)?slideOffset:QPoint();
        }
        if (native && mouse) return mouseOffset;
        if (!native && touch) return touchOffset;
        return QPoint();
    }
    // Preserve the exact RGB565 snapshot. A 32-bit target needs that same
    // conversion for every blit. Expand once, then release the 16-bit buffer.
    // Never convert a live camera frame or alter the original photo.
    static void matchDisplay(QImage &frame,int depth) {
        if (depth!=32 || frame.isNull() || frame.format()!=QImage::Format_RGB16) return;
        const QImage native=frame.convertToFormat(QImage::Format_RGB32);
        if (!native.isNull()) frame=native;
    }
    static QRect compare() { return QRect(6,500,134,50); }
    static QRect choice(int n) { return QRect(6+146*((n+1)%2),500+70*((n+1)/2),134,50); }
    static QRect accept() { return QRect(296,495,60,60); }
    static QRect cancel() { return QRect(296,565,60,60); }
    // Keep the original face, independent of the upper-edge touch allowance.
    static QRect discardFace(bool stop) { return QRect(stop ? 332 : 212,218,96,38); }
    static QRect discardKey(bool stop) { return discardFace(stop).adjusted(0,-10,0,0); }
    static QRect cancelHit(bool tall) {
        return tall ? cancel().adjusted(-4,-4,4,7) : QRect(566,280,74,68);
    }
    static QPoint devControl(const QPoint &p, bool modal) {
        if (modal) return p + QPoint(140,-140);
        if (compare().contains(p)) return QPoint(559,37);
        for (int i=0;i<3;++i) if (choice(i).contains(p)) return QPoint(559,105+68*i);
        if (accept().contains(p)) return QPoint(521,314);
        if (cancelHit(true).contains(p)) return QPoint(599,314);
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
        const QPoint p=display(raw).toPoint();
        if (!travel || (pose==3 ? p.x() : raw.x())>=524) return QPoint();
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
