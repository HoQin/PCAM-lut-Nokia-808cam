// beta：LUT库「保存效果」——后台全尺寸对自选图套当前LUT，另存新名（不覆盖源图/旧成片）。
void PCamWindow::startLutPickSave()
{
    if (m_lutPickSaving) return;
    if (m_lutPickPath.isEmpty() || !m_lutOn || !m_lut.isValid()) return;
    checkLutPickRevision();
    if (m_lutPickPath.isEmpty()) return;
    if (!m_lutWorker || m_lutPickInputStamp.isEmpty()) {
        m_lutPickNote = U("所选图片不存在");
        if (m_lutPickNoteT) m_lutPickNoteT->start(5000);
        dirtyAll(); return;
    }
    qint64 pixels = 0;
    { // Advisory size only. The worker validates the actual source and dimensions.
      const QSize fullSz=m_lutPickDisplaySize;
      if (fullSz.isValid()) { pixels = (qint64)fullSz.width() * fullSz.height();
          if (pixels > kLutMaxPixels) {
              m_lutPickNote = U("图片超过12MP，不支持LUT效果"); if (m_lutPickNoteT) m_lutPickNoteT->start(5000); GLOG(QString("LUTPICK save refused >12MP %1x%2 %3").arg(fullSz.width()).arg(fullSz.height()).arg(m_lutPickPath)); dirtyAll(); return; } } }
    if (!retirePickedReader()) m_galDec.cancel();
    m_photo.forgetPrevious(); // save owns the source and memory budget
    const bool prepReadyNow = m_lutPickPrepId>0 && m_lutPickPrepReady && !m_lutPickPrepTmp.isEmpty()
        && m_lutPickPrepPath == m_lutPath;
    const bool prepInFlight = !m_lutPickPrepReady && m_lutPickPrepId > 0 && m_lutPickPrepPath == m_lutPath;
    if (!prepReadyNow && !prepInFlight && !lutPickMemoryOk(pixels)) {   // 第二轮：已有完整结果/在途 prep 不需要再解码，不能按全量内存门槛假拒绝
        m_lutPickNote = U("可用内存不足，请关闭其他程序或换小图"); if (m_lutPickNoteT) m_lutPickNoteT->start(5000);
        GLOG("LUTPICK save refused: memory precheck failed"); dirtyAll(); return;
    }
    if (m_lutPickPrepDebounceT) m_lutPickPrepDebounceT->stop();
    m_lutPickSaving = true; m_lutPickSaveId = 0; m_lutPickDst.clear();
    // 保存键与单图删除键重叠。废弃旧手势，保存结束后各路径须从新按下开始。
    m_pickNeedMousePress = m_pickNeedTouchBegin = true;
    m_pressId = 0; m_drag = false; m_touchScr = false; m_touchScrolledList = false;
    if (m_kinSurf == 2) { m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0; }
    m_lutPickSaveClock.start();
    if (m_lutPickSaveWatchT) m_lutPickSaveWatchT->start();
    m_lutPickNote.clear(); if (m_lutPickNoteT) m_lutPickNoteT->stop();
    cancelLutPickHiRes();
    dirtyAll();
    GLOG(QString("LUTPICK save requested src=%1 dst=%2 lut=%3 prepReady=%4 prepId=%5").arg(m_lutPickPath).arg(m_lutPickDst).arg(m_lut.name()).arg(m_lutPickPrepReady ? 1 : 0).arg(m_lutPickPrepId));
    if (prepReadyNow) {
        finalizeLutPickPrepared();   // 选LUT后已执行完：同卷原子改名到最终名，立即保存/返回
        return;
    }
    if (prepInFlight) {
        // The user can request save after a warm result lost its wake.
        PcamFinalReceipt r;
        if (m_lutWorker->takePickReceipt(m_lutPickPrepId,r) &&
            r.source==m_lutPickPath && r.output==m_lutPickPrepTmp) {
            onLutPickPrepDone(r.source,r.output,r.ok,r.id);
            return;
        }   // 正按最新LUT执行：只等待，完成回调里自动提交；不重新解码/不二次执行
        m_lutWorker->setPriority(QThread::NormalPriority);   // 用户已明确点保存：提速，spinner等待
        GLOG("LUTPICK save waiting for in-flight prep (latest LUT); priority raised Normal");
        dirtyAll(); return;
    }
    // 尚无预执行（历史状态/预执行失败）→ 立即按当前LUT启动一次；saving状态下仍允许启动等待
    GLOG("LUTPICK save starts latest prep now (no prior warm result)");
    startLutPickPrep();
    if (m_lutPickSaving && !m_lutPickPrepId) failLutPickSaveState(U("LUT 处理未启动，请重试"), "prep not started");
    dirtyAll();
}

