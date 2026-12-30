void PCamWindow::onPinchFrame()
{
    if (!m_fg) return;
    const QPointF center=(m_pinch.a+m_pinch.b)*0.5;
    const QPointF v=m_pinch.b-m_pinch.a;
    const qreal gap=sqrt(v.x()*v.x()+v.y()*v.y());
    if (m_surf==SGallery && m_galPinching && m_galView>=0) {
        const qreal next=qBound(qreal(0.90),m_galZoom0*gap/m_galPinchDist0,qreal(10.5));
        const QRect vp=galViewArea(next,portrait());
        const QPointF origin=QRectF(galViewArea(m_galZoom0,portrait())).center();
        const QPointF anchor=m_galPinchCenter0-origin-m_galPan0;
        QPointF pan=center-QRectF(vp).center()-anchor*(next/m_galZoom0);
        qreal mx=0,my=0;
        galPanMax(m_galFitW*next,m_galFitH*next,vp,&mx,&my,next);
        m_pinch.commit(next-m_galZoom);
        m_galZoom=next;
        m_galPan=QPointF(qBound(-mx,pan.x(),mx),qBound(-my,pan.y(),my));
        if (m_photo.hasFrame()) update();
    } else if (m_surf==SDev && m_dz.mode==DevZoomGesture::Pinch) {
        DevZoomGesture &z=m_dz;
        const qreal next=qBound(qreal(0.90),z.zoom0*qMax(qreal(8),gap)/z.gap,qreal(10.5));
        m_pinch.commit(next-z.zoom);
        if (next==z.zoom && center==z.last) return;
        if (z.zoom==1 && next!=1)
            GLOG(QString("DEV pinch motion id=%1 x100=%2").arg(m_devJobId).arg(int(next*100)));
        const QPointF mid(z.view.width()*0.5,z.view.height()*0.5);
        z.pan=devBoundPan(z.fit,z.view,next,center-mid-(z.anchor-mid-z.pan0)*(next/z.zoom0));
        z.zoom=next; z.last=center;
        devZoomChanged();
    }
}

