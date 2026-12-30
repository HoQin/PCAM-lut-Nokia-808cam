bool PCamWindow::railAvailable() const
{
    return m_fg && m_surf==SMain && !m_captureCmdPending && m_camState!=CamEngine::Capturing &&
           !m_devPending && !m_devFinalizing;
}

// Cancel only optional reads. Never revoke the capture, save, LUT or settings writers.
void PCamWindow::suspendRailWork()
{
    m_railOpenPending=0;
    m_keptTiles.reset(); // suspend speculative disk copies, preserve stamped RAM cards
    if (m_railIndex || m_railDec || m_railRetried) m_railLatestNeedScan=true;
    m_railRetried=false;
    // A finished thread may still have its pre-suspend image queued in Qt.
    m_railLatestWantPath.clear();
    m_railIndex.cancel();
    m_railDec.cancel();
}

void PCamWindow::clearRailImage()
{
    m_railLatestPath.clear(); m_railLatestMtime=-1;
    m_railLatestThumb=QImage(); m_railDirty=true;
}

// A transient read, allocation or thread start failure gets one automatic
// retry. Only refresh the thumbnail. Never replay a tap to launch an app.
void PCamWindow::retryRailThumb()
{
    clearRailImage();
    m_railLatestNeedScan=!m_railRetried;
    GLOG(QString("RAIL refresh failed, retry=%1").arg(int(m_railLatestNeedScan)));
    if (!m_railRetried && railAvailable()) {
        m_railRetried=true;
        m_railLatestRefreshPending=true;
        QTimer::singleShot(800,this,SLOT(refreshRailLatest()));
    }
    if (railAvailable() && !m_optTrans && !m_adjOpen) update(QRect(480,0,160,360));
}

void PCamWindow::suspendGalleryReads()
{
    if (m_galleryIndex) m_galleryIndex->requestStop();
    m_photo.first.clear();
    m_photo.forgetPrevious();
    if (m_galDec && !m_galDec->isFinished()) {
#ifdef Q_OS_SYMBIAN
        // Only the foreground-to-background edge parks a direct reader.
        // Destruction cancels both a foreground job and an already parked one.
        const bool parked=!m_fg && m_surf==SGallery && !m_lutPickSaving && !m_galScanPending &&
            m_galView>=0 && m_galView==m_galDec->index() && m_galFiles.value(m_galView)==m_galDec->path() &&
            m_galPendingDel.isEmpty() && m_galDec->pauseDirect();
        if (!parked)
#endif
            m_galDec->requestStop();
    }
    if (m_thumbDec && !m_thumbDec->isFinished()) {
        if (m_thumbDec->index()==-2) m_galSweepPending=true;
        m_thumbDec->requestStop();
    }
}

// A tap joins an in-flight scan. The intent belongs to the foreground main
// page, not the worker. On a new shot the known path takes priority immediately.
void PCamWindow::queueRailIndex(bool open)
{
    if (!railAvailable()) return;
    if (open) m_railOpenPending=m_galleryTarget;
    m_railLatestNeedScan=false;
    m_railLatestHint.clear();
    if (m_railIndex) return;
    RailIndex *job=0;
    try {
        const QString card=m_sdDrive.isEmpty() ? QString() : m_sdDrive+QString(":/DCIM/Pcam");
        job=new RailIndex(HP("E:/DCIM/Pcam"),card);
        if (job && connect(job,SIGNAL(finished()),this,SLOT(onRailIndexDone()),Qt::QueuedConnection)) {
            m_railIndex=job;
            job->start(QThread::LowPriority);
            if (job->isRunning() || job->isFinished()) return;
        }
    } catch (...) {
        if (job && (job->isRunning() || job->isFinished())) return;
    }
    if (m_railIndex) job=m_railIndex.takeStopped();
    delete job;
    onRailIndexDone();
}

