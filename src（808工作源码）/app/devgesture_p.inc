void PCamWindow::cancelDevZoomStroke()
{
    DevZoomGesture &z = m_dz;
    if (z.mode==DevZoomGesture::Pinch) { m_pinch.due.stop(); m_zoomPath.kind=0; }
    // 第一指先横移时，旧逻辑可能已经显示质感滑块。第二指一来就回滚，绝不合成质感松手。
    if (z.mode == DevZoomGesture::Legacy && (m_pressId == 31 || m_pressId == 32)) {
        m_nr = z.priorNr; m_devDragNr = z.priorNr; m_nrBeforeZeroSwipe = z.priorBefore; m_nrAtPress = z.priorPress;
        m_devNrZeroActive = z.priorZero; m_devNrZeroAtPress = z.priorZeroPress;
        m_devShowLut = z.priorLut;
        m_nrPaintT->stop(); m_nrPulseT->stop(); m_nrTick.invalidate();
        update();
    }
    m_pressId = 0; m_drag = false; m_devLastTapT = 0; m_touchTapHandled = true;
    m_touchScr = false; m_touchScrolledList = false; m_pickNeedMousePress = true;
    z.canTap = false; z.tapTime.invalidate(); z.mode = DevZoomGesture::Shield;
}

void PCamWindow::resetDevZoomGesture()
{
    if (m_zoomPath.kind>=4) m_zoomPath.kind=0;
    if (m_devZoomMotionT) m_devZoomMotionT->stop();
    if (m_dz.mode != DevZoomGesture::Idle) {
        if (m_dz.nativeTouch) m_pickNeedTouchBegin = true;
        cancelDevZoomStroke();
    }
    m_devLastTapT = 0;
    m_dz = DevZoomGesture();
    if (portrait()) m_dz.view=QSize(360,480);
}

// 同素材库的 16ms 时基。双击缓出，捏合回弹与高倍减速沿用原节奏。
static qreal zoomFirstStep() { return qreal(12)/220; }

void PCamWindow::devZoomAnimate(qreal target, int duration)
{
    DevZoomGesture &z = m_dz;
    z.zoom0 = z.zoom; z.pan0 = z.pan; z.duration = duration;
    z.target = target <= 1.03 ? qreal(1) : qMin(qreal(10), target);
    const QPointF focus = z.last - QPointF(z.view.width()*0.5,z.view.height()*0.5);
    z.panTarget = devBoundPan(z.fit, z.view, z.target, focus - (focus - z.pan0) * (z.target / z.zoom0));
    z.fitFrames=z.returningToFit() ? 0 : -1;
    z.fitFirst=z.fitLast=z.fitGap=0;
    z.active = true; z.sample.start(); m_devZoomMotionT->start();
    if (z.returningToFit()) {
        m_zoomPath.begin(5,QPointF());
        onDevZoomMotion(); // post the first changed image on release, no extra 16ms wait
    }
}

// 双击还原时倍率与平移同进度。二次缓出延长末段，t*u^6 修正起步斜率为 1，避免首帧跳得太远。
// 10×→1× 的最后 0.5× 约占 52ms（线性为 12ms）。放大和捏合惯性仍按原速度插值。
static qreal zoomAnimProgress(qreal t, qreal from, qreal to, int duration)
{
    if (duration != 220 || to != qreal(1) || from <= to) return t;
    const qreal u = 1 - t, u2 = u * u;
    return 1 - u2 * (1 + t * u2 * u2);
}

