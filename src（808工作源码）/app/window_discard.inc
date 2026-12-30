// 「全部不保留」读秒：5 秒内点 X 中断，倒计时结束删除原片+成片
// r98：彻底放弃当前照片 —— 原片 + 成片 + .nr0/.tmp 全删，立即退出冲洗页。
//      「全部不保留」读秒到点 与 读秒面板里的「全部删除」按钮 共用（U23：文案已与彻底删除行为一致）。
void PCamWindow::devDiscardAll()
{
    if (!m_devFileReady && !m_discardRequested) {
        if (m_devPending && m_fg && m_devCancel && m_early.request(DevCaptureIntent::Drop,m_devPath,m_devJobId)) {
            m_cancelT->stop(); m_cancelSec=-1; dirtyAll();
            GLOG("DEV discard waiting for original receipt; Stop still active");
        }
        return;
    }
    clearDevZoom();
    m_discardRequested = true;   // 第二轮：用户已明确“全部不保留”；清理未完成前不得被当作普通“原片不可用”放行
    if (m_devDiscardT) m_devDiscardT->stop();
    m_devDiscardPending = false;
    m_cancelT->stop();
    m_devCancel = false;
    m_devFinalT->stop();
    if (m_devFinalWatchT) m_devFinalWatchT->stop();
    // r88：不管在跑的是定稿还是预览，一律中止并作废旧 jobId（g_jobAbort + 撤销提交闸门）；
    //      之后 worker 既不能把 temp rename 回来，也不会再回调 lutDone。
    // The UI never waits for a file-server rename. No cleanup until the
    // writer retires; the existing deadline still cancels an overdue delete.
    m_lutWorker->abortJob(true);
    m_devJobId++;
    m_devFinalizing = false;
    m_devConfirmWait = false;
    m_anim->stop();
    // 审计修复(真机21:38)：取消保存/全部删除时 worker 可能仍在读原片（等当前读块与解码收尾），立即 remove 原片必失败；
    // 先在页内显示“正在删除…”并等 worker 结束，再自动重试，不再弹“原片删除失败”。
    if (devZoomReading() || (m_lutWorker && m_lutWorker->busyForDiscard())) {
        m_devBusy = false; m_devStage = 3;
        setMsg(U("正在删除…"));
        GLOG("DEV discard deferred: LUT worker still decoding source -> retry after idle");
        if (!m_devDiscardWaitClock.isValid()) m_devDiscardWaitClock.start();
        m_devDiscardPending = true;
        if (m_devDiscardT) m_devDiscardT->start(50);
        dirtyAll();
        return;
    }
    // U25：原片删除必须真正成功；失败则保留会话与状态，提示后允许重试。
    if (!m_discardRawDone && m_devOut != m_devPath && !m_devPath.isEmpty()) {
        // The worker may have released its last handle long after the tap.
        // Recheck identity on every attempt, including the retry timer.
        // If the original is missing or unreadable, the final may be the only
        // remaining photo. Never remove either name without a valid receipt.
        if (m_lastBytes<=0 ||
            m_lastBytes!=QFileInfo(m_devPath).size() || m_devRawStamp==m_devPath+"|" ||
            m_devRawStamp!=m_devPath+"|"+lutInputStamp(m_devPath) ||
            m_devRawSample.isEmpty() || !PcamPhoto::Frame::unchanged(m_devPath,m_devRawSample)) {
            m_devDiscardTries=0; m_devDiscardWaitClock=GosClock();
            m_discardRequested=false; m_devBusy=false; m_devStage=3;
            setMsg(U("原片校验失败，未删除成片")); dirtyAll();
            GLOG("DEV discard cancelled: source identity changed");
            return;
        }
        if (!removeFileChecked(m_devPath, "DEV discard original")) {
            // 2026-12-25：取消全尺寸保存后马上删原片，偶尔仍被刚结束的保存/解码线程短暂占用（日志 12-24 13:09、12-25 13:49/13:50）。
            // 不立即弹“删除失败”：保持“正在删除…”并在 200ms 后自动重试最多 3 次；成功后继续；失败才报。
            if (m_devDiscardTries < 3) {
                ++m_devDiscardTries;
                m_devBusy = false; m_devStage = 3;
                setMsg(U("正在删除…"));
                if (!m_devDiscardWaitClock.isValid()) m_devDiscardWaitClock.start();
                m_devDiscardPending = true;
                if (m_devDiscardT) m_devDiscardT->start(200);
                GLOG(QString("DEV discard original busy -> retry %1/3 in 200ms path=%2").arg(m_devDiscardTries).arg(m_devPath));
                dirtyAll();
                return;
            }
            m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock();
            m_devBusy = false; m_devStage = 3;
            // The controls are live again. A later Save must honor its choice.
            m_discardRequested = false;
            setMsg(U("原片删除失败，请重试"));
            GLOG(QString("DEV discard original delete FAILED -> stay dev path=%1").arg(m_devPath));
            dirtyAll();
            return;
        }
        m_discardRawDone = true;
        m_devDiscardTries = 0;   // 只在原片阶段完成时切换预算，保留总起点
    }
    // r88：成片按「派生名」删（m_devOut 可能因重冲洗已清空，但磁盘上还留着上一版 *_LUT.jpg），
    //      并一并清掉 .nr0 与所有 *.tmp<jobId>（含 worker 刚写完还没登记的）
    const bool cleaned = devCleanupFiles(m_devPath, true);
    if (!cleaned) {   // U25 审计修复：清理失败不离页（否则 wasDev 的 removeFinal=false 会把幸存的 .old 还原→已删文件复活）；留在本页可重试
        if (m_devDiscardTries < 3) {   // 2026-12-25：派生清理失败同样保留“正在删除…”短暂重试；原片已真删，不会复活
            ++m_devDiscardTries;
            m_devBusy = false; m_devStage = 3;
            setMsg(U("正在删除…"));
            if (!m_devDiscardWaitClock.isValid()) m_devDiscardWaitClock.start();
            m_devDiscardPending = true;
            if (m_devDiscardT) m_devDiscardT->start(200);
            GLOG(QString("DEV discard aux cleanup busy -> retry %1/3 in 200ms path=%2").arg(m_devDiscardTries).arg(m_devPath));
            dirtyAll();
            return;
        }
        m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock();
        m_devBusy = false; m_devStage = 3;
        m_discardRequested = false;
        if (m_discardRawDone) m_devChoice = 1;
        setMsg(m_discardRawDone ? U("原片已删除，清理失败") : U("清理文件失败，请重试"));
        GLOG(QString("DEV discard aux cleanup FAILED -> stay dev (no wasDev restore) path=%1").arg(m_devPath));
        dirtyAll();
        return;
    }
    // A failed deletion may leave the last committed output as the only
    // photo. Keep its path until navigation checks whether it still exists.
    m_devOut.clear(); m_devOutNr = -1;
    m_devOutPath.clear();
    m_devPending = false; m_devFileReady = false; m_devPreviewStarted = false;   // 原片已确实删除且派生清理成功后才作废当前拍摄会话
    m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock();
    m_discardRequested = false;
    openSurface(SMain);
}

