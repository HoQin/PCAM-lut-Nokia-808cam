// Texture is a preview of the same zero-level source, not a new file job.
// A zero/adjusted double tap changes which image is visible, not the request.
void PCamWindow::cancelTexturePreview()
{
    m_textureT->stop();
    if (m_lutWorker) m_lutWorker->texture.cancel();
}

void PCamWindow::requestTexturePreview()
{
    if (!m_lutWorker || !m_nr || m_devGraded0.isNull()) { cancelTexturePreview(); return; }
    const quint32 seed=nrSeedFor(m_devPath,m_nr);
    if (m_lutWorker->texture.submit(m_devPath,m_devGraded0,m_nr,m_jpegQ,seed,m_grainEnabled)) {
        if (!m_textureT->isActive()) m_textureT->start();
        return;
    }
    // Launch failure or legacy source with no matching metadata only.
    m_textureT->stop();
    QImage preview=m_devGraded0;
    if (nrApplyNoAbort(preview,m_nr,previewDisplayWidth(m_devPath),m_jpegQ,seed,m_grainEnabled))
        m_devGraded=preview;
}

void PCamWindow::deliverTexturePreview()
{
    if (m_surf!=SDev || !m_fg || !m_nr || m_devGraded0.isNull()) {
        cancelTexturePreview(); return;
    }
    QImage adjusted;
    const PcamTexturePreview::State state=m_lutWorker->texture.poll(
        m_devPath,m_devGraded0,m_nr,m_jpegQ,m_grainEnabled,adjusted);
    if (state==PcamTexturePreview::Waiting) return;
    m_textureT->stop();
    if (state==PcamTexturePreview::Applied) {
        m_devGraded=adjusted;
        if (m_devShowLut && !m_devNrZeroActive && !m_devCancel) dirtyAll();
    } else if (state==PcamTexturePreview::Failed) {
        GLOG(QString("NR preview failed id=%1 level=%2").arg(m_devJobId).arg(m_nr));
    }
}

