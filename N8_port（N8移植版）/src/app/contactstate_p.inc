    struct GridGesture {
        QPoint down, last;
        int sources, peak, trim;
        int thumbLimit; // nonzero only for a contact that began on the gallery thumb
        bool drag, stop, cancelled, nativeDrag, touchUp;
        int stopMs, stopScroll, stopChannels, bridgeMs, touchMoves, mouseMoves;
        bool staleEnd, lut, folder, repeatStop, pending;
        int pose, touchId, lastInput;
        bool mixed, primaryOnly, boundaryTail, checkBoundary;
        qint64 fastRelease, burstRelease;
        // Gallery-only. Keep a second origin in mapped display coordinates; never
        // measure a drag between fingers. A handover can scroll but cannot click.
        QPoint standbyOrigin;
        int standbyId, standbyMs, standbyPeak, fragments;
        bool handedOver, shiftedFragment;
        qint64 fragmentFlick;
        // Gallery grid only: keep burst evidence distinct from tap ownership.
        qint64 tailAt;
        int tailCount, tailGap, tailJump, flickSpeed, coastCount, historyDy, splitY, splitGap;
        bool awaitingTouch, coasting, afterOverlap, shortBrake, carryOverlap;
        GridGesture() : sources(0), peak(0), trim(0), thumbLimit(0), drag(false), stop(false), cancelled(false),
            nativeDrag(false), touchUp(false), stopMs(-1), stopScroll(0), stopChannels(0),
            bridgeMs(-1), touchMoves(0), mouseMoves(0), staleEnd(false), lut(false), folder(false),
            repeatStop(false), pending(false), pose(0),
            touchId(-1), lastInput(0), mixed(false), primaryOnly(false), boundaryTail(false),
            checkBoundary(false), fastRelease(0), burstRelease(0),
            standbyId(-1), standbyMs(0), standbyPeak(0), fragments(0),
            handedOver(false), shiftedFragment(false), fragmentFlick(0),
            tailAt(0), tailCount(0), tailGap(0), tailJump(0), flickSpeed(0),
            coastCount(0), historyDy(0), splitY(0), splitGap(-1), awaitingTouch(false), coasting(false), afterOverlap(false), shortBrake(false), carryOverlap(false) {}
        bool acceptsDelayedTap(qint64 now,int orientation) const {
            const qint64 age=now-stopMs;
            return !sources && !cancelled && !drag && pose==orientation && stopMs>=0 && age>=0 && age<=180;
        }
        bool waitingForEnd(qint64 now) const {
            const qint64 idle=now-lastInput;
            if (touchUp && !cancelled && standbyId>=0 && idle>=90) {
                const qint64 age=now-standbyMs;
                if (age>=0 && age<=400) return true;
            }
            return idle>=0 && idle<(touchUp?90:cancelled?280:1800);
        }
    } m_gridGesture;
    struct GridPointer {
        QPoint origin, last;
        qint64 began;
        int pose, peak, samples;
        bool active, matched, extraDown;
        GridPointer() : began(0), pose(0), peak(0), samples(0), active(false), matched(false), extraDown(false) {}
    } m_gridPointer;
    // S60 duplicates a contact on native touch and the synthetic mouse.
    // The settings page has no grid velocity, split history or image selection.
    struct PanelContact {
        QPoint down,last;
        int pose,stopMs,stopScroll,panelEnd;
        bool panelPair;
        PanelContact() : pose(0),stopMs(-1),stopScroll(0),panelEnd(0),panelPair(false) {}
        bool accepts(qint64 now,int orientation,int offset,const QPoint &press) const {
            const qint64 age=now-stopMs;
            return panelEnd && pose==orientation && stopScroll==offset && press==down &&
                   stopMs>=0 && age>=0 && age<=180 && (last-down).manhattanLength()<=4;
        }
    } m_panelContact;
    QTimer *m_panelTapTimer;
