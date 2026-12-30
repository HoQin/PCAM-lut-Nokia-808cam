// Symbian can deliver both a touch and a mouse stream for pointer 0.
// The S60 window server can deliver drag samples which Qt subsequently coalesces.
// This evidence can veto a tap or supply vertical displacement, never generate a click.
#ifdef Q_OS_SYMBIAN
// Count only. No capture, extra window-server requests or per-move disk writes.
void PCamWindow::noteGridWindow(int type, int subType, int id, qint64 stamp)
{
    if (m_surf!=SGallery || !m_fg || !glogEnabled()) return;
    GridDelivery &f=m_gridDelivery;
    if (m_galView>=0) {
        if (!stamp) return;
        // Compare intervals, never mix the window server and process epochs.
        const qint64 diff=f.serverDown && stamp>=f.serverDown ? (stamp-f.serverDown)/1000 : -1;
        const qint64 local=f.lastDown.isValid() ? f.lastDown.elapsed() : -1;
        f.serverDown=stamp; f.lastDown.start();
        GLOG(QString("GAL down idx=%1 wsDelta=%2 localDelta=%3 scan=%4").arg(m_galView)
             .arg(diff).arg(local).arg(int(m_galScanPending)));
        return;
    }
    if (f.total>=1000000) f=GridDelivery();
    ++f.total; f.lastType=type;
    if (type!=EEventPointer) return;
    ++f.pointer; f.lastSub=subType;
    if (!id) ++f.primary;
    if (subType==TPointerEvent::EButton1Down) ++f.down;
    else if (subType==TPointerEvent::EDrag) ++f.drag;
    else if (subType==TPointerEvent::EButton1Up) ++f.up;
    else ++f.other;
}
#endif
void PCamWindow::observeGridPointer(int phase, int id, const QPoint &raw)
{
    GridPointer &r=m_gridPointer;
    if (id!=0) {
        // Only a second down can veto selection. Never use its coordinates.
        if (phase==0 && r.active) r.extraDown=true;
        return;
    }
    if (!m_fg || m_surf!=SGallery || m_galView>=0 || m_lutPickSaving) {
        r.active=r.matched=false; return;
    }
    const QPoint p=m_ui.display(raw).toPoint();
    if (phase==0) {
        r=GridPointer();
        if (p.x()<18 || !GalleryLayout(portrait()).grid().contains(p)) return;
        r.origin=r.last=p; r.active=true; r.pose=m_ui.pose;
        r.began=QDateTime::currentMSecsSinceEpoch();
    } else if (r.active && r.pose==m_ui.pose) {
        if (phase==1) ++r.samples;
        const int distance=(p-r.origin).manhattanLength();
        r.peak=qMax(r.peak,distance);
        // Some releases repeat the origin even though the last drag was valid.
        if (phase==1 || distance>8 || r.peak<=8) r.last=p;
        if (phase==2) r.active=false;
    }
}

// A lost end may leave the Qt mouse partner or the orientation latch held.
// Run only on the existing foreground gallery timer. Never invent a release.
void PCamWindow::expireGridStroke()
{
    GridGesture &g=m_gridGesture;
    if (g.sources) {
        const qint64 now=m_touchClk.elapsed(), idle=now-g.lastInput;
        if (g.waitingForEnd(now)) return;
        GLOG(QString("GRID lost end id=%1 mask=%2 idle=%3 touchUp=%4 drag=%5")
             .arg(g.touchId).arg(g.sources).arg(idle).arg(int(g.touchUp)).arg(int(g.drag)));
        g=GridGesture(); m_gridPointer=GridPointer(); s_galTapT=0;
        m_drag=m_touchScr=m_touchScrolledList=false;
        m_pickNeedTouchBegin=m_pickNeedMousePress=true;
        m_galPinchTail=m_pickTouchHeld=false;
    }
    if (m_ui.touch || m_ui.mouse) {
        m_ui.touch=m_ui.mouse=false;
        m_ui.touchOffset=m_ui.mouseOffset=QPoint();
    }
}

