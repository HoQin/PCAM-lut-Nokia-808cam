// Validate on re-entry and on save, before accepting a prepared result. A save
// already in progress retains its own ticket and publication checks.
bool PCamWindow::matchesPickedFile(const QString &path) const
{
    return !path.isEmpty() && !m_lutPickInputStamp.isEmpty() && !m_lutPickInputSample.isEmpty() &&
        lutInputStamp(path)==m_lutPickInputStamp && PcamPhoto::Frame::unchanged(path,m_lutPickInputSample);
}

void PCamWindow::checkLutPickRevision()
{
    if (m_surf!=SLut || m_lutPickSaving || m_lutPickPath.isEmpty()) return;
    if (matchesPickedFile(m_lutPickPath)) return;
    m_galDec.cancel(); m_photo.forgetPrevious();
    cancelLutQuick(); cancelLutPickHiRes(); cancelLutPickPrep();
    if (m_lutWorker) m_lutWorker->clearPickBaseCache();
    m_lutPickHiBgPaused=false; m_lutFromGallery=false; m_lutPickGallery=false;
    m_lutPickBase=QImage(); m_lutPickDisplaySize=QSize();
    m_lutPickPath.clear(); m_lutPickInputStamp.clear(); m_lutPickInputSample.clear();
    restoreLutForPick();
    m_lutPickNote=U("图片已更改，请重新选择");
    if (m_lutPickNoteT) m_lutPickNoteT->start(5000);
    GLOG("LUTPICK stale selection dropped");
    dirtyAll();
}

// Schedule the selected card independently from the full-size save input.
// Neither leaving the viewer nor choosing a LUT waits on this timer.
void PCamWindow::startLutPickHiRes(const QString &path, int idx)
{
    if (m_lutPickSaving || path.isEmpty() || path!=m_lutPickPath ||
        m_lutPickInputStamp.isEmpty()) return;
    if (m_lutPickHiDec) m_lutPickHiDec->requestStop();
    m_lutPickHiPendingPath=path;
    m_lutPickHiPendingIdx=idx;
    if (!m_lutPickHiT->isActive()) m_lutPickHiT->start();
}

void PCamWindow::cancelLutPickHiRes()
{
    m_lutPickHiPendingPath.clear(); m_lutPickHiPendingIdx = -1;
    if (m_lutPickHiDec) {
        m_lutPickHiDec->requestStop();
        if (m_lutPickHiT && !m_lutPickHiT->isActive()) m_lutPickHiT->start();   // 仍需轮询回收运行中的线程
    } else if (m_lutPickHiT && m_lutPickHiT->isActive()) m_lutPickHiT->stop();
}

void PCamWindow::onLutPickHiTick()
{
    PcamPhoto::Frame card;
    bool completed=false;
    if (m_lutPickHiDec) {
        if (!m_lutPickHiDec->isFinished() || !m_lutPickHiDec->wait(0)) return;
        completed=!m_lutPickHiDec->wasStopped();
        if (completed) card=m_lutPickHiDec->frame();
        delete m_lutPickHiDec; m_lutPickHiDec=0;
    }
    const QString path=m_lutPickHiPendingPath;
    const int idx=m_lutPickHiPendingIdx;
    m_lutPickHiPendingPath.clear(); m_lutPickHiPendingIdx=-1;
    m_lutPickHiT->stop();
    if (!m_fg || m_surf!=SLut || m_lutPickSaving || !m_lutWorker ||
        path.isEmpty() || path!=m_lutPickPath || m_lutPickInputStamp.isEmpty()) return;
    if (completed && card.valid() && !card.sample.isEmpty() && card.sample==m_lutPickInputSample &&
        card.matches(path,path+"|"+m_lutPickInputStamp) && lutInputStamp(path)==m_lutPickInputStamp) {
        const QImage base=lutPickPreviewBase(card.image);
        if (!base.isNull()) {
            m_lutPickDisplaySize=card.source;
            m_lutPickBase=base;
            // A selection can precede this card. Any in-flight quick job
            // checks base.cacheKey() before publishing and retries on mismatch.
            if (m_lutOn) m_lutGraded=lutGradedCard(base,m_lut);
            if (m_lutPrevValid) m_lutPrevGraded=lutGradedCard(base,m_lutPrev);
            dirtyAll();
        }
    } else if (completed && card.path==path) {
        // The selected file may already be back. Never accept the intervening card.
        checkLutPickRevision();
        if (path!=m_lutPickPath) return;
    }
    if (m_lutPickBase.isNull()) {
        if (!completed && lutInputStamp(path)==m_lutPickInputStamp) {
            m_lutPickHiDec=GalDec::launch(path,idx,QSize(520,360),false,QThread::LowPriority);
            if (m_lutPickHiDec) {
                m_lutPickHiPendingPath=path; m_lutPickHiPendingIdx=idx;
                m_lutPickHiT->start(); return;
            }
        }
        m_lutPickNote=U("预览失败，请重新选择");
        if (m_lutPickNoteT) m_lutPickNoteT->start(5000);
        dirtyAll(); return;
    }
    // Entering a picker never schedules a second full image decode.
    GLOG(QString("LUTPICK card idx=%1 size=%2x%3")
        .arg(idx).arg(m_lutPickBase.width()).arg(m_lutPickBase.height()));
}

