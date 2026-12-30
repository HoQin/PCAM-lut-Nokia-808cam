// Pcam portrait layout. Keep the native ECam window, focus ROI and camera orientation unmodified.
void PCamWindow::requestUiPose(int value)
{
    m_ui.sensor = value;
    m_ui.requested = m_ui.preferred();
    if (m_fg && !m_ui.scheduled && m_ui.requested != m_ui.pose) {
        m_ui.scheduled = true;
        QTimer::singleShot(0, this, SLOT(applyUiPose()));
    }
}
void PCamWindow::applyUiPose()
{
    m_ui.scheduled = false;
    if (!m_fg || m_ui.pose == m_ui.requested) return;
    // Finish a gesture in its original coordinate system. Never replay a release on another button.
    if (m_ui.mouse || m_ui.touch || m_ui.mapping || m_optTrans || m_optSnap ||
        (m_surf==SDev && (m_devCancel || m_devDiscardPending || m_devConfirmWait || m_devFade)) || m_lutPickSaving ||
        m_captureCmdPending || m_camState == CamEngine::Capturing) {
        m_ui.scheduled = true;
        QTimer::singleShot(90, this, SLOT(applyUiPose()));
        return;
    }
    const bool wasPortrait = portrait();
    m_ui.pose = m_ui.requested;
    resetUiFonts();
    startUiSlide();
    m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0;
    m_touchScr = false; m_drag = false; m_touchScrolledList = false;
    m_pressId = 0; m_touchTapHandled = false; m_optTransSwallowTouch = false;
    m_lutLastTapT = m_devLastTapT = s_galTapT = 0;
    m_clickPageReady = false; m_pickNeedMousePress = true;
    m_barDirty = m_railDirty = true;
    m_railPaintedThumb=-1;   // 只旋转素材缩略图，快门和设置保留物理位置。
    if (m_surf == SSettings && wasPortrait != portrait()) {
        // Keep the selected row visible when the viewport changes by 280 px.
        int offset=m_setScroll;
        if (m_setSel>=0) {
            const int row=m_setSel*46;
            offset=qBound(row-(portrait()?578:298)+46,offset,row);
        }
        m_setScroll=qBound(0,offset,SetCount*46-(portrait()?578:298));
    }
    if (m_surf == SGallery) resetGalleryOrientation(wasPortrait);
    if (m_surf == SDev && wasPortrait != portrait()) clearDevZoom();
#ifndef PCAM_TARGET_N8
    m_openWheel = QImage();
#endif
    GLOG(QString("UI pose=%1 surface=%2").arg(m_ui.pose).arg(int(m_surf)));
    QWidget::update();
}

void PCamWindow::update(const QRect &area)
{
    // Never advance just one part of the moving controls.
    if (m_ui.travel) { QWidget::update(); return; }
    if (!portrait()) {
        // A moving layer is a single image. A marquee or slider timer must not advance just a strip.
        if (m_surf == SDev && (m_devFade || m_devBusy || m_devCancel || m_devConfirmWait ||
            m_dz.active || m_dz.zoom > 1.01) && area.height() < 360 && area.x() < 480) {
            QWidget::update(area.united(QRect(0,0,480,360))); return;
        }
        QWidget::update(area); return;
    }
    if (m_surf == SDev && !m_devCancel && area.x()==0 && area.width()==480) {
        const bool moving=m_devFade || m_devBusy || m_devConfirmWait || m_dz.active || m_dz.zoom>1.01;
        QRect box(0,0,360,480);
        if (!moving && area.height()==68) box = QRect(0,206,360,68);
        if (!moving && area.height()==40) box = QRect(0,0,360,40);
        QWidget::update(m_ui.transform().mapRect(box)); return;
    }
    if (m_surf==SGallery && m_galView<0 && QRect(0,46,360,594).contains(area)) {
        QWidget::update(m_ui.transform().mapRect(area)); return;
    }
    if (m_surf == SSettings && area==QRect(0,50,140,590)) {
        QWidget::update(m_ui.transform().mapRect(area)); return;
    }
    // Project the button damage, including its pressed displacement, onto the sensor plane.
    // The camera still invalidates the whole viewfinder for every incoming frame.
    if (m_surf==SMain && !m_adjOpen && !m_optTrans) {
        // This strip is specified in camera/glass coordinates, not the rotating page.
        if (m_zoomUi && area==QRect(62,24,96,314)) {
            QWidget::update(QRect(48,8,100,344)); return;
        }
        QRect button;
        if (area==QRect(278,314,84,46)) button=m_ui.adj().adjusted(-3,-1,1,1);
        else if (area==QRect(114,1,200,26) || area==QRect(326,1,200,26))
            button=m_ui.pill(area.x()==114?0:1).adjusted(-1,-1,1,1);
        else if (area.x()==0 && ((area.width()==76 && area.height()==54) || area==QRect(0,25,150,314)))
            button=QRect(0,16+m_ui.barOffset(),80,330);
        if (button.isValid()) { QWidget::update(m_ui.transform().mapRect(button)); return; }
    }
    if (m_surf == SMain && !m_adjOpen && !m_optTrans && area.x()>=480) {
        QWidget::update(area); return;
    }
    QWidget::update();
}

