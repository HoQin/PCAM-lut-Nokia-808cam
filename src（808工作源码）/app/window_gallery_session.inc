// ================================================================ 素材库（E:/DCIM/Pcam 缩略图网格）
void PCamWindow::scanGallery()
{
    if (m_galleryIndex) return;
    m_galQuickTiles.clear();
    GalleryIndex *job=0;
    try {
        if (!m_galScanPending) {
            if (!m_fg || m_surf!=SGallery || m_lutPickSaving ||
                (!m_photo.ready() && m_galThumbStamps.isEmpty())) return;
            const PcamPhoto::Frame &active=m_photo.base();
            job=new GalleryIndex(m_galThumbStamps,active.path,active.stamp,active.sample);
        } else {
            QStringList roots;
            roots << HP("E:/DCIM/Pcam");
            const QString cardRoot=m_sdDrive+QString(":/DCIM/Pcam");
            // The index worker checks both directories. Avoid a synchronous
            // Volume call in the input thread before opening the gallery.
            roots << cardRoot;
            QStringList cards=m_galThumbs.keys();
            // Include a card that can arrive while the directory is being read.
            if (m_railDec && !m_railLatestWantPath.isEmpty() && !cards.contains(m_railLatestWantPath))
                cards.append(m_railLatestWantPath);
            job=new GalleryIndex(roots,cardRoot,m_galReopenPath,cards);
        }
        if (job && connect(job,SIGNAL(finished()),this,SLOT(onGalleryIndexDone()),Qt::QueuedConnection)) {
            m_galleryIndex=job;
            job->start(QThread::LowPriority);
            if (job->isRunning() || job->isFinished()) return;
        }
    } catch (...) {
        if (job && (job->isRunning() || job->isFinished())) return;
    }
    if (m_galleryIndex) job=m_galleryIndex.takeStopped();
    delete job;
    onGalleryIndexDone();  // Failed to launch. No finished() will follow.
}