// r15：降噪滑块改动 / 松手 → 用当前 m_nr 重新冲洗当前照片（后台线程：load → 预览 → LUT → 降噪 → 保存）
void PCamWindow::nrReprocess()
{
    if (m_surf == SDev && m_devDiscardPending) { m_devDiscardPending = false; m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock(); if (m_devDiscardT) m_devDiscardT->stop(); GLOG("DEV discard pending cancelled by NR adjust"); }
    if (m_surf != SDev || m_devBusy || m_devConfirmWait || m_devPending || m_devPath.isEmpty() || m_devCancel) return;
    m_devZeroStamp.clear();
    m_devNrZeroActive = false;   // 新的NR参数/重处理开始：按新的实际m_nr执行
    m_lutWorker->setSkipNr0(false);   // 用户又开始调参/需要nr0
    if (!(m_lutOn && m_lut.isValid() && lutApplies())) return;
    if (m_nr == 0) { m_nrReprocessAfter = false; return; }   // r84：m_nr==0 绝不重冲洗（归零走 nrRestore0 的备份恢复）
    m_restore0AfterFinal = false;                   // r84：改滑非 0 → 不再等归零那份备份
    m_restore0Pending = false;                      // r38：改滑到非 0 → 作废掛起的歸零恢復
    // A double tap selects the cached zero without changing the actual level.
    // A stroke back to that level must not revoke the writer or its receipt.
    // Never coalesce a failed, queued-for-recovery or different-level final.
    if (m_devNrZeroAtPress && m_nrBeforeZeroSwipe==m_nr &&
        !m_devFinalT->isActive() && !m_nrReprocessAfter && !m_devGraded0.isNull() &&
        ((m_devFinalizing && m_devFinalNr==m_nr) ||
         (!m_devFinalizing && m_devOutNr==m_nr && !m_devOut.isEmpty() &&
          !m_devOutStamp.isEmpty() && m_devOut==m_devOutPath))) {
        if (!m_textureT->isActive() && (m_devGraded.isNull() ||
            m_devGraded.cacheKey()==m_devGraded0.cacheKey())) requestTexturePreview();
        dirtyAll();
        GLOG(QString("NR reuse id=%1 level=%2 pending=%3").arg(m_devJobId).arg(m_nr).arg(m_devFinalizing?1:0));
        return;
    }
    requestTexturePreview();
    if (!m_devBaseCached && (m_devFinalizing || m_devFinalT->isActive())) {
        // 2026-12-23：全尺寸LUT底图构建中——不中止它（否则又要重解原图+LUT）；视觉已用上面480即时预览更新，
        // 不锁UI、不排800预览；若首轮定稿timer还没开跑，则让它立刻用最新m_nr开跑（LUT底图只建一次，NR在其上）。
        m_devOut.clear(); m_devOutNr = -1;
        if (m_devFinalT->isActive() && !m_devFinalizing) { m_devFinalT->stop(); m_devFinalT->start(0); }
        dirtyAll();
        GLOG(QString("NR %1: full-size LUT base pending/in progress; instant 480 preview only; latest NR queued (no abort)").arg(m_nr));
        return;
    }
    if (m_devBaseCached) {
        // 2026-12-23（10:32日志修复）：全尺寸LUT底图已缓存，但正在跑的定稿若还是 nr==0 且要产 .nr0，千万不要abort！
        // 它正在保存的0档成片/预NR备份正是后续NR≠0定稿需要的nr0。中止后JPEG保存仍会跑完但gate丢弃→下一个NR任务又花整次Q100
        // 保存做pre-NR .nr0（日志：id11多花7.6秒pre-NR保存、确认被拖到24秒）。放它完成，lutDone的mismatch块会立刻用底图续跑最新NR。
        if (m_devFinalizing && !m_devFinalT->isActive() && m_devFinalNr == 0 && m_devFinalWantsNr0) {
            m_devOut.clear(); m_devOutNr = -1;
            GLOG(QString("NR %1: zero-level final in flight will produce nr0 -> let it finish, latest NR follows via lutDone mismatch (skip redundant pre-NR JPEG save)").arg(m_nr));
            dirtyAll();
            return;
        }
        // 2026-12-23：底图已缓存且没有上述0档备份在产出时——每次新NR立即中止旧NR任务（worker会删自己的temp；底图m_devBase保留），
        // 立即从底图复制一份做最新NR；不再提交800预览job（视觉已由上面缓存0档480即时预览更新），无重复解码/LUT。
        if (m_devFinalizing || m_devFinalT->isActive()) {
            m_lutWorker->abortJob();                   // 中止旧NR并撤销其提交闸门
            m_devJobId++;                               // 旧回调作废
            m_devFinalizing = false;
            m_devFinalT->stop();
        }
        m_devOut.clear(); m_devOutNr = -1;
        GLOG(QString("NR %1 -> abort old NR; start latest full-size NR immediately on cached LUT base (no preview job)").arg(m_nr));
        submitDevFinal();                               // 立即入队；worker复用全尺寸底图，只做NR+编码
        dirtyAll();
        if (!m_devFinalizing) GLOG("NR cached-base final not started immediately (deferred by guard/timer)");
        return;
    }
    // 保底旧路径（仅异常/初始状态走到）：完整预览→定稿
    if (m_devFinalizing || m_devFinalT->isActive()) {   // r28：打断还在跑的全尺寸定稿（按旧 nr）→ 走新的一轮
        m_lutWorker->abortJob();                       // r87：锁内：只在 worker 真在跑时置中止位 + 丢排队旧 job
        m_devJobId++;                                   // 旧 job 的迟到回调一并作废
        m_devFinalizing = false;
        m_devFinalT->stop();
    }
    m_devOut.clear(); m_devOutNr = -1;                  // 旧定稿作废
    m_devBusy = true; m_devStage = 0; m_devFade = false; m_devRefine = true;
    m_anim->start();
    dirtyAll();
    GLOG(QString("NR %1 -> re-develop %2").arg(m_nr).arg(m_devPath));
    applyLutTo(m_devPath);                             // 预览 job（800 宽小图）
}

