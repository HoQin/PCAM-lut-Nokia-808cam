void PCamWindow::onDevFinalWatch()
{
    if (m_early.active()) return; // only the matching original receipt may consume this action
    if (m_dh.confirm) return;   // 等待读句柄期间由高清定时器接管，勿消费上轮延迟的仅原片回调
    if (!m_devFinalizing && m_devConfirmWait && m_devChoice == 2) {
        // An aborted worker may still own temporary files. Never delete under it.
        const qint64 waited = m_devFinalSubmitClock.elapsed();
        const bool valid = m_surf == SDev && m_fg && m_devFileReady && !m_devCancel &&
                           !m_devDiscardPending && !m_discardRequested && !m_devBusy;
        const bool expired = waited < 0 || waited >= 12000;
        if (valid && !expired && m_lutWorker->busy()) {
            QTimer::singleShot(60, this, SLOT(onDevFinalWatch()));
            return;
        }
        m_devConfirmWait = false;
        m_anim->stop();
        if (valid && !expired) finishDevConfirmed();
        else if (valid) { setMsg(U("清理成片超时，请重试")); dirtyAll(); }
        return;
    }
    if (!m_devFinalizing) { if (m_devFinalWatchT) m_devFinalWatchT->stop(); return; }
    const qint64 el = m_devFinalSubmitClock.elapsed();
    const bool workerDead = (m_lutWorker && m_lutWorker->isFinished());
    if (!workerDead && el < 90000) return;
    GLOG(QString("DEV FINAL WATCHDOG elapsed=%1ms workerDead=%2 id=%3 confirmWait=%4").arg(el).arg(workerDead ? 1 : 0).arg(m_devJobId).arg(m_devConfirmWait ? 1 : 0));
    if (m_lutWorker) m_lutWorker->abortJob();   // 审计修复：worker 死亡也清队列/撤 gate；submit 拒绝已死亡线程的重复重试
    ++m_devJobId;
    m_devFinalizing = false; m_devConfirmWait = false; m_devFinalWantsNr0 = false;
    m_devConfirmAfterBg = false; m_devFinalBgPending = false; m_restore0Pending = false;
    m_restore0AfterFinal = false; m_nrReprocessAfter = false;   // 超时后旧“等 nr0 再恢复/重冲洗”意图失效，防重试确认被旧恢复分支截走
    if (m_lutWorker) m_lutWorker->setSkipNr0(false);
    m_devFinalSubmitClock = GosClock();
    if (m_devFinalT) m_devFinalT->stop();
    if (m_devFinalWatchT) m_devFinalWatchT->stop();
    m_devOut.clear(); m_devOutNr = -1;
    m_anim->stop(); m_devBusy = false; if (m_devStage < 3) m_devStage = 3;
    setMsg(workerDead ? U("保存线程异常，请重启应用") : U("保存超时，请重试"));
    if (m_surf == SDev) dirtyAll();
}

// A queued wake and the watchdog can reach the same job in either order.
void PCamWindow::pollDevFinal()
{
    const int id=m_devJobId;
    if (m_devFinalizing) onDevFinalReady(id);
    if (m_devFinalizing && m_devJobId==id) onDevFinalWatch();
    else if (!m_devFinalizing && m_devFinalWatchT) m_devFinalWatchT->stop();
}

void PCamWindow::onDevFinalReady(int id)
{
    if (!m_devFinalizing || id!=m_devJobId || !m_lutWorker) return;
    PcamFinalReceipt r;
    if (!m_lutWorker->takeFinal(id,r)) return;
    if (r.source!=m_devPath || r.output!=devOutputPath()) {
        GLOG(QString("FINAL rejected mismatched paths id=%1").arg(id));
        lutDone(m_devPath,QString(),false,id,false);
        return;
    }
    GLOG(QString("FINAL receive id=%1 nr=%2 zoom=%3").arg(id).arg(m_devFinalNr).arg(m_dz.zoom>1.01?1:0));
    lutDone(r.source,r.output,r.ok,id,r.skipped);
    GLOG(QString("FINAL handled id=%1 current=%2").arg(id).arg(m_devJobId));
}