// beta：LUT库提示（已保存/保存失败等）5秒自动清除；清后drawLuts自动恢复显示当前LUT名称/原生。
void PCamWindow::onLutPickNoteTimeout()
{
    if (m_lutPickNote.isEmpty()) return;
    m_lutPickNote.clear();
    if (m_surf == SLut) dirtyAll();
}

void PCamWindow::onLutPickSaveDone(const QString &src, const QString &dst, bool ok, int jobId)
{
    GLOG(QString("LUTPICK save done id=%1 ok=%2 dst=%3").arg(jobId).arg(ok ? 1 : 0).arg(dst));
    if (!m_lutPickSaving || jobId != m_lutPickSaveId) { GLOG(QString("LUTPICK save STALE id=%1 cur=%2").arg(jobId).arg(m_lutPickSaveId)); return; }
    m_lutWorker->setPriority(QThread::LowPriority);   // beta：恢复原Low优先级（冲洗动画时让UI先跑）
    if (m_lutPickSaveWatchT) m_lutPickSaveWatchT->stop();
    if (!ok) { failLutPickSaveState(U("保存失败，请重试"), "worker reported failure"); return; }
    if (src != m_lutPickPath || dst != m_lutPickDst || dst.isEmpty()) {
        failLutPickSaveState(U("保存状态失效，请重试"), QString("return mismatch src=%1 expectedDst=%2").arg(src).arg(m_lutPickDst));
        return;
    }
    const bool backToGallery = m_lutFromGallery;
    QString outputStamp; QByteArray outputSample;
    QImage rendered;
    int orientation=1;
    const QImage savedCard=m_lutWorker->takePickCard(jobId,src,m_lutPickInputStamp,dst,outputStamp,
                                                    backToGallery && m_fg ? &rendered : 0,&orientation,&outputSample);
    m_lutPickSaving = false; m_lutPickSaveId = 0;
    commitLutForPick();             // U9：保存成功才把当前 LUT 选择持久化
    if (m_lutWorker) m_lutWorker->clearPickBaseCache();   // U12：保存成功后释放全尺寸源图缓存
    const QString fname = QFileInfo(dst).fileName();
    // 成功：更新rail最新成片、清自选底图/原生切换记忆，当前LUT保留；恢复默认示例预览（下次进LUT库时正确）
    m_lutPickNote.clear(); if (m_lutPickNoteT) m_lutPickNoteT->stop();
    m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear();
    m_lutPickPath.clear(); m_lutPickBase = QImage(); m_lutPickDst.clear();
    if (m_lutOn && m_lut.isValid() && !m_carBase.isNull()) { m_lutGraded = lutGradedCard(m_carBase, m_lut); } else m_lutGraded = QImage();
    if (!m_railLatestHint.isEmpty() && m_railLatestHint != dst) m_railLatestPrevHint = m_railLatestHint;
    m_railLatestHint = dst; m_railLatestNeedScan = true; m_railDirty = true;   // 回主界面rail可直接用最新成片
    if (backToGallery) {   // beta：素材库「择色套图」返回模式——成功后立即刷新素材库并显示新成片，不再需退出取景界面再进
        m_lutFromGallery = false;
        // Keep the centre clear for inspection even without a zoom gesture.
        setMsg(U("已保存：") + fname,900);
        m_gallerySavedPath=dst;
        GLOG(QString("LUTPICK save OK (gallery mode) -> %1 (current LUT kept=%2); refresh gallery now").arg(dst).arg(m_lutOn ? 1 : 0));
        // Finish the transaction before switching surfaces. The old grid
        // has no row for this JPEG and must never become the gesture target.
        closeGallery();
        m_galReopenPath=dst;
        if (!savedCard.isNull()) {
            try {
                const QString key=galSampledTile(dst,outputSample);
                if (!key.isEmpty() && !outputStamp.isEmpty() && outputStamp==lutInputStamp(dst)) {
                    rememberSavedCard(dst,key,savedCard);
                    if (m_fg && !rendered.isNull()) {
                        int vacant;
                        GalleryIndex::row(m_galFiles,dst,&vacant);
                        if (vacant>=0) {
                            m_galFiles.insert(vacant,dst);
                            m_galView=vacant;
                            selectGalleryPhoto(); // validates the moved file against the writer sample
                            if (m_galThumbStamps.value(dst)==key)
                                m_photo.offerRender(dst,dst+"|"+outputStamp,rendered,orientation);
                        }
                    }
                    GLOG(QString("LUTPICK saved tile id=%1 size=%2x%3 render=%4").arg(jobId)
                         .arg(savedCard.width()).arg(savedCard.height()).arg(!m_photo.rendered().image.isNull()));
                }
            } catch (...) { m_galThumbs.remove(dst); m_galThumbStamps.remove(dst); }
        }
        openSurface(SGallery); // also schedules a rescan; background completion defers until resume
        GLOG(QString("GAL refresh after LUT save -> target=%1 view=%2 files=%3").arg(dst).arg(m_galView).arg(m_galFiles.size()));
        dirtyAll();
        return;
    }
    m_lutPickNote = U("已保存：") + fname; if (m_lutPickNoteT) m_lutPickNoteT->start(5000);   // 5秒后自动消失，恢复LUT名称
    GLOG(QString("LUTPICK save OK -> %1 (current LUT kept=%2)").arg(dst).arg(m_lutOn ? 1 : 0));
    dirtyAll();
}