// A zero result at the public name can win a race with the next
// adjustment. The gate revokes that writer before we accept its predecessor.
bool PCamWindow::takeInFlightZero()
{
    if (!m_devFinalizing || m_devFinalNr==0 ||
        !devCommit.takeZero(m_devJobId,m_devOutPath,m_devOutStamp)) return false;
    m_lutWorker->abortJob();
    ++m_devJobId;
    m_devFinalT->stop();
    if (m_devFinalWatchT) m_devFinalWatchT->stop();
    m_devOut=m_devOutPath; m_devFinalNr=m_devOutNr=0;
    m_devFinalizing=m_devBusy=m_restore0AfterFinal=false;
    m_devStage=3; m_anim->stop();
    return true;
}

bool PCamWindow::cachedZeroSelected() const
{
    return !m_devZeroStamp.isEmpty() && m_nr == 0 && !m_devFinalizing && m_devOut.isEmpty() &&
           !m_devOutPath.isEmpty() && m_nr0Path == m_devOutPath + ".nr0";
}

// 正常退出前，待写入及读图线程均已停止。保持原有自动定稿，退出不执行任何删原片选项。
void PCamWindow::finishCachedZeroOnExit()
{
    if (m_surf != SDev || m_discardRequested || m_devBusy || !m_devFileReady || !cachedZeroSelected()) return;
    if (m_devZeroStamp != QString::number(m_devJobId) + "|" + lutInputStamp(m_nr0Path)) return;
    if (devCommit.promoteZero(m_nr0Path,m_devOutPath,m_devOutStamp)==1) {
        m_devOut = m_devOutPath; m_devOutNr = 0;
        m_nr0Path.clear(); m_devZeroStamp.clear();
        GLOG("EXIT committed cached slider zero");
    } else GLOG("EXIT zero rename failed, keep source and last committed output");
}