void PCamWindow::onGalleryIndexDone()
{
    GalleryIndex *job=m_galleryIndex;
    if (job && (job->isRunning() || !job->wait(0))) {
        QTimer::singleShot(10,this,SLOT(onGalleryIndexDone()));
        return;
    }
    job=m_galleryIndex.takeStopped();
    if (job && job->checking) {
        // The user can navigate or restart the gallery during the metadata read.
        // A full scan takes precedence. A second resume needs its own snapshot.
        const bool visible=m_fg && m_surf==SGallery;
        const bool cancelled=job->cancelled();
        if (visible && !m_galScanPending && !cancelled && job->ok && !m_lutPickSaving) {
            const QString selected=m_galFiles.value(m_galView);
            const bool reload=!job->activeStamp.isEmpty() &&
                m_photo.invalidate(job->reopen,job->activeStamp,job->activeSample);
            RemovedGalleryCache::discard(m_tilePool,job->replacedTile);
            bool changedHere=reload;
            int removed=0;
            for (QHash<QString,QString>::const_iterator it=job->stamps.constBegin(); it!=job->stamps.constEnd(); ++it) {
                if (m_galThumbStamps.value(it.key())!=it.value()) continue;
                m_galThumbStamps.remove(it.key()); m_galThumbs.remove(it.key());
                if (it.key()==selected && !m_photo.ready()) changedHere=true;
                ++removed;
            }
            if (changedHere) {
                m_photo.forgetCard();
                m_galFullBad.remove(m_galView);
                // Reject the old press without swallowing an ongoing pinch or pan.
                m_listTapCancelled=true;
                if (m_galPendingDel.removeAll(selected)) {
                    m_galDeleteStamp.clear();
                    setMsg(U("图片已更改，请重新选择"));
                }
            }
            if (reload) m_galDec.cancel();
            if (removed || reload) dirtyAll();
            GLOG(QString("GAL resume checked=%1 reload=%2 removed=%3")
                .arg(job->cached.size()).arg(int(reload)).arg(removed));
        }
        delete job;
        if (visible && m_galScanPending) finishGalleryOpen();
        else if (visible && cancelled) scanGallery();
        return;
    }
    const bool current=m_fg && m_surf==SGallery && m_galScanPending;
    if (!current || (job && (job->cancelled() || job->reopen!=m_galReopenPath))) {
        delete job;
        if (current) finishGalleryOpen();
        return;
    }
    m_galScanPending=false;
    m_galQuickTiles.clear();
    m_galPendingDel.clear();
    m_gridRetried.clear(); m_retriedPhoto.clear();
    m_galBad.clear(); m_galFullBad.clear();
    // Never turn an old grid tap into a selection on a new row. Keep drags and back.
    if (m_gridGesture.sources && !m_gridGesture.drag && m_gridGesture.down.y()>=46)
        m_gridGesture.cancelled=true;
    if (m_gridGesture.pending) {
        m_gridGesture.pending=false;
        m_listTapTimer->stop();
    }
    if (job && job->ok) {
        m_galFiles=job->files;
        for (QHash<QString,QImage>::iterator it=m_galThumbs.begin(); it!=m_galThumbs.end(); ) {
            const QString st=job->stamps.value(it.key());
            if (st.isEmpty() || m_galThumbStamps.value(it.key())!=st) {
                m_galThumbStamps.remove(it.key());
                it=m_galThumbs.erase(it);
            } else ++it;
        }
        m_galSweepPending=true;
        GLOG(QString("GAL scan files=%1 unique=%2 pendingDel=%3 async=1")
             .arg(job->count).arg(m_galFiles.size()).arg(m_galPendingDel.size()));
    } else {
        m_galFiles.clear();
        GLOG("GAL scan failed to launch or complete");
        setMsg(U("可用内存不足，请关闭其他程序或换小图"));
    }
    delete job;
    m_galScroll=qBound(0,m_galScroll,GalleryLayout(portrait()).limit(m_galFiles.size()));
    const PcamPhoto::Frame saved=m_photo.rendered();
    const QString target=m_galReopenPath;
    m_galReopenPath.clear();
    const int next=target.isEmpty() ? -1 : GalleryIndex::row(m_galFiles,target);
    // A scan can finish between two pinch samples. Only a positively
    // identified, unchanged selection may keep the live gesture.
    const bool retained=next>=0 && m_galThumbs.contains(target);
    const bool savedMatch=retained && !saved.image.isNull() &&
        saved.matches(target,PcamPhotoPixels::fileStamp(target)) &&
        m_galThumbStamps.value(target)==galThumbCachePathFor(target);
    const bool selected=retained && next==m_galView && m_photo.selected(next,target);
    const bool same=selected && (savedMatch ||
        (saved.image.isNull() && matchesPickedFile(target) &&
         (m_photo.ready() ? m_photo.base().sample==m_lutPickInputSample &&
                             m_photo.base().matches(target,target+"|"+m_lutPickInputStamp)
                          : m_galDec && !m_galDec->wasStopped() && m_galDec->index()==next &&
                             m_galDec->path()==target)));
    if (!target.isEmpty()) GLOG(QString("GAL reopen single target=%1 -> idx=%2 same=%3")
        .arg(target).arg(next).arg(int(same)));
    m_galView=next;
    // Pending scans reject controls at press time. A confirmed same
    // selection keeps the photo contact, including a first tap.
    if (!same) {
        if (!saved.image.isNull()) stopUiSlide();
        if (m_photo.ready() && m_photo.base().path==target) m_photo.leave(true);
        else m_photo.clear();
        selectGalleryPhoto();
        if (savedMatch && m_galThumbs.contains(target))
            m_photo.offerRender(saved.path,saved.stamp,saved.image,saved.orientation);
    }
    m_galT->start();
    if (!m_galFiles.isEmpty()) onGalTick();
    dirtyAll();
}