void PCamWindow::onDevZoomMotion()
{
    DevZoomGesture &z = m_dz;
    if (!m_devZoomMotionT->isActive()) return;
    if (!m_fg || m_surf != SDev || m_devCancel || m_devDiscardPending || m_devConfirmWait) {
        resetDevZoomGesture(); return;
    }
    if (z.duration) {
        const qreal t = qBound(z.returningToFit() ? zoomFirstStep() : qreal(0),
                               qreal(z.sample.elapsed()) / z.duration, qreal(1));
        if (t >= 1) { z.zoom = z.target; z.pan = z.panTarget; z.active = false; }
        else {
            const qreal e = zoomAnimProgress(t, z.zoom0, z.target, z.duration);
            z.zoom = z.zoom0 + (z.target - z.zoom0) * e;
            z.pan = devBoundPan(z.fit, z.view, z.zoom, z.pan0 + (z.panTarget - z.pan0) * e);
        }
    } else {
        const int dt = int(qBound(qint64(1), z.sample.restart(), qint64(60)));
        const QPointF next = z.pan + z.velocity * dt;
        z.pan = devBoundPan(z.fit, z.view, z.zoom, next);
        z.velocity *= (dt >= 32 ? 0.82 : (dt >= 16 ? 0.88 : 0.94));
        if (next.x() != z.pan.x() || qAbs(z.velocity.x()) < 0.02) z.velocity.setX(0);
        if (next.y() != z.pan.y() || qAbs(z.velocity.y()) < 0.02) z.velocity.setY(0);
        if (z.velocity.isNull()) z.active = false;
    }
    if (!z.active) m_devZoomMotionT->stop();
    devZoomChanged();
}

// 放大态单指轻触的移动和抬起共用容差。捏合余指不能触发点按，仍以 4px 跟手。
static const int kDevZoomTapTolerance = 16;