// r17/r38：降噪滑块回到 0 —— 不重新运算：直接恢复 0 档备份的成片文件与预览（0 档结果在首次冲洗后已保存）
void PCamWindow::nrRestore0()
{
    if (m_surf == SDev && m_devDiscardPending) { m_devDiscardPending = false; m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock(); if (m_devDiscardT) m_devDiscardT->stop(); GLOG("DEV discard pending cancelled by NR back to 0"); }
    if (m_surf != SDev || m_nr != 0) return;                // 又滑走了 → 作废
    m_lutWorker->setSkipNr0(false);                        // 归零/后续可能继续调参：nr0仍需正常产出
    m_devZeroStamp.clear();
    m_devNrZeroActive = false;   // 滑块实际归零：当前档就是0
    m_nrReprocessAfter = false;                              // r84：归零 → 不能再让 lutDone 的 flag 触发重冲洗
    m_restore0AfterFinal = false;
    if (m_devOutPath.isEmpty()) {
        m_nr0Path.clear();
        if (!m_devGraded0.isNull()) m_devGraded = m_devGraded0;
        setMsg(U("保存失败：没有可用文件名")); dirtyAll(); return;
    }
    if (takeInFlightZero() ||
        (!m_devFinalizing && !m_devBusy && m_devOutNr == 0 && devOutputFileValid(m_devOut))) {
        // 第二轮：NR 被跳过时盘上已是有效 0 档成片（无 .nr0 备份）；滑回 0 直接采用，不再重冲洗
        m_devFinalNr = 0;
        if (!m_devGraded0.isNull()) m_devGraded = m_devGraded0;
        dirtyAll();
        GLOG("NR back to 0 -> reuse existing 0-level final (NR fallback)");
        return;
    }
    const QString backup = m_devOutPath + ".nr0";
    const QString stamp = lutInputStamp(backup);
    if (stamp.isEmpty()) {
        m_nr0Path.clear();
        if (m_devFinalizing && (m_devFinalNr == 0 || m_devFinalWantsNr0)) {
            // r84：在跑的定稿会交付 0 档结果（nr==0 成片，或 nr!=0 定稿在 NR 之前存的 .nr0）→ 等它，不要中止、不要重冲洗
            m_restore0AfterFinal = true;
            m_devBusy = true;
            if (!m_devGraded0.isNull()) m_devGraded = m_devGraded0;
            m_anim->start();   // r92：这个等待分支以前没 start 动画 → 「照片冲洗中…」转圈不转（而且 graded0 为空时完全不刷新）
            dirtyAll();
            GLOG("NR back to 0 -> waiting in-flight final to deliver nr0 backup");
            return;
        }
        // r86：真没备份 → 中止手上的活，按 0 档重新冲洗一遍（r84 起 nrReprocess() 在 m_nr==0 时直接 return，不能再用它）
        m_devOut.clear(); m_devOutNr = -1;
        if (!m_devGraded0.isNull()) m_devGraded = m_devGraded0;
        if (m_lutOn && m_lut.isValid() && lutApplies()) {
            m_lutWorker->abortJob();
            m_devJobId++;
            m_devFinalizing = false;
            m_devFinalT->stop();
            m_restore0Pending = false;
            m_devBusy = true; m_devStage = 0; m_devFade = false; m_devRefine = true;
            m_anim->start();
            dirtyAll();
            GLOG("NR back to 0 -> no nr0 backup, re-develop 0");
            applyLutTo(m_devPath);
        } else {
            m_devBusy = false; m_devFinalizing = false; m_devFinalT->stop();
            m_devStage = 3; dirtyAll();
        }
        return;
    }
    m_nr0Path = backup;
    if (m_devBusy || m_devFinalizing || m_devFinalT->isActive() || m_lutWorker->busy()) {
        // r91：r88 之后 worker 中止只会删自己的 tmp（不再删 dst），而且 abortJob 已撤销提交闸门（不能再把 tmp rename 回 dst）→
        //      不用再等 worker 收尾！中止后立刻走下面的 .nr0 原子恢复 → 双击归零瞬间完成，
        //      不再出现「点击 看原图/看成片」按钮置灰 1~2 秒、无法点击的问题（r82 的 80ms 轮询等待已去掉）。
        m_lutWorker->abortJob();
        m_devFinalizing = false;
        m_devFinalT->stop();
        if (!m_devGraded0.isNull()) m_devGraded = m_devGraded0;
        GLOG("NR back to 0 -> abort in-flight work, restoring now (no wait)");
    }
    m_restore0Pending = false;
    ++m_devJobId;  // also invalidate any delayed result when the former worker is already idle
    m_devZeroStamp = QString::number(m_devJobId) + "|" + stamp;
    // 808：归零时沿用双击预览的 .nr0 源，直到确认才同卷提交。
    // 盘上的 dst 可能仍是调整档，绝不把它登记为可提交的 0 档。
    if (m_devFinalWatchT) m_devFinalWatchT->stop();
    m_devOut.clear(); m_devOutNr = -1; m_devFinalNr = 0;
    if (!m_devGraded0.isNull()) m_devGraded = m_devGraded0;
    m_devStage = 3; m_devBusy = false; m_devFinalizing = false; m_devFade = false;
    m_anim->stop();
    // r100：不再在主线程无锁清 g_jobAbort（worker 可能还在跑；由 LutWorker::run 在锁内 idle 时清）。
    //       r93 后主线程的实时预览/nr 即时预览已不读该标志（applyInto(...,0) / nrApplyNoAbort），无需在此复位。
    GLOG("NR back to 0 -> cached preview, commit nr0 on confirm");
    dirtyAll();
}