// 2026-12-23 视觉/后台剥离（对齐冲图页）：主线程先完成/显示低像素LUT预览；后台全尺寸任务立即启动，但用IdlePriority只吃空闲CPU。
// 不因触摸取消、不等静置；改选LUT才会abort旧任务。用户点保存时若未就绪，startLutPickSave把worker提Normal并转圈等。
void PCamWindow::scheduleLutPickPrep()
{
    if (m_lq.pending()) return;
    if (m_lutPickSaving) return;   // 2026-12-23存图稳定硬保护：保存等待期间，任何自动调度都绝不能扰动在途prep/其gate
    if (!m_fg || m_surf != SLut || m_lutPickPath.isEmpty() || !m_lutOn || !m_lut.isValid()) return;
    if (m_lutPickPrepReady && !m_lutPickPrepTmp.isEmpty() && m_lutPickPrepPath == m_lutPath) return;
    if (m_lutPickPrepId > 0 && !m_lutPickPrepReady && m_lutPickPrepPath == m_lutPath) return;
    // The debounce has not committed any memory yet. The current reader
    // can finish during it. Save and actual prep still cancel before allocation.
    const bool joining=m_galDec && !m_galDec->wasStopped() && m_galDec->path()==m_lutPickPath;
    if (!joining && m_lutWorker && !m_lutPickInputStamp.isEmpty()) {
        m_photo.forgetPrevious();
        m_lutWorker->setPriority(QThread::IdlePriority);
        m_lutWorker->primePick(m_lutPickPath,m_lutPickInputStamp);
    }
    if (!m_lutPickPrepDebounceT) { startLutPickPrep(); return; }
    if (m_lutPickPrepDebounceT->isActive()) m_lutPickPrepDebounceT->stop();
    m_lutPickPrepDebounceT->start(1600);   // U10：真正静置 1600ms 后才启动后台全尺寸预执行
    GLOG(QString("LUTPICK prep debounce armed 1600ms lut=%1 path=%2").arg(m_lutPath).arg(m_lutPickPath));
}

// 2026-12-23：选LUT后立即预执行 — 仅当前LUT/当前自选图；改选前先取消旧任务（gate撤销/删temp）。
void PCamWindow::cancelLutPickPrep()
{
    if (m_lutPickPrepDebounceT) m_lutPickPrepDebounceT->stop();
    const int pid = m_lutPickPrepId;
    const bool hasState = (m_lutPickPrepId > 0) || m_lutPickPrepReady || !m_lutPickPrepTmp.isEmpty() || !m_lutPickPrepLut.isEmpty() || !m_lutPickPrepPath.isEmpty();
    if (!hasState) return; // No temp owned by this selection. No synchronous delete probes.
    if (m_lutWorker) m_lutWorker->expectPickRender(0);
    if (m_lutWorker && pid > 0 && !m_lutPickPrepReady) { m_lutWorker->abortJob(); m_devJobId++; m_lutWorker->setPriority(QThread::IdlePriority); }   // 中止在途LUT预执行；旧回调作废；若正处不可中断保存则降Low，别抢UI（start新预执行会再提Normal）
    if (m_lutWorker) m_lutWorker->retirePick(pid);
    GLOG(QString("LUTPICK prep cancelled id=%1").arg(pid));
    m_lutPickPrepReady = false; m_lutPickPrepId = 0; m_lutPickPrepTmp.clear(); m_lutPickPrepLut.clear(); m_lutPickPrepPath.clear();
    dirtyAll();
}

