// U7：全尺寸定稿看门狗。正常完成由 lutDone 停表；这里兜底 worker 线程死亡/90s 无终态，避免永久“保存高清成片…”。
// 绘制和触摸路径只查会话内状态，绝不在此读文件。任务号和有效档位都要匹配。
QString PCamWindow::devZoomSource() const
{
    if (!m_fg || m_surf != SDev || !devUiReady() || m_devFade || m_devCancel || m_discardRequested) return QString();
    if (!m_devShowLut) return m_devPath;
    const int effective = m_devNrZeroActive ? 0 : m_nr;
    if (!m_devOut.isEmpty() && m_devOutNr == effective) return m_devOut;
    if (effective == 0 && !m_nr0Path.isEmpty()) return m_nr0Path;
    return QString();
}

QImage PCamWindow::devZoomPixels(int &orientation) const
{
    orientation = 1;
    if (!m_lutWorker || m_dz.zoom <= 1.01 || !m_fg || m_surf != SDev ||
        m_devCancel || m_devFade || !devUiReady() || m_discardRequested) return QImage();
    if (!m_devShowLut) return m_lutWorker->originalFrame(m_devPath,m_devRawStamp,orientation);
    return m_lutWorker->detailFrame(m_devPath, m_devJobId, m_devNrZeroActive ? 0 : m_nr, orientation);
}

// 成片已有当前档的共享像素，切换对比时让原片继续读或继续留在唯一的读图槽中。
// devZoomImage 仍要求所选的路径一致，原片绝不用于成片。回 1 倍只清显示槽。同张原片的完整像素由文件标识复用。
bool PCamWindow::keepDevOriginal() const
{
    if (!m_devShowLut || m_dh.job != m_devJobId || m_dh.path.isEmpty() || m_dh.path != m_devPath) return false;
    int orientation = 1;
    return !devZoomPixels(orientation).isNull();
}

const QImage &PCamWindow::devZoomImage() const
{
    static const QImage empty;
    if (m_dh.image.isNull() || m_dh.job != m_devJobId || m_dh.path.isEmpty()
        || m_dh.path != devZoomSource()) return empty;
    return m_dh.image;
}

void PCamWindow::onDevCapsTick()
{
    if (!m_fg || m_surf != SDev) { m_devCaps.reset(); return; }
    if (m_devCaps.clock.elapsed() >= 128) {
        m_devCaps.from = m_devCaps.to; m_devCaps.timer->stop();
    } else if (m_dz.mode==DevZoomGesture::Pinch && m_devCaps.to) {
        // Pinch paints already place the labels using this same clock.
        // Don't resample an unchanged 480x360 image at every label tick.
        // The final repaint above remains due even if both fingers stop.
        return;
    }
    // 补清结果可能刚抵达，不能只把图像上沿换成新一帧。
    update(QRect(0, 0, 480, m_dz.zoom > 1.01 ? 360 : 40));
}

void PCamWindow::clearDevZoom()
{
    m_devCaps.reset();
    if (m_dh.reader) m_dh.reader->requestStop();
    m_dh.image = QImage(); m_dh.path.clear(); m_dh.job = -1;
    m_dh.mult = m_dh.requested = m_dh.failed = 0; m_dh.pendingNative = QSize(); m_dh.deferRead = false;
    if (m_dh.confirm) { m_dh.confirm = false; m_devConfirmWait = false; }
    m_dh.timer->stop();
    if (m_dh.reader) m_dh.timer->start(60);
    resetDevZoomGesture();
}

void PCamWindow::devZoomChanged(bool paint)
{
    if (m_surf != SDev || m_dh.confirm) return;
    if (m_fg) m_devCaps.slide(m_dz.active || m_dz.zoom != qreal(1));
    if (paint) update(QRect(0, 0, 480, 360));
    const bool zoomed = m_dz.zoom > 1.01;
    const QString path = zoomed ? devZoomSource() : QString();
    if (!zoomed || m_devJobId != m_dh.job || (m_dh.path != path && !keepDevOriginal())) {
        if (m_dh.reader) m_dh.reader->requestStop();
        m_dh.image = QImage(); m_dh.mult = m_dh.failed = 0; m_dh.pendingNative = QSize();
        m_dh.path = path; m_dh.job = m_devJobId; m_dh.deferRead = false;
    }
    // 移动中的连续事件不能把已完成的读图回收和上屏无限推迟。
    if (m_dh.reader && m_dh.timer->isActive()) return;
    m_dh.timer->stop();
    if (!m_dz.active && zoomed) {
        const bool high = !m_devShowLut && m_dz.zoom > 4.01;
        m_dh.timer->start(high ? (m_dh.pendingNative.isEmpty() ? 20 : 1000) : 80);
    }
    else if (m_dh.reader) m_dh.timer->start(80);
}