void PCamWindow::devZoomPan(const QPointF &at)
{
    DevZoomGesture &z = m_dz;
    if (!z.moved) {
        const QPointF delta = at - z.anchor;
        const qreal dist = delta.manhattanLength();
#ifdef PCAM_TARGET_N8
        const int slop = z.canTap ? kGalTouchSlop : 4;
#else
        const int slop = z.canTap ? kDevZoomTapTolerance : 4;
#endif
        if (dist <= slop) return;
        // 缩回途中以当前帧接管，仅移动越过容差的距离。平常拖动仍保留完整位移。
        const bool takeover = m_devZoomMotionT->isActive();
        if (takeover) {
            m_devZoomMotionT->stop();
            z.pan0 = z.pan; z.sample.start();
        }
#ifdef PCAM_TARGET_N8
        if (takeover || z.canTap) {
#else
        if (takeover) {
#endif
            const QPointF dead = delta * (qreal(slop) / dist);
            z.pan0 -= dead; z.last += dead;
        }
    }
    z.moved = true; z.canTap = false; z.tapTime.invalidate();
    const qint64 dt = z.sample.elapsed();
    if (dt > 0) {
        if (dt < 200) {
            const QPointF v = (at - z.last) / qreal(dt);
            z.velocity = z.velocity * 0.65 + QPointF(qBound(qreal(-1.4), v.x(), qreal(1.4)),
                                                     qBound(qreal(-1.4), v.y(), qreal(1.4))) * 0.35;
        } else z.velocity = QPointF();
        z.sample.start(); z.last = at;
    }
    z.pan = devBoundPan(z.fit, z.view, z.zoom, z.pan0 + (at - z.anchor));
    devZoomChanged();
}

void PCamWindow::devZoomRelease()
{
    DevZoomGesture &z = m_dz;
    const bool pinch = z.mode == DevZoomGesture::Pinch;
    if (pinch) m_pinch.due.stop();
    z.mode = DevZoomGesture::Idle; z.active = false;
    if (pinch || z.zoom <= 1.03 || z.zoom > 10) {
        const qreal v = pinch ? m_pinch.releaseSpeed() : 0;
        // 惯性不能把一次已缩至原图的操作反向弹回放大态。
        const qreal target = z.zoom <= 1.03 ? qreal(1) :
            qBound(qreal(1), qreal(z.zoom + qBound(qreal(-1), qreal(v * 0.22), qreal(1))), qreal(10));
        if (qAbs(target - z.zoom) > 0.02) devZoomAnimate(target, 260);
        else if (target <= 1.03) { z.zoom = 1; z.pan = QPointF(); }
        else if (z.zoom > 10) { z.zoom = 10; z.pan = devBoundPan(z.fit, z.view, z.zoom, z.pan); }
    } else if (z.canTap && !z.moved) {
        const qint64 dt = z.tapTime.isValid() ? z.tapTime.elapsed() : -1;
        const qreal dist = (z.tap - z.anchor).manhattanLength();
        if (dt >= 0 && dt <= 900 && dist <= 72) {
            const int from=int(z.zoom*100);
            z.tapTime.invalidate(); devZoomAnimate(1, 220);
            GLOG(QString("DEV zoom reset x100=%1 dt=%2 dist=%3").arg(from).arg(dt).arg(int(dist)));
        } else {
            z.tap = z.anchor; z.tapTime.start();
            // A detail timer may have expired while the stationary finger
            // held z.active. Resume its work without invalidating this frame.
            if (!m_dh.timer->isActive()) devZoomChanged(false);
        }
        // The first release has not moved the photo. The second starts
        // a timer which paints the first actual change in magnification.
        return;
    } else if (z.moved && z.sample.elapsed() <= 120) {
        const qreal mult = 0.75 * qBound(qreal(0.45), qreal(2.5 / z.zoom), qreal(1));
        z.velocity *= mult;
        if (qAbs(z.velocity.x()) > 0.02 || qAbs(z.velocity.y()) > 0.02) {
            z.duration = 0; z.sample.start(); z.active = true; m_devZoomMotionT->start();
        }
    }
    devZoomChanged();
}

// 一次接触只归一个输入源。Symbian 可能先发合成鼠标、再发 TouchBegin，或顺序相反。
bool PCamWindow::devZoomEvent(QEvent *e)
{
    DevZoomGesture &z = m_dz;
    const QEvent::Type type = e->type();
    if (type == QEvent::WindowDeactivate || type == QEvent::ApplicationDeactivate ||
        (type == QEvent::Leave && z.mode != DevZoomGesture::Idle)) {
        resetDevZoomGesture(); devZoomChanged(); return false;
    }
    const bool touch = type == QEvent::TouchBegin || type == QEvent::TouchUpdate || type == QEvent::TouchEnd;
    const bool press = type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick;
    if (!touch && !press && type != QEvent::MouseMove && type != QEvent::MouseButtonRelease) return false;
    const bool begin = touch ? type == QEvent::TouchBegin : press;
    bool end = !touch && type == QEvent::MouseButtonRelease;
    const QRectF area(0,0,z.view.width(),z.view.height());
    int id = -1, id2 = -1, count = 0, samples = 0;
    bool buttonPress = !touch;
    QPointF at, other, remaining;
    bool pointsReversed=false;
    bool ownedEnd = !touch, newGrip = false, endingPair = false;
    if (touch) {
        const QList<QTouchEvent::TouchPoint> &points = static_cast<QTouchEvent *>(e)->touchPoints();
        if (!begin && !z.nativeTouch && z.mode == DevZoomGesture::Idle) return true;
        if (begin) { m_pickNeedTouchBegin = false; m_pickTouchHeld = false; }
        at = z.last;
        samples=points.size();
        buttonPress=samples==1 && points.first().state()==Qt::TouchPointPressed && points.first().id()>=0;
        // Empty or unrelated releases may retire a gesture, never commit a button.
        ownedEnd = !m_ui.contacts.actionUnsafe() && points.size()==1 && points.first().id()==z.first &&
                   points.first().state()==Qt::TouchPointReleased;
        for (int i = 0; i < points.size(); ++i) {
            const QTouchEvent::TouchPoint &p = points.at(i);
            if (p.state() == Qt::TouchPointReleased) {
                if (!count && p.id() == z.first) at = p.pos();
                continue;
            }
            if (count < 2 && p.state()==Qt::TouchPointPressed) newGrip=true;
            if (count == 0) { at = p.pos(); id = p.id(); }
            if (count == 1) { other = p.pos(); id2 = p.id(); }
            ++count;
        }
        end = count == 0;
        // 低帧率下可能把第二指按下与第一指抬起合在一次更新里。不能把不同手指拼成一次横滑。
        if (PcamInputRoute::interrupted(z.mode==DevZoomGesture::Legacy,begin,count,
                                        points.size(),z.first,id,ownedEnd,m_pressId)) {
            cancelDevZoomStroke();
        }
        if (z.mode == DevZoomGesture::Pan && (points.size()>1 ||
            (end && !points.isEmpty() && points.first().id()!=z.first))) {
            z.canTap = false; z.tapTime.invalidate();  // 第二指按下和抬起并入一帧，不能算作单指双击
        }
        if (begin && z.nativeTouch && count < 2 && z.mode != DevZoomGesture::Idle) {
            cancelDevZoomStroke(); z.mode = DevZoomGesture::Idle; z.nativeTouch = false;
        }
        // A short pinch may have no two-finger update. Use the last
        // measured span only for its original pair, never for a re-grip.
        if (z.mode==DevZoomGesture::Pinch && (!z.moved || (m_pinch.tail && m_pinch.due.isActive())) && !begin && !newGrip &&
            count<2 && points.size()==2) {
            const QTouchEvent::TouchPoint &a=points.at(0), &b=points.at(1);
            if (qMin(a.id(),b.id())==z.first && qMax(a.id(),b.id())==z.second &&
                PcamPhoto::validPinchPair(a.pos(),b.pos(),z.view)) {
                endingPair=true; pointsReversed=a.id()>b.id(); remaining=at;
                at=a.pos(); other=b.pos();
            }
        }
        z.nativeTouch = !end;
    } else {
        if (z.nativeTouch) return true;
        if (!begin && z.mode == DevZoomGesture::Idle) return true;  // 先前捏合的合成尾事件
        at = static_cast<QMouseEvent *>(e)->pos(); count = end ? 0 : 1;
    }
    if (z.mode == DevZoomGesture::Shield) {
        if (end) z.mode = DevZoomGesture::Idle;
        return true;
    }
    if (count >= 2 || endingPair) {
        const bool entering=z.mode!=DevZoomGesture::Pinch;
        if (!endingPair && id > id2) { qSwap(id, id2); qSwap(at, other); }
        const bool anchor=!endingPair && (entering || newGrip || id!=z.first || id2!=z.second);
        const bool invalid=anchor && (id<0 || id==id2 || !PcamPhoto::validPinchPair(at,other,z.view));
        if (entering || invalid) {
            cancelDevZoomStroke(); m_devZoomMotionT->stop(); z.active = false;
            if (invalid || !m_fg || !devUiReady() || m_devCancel || m_devFade || z.fit.isEmpty() ||
                QDateTime::currentMSecsSinceEpoch() < m_pageGuard.deadline()) {
                z.zoom = z.zoom <= 1.03 ? qreal(1) : qMin(qreal(10), z.zoom);
                z.pan = devBoundPan(z.fit, z.view, z.zoom, z.pan); devZoomChanged(); return true;
            }
            m_devConfirmAfterBg = false; z.active = true;
            GLOG(QString("DEV pinch enter id=%1 nr=%2 final=%3").arg(m_devJobId).arg(m_nr).arg(m_devFinalizing?1:0));
        }
        if (anchor) {
            const QPointF center = (at + other) * 0.5;
            const QPointF v = other - at;
            const qreal gap = qMax(qreal(8), qreal(sqrt(v.x() * v.x() + v.y() * v.y())));
            z.moved = !entering || samples!=2;
            z.mode = DevZoomGesture::Pinch; z.first = id; z.second = id2;
            z.zoom0 = z.zoom; z.pan0 = z.pan; z.anchor = z.last = center;
            z.gap = gap; z.sample.start();
            m_pinch.begin(at,other,!z.moved);
            m_zoomPath.begin(4,(center-QPointF(z.view.width()*0.5,z.view.height()*0.5)-z.pan0)/z.zoom0);
            // The first two-contact sample establishes the anchor. Do not
            // rebuild a 1x photo or touch an HD reader until the gap changes.
            if (entering && z.zoom==qreal(1)) {
                GLOG(QString("DEV pinch anchored id=%1").arg(m_devJobId));
                return true;
            }
            devZoomChanged();
        } else {
            z.moved=true;
            if (endingPair && pointsReversed) qSwap(at,other);
            const bool ready=m_pinch.ready(at,other);
            if (ready || (endingPair && m_pinch.changed)) onPinchFrame();
            if (endingPair) m_pinch.speed=0;
        }
        if (!endingPair) return true;
        at=remaining;
    }
    // Use the same logical rectangles as devTap. The photo keeps its original
    // texture, double-tap, edge and zoom handlers. A modal owns only its two keys.
    if (z.mode==DevZoomGesture::Pinch && m_pinch.due.isActive()) {
        onPinchFrame(); m_pinch.speed=0;
    }
    int key=0;
    bool armed=false;
    if (z.mode==DevZoomGesture::Legacy || begin) {
        const QPoint p=portrait()?UprightUi::devControl(at.toPoint(),m_devCancel):at.toPoint();
        if (m_devCancel) {
            if (UprightUi::discardKey(false).contains(p)) key=7;
            else if (UprightUi::discardKey(true).contains(p)) key=8;
            armed=m_cancelSec>0 || key==8; // Stop alone is safe before the first complete paint.
        } else {
            if (QRect(489,12,140,50).contains(p)) key=1;
            else if (QRect(491,284,60,60).contains(p)) key=5;
            else if (UprightUi::cancelHit(false).contains(p)) key=6;
            else for (int i=0;i<3;++i)
                if (QRect(489,80+i*68,140,50).contains(p)) key=2+i;
            armed=devButtonsReady() || (key==6 && devCancelAllowed()) ||
                (key==1 && m_restore0AfterFinal);
        }
        armed=armed && m_fg && !m_devDiscardPending;
        if (z.mode==DevZoomGesture::Legacy && z.button.key) {
#ifdef PCAM_TARGET_N8
            const int tolerance=kTapTolMove;
#else
            const int tolerance=16;
#endif
            if (!armed || key!=z.button.key || (at-z.anchor).manhattanLength()>tolerance ||
                (begin && (!buttonPress || (touch && z.first<0 && id!=0))) ||
                (type==QEvent::TouchUpdate && (newGrip || end)))
                z.button.valid=false;
        }
    }
    if (end) {
        if (z.mode == DevZoomGesture::Legacy) {
            z.mode = DevZoomGesture::Idle;
            const bool edgeSwipe=z.anchor.x()<18 && at.x()-z.anchor.x()>90;
            if (m_pressId==0 && !edgeSwipe && (key || z.button.key) &&
                (!ownedEnd || !z.button.valid || !key || key!=z.button.key)) {
                m_touchTapHandled=true; m_drag=false;
            }
            // 保留旧滑条和划返。普通点击不能从图区滑到右侧按钮或反向触发。
            if ((z.view.width()==360 ? ((z.anchor.y()<480)!=(at.y()<480)) : ((z.anchor.x()<480)!=(at.x()<480))) && m_pressId == 0 && z.anchor.x() >= 18) {
                m_touchTapHandled = true; m_drag = false;
            }
            QMouseEvent release(QEvent::MouseButtonRelease, at.toPoint(), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            mouseReleaseEvent(&release);
            if (touch) m_pickNeedMousePress = true;   // 合成的尾部 release 即使跨页也必须等下一次新按下
        } else if (z.mode == DevZoomGesture::Pan || z.mode == DevZoomGesture::Pinch) {
#ifdef PCAM_TARGET_N8
            const int tapTolerance = kGalTapTol;
#else
            const int tapTolerance = kDevZoomTapTolerance;
#endif
            if (z.mode == DevZoomGesture::Pan && m_devZoomMotionT->isActive()) {
                // 缩回中的跟随轻点或合成鼠标尾事件不应停在中间倍率，也不传给质感。
                z.mode = DevZoomGesture::Idle; z.canTap = false;
                return true;
            }
            if (z.mode == DevZoomGesture::Pan && (at - z.anchor).manhattanLength() > tapTolerance) {
                z.canTap = false; z.tapTime.invalidate();
            }
            if (m_zoomPath.kind==4) {
                GLOG(QString("DEV spread ms/z100/x/y")+m_zoomPath.report());
                m_zoomPath.kind=0;
            }
            devZoomRelease();
        }
        return true;
    }
    if (z.mode == DevZoomGesture::Pinch || (z.mode == DevZoomGesture::Pan && touch && z.first >= 0 && z.first != id)) {
        // 余指只允许以当前位置平移。即使已回到 1×，也绝不把余指转交给质感、划返或保存。
        z.mode = DevZoomGesture::Pan; z.moved = z.canTap = false;
        z.first = id; z.anchor = z.last = at; z.velocity = QPointF();
        if (!m_devZoomMotionT->isActive()) { z.pan0 = z.pan; z.sample.start(); }
        return true;
    }
    if (begin && touch && z.mode != DevZoomGesture::Idle) {
        z.first = id; return true; // 0 号合成鼠标已经按下，交由触摸接管
    }
    if (begin) {
        z.first = id; z.anchor = z.last = at;
        if (z.active || z.zoom != qreal(1)) {
            const bool photo = area.contains(at) && !m_devCancel;
            const bool stationary=!z.active && z.zoom>1.03 && z.zoom<=10;
            // Compare and retention keys do not take over the photo. A
            // reset keeps its own clock while the button handles its press.
            const bool returning = (photo || (key>=1 && key<=4)) &&
                z.duration == 220 && z.target == qreal(1) && m_devZoomMotionT->isActive();
            if (!returning) {
                m_devZoomMotionT->stop(); z.active = false;
                z.zoom = z.zoom <= 1.03 ? qreal(1) : qMin(qreal(10), z.zoom);
                z.pan = devBoundPan(z.fit, z.view, z.zoom, z.pan);
            }
            if (photo) {
                m_devLastTapT = 0; m_pressId = 0; m_pickNeedMousePress = true; z.mode = DevZoomGesture::Pan;
                z.canTap = true; z.moved = false; z.velocity = QPointF(); m_devConfirmAfterBg = false;
                if (returning) return true; // 保留原计时和起点，待确实平移再接管。
                z.sample.start(); z.active = true; z.pan0 = z.pan;
                if (!stationary) devZoomChanged();
                return true;
            }
            z.tapTime.invalidate(); devZoomChanged();
        }
        z.mode = DevZoomGesture::Legacy; z.priorNr = m_nr; z.priorBefore = m_nrBeforeZeroSwipe;
        z.priorPress = m_nrAtPress; z.priorZero = m_devNrZeroActive;
        z.priorZeroPress = m_devNrZeroAtPress; z.priorLut = m_devShowLut;
        QMouseEvent down(QEvent::MouseButtonPress, at.toPoint(), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        z.button.key=key;
        z.button.valid=key && armed && buttonPress;
        mousePressEvent(&down);
        if (m_pressSwallowed || m_pickNeedMousePress) z.button.valid=false;
        return true;
    }
    if (z.mode == DevZoomGesture::Pan) devZoomPan(at);
    else if (z.mode == DevZoomGesture::Legacy) {
        z.last = at;
        QMouseEvent move(QEvent::MouseMove, at.toPoint(), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        mouseMoveEvent(&move);
    }
    return true;
}

