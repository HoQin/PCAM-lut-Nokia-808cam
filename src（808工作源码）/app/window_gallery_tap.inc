// A quick cancel can show the verified card before the file list returns.
// Only the photo itself may take a new zoom gesture against the old list.
bool PCamWindow::reopeningPhotoAt(const QPoint &pt) const
{
    if (!m_galScanPending || m_surf!=SGallery || m_galView<0 || !m_fg ||
        m_lutPickGallery || m_lutPickSaving || !m_galPendingDel.isEmpty() ||
        m_galReopenPath.isEmpty() || m_galFiles.value(m_galView)!=m_galReopenPath ||
        !m_photo.displayed(m_galView,m_galReopenPath)) return false;
    const GalleryLayout g(portrait());
    return pt.x()>=18 && g.grid().contains(pt) &&
           !g.arrow(false).contains(pt) && !g.arrow(true).contains(pt);
}

int PCamWindow::photoPressKey(const QPoint &pt,int off) const
{
    // Reject an old control even if a scan completes before its release.
    if (m_galScanPending && !reopeningPhotoAt(pt) &&
        !(off<44 && QRect(0,-off,80,44).contains(pt))) return -1;
    return GalleryLayout(portrait()).headerKey(pt,off,m_lutPickGallery);
}

void PCamWindow::galleryTap(const QPoint &pt)
{
    // 用户真机：切页冷却期内左上返回也应生效（mousePress已放行该热区，这里不能再被二次拦截）
    const qreal controlsZoom=m_photo.navigationZoom(m_galZoom);
    const int galHoffPre = (m_galView >= 0) ? galHeaderOff(controlsZoom) : 0;
    const bool backInCooldown = (galHoffPre < 46 && QRect(0, -galHoffPre, 80, 44).contains(pt));
    const bool photoOnly=reopeningPhotoAt(pt);
    if (m_galScanPending && !photoOnly) {
        if (!backInCooldown) return;
        if (!m_galReopenPath.isEmpty()) {
            m_galReopenPath.clear(); m_galView=-1; selectGalleryPhoto();
            if (m_galleryIndex) m_galleryIndex->requestStop();
            dirtyAll();
            return;
        }
    }
    const bool freshGrid = m_clickPageReady && m_galView < 0 && (pt.y() >= 52 || (pt.y() >= 0 && pt.y() < 46));
    const GalleryLayout g(portrait());
    const bool freshPhoto=(m_clickPageReady || photoOnly) && m_galView>=0 && g.photoInput(pt,galHoffPre,m_lutPickGallery);
    if (QDateTime::currentMSecsSinceEpoch() < m_pageGuard.deadline() && !backInCooldown && !freshGrid && !freshPhoto) return;
    if (m_captureCmdPending) { GLOG("GAL tap ignored: capture command pending"); return; }   // 审计修复：拍摄指令在飞不先改 pick/状态后被 openSurface 拒绝
    if (!m_fg) return;
    if (!m_galPendingDel.isEmpty()) {
        if (!backInCooldown) return;
        m_galPendingDel.clear();
        setMsg(U("删除失败，请稍后重试"));
    }
    if (m_lutPickSaving) { GLOG("GAL LUT save busy -> ignore tap (back/delete/left/right/color)"); return; }   // beta：素材库保存中禁止返回、左右切换、删除等所有点击
    const int galHoff = galHoffPre;
    if (galHoff < 46 && QRect(0, -galHoff, 80, 44).contains(pt)) {   // 热点随顶栏同量上移
        if (m_galView >= 0) { m_galView=-1; selectGalleryPhoto(); dirtyAll(); }
        else if (m_lutPickGallery) { m_lutPickGallery = false; openSurface(SLut); }   // beta：择图取消→回LUT库（保留已有选择/旧自选图）
        else openSurface(SMain);                              // 列表 → 拍摄界面
        return;
    }
    if (m_galView >= 0) {
        const bool action=galHoff<46 && g.action(galHoff).contains(pt);
        const bool color=galHoff<46 && !m_lutPickGallery && g.color(galHoff).contains(pt);
        if ((action && m_lutPickGallery) || color) {
            s_galTapT=0;
            const int idx=m_galView;
            if (idx>=m_galFiles.size()) return;
            const QString pick=m_galFiles.at(idx);
            const QString key=lutInputStamp(pick);
            const QByteArray selected=PcamPhoto::Frame::readSample(pick);
            const PcamPhoto::Frame &full=m_photo.base();
            const QImage tile=m_galThumbs.value(pick);
            const QString quick=tile.isNull()?m_galQuickTiles.value(pick).first:QString();
            const QString tileKey=tile.isNull() && quick.isEmpty()?QString():galSampledTile(pick,selected);
            // A file can be selected before either decoder completes. Never
            // associate pixels already on screen with a replaced file.
            if (key.isEmpty() || selected.isEmpty() || m_photo.staleProgress(pick+"|"+key,selected) ||
                (m_photo.ready() && (!full.matches(pick,pick+"|"+key) || (!full.sample.isEmpty() && full.sample!=selected))) ||
                (!m_photo.ready() && !quick.isEmpty() && quick!=tileKey) ||
                (!m_photo.ready() && !tile.isNull() && (m_galThumbStamps.value(pick).isEmpty() ||
                  m_galThumbStamps.value(pick)!=tileKey))) {
                RemovedGalleryCache::discard(m_tilePool,full.sample.isEmpty()?m_galThumbStamps.value(pick):galSampledTile(pick,full.sample));
                m_photo.clear(); m_galQuickTiles.remove(pick); m_galThumbs.remove(pick); m_galThumbStamps.remove(pick);
                selectGalleryPhoto(); setMsg(U("图片已更改，请重新选择")); dirtyAll(); return;
            }
            const bool large=m_photo.ready() && (full.image.width()>520 || full.image.height()>360);
            QImage base;
            if (m_photo.ready() && !large) base=lutPickPreviewBase(full.image);
            else if (!tile.isNull() && (!m_photo.ready() ||
                     (!m_galThumbStamps.value(pick).isEmpty() && m_galThumbStamps.value(pick)==tileKey)))
                base=lutPickPreviewBase(tile);
            snapshotLutForPick();
            m_lutFromGallery=color || m_lutFromGallery;
            m_lutPickGallery=false; m_lutPickPath=pick; m_lutPickInputStamp=key; m_lutPickInputSample=selected;
            m_lutPickDisplaySize=m_photo.ready() ? full.source : QSize();
            m_lutPickBase=base;
            m_lutPickNote.clear(); if (m_lutPickNoteT) m_lutPickNoteT->stop();
            m_lutPrevValid=false; m_lutPrev=Lut(); m_lutPrevGraded=QImage();
            m_lutPrevSel=-1; m_lutPrevPath.clear();
            setLut(-1,false);
            startLutPickHiRes(pick,idx);
            const bool reuse=m_lutWorker && full.qtOriginal && full.image.size()==full.source &&
                full.matches(pick,pick+"|"+key);
            if (reuse) m_lutWorker->offerPick(pick,key,selected,full.image,full.orientation);
            if (large && !m_lutPickHiDec)
                m_lutPickHiDec=GalDec::launch(pick,idx,QSize(520,360),false,QThread::LowPriority,
                    GalDec::Normal,QString(),0,0,0,&full);
            GLOG(QString("LUTPICK local idx=%1 color=%2 card=%3x%4 original=%5")
                .arg(idx).arg(int(color)).arg(base.width()).arg(base.height()).arg(int(reuse)));
            openSurface(SLut);
            return;
        }
        if (action) {
            s_galTapT=0;
            if (m_photo.deleteBlocked()) { GLOG("GAL repeat delete blocked"); return; }
            const QString dpath = m_galFiles[m_galView];
            // 审计修复（真机删除失败日志）：解码线程仍占用当前图时，直接 remove 必失败弹窗；先请求停止，等线程结束由 onGalTick 重试，
            // 期间只显示“正在删除…”，不误报删除失败。
            // Stop any remaining list work before sampling the active reader.
            // The single-image page never needs additional grid cache probes.
            if (m_thumbDec && !m_thumbDec->isFinished()) m_thumbDec->requestStop();
            const bool decBusy = (m_galDec && m_galDec->path() == dpath && !m_galDec->isFinished())
                              || (m_thumbDec && m_thumbDec->path() == dpath && !m_thumbDec->isFinished())
                              || (m_railDec && m_railDec->path() == dpath && !m_railDec->isFinished())
                              || (m_lutPickHiDec && m_lutPickHiDec->path() == dpath && !m_lutPickHiDec->isFinished());
            if (m_galDec && m_galDec->path() == dpath) m_galDec->requestStop();
            if (m_railDec && m_railDec->path() == dpath) m_railDec->requestStop();   // 第二轮：刚拍完 rail 正在解码最新成片时也要等它释放文件
            if (m_lutPickHiDec && m_lutPickHiDec->path() == dpath) m_lutPickHiDec->requestStop();
            if (decBusy) {
                m_galDeleteStamp = galThumbCachePathFor(dpath);
                if (m_galDeleteStamp.isEmpty()) {
                    setMsg(U("删除失败，请稍后重试")); dirtyAll(); return;
                }
                m_galDeleteClock.start();
                m_photo.deferDelete();
                m_galPendingDel << dpath;
                setMsg(U("正在删除…"));
                GLOG(QString("GAL delete deferred until decoder stops path=%1").arg(dpath));
                dirtyAll(); return;
            }
            m_galDeleteClock.start();
            if (!deleteGalleryCurrent(dpath,QString(),false)) {
                setMsg(U("删除失败，请稍后重试"));
                GLOG("GAL delete FAILED -> keep item, no retry");
                dirtyAll(); return;
            }
            m_galT->start();
            onGalTick();
            return;
        }
        const int n = m_galFiles.size();
        const int step=g.arrow(false).contains(pt) ? -1 : g.arrow(true).contains(pt) ? 1 : 0;
        if (step && n<=1 && m_galZoom<=1.01) return;
        if (step && n>1 && controlsZoom<=1.01) {
            m_galView=(m_galView+n+step)%n; s_galTapT=0;
            selectGalleryPhoto();
            m_photo.commitPress();
            onGalTick();
            dirtyAll();
            return;
        }
        // A tap during the return cannot restart it or arm the next zoom.
        // Visible controls above and actual pan/pinch still take over.
        if (m_photo.pressedDuringFit()) { s_galTapT=0; return; }
        // Both directions use the existing double-tap window.
        const bool fit=m_galZoom>1.01;
        const qint64 now=QDateTime::currentMSecsSinceEpoch();
        const qint64 galDoubleMs=900; const int galDoublePx=72;
        const qint64 dt=now-s_galTapT; const int dist=(pt-s_galTapPt).manhattanLength();
        if (!s_galTapT || dt<0 || dt>galDoubleMs || dist>galDoublePx) {
            if (fit && s_galTapT && dt>=0)
                GLOG(QString("GAL double-tap rejected dt=%1ms dist=%2px (limits %3/%4)").arg(dt).arg(dist).arg(galDoubleMs).arg(galDoublePx));
            s_galTapT=now; s_galTapPt=pt;
            return;
        }
        s_galTapT=0; m_galZoomIdx=m_galView; m_galPinching=false;
        m_galZoom0=fit ? 1.0 : 2.0;
        if (fit) {
            m_galFling=false; m_galFlingVX=m_galFlingVY=0;
        } else {
            m_photo.zoomIntent();
            m_galPan=QPointF();
        }
        if (!m_photo.hasFrame()) {
            // Keep the requested zoom for the first image. Navigation stays
            // at fit and no animation timer repaints the empty page.
            if (m_galZoomAnimT) m_galZoomAnimT->stop();
            m_galZoom=m_galZoom0; m_galPan=QPointF();
            if (fit) m_photo.resetZoom();
            GLOG(QString("GAL pending zoom x%1").arg(m_galZoom));
            return;
        }
        m_galZoomAnimPanFrom=m_galPan; m_galZoomAnimPanTo=QPointF();
        m_galZoomAnimFrom=m_galZoom; m_galZoomAnimTo=m_galZoom0;
        m_galFitPaint.begin(fit,m_galView);
        m_zoomPath.begin(fit?3:2,QPointF());
        m_galZoomAnimDur=220; m_galZoomAnimClock.restart();
        if (m_galZoomAnimT) {
            m_galZoomAnimT->start();
            // Queue the first change in this input dispatch. Waiting for
            // a timer here can lose an entire WSERV paint on the 808.
            onGalZoomAnim();
        }
        if (fit) GLOG("GAL double-tap -> fit 1.0x (220ms ease-out, pan synced)");
        else GLOG("GAL double-tap -> zoom 2.0x (220ms constant speed)");
        return;
    }
    // 2026-12-25：素材库网格上栏双击返回顶部；仅排除左上返回热点(0,0,80,44)，其余上栏区域均可
    if (pt.y() < 46 && !(pt.x() < 80 && pt.y() < 44)) {
        const qint64 hnow = QDateTime::currentMSecsSinceEpoch();
        const qint64 hdt = hnow - s_galTapT;
        const int hdist = (pt - s_galTapPt).manhattanLength();
        if (s_galTapT && hdt >= 0 && hdt <= 600 && hdist <= 72) {
            s_galTapT = 0;
            if (m_galScroll != 0) { m_galScroll = 0; m_galLastScrollMs=0; GLOG("GAL header double-tap -> scroll top"); dirtyAll(); }
            else GLOG("GAL header double-tap (already top)");
            return;
        }
        s_galTapT = hnow; s_galTapPt = pt;
        return;
    }
    // 2026-12-25：防“点停惯性/刚滑完就松手”误开图——惯性仍在跑或350ms内滚动过，网格点击不开图（顶栏双击/返回已在上面处理）
    if ((m_kinSurf == 3 && m_kinT->isActive()) || (m_galLastScrollMs > 0 && QDateTime::currentMSecsSinceEpoch()>=m_galLastScrollMs && QDateTime::currentMSecsSinceEpoch() - m_galLastScrollMs < 350)) {
        GLOG("GAL tap suppressed during/recent scroll");
        return;
    }
    if (!g.grid().contains(pt)) return;
    const int start = g.row(m_galScroll) * g.cols;
    const int end = qMin(m_galFiles.size(), start + g.ahead() * g.cols);
    for (int i = start; i < end; ++i) {
        if (g.cell(i, m_galScroll).contains(pt)) {
            m_galView = i;
            selectGalleryPhoto();
            m_photo.commitPress();
            onGalTick();                                              // v36：点缩略图立即开始大图解码，不等下一拍
            dirtyAll(); return;
        }
    }
}