void PCamWindow::startLutPickPrep()
{
    if (m_lutPickPrepDebounceT) m_lutPickPrepDebounceT->stop();
    if (!m_fg || m_surf != SLut || m_lutPickPath.isEmpty() || !m_lutOn || !m_lut.isValid()) return;
    if (m_lutPickInputStamp.isEmpty()) {
        cancelLutPickPrep();
        if (m_lutPickSaving) failLutPickSaveState(U("图片已更改，请重新选择"), "prep source changed");
        return;
    }
    if (m_lutPickPrepReady && !m_lutPickPrepTmp.isEmpty() && m_lutPickPrepPath == m_lutPath) return;   // 当前LUT已就绪
    if (m_lutPickPrepId > 0 && !m_lutPickPrepReady && m_lutPickPrepPath == m_lutPath) return;   // 当前LUT正在执行：不重启
    qint64 pixels = 0;
    { // Advisory size only. The worker validates the actual source and dimensions.
      const QSize fs0=m_lutPickDisplaySize;
      if (fs0.isValid()) { pixels = (qint64)fs0.width() * fs0.height();
          if (pixels > kLutMaxPixels) {   // 与保存相同的12MP闸门
              if (m_lutPickSaving) { cancelLutPickPrep(); failLutPickSaveState(U("图片超过12MP，不支持LUT效果"), "prep >12MP while saving"); return; }
              cancelLutPickPrep(); m_lutPickNote = U("图片超过12MP，不支持LUT效果"); if (m_lutPickNoteT) m_lutPickNoteT->start(5000); dirtyAll(); return; } } }
    if (!retirePickedReader()) m_galDec.cancel();
    m_photo.forgetPrevious();
    if (!lutPickMemoryOk(pixels)) {   // U12：预执行前内存预检
        if (m_lutPickSaving) { cancelLutPickPrep(); failLutPickSaveState(U("可用内存不足，请关闭其他程序或换小图"), "prep memory precheck failed while saving"); return; }
        cancelLutPickPrep();
        m_lutPickNote = U("可用内存不足，请关闭其他程序或换小图"); if (m_lutPickNoteT) m_lutPickNoteT->start(5000);
        dirtyAll(); return;
    }
    cancelLutPickPrep();   // 改选LUT：旧任务立即作废并彻底删旧temp（同源图的新任务随后复用worker内源图缓存）
    const QString prep = m_lutPickPath + ".pickprep";
    const int id = ++m_devJobId;
    m_lutPickPrepId = id; m_lutPickPrepTmp = prep; m_lutPickPrepLut = m_lut.name(); m_lutPickPrepPath = m_lutPath; m_lutPickPrepReady = false;
    m_lutWorker->setPriority(m_lutPickSaving ? QThread::NormalPriority : QThread::IdlePriority);   // 2026-12-23视觉/后台剥离：自动预执行Idle只吃空闲CPU；保存等待时才Normal
    // pickSave=true 避免占用冲洗页的m_devBase，pickPrep=true 用onLutPickPrepDone回调；写同目录隐藏temp，确认后才改最终名。
    m_lutWorker->expectPickRender(m_fg && m_lutFromGallery ? id : 0);
    const bool queued = m_lutWorker->submit(m_lut, m_lutPickPath, prep, false, m_jpegQ, 0, true, id, QByteArray(), false, true, true, 0, 0, 0, true, m_lutPickInputStamp);
    if (!queued) {   // U5/U7：submit 被拒绝（如析构 drain/停止）时不得留下“永远保存中”
        m_lutPickPrepReady = false; m_lutPickPrepId = 0; m_lutPickPrepTmp.clear(); m_lutPickPrepLut.clear(); m_lutPickPrepPath.clear();
        if (m_lutPickSaving) { failLutPickSaveState(U("LUT 处理未启动，请重试"), "prep submit rejected"); return; }
        GLOG("LUTPICK prep submit REJECTED id=" + QString::number(id));
        dirtyAll(); return;
    }
    GLOG(QString("LUTPICK prep submit src=%1 tmp=%2 lut=%3 id=%4 jpegQ=%5 workerPriority=%6").arg(m_lutPickPath).arg(prep).arg(m_lut.name()).arg(id).arg(m_jpegQ).arg(m_lutPickSaving ? "Normal" : "Idle"));
    dirtyAll();
}