// 退页首帧已画出来后再刷新最新照片缩略图；扫描/解码都不再阻塞换页。
void PCamWindow::refreshRailLatest()
{
    m_railLatestRefreshPending = false;
    if (!m_railLatestNeedScan || !railAvailable()) return;
    QString lp;
    if (!m_railLatestHint.isEmpty() && QFileInfo(m_railLatestHint).isFile()) lp = m_railLatestHint;   // 正常/冲洗返回：O(1) 已知最新，不做目录扫描
    else { queueRailIndex(false); return; }
    const QFileInfo lfi(lp); const qint64 lmt = lfi.lastModified().toMSecsSinceEpoch();
    // A refresh can follow a same-size replacement with the same FAT time.
    // Let the worker validate the current byte sample even on a RAM hit.
    if (m_railDec) {   // 已有后台解码：同目标就等；不同目标协作停止旧解码，完成回调里再重新排
        if (m_railDec->path() == lp && m_railLatestWantMtime == lmt) return;
        m_railDec->requestStop(); m_railLatestNeedScan = false; return; // completion rechecks latest hint
    }
    // 2026-12-23：返回取景器时，主线程同步 decode最新成片做64x64 rail 曾卡2.65–3.32s（BOOST gap=2822/2649/3327，RAIL log后才回帧）。
    // 改为GalDec后台低优先级缩放解码；返回时先保持旧rail缩略图，完成后只小范围update，不再拖累VF/AF。
    if (lp!=m_railLatestWantPath || lmt!=m_railLatestWantMtime) m_railRetried=false;
    m_railLatestWantPath = lp; m_railLatestWantMtime = lmt;
    m_railLatestNeedScan=false;
    const QString key=railThumbCachePathFor(lp);
    if (!key.isEmpty()) {
        GalDec::GridPlan plan; plan.writer=&m_tilePool;
        PcamPhoto::Frame card;
        card.path=lp; card.stamp=m_galThumbStamps.value(lp); card.image=m_galThumbs.value(lp);
        m_railDec=GalDec::launch(lp,-1,QSize(640,480),true,QThread::LowPriority,
                                GalDec::Rail,key,this,SLOT(onRailDecDone()),&plan,&card);
    }
    if (!m_railDec) {
        retryRailThumb();
        return;
    }
    GLOG(QString("RAIL latest thumb decode start (async) %1").arg(lp));
}

void PCamWindow::onRailDecDone()
{
    if (!m_railDec) return;
    if (!m_railDec.ready()) { QTimer::singleShot(10,this,SLOT(onRailDecDone())); return; }
    const QImage im = m_railDec->result();
    const QString p = m_railDec->path();
    const bool stopped = m_railDec->wasStopped();
    const QImage grid=m_railDec->railGrid();
    const QString stamp=m_railDec->thumbStamp();
    const QString wantP = m_railLatestWantPath; const qint64 wantMt = m_railLatestWantMtime;
    m_railDec.retire();
    GosClock check; check.start();
    const QFileInfo fi(p);
    // 解码中若新成片或缓存命中已更换入口目标，旧结果走下方重新解析。
    const bool current=p==wantP && p==m_railLatestHint && fi.isFile() &&
        fi.lastModified().toMSecsSinceEpoch()==wantMt;
    // A source can change during the read yet retain its file time.
    const bool good=current && !stopped && !im.isNull() && !stamp.isEmpty() && stamp==galThumbCachePathFor(p);
    if (check.elapsed()>30)
        GLOG(QString("RAIL verify slow ms=%1 current=%2 ok=%3").arg(check.elapsed()).arg(int(current)).arg(int(good)));
    if (current) {
        if (!good) { retryRailThumb(); return; }
        if (!grid.isNull() && (m_galThumbs.contains(p) || m_galThumbs.size()<12)) {
            m_galThumbs.insert(p,grid); m_galThumbStamps.insert(p,stamp);
            m_galQuickTiles.remove(p);
            if (m_fg && m_surf==SGallery && !m_galScanPending && m_galView<0) {
                const int row=GalleryIndex::row(m_galFiles,p);
                if (row>=0) {
                    const GalleryLayout g(portrait());
                    const QRect cell=g.cell(row,m_galScroll).intersected(g.grid());
                    if (!cell.isEmpty()) update(cell);
                }
                GLOG(QString("RAIL grid handoff idx=%1").arg(row));
            }
        }
        m_railRetried=false;
        const QImage sq=im;
        m_railLatestPath = p; m_railLatestMtime = wantMt; m_railLatestThumb = sq;
        m_railLatestNeedScan = false; m_railDirty = true;
        // 缓存仍照常更新。其他页面或转场中不插入右侧条带刷新，回到取景页由 m_railDirty 重建。
        if (m_fg && m_surf == SMain && !m_optTrans && !m_adjOpen) update(QRect(480, 0, 160, 360));
        GLOG(QString("RAIL latest thumb async done %1 -> %2x%3").arg(p).arg(sq.width()).arg(sq.height()));
        if (m_keptTiles && railAvailable()) tryGalleryTask(m_tilePool,m_keptTiles.take());
        return;
    }
    GLOG(QString("RAIL obsolete stop=%1").arg(int(stopped)));
    m_railLatestNeedScan = true;   // 取消/目标变化/文件消失：由refresh重新解析最新或回退
    if (railAvailable()) QTimer::singleShot(0, this, SLOT(refreshRailLatest()));
}