bool PCamWindow::event(QEvent *e)
{
    // A queued press can arrive after focus cleanup. Retire it before
    // mapping or arming any page, even if its release will be foreground.
    if (!m_fg && (PcamInputRoute::contact(e->type()) || e->type()==QEvent::TouchUpdate ||
                  e->type()==QEvent::MouseMove)) {
        if (e->type()==QEvent::TouchEnd && (m_surf==SGallery || m_surf==SLut || m_surf==SDev))
            m_ui.contacts.interruptedEnd(*static_cast<QTouchEvent*>(e));
        m_pickNeedTouchBegin=m_pickNeedMousePress=true;
        e->accept();return true;
    }
    // Route physical contacts before rotation. Recursively mapped events
    // must not revisit this step or consume their own synthetic mouse pair.
    QScopedPointer<QTouchEvent> repaired;
    const bool panelTouch=m_surf==SLut || m_surf==SSettings || m_surf==SOpt;
    if (!m_ui.mapping && (m_surf==SGallery || m_surf==SDev || panelTouch)) {
        PcamTouchContacts &contacts=m_ui.contacts;
        const QEvent::Type t=e->type();
        const bool down=t==QEvent::MouseButtonPress || t==QEvent::MouseButtonDblClick;
        if (t==QEvent::Leave || t==QEvent::WindowDeactivate || t==QEvent::ApplicationDeactivate)
            contacts.reset();
        if (t==QEvent::Leave) {
            m_ui.mouse=m_ui.touch=false;
            m_ui.touchOffset=m_ui.mouseOffset=QPoint();
        }
        if ((down || t==QEvent::MouseMove || t==QEvent::MouseButtonRelease) &&
            (contacts.repairing() || (down && contacts.mouseEcho(
                static_cast<QMouseEvent*>(e)->pos(),QDateTime::currentMSecsSinceEpoch(),
                m_surf==SSettings ? 0 : (m_surf==SGallery && m_galPinchTail ? 16 : 2))))) {
            // Panel and developer presses synthesize their own mouse pair.
            if (!contacts.repairing() || m_surf==SGallery) m_pickNeedMousePress=true;
            e->accept();return true;
        }
        if ((m_surf!=SGallery || m_galView>=0) && !m_lutPickSaving &&
            (t==QEvent::TouchBegin || t==QEvent::TouchUpdate || t==QEvent::TouchEnd)) {
            if (!panelTouch) {
                QScopedPointer<QTouchEvent> start(contacts.resumeGrip(*static_cast<QTouchEvent*>(e)));
                if (start) event(start.data());
            }
            const int prior=contacts.excluded();
            // Keep the physical origin for a late mouse copy of a rejected Save.
            const bool trackHeader=m_surf!=SLut || t==QEvent::TouchBegin || m_pressId==52;
            const PcamTouchContacts::Result result=contacts.route(static_cast<QTouchEvent*>(e),repaired,trackHeader,m_surf!=SDev || !m_pressId);
            if (m_surf!=SSettings && m_pickNeedTouchBegin && m_pickNeedMousePress && t==QEvent::TouchEnd)
                contacts.interruptedEnd(*static_cast<QTouchEvent*>(e));
            if (result==PcamTouchContacts::Drop) return true;
            // Re-entering the window after a lost release can send a move
            // with no owner. Do not let mapping re-arm the pose latch.
            if (t==QEvent::TouchUpdate && result==PcamTouchContacts::Pass &&
                !m_ui.touch && m_pickNeedTouchBegin) { e->accept(); return true; }
            if (repaired) e=repaired.data();
            if (result==PcamTouchContacts::NewStroke || result==PcamTouchContacts::Reclaimed) {
                // Retire a lost mouse press. A reclaimed anchor may only pan or pinch.
                const bool reclaim=result==PcamTouchContacts::Reclaimed;
                m_pickNeedMousePress=true; m_pressSwallowed=false; m_pressId=0; m_drag=false;
                // The mouse may have arrived first while a button was
                // hidden. Keep its veto until the paired native release.
                if (m_surf!=SGallery || reclaim) m_ui.mouse=false;
                m_ui.mouseOffset=QPoint();
                if (panelTouch) m_panelDownUntil=0;
                if (!reclaim) { m_ui.touch=false; m_ui.touchOffset=QPoint(); }
                if (prior!=contacts.excluded()) {
                    GLOG(QString("GAL recover touch held=%1 fresh=%2 count=%3")
                        .arg(contacts.excluded()).arg(static_cast<QTouchEvent*>(e)->touchPoints().first().id())
                        .arg(static_cast<QTouchEvent*>(e)->touchPoints().size()));
                    s_galTapT=0;
                }
                if (reclaim) m_listTapCancelled=m_touchTapHandled=true;
                if (m_surf==SGallery) {
                    m_photo.watchPinchRelease(false);
                    m_galReanchor=m_galPinchTail=reclaim;
                    m_galPinching=m_touchScr=false;
                    m_pinch.due.stop();
                }
            }
        }
    }
    // A hint for optional background work only. Never gate this event itself.
    const bool edge=PcamInputRoute::contact(e->type());
    if (m_surf==SGallery && !m_ui.mapping && (e->type()==QEvent::TouchBegin ||
        e->type()==QEvent::MouseButtonPress || e->type()==QEvent::MouseButtonDblClick)) {
        const bool native=e->type()==QEvent::TouchBegin;
        const bool fitting=m_galView>=0 && m_galZoomAnimT && m_galZoomAnimT->isActive() &&
            m_galZoomAnimDur==220 && m_galZoomAnimTo==1;
        m_photo.notePress(native,fitting,native ? m_ui.mouse : m_ui.touch);
    }
    if (edge || e->type()==QEvent::TouchUpdate) {
        PcamResources::input();
        m_pageGuard.sample();
    } else if (e->type()==QEvent::MouseMove && static_cast<QMouseEvent*>(e)->buttons()) {
        PcamResources::input();
    }
    // A fresh press can take over a visible wheel. Old touch tails, shutter, closing and
    // destructive controls retain the original interlocks.
    if (m_optTrans && !m_optTransClosing && m_surf==SOpt && m_optKind!=6 && m_fg &&
        m_optTransFrames>0 && m_optTransLastMs>=96 && !m_ui.mapping && !m_ui.mouse &&
        !m_ui.touch && !m_optTransSwallowTouch &&
        (e->type()==QEvent::TouchBegin || e->type()==QEvent::MouseButtonPress)) {
        finishOptTransition();
    }
    // A new interaction on the viewfinder supersedes an automatic retake,
    // including the AF wait. Let the original event reach its normal handler.
    if ((e->type()==QEvent::TouchBegin || e->type()==QEvent::MouseButtonPress ||
         e->type()==QEvent::MouseButtonDblClick) && m_surf==SMain && m_recovery.active())
        cancelPendingRetry();
    if (m_surf==SMain && (e->type()==QEvent::Leave || e->type()==QEvent::WindowDeactivate ||
                           e->type()==QEvent::ApplicationDeactivate ||
                           (e->type()==QEvent::TouchEnd && !m_ui.mapping && static_cast<QTouchEvent*>(e)->touchPoints().isEmpty()))) {
        // A delayed up must not fire the shutter. A missing up must not
        // keep a subsequent hardware shot waiting forever for zoom to end.
        if (m_adjOpen && m_pressId>=21 && m_pressId<=23) {
            if (m_pressId==21) m_sat=m_scroll0;
            else if (m_pressId==22) m_contrast=m_scroll0;
            else m_bright=m_scroll0;
            m_adjPaintT->stop(); m_adjResetTap=false;
        }
        if (m_zoomSwApp) m_zoomTransfer.release(m_maxZoomSnap,m_zoomStep);
        m_zoomUi=m_zoomSwApp=m_zoomSwPending=false;
        m_pickNeedMousePress=m_pickNeedTouchBegin=true;
        m_ui.mouse=m_ui.touch=m_drag=m_touchScr=m_touchScrolledList=false;
        m_ui.mouseOffset=m_ui.touchOffset=QPoint();
        m_pressId=0; m_barDirty=m_railDirty=true; update();
    }
    if (m_surf==SMain && e->type()==QEvent::TouchUpdate && m_pickNeedTouchBegin && !m_ui.touch) {
        e->accept(); return true;
    }
    // A window loss can be the last event in a wheel drag.
    if (m_surf==SOpt && m_optKind!=6 && (m_drag || m_touchScr || m_touchScrolledList) &&
        (e->type()==QEvent::Leave || e->type()==QEvent::WindowDeactivate || e->type()==QEvent::ApplicationDeactivate)) {
        m_optSel=qMax(0,optAppliedIndex()); m_optScroll=m_optSel*50-117;
        m_optRowsSel=-9999; update();
    }
    if ((m_panelDownUntil || m_surf==SOpt ||
         ((m_surf==SLut || m_surf==SSettings) && !m_pickNeedMousePress)) &&
        (e->type()==QEvent::WindowDeactivate || e->type()==QEvent::ApplicationDeactivate ||
                             e->type()==QEvent::Leave)) {
        m_panelTapTimer->stop(); m_panelContact=PanelContact();
        m_panelDownUntil=0; m_pressId=0; m_pickNeedTouchBegin=m_pickNeedMousePress=true;
        m_touchScrolledList=m_touchScr=m_drag=false;
    }
    if (mapUiEvent(e)) return true;
    // On S60 the last native touch may precede all the mouse samples in
    // the same group. Only pair confirmed dual reports in the category list.
    // Never delay the option controls or turn an end into a second press.
    if (m_surf==SSettings) {
        PanelContact &g=m_panelContact;
        const QEvent::Type t=e->type();
        const bool native=t==QEvent::TouchEnd;
        if (t==QEvent::MouseButtonPress || t==QEvent::MouseButtonDblClick || t==QEvent::TouchBegin) {
            if (g.panelEnd) m_panelTapTimer->stop();
            g=PanelContact();
            g.panelPair=m_ui.touch && m_ui.mouse;
        } else if (g.panelPair && (native || t==QEvent::MouseButtonRelease)) {
            if (g.panelEnd) {
                if (g.panelEnd==(native?1:2)) { e->accept(); return true; }
                m_panelTapTimer->stop();
                g=PanelContact();
                if (!native) m_panelDownUntil=0;
            } else if (m_panelDownUntil && m_ui.panelFinger>=0 && !m_pickNeedMousePress && !m_pickNeedTouchBegin &&
                       !m_pressSwallowed && !m_drag && !m_touchScr && !m_touchScrolledList &&
                       !m_listTapCancelled && settingsScrollHit(m_press) && m_press.x()>=18) {
                QPoint target;
                bool wait=true;
                if (native) {
                    const QList<QTouchEvent::TouchPoint> &pts=static_cast<QTouchEvent*>(e)->touchPoints();
                    wait=pts.size()==1 && pts.first().state()==Qt::TouchPointReleased &&
                        pts.first().id()==m_ui.panelFinger &&
                        (pts.first().lastScreenPos()-pts.first().startScreenPos()).manhattanLength()<=4;
                    if (wait) target=pts.first().pos().toPoint();
                } else target=static_cast<QMouseEvent*>(e)->pos();
                if (wait && (!native || (target-m_press).manhattanLength()<=4)) {
                    g.panelEnd=native?1:2; g.down=m_press; g.last=target; g.pose=m_ui.pose;
                    g.stopMs=int(m_touchClk.elapsed()); g.stopScroll=m_setScroll;
                    m_panelTapTimer->start(24); // only a missing twin waits for this timer
                    e->accept(); return true;
                }
                g.panelPair=false;
            }
        }
    }
    const PcamInputRoute::Owner owner=PcamInputRoute::owner(m_surf==SLut,m_surf==SGallery,m_galView,m_surf==SDev);
    if (owner==PcamInputRoute::Grid && galleryGridEvent(e)) return true;
    if (owner==PcamInputRoute::Develop && devZoomEvent(e)) { e->accept(); return true; }
    // 2026-12-24：Qt4.8无TouchCancel；用Leave/失激活做等价的手势取消清理，避免残留pinch/惯性
    if (m_surf == SGallery && m_galView >= 0 && (e->type() == QEvent::Leave || e->type() == QEvent::WindowDeactivate || e->type() == QEvent::ApplicationDeactivate)) {
        // A release arriving after the pointer has left the window
        // cannot finish the earlier press, including a delete or save.
        m_pickNeedTouchBegin=m_pickNeedMousePress=true;
        m_pickTouchHeld=false;
        s_galTapT=0;
        if (m_galPinching || m_touchScr || m_galReanchor || m_galPinchTail) { m_pinch.due.stop(); m_zoomPath.kind=0; m_galPinching = false; m_touchScr = false; m_galReanchor = false; m_galPinchTail = false; m_touchTapHandled = true; if (m_galZoomAnimT) m_galZoomAnimT->stop(); update(); }
    }
    if (e->type() == QEvent::TouchBegin || e->type() == QEvent::TouchUpdate || e->type() == QEvent::TouchEnd) {
        // 原生触摸可直接触发 galleryTap，独立于 Qt 合成鼠标手势配对。
        if (e->type() == QEvent::TouchBegin) {
            m_pickNeedTouchBegin = m_lutPickSaving;
            m_pickTouchHeld = m_lutPickSaving;
            // Do not let a press outlive the guard or a pending deletion.
            // Preserve the Back button and left-edge return gesture.
            if (m_surf==SGallery && m_galView>=0 &&
                (!m_galPendingDel.isEmpty() || (!m_lutPickGallery && m_photo.deleteBlocked()) ||
                 ((!m_lutPickGallery || !m_clickPageReady) && QDateTime::currentMSecsSinceEpoch()<m_pageGuard.deadline()))) {
                const QList<QTouchEvent::TouchPoint> &down=static_cast<QTouchEvent*>(e)->touchPoints();
                const int off=galHeaderOff(m_photo.navigationZoom(m_galZoom));
                const QPoint pos=down.isEmpty() ? QPoint() : down.first().pos().toPoint();
                const bool back=down.size()==1 && (pos.x()<18 || QRect(0,-off,80,44).contains(pos));
                if ((!m_galPendingDel.isEmpty() && !back) ||
                    (down.size()==1 && GalleryLayout(portrait()).action(off).contains(pos))) {
                    m_pickNeedTouchBegin=m_pickTouchHeld=m_pickNeedMousePress=true;
                    GLOG("INPUT gallery action blocked at press");
                }
            }
        }
        if (m_pickNeedTouchBegin) {
            if (e->type() == QEvent::TouchEnd) m_pickTouchHeld = false;
            e->accept(); return true;
        }
        if (!m_optTrans && e->type() == QEvent::TouchBegin) m_optTransSwallowTouch = false;   // 上一手势中断，新的 TouchBegin 重新判定
        if (m_optTrans || m_optTransSwallowTouch) {   // 2026-12-25/26：转场中开始的触摸要整段吞到抬指，防动画结束后用旧 m_touchStart 触发选项
            if (e->type() == QEvent::TouchBegin) m_optTransSwallowTouch = true;
            if (e->type() == QEvent::TouchEnd) {
                QTouchEvent *te0 = static_cast<QTouchEvent *>(e);
                const QList<QTouchEvent::TouchPoint> &p0 = te0->touchPoints();
                bool anyActive = false;
                for (int k = 0; k < p0.size(); ++k) if (p0[k].state() != Qt::TouchPointReleased) { anyActive = true; break; }
                if (!anyActive) m_optTransSwallowTouch = false;
            }
            e->accept(); return true;
        }
        QTouchEvent *te = static_cast<QTouchEvent *>(e);
        const QList<QTouchEvent::TouchPoint> &pts = te->touchPoints();
        // 素材库全屏看图：双指缩放 / 单指移动；不再走列表滚动路径
        if (m_surf == SGallery && m_galView >= 0) {
            // Qt4.8 Symbian：touchPoints 含 state==Released 的已抬指。必须只看活动点，否则抬一指后仍按双指中心/距离算，
            // 余指无法平移；主指先抬时也可能把余指当点击。
            QList<QTouchEvent::TouchPoint> act;
            for (int k = 0; k < pts.size(); k++) if (pts[k].state() != Qt::TouchPointReleased) act.append(pts[k]);
            // A short contact can arrive as just the initial pair and a
            // release. Consume the measured last distance once, only for
            // the same original IDs before any update or with one contact pending.
            bool ending=false, usedEnd=false;
            if (m_galPinching && (m_photo.watchPinchRelease() || (m_pinch.tail && m_pinch.due.isActive())) && act.size()<2 && pts.size()==2 &&
                e->type()!=QEvent::TouchBegin) {
                const int a=pts.at(0).id(), b=pts.at(1).id();
                ending=qMin(a,b)==m_galPinchId0 && qMax(a,b)==m_galPinchId1 &&
                    (act.isEmpty() || act.first().state()==Qt::TouchPointMoved ||
                                      act.first().state()==Qt::TouchPointStationary) &&
                    PcamPhoto::validPinchPair(pts.at(0).pos(),pts.at(1).pos(),GalleryLayout(portrait()).screen().size());
            }
            if (act.size()>=2 || ending) {
                const QList<QTouchEvent::TouchPoint> &pair=ending ? pts : act;
                const int a=pair.at(0).id(), b=pair.at(1).id();
                const int first=qMin(a,b), second=qMax(a,b);
                const QPointF p0=pair.at(a==first?0:1).pos(), p1=pair.at(a==first?1:0).pos();
                const bool samePair = m_galPinching && first==m_galPinchId0 && second==m_galPinchId1 &&
                    pair.at(0).state()!=Qt::TouchPointPressed && pair.at(1).state()!=Qt::TouchPointPressed;
                if (!samePair) {
                    const QPointF dd=p1-p0;
                    const qreal squared=dd.x()*dd.x()+dd.y()*dd.y();
                    if (first<0 || first==second || squared<1 ||
                        !PcamPhoto::validPinchPair(p0,p1,GalleryLayout(portrait()).screen().size())) {
                        // Wait for a real pair. A lone survivor can only pan.
                        m_pinch.due.stop(); m_zoomPath.kind=0; s_galTapT=0;
                        m_photo.watchPinchRelease(false); m_photo.takeHeader();
                        m_galPinching=m_touchScr=false;
                        m_galReanchor=m_galPinchTail=m_touchTapHandled=m_listTapCancelled=true;
                        m_pickNeedMousePress=true;
                        te->accept(); return true;
                    }
                    const QPointF c=(p0+p1)*0.5;
                    const qreal d=sqrt(squared);
                    m_photo.watchPinchRelease(!m_galPinching && pts.size()==2);
                    m_galPinching = true; if (m_galZoomAnimT) m_galZoomAnimT->stop(); s_galTapT = 0; m_touchScr = false; m_galReanchor = false; m_galFling = false; m_galFlingVX = 0; m_galFlingVY = 0; m_galPinchId0 = first; m_galPinchId1 = second;
                    m_galZoom0 = m_galZoom; m_galPinchDist0 = d;
                    m_galPinchCenter0 = c; m_galPan0 = m_galPan;
                    const QRect vp=galViewArea(m_galZoom0,portrait());
                    m_pinch.begin(p0,p1,m_photo.watchPinchRelease());
                    m_zoomPath.begin(1,(c-QRectF(vp).center()-m_galPan0)/m_galZoom0);
                    
                    // Keep the same photo's decode through re-grips. Navigation cancels it.
                    m_photo.zoomIntent();
                    GLOG(QString("GAL pinch start zoom=%1 dist=%2 ids=%3,%4 states=%5,%6 points=%7 type=%8")
                        .arg(m_galZoom, 0, 'f', 2).arg(d, 0, 'f', 1).arg(a).arg(b)
                        .arg(int(pair.at(0).state())).arg(int(pair.at(1).state())).arg(pts.size()).arg(int(e->type())));
                } else if (ending || e->type()==QEvent::TouchUpdate) {
                    const bool ready=m_pinch.ready(p0,p1);
                    usedEnd=ending && m_pinch.changed;
                    if (ready || usedEnd) onPinchFrame();
                    if (!ending) m_photo.watchPinchRelease(false);
                }
                if (!ending) { te->accept(); return true; }
            }
            if (m_galPinching) {
                const bool pending=m_pinch.due.isActive();
                if (pending) onPinchFrame();
                // At fit only the overshoot may settle. Old velocity must not zoom back in.
                const qreal velocity=pending || usedEnd || m_galZoom<=1.01 ? 0 : m_pinch.releaseSpeed();
                if (m_zoomPath.kind==1) {
                    GLOG(QString("GAL spread ms/z100/x/y")+m_zoomPath.report());
                    m_zoomPath.kind=0;
                }
                GLOG(QString("GAL pinch end zoom=%1 vel=%2 tail=%3").arg(m_galZoom,0,'f',2)
                     .arg(velocity,0,'f',2).arg(int(usedEnd)));
                m_galPinching=false; m_galReanchor=true; m_galPinchTail=true;
                m_touchTapHandled=true; m_touchScr=false;
                if (!m_photo.hasFrame()) {
                    m_galZoom=qBound(qreal(1),m_galZoom,qreal(10));
                    m_galPan=QPointF();
                } else if (qAbs(velocity)>0.12 || m_galZoom<1.0 || m_galZoom>10.0) {
                    const qreal tz=qBound(qreal(1),qreal(m_galZoom+velocity*0.22),qreal(10));
                    if (qAbs(tz-m_galZoom)>0.02) {
                        m_galZoomAnimFrom=m_galZoom; m_galZoomAnimTo=tz; m_galZoomAnimDur=260;
                        m_galZoomAnimPanFrom=m_galPan;
                        const QRect gvT=galViewArea(tz,portrait());
                        qreal mxT=0,myT=0;
                        galPanMax(m_galFitW*tz,m_galFitH*tz,gvT,&mxT,&myT,tz);
                        m_galZoomAnimPanTo=QPointF(mxT>0 ? qBound(-mxT,m_galPan.x(),mxT) : qreal(0),myT>0 ? qBound(-myT,m_galPan.y(),myT) : qreal(0));
                        m_galZoomAnimClock.restart();
                        if (m_galZoomAnimT) m_galZoomAnimT->start();
                    }
                }
                m_pinch.due.stop();
                if (act.isEmpty()) {
                    if (m_photo.hasFrame()) update();
                    te->accept(); return true;
                }
            }
            // Re-anchoring already requested the smooth frame. The last
            // stationary finger still needs the full release/ownership path.
            const bool settledTail=e->type()==QEvent::TouchEnd && act.isEmpty() &&
                m_galPinchTail && !m_galReanchor && m_touchTapHandled && !m_touchScr &&
                !m_galFling && !m_galZoomAnimT->isActive() && m_photo.hasFrame() &&
                m_galPan==m_galPanAtTouch;
            const qreal controlsZoom=m_photo.navigationZoom(m_galZoom);
            // A second contact can arrive already lifted. The remaining
            // finger may pan but cannot inherit or finish a tap. Keep the
            // empty-end fallback for navigation on older touch drivers.
            bool mixed=pts.size()>1 || (pts.isEmpty() && e->type()!=QEvent::TouchEnd);
            if (pts.size()==1) {
                const QTouchEvent::TouchPoint &p=pts.first();
                if (e->type()==QEvent::TouchBegin) mixed=p.state()!=Qt::TouchPointPressed;
                else mixed=!m_photo.ownsContact(p.id()) || (e->type()==QEvent::TouchUpdate &&
                    (p.state()==Qt::TouchPointPressed || p.state()==Qt::TouchPointReleased));
            }
            if (mixed && !m_galPinchTail) {
                m_galPinchTail=m_touchTapHandled=m_listTapCancelled=true;
                m_photo.takeHeader(); s_galTapT=0;
            }
            const bool ended=e->type()==QEvent::TouchEnd;
            if (m_galPinchTail && ended) m_pickNeedMousePress=true;
            const QPointF pos=!act.isEmpty() ? act.first().pos() : (pts.isEmpty() ? QPointF(m_touchLast) : pts.last().pos());
            const QPoint ip(pos.x(),pos.y());
            if (m_galReanchor && !act.isEmpty()) {
                m_galReanchor = false; m_touchStart = m_touchLast = ip; m_touchScr = false; m_galPanAtTouch = m_galPan; if (m_photo.hasFrame()) update();
                if (ended) { te->accept(); return true; }
            }
            if (act.isEmpty() || ended) {
                bool isTap = false;
                const qint64 priorTap=s_galTapT;
                const GalleryLayout layout(portrait());
                const int off=galHeaderOff(controlsZoom);
                const QRect actionBox=layout.action(off);
                if (actionBox.contains(m_touchStart) && (m_ui.contacts.actionUnsafe() ||
                    pts.isEmpty() || !actionBox.contains(ip) ||
                    (ip-m_touchStart).manhattanLength()>16)) m_listTapCancelled=true;
                if (ended && !m_listTapCancelled && !m_touchTapHandled && !m_galPinchTail &&
                    !m_touchScr && (ip-m_touchStart).manhattanLength()<=16) {
                    if (actionBox.contains(m_touchStart)) m_pickNeedTouchBegin=true;
                    // Only a single released contact can authorize a header action.
                    const int finger=act.isEmpty() && pts.size()==1 ? pts.first().id() : -2;
                    if (layout.actionAligned(m_touchStart,ip,off,m_lutPickGallery,
                            m_photo.takeHeader(finger),controlsZoom<=1.01 && m_galFiles.size()>1))
                        galleryTap(ip);
                    isTap = true;
                }
#ifdef Q_OS_SYMBIAN
                if (ended && act.isEmpty() && m_touchScr) {   // 审计修复：用自管惯性替代坐标不匹配的AKN物理（原实现pan只能向一个方向，底部看不到还会自动回弹向下）
                    const qint64 ft = QDateTime::currentMSecsSinceEpoch();
                    if (ft - m_galTouchLastT > 120) { m_galFlingVX = 0; m_galFlingVY = 0; }
                    const qreal zf = qBound((qreal)0.45, (qreal)2.5 / qMax((qreal)1.0, m_galZoom), (qreal)1.0);   // 高倍细节平移惯性减弱，便于精确移动
                    m_galFlingVX = qBound((double)-1.2, (double)(m_galFlingVX * 0.75 * zf), (double)1.2); m_galFlingVY = qBound((double)-1.2, (double)(m_galFlingVY * 0.75 * zf), (double)1.2);   // 惯性封顶 1.2px/ms
                    m_galFling = m_photo.hasFrame() && (qAbs(m_galFlingVX) > 0.02 || qAbs(m_galFlingVY) > 0.02); m_galFlingT = ft;
                    if (m_galFling) { if (m_galT && m_galT->interval() != 16) m_galT->setInterval(16); if (m_galT && !m_galT->isActive()) m_galT->start(); }   // 16ms平滑惯性帧
                    GLOG(QString("GAL pan release vel=(%1,%2) fling=%3").arg(m_galFlingVX, 0, 'f', 2).arg(m_galFlingVY, 0, 'f', 2).arg(m_galFling ? 1 : 0));
                }
#endif
                m_touchScr = false; m_galReanchor = false;   // m_galPinchTail 留到合成 mouseRelease 消费（防止其再按 tapDist 误触 galleryTap）
                if (isTap) m_touchTapHandled = true;
                // Arming a double tap changes no pixels. Do not redraw the zoomed
                // photo synchronously between the two releases.
                const bool animating=isTap && m_galZoomAnimT && m_galZoomAnimT->isActive() && m_galZoomAnimDur==220;
                if (!settledTail && !animating && (!isTap || !s_galTapT || s_galTapT==priorTap)) update();
                te->accept(); return true;
            }
            if (e->type() == QEvent::TouchBegin) {
                m_listTapCancelled=mixed;
                m_photo.armHeader(photoPressKey(ip,galHeaderOff(controlsZoom)),m_ui.mouse,act.first().id());
                m_touchStart = m_touchLast = ip; m_touchScr = false;
                if (m_galFling) update(); // finish smoothing a stopped pan even on a stationary tap
                m_galPanAtTouch = m_galPan; m_touchTapHandled = mixed; m_galReanchor = false; m_galPinchTail = mixed; m_touchScrolledList = false;
                m_galFling = false; m_galFlingVX = 0; m_galFlingVY = 0; m_galTouchLastT = QDateTime::currentMSecsSinceEpoch();
                if (m_galT && m_galT->interval() != 50) m_galT->setInterval(50);
            } else if (e->type() == QEvent::TouchUpdate) {
                if ((ip-m_touchStart).manhattanLength()>16) m_listTapCancelled=true;
                const QPoint panPrev = m_touchLast;
                m_touchLast = ip;
                // Short taps and taps during a reset share TouchEnd's 16px
                // tolerance. A held finger can still fine-pan from 4px.
                const bool finePan = !m_touchScr && !m_galPinchTail && controlsZoom>1.01 &&
                    panPrev!=ip && panPrev!=m_touchStart && !(m_galZoomAnimT && m_galZoomAnimT->isActive()) &&
                    QDateTime::currentMSecsSinceEpoch()-m_galTouchLastT>120;
                const int panSlop = !finePan && !m_galPinchTail &&
                    !GalleryLayout(portrait()).action(galHeaderOff(controlsZoom)).contains(m_touchStart) ? 16 : 4;
                if (!m_touchScr && (ip - m_touchStart).manhattanLength() > panSlop) {
                    // Take over at the current animation frame, never at the
                    // older press position. A tap itself does not change pan.
                    if (m_galZoomAnimT && m_galZoomAnimT->isActive()) m_galZoomAnimT->stop();
                    m_galPanAtTouch=m_galPan;
                    m_touchScr=true; s_galTapT=0; m_touchTapHandled=false;
                }
                if (m_touchScr && m_photo.hasFrame()) {
                    const qint64 flingNow = QDateTime::currentMSecsSinceEpoch(); const qint64 flingDt = flingNow - m_galTouchLastT;
                    if (flingDt > 0) {
                        if (flingDt < 200) {
                            qreal ax = (ip.x() - panPrev.x()) / (qreal)flingDt, ay = (ip.y() - panPrev.y()) / (qreal)flingDt;
                            ax = qBound((double)-1.4, (double)ax, (double)1.4); ay = qBound((double)-1.4, (double)ay, (double)1.4);   // 审计修复：单事件极短dt会算出几十px/ms→∞ 惯性过大，硬夹速度
                            m_galFlingVX = m_galFlingVX * 0.65 + ax * 0.35; m_galFlingVY = m_galFlingVY * 0.65 + ay * 0.35;
                        } else { m_galFlingVX = 0; m_galFlingVY = 0; }
                        m_galTouchLastT = flingNow;
                    }
                    m_galPan = m_galPanAtTouch + (ip - m_touchStart);
                    const QRect gva = galViewArea(m_galZoom, portrait());
                    qreal mx = 0, my = 0; galPanMax(m_galFitW * m_galZoom, m_galFitH * m_galZoom, gva, &mx, &my, m_galZoom);
                    m_galPan.setX(mx>0 ? qBound(-mx,m_galPan.x(),mx) : qreal(0)); m_galPan.setY(my>0 ? qBound(-my,m_galPan.y(),my) : qreal(0));
                    { static qint64 s_lastGalPanUpd = 0; const qint64 panNow = QDateTime::currentMSecsSinceEpoch(); if (panNow < s_lastGalPanUpd || panNow - s_lastGalPanUpd >= 24) { s_lastGalPanUpd = panNow; update(gva); } }   // 平移合并刷新24ms，防触摸高频重绘堆积
                }
            }
            te->accept(); return true;
        }
        if (m_surf == SOpt && pts.size() > 1) {
            // Keep an established wheel drag's release behavior. Both
            // contacts then retire below, including the mirror of a tap.
            if (m_touchScr && m_optKind!=6) startOptWheelSnap();
        }
        // LUT list gestures already belong to galleryGridEvent. Reuse
        // the same down/up guards for native-only and paired panel input.
        const bool panelInput=(m_surf==SSettings || m_surf==SLut || m_surf==SOpt);
        // Retain an invalid down only as a veto for its mouse mirror.
        if (panelInput && (pts.size()>1 || (pts.size()==1 && e->type()!=QEvent::TouchBegin &&
            (m_ui.panelFinger<0 || pts.first().id()!=m_ui.panelFinger ||
             (e->type()==QEvent::TouchEnd && pts.first().state()!=Qt::TouchPointReleased))))) {
            m_panelDownUntil=0; m_pressId=0; m_listTapCancelled=true;
            m_touchScr=m_touchScrolledList=m_drag=false;
            m_pickNeedMousePress=m_pickNeedTouchBegin=true; te->accept(); return true;
        }
        if (panelInput && pts.isEmpty() && m_panelDownUntil) {
            m_panelDownUntil=0; m_pressId=0; m_pickNeedMousePress=m_pickNeedTouchBegin=true;
        }
        if (pts.isEmpty()) {   // 有些平台/取消路径的 TouchEnd 会带空点集：照样收尾，别让 m_touchScr 留到下一次触摸
            // 空点集结束的设置拖动仍须吞掉后续合成 release，即使撞边或回到原位。
            if (m_surf == SSettings && m_touchScrolledList) m_touchTapHandled = true;
            if (m_surf == SOpt && m_touchScr && m_optKind != 6) {
                m_touchTapHandled = true; m_drag = false; startOptWheelSnap();
            }
            m_touchScr = false; m_touchScrolledList = false; m_galPinching = false; m_galReanchor = false; m_galPinchTail = false;
            te->accept(); return true;
        }
        if (pts.size() == 1) {                              // 单指：滚动；多指不做处理（双指缩放已废弃）
            const QPoint ip(pts[0].pos().x(), pts[0].pos().y());
            if (m_surf==SLut && m_pressId==52 && m_panelDownUntil && e->type()==QEvent::TouchUpdate &&
                (pts.first().id()!=m_ui.panelFinger || (pts.first().state()!=Qt::TouchPointMoved &&
                 pts.first().state()!=Qt::TouchPointStationary))) m_listTapCancelled=true;
            if (e->type() == QEvent::TouchBegin) {
                const bool twin=m_ui.mouse && !m_pickNeedMousePress && (m_press-ip).manhattanLength()<=24;
                if (!twin) m_listTapCancelled=false;
                m_touchStart = m_touchLast = ip;
                if (m_surf == SSettings) m_scroll0 = m_setScroll;
                else if (m_surf == SOpt) m_scroll0 = m_optScroll;
                else if (m_surf == SLut) { m_scroll0=m_lutScroll; m_lutFoldScroll0=m_lutFoldScroll; }
                else if (m_surf == SGallery && m_galView<0) m_scroll0=m_galScroll;
                m_touchScr = false;
                m_touchTapHandled = false;   // v1.22 r120 修订：新手势开始 → 清去重标记
                m_touchScrolledList = false;
                m_lastDy = 0;
                if (!panelInput || m_surf==SLut) { m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0; }
                m_optSnap = false;
                m_touchClk.start(); m_tsN = 1; m_tsY[0] = ip.y(); m_tsT[0] = 0;   // r14：开始速度采样
                if (panelInput) {
                    m_ui.panelFinger=pts.first().id();
                    if (pts.first().state()!=Qt::TouchPointPressed) m_ui.panelFinger=-1;
                    m_panelDownUntil=0;
                    if (!twin) {
                        QMouseEvent down(QEvent::MouseButtonPress,ip,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
                        mousePressEvent(&down);
                    }
                    if (m_ui.panelFinger<0) m_listTapCancelled=true;
                    if (m_pressSwallowed || m_pickNeedMousePress) {
                        m_pickNeedMousePress=m_pickNeedTouchBegin=m_pickTouchHeld=true;
                        m_pressId=0;
                    } else m_panelDownUntil=QDateTime::currentMSecsSinceEpoch()+120;
                    te->accept(); return true;
                }
            } else if (e->type() == QEvent::TouchUpdate) {
                if ((m_surf==SSettings || m_surf==SLut || m_surf==SOpt) &&
                    (ip-m_touchStart).manhattanLength()>16) m_listTapCancelled=true;
                const qint64 tt = m_touchClk.elapsed();
                if (m_tsN < 8) { m_tsY[m_tsN] = ip.y(); m_tsT[m_tsN] = tt; m_tsN++; }
                else { for (int k = 1; k < 8; k++) { m_tsY[k - 1] = m_tsY[k]; m_tsT[k - 1] = m_tsT[k]; } m_tsY[7] = ip.y(); m_tsT[7] = tt; }
                const bool verticalList=(m_surf==SSettings || m_surf==SLut || m_surf==SOpt ||
                                         (m_surf==SGallery && m_galView<0));
                if (!m_touchScr && (verticalList ? qAbs(ip.y()-m_touchStart.y())>4 :
                     (ip-m_touchStart).manhattanLength()>4)) m_touchScr=true;
                // 左缘起手横向右滑=返回：不进入列表滚动，TouchEnd统一执行 edgeBackSwipe（放大看图时左缘是平移）
                const bool edgeListSurf = (m_surf == SOpt || m_surf == SLut || m_surf == SGallery || m_surf == SSettings);
                if (edgeListSurf && m_touchStart.x() < 18 && (ip.x() - m_touchStart.x()) > 8 && qAbs(ip.x() - m_touchStart.x()) > qAbs(ip.y() - m_touchStart.y())
                    && !(m_surf == SGallery && m_galView >= 0 && m_galZoom > 1.01)) { m_touchScr = false; te->accept(); return true; }
                if (m_touchScr) {
                    const int dy = ip.y() - m_touchLast.y();
                    m_touchLast = ip;
                    m_lastDy = dy;
                    const int surf = (m_surf == SOpt) ? 1 : (m_surf == SLut ? 2 : (m_surf == SGallery ? 3 :
                        (m_surf == SSettings && settingsScrollHit(m_touchStart) ? 4 : 0)));
                    if (surf) {
                        // LUT 页：顶栏/预览图区域起手不滚动（与鼠标路径门控一致，保留返回按钮与预览区点击语义）
                        if (surf==3 && m_galView<0 && m_touchStart.y()<46) {
                            // The gallery header never scrolls the grid. Dispatch only on mouse release.
                            m_touchScr=false; te->accept(); return true;
                        } else if (surf == 2 && (m_touchStart.y() < 48 || m_touchStart.x() >= 292)) { /* 不消费，交回合成鼠标路径 */ }
                        else {
                            if (surf == 2) m_lutScrFold = (m_touchStart.x() < 140);
                            // 同一触点先发 mouseMove 时扣掉已移动部分，不叠加第一段。
                            int step=dy;
                            if (!m_touchScrolledList) {
                                if (surf==1) step+=m_optScroll-m_scroll0;
                                else if (surf==2) step+=m_lutScrFold ? m_lutFoldScroll-m_lutFoldScroll0 : m_lutScroll-m_scroll0;
                                else if (surf==3) step+=m_galScroll-m_scroll0;
                                else if (surf==4) step+=m_setScroll-m_scroll0;
                            }
                            listScroll(surf, step); m_touchScrolledList = true;   // 审计修复：进入列表滚动/到边界拖动一律吞合成 tap，避免 5–16px 边界拖动误选
                            te->accept(); return true;
                        }
                    }
                    // 主界面（surf==0）：不消费触摸，交给 Qt 合成鼠标事件（变焦滑条拖动等仍走鼠标路径）
                }
            } else {                                        // TouchEnd
                {   // 左缘右滑返回（列表/选项页/素材库网格）：优先于滚动/惯性处理
                    const int edx = ip.x() - m_touchStart.x(), edy = ip.y() - m_touchStart.y();
                    const bool surfEdge = (m_surf == SOpt || m_surf == SLut || m_surf == SGallery || m_surf == SSettings);
                    if (surfEdge && m_touchStart.x() < 18 && edx > 90 && qAbs(edx) > qAbs(edy)
                        && !(m_surf == SGallery && m_galView >= 0 && m_galZoom > 1.01)) {
                        m_touchScr = false; m_touchScrolledList = false; m_touchTapHandled = true; m_drag = false; te->accept();
                        GLOG(QString("EDGE touch back surf=%1 dx=%2").arg((int)m_surf).arg(edx));
                        edgeBackSwipe(); return true;
                    }
                }
                // Settings category column only. S60 can batch a complete
                // flick into an end point, or expose it only in screen history.
                // Keep option taps, the back strip and real drags independent.
                if (m_surf==SSettings && m_panelDownUntil && !m_pickNeedMousePress &&
                    !m_touchScrolledList && !m_touchScr && !m_listTapCancelled && !m_drag &&
                    settingsScrollHit(m_touchStart) && m_touchStart.x()>=18 &&
                    pts.first().id()==m_ui.panelFinger && pts.first().state()==Qt::TouchPointReleased) {
                    bool quiet=true;
                    for (int sample=1;sample<m_tsN;++sample)
                        if (qAbs(m_tsY[sample]-m_touchStart.y())>4) quiet=false;
                    QPoint travel=ip-m_touchStart;
                    bool history=false;
                    if (travel.manhattanLength()<=4) {
                        const QTouchEvent::TouchPoint &pt=pts.first();
                        const QPoint a=pt.startScreenPos().toPoint(), b=pt.lastScreenPos().toPoint(), c=pt.screenPos().toPoint();
                        const QRect screen(0,0,640,360);
                        if (!a.isNull() && !b.isNull() && !c.isNull() && screen.contains(a) &&
                            screen.contains(b) && screen.contains(c) &&
                            (m_ui.display(a).toPoint()-m_touchStart).manhattanLength()<=2 &&
                            (m_ui.display(c).toPoint()-ip).manhattanLength()<=2) {
                            travel=m_ui.display(b).toPoint()-m_ui.display(a).toPoint();
                            history=true;
                        }
                    }
                    if (quiet && qAbs(travel.y())>24 && qAbs(travel.y())>qAbs(travel.x())) {
                        int dy=travel.y();
#ifdef PCAM_TARGET_N8
                        dy+=dy<0 ? 24 : -24;
#endif
                        listScroll(4,dy+(m_setScroll-m_scroll0));
                        m_touchScr=m_touchScrolledList=m_listTapCancelled=true;
                        m_tsY[1]=m_touchStart.y()+dy; m_tsT[1]=m_touchClk.elapsed(); m_tsN=2;
                        if (m_setScroll==m_scroll0 || m_tsT[1]>=160) m_tsN=1; // no stale launch
                        GLOG(QString("SET final dy=%1 history=%2").arg(dy).arg(int(history)));
                    }
                }
                if (panelInput) {
                    const bool armed=m_panelDownUntil!=0;
                    m_panelDownUntil=0;
                    if (!m_touchScrolledList) {
                        m_touchScr=false;
                        if (m_surf==SLut && m_pressId==52 &&
                            (!m_fg || m_ui.contacts.actionUnsafe() || m_ui.panelFinger<0 ||
                             pts.first().id()!=m_ui.panelFinger || pts.first().state()!=Qt::TouchPointReleased ||
                             lutHeaderAction(m_touchStart)!=2 || (ip-m_touchStart).manhattanLength()>16)) {
                            m_pickNeedMousePress=true;m_pressId=0;m_listTapCancelled=true;
                        }
                        if (armed && !m_pickNeedMousePress) {
                            QMouseEvent up(QEvent::MouseButtonRelease,ip,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
                            mouseReleaseEvent(&up);
                        }
                        te->accept(); return true;
                    }
                    m_listTapCancelled=true;
                }
                // A completed native list drag owns its release only. Keep
                // its inertia samples, reject a mirrored up, and let the next
                // independent mouse press act even if its source changed.
                const bool didScroll=m_touchScrolledList;
                if (didScroll && (m_surf==SSettings || m_surf==SOpt)) {
                    m_touchScrolledList=false;
                    m_pickNeedMousePress=true;
                    m_touchTapHandled=true; m_pressId=0; m_drag=false;
                }
                if (m_touchScr) {
                    m_touchScr = false;
                    const int surf = (m_surf == SOpt) ? 1 : (m_surf == SLut ? 2 : (m_surf == SGallery ? 3 :
                        (m_surf == SSettings && settingsScrollHit(m_touchStart) ? 4 : 0)));
                    if (surf) {
                        // Grid and panel owners already consumed taps above.
                        if (!didScroll) { te->accept(); return true; }   // v1.22 r120 修订：非列表区起手滑动 → 不起惯性
                        if (m_surf == SOpt && m_optKind != 6) { startOptWheelSnap(); te->accept(); return true; }   // 滚动松手 → 吸附中心线并应用
                        // r14：用「t−y 采样」算真实速度（px/ms → px/16ms），不再用最后一段位移 ×1.5 拍脑袋
                        int sp = 0;
                        const qint64 now = m_touchClk.elapsed();
                        if (m_tsN >= 2) {
                            const int ly = m_tsY[m_tsN - 1]; const qint64 lt = m_tsT[m_tsN - 1];
                            int k = m_tsN - 2;
                            while (k > 0 && lt - m_tsT[k] < 90) k--;          // 取 ~90ms 内的最早采样
                            const qint64 dt = lt - m_tsT[k];
                            if (dt >= 8 && now - lt < 70)                     // 松手前指尖已停住 → 不发惯性
                                sp = (ly - m_tsY[k]) * 16 / (int)dt;          // px / 16ms
                        }
                        m_kinSurf = surf; m_kinSpeed = qBound(-48, sp, 48);
                        if (m_kinSpeed >= 3 || m_kinSpeed <= -3) { m_kinAcc = 0; m_kinClk.start(); m_kinT->start(); }
                        else if (surf == 3) update(GalleryLayout(portrait()).grid());   // 2026-12-23：无惯性松手补平滑帧
                        m_drag = false;
                        te->accept();
                        return true;
                    }
                }
                m_touchScr = false;
            }
        }
    }
    return QWidget::event(e);
}