QPointF PCamWindow::uiPoint(const QPointF &raw, bool begin)
{
    const QPointF d=m_ui.display(raw);
    const QPoint p=d.toPoint();
    if (m_surf==SMain) {
        if (begin) {
            m_ui.start=p; m_ui.focus=raw.toPoint();
            m_ui.logical=m_adjOpen ? UprightUi::adjustPoint(p) : m_ui.mainPoint(p,m_ui.focus);
        }
        QPoint delta=p-m_ui.start;
        if (m_adjOpen && m_ui.logical.x()>=150 && m_ui.logical.x()<=490)
            delta.rx()=UprightUi::adjustX(p.x())-m_ui.logical.x();
        return m_ui.logical+delta;
    }
    if (m_surf==SLut) {
        if (begin) { m_ui.start=p; m_ui.logical=UprightUi::lutPoint(p); }
        if (m_ui.start.x()<18 && m_ui.start.y()>=47 && (m_ui.start.y()<353 || m_ui.start.x()<10)) return QPoint(p.x(),47);
        // Save and back are never reachable by drifting off the list or the effect card.
        if (m_ui.start.y()>=47 && m_ui.logical.y()+p.y()-m_ui.start.y()<47) return QPoint(m_ui.logical.x()+p.x()-m_ui.start.x(),47);
        return m_ui.logical+p-m_ui.start;
    }
    if (m_surf==SOpt) {
        if (begin) { m_ui.start=p; m_ui.logical=p-QPoint(m_optKind==6 ? 16 : -140,140); }
        if (m_ui.start.x()<18) return QPointF(p.x(),p.y()-140);
        return m_ui.logical+p-m_ui.start;
    }
    return d;
}

bool PCamWindow::mapUiEvent(QEvent *e)
{
    if (m_ui.mapping) return false;
    const QEvent::Type t=e->type();
    if (t==QEvent::WindowDeactivate || t==QEvent::ApplicationDeactivate) {
        m_ui.touch=m_ui.mouse=false; m_ui.mouseOffset=m_ui.touchOffset=QPoint(); stopUiSlide(); return false;
    }
    const bool touch=t==QEvent::TouchBegin || t==QEvent::TouchUpdate || t==QEvent::TouchEnd;
    const bool press=t==QEvent::MouseButtonPress || t==QEvent::MouseButtonDblClick;
    if (!touch && !press && t!=QEvent::MouseButtonRelease && t!=QEvent::MouseMove) return false;
    // A new input always wins over a visual transition. Never introduce a cooldown.
    if (t==QEvent::TouchBegin || press) {
        // Lock the visible content offset for the entire drag. The gallery header and
        // develop actions stay stationary, so neither can inherit a moving hit target.
        const bool native=t==QEvent::TouchBegin;
        QPoint off;
        if (m_ui.travel && (!m_ui.slideOffset.isNull() || (m_surf==SMain && !m_adjOpen))) {
            QPoint pos;
            if (native) {
                const QList<QTouchEvent::TouchPoint> &pts=static_cast<QTouchEvent*>(e)->touchPoints();
                if (!pts.isEmpty()) pos=pts.first().pos().toPoint();
            } else pos=static_cast<QMouseEvent*>(e)->pos();
            if (m_surf==SMain && !m_adjOpen) off=m_ui.mainEdgeOffset(pos);
            else if (m_ui.slideBody.contains(pos)) off=m_ui.slideOffset;
        } else if (native && m_ui.mouse) off=m_ui.mouseOffset;
        else if (press && m_ui.touch) off=m_ui.touchOffset;
        if (native) m_ui.touchOffset=off;
        else m_ui.mouseOffset=off;
        stopUiSlide();
    }
    const QPoint contentOffset=touch?m_ui.touchOffset:m_ui.mouseOffset;
    if (touch) {
        m_ui.touch=t!=QEvent::TouchEnd;
        if (!m_ui.touch) m_ui.mouse=false;
    } else if (press || t==QEvent::MouseButtonRelease) {
        m_ui.mouse=press;
        // An ignored TouchBegin may be followed by a synthetic mouse pair only.
        if (!press && !(m_surf==SGallery && m_galPinching) && !(m_surf==SDev && m_dz.active))
            m_ui.touch=false;
    }
    if (t==QEvent::MouseButtonRelease) m_ui.mouseOffset=QPoint();
    if (t==QEvent::TouchEnd) m_ui.touchOffset=QPoint();
    if (!portrait() && contentOffset.isNull()) return false;
    struct Mapping {
        bool &flag;
        Mapping(bool &f) : flag(f) { flag=true; }
        ~Mapping() { flag=false; }
    } guard(m_ui.mapping);
    if (touch) {
        QTouchEvent *src=static_cast<QTouchEvent*>(e);
        QList<QTouchEvent::TouchPoint> pts=src->touchPoints();
        for (int i=0;i<pts.size();++i) {
            const QPointF raw=pts.at(i).pos()-contentOffset;
            pts[i].setPos(portrait()?uiPoint(raw,t==QEvent::TouchBegin && !i):raw);
        }
        QTouchEvent ev(t,src->deviceType(),src->modifiers(),src->touchPointStates(),pts);
        ev.setWidget(this);
        ev.setAccepted(src->isAccepted());
        event(&ev);
        src->setAccepted(ev.isAccepted());
        if (t==QEvent::TouchBegin && !ev.isAccepted()) m_ui.touch=false;
    } else {
        QMouseEvent *src=static_cast<QMouseEvent*>(e);
        const QPoint raw=src->pos()-contentOffset;
        QMouseEvent ev(t,portrait()?uiPoint(raw,press).toPoint():raw,src->globalPos(),src->button(),src->buttons(),src->modifiers());
        ev.setAccepted(src->isAccepted());
        event(&ev);
        src->setAccepted(ev.isAccepted());
    }
    return true;
}