void PCamWindow::lutStage(const QString &src, int st, int jobId)
{
    if (jobId != m_devJobId || src != m_devPath) return;      // r28：jobId 校验，陈旧回调丢弃
    if (st == 99) {                                            // worker 提前回调：pre-NR .nr0 已提交（不是真实stage，不改m_devStage）
        const QString bkn = devOutputPath() + ".nr0";
        if (QFile::exists(bkn)) m_nr0Path = bkn;
        GLOG("NR0 pre-NR backup ready (main)");
        // A finger returned to zero while the backup was being prepared. No need
        // to run the remaining NR and JPEG save for the obsolete adjustment.
        if (m_restore0AfterFinal && m_nr == 0 && m_devFinalizing && !m_devConfirmWait &&
            !m_devCancel && !m_discardRequested && m_surf == SDev && m_fg) {
            nrRestore0();
            return;
        }
        if (m_devNrZeroActive && m_devConfirmWait && !m_devCancel && m_devFinalizing && m_devFinalNr != 0) {
            if (takeInFlightZero()) {
                m_devConfirmWait=false;
                finishDevConfirmed();
                return;
            }
            // 当前生效0档且在等定稿：nr0已就绪，立即中止剩余NR/调整档保存，改名nr0→最终名并按已选保留项离开（不重跑参数）
            m_lutWorker->abortJob();
            m_devJobId++;
            m_devFinalizing = false; m_devFinalT->stop(); m_devOut.clear(); m_devOutNr = -1;
            if (m_devFinalWatchT) m_devFinalWatchT->stop();
            const QString dst99 = devOutputPath();
            const QString before = lutInputStamp(dst99);
            const int moved=m_nr0Path==dst99+".nr0" ? devCommit.promoteZero(m_nr0Path,dst99,m_devOutStamp) : 0;
            if (moved<0) {
                m_devConfirmWait=false; m_anim->stop(); m_devOutStamp.clear();
                m_devOutPath.clear(); m_nr0Path.clear(); m_devZeroStamp.clear();
                setMsg(U("成片已更改，请重试")); dirtyAll(); return;
            }
            if (moved==1) {
                m_devOut = dst99; m_devOutNr = 0; m_devFinalNr = 0; m_devConfirmWait = false; m_anim->stop();
                if (!QFile::exists(m_nr0Path)) m_nr0Path.clear();
                GLOG("DEV confirm zero -> early materialized 0 output from pre-NR nr0 (abort remaining NR)");
                finishDevConfirmed();
                return;
            }
            m_devConfirmWait = false; m_anim->stop();
            // We revoked the adjusted job. A late callback must not finish this confirmation.
            // Retry once via the normal worker, never overwrite a newly occupied name.
            if (m_fg && m_surf == SDev && !m_discardRequested && !m_devDiscardPending &&
                m_devFileReady && m_lut.isValid() && m_lutWorker && !dst99.isEmpty() &&
                !QFile::exists(dst99 + ".old") && before == lutInputStamp(dst99)) {
                GLOG("DEV confirm zero -> early rename failed; queue 0-level final");
                submitDevFinalNr(0);
                if (m_devFinalizing) { m_devConfirmWait = true; m_anim->start(); dirtyAll(); return; }
            }
            GLOG("DEV confirm zero -> early rename and requeue unavailable; keep source for retry");
            setMsg(U("保存失败，请重试")); dirtyAll();
            return;
        }
        return;
    }
    if (st == 98) {                                            // worker通知：全尺寸LUT底图已缓存（不是真实stage）
        m_devBaseCached = true;
        GLOG("DEV full-size LUT base ready -> cached for latest NR final (no decode/LUT redo)");
        return;
    }
    m_devStage = st;
    if (st == 2) {
        // 预览成片到达 → 立即解锁 UI；首轮全尺寸定稿立即后台启动
        const qint64 tnow = QDateTime::currentMSecsSinceEpoch();
        // 1.2秒仪式感：正片预览就绪后从真实原片负片→真实成片渐显（早先 snapshot 渐显若在跑，以真实预览重起完整时长）
        if (m_devRefine) m_devFade = false;
        else if (m_devFadeS == 0 && !m_devGraded.isNull()) {
            m_devFade = true; m_devFadeS = tnow; m_devFadeStart.start(); m_devFadeDur = kDevFadeMs; m_devFadeFrom = QImage();
            if (m_anim && !m_anim->isActive()) m_anim->start();
            GLOG("DEV PREVIEW ready -> start 1.2s fade from actual negative (fallback)");
        }
        int delay = m_devBaseCached ? 650 : 0;
        m_devBusy = false;
        m_anim->start();
        GLOG(QString("PREVIEW ready -> unlock, fade=%1 fadeS_in=%2ms").arg(m_devFade ? 1 : 0).arg(m_devFadeS - tnow));
        m_devFinalT->start(delay);
    }
    if (m_surf == SDev) update(vfRect());
}