// 图库页已先上屏（openSurface）→ 这时才做真正的目录扫描/暂停取景器/启动缩略图解码。
void PCamWindow::finishGalleryOpen()
{
    if (!m_fg || m_surf!=SGallery || !m_galScanPending || m_galleryIndex) return;
    camSend(m_cam, CamEngine::CmdSetVfPaused, true);
    scanGallery();
}


// 方向切换不重扫、不改文件顺序。同一照片保留在途读取，用实际像素检查新视口。
void PCamWindow::resetGalleryOrientation(bool wasPortrait)
{
    m_gridGesture=GridGesture(); m_gridPointer=GridPointer();
    if (m_surf != SGallery || wasPortrait == portrait()) return;
    const GalleryLayout oldLayout(wasPortrait), next(portrait());
    const int first = oldLayout.row(m_galScroll) * oldLayout.cols;
    const int anchor = (m_galView >= 0) ? m_galView : first;
    m_galScroll = qBound(0, (anchor / next.cols) * next.stepY, next.limit(m_galFiles.size()));
    // selectGalleryPhoto compares both viewports before retiring the frame.
    m_galLastScrollMs = 0; m_scroll0 = m_galScroll; s_galTapT = 0;
#ifdef Q_OS_SYMBIAN
    m_gridDelivery=GridDelivery();
#endif
    if (m_kinSurf == 3) {
        if (m_kinT) m_kinT->stop();
        m_kinSurf = 0; m_kinSpeed = 0; m_kinAcc = 0;
    }
    if (m_galZoomAnimT) m_galZoomAnimT->stop();
    m_galZoom = m_galZoom0 = 1; m_galZoomIdx = -1; m_galFitW = m_galFitH = 0;
    m_pinch.due.stop(); m_zoomPath.kind=0;
    m_galPan = m_galPanAtTouch = QPointF(); m_galPinching = m_galFling = false;
    m_galFlingVX = m_galFlingVY = 0;
    m_galReanchor = m_galPinchTail = false; m_galPinchId0 = m_galPinchId1 = -1;
    if (m_galView>=0) selectGalleryPhoto(); // a grid turn preserves the same thumbnail request
    if (m_galT) m_galT->setInterval(50);
    update();
}

// Use the very same geometry for a prepared frame and a live gesture.
// Pan stays in screen coordinates when the bars move in discrete steps.
static QRectF galPlacement(qreal z,bool tall,int fw,int fh,QPointF &pan)
{
    const QRect area=galViewArea(z,tall);
    const qreal dw=fw*z, dh=fh*z;
    qreal mx=0,my=0;
    galPanMax(dw,dh,area,&mx,&my,z);
    pan.setX(qBound(-mx,pan.x(),mx));
    pan.setY(qBound(-my,pan.y(),my));
    return QRectF((area.width()-dw)*0.5+pan.x(),area.top()+(area.height()-dh)*0.5+pan.y(),dw,dh);
}

static void galStep(qreal from,qreal to,const QPointF &start,const QPointF &end,int duration,
                    qreal t,bool tall,qreal &zoom,QPointF &pan)
{
    const bool back=duration==220 && to==1 && from>1;
    qreal e;
    if (back && from>=2) {
        const qreal edge=0.10, u=qMin(t,1-t);
        const qreal ramp=u<edge ? u*u/(2*edge) : u-edge*0.5;
        const qreal portion=ramp/(1-edge);
        zoom=pow(from,t<0.5 ? 1-portion : portion);
        e=(from-zoom)/(from-1);
    } else {
        e=zoomAnimProgress(t,from,to,duration);
        zoom=from+(to-from)*e;
    }
    pan=start+(end-start)*e;
    if (back || (duration==220 && from==1 && to==2)) {
        const QRect a=galViewArea(from,tall), b=galViewArea(to,tall), c=galViewArea(zoom,tall);
        const qreal y=a.top()+a.height()*0.5;
        pan.ry()+=y+(b.top()+b.height()*0.5-y)*e-(c.top()+c.height()*0.5);
    }
}