void PCamWindow::commitPanelTap()
{
    const PanelContact g=m_panelContact;
    m_panelContact=PanelContact();
    if (!g.panelEnd) return;
    const bool deliver=m_fg && m_surf==SSettings && m_panelDownUntil && !m_pickNeedMousePress &&
        !m_pickNeedTouchBegin && !m_drag && !m_touchScrolledList && !m_listTapCancelled &&
        g.accepts(m_touchClk.elapsed(),m_ui.pose,m_setScroll,m_press);
    m_panelDownUntil=0;
    m_pickNeedTouchBegin=true;
    if (deliver) {
        QMouseEvent up(QEvent::MouseButtonRelease,g.last,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
        mouseReleaseEvent(&up);
    } else m_pickNeedMousePress=true;
}

void PCamWindow::commitListTap()
{
    GridGesture &g=m_gridGesture;
    if (!g.pending) return;
    g.pending=false;
    // Waiting for split evidence cannot turn into a selection on timeout.
    if (g.awaitingTouch && (g.splitY || g.stop)) { g=GridGesture(); return; }
    if (g.lut && g.sources==3 && g.touchUp) {
        g.sources=0;
        if (g.drag || g.cancelled || g.stop || g.mixed || m_drag ||
            m_touchClk.elapsed()-g.lastInput<18 || g.peak>4) return;
    }
    if (!g.acceptsDelayedTap(m_touchClk.elapsed(),m_ui.pose) || !m_fg || m_lutPickSaving ||
        m_captureCmdPending || m_optTrans) return;
    const QPoint target=g.down;
    if (g.lut) {
        if (m_surf!=SLut || (g.folder?m_lutFoldScroll:m_lutScroll)!=g.stopScroll) return;
        g.stopMs=-1;
        lutsTap(target);
    } else {
        if (m_surf!=SGallery || m_galView>=0 || !m_galPendingDel.isEmpty() || g.stopScroll!=m_galScroll) return;
        g.stopMs=-1;
        galleryTap(target);
    }
}

// Unify native touch and synthesized mouse reports in the gallery and LUT columns.
bool PCamWindow::galleryGridEvent(QEvent *e)
{
    GridGesture &g=m_gridGesture;
    const bool lut=m_surf==SLut;
    const int list=lut?2:3;
    const QEvent::Type t=e->type();
    if (t==QEvent::WindowDeactivate || t==QEvent::ApplicationDeactivate ||
        (t==QEvent::Leave && (g.sources || g.pending || g.standbyId>=0))) {
        m_listTapTimer->stop();
        g=GridGesture(); m_gridPointer=GridPointer(); s_galTapT=0;
        m_touchScrolledList=m_touchScr=m_drag=false;
        m_pickNeedTouchBegin=m_pickNeedMousePress=true;
        if (m_kinSurf==list) { m_kinT->stop(); m_kinSurf=m_kinSpeed=0; }
        return false;
    }
    const bool touch=t==QEvent::TouchBegin || t==QEvent::TouchUpdate || t==QEvent::TouchEnd;
    bool press=t==QEvent::TouchBegin || t==QEvent::MouseButtonPress || t==QEvent::MouseButtonDblClick;
    bool up=t==QEvent::TouchEnd || t==QEvent::MouseButtonRelease;
    if (!touch && !press && !up && t!=QEvent::MouseMove) return false;
    // Only capture the two LUT list columns. Preview, double tap, back and save
    // outside the columns keep their existing dispatch and interlocks.
    if (lut && !press && !g.lut) return false;
    const int channel=touch ? 1 : 2;
    QPoint p;
    bool valid=true, mixed=false;
    int touchId=-1;
    if (touch) {
        const QList<QTouchEvent::TouchPoint> &pts=static_cast<QTouchEvent*>(e)->touchPoints();
        valid=pts.size()==1;
        // Neither a late mouse up nor a split-stroke timer can validate
        // a release from another finger. Preserve the grid's two-ID handover.
        if (!press && ((g.sources&1) || (g.pending && g.awaitingTouch))) {
            const bool sample=valid && (lut || (g.standbyId<0 && pts.first().state()!=Qt::TouchPointPressed));
            if ((lut && !valid) || (sample && (pts.first().id()!=g.touchId ||
                (up && pts.first().state()!=Qt::TouchPointReleased)))) {
                g.cancelled=true; g.pending=false;
            }
        }
        // An inverted mouse-up can precede the native release. Reclaim only
        // that still-pending contact, never a new press or a completed action.
        if (up && valid && g.lut==lut && g.pending && g.awaitingTouch && !g.sources &&
            pts.first().id()==g.touchId && g.pose==m_ui.pose &&
            m_touchClk.elapsed()-g.stopMs<=24) {
            g.sources=1; g.pending=false; m_listTapTimer->stop();
        }
        int pick=0;
        if (!lut && !pts.isEmpty()) {
            // S60 can keep an old stationary ID after a missed release. With that ID
            // present even the next down/up are TouchUpdate, not TouchBegin/End.
            int fresh=-1, changed=0, owned=-1, held=0;
            for (int i=0;i<pts.size();++i) {
                const QTouchEvent::TouchPoint &pt=pts.at(i);
                if (pt.id()==g.touchId) owned=i;
                if (pt.state()==Qt::TouchPointPressed) fresh=i;
                if (pt.state()==Qt::TouchPointStationary) ++held;
                if (pt.state()==Qt::TouchPointPressed || pt.state()==Qt::TouchPointMoved) ++changed;
            }
            // S60 can report the next contact before retiring ID 0. Keep its own
            // down until there is real motion. This survives the old mouse-up,
            // including a batch with ID 0 Released + ID 1 Pressed.
            if (g.standbyId>=0) {
                int candidate=-1;
                for (int i=0;i<pts.size();++i)
                    if (pts.at(i).id()==g.standbyId) candidate=i;
                const int age=int(m_touchClk.elapsed())-g.standbyMs;
                const bool quiet=owned<0 || ((pts.at(owned).state()==Qt::TouchPointStationary ||
                    pts.at(owned).state()==Qt::TouchPointReleased) &&
                    (pts.at(owned).pos().toPoint()-g.down).manhattanLength()<=3);
                if (!quiet || fresh>=0 || pts.size()>2 || g.drag || g.cancelled || g.peak>3 ||
                    m_galScroll!=m_scroll0 || g.pose!=m_ui.pose || !m_fg || m_optTrans || m_captureCmdPending ||
                    m_lutPickSaving || !m_galPendingDel.isEmpty() ||
                    (m_gridPointer.matched && m_gridPointer.peak>3) || age<0 || age>400) {
                    g.standbyId=-1;
                } else if (candidate>=0) {
                    const QTouchEvent::TouchPoint &next=pts.at(candidate);
                    const QPoint travel=next.pos().toPoint()-g.standbyOrigin;
                    g.standbyPeak=qMax(g.standbyPeak,travel.manhattanLength());
                    const bool finalOnly=next.state()==Qt::TouchPointReleased &&
                        pts.size()==1 && owned<0 && (!g.sources || g.touchUp) && qAbs(travel.y())>=48;
                    if ((next.state()==Qt::TouchPointMoved || finalOnly) &&
                        qAbs(travel.y())>24 && qAbs(travel.y())>qAbs(travel.x())) {
                        // Rebase position AND velocity. No old mouse twin, tap,
                        // edge-back or header action can own this contact.
                        g.touchId=g.standbyId; g.standbyId=-1; owned=candidate;
                        g.down=g.last=m_press=m_last=g.standbyOrigin;
                        m_scroll0=m_galScroll; m_tsN=1;
                        m_tsT[0]=g.standbyMs; m_tsY[0]=g.down.y();
                        g.sources=1; g.touchUp=g.primaryOnly=g.pending=false;
                        g.handedOver=g.mixed=true; s_galTapT=0;
                        g.fragments=0; g.fragmentFlick=0; g.stopMs=-1;
                        m_gridPointer.matched=false;
                        m_ui.mouse=false; m_ui.mouseOffset=QPoint();
                        press=false; up=finalOnly;
                        if (finalOnly) m_tsT[0]=int(m_touchClk.elapsed()); // no sampled speed
                        GLOG(QString("GRID handover id=%1 dy=%2 age=%3")
                             .arg(g.touchId).arg(travel.y()).arg(age));
                    } else if (next.state()==Qt::TouchPointReleased) {
                        g.standbyId=-1;
                    } else if (owned>=0 && pts.at(owned).state()==Qt::TouchPointStationary) {
                        e->accept(); return true;
                    }
                }
            }
            // Primary movement always wins over a stationary overlapping contact.
            if (owned>=0 && g.touchId==0 && fresh>=0 && fresh!=owned && pts.size()==2 &&
                pts.at(owned).state()!=Qt::TouchPointPressed && (g.sources&1) &&
                !g.touchUp && !g.cancelled && !g.mixed && m_touchClk.elapsed()-g.lastInput<240 &&
                g.down.x()>=18 && g.down.y()>=56 && GalleryLayout(portrait()).grid().contains(g.down)) {
                g.mixed=g.primaryOnly=true; g.pending=false; s_galTapT=0;
                g.lastInput=int(m_touchClk.elapsed());
                const QPoint anchor=pts.at(fresh).pos().toPoint();
                if (!g.drag && g.peak<=3 && pts.at(owned).state()!=Qt::TouchPointMoved &&
                    anchor.x()>=18 && anchor.y()>=56 && GalleryLayout(portrait()).grid().contains(anchor)) {
                    g.standbyId=pts.at(fresh).id(); g.standbyOrigin=anchor;
                    g.standbyMs=g.lastInput;
                }
                GLOG(QString("GRID primary only ms=%1 state=%2 pos=%3,%4 peak=%5 other=%6,%7")
                     .arg(g.lastInput).arg(int(pts.at(owned).state())).arg(g.down.x()).arg(g.down.y()).arg(g.peak)
                     .arg(anchor.x()).arg(anchor.y()));
                fresh=-1; changed=0;
            }
            const bool replaced=fresh>=0 && owned>=0 && fresh!=owned &&
                pts.at(owned).state()==Qt::TouchPointReleased;
            // No overlap: an explicit ID 1 release with a new ID 0 down
            // begins a separate stroke. Retire the old gesture, not the new one.
            const bool restart=replaced && pts.size()==2 && !held && changed==1 &&
                g.touchId>0 && pts.at(fresh).id()==0;
            if (restart) {
                g=GridGesture(); m_drag=false;
                m_ui.mouse=false; m_ui.mouseOffset=QPoint();
            }
            if (changed>1 || (fresh>=0 && (held || replaced) && (g.sources&1) && !g.touchUp &&
                             !g.cancelled && m_touchClk.elapsed()-g.lastInput<240)) {
                // Two live fingers: never convert the gesture to a photo selection.
                if (!g.sources) m_touchClk.start();
                g.lastInput=int(m_touchClk.elapsed());  // Anchor the mouse twin guard to the cancellation, not finger 1.
                if (!g.cancelled) GLOG(QString("GRID pair cancel n=%1 id=%2").arg(pts.size()).arg(g.touchId));
                g.cancelled=true; g.pending=false; s_galTapT=0;
                e->accept(); return true;
            }
            if (fresh>=0) {
                pick=fresh; press=true; up=false;
                // Mouse-up can precede the grouped touch release. A different
                // ID is never the 24 ms continuation of the retired finger.
                mixed=held>0 || (replaced && !restart);
                // A different finger starts a new stroke. Never wait for a mouse
                // release belonging to the stranded ID or continue its coordinates.
                if (mixed || (g.sources && g.touchId>=0 && g.touchId!=pts.at(fresh).id())) {
                    GLOG(QString("GRID recover press id=%1 old=%2 held=%3 mask=%4")
                         .arg(pts.at(fresh).id()).arg(g.touchId).arg(held).arg(g.sources));
                    g=GridGesture(); m_drag=false; m_ui.mouse=false;
                    m_ui.mouseOffset=QPoint(); stopUiSlide();
                }
            } else if (owned>=0 && (g.sources&1)) {
                pick=owned;
                const Qt::TouchPointState state=pts.at(owned).state();
                if (state==Qt::TouchPointStationary) {
                    if (changed) { g.cancelled=true; g.pending=false; s_galTapT=0; }
                    e->accept(); return true;
                }
                if (state==Qt::TouchPointReleased) up=true;
                valid=true;
            } else {
                // A late update has no ownership of a separate mouse press.
                if (!(g.sources&1)) { m_ui.touch=false; m_ui.touchOffset=QPoint(); }
                e->accept(); return true;
            }
            valid=true;
            if (up) { m_ui.touch=false; m_ui.touchOffset=QPoint(); }
        }
        if (valid) { p=pts.at(pick).pos().toPoint(); touchId=pts.at(pick).id(); }
        else if (!pts.isEmpty()) g.cancelled=true;
        if (up) m_pickTouchHeld=false;
    } else {
        if (!lut && g.handedOver && g.sources) {
            if (!press || m_touchClk.elapsed()-g.lastInput<=120) { e->accept(); return true; }
            // A new mouse down can rescue a missing TouchEnd. Replayed
            // moves/releases can never borrow the standby finger's origin.
            g=GridGesture(); m_drag=false;
            m_ui.touch=false; m_ui.touchOffset=QPoint();
        }
        p=static_cast<QMouseEvent*>(e)->pos();
    }
    const bool inRows=valid && p.x()>=0 && p.x()<292 && p.y()>=48 && p.y()<(portrait()?340:360);
    if (lut && press && !inRows) {
        // A lost tail must never pull a subsequent preview/save press into a list gesture.
        if (g.sources && !(g.sources&channel) && !g.touchUp &&
            (m_touchClk.elapsed()<12 || (g.cancelled && m_ui.touch && m_ui.mouse))) {
            g.sources|=channel; e->accept(); return true;
        }
        // A row release can be waiting for its 24 ms split-stroke timer.
        // A new Save must follow that choice, never the previously active LUT.
        // Do not turn a Pick press into a Save if no effect was active.
        if (valid && g.lut && g.pending && !g.stop && !g.folder && lutHeaderAction(p)==2) {
            m_listTapTimer->stop();
            commitListTap();
            if (g.stopMs>=0 || lutHeaderAction(p)!=2) {
                // The queued tap expired, was ambiguous or failed to load.
                // Consume this press and its mirror, leave a fresh press usable.
                g=GridGesture(); g.lut=g.cancelled=true; g.sources=channel;
                m_touchClk.start(); m_pickNeedMousePress=m_pickNeedTouchBegin=true;
                e->accept(); return true;
            }
        }
        g=GridGesture(); return false;
    }
    e->accept();
#ifdef PCAM_TARGET_N8
    const int tap=24, headTap=24, backSlop=60, slop=24;
    const QRect back(0,0,portrait()?80:120,portrait()?46:56);
#else
    const int tap=8, headTap=12, backSlop=12, slop=(g.sources&1)||touch ? 4 : 5;
    const QRect back(0,0,80,44);
#endif
    const int headerHeight=lut?0:qMax(46,back.height());
    const bool header=!lut && valid && p.y()>=0 && p.y()<headerHeight;
    if (press) {
        if (!lut && !m_optTrans) m_optTransSwallowTouch=false;
#ifdef PCAM_TARGET_N8
        if (valid && !m_fg) setForeground(true);
#endif
        if (!valid || !m_fg || m_lutPickSaving || m_optTrans || m_optTransSwallowTouch || m_captureCmdPending) {
            g=GridGesture(); m_drag=false; s_galTapT=0; return true;
        }
        if (!lut && !touch && g.cancelled && m_touchClk.elapsed()-g.lastInput<16) {
            // Do not let the mouse twin of a rejected two-finger down re-arm selection.
            return true;
        }
        if (!lut && g.sources && !(g.sources&channel) && !g.touchUp &&
            m_touchClk.elapsed()-g.lastInput>120) {
            GLOG(QString("GRID orphan channel=%1 old=%2").arg(channel).arg(g.sources));
            g=GridGesture(); m_drag=false;
        }
        if (g.sources && !(g.sources&channel) && !g.touchUp) {
            // Second report of the same down. Never reset an in-progress stroke here.
            if (g.splitY && ((p-g.down).manhattanLength()>4 || m_touchClk.elapsed()>8 ||
                (touch && touchId!=0))) g.splitY=0;
            g.sources|=channel;
            if (touch) {
                g.touchId=touchId;
                if (touchId<0) g.cancelled=true;
            }
            return true;
        }
        if (touch && g.sources==3 && !g.touchUp && (p-g.down).manhattanLength()<=tap &&
            m_touchClk.elapsed()<12) return true; // duplicate down, not a new stroke after a lost release
        // A single flick can be split into two extremely short stationary contacts.
        // Never extrapolate a position from one isolated point.
        const qint64 span=g.stopMs>=0 ? m_touchClk.elapsed() : -1;
        const qint64 gap=span-g.stopMs;
        const QPoint from=g.down, jump=p-from;
        const bool folder=lut && p.x()<140;
        const int scroll=lut?(folder?m_lutFoldScroll:m_lutScroll):m_galScroll;
        const bool same=g.stopMs>=0 && !g.sources && gap>=0 && g.lut==lut && g.pose==m_ui.pose &&
            g.folder==folder && g.stopScroll==scroll && (g.stopChannels&channel) && !header;
        const bool bridge=same && gap<=24 && p.x()>=18 && from.x()>=18 &&
            (lut?inRows:GalleryLayout(portrait()).grid().contains(p)) &&
            qAbs(jump.y())>=(lut?28:48) && qAbs(jump.y())>qAbs(jump.x());
        // Following an ambiguous overlap the next DOWN is not itself
        // movement. A real reversal must start from that new down.
        // After burst tails a fresh press can be a real reversal. Delay any
        // split interpretation until a matching release without motion.
        const bool tailAnchor=!lut && g.flickSpeed && g.tailCount>0 && g.fastRelease;
        const bool newAnchor=!lut && (g.shortBrake || g.carryOverlap || tailAnchor ||
            (g.stop && (g.touchMoves || g.mouseMoves)));
        const bool repeatStop=same && !lut && g.stop && gap<=340 && jump.manhattanLength()<=48;
        const qint64 now=QDateTime::currentMSecsSinceEpoch();
        // Do not turn an old, never-advanced continuation into a new stop.
        const bool expired=!lut && g.coasting && same && gap>=70 && g.stopScroll==scroll;
        const bool interrupt=m_kinSurf==list && m_kinT->isActive() && !expired;
        // A continuation timer can be armed and then interrupted before
        // its first frame. Do not discard the SAME short split stroke in
        // this case. No free jump during real inertia or on a reversal.
        const bool unpaintedCoast=interrupt && !lut && bridge && g.coasting &&
            g.tailCount>=3 && !g.mixed && !mixed && !g.cancelled &&
            g.touchId==0 && (!touch || touchId==0) && g.stopScroll==scroll && gap<=8 &&
            qAbs(jump.x())<=48 && jump.y()*m_kinSpeed>0 && qAbs(jump.y())>=72 && qAbs(jump.y())>2*qAbs(jump.x());
        // Carry only a recent rapid-flick sequence across contacts. A tap on an
        // idle grid, the header and every other page keep their normal timing.
        const bool content=!lut && !header && !mixed && g.pose==m_ui.pose && !g.cancelled;
        // A settled series must release even feather-light taps. Retain the
        // two-contact boundary check, but expire longer trains on quiet.
        // A landscape burst down the same column can contain a longer
        // break between its second and third fragments. Preserve that case.
        const bool settledCarry=(g.coasting || g.primaryOnly) && !g.boundaryTail &&
            (portrait() || qAbs(jump.x())>96);
        const qint64 carryEnd=settledCarry?qMax(g.tailAt,g.burstRelease):g.tailAt;
        if (content && !g.sources && (g.tailCount>=3 || settledCarry) && carryEnd>0 &&
            now>=carryEnd && now-carryEnd>480 && !interrupt) {
            g.tailAt=g.fastRelease=g.burstRelease=0;
            g.tailCount=g.fragments=0;
            g.boundaryTail=false;
        }
        const qint64 fast=content && now>=g.fastRelease && now-g.fastRelease<=1550 ? g.fastRelease : 0;
        // Horizontal grip: a series up the same column can straddle the
        // old half-second limit. Do not extend the window across columns.
        const bool sameLane=content && !portrait() && qAbs(jump.x())<=96;
        const qint64 burst=fast && g.burstRelease && now>=g.burstRelease &&
            now-g.burstRelease<=(sameLane?620:500) ? g.burstRelease : 0;
        // Allow just one more near-identical contact at a hard list boundary.
        // Never postpone an ordinary press or carry this across navigation.
        const bool checkBoundary=!burst && sameLane && g.boundaryTail && g.stopScroll==scroll &&
            jump.manhattanLength()<=40 && now>=g.burstRelease && now-g.burstRelease<=1350 &&
            now>=g.fastRelease && now-g.fastRelease<=2000;
        // Track only corroborated stop/tail fragments, at the same scroll
        // position, near the previous down. Never extend the physical flick clock.
        const bool linked=content && same && g.fragments>0 && gap<=480 &&
            jump.manhattanLength()<=112 && g.fragmentFlick && now>=g.fragmentFlick &&
            now-g.fragmentFlick<=1800;
        const bool shifted=linked && g.stopMs<=36 && jump.manhattanLength()>qMin(8,tap);
        const int fragments=linked ? g.fragments : 0;
        const qint64 fragmentFlick=linked ? g.fragmentFlick : fast;
        // The end of a burst is a pause between fingers, not a timeout
        // measured from its first fling. A real drag immediately takes over.
        const int tailGap=content && g.tailAt && now>=g.tailAt && now-g.tailAt<=480
            ? int(now-g.tailAt) : -1;
        // Touch overlap is a brake, not navigation. Keep an existing
        // moving lane across a short overlap, never measure displacement
        // between the two fingers. Adjacent contacts can be two rows apart.
        const bool sameTrack=tailGap>=0 && !g.sources && !bridge && p.x()>=18 &&
            qAbs(jump.x())<=100;
        const bool longTrack=sameTrack && g.flickSpeed && (g.primaryOnly || g.tailCount>=2) &&
            qAbs(jump.x())<=48 && qAbs(jump.y())<=2*GalleryLayout(portrait()).stepY;
        const bool nearTail=sameTrack && (qAbs(jump.y())<=(portrait()?210:150) || longTrack);
        const bool shortBrake=nearTail && g.flickSpeed && g.tailCount==1 &&
            (g.primaryOnly || (g.stop && g.stopMs>=0 && g.stopMs<=36 &&
             qAbs(jump.y())>=GalleryLayout(portrait()).stepY/2 && qAbs(jump.y())>2*qAbs(jump.x())));
        const bool carryOverlap=nearTail && g.primaryOnly;
        // At a hard end, S60 may leave a second contact briefly attached.
        // Only test a single stationary echo near that same mixed contact.
        const bool afterOverlap=nearTail && g.primaryOnly && fast &&
            g.stopScroll==scroll && jump.manhattanLength()<=40;
        const int tails=nearTail?g.tailCount:0;
        const int speed=(nearTail || fast)?g.flickSpeed:0;
        const int used=(nearTail || fast)?g.coastCount:0;
        // An interrupted first tick has not spent this part of the fling.
        const bool tailSplit=tailAnchor && bridge && !interrupt && !g.mixed && !mixed &&
            g.touchId==0 && (!touch || touchId==0) && gap<=8 && qAbs(jump.x())<=48 &&
            jump.y()*g.flickSpeed>0 && qAbs(jump.y())>=72 && qAbs(jump.y())>2*qAbs(jump.x());
        const int unusedSpeed=unpaintedCoast?m_kinSpeed:g.flickSpeed;
        const int unusedPart=unpaintedCoast?qMax(0,g.coastCount-1):g.coastCount;
        g=GridGesture(); g.sources=channel;
        g.tailCount=tails; g.tailGap=tailGap; g.tailJump=jump.manhattanLength();
        g.flickSpeed=speed; g.coastCount=used;
        g.fragments=fragments; g.fragmentFlick=fragmentFlick;
        g.shiftedFragment=shifted;
        g.touchId=touchId; g.mixed=mixed; g.fastRelease=fast; g.burstRelease=burst;
        g.checkBoundary=checkBoundary; g.afterOverlap=afterOverlap;
        g.shortBrake=shortBrake; g.carryOverlap=carryOverlap;
        GridPointer &r=m_gridPointer;
        r.matched=!lut && touchId<=0 && !mixed && !header && !bridge && r.active && r.pose==m_ui.pose &&
            now>=r.began && now-r.began<=120 && (p-r.origin).manhattanLength()<=5;
        g.lut=lut; g.folder=folder; g.pose=m_ui.pose; g.repeatStop=repeatStop;
        g.down=g.last=p;
        const bool recent=!lut && m_galLastScrollMs>0 && now>=m_galLastScrollMs && now-m_galLastScrollMs<350;
        const bool stopHere=interrupt && (!lut || m_lutScrFold==folder);
        g.stop=!header && (lut || !back.contains(p)) && (stopHere || recent);
        g.cancelled=(touch && touchId<0) || (!m_clickPageReady && now<m_pageGuard.deadline() && (lut || !back.contains(p))) ||
                    (!lut && !m_galPendingDel.isEmpty() && !back.contains(p));
        if (lut) {
            m_lutScrFold=folder;
            m_lutLastTapT=0; // A list action separates two preview taps.
        }
        if (!header || back.contains(p) || g.cancelled) s_galTapT=0;
        m_kinT->stop(); m_kinSurf=m_kinSpeed=0;
        m_pressId=0; m_drag=m_touchScrolledList=m_touchScr=m_touchTapHandled=false;
        m_pressSwallowed=false; m_galPinchTail=false;
        m_pickNeedMousePress=m_pickNeedTouchBegin=true;
        m_press=m_last=p; m_scroll0=scroll;
        m_touchClk.start(); m_tsN=1; m_tsY[0]=p.y(); m_tsT[0]=0;
        if (!lut && !mixed && !g.cancelled && !header) {
            const GalleryLayout layout(portrait());
            const int maximum=layout.limit(m_galFiles.size());
            if (layout.thumbHit(p,maximum,scroll)) {
                // Retire any old kinetic history, including split-touch tails.
                g=GridGesture(); g.sources=channel; g.touchId=touchId; g.pose=m_ui.pose;
                g.down=g.last=p; g.thumbLimit=maximum; g.drag=m_drag=true;
                m_gridPointer.matched=false; s_galTapT=0; g_rspT0=now;
                return true;
            }
        }
        if ((unpaintedCoast || tailSplit) && !g.cancelled) {
            // Let a real move claim the new stroke. Only use the split
            // distance after a matching, stationary release, never as speed.
            g.splitY=jump.y(); g.splitGap=int(gap);
            g.flickSpeed=unusedSpeed; g.coastCount=unusedPart;
        } else if (bridge && !g.cancelled && !interrupt && !newAnchor) {
            g.down=m_press=from; g.drag=m_drag=true; g.peak=jump.manhattanLength();
            g.bridgeMs=int(gap);
            m_tsY[0]=from.y(); m_tsT[0]=-span;
            m_tsY[1]=p.y(); m_tsT[1]=0; m_tsN=2;
            listScroll(list,jump.y());
            s_galTapT=0;
        }
        g_rspT0=now;
        return true;
    }
    if (!(g.sources&channel) || (touch && g.touchUp)) return true;
    // A grouped native release may precede stale mouse samples. Do not rewind it
    // to an unchanged synthetic release position. Empty touch lists can only end a drag.
    if (!valid) {
        if (!up) { g.cancelled=true; return true; }
        if (!g.drag && !(g.sources&2)) g.cancelled=true;
        p=g.last;
    }
    // A stationary Qt packet updates lastScreenPos without sending a
    // TouchUpdate. Read the previous sample of THIS finger only, in the
    // correct orientation. A real movement/end always takes precedence.
    if (touch && up && valid && !g.cancelled && !g.drag && !g.mixed &&
        !g.handedOver && g.pose==m_ui.pose && (lut || g.down.x()>=18) && g.down.y()>=headerHeight &&
        g.peak<=4 && (p-g.down).manhattanLength()<=4) {
        const QList<QTouchEvent::TouchPoint> &one=static_cast<QTouchEvent*>(e)->touchPoints();
        if (one.size()==1 && one.first().id()==g.touchId && one.first().state()==Qt::TouchPointReleased) {
            const QTouchEvent::TouchPoint &pt=one.first();
            const QPoint a=pt.startScreenPos().toPoint(), b=pt.lastScreenPos().toPoint(), c=pt.screenPos().toPoint();
            const QRect screen(0,0,640,360);
            // The vertical LUT columns are translated 34 px, never rotated twice.
            const QPoint listOrigin(lut && portrait()?34:0,0);
            if (!a.isNull() && !b.isNull() && !c.isNull() && screen.contains(a) &&
                screen.contains(b) && screen.contains(c) &&
                (m_ui.display(a).toPoint()-listOrigin-g.down).manhattanLength()<=2 &&
                (m_ui.display(c).toPoint()-listOrigin-p).manhattanLength()<=2) {
                const QPoint sample=m_ui.display(b).toPoint()-m_ui.display(a).toPoint();
                g.historyDy=sample.y();
                if (!lut) g.peak=qMax(g.peak,sample.manhattanLength());
                if (qAbs(sample.y())>(lut?24:slop) && qAbs(sample.y())>qAbs(sample.x())) {
                    p=g.down+sample;
                    GLOG(QString(lut?"LUTGRID history dy=%1 id=%2":"GRID history dy=%1 id=%2").arg(sample.y()).arg(g.touchId));
                }
            }
        }
    }
    if (!lut && up && m_gridPointer.matched && m_gridPointer.extraDown && !g.mixed && g.touchId<=0) {
        g.mixed=g.primaryOnly=true; s_galTapT=0;
    }
    if (!lut && up && valid && !g.drag && !g.cancelled && (!g.mixed || g.primaryOnly) && m_gridPointer.matched &&
        m_gridPointer.pose==m_ui.pose && (p-g.down).manhattanLength()<=tap &&
        m_gridPointer.peak>tap && m_touchClk.elapsed()<900) {
        const QPoint nativeDelta=m_gridPointer.last-m_gridPointer.origin;
        g.peak=qMax(g.peak,m_gridPointer.peak);
        if (qAbs(nativeDelta.y())>slop && qAbs(nativeDelta.y())>qAbs(nativeDelta.x())) {
            p=g.down+nativeDelta;
            GLOG(QString("GRID ws drag dy=%1 peak=%2").arg(nativeDelta.y()).arg(g.peak));
        }
    }
    // A coalesced up may repeat the down coordinate even after a large move.
    // Accept a real reversal via move samples, never undo it from the other channel's stale up.
    const bool oldUp=up && g.drag &&
        (p-g.down).manhattanLength()<=tap && qAbs(p.y()-g.last.y())>tap;
    const bool followNative=!touch && g.touchUp && g.nativeDrag;
    const int priorDy=g.last.y()-g.down.y(), extraDy=p.y()-g.last.y();
    // If native data ended at the origin, the grouped mouse stream can still contain
    // all movement, or a further valid endpoint. A complete native drag remains authoritative.
    const bool further=g.staleEnd && up && ((priorDy<0 && extraDy<0) || (priorDy>0 && extraDy>0));
    if (oldUp || (followNative && !further)) p=g.last;
    if (oldUp) g.staleEnd=true;
    if (!up && valid) { if (touch) ++g.touchMoves; else ++g.mouseMoves; }
    const QPoint d=p-g.down;
    const qint64 elapsed=m_touchClk.elapsed();
    const bool timedMove=g.lastInput>0 && !g.touchUp;
    g.lastInput=int(elapsed);
    g.peak=qMax(g.peak,d.manhattanLength());
    const bool fromTop=g.down.y()<headerHeight;
    const bool edge=!g.drag && g.down.x()<18 && d.x()>8 && d.x()>qAbs(d.y());
    // In a measured fling, S60 may report a single small vertical
    // sample. Allow it to move the grid on release even inside N8 tap slop.
    const bool shortMove=!lut && up && !fromTop && !header && !edge && !g.cancelled &&
        !g.mixed && !g.handedOver && valid && g.stop && g.fastRelease && g.down.x()>=18 &&
        (g.touchMoves || g.mouseMoves) && g.touchMoves<=1 && g.mouseMoves<=1 && (g.drag || timedMove) &&
        g.flickSpeed && qAbs(d.y())>=5 && qAbs(d.y())>2*qAbs(d.x()) &&
        g.peak<=32 && elapsed>=8 && elapsed<=44;
    if (!g.cancelled && !edge && !fromTop && !g.drag && (qAbs(d.y())>slop || shortMove)) {
        g.drag=m_drag=true;
#ifdef PCAM_TARGET_N8
        g.trim=shortMove ? 0 : (qAbs(d.y())<qAbs(d.x()) ? d.y() : (d.y()>0 ? slop : -slop));
#endif
        g.last.setY(g.down.y()+g.trim);
        s_galTapT=0;
    }
    if (g.thumbLimit) {
        const GalleryLayout layout(portrait());
        if (lut || g.pose!=m_ui.pose || !m_fg || m_lutPickSaving || m_captureCmdPending ||
            !m_galPendingDel.isEmpty() || g.thumbLimit!=layout.limit(m_galFiles.size()))
            g.cancelled=true;
        if (!g.cancelled && g.last.y()!=p.y() && (qAbs(d.y())>=3 || g.last.y()!=g.down.y())) {
            const int target=layout.thumbPosition(g.thumbLimit,m_scroll0,d.y());
            if (target!=m_galScroll) listScroll(3,m_galScroll-target);
            g.last=p;
        }
        if (touch && valid && g.last!=g.down) g.nativeDrag=true;
        if (!up) return true;
        if (touch && (g.sources&2)) { g.touchUp=true; return true; }
        // Direct seeking has no fling. The next genuine press is usable at once.
        if (!g.cancelled && !g.mixed) m_galLastScrollMs=0;
        g=GridGesture(); m_gridPointer=GridPointer(); m_drag=false;
        s_galTapT=0; g_rspT0=0;
        return true;
    }
    if (!g.cancelled && g.drag && g.last.y()!=p.y()) {
        listScroll(list,p.y()-g.last.y());
        g.last=p;
        if (m_tsN==8) {
            for (int i=1;i<8;++i) { m_tsY[i-1]=m_tsY[i]; m_tsT[i-1]=m_tsT[i]; }
            --m_tsN;
        }
        m_tsT[m_tsN]=elapsed; m_tsY[m_tsN++]=p.y();
    }
    if (touch && valid && g.drag) g.nativeDrag=true;
    if (!up) return true;
    if (touch && (g.sources&2)) {
        g.touchUp=valid;
        // Wait for the mouse moves in the same packet. If that report is
        // lost, a valid, idle LUT row tap still has its native release.
        if (lut && valid && !g.drag && !g.cancelled && !g.stop && !g.mixed &&
            !edge && !fromTop && g.peak<=tap && g.down.y()>=52 && g.down.x()>=5) {
            g.pending=true; g.stopMs=int(elapsed); g.stopScroll=m_scroll0;
            m_listTapTimer->start(24);
        }
        return true;
    }
    if (lut && g.pending && g.touchUp) { g.pending=false; m_listTapTimer->stop(); }
    const int channels=g.awaitingTouch?3:g.sources;
    if (lut && !touch && channels==3 && !g.touchUp && !g.drag && !g.cancelled &&
        !g.mixed && !edge && g.stop && g.peak<=tap) {
        // Stopping inertia may precede the real final touch displacement.
        // A missing report here can only stop, never select a LUT.
        g.sources=0; g.awaitingTouch=g.pending=true; g.stopMs=int(elapsed);
        g.stopScroll=m_scroll0; g.stopChannels=0; m_listTapTimer->start(24);
        return true;
    }
    if (!lut && g.splitY && !touch && channels==3 && !g.touchUp && !g.cancelled &&
        !g.mixed && !g.drag && !g.peak && !g.touchMoves && !g.mouseMoves && elapsed<=44) {
        // Mouse-first delivery needs the actual release before accepting
        // zero motion. A missing/empty touch cannot manufacture a scroll.
        g.sources=0; m_drag=false; g.awaitingTouch=g.pending=true;
        g.stopMs=int(elapsed); g.stopScroll=m_galScroll; g.stopChannels=0;
        m_listTapTimer->start(24); s_galTapT=0; g_rspT0=0;
        return true;
    }
    const bool wsMatched=m_gridPointer.matched;
    m_gridPointer.matched=false;
    g.sources=0; m_drag=false;
    const qint64 now=QDateTime::currentMSecsSinceEpoch();
    g_rspT0=0;
    if (g.cancelled || g.pose!=m_ui.pose || !m_fg || m_lutPickSaving || m_captureCmdPending) {
        if (!lut) GLOG(QString("GRID cancelled id=%1 ms=%2 mask=%3").arg(g.touchId).arg(elapsed).arg(channels));
        s_galTapT=0; return true;
    }
    if (!lut && g.splitY && g.touchId==0 && (channels&1) && (touch || g.touchUp) && !g.mixed && valid &&
        !g.drag && !g.peak && !g.touchMoves && !g.mouseMoves && elapsed>=0 && elapsed<=44 &&
        !fromTop && !header && !edge && m_scroll0==m_galScroll) {
        g.bridgeMs=g.splitGap; g.drag=true;
        listScroll(list,g.splitY);
        GLOG(QString("GRID resume gap=%1 dy=%2").arg(g.splitGap).arg(g.splitY));
    }
    const bool goBack=edge && d.x()>90;
    const bool backTap=!lut && back.contains(g.down) && back.contains(p) && g.peak<=backSlop;
    const bool head=!lut && fromTop && header && !back.contains(g.down) && !back.contains(p) && g.peak<=headTap;
    const int scroll=lut?(g.folder?m_lutFoldScroll:m_lutScroll):m_galScroll;
    const bool stationary=!g.drag && !edge && !fromTop && !header && scroll==m_scroll0;
    const bool inContent=lut?(g.down.y()>=52 && g.down.x()>=5):GalleryLayout(portrait()).grid().contains(g.down);
    // After stopping a fling, protect a second near-identical micro-contact, never an ordinary press.
    const bool echo=g.repeatStop && g.peak==0 && !g.touchMoves && !g.mouseMoves && elapsed<=32;
    const bool fragment=!lut && !g.mixed && valid && stationary && inContent &&
        g.peak<=3 && !g.touchMoves && !g.mouseMoves && elapsed>=0 && elapsed<=64;
    const bool repeated=fragment && g.fragments>=2 && elapsed<=56 &&
        (elapsed<=44 || g.shiftedFragment);
    // Very short broken strokes can contain a few pixels of jitter.
    // Protect the sequence while adjacent evidence is present. A quiet
    // single tap, a new location or a sustained press is not a continuation.
    const bool small=!lut && !g.mixed && valid && stationary && inContent &&
        g.down.x()>=18 && g.peak<=4 && elapsed>=0 && elapsed<=64;
    const bool continuation=small && ((g.shortBrake && elapsed<=44) ||
        (g.tailCount>=2 && (elapsed<=44 || (g.tailCount>=3 && g.tailGap<=350 && g.tailJump>12))));
    const bool overlapEcho=g.afterOverlap && fragment && elapsed<=56;
    const bool burstTail=repeated || continuation || overlapEcho ||
        (fragment && elapsed<=44 && (g.burstRelease || g.checkBoundary));
    // Only a previously measured vertical flick can survive a very
    // short stationary overlap. A live pinch, two moving ids, a new
    // direction, a quiet grid or a held touch cannot start this path.
    const bool overlapBrake=!lut && g.primaryOnly && !g.handedOver && stationary && inContent &&
        g.flickSpeed && (g.fastRelease || g.tailCount>0) && g.down.x()>=18 &&
        g.peak<=3 && g.standbyPeak<=8 && elapsed>=0 && elapsed<=44 && !g.touchMoves && !g.mouseMoves;
    // An overlapping contact may corroborate a direction. Never use
    // distance between different fingers as a scroll delta or as speed.
    const QPoint separation=g.standbyOrigin-g.down;
    const bool sameOverlap=overlapBrake && g.standbyMs>0 && g.standbyPeak<=8 &&
        separation.y()*g.flickSpeed>0 && qAbs(separation.y())>=96 &&
        qAbs(separation.y())>2*qAbs(separation.x()) && qAbs(separation.x())<=64;
    const bool residue=overlapBrake || (small && (g.stop || burstTail || echo));
    const bool atEnd=!lut && g.primaryOnly && !g.handedOver && stationary && inContent &&
        g.peak<=3 && elapsed>=0 && elapsed<=80 && g.fastRelease &&
        GalleryLayout(portrait()).limit(m_galFiles.size())>0 &&
        ((scroll==0 && g.flickSpeed>0) ||
         (g.flickSpeed<0 && scroll==GalleryLayout(portrait()).limit(m_galFiles.size())));
    if (atEnd) g.stopScroll=scroll;
    g.tailAt=(residue || atEnd)?now:0;
    g.tailCount=residue?qMin(16,g.tailCount+1):0;
    const bool splitDone=g.splitY && g.bridgeMs>=0 && g.drag;
    if (splitDone) {
        // A later confirmed group can consume only the unused remainder.
        // Neither the distance between downs nor a single tap restarts inertia.
        g.tailAt=now; g.tailCount=1;
    }
    g.fragments=fragment && g.fragmentFlick && (g.stop || burstTail || echo) ?
        qMin(3,g.fragments+1) : 0;
    g.boundaryTail=burstTail && !g.checkBoundary && !portrait() &&
        (scroll==0 || scroll==GalleryLayout(false).limit(m_galFiles.size()));
    // A grid flick that ENDS over the title bar is still a grid flick.
    // A title-bar press never enters this history.
    if (!lut && (!g.mixed || g.primaryOnly || g.handedOver) && !fromTop && (!header || g.drag)) {
        if (g.drag && elapsed<=200 && qAbs(d.y())>=72 && qAbs(d.y())>qAbs(d.x())) {
            // A short interruption in an established burst does not make
            // the next real flick the first one again.
            g.burstRelease=(g.burstRelease || (g.fastRelease && now>=g.fastRelease && now-g.fastRelease<=550))?now:0;
            g.fastRelease=now;
        } else if (overlapEcho || (g.burstRelease && elapsed<=80 && g.peak<=36)) {
            g.burstRelease=now;
        } else g.burstRelease=0;
    }
    // Mixed contacts may scroll and return, but never select an image.
    const bool select=stationary && inContent && !g.stop && !echo && !burstTail && !g.mixed && g.peak<=tap;
    if (!lut && !g.drag && !fromTop && !edge) {
        GLOG(QString("GRID samples ws=%1 rawMoves=%2 rawPeak=%3 extra=%4 altPeak=%5 chain=%6 tails=%7 histY=%8 wsSeen=%9")
             .arg(int(wsMatched)).arg(wsMatched?m_gridPointer.samples:-1)
             .arg(wsMatched?m_gridPointer.peak:-1).arg(int(wsMatched && m_gridPointer.extraDown))
             .arg(g.standbyPeak).arg(g.fragments).arg(g.tailCount).arg(g.historyDy).arg(int(m_gridPointer.began!=0)));
    }
#ifdef Q_OS_SYMBIAN
    if (!lut && glogEnabled()) {
        GridDelivery &f=m_gridDelivery;
        if (++f.releases>=8 || f.paintMax>=64 || f.tickMax>=80 || select || backTap || head || goBack) {
            GLOG(QString("GAL flow n=%1 ws=%2 pointer=%3 id0=%4 down=%5 drag=%6 up=%7 other=%8 type=%9 sub=%10 frames=%11 drawMax=%12 kinMax=%13")
                 .arg(f.releases).arg(f.total).arg(f.pointer).arg(f.primary).arg(f.down).arg(f.drag)
                 .arg(f.up).arg(f.other).arg(f.lastType).arg(f.lastSub).arg(f.frames).arg(f.paintMax).arg(f.tickMax));
            f=GridDelivery();
        }
    }
#endif
    if (overlapEcho) GLOG("GRID overlap echo");
    if (g.checkBoundary && burstTail) GLOG("GRID boundary echo");
    if (!g.mixed && (g.stop || select || burstTail) && stationary && inContent && g.peak<=qMin(tap,8) &&
        elapsed>=0 && elapsed<=64 && valid) {
        g.stopMs=int(elapsed); g.stopScroll=scroll; g.stopChannels=channels;
    }
    // Only a very short, almost stationary contact gets one opportunity for a continuation.
    // A sustained tap, header, shutter, destructive action or back button never enters this path.
    g.awaitingTouch=select && !touch && channels==3 && !g.touchUp &&
        (lut || (elapsed<=64 && g.peak<=4));
    if (g.awaitingTouch) { g.stopMs=int(elapsed); g.stopScroll=scroll; }
    const bool wait=select && valid && ((elapsed<=36 && g.peak<=4) || g.awaitingTouch);
    // A clamped LUT release requests neither a repaint nor inertia. Do not time
    // the next unrelated frame as this release. Retain the actual gesture record.
    const bool clampedLut=lut && g.drag && scroll==m_scroll0 && !goBack;
    if (clampedLut) GLOG("LUTGRID release no net scroll");
    if (goBack || (g.drag && !clampedLut) || backTap || head || select) g_rspT0=now;
    const char *action=goBack?"edge":g.drag?"scroll":backTap?"back":head?"header":wait?"short":select?"tap":burstTail?"tail":echo?"echo":g.stop?"stop":"ignore";
    GLOG(QString("%1 %2 poseTall=%3 input=%4 pos=%5,%6 delta=%7,%8 peak=%9 ms=%10 scroll=%11 moves=%12,%13 join=%14 oldUp=%15 id=%16 mixed=%17")
         .arg(lut?"LUTGRID":"GRID").arg(action).arg(int(portrait())).arg(channels).arg(g.down.x()).arg(g.down.y())
         .arg(d.x()).arg(d.y()).arg(g.peak).arg(elapsed).arg(scroll)
         .arg(g.touchMoves).arg(g.mouseMoves).arg(g.bridgeMs).arg(int(g.staleEnd)).arg(g.touchId).arg(int(g.mixed)));
    if (goBack) { s_galTapT=0; edgeBackSwipe(); return true; }
    if (g.drag) {
        if (!lut) m_galLastScrollMs=now;
        const int last=m_tsN-1;
        int speed=0;
        if (last>0 && elapsed-m_tsT[last]<70) {
            int first=last-1;
            while (first>0 && m_tsT[last]-m_tsT[first]<90) --first;
            const qint64 dt=m_tsT[last]-m_tsT[first];
            if (dt>=8) speed=qBound(-48,(m_tsY[last]-m_tsY[first])*16/int(dt),48);
            else if (!g.handedOver && last==1 && elapsed>=8 && elapsed<70 && qAbs(d.y())>=24 &&
                     qAbs(d.y())>=qAbs(d.x()) && qAbs(m_tsY[last]-g.down.y())>=24) {
                // One batched move arrived on the down tick. Its duplicate up supplies the duration.
                speed=qBound(-48,(m_tsY[last]-g.down.y())*16/int(elapsed),48);
                GLOG(QString("LIST single sample list=%1 dt=%2 speed=%3").arg(list).arg(elapsed).arg(speed));
            }
        }
        if (!lut) {
            if (shortMove && scroll!=m_scroll0 && !splitDone && g.coastCount<4 &&
                d.y()*g.flickSpeed>0 && last>0 && m_tsT[last]>0 &&
                now>=g.fastRelease && now-g.fastRelease<=900 && qAbs(g.flickSpeed)>=6 &&
                qAbs(speed)<qAbs(g.flickSpeed) && speed*g.flickSpeed>=0) {
                speed=g.flickSpeed;
                g.flickSpeed=g.flickSpeed*3/4; ++g.coastCount;
                GLOG(QString("GRID small dy=%1 speed=%2").arg(d.y()).arg(speed));
            }
            // Preserve direction only from a measured vertical throw. Small
            // same-direction samples may ride it, never reverse on stale data.
            if (elapsed>0 && elapsed<=200 && qAbs(d.y())>=72 && qAbs(d.y())>qAbs(d.x())) {
                g.flickSpeed=qBound(-20,d.y()*16/int(elapsed),20);
                g.coastCount=0;
            } else if (!splitDone && (!g.fastRelease || d.y()*g.flickSpeed<=0 || elapsed>120)) {
                g.flickSpeed=0;
            }
        }
        if (qAbs(speed)>=3 && scroll!=m_scroll0) {
            if (shortMove) { g.coasting=true; g.tailAt=now; }
            m_kinSurf=list; m_kinSpeed=speed; m_kinAcc=0; m_kinClk.start(); m_kinT->start();
        } else if (!lut) update(GalleryLayout(portrait()).grid());
    } else if (residue && elapsed>=8 && elapsed<=44 && g.coastCount<4 && qAbs(g.flickSpeed)>=6 &&
               ((sameOverlap && g.fastRelease && now>=g.fastRelease && now-g.fastRelease<=900) ||
                (g.tailGap>=70 && g.tailGap<=((overlapBrake || g.shortBrake)?480:350) &&
                 g.tailJump>=18 && (g.tailCount>=3 || (g.tailCount==2 &&
                    (g.carryOverlap || g.shortBrake || (g.burstRelease && g.tailJump>=40 && g.tailGap<=290)))))) &&
               ((g.flickSpeed>0 && scroll>0) ||
                (g.flickSpeed<0 && scroll<GalleryLayout(portrait()).limit(m_galFiles.size())))) {
        // Resume a bounded, decaying fraction of the last measured fling.
        // No extrapolated finger coordinates, no cross-finger subtraction.
        // First down always brakes; a solitary stop cannot restart motion.
        g.coasting=true;
        m_kinSpeed=g.flickSpeed; m_kinSurf=3; m_kinAcc=0;
        g.flickSpeed=g.flickSpeed*3/4; ++g.coastCount;
        m_kinClk.start(); m_kinT->start();
        GLOG(QString("GRID coast speed=%1 run=%2 part=%3").arg(m_kinSpeed).arg(g.tailCount).arg(g.coastCount));
    } else if (wait) {
        g.pending=true;
        m_listTapTimer->start(24);
    } else if (head || backTap || select) {
        if (lut) {
            g.stopMs=-1; // A dispatched LUT choice cannot be joined to a later row.
            lutsTap(g.down);
        } else galleryTap(g.down);
    } else s_galTapT=0;
    return true;
}