// Shared policy for speculative work only. No worker locks or filesystem queries.
bool PCamWindow::deferOptionalWork(bool prepare)
{
    const bool capture = m_captureCmdPending || m_camState == CamEngine::Capturing ||
        m_devPending || m_devBusy || m_devFinalizing || m_devConfirmWait ||
        m_devDiscardPending || m_lutPickSaving;
    const bool moving = m_ui.travel || m_touchScr ||
        ((m_kinSurf == 2 || m_kinSurf == 3) && m_kinT && m_kinT->isActive());
    const bool competing = m_ui.mouse || m_ui.touch || m_pressId || m_drag ||
        m_galDec || m_lutPickHiDec || m_railDec || m_dh.reader;
    // A prep may queue immediately after its own source read. Exempt the
    // prime here: blocking it would discard the useful overlap.
    const bool priority=capture || PcamResources::saving() ||
        (!prepare && (PcamResources::active(PcamResources::PickPrime) ||
                      PcamResources::active(PcamResources::SpareRead)));
    return m_idleWork.defer(prepare, priority, moving,
                            competing || PcamResources::touching() || PcamResources::active(PcamResources::Painting) ||
                            PcamResources::backlogged() || PcamResources::slowFrame());
}

// U10：选 LUT 后真正静置 1600ms 才启动后台预执行；期间再改选/离页/保存都会重置或取消。
void PCamWindow::onLutPickPrepDebounce()
{
    if (m_lq.pending()) return;
    if (!m_fg || m_lutPickSaving || m_surf != SLut || m_lutPickPath.isEmpty() || !m_lutOn || !m_lut.isValid()) return;
    // The same single-shot timer rechecks the current selection. An explicit
    // save stops it and enters startLutPickPrep directly at normal priority.
    if (m_lutPickPrepDebounceT && deferOptionalWork(true)) {
        m_lutPickPrepDebounceT->start(400);
        return;
    }
    scheduleLutPickPrepNow();
}

void PCamWindow::scheduleLutPickPrepNow()
{
    if (!m_fg || m_lutPickSaving || m_surf != SLut || m_lutPickPath.isEmpty() || !m_lutOn || !m_lut.isValid()) return;
    startLutPickPrep();
}

// U4：择图保存看门狗。worker 线程异常退出或 90s 仍未完成 → 撤销任务、解锁、释放占位、恢复原LUT并提示。
void PCamWindow::onLutPickSaveWatch()
{
    if (!m_lutPickSaving) { if (m_lutPickSaveWatchT) m_lutPickSaveWatchT->stop(); return; }
    if (m_lutPickSaveId>0) { finalizeLutPickPrepared(); return; }
    if (m_lutWorker && !m_lutPickPrepReady && m_lutPickPrepId>0) {
        PcamFinalReceipt r;
        if (m_lutWorker->takePickReceipt(m_lutPickPrepId,r) &&
            r.source==m_lutPickPath && r.output==m_lutPickPrepTmp) {
            onLutPickPrepDone(r.source,r.output,r.ok,r.id);
            return;
        }
    }
    const qint64 el = m_lutPickSaveClock.elapsed();
    const bool workerDead = (m_lutWorker && m_lutWorker->isFinished());
    if (!workerDead && el < 90000) return;
    GLOG(QString("LUTPICK save WATCHDOG fired elapsed=%1ms workerDead=%2 saveId=%3 prepId=%4").arg(el).arg(workerDead ? 1 : 0).arg(m_lutPickSaveId).arg(m_lutPickPrepId));
    if (m_lutWorker) m_lutWorker->abortJob();   // 审计修复：即使 worker 已死也清队列/撤 gate，后续 submit 会因 isFinished 拒绝
    ++m_devJobId;
    failLutPickSaveState(workerDead ? U("保存线程异常，请重启应用") : U("保存超时，请重试"), QString("watchdog elapsed=%1ms workerDead=%2").arg(el).arg(workerDead ? 1 : 0));
}