void PCamWindow::lutDone(const QString &src, const QString &dst, bool ok, int jobId, bool nrSkipped)
{
    if (jobId != m_devJobId || src != m_devPath) { GLOG(QString("lutDone STALE id=%1 cur=%2").arg(jobId).arg(m_devJobId)); return; }   // r28：jobId 校验，陈旧任务回调丢弃
    if (!ok && m_surf==SDev && m_devPending && !m_devFileReady && m_devPreviewStarted && m_devBusy) {
        // Only the in-memory preview failed. Allow one normal disk preview
        // when the original arrives, without making the empty view interactive.
        m_devPreviewStarted=false; m_devStage=0;
        GLOG("DEV buffer preview failed; use disk preview after receipt");
        return;
    }
    GLOG(QString("lutDone enter id=%1 ok=%2").arg(jobId).arg(ok ? 1 : 0));   // r103：看主线程有没有收到
    if (m_devFinalWatchT) m_devFinalWatchT->stop();
    if (m_devFade) { m_devFade = false; if (m_surf == SDev) update(vfRect()); }   // r99：渐显途中定稿回来 → 先结束渐显（否则 m_anim 被停、画面定格在半混合帧）
    m_anim->stop();                                     // 冲洗完成，停动画
    m_resumeT->start();                                 // 延迟恢复取景器（防撕裂）
    if (!ok || nrSkipped) {
        const bool confirmZero = nrSkipped && m_devConfirmWait && m_fg && !m_devCancel &&
            (m_devNrZeroActive || m_nr==0) && m_devFinalNr!=0;
        GLOG(U("LUT 冲洗失败 ") + dst);
        m_devConfirmAfterBg=false; m_devFinalWantsNr0=false;
        m_lutWorker->setSkipNr0(false);
        m_devBusy = false;
        m_devOutNr = -1;
        m_devFinalizing = false; m_devConfirmWait = false; m_devStage = 2;
        // r86：失败也要清挂起标志，否则带到下一次成功 lutDone（多一轮 nrReprocess；甚至提前 return 跳过 confirm 分支→永久"保存高清成片…"）
        const bool wasRestore0 = m_restore0AfterFinal;
        m_nrReprocessAfter = false; m_restore0AfterFinal = false; m_restore0Pending = false;
        m_anim->stop();
        if (confirmZero) { confirmDev(); return; }
        setMsg(nrSkipped ? U("质感处理失败，请重试或选0档") : U("LUT 套用失败"));
        dirtyAll();
        if (wasRestore0 && m_nr == 0) nrRestore0();
        return;
    }
    m_devOut = dst;
    // Only the publishing transaction can establish ownership. The
    // queued notification may arrive after a replacement at the same path.
    m_devOutStamp=devCommit.outputReceipt(dst);
    m_devOutNr = m_devFinalNr; m_devBusy = false; m_devFinalizing = false; m_devStage = 3;
    if (m_surf == SDev && m_dz.zoom > 1.01 && !m_devConfirmWait && !m_devCancel) devZoomChanged();  // 全尺寸成片就绪
    // r38：0 档（无降噪）成片 → 备份一份（dst + ".nr0"），滑块回 0 直接恢复文件+预览，不再重算
    // r76：看「这份定稿提交时的 nr」(m_devFinalNr) 而不是当前 m_nr —— 用户先滑了滑块，0 档定稿完成后照样存备份
    if (m_devFinalNr == 0 && m_surf == SDev && !m_devConfirmWait && !m_devOut.isEmpty()) {
        const QString bk = dst + ".nr0";
        // Worker 可能在确认后跳过备份（此时应用又切到了后台）。
        // dst 已经是可用零档。下一次非零档由 submitDevFinalNr / wantNr0 负责补备份。
        if (devOutputFileValid(bk)) m_nr0Path = bk;
        else {
            m_nr0Path.clear();
            GLOG("NR0 no backup -> reuse valid final; never copy on GUI");
        }
        if (m_nr0Path == bk) { if (m_devGraded0.isNull()) m_devGraded0 = m_devGraded; GLOG(QString("NR0 backup -> %1").arg(bk)); }   // r81：别用当前(可能已是即时预览 NR 效果)的 m_devGraded 覆盖真正的 0 档预览
    }
    if (m_devFinalNr != 0) {                           // r84：nr!=0 的定稿，worker 可能已存 NR 之前的 .nr0（wantNr0）
        const QString bkn = dst + ".nr0";
        if (m_nr0Path != bkn && devOutputFileValid(bkn)) m_nr0Path = bkn;
    }
    if (m_surf == SDev && m_devBaseCached && !(m_devNrZeroActive && m_devConfirmWait) && m_nr != 0 && m_nr != m_devFinalNr) {
        // 全尺寸LUT底图完成后，构建期间用户的NR改动才落地：本次结果是旧NR；自动在缓存底图上续跑最新NR定稿。
        // 生效0档但未在等待确认时也续跑最新NR成片，保证随后切回调整档/确认调整档拿到最新成片；0档确认等待中则直接用.nr0离开。
        GLOG(QString("DEV full result nr=%1 outdated; queue latest nr=%2 on cached LUT base").arg(m_devFinalNr).arg(m_nr));
        // 这份已完成定稿可能已顺带产出.nr0（如0档成片或pre-NR备份）；先登记，后续最新NR定稿即可跳过重复nr0编码。
        // Above, an interactive zero job already checked this backup.
        // A second exists() used to resurrect an empty or invalid file.
        if (m_devFinalNr == 0 && m_devConfirmWait && devOutputFileValid(dst + ".nr0")) {
            m_nr0Path = dst + ".nr0";
            if (m_devGraded0.isNull()) m_devGraded0 = m_devGraded;
        }
        m_devOut.clear(); m_devOutNr = -1;
        const bool keepWait = m_devConfirmWait;
        m_devConfirmWait = false;
        m_devFinalT->stop();
        submitDevFinal();
        if (m_devFinalizing) {
            if (keepWait) m_lutWorker->setSkipNr0(true);   // 用户在等确认离开：本次最终件已启动，nr0辅助可不做
            m_devConfirmWait = keepWait;
            if (keepWait) m_anim->start();
            dirtyAll();
            return;
        }
        // 2026-12-23 审查修复（P1）：重排没启动时绝不能把m_devConfirmWait恢复为true。
        // 若!m_fg，submitDevFinal已置m_devFinalBgPending；保留confirmWait会让回前台canSubmit(false)把pending清掉，
        // 且100ms重试被confirmWait自己拦住 → 永远“保存高清成片…”。FG1后重排最新final，需用户重新点确认。
        m_devConfirmWait = false;
        m_devConfirmAfterBg = (!m_fg && keepWait);   // 2026-12-23：仅后台失败的无job重排记住确认意图；FG1 pending真正启动后自动恢复等待
        if (keepWait) GLOG("DEV outdated-final requeue did not start; confirm wait dropped -> will restore after deferred job starts (unless user input)");
        if (m_fg) {
            GLOG("DEV queue latest NR final could not start (busy); retry shortly");
            m_devFinalT->start(100);
        } else {
            GLOG("DEV outdated-final requeue deferred in background; rely on m_devFinalBgPending after FG1");
        }
        dirtyAll();
        return;
    }
    if (m_devNrZeroActive && m_devConfirmWait && !m_devCancel) {       // U2：读秒取消中不得把调整档成片覆盖成0档；等读秒中断/结束后再按状态处理
        bool zeroReady = false;
        bool canRetryZero = false;
        if (m_devFinalNr == 0 && devOutputFileValid(dst)) {
            m_devOut = dst; m_devOutNr = 0; zeroReady = true;   // U26：直接生成的0档成片即最终件，不依赖已缺失的 .nr0
            GLOG("DEV confirm zero -> final itself is 0-level output (no nr0 dependency)");
        } else if (m_devFinalNr != 0 && !dst.isEmpty()) {
            const QString nr0 = dst + ".nr0";
            const QString before = lutInputStamp(dst);
            const int moved=devCommit.promoteZero(nr0,dst,m_devOutStamp);
            if (moved<0) {
                m_devConfirmWait=false; m_devOut.clear(); m_devOutNr=-1; m_devOutStamp.clear();
                m_devOutPath.clear(); m_nr0Path.clear(); m_devZeroStamp.clear();
                setMsg(U("成片已更改，请重试")); dirtyAll(); return;
            }
            const bool zeroMoved = moved==1;
            canRetryZero = !zeroMoved && !QFile::exists(dst + ".old") && before == lutInputStamp(dst);
            if (zeroMoved) {
                m_devOut = dst; m_devOutNr = 0; m_devFinalNr = 0; zeroReady = true;
                if (!QFile::exists(nr0) && m_nr0Path == nr0) m_nr0Path.clear();   // 改名后旧nr0路径不再登记
                GLOG("DEV confirm zero -> materialized 0 output from cached nr0 after final (no reprocess; fast atomic move if leaving)");
            }
        }
        if (!zeroReady) {
            const bool wasZeroFinal = (m_devFinalNr == 0);
            m_devConfirmWait = false; m_anim->stop();
            // 审计修复：在途调整档 final 若未产出 .nr0（pre-NR skip/备份失败），自动补交一次直接 0 档 final，不让用户再点一次确认；
            // 若上一份本身已是 0 档仍失败，则只清等待并停留，避免无限重试。
            if (!wasZeroFinal && canRetryZero && m_fg && !m_discardRequested && !m_devDiscardPending &&
                m_devNrZeroActive && !m_devCancel && m_devFileReady && m_lut.isValid() && m_lutWorker && m_surf == SDev) {
                GLOG("DEV confirm zero -> nr0 missing after adjusted final; submit direct 0-level final");
                submitDevFinalNr(0);
                if (m_devFinalizing) { m_devConfirmWait = true; m_anim->start(); dirtyAll(); return; }
            }
            GLOG("DEV confirm zero -> missing output or rename failed; keep source for retry");
            if (m_surf == SDev) { setMsg(U("保存失败，请重试")); dirtyAll(); }
            return;
        }
    }
    if (m_restore0AfterFinal) {                        // r84：刚等的定稿已交出 0 档备份 → 继续归零恢复（不重冲洗）
        m_restore0AfterFinal = false;
        if (m_nr == 0) { nrRestore0(); return; }
    }
    if (m_devConfirmWait) {                             // r28：用户已点确定（定稿还在后台跑）→ 现在按选项删除并离开
        if (m_devCancel) {                              // 读秒取消进行中：不执行确认选项、不删不离开，恢复成可交互的结果页等读秒结果
            m_devConfirmWait = false;
            GLOG("LUT FINAL done(confirm) deferred: cancel countdown active");
            if (m_surf == SDev) dirtyAll();
            return;
        }
        GLOG("lutDone confirm branch enter");   // r103
        m_devConfirmWait = false;
        // U2/U6/U25：统一走 finishDevConfirmed，校验成片并按选择项删除；删除失败留在冲洗页提示并可重试。
        finishDevConfirmed();
        return;
    }
    if (m_nrReprocessAfter) {                           // r76：刚才在等 0 档定稿的 .nr0 备份 → 现在补做非 0 档重冲洗
        m_nrReprocessAfter = false;
        if (m_nr != 0) { nrReprocess(); return; }       // r84：已经归零了 → 绝不能再重冲洗
    }
    if (m_surf == SDev) dirtyAll();
    GLOG(QString("LUT applied -> %1").arg(dst));
}