// 后台线程回传的缩放预览图（主线程只绘制，不解码不套色，动画不再卡顿）
void PCamWindow::onDevPreviews(const QString &src, const QImage &base, const QImage &neg, const QImage &graded, int jobId)
{
    if (jobId != m_devJobId || !m_devBusy || src != m_devPath) return; // r28：jobId 校验，陈旧回传丢弃
    if (m_devStage == 0) {                      // r30：第一波（负片波）只更新 base/neg
        m_devBase = base; m_devNeg = neg;
        // 2026-12-26 808：此时只有负片、还没有正片（graded）。旧逻辑从这里起 3s 渐显，但真机 graded 晚 2.7–2.8s 才到，
        // PREVIEW ready 时只剩 0.2–0.4s → 看起来“负片渐显一闪就没了”。现在保持黑白模糊占位，等 graded 到达才起播完整 1.2s。
        if (!m_devRefine) GLOG("DEV actual preview base ready -> hold blurred placeholder for graded preview");
        if (m_surf == SDev) update(vfRect());
        return;
    }
    m_devBase = base; m_devNeg = neg; m_devGraded = graded;
    if (!graded.isNull()) m_devVFBase = QImage();
    if (m_devJobNr == 0) m_devGraded0 = graded;   // r78/r84：按 job 提交时的 nr 判 0 档（不能看当前 m_nr，拖动中已变）
    if (!m_devRefine && !graded.isNull()) {
        // 2026-12-26 808：成片预览抵达的此刻才起播，完整 1.2s 负片→正片（从真实原片负片 m_devNeg 到成片预览）；
        // 若早先有 camera snapshot 渐显正在跑，也以真实成片预览为准重起 1.2s，避免只剩尾部或硬切。
        m_devFade = true; m_devFadeS = QDateTime::currentMSecsSinceEpoch(); m_devFadeStart.start(); m_devFadeDur = kDevFadeMs; m_devFadeFrom = QImage();
        if (m_anim && !m_anim->isActive()) m_anim->start();
        GLOG(QString("DEV graded preview ready -> start 1.2s fade from actual negative (%1x%2)").arg(graded.width()).arg(graded.height()));
    }
    // The matching graded image and its stage are one UI delivery.
    lutStage(src, 2, jobId);
}

// 延迟恢复取景器：冲洗完成/离开冲洗界面后稍等再重启取景器，避开引擎捕获回调窗口，防止界面撕裂闪烁
void PCamWindow::resumeVf()
{
    if (!m_fg) return;   // v83：已切后台不恢复取景器
    if (m_surf == SDev || m_surf == SGallery || m_surf == SLut || m_surf == SSettings) return;   // 仍停留在需要暂停取景器的页面：不恢复
    camSend(m_cam, CamEngine::CmdSetVfPaused, false);
    m_scaledFrame = -1;                      // r77：恢复取景器 → 丢弃旧的缩放帧缓存，下一帧一定重新取景
    m_vfDisp = QImage();
    if (!m_optTrans) update(vfRect());   // 转场自己调度重绘，结束/中断必定整屏刷新
    m_relockT->start();                                  // 取景器恢复后静默锁焦：按快门时不再现对焦（单飞定时器合并重复调度）
}

// 静默自动锁焦：回到拍摄界面/取景器恢复后提前对好焦，按快门直接拍摄（消除快门时二次对焦与拉风箱感）
void PCamWindow::afRelock()
{
    if (!m_fg) return;   // v83：后台不发起静默对焦
    if ((m_surf != SMain && m_surf != SOpt) || m_count > 0) return;   // 普通选项页内换对焦档也要真的跑 AF
    if (m_camState != CamEngine::Ready) return;
    if (m_af != 0) return;                              // v4：只有 Idle 才允许自动预对焦。成功(2)/失败(3)/进行(1)都不自动重开，锁就保持住
    const qint64 zoomAge=QDateTime::currentMSecsSinceEpoch()-m_zoomSendMS;
    if (m_zoomSwApp || m_zoomT->isActive() || (m_zoomTransfer.pending() && zoomAge>=0 && zoomAge<500)) {
        m_relockT->start(); return;
    }
    if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }   // 静默自动对焦：触摸临时亮灯结束（夜景常开则保持）
    m_shootAfterAf = false;
    startAf(m_afPt.isNull() ? vfRect().center() : m_afPt);   // v4：回到/拍后/恢复后沿用用户已选点；从未选点才用中心
}