void PCamWindow::onRailIndexDone()
{
    RailIndex *job=m_railIndex;
    if (job && (job->isRunning() || !job->wait(0))) {
        QTimer::singleShot(10,this,SLOT(onRailIndexDone()));
        return;
    }
    const bool open=m_railOpenPending && m_railOpenPending==m_galleryTarget &&
                    !m_adjOpen && !m_shootAfterAf && !m_afShotPending && !m_count;
    m_railOpenPending=0;
    job=m_railIndex.takeStopped();
    const bool stopped=job && job->cancelled();
    const bool ok=job && job->ok;
    const QString latest=ok ? job->newest : QString();
    delete job;
    if (!railAvailable()) { m_railLatestNeedScan=true; return; }
    if (m_railLatestHint.isEmpty()) {
        if (stopped) { queueRailIndex(open); return; } // returned after foreground loss
        if (!ok) {
            if (open) { setMsg(U("请重试")); update(); }
            retryRailThumb();
            return;
        }
        if (latest.isEmpty() || !QFileInfo(latest).isFile()) {
            clearRailImage();
            m_railLatestNeedScan=false;
            if (open) { setMsg(U("还没有照片")); update(); }
            else if (!m_optTrans && !m_adjOpen) update(QRect(480,0,160,360));
            return;
        }
        m_railLatestHint=latest;
    }
    m_railLatestNeedScan=true;
    if (open) {
        m_railDirty=true;
        openLatestShot();
    } else refreshRailLatest();
}

void PCamWindow::openLatestShot()
{
    // 图库入口按钮已为“最新拍摄”在 m_railLatestPath 缓存了最新jpg；直接复用，省掉点击时再次目录扫描（约40ms）。
    // 审计修复：rail 缩略图仍在后台解码时 m_railLatestPath 还是旧图，但 m_railLatestHint 已更新为最新路径 → 优先用 hint，避免打开上一张。
    if (!railAvailable()) return;
    QString newest = m_railLatestHint;
    if (newest.isEmpty() || !QFileInfo(newest).isFile()) {
        newest = m_railLatestPath;
        if (m_railIndex || m_railLatestNeedScan || newest.isEmpty() || !QFileInfo(newest).isFile()) { queueRailIndex(true); return; }
    }
    m_railOpenPending=0;
    GLOG(QString("GALLERY -> latest shot via system gallery: %1").arg(newest));
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(newest))) {
        setMsg(U("照片无法打开，请重试")); update();
    }
}

void PCamWindow::openGlxGallery()
{
    if (!railAvailable()) return;
    m_railOpenPending=0;
    GLOG("GALLERY -> external system multimedia via glx.exe (embedded UI disabled)");
    bool launched = false;
#ifdef Q_OS_SYMBIAN
    RApaLsSession apa;
    TInt ae = apa.Connect();
    if (ae == KErrNone) {
        TUid glxUid = TUid::Uid(0);
        if (apa.GetAllApps() == KErrNone) { TApaAppInfo ai; while (apa.GetNextApp(ai) == KErrNone) { if (ai.iFullName.Find(_L("glx.exe")) != KErrNotFound) { glxUid = ai.iUid; break; } } }
        CCoeEnv *ce = CCoeEnv::Static();
        if (glxUid.iUid && ce) { TApaTaskList tl(ce->WsSession()); TApaTask tk = tl.FindApp(glxUid); if (tk.Exists()) { tk.BringToForeground(); launched = true; GLOG("GALLERY glx task BringToForeground"); } }
        if (!launched) {
            TRAPD(leave,
                CApaCommandLine *cmd = CApaCommandLine::NewLC();
                cmd->SetCommandL(EApaCommandOpen);
                cmd->SetExecutableNameL(_L("glx.exe"));
                TThreadId tid;
                ae=apa.StartApp(*cmd,tid);
                CleanupStack::PopAndDestroy(cmd);
            );
            if (leave!=KErrNone) ae=leave;
            launched=(ae==KErrNone);
            GLOG(QString("GALLERY glx start err=%1").arg(errName(ae)));
        }
        apa.Close();
    }
#endif
    if (!launched) queueRailIndex(true);
}