void PCamWindow::onGalZoomAnim()
{
    if (!m_galZoomAnimT || !m_galZoomAnimT->isActive()) return;
    if (!m_fg || m_surf!=SGallery || m_galView<0 || m_galPinching || m_touchScr) {
        m_galZoomAnimT->stop(); return;
    }
    const int ms=int(m_galZoomAnimClock.elapsed());
    const bool tap=m_galZoomAnimDur==220;
    const bool back=tap && m_galZoomAnimTo==1;
    // The scaled frame is visible only after raster and submission. Allow
    // up to one refresh of lead, growing from zero after the shared first step.
    const int due=ms+(back && m_photo.ready() ? qBound(0,(ms-16)/8,16) : 0);
    if (due>=m_galZoomAnimDur || (back && due>=206 && m_photo.ready())) {
        m_galZoom=m_galZoomAnimTo; m_galPan=m_galZoomAnimPanTo;
        m_galZoomAnimT->stop();
        if (m_galZoom<=1.01) { m_galPan=QPointF(); m_photo.resetZoom(); }
        if (back) m_galFitPaint.settled=true;
    } else {
        qreal t=qreal(due)/m_galZoomAnimDur;
        if (tap) t=qMax(t,zoomFirstStep());
        const qreal old=m_galZoom;
        galStep(m_galZoomAnimFrom,m_galZoomAnimTo,m_galZoomAnimPanFrom,m_galZoomAnimPanTo,
                m_galZoomAnimDur,t,portrait(),m_galZoom,m_galPan);
        galPlacement(m_galZoom,portrait(),m_galFitW,m_galFitH,m_galPan);
        if (tap && old==m_galZoom) return;
    }
    if (m_galFitPaint.row>=0) m_galFitPaint.request(ms);
    m_galZoomIdx=m_galView;
    update();
}

