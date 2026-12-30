// Consume only a finished reader. A save can arrive before the timer
// tick that would hand the same full-size frame to the LUT worker.
bool PCamWindow::retirePickedReader()
{
    if (!m_galDec) return true;
    if (!m_galDec.ready()) return false;
    if (canJoinPickedSource() && !m_galDec->wasStopped()) {
        const PcamPhoto::Frame f=m_galDec->frame();
        if (!f.sample.isEmpty() && f.sample==m_lutPickInputSample &&
            f.matches(m_lutPickPath,m_lutPickPath+"|"+m_lutPickInputStamp) &&
            f.currentFile(m_lutPickPath,PcamPhotoPixels::fileStamp(m_lutPickPath)) &&
            (m_lutFromGallery ? m_photo.rememberOriginal(f)
                              : (f.qtOriginal && f.canRetainOriginal()))) {
            m_lutPickDisplaySize=f.source;
            if (m_lutWorker && f.qtOriginal)
                m_lutWorker->offerPick(f.path,m_lutPickInputStamp,f.sample,f.image,f.orientation);
            GLOG(QString("LUTPICK joined original %1x%2").arg(f.image.width()).arg(f.image.height()));
        }
    }
    return m_galDec.retire();
}

void PCamWindow::onGalTick()
{
#ifdef Q_OS_SYMBIAN
    if (m_fg && m_surf==SGallery && glogEnabled()) {
        GosClock &pulse=m_gridDelivery.lastPulse;
        const qint64 gap=pulse.restart();
        if (gap>240) GLOG(QString("GAL tick gapMs=%1 idx=%2 scan=%3").arg(gap)
                          .arg(m_galView).arg(int(m_galScanPending)));
    } else m_gridDelivery.lastPulse.invalidate();
#endif
    if (m_galScanPending && m_surf==SGallery) return; // never dispatch old rows while indexing
    if (m_fg && m_surf==SGallery && m_galView<0) expireGridStroke();
    const qint64 age=s_galTapT ? QDateTime::currentMSecsSinceEpoch()-s_galTapT : -1;
    const bool armed=age>=0 && age<=900 && m_galView>=0 && m_photo.ready();
    // 审计修复：自管惯性平移（触屏抬手后按速度衰减，始终按当前 zoom 的对称 pan 范围钳制，底部/顶部都能滚到）
    if (m_galFling && m_fg && m_surf == SGallery && m_galView >= 0 && !m_touchScr && !m_galPinching && !(m_galZoomAnimT && m_galZoomAnimT->isActive())) {
        const qint64 fnow = QDateTime::currentMSecsSinceEpoch(); qint64 fdt = fnow - m_galFlingT; m_galFlingT = fnow; if (fdt < 0) fdt = 0; if (fdt > 60) fdt = 60;
        if (fdt > 0) {
            m_galPan += QPointF(m_galFlingVX * fdt, m_galFlingVY * fdt);
            const QRect gva = galViewArea(m_galZoom, portrait());
            qreal mx = 0, my = 0; galPanMax(m_galFitW * m_galZoom, m_galFitH * m_galZoom, gva, &mx, &my, m_galZoom);
            if (m_galPan.x() < -mx) { m_galPan.setX(-mx); m_galFlingVX = 0; } else if (m_galPan.x() > mx) { m_galPan.setX(mx); m_galFlingVX = 0; }
            if (m_galPan.y() < -my) { m_galPan.setY(-my); m_galFlingVY = 0; } else if (m_galPan.y() > my) { m_galPan.setY(my); m_galFlingVY = 0; }
            const qreal decay = fdt >= 32 ? 0.82 : (fdt >= 16 ? 0.88 : 0.94);   // 更强衰减：真机反馈原惯性一下跳到另一边
            m_galFlingVX *= decay; m_galFlingVY *= decay;
            if (qAbs(m_galFlingVX) < 0.02) m_galFlingVX = 0;
            if (qAbs(m_galFlingVY) < 0.02) m_galFlingVY = 0;
            if (m_galFlingVX == 0 && m_galFlingVY == 0) { m_galFling = false; if (m_galT && m_galT->interval() != 50) m_galT->setInterval(50); }
            update(gva);
        }
    }
    // Returning to fit resets gesture timing only. The same pixels serve the next pinch.
    const bool galMoving = m_galView >= 0 && (m_galPinching || m_touchScr || m_galFling ||
        (m_galZoomAnimT && m_galZoomAnimT->isActive()));
    const bool fitting=m_fg && m_surf==SGallery && !galMoving && !m_lutPickSaving &&
                       m_galView>=0 && m_galZoom>1.01 && m_photo.needsFit();
    const int interval=fitting ? 16 : armed && age<450 ? 24 : 50;
    if (!m_galFling && m_galT && m_galT->interval()!=interval) m_galT->setInterval(interval);
    if (m_galView>=0 && m_galZoom<=1.01 && !galMoving) m_photo.resetZoom();
    if (!m_fg && m_galZoomAnimT) m_galZoomAnimT->stop();
    // 仅等本次解码协作停止。超时、换图、文件改变、删除失败均不再排队。
    QString galKeepPath;
    if (m_fg && m_surf == SGallery && m_galView >= 0 && m_galView < m_galFiles.size()) galKeepPath = m_galFiles[m_galView];
    for (int i = m_galPendingDel.size() - 1; i >= 0; i--) {
        const QString dp = m_galPendingDel[i];
        const bool active = galKeepPath == dp && !m_lutPickGallery && !m_lutPickSaving
                         && m_galDeleteClock.isValid() && m_galDeleteClock.elapsed() < 5000;
        if (active && ((m_galDec && m_galDec->path() == dp && !m_galDec->isFinished())
            || (m_thumbDec && m_thumbDec->path() == dp && !m_thumbDec->isFinished())
            || (m_railDec && m_railDec->path() == dp && !m_railDec->isFinished())
            || (m_lutPickHiDec && m_lutPickHiDec->path() == dp && !m_lutPickHiDec->isFinished())))
            return;   // 不启动新的同图解码，下一次 tick 再看
        m_galPendingDel.removeAt(i);
        if (!active || !deleteGalleryCurrent(dp,m_galDeleteStamp,true)) {
            GLOG(QString("GAL pending delete aborted, no retry %1").arg(dp));
            if (m_fg && m_surf==SGallery) { setMsg(U("删除失败，请稍后重试")); dirtyAll(); }
        }
        m_galDeleteStamp.clear();
    }
    if (!m_fg || m_surf != SGallery) {
        if (!m_fg) { m_galT->stop(); return; }   // 后台不轮询
        if (m_galZoomAnimT) m_galZoomAnimT->stop();
        const bool baseDone=retirePickedReader();
        const bool gridDone=m_thumbDec.retire();
        if (baseDone && gridDone) m_galT->stop();
        return;
    }

    if (m_galZoomAnimT && m_galZoomAnimT->isActive() && m_galZoomIdx != m_galView) m_galZoomAnimT->stop();   // 2026-12-25：切图停旧缩放动画
    const bool galBusy = galMoving || m_touchScr || m_drag || (m_kinSurf == 3 && m_kinT->isActive());   // 2026-12-25：滚动活跃期不做同步磁盘缩略缓存IO
    // Like Gallery, stop stale work cooperatively. Keep one row behind so small reversals stay warm.
    const GalleryLayout gridLayout(portrait());
    // Repaint the control that was dimmed by a timed guard, including
    // the partially retracted header. update() maps the logical dirty rect.
    if (m_galView>=0 && !m_lutPickGallery && !galMoving &&
        !m_photo.deleteNeedsFrame() && m_photo.refreshGuard(m_pageGuard.active())) {
        const int off=galHeaderOff(m_photo.navigationZoom(m_galZoom));
        if (off<40) update(gridLayout.action(off));
    }
    const int cur=gridLayout.row(m_galScroll);
    const int first=qMax(0,cur-1)*gridLayout.cols;
    const int end = qMin(m_galFiles.size(), (cur + gridLayout.ahead()) * gridLayout.cols);
    if (m_galView<0 && !m_galQuickTiles.isEmpty()) {
        for (QHash<QString,QPair<QString,QImage> >::iterator it=m_galQuickTiles.begin();it!=m_galQuickTiles.end();) {
            int i=first;
            while (i<end && m_galFiles.at(i)!=it.key()) ++i;
            if (i>=end) it=m_galQuickTiles.erase(it);
            else ++it;
        }
    }
    // Suppress repeated failures while this window stays on screen.
    // Returning after a scroll can retry a card that was briefly unavailable.
    QSet<int> *markers[]={&m_galBad,&m_gridRetried};
    for (int k=0;m_galView<0 && k<2;++k) {
        QSet<int> &rows=*markers[k];
        for (QSet<int>::iterator it=rows.begin();it!=rows.end();) {
            if (*it<first || *it>=end) it=rows.erase(it);
            else ++it;
        }
    }
    if (m_galView<0 && m_thumbDec && !m_thumbDec->isFinished() && m_thumbDec->index()>=0) {
        const int i=m_thumbDec->index();
        if (i<first || i>=end || m_thumbDec->requestPath()!=m_galFiles.at(i)) m_thumbDec->requestStop();
        else {
            m_thumbDec->restrictGrid(m_galScroll,gridLayout.tall);
            // A cold off-screen tile can take seconds. Keep a user-requested
            // row on a small reversal, but let visible holes preempt idle work.
            if (m_thumbDec->optionalGrid() && !m_thumbDec->wasStopped() &&
                !gridLayout.cell(i,m_galScroll).intersects(gridLayout.grid())) {
                for (int j=first;j<end;++j) {
                    if (gridLayout.cell(j,m_galScroll).intersects(gridLayout.grid()) &&
                        !m_galBad.contains(j) && !m_galThumbs.contains(m_galFiles.at(j))) {
                        m_thumbDec->requestStop();
                        GLOG(QString("GAL yield optional tile idx=%1 visible=%2").arg(i).arg(j));
                        break;
                    }
                }
            }
        }
    }
    // -2 is a maintenance job, never a record in m_galFiles. It shares the normal stop/reap path.
    if (m_thumbDec && m_thumbDec->index()==-2 && !m_thumbDec->isFinished() && (galBusy || m_galView>=0)) {
        m_thumbDec->requestStop(); m_galSweepPending=true;
    }
    // 1) 缩略图：后台线程一次解一张（GUI 永不阻塞，点击即时响应）
    if (m_thumbDec && m_galView>=0 && !m_thumbDec->isFinished()) m_thumbDec->requestStop();
    GalDec::GridPlan plan;
    int failedTile=-1;
    QImage selectedTile;
    QString selectedKey;
    // Take one completion snapshot. A late cache-only tile must stay with
    // its worker until the next signal or tick can claim both results.
    const bool fullDone=m_galDec.ready();
    const int wake=fullDone ? int(m_galDec->time.age.elapsed()) : 0;
    QByteArray joinedSample;
    bool selectedDraft=false;
    const bool fromPhoto=m_galDec && m_galView>=0 && m_galDec->index()==m_galView &&
        !m_galDec->wasStopped() && m_photo.takeTile(selectedTile,selectedKey,fullDone,&selectedDraft);
    const bool thumbDone=m_thumbDec.ready();
#ifdef Q_OS_SYMBIAN
    // Qt 4 can notify the UI just before the thread is joinable. Recheck
    // once for this signal only. The normal timer is still the fallback.
    if ((!thumbDone && m_galView<0 && m_thumbDec && sender()==m_thumbDec && m_thumbDec->index()>=0) ||
        (!fullDone && m_galDec && sender()==m_galDec))
        QTimer::singleShot(4,this,SLOT(onGalTick()));
#endif
    if (fromPhoto || thumbDone) {
        const QImage im = fromPhoto ? selectedTile : m_thumbDec->result();
        const QString p = fromPhoto ? m_galDec->path() : m_thumbDec->thumbPath();
        const int idx = fromPhoto ? m_galView : m_thumbDec->thumbIndex();
        const QString stamp = fromPhoto ? selectedKey : m_thumbDec->thumbStamp();
        // A card can sit in the event queue after a same-time replacement.
        // Recheck the bounded edge sample only when accepting a grid result,
        // never from paint, pointer events or the 50 ms idle poll.
        const bool draft=fromPhoto ? selectedDraft : m_thumbDec->draft();
        bool tstop=(!fromPhoto && m_thumbDec->wasStopped()) ||
            (!im.isNull() && !PcamPhoto::Frame::tileAt(p,stamp));
        QByteArray sample;
        if (!tstop && !im.isNull()) {
            sample=PcamPhoto::Frame::readSample(p);
            tstop=sample.isEmpty() || stamp!=galSampledTile(p,sample);
            if (fromPhoto && fullDone) joinedSample=sample;
        }
        if (tstop && fromPhoto) {
            // The camera EXIF and the full decode must belong to one file.
            m_galDec->requestStop(true);
            m_photo.forgetCard();
            m_galThumbs.remove(p); m_galThumbStamps.remove(p);
            m_galQuickTiles.remove(p);
            m_photo.forgetPrevious();
            dirtyAll();
        }
        if (tstop && (!im.isNull() || (!fromPhoto && m_thumbDec->sourceChanged())) &&
            m_galQuickTiles.remove(p) && m_galView<0) update(gridLayout.grid());
        if (idx==-2 && tstop) m_galSweepPending=true;
        if (!tstop && idx>=0 && m_galView<0 && m_galFiles.value(idx)==p)
            m_thumbDec->passGridHints(plan);
        if (!fromPhoto && tstop && (!m_thumbDec->wasStopped() || m_thumbDec->sourceChanged()) &&
            m_galView<0 && idx>=first && idx<end && m_galFiles.at(idx)==p && !m_galThumbs.contains(p))
            failedTile=idx;
        if (!fromPhoto) m_thumbDec.retire();
        if (!tstop && idx >= 0 && idx < m_galFiles.size() && p == m_galFiles[idx]) {
            if (draft && !im.isNull()) {
                if ((fromPhoto || m_galView<0) && !m_galScanPending && !m_galThumbs.contains(p)) {
                    if (m_galQuickTiles.size()>=12 && !m_galQuickTiles.contains(p))
                        m_galQuickTiles.erase(m_galQuickTiles.begin());
                    m_galQuickTiles.insert(p,qMakePair(stamp,im));
                }
            } else if (!im.isNull()) {
                m_gridRetried.remove(idx);
                m_galQuickTiles.remove(p);
                m_galThumbs.insert(p, im); m_galThumbStamps.insert(p, stamp);
                if (m_photo.selected(idx,p)) m_photo.verifiedCard(im,sample,stamp);
            }
            else if (!fromPhoto && m_galView<0 && idx>=first && idx<end &&
                     !m_galThumbs.contains(p)) {
                // An empty read can be transient even if the file did not change.
                // Use the same one-retry budget as a changed source.
                failedTile=idx;
            }
            if (fromPhoto) m_photo.waitForCard(false);
            trimGalleryCards();
            // 仅网格沿用列表脏区。单图只在本张缩略图用作首张占位时重绘整页，取消或邻图回执不切开当前画面。
            if (m_galView < 0) {
                const QRect changed=gridLayout.cell(idx,m_galScroll).intersected(gridLayout.grid());
                if (!changed.isEmpty()) update(galBusy ? gridLayout.grid() : changed);
            }
            else if (idx == m_galView && !im.isNull() && !m_galFullBad.contains(idx) &&
                     m_photo.visible().isNull()) update();
        }
    }
    // Do not spin up more JPEG workers for rows that a fast fling will immediately leave.
    // Keep completed results; slow drags, stationary fingers and settled views can still fill.
#ifdef PCAM_TARGET_N8
    const int thumbFastSpeed=14;
#else
    const int thumbFastSpeed=20;
#endif
    const bool rising=m_gridGesture.sources && m_touchClk.elapsed()<96;
    // Reserve the gap between quick flicks for input. Once the viewport
    // stops changing, repeated short contacts must not starve visible tiles.
    const qint64 gridNow=QDateTime::currentMSecsSinceEpoch();
    const qint64 sinceMove=m_galLastScrollMs ? gridNow-m_galLastScrollMs : -1;
    const qint64 afterBurst=m_gridGesture.burstRelease ? gridNow-m_gridGesture.burstRelease : -1;
    const bool yieldThumb=m_galView<0 && (rising || m_gridGesture.pending ||
        (afterBurst>=0 && afterBurst<240 && sinceMove<500) ||
        (m_drag && sinceMove>=0 && sinceMove<54) ||
        (m_kinSurf==3 && m_kinT->isActive() && qAbs(m_kinSpeed)>=thumbFastSpeed));
    // The grid owns only thumbnail and maintenance work.
    if (failedTile<0 && !m_thumbDec && m_galView < 0 && !yieldThumb) {
        // 可见图优先。横屏每行 3 张、竖屏每行 2 张，窗口至多 12 张。
        const QString railPath=m_railDec ? m_railLatestWantPath : QString();
        int target=-1, bestD=0x7fffffff;
        for (int i=first;i<end;++i) {
            if (m_galThumbs.contains(m_galFiles.at(i)) || m_galBad.contains(i) ||
                m_galFiles.at(i)==railPath) continue;
            const bool visible=gridLayout.cell(i,m_galScroll).intersects(gridLayout.grid());
            if (galBusy && !visible) continue;
            const int delay=!visible ? 32 : m_gridRetried.contains(i) ? 20 :
                            m_galQuickTiles.contains(m_galFiles.at(i)) ? 12 : 0;
            const int d=gridLayout.rank(i,cur)+delay;
            if (d<bestD) { bestD=d; target=i; }
        }
        const bool onScreen=target>=0 && gridLayout.cell(target,m_galScroll).intersects(gridLayout.grid());
        if (target >= 0) {
            const QString tp = m_galFiles.at(target);
            if ((!m_thumbRetry.isValid() || m_thumbRetry.elapsed()>=500) &&
                (onScreen || !deferOptionalWork(false))) {
                plan.writer=&m_tilePool;
                plan.pictured=m_galQuickTiles.keys();
                plan.scroll=m_galScroll; plan.tall=gridLayout.tall; plan.optional=!onScreen;
                if (plan.bypass<9 && onScreen) {
                    try {
                        for (int i=first;i<end && plan.extra.size()<9;++i) {
                            if (i==target || m_galBad.contains(i) || m_gridRetried.contains(i) ||
                                !gridLayout.cell(i,m_galScroll).intersects(gridLayout.grid())) continue;
                            const QString &other=m_galFiles.at(i);
                            if (other!=railPath && !m_galThumbs.contains(other) && !m_galQuickTiles.contains(other) && !plan.cold.contains(other))
                                plan.extra.append(qMakePair(i,other));
                        }
                    } catch (...) { plan.extra.clear(); }
                }
                m_thumbDec=GalDec::launch(tp,target,QSize(640,480),true,QThread::LowPriority,GalDec::Grid,QString(),this,SLOT(onGalTick()),&plan);
                if (!m_thumbDec) { failedTile=target; m_thumbRetry.start(); }
            }
        } else if (!m_galDec && m_galSweepPending && !m_galScanPending && !galBusy &&
                   (!m_galLastScrollMs || QDateTime::currentMSecsSinceEpoch()-m_galLastScrollMs>=350) &&
                   !deferOptionalWork(false) && !PcamResources::active(PcamResources::Auxiliary) &&
                   PcamResources::canStart(PcamResources::Sweep)) {
            m_galSweepPending=false;
            GalDec *sweep=0;
            try {
                sweep=new GalSweep(m_galFiles);
                if (sweep) sweep->start(QThread::LowestPriority);
            } catch (...) {}
            if (sweep && (sweep->isRunning() || sweep->isFinished())) m_thumbDec=sweep;
            else delete sweep;
        }
    }
    if (failedTile>=0) {
        if (m_gridRetried.contains(failedTile)) {
            m_galQuickTiles.remove(m_galFiles.at(failedTile));
            m_galBad.insert(failedTile);
            update(gridLayout.grid());
            GLOG(QString("GAL tile retry exhausted idx=%1").arg(failedTile));
        } else m_gridRetried.insert(failedTile);
    }
    // Only a current selection may start a full image. On rotation a
    // completed native-size result remains usable in the new viewport.
    const QSize viewport=gridLayout.fit();
    if (m_photo.waitingForCard() && m_galDec && !m_galDec->wasStopped() &&
        m_galDec->index()==m_galView && m_photo.matches(m_galView,m_galDec->path(),viewport)) {
        const QString &file=m_galDec->path();
        const QString key=m_galThumbs.contains(file) ? m_galThumbStamps.value(file) : m_galQuickTiles.value(file).first;
        QByteArray sample;
        if (m_galDec->checkedCard(key,sample)) {
            if (m_galThumbs.contains(file)) m_photo.verifiedCard(m_galThumbs.value(file),sample,key);
            m_photo.waitForCard(false);
            GLOG(QString("GAL checked card idx=%1").arg(m_galView));
            update();
        }
    }
    if (m_galDec && !m_galDec->wasStopped() && m_photo.newRegion()) update();
    if (fullDone) {
        const GalDec::JobTime job=m_galDec->time;
        m_photo.observe(QSharedPointer<PcamPhotoRegion>());
        const int idx=m_galDec->index();
        PcamPhoto::Frame frame=m_galDec->frame();
        const bool noRetry=m_galDec->noRetry();
        const bool selected=idx==m_galView &&
            idx>=0 && idx<m_galFiles.size() && m_galFiles.at(idx)==frame.path &&
            m_photo.matches(idx,frame.path,viewport);
        const bool current=selected && !m_galDec->wasStopped();
        bool changed=selected && m_galDec->sourceChanged();
        m_galDec.retire();
        // A sample can change after an EXIF preview was already painted.
        // Do not leave it visible during the replacement read.
        if (selected && !current && m_galQuickTiles.remove(frame.path)) dirtyAll();
        if (current && !frame.image.isNull()) {
            const QString key=PcamPhotoPixels::fileStamp(frame.path);
            changed=(joinedSample.isEmpty() || frame.sample.isEmpty()) ? !frame.currentFile(frame.path,key) :
                (!frame.matches(frame.path,key) || frame.sample!=joinedSample);
        }
        if (changed) {
            m_photo.forgetCard();
            m_photo.waitForCard(false);
            // A completed worker can sit in the event queue during replacement.
            // Never arm deletion with the rejected reader's sample.
            m_galQuickTiles.remove(frame.path);m_galThumbs.remove(frame.path);m_galThumbStamps.remove(frame.path);
            m_photo.forgetPrevious();
            if (m_retriedPhoto==frame.path) {
                m_galFullBad.insert(idx);
                GLOG(QString("GAL revision retry exhausted idx=%1").arg(idx));
            } else m_retriedPhoto=frame.path;
            dirtyAll();
        } else if (current) {
            const bool sameView=frame.viewport==viewport;
            // accept() checks both dimensions against the CURRENT final target.
            frame.viewport=viewport;
            // A file can change between the tap and opening the full JPEG.
            // A matching full image must not leave an earlier revision in the grid.
            if (!frame.image.isNull() && !frame.sample.isEmpty() && m_galThumbStamps.contains(frame.path) &&
                m_galThumbStamps.value(frame.path)!=galSampledTile(frame.path,frame.sample)) {
                m_galThumbs.remove(frame.path); m_galThumbStamps.remove(frame.path);
            }
            if (m_photo.accept(idx,frame)) {
                m_gridRetried.remove(idx); m_retriedPhoto.clear();
                m_galPresent.start();
                GLOG(job.report(idx,wake,int(job.age.elapsed())));
                m_galBad.remove(idx);
                GLOG(QString("GAL final ready idx=%1 size=%2x%3").arg(idx)
                     .arg(frame.image.width()).arg(frame.image.height()));
                dirtyAll();
            } else if (!noRetry && sameView && m_photo.reclaimPrevious()) {
                // Freeing RAM cannot repair a timed-out read or premature JPEG end.
                GLOG(QString("GAL retry without previous idx=%1").arg(idx));
            } else if (noRetry || sameView) {
                if (!m_photo.rendered().image.isNull()) m_photo.forgetPrevious();
                m_photo.failedRead(frame);
                m_galFullBad.insert(idx);
                GLOG(QString("GAL full bad idx=%1").arg(idx));
                dirtyAll();
            }
        }
    }
    if (!galMoving && m_photo.ready() && !m_lutPickSaving && m_galView>=0) {
        PcamPhoto::FirstPaint &first=m_photo.first;
        if (!armed && first.rows) first.reset();
        // A late original can arrive at 10x. Give the exact endpoint priority
        // after the first strip of the launch frame is available.
        if (fitting && (!armed || first.rows!=0)) { m_photo.warmFit(true,48); return; }
        if (armed && first.rows>=0 && !first.complete()) {
            try { if (prepareGalleryStart()) return; } catch (...) {}
            first.clear(); first.rows=-1;
        }
        if (m_galZoom==1 && armed) m_photo.warmFit(false);
    }
    if (m_galDec || m_lutPickSaving || m_galView<0 ||
        m_galView>=m_galFiles.size() || m_photo.ready()) return;
    const QString &file=m_galFiles.at(m_galView);
    if (!m_photo.matches(m_galView,file,viewport) || m_galFullBad.contains(m_galView)) return;
    if (m_photo.launchDelayed()) return;
    // Leave the UI able to cancel or zoom during a CPU-bound full decode.
    const QString draft=m_galQuickTiles.value(file).first;
    const QString cached=m_galThumbs.contains(file) ? m_galThumbStamps.value(file) : QString();
    GalDec::Use use=m_photo.waitingForCard()?GalDec::FinalCheck:GalDec::Final;
    if (!draft.isEmpty()) use=GalDec::FinalWithDraft;
    if (cached.isEmpty() && m_photo.afterDelete()) use=GalDec::FinalAfterDelete;
    m_galDec=GalDec::launch(file,m_galView,viewport,false,QThread::LowPriority,
        use,draft.isEmpty()?cached:draft,this,SLOT(onGalTick()));
    if (!m_galDec) {
        if (!m_photo.retryLaunch()) {
            m_photo.forgetPrevious();
            m_galFullBad.insert(m_galView);
            GLOG(QString("GAL full bad idx=%1 thread start failed twice").arg(m_galView));
            dirtyAll();
        }
        return;
    }
    m_photo.observe(m_galDec->region());
    GLOG(QString("GAL final start idx=%1").arg(m_galView));
}