// 移动或删除只等工作线程关闭文件。取消时由读取线程在块边界释放句柄。
bool PCamWindow::devZoomReading() const
{
    return m_dh.reader && m_dh.reader->reading();
}

bool PCamWindow::deferDevZoomConfirm()
{
    if (!m_dh.reader && !m_dz.active && m_dz.zoom == 1.0 && m_dh.image.isNull()) return false;
    clearDevZoom();
    if (!m_dh.reader || !m_dh.reader->reading()) return false;
    m_dh.confirm = true; m_devConfirmWait = true;
    m_dh.job = m_devJobId; m_dh.hold.start();
    m_dh.timer->start(16); dirtyAll();
    return true;
}

void PCamWindow::onDevZoomHiTick()
{
    bool newlyLimited = false;
    if (m_dh.reader && !m_dh.reader->isRunning() && m_dh.reader->wait(0)) {
        DevZoomDec *r = m_dh.reader;
        m_dh.reader = 0;
        if (!r->stopped() && m_surf == SDev && m_dz.zoom > 1.01 && m_dh.job == m_devJobId
            && !m_dh.path.isEmpty() && (m_dh.path == devZoomSource() || keepDevOriginal())) {
            const QImage frame = r->image();
            if (frame.isNull()) m_dh.failed = r->writing() ? 0 : m_dh.requested;
            else {
                if (r->nativeSize() || (qint64)frame.width() * frame.height() > (qint64)m_dh.image.width() * m_dh.image.height()) {
                    m_dh.image = frame; m_dh.orientation = r->orientation();
                    update(QRect(0, 0, 480, 360));
                }
                if (m_lutWorker && m_dh.path==m_devPath && !m_devRawStamp.isEmpty() &&
                    r->originalStamp()==m_devRawStamp)
                    m_lutWorker->rememberOriginal(m_devPath,m_devRawStamp,frame,r->orientation());
                // A medium decode at native resolution already contains all
                // pixels. Keep the fast 2x JPEG decode separately upgradable.
                m_dh.mult = r->nativeSize() && m_dh.requested >= 4 ? 10 : m_dh.requested;
                m_dh.pendingNative = r->pendingNative();
                newlyLimited = !m_dh.pendingNative.isEmpty();
            }
            GLOG(QString("DEV zoom job=%1 mult=%2 ready=%3x%4 original=%5 jpeg=%6x%7 full=%8 exif=%9")
                 .arg(m_dh.job).arg(m_dh.requested).arg(frame.width()).arg(frame.height()).arg(m_dh.path == m_devPath ? 1 : 0)
                 .arg(r->sourceSize().width()).arg(r->sourceSize().height()).arg(r->nativeSize() ? 1 : 0).arg(r->orientation()));
        }
        delete r;
    }
    if (m_dh.confirm) {
        const bool valid = m_surf == SDev && m_fg && !m_devCancel && m_devConfirmWait && m_devJobId == m_dh.job;
        if (valid && m_dh.reader && m_dh.reader->reading() && m_dh.hold.elapsed() < 5000) { m_dh.timer->start(25); return; }
        m_dh.confirm = false; m_devConfirmWait = false;
        if (m_dh.reader) m_dh.timer->start(80);
        if (valid && (!m_dh.reader || !m_dh.reader->reading())) confirmDev();
        else if (valid) { setMsg(U("保存失败，请重试")); dirtyAll(); }
        return;
    }
    if (m_dh.reader) { m_dh.timer->start(80); return; }
    if (!m_fg || m_surf != SDev || m_dz.active || m_dz.zoom <= 1.01 || m_devCancel || m_devConfirmWait || m_devDiscardPending) return;
    // 可在写 JPEG 之前看到当前档原生像素，避免再等一次编码、写盘、解码。
    int orientation = 1;
    const QImage pixels = devZoomPixels(orientation);
    if (!pixels.isNull()) {
        if (m_devPath != m_dh.path || m_dh.job != m_devJobId) {
            m_dh.image = QImage(); m_dh.mult = m_dh.failed = 0; m_dh.pendingNative = QSize();
        }
        update(QRect(0, 0, 480, 360));
        GLOG(QString("DEV zoom pixels job=%1 nr=%2 ready=%3x%4 exif=%5 original=%6").arg(m_devJobId)
             .arg(m_devNrZeroActive ? 0 : m_nr).arg(pixels.width()).arg(pixels.height()).arg(orientation).arg(int(!m_devShowLut)));
        return;
    }
    bool upgrade = false;
    if (!m_devShowLut && m_dh.job == m_devJobId && m_dh.path == m_devPath &&
        m_dh.mult >= 10 && !m_dh.image.isNull()) {
        if (m_dz.zoom <= 4.01 || m_dh.pendingNative.isEmpty()) return;
        if (newlyLimited) { m_dh.timer->start(1000); return; }
        upgrade = true;
    }
    // 原片只在成片的最后一档像素已发布时才可与编码重叠，绝不与 NR 或 LUT 抢大块内存。
    // At most one attempt during encoding, one when the same job enters file output,
    // and the normal post-commit fallback. Only the exact published NR frame qualifies.
    int phase = 0;
    // A changed level queues another full-size job on completion. Do not
    // open an original that would immediately be cancelled by its new job ID
    // and compete with the next 12 MP adjustment. Existing pixels stay usable.
    const bool replacing = m_devFinalizing && m_nr != 0 && m_nr != m_devFinalNr;
    if (!upgrade && !replacing && m_devFinalizing && !m_devShowLut && m_dz.zoom > 4.01 && m_lutWorker && m_dh.deferRead < 2) {
        const int stage = m_lutWorker->detailWriting(m_devJobId) ? 2 : 1;
        if (m_dh.deferRead < stage &&
            !m_lutWorker->detailFrame(m_devPath, m_devJobId, m_devFinalNr, orientation).isNull()) phase = stage;
    }
    const bool writing = phase != 0;
    if (m_devBusy || m_devFade || m_devFinalT->isActive() ||
        (!writing && (m_devFinalizing || (m_lutWorker && m_lutWorker->busy())))) {
        m_dh.timer->start(180); return;
    }
    const QString path = devZoomSource();
    if (path.isEmpty()) return;
    if (m_dh.job != m_devJobId || m_dh.path != path) {
        m_dh.image = QImage(); m_dh.mult = m_dh.failed = 0; m_dh.pendingNative = QSize();
        m_dh.job = m_devJobId; m_dh.path = path; m_dh.deferRead = false;
    }
    const int want = m_dz.zoom > 4.01 ? 10 : (m_dz.zoom > 2.01 ? 4 : 2);
    if ((m_dh.mult >= want && !upgrade) || m_dh.failed >= want) return;
    m_dh.requested = want;  // 跳到高倍率就直接读取当前所需档位，不从低档重读同一文件
    GLOG(QString("DEV zoom read job=%1 mult=%2 original=%3 writing=%4 phase=%5").arg(m_devJobId).arg(want).arg(m_devShowLut ? 0 : 1).arg(writing ? 1 : 0).arg(phase));
    m_dh.deferRead = phase;
    const QSize retrySize = m_dh.pendingNative;
    m_dh.pendingNative = QSize(); // Consume even if there is still too little memory.
    try { m_dh.reader = new DevZoomDec(path, m_dh.requested, !m_devShowLut, writing, phase == 2, retrySize); }
    catch (...) { m_dh.reader = 0; }
    if (!m_dh.reader) {
        if (writing) m_dh.timer->start(180);
        else m_dh.failed = m_dh.requested;
        return;
    }
    if (!m_devShowLut) m_dh.reader->expectOriginal(m_devRawStamp,m_devRawSample);
    m_dh.reader->start(QThread::LowPriority);
    m_dh.timer->start(75);
}