// All entrances (tap, arrows, orientation, delete, LUT return) bind the
// photo before painting. No navigation or worker creation from drawGallery.
void PCamWindow::selectGalleryPhoto()
{
    const QSize vp=GalleryLayout(portrait()).fit();
    const QString file=m_galFiles.value(m_galView);
    if (m_galView>=0 && m_railDec && !m_railDec->wasStopped()) suspendRailWork();
    if (m_photo.matches(m_galView,file,vp)) return;
#ifdef Q_OS_SYMBIAN
    // Snapshot before cancellation, which may wake and retire the request.
    const bool waitForIO=m_galDec && m_galDec->path()!=file && m_galDec->waitingForRead();
#endif
    // A rotation keeps the same source read. Switching files cancels it.
    if (m_galDec && (m_galView<0 || m_galDec->index()!=m_galView ||
                     m_galDec->path()!=file)) m_galDec.cancel();
    if (m_thumbDec && !m_thumbDec->isFinished()) m_thumbDec->requestStop();
    if (m_galZoomAnimT) m_galZoomAnimT->stop();
    m_galZoomIdx=m_galView; m_galZoom=m_galZoom0=1;
    m_pinch.due.stop(); m_zoomPath.kind=0;
    m_galPan=QPointF(); m_galFling=m_galPinching=false;
    m_galFlingVX=m_galFlingVY=0; m_galFitW=m_galFitH=0;
    m_galReanchor=m_galPinchTail=false;
    m_galPinchId0=m_galPinchId1=-1; s_galTapT=0;
    const bool turning=m_photo.selected(m_galView,file);
    m_galPresent=GosClock();
    m_photo.select(m_galView,file,vp);
    // A fast Cancel may rejoin the same job before its last strip.
    // Mismatched rows and paths were cancelled above. Rebind on rescan too.
    if (m_galView>=0 && !turning && m_galDec && !m_galDec->wasStopped() && !m_photo.ready())
        m_photo.observe(m_galDec->region());
    if (m_galView>=0) {
        // FAT timestamps are coarse. One shared edge read on a new
        // selection checks both the retained full frame and its card.
        const bool returning=m_photo.ready();
        const bool hasCard=m_galQuickTiles.contains(file) || m_galThumbStamps.contains(file);
#ifdef Q_OS_SYMBIAN
        // Keep both the pixels and their revision for the grid, delete
        // and colour actions. Only the selected view waits for validation.
        if (waitForIO && !turning && !returning && hasCard && file!=m_gallerySavedPath) {
            m_photo.waitForCard(true);
            GLOG(QString("GAL defer card idx=%1 previous=%2").arg(m_galView).arg(m_galDec->index()));
        } else
#endif
        if (!turning && (returning || hasCard)) {
            GosClock probe; probe.start();
            const QByteArray sample=PcamPhoto::Frame::readSample(file);
            if (hasCard) {
                const QString key=galSampledTile(file,sample);
                if (m_galQuickTiles.value(file).first!=key) m_galQuickTiles.remove(file);
                if (key.isEmpty() || m_galThumbStamps.value(file)!=key) {
                    m_galThumbs.remove(file); m_galThumbStamps.remove(file);
                    m_photo.forgetCard();
                } else m_photo.verifiedCard(m_galThumbs.value(file),sample,key);
            }
            const PcamPhoto::Frame &base=m_photo.base();
            if (returning && (!base.matches(file,PcamPhotoPixels::fileStamp(file)) ||
                              (!base.sample.isEmpty() && base.sample!=sample))) {
                const QString old=base.stamp;
                const QString stale=galSampledTile(file,base.sample);
                m_photo.invalidate(file,old);
                RemovedGalleryCache::discard(m_tilePool,stale);
                GLOG("GAL return changed source");
            }
            if (probe.elapsed()>45)
                GLOG(QString("GAL card verify idx=%1 ms=%2 returning=%3").arg(m_galView)
                     .arg(probe.elapsed()).arg(int(returning)));
        }
        // A temporary read/allocation failure only suppresses automatic
        // retries while showing this selection. A new visit can try again.
        if (!turning) { m_retriedPhoto.clear(); m_galFullBad.remove(m_galView); }
        // Grid layers already match by path, pixels, size and orientation.
        // Discard them under pressure, on deletion and on gallery exit.
        if (!PcamPhotoPixels::room(112*1048576)) clearGalleryCards();
        GLOG(QString("GAL select idx=%1 ram=%2 viewport=%3x%4").arg(m_galView).arg(m_photo.ready()?1:0)
             .arg(vp.width()).arg(vp.height()));
    }
}