void PCamWindow::retryDevDiscard()
{
    if (m_surf != SDev || m_devPath.isEmpty() || !m_devDiscardPending) { if (m_devDiscardT) m_devDiscardT->stop(); m_devDiscardPending = false; m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock(); return; }
    const qint64 waited = m_devDiscardWaitClock.elapsed();
    const bool workerDead = (m_lutWorker && m_lutWorker->isFinished());
    if (!m_devDiscardWaitClock.isValid() || waited >= 12000 || workerDead) {
        // 2026-12-25：等待 worker/删除重试的独立总超时（12s，或 worker 线程已死）→ 必须解锁并提示重试，不能永久停在“正在删除…”。
        if (m_devDiscardT) m_devDiscardT->stop();
        m_devDiscardPending = false; m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock();
        m_devBusy = false; m_devStage = 3;
        // A new discard action is required after returning control to the user.
        m_discardRequested = false;
        if (m_discardRawDone) m_devChoice = 1;
        setMsg(m_discardRawDone ? U("原片已删除，清理失败") : U("删除失败，请稍后重试"));
        GLOG(QString("DEV discard wait TIMEOUT after %1ms workerDead=%2 workerBusy=%3 -> unlock (no late delete; user may retry) path=%4").arg(waited).arg(workerDead ? 1 : 0).arg(m_lutWorker && m_lutWorker->busy() ? 1 : 0).arg(m_devPath));
        if (m_surf == SDev) dirtyAll();
        return;
    }
    if (devZoomReading() || (m_lutWorker && m_lutWorker->busyForDiscard())) return;   // 还在解码原片，继续等
    if (m_devDiscardT) m_devDiscardT->stop();
    m_devDiscardPending = false;
    GLOG(QString("DEV discard retry -> worker idle, continue delete wait=%1ms").arg(waited));
    devDiscardAll();
}

void PCamWindow::onCancelTick()
{
    if (m_surf != SDev || !m_devCancel) { m_cancelT->stop(); m_devCancel = false; return; }   // r67：已离开冲洗页 → 停表，绝不删片
    if (!m_fg || m_cancelSec<=0) { m_cancelT->stop(); return; }
    // A valid Stop press must win even if the last tick arrives before release.
    if (m_cancelSec==1 && m_dz.mode==DevZoomGesture::Legacy &&
        m_dz.button.key==8 && m_dz.button.valid) {
        m_cancelT->stop();
        m_devCancel=false; m_devConfirmWait=false; m_cancelSec=0;
        m_devLastTapT=0; m_dz.dismissed.start(); m_dz.echoMs=0;
        m_dz.button.valid=false; m_dz.mode=DevZoomGesture::Shield;
        dirtyAll();
        GLOG("DEV discard interrupted at last tick");
        return;
    }
    if (--m_cancelSec <= 0) { devDiscardAll(); return; }
    if (m_surf == SDev) dirtyAll();
}