void PCamWindow::finalizeLutPickPrepared()
{
    if (!m_lutPickSaving) return;
    if (!m_lutWorker || m_lutPickPrepId<=0 || !m_lutPickPrepReady ||
        m_lutPickPrepTmp.isEmpty() || m_lutPickInputStamp.isEmpty()) {
        failLutPickSaveState(U("保存失败，请重试"), "invalid prepared ticket");
        return;
    }
    if (m_lutPickSaveId==0) {
        if (!m_lutOn || !m_lut.isValid() || m_lutPickPrepPath!=m_lutPath) {
            failLutPickSaveState(U("保存状态失效，请重试"), "pick LUT changed");
            return;
        }
        m_lutWorker->setPriority(QThread::NormalPriority);
        if (!m_lutWorker->publishPick(m_lutPickPrepId,m_lutPickPath,m_lutPickPrepTmp,
                                     m_lutPickInputStamp,m_sdDrive,&uniqueLutPickPath,m_lutPickInputSample)) {
            failLutPickSaveState(U("保存失败，请重试"), "pick publish rejected");
            return;
        }
        m_lutPickSaveId=m_lutPickPrepId;
        return;
    }
    PcamFinalReceipt r;
    if (!m_lutWorker->takePublished(m_lutPickSaveId,r)) {
        if (!m_lutWorker->isFinished()) {
            if (m_lutPickSaveClock.elapsed()<90000 ||
                !m_lutWorker->cancelPublished(m_lutPickSaveId)) return;
        } else if (m_lutWorker->takePublished(m_lutPickSaveId,r)) {
            // Result won the race with thread completion.
        }
        if (!r.id) {
            failLutPickSaveState(U("保存超时，请重试"), "pick publish timeout before rename");
            return;
        }
    }
    if (!r.ok || r.id!=m_lutPickPrepId || r.source!=m_lutPickPath ||
        r.stamp!=m_lutPickInputStamp || r.output.isEmpty()) {
        failLutPickSaveState(U("保存失败，请重试"), "pick publish failed or changed input");
        return;
    }
    m_lutPickDst=r.output;
    m_lutPickPrepReady = false; m_lutPickPrepTmp.clear(); m_lutPickPrepLut.clear(); m_lutPickPrepPath.clear(); m_lutPickPrepId = 0;
    GLOG(QString("LUTPICK prep materialized fast atomic move src=%1 dst=%2 id=%3").arg(r.source).arg(r.output).arg(r.id));
    onLutPickSaveDone(r.source,r.output,true,r.id);
}

void PCamWindow::onLutPickPrepDone(const QString &src, const QString &dst, bool ok, int jobId)
{
    GLOG(QString("LUTPICK prep done id=%1 ok=%2 tmp=%3").arg(jobId).arg(ok ? 1 : 0).arg(dst));
    if (jobId<=0 || m_lutPickPrepReady || jobId != m_lutPickPrepId || src != m_lutPickPath || dst != m_lutPickPrepTmp) {
        GLOG(QString("LUTPICK prep STALE id=%1 cur=%2 (ignore; cancel/new prep owns temp path)").arg(jobId).arg(m_lutPickPrepId));
        // A later job can already own this logical path. Only the worker may retire a receipt.
        return;
    }
    if (!ok) {
        const QString failedLutPath = m_lutPickPrepPath;   // 2026-12-23 审查修复：清状态前记住失败的LUT路径，否则下方比较永远false、非保存态失败提示成死代码
        if (m_lutPickSaving) {
            failLutPickSaveState(U("LUT 处理失败，请重试"), "prep job failed while saving");   // U4/U5：停表/解锁/恢复原LUT
            return;
        }
        m_lutPickPrepReady = false; m_lutPickPrepId = 0; m_lutPickPrepLut.clear(); m_lutPickPrepPath.clear(); m_lutPickPrepTmp.clear();
        if (m_lutWorker) m_lutWorker->retirePick(jobId);
        if (m_lutOn && m_lut.isValid() && m_lutPath == failedLutPath) { m_lutPickNote = U("LUT 处理失败，请重试"); if (m_lutPickNoteT) m_lutPickNoteT->start(5000); }
        m_lutWorker->setPriority(QThread::IdlePriority);
        GLOG("LUTPICK prep FAILED -> latest LUT not applied; save can retry");
        dirtyAll(); return;
    }
    m_lutPickPrepReady = true;
    if (!m_lutPickSaving) {
        if (m_lutOn && m_lut.isValid() && m_lutPath == m_lutPickPrepPath) { m_lutPickNote = U("LUT 已应用，可保存效果"); if (m_lutPickNoteT) m_lutPickNoteT->start(5000); }
        m_lutWorker->setPriority(QThread::IdlePriority);
        GLOG("LUTPICK prep ready (background full-size result; confirm will be fast)");
        dirtyAll();
    } else {
        finalizeLutPickPrepared();   // 已点保存且在等：结果就绪后立即落盘/离开
    }
}