bool PCamWindow::deleteGalleryCurrent(const QString &dpath, const QString &stamp, bool deferred)
{
    if (!m_fg || m_surf!=SGallery || m_lutPickGallery || m_lutPickSaving || m_photo.deleteBlocked(deferred) ||
        dpath.isEmpty() || m_galView<0 || m_galView>=m_galFiles.size() || m_galFiles.at(m_galView)!=dpath)
        return false;
    GosClock cost; cost.start();
    // A missing entry is already gone. Never remove a replacement at the same path.
    const QByteArray sample=PcamPhoto::Frame::readSample(dpath);
    const QString current=galSampledTile(dpath,sample);
    if (deferred && (stamp.isEmpty() || !m_galDeleteClock.isValid() || m_galDeleteClock.elapsed()>=5000))
        return false;
    const bool replaced=deferred && !current.isEmpty() && current!=stamp;
    // A cached image may predate a replacement even before the first tap.
    // Refresh that row and require a new action. Never retry a deletion.
    bool changed=replaced;
    if (!changed && !current.isEmpty()) {
        const QString version=PcamPhotoPixels::fileStamp(dpath);
        if (m_photo.ready()) changed=!m_photo.base().matches(dpath,version) ||
            m_photo.base().sample!=sample;
        else changed=m_photo.changedCard(current,sample) || m_photo.staleProgress(version,sample) ||
            (m_galQuickTiles.contains(dpath) && current!=m_galQuickTiles.value(dpath).first) ||
            (m_galThumbStamps.contains(dpath) && current!=m_galThumbStamps.value(dpath));
    }
    if (changed) {
        const QString stale=deferred ? stamp : m_galThumbStamps.value(dpath);
        m_photo.clear(); m_galQuickTiles.remove(dpath); m_galThumbs.remove(dpath); m_galThumbStamps.remove(dpath);
        m_galFullBad.remove(m_galView); selectGalleryPhoto();
        if (stale!=current) RemovedGalleryCache::discard(m_tilePool,stale);
        m_galSweepPending=true;
        GLOG("GAL delete blocked changed source");
        return false;
    }
    const int checked=int(cost.elapsed());
    // Without an identity never attempt an unlink. Only retire a missing
    // row on a positive file-server result, not a failed media read.
    if (current.isEmpty() ? !confirmedMissing(dpath) : !removeFileChecked(dpath,"GAL delete")) return false;
    if (QFile::exists(dpath)) return false;
    const int removed=int(cost.elapsed());

    // The same row and button may immediately belong to a different file.
    // Require a fresh press from either event stream. Only Delete is debounced.
    m_pickNeedTouchBegin=m_pickNeedMousePress=true;
    if (m_galZoomAnimT) m_galZoomAnimT->stop();
    m_galQuickTiles.remove(dpath); m_galThumbs.remove(dpath); m_galThumbStamps.remove(dpath);
    m_galSweepPending=true;
    clearGalleryCards();
    m_railLatestNeedScan=true;
    // A grid handoff can finish while the button is off screen. Retire
    // those pixels too, or Back paints the deleted shot until rescan.
    if (m_railLatestPath.compare(dpath,Qt::CaseInsensitive)==0) {
        clearRailImage();
        GLOG("RAIL deleted image retired");
    }
    if (m_railLatestHint.compare(dpath,Qt::CaseInsensitive)==0) {
        m_railLatestHint=QFileInfo(m_railLatestPrevHint).isFile() ? m_railLatestPrevHint : QString();
        m_railLatestPrevHint.clear();
    }
    if (m_railLatestPrevHint.compare(dpath,Qt::CaseInsensitive)==0) m_railLatestPrevHint.clear();
    m_gridRetried.clear(); m_retriedPhoto.clear();
    m_galBad.clear(); m_galFullBad.clear();
    m_galFiles.removeAt(m_galView);
    m_photo.removeCurrent(m_galFiles.value(qMin(m_galView,m_galFiles.size()-1)));
    if (m_galFiles.isEmpty()) m_galView=-1;
    else if (m_galView>=m_galFiles.size()) m_galView=m_galFiles.size()-1;
    m_galScroll=qBound(0,m_galScroll,GalleryLayout(portrait()).limit(m_galFiles.size()));
    const int retired=int(cost.elapsed());
    selectGalleryPhoto();
    m_photo.deleted();
    // Verify the next visible card before starting any competing cache I/O.
    const int selected=int(cost.elapsed());
    RemovedGalleryCache::discard(m_tilePool,deferred ? stamp : current);
    GLOG(QString("GAL remove cost checkMs=%1 unlinkMs=%2 retireMs=%3 selectMs=%4 queueMs=%5")
         .arg(checked).arg(removed-checked).arg(retired-removed).arg(selected-retired)
         .arg(int(cost.elapsed())-selected));
    if (deferred) { m_msg.clear(); if (m_msgT) m_msgT->stop(); }
    GLOG(QString("GAL delete OK deferred=%1 ms=%2 left=%3").arg(int(deferred))
         .arg(m_galDeleteClock.elapsed()).arg(m_galFiles.size()));
    dirtyAll();
    return true;
}

// Both the live queue and the last completed tile on close share this limit.
// Evict missing files first, then the farthest non-selected card.
void PCamWindow::trimGalleryCards()
{
    if (m_galThumbs.size()<=12) return;
    const GalleryLayout layout(portrait());
    const int top=layout.row(m_galScroll);
    while (m_galThumbs.size()>12) {
        QString far;
        int farD=-1;
        for (QHash<QString,QImage>::const_iterator it=m_galThumbs.constBegin(); it!=m_galThumbs.constEnd(); ++it) {
            const int ix=GalleryIndex::row(m_galFiles,it.key());
            if (ix<0) { far=it.key(); break; }
            if (ix==m_galView) continue;
            const int dist=qAbs(ix-m_galView);
            const int rank=m_galView<0 ? layout.rank(ix,top) : qMin(dist,m_galFiles.size()-dist);
            if (rank>farD) { farD=rank; far=it.key(); }
        }
        if (far.isEmpty()) break;
        m_galThumbs.remove(far);
        m_galThumbStamps.remove(far);
    }
}
