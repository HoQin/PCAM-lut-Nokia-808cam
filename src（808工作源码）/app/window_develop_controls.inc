// r27：点「确定」→ 提交全尺寸定稿 job（load → LUT → NR → save）。lutDone 回来后再按 m_devChoice 删文件并 openSurface(SMain)。
// 预览阶段的操作（对比/选项/降噪滑块）全是 800 宽小图 — 快；只在确认后才付全尺寸那笔时间。
// r28：650ms 渐显跑完后，自动提交全尺寸定稿（后台）。有保护：预览还在弄/正在等确定/已有一个定稿在跑 → 不重复提交。
void PCamWindow::submitDevFinal()
{
    if (!m_fg) { m_devFinalBgPending = true; if (m_devFinalT->isActive()) m_devFinalT->stop(); GLOG("BG final deferred (submit ignored in background)"); return; }   // 后台不提交、不自续timer；由setForeground(true)补排一次
    if (m_surf != SDev || m_devBusy || m_devConfirmWait || m_devFinalizing) return;
    if (m_pressId == 31 || m_pressId == 32) { m_devFinalT->start(150); return; }   // r84：正在拖 NR 滑块 → 推迟定稿（别把拖动中间值固化成全尺寸成片）
    if (!m_lut.isValid() || m_devPath.isEmpty()) return;
    if (!m_devFileReady) { GLOG("submitDevFinal: file not ready yet -> deferred"); return; }   // r33：缓冲预览先跑时，原片还没写盘 → 等 onCaptured 再叫
    m_devFinalT->stop();
    submitDevFinalNr(m_nr);   // U16：所有定稿入口统一经 submitDevFinalNr（唯一提交/看门狗/状态更新点）
}

// r28：点「确定」/划返回 → 若全尺寸定稿已完 → 立即执行选项并离开；还在后台跑 → 等它完成（确认等待态）再删文件并离开。
// U2/U3/U6/U16/U26：带有效档位（m_devOutNr）校验；零档确认不依赖缺失的 .nr0；保存定时器不能把待提交状态吞掉。
void PCamWindow::confirmDev()
{
    if (m_surf == SDev && m_devDiscardPending) { GLOG("DEV confirm ignored while discard pending"); return; }   // 2026-12-25：正在删除/重试时不接受确认
    if (m_surf != SDev || m_devBusy || m_devConfirmWait || m_devCancel) return;
    if (!m_devFileReady) {
        if (m_fg && m_devPending && m_devPreviewStarted && m_devStage==2 &&
            m_early.request(DevCaptureIntent::Save,m_devPath,m_devJobId)) {
            m_devConfirmWait=true; m_devFinalT->stop(); m_anim->start(); dirtyAll();
            GLOG("DEV confirm accepted before original receipt");
        }
        return;
    }
    if (deferDevZoomConfirm()) return;
    if (m_discardRequested) return;
    if (m_discardRawDone) {
        // Confirm and Back must never retry a failed deletion.
        m_devChoice = 1;
        openSurface(SMain);
        setMsg(U("原片已删除，未继续删除"));
        return;
    }
    // After rejecting a replaced output, retry only on the original capture.
    // A new filename must never start a job against a replacement source.
    if (!devOutputFileValid(m_devPath) ||
        ((m_devOutPath.isEmpty() || (!m_devFinalizing && m_devOut.isEmpty())) &&
         (m_devRawStamp != m_devPath + "|" + lutInputStamp(m_devPath) ||
         m_devRawSample.isEmpty() || !PcamPhoto::Frame::unchanged(m_devPath,m_devRawSample)))) {
        GLOG("DEV confirm: source unavailable, no discard");
        if (m_devFinalizing) {
            setMsg(U("原片不可用，请等待成片写完"));
            dirtyAll();
            return;
        }
        m_devChoice = 0;
        openSurface(SMain);
        setMsg(U("原片校验失败，未删除成片"));
        return;
    }
    if (!m_lut.isValid() || m_devPath.isEmpty()) { openSurface(SMain); return; }
    if (m_devChoice == 2) {
        if (m_lastBytes <= 0 || QFileInfo(m_devPath).size() != m_lastBytes ||
            m_devPath.compare(m_devOutPath, Qt::CaseInsensitive) == 0) {
            setMsg(U("原片校验失败，未删除成片")); dirtyAll(); return;
        }
        // Keep the original. Revoke all pending commits, even when 0-level is selected.
        m_devFinalT->stop();
        // The idle check below fences the cleanup. Do not wait in the
        // button handler for a file-server transaction already in progress.
        m_lutWorker->abortJob(true);
        ++m_devJobId;
        m_devFinalizing = false; m_devFinalWantsNr0 = false;
        m_devConfirmAfterBg = false; m_devFinalBgPending = false;
        if (m_devFinalWatchT) m_devFinalWatchT->stop();
        if (m_lutWorker->busy()) {
            m_devConfirmWait = true; m_devFinalSubmitClock.start();
            m_anim->start(); dirtyAll();
            QTimer::singleShot(60, this, SLOT(onDevFinalWatch()));
            GLOG("DEV keep original -> wait for aborted worker to release temp files");
        } else finishDevConfirmed();
        return;
    }
    m_devFinalT->stop();   // U16：先保留“曾排定定稿”的语义再停表；零档分支由下面主动选择正确动作，不让 650ms 定时器丢确认
    // 只有明确归零、无在途定稿且缓存属于同一输出时才接管；其他档位仍走原定稿流程。
    const bool cachedZero = cachedZeroSelected();
    if (m_devNrZeroActive || cachedZero) {   // 当前有效档=0：不重跑参数；用已有nr0缓存/等这一次在途定稿产出nr0，再把0档成片落到最终名再按选项离开
        m_lutWorker->setSkipNr0(false);   // 0档目标可能仍需worker产出.nr0，绝不能skip
        const QString zDst = devOutputPath();
        if (zDst.isEmpty()) {
            submitDevFinalNr(0);
            if (m_devFinalizing) { m_devConfirmWait = true; m_anim->start(); dirtyAll(); }
            return;
        }
        if (takeInFlightZero() || (m_devOutNr == 0 && devOutputFileValid(m_devOut))) { GLOG("DEV confirm zero -> current output already 0-level; finish"); finishDevConfirmed(); return; }
        const QString backup = zDst + ".nr0";
        const bool available = cachedZero
            ? m_devZeroStamp == QString::number(m_devJobId) + "|" + lutInputStamp(backup)
            : devOutputFileValid(backup);
        const QString nr0 = available ? backup : QString();
        if (m_devFinalizing) {
            if (m_devFinalNr == 0) {
                // 在途就是0档成片本身：等它落地，不依赖 .nr0（U26）
                m_devConfirmWait = true; m_anim->start(); dirtyAll(); GLOG("DEV confirm zero -> wait in-flight 0-level final"); return;
            }
            if (!nr0.isEmpty()) {
                // pre-NR .nr0 已在盘上：不再等调整档剩余NR+保存，立即中止并直接用0档备份落最终名
                m_lutWorker->abortJob(); m_devJobId++; m_devFinalizing = false; m_devFinalT->stop(); m_devOut.clear(); m_devOutNr = -1;
                if (m_devFinalWatchT) m_devFinalWatchT->stop();
                GLOG("DEV confirm zero -> nr0 ready; abort remaining adjusted final");
            } else {
                m_devConfirmWait = true; m_anim->start(); dirtyAll(); GLOG("DEV confirm zero -> wait in-flight final for nr0"); return;
            }
        }
        if (m_devOutNr == 0 && devOutputFileValid(m_devOut)) { finishDevConfirmed(); return; }
        const QString before = nr0.isEmpty() ? QString() : lutInputStamp(zDst);
        const int moved=nr0.isEmpty() ? 0 : devCommit.promoteZero(nr0,zDst,m_devOutStamp);
        if (moved<0) {
            m_devOut.clear(); m_devOutNr=-1; m_devOutStamp.clear();
            m_devOutPath.clear(); m_nr0Path.clear(); m_devZeroStamp.clear();
            setMsg(U("成片已更改，请重试")); dirtyAll(); return;
        }
        if (moved==1) {
            m_devOut = zDst; m_devOutNr = 0; m_devFinalNr = 0;
            if (!QFile::exists(nr0) && m_nr0Path == nr0) m_nr0Path.clear();
            GLOG("DEV confirm zero -> materialized 0 output from cached nr0 (no reprocess; fast atomic move)");
            finishDevConfirmed();
            return;
        }
        // U26：没有可用 .nr0 且无在途任务时，直接提交一次 0 档定稿生成成片；绝不空等永不出现的 nr0。
        if (!m_fg || (!nr0.isEmpty() && (QFile::exists(zDst + ".old") || before != lutInputStamp(zDst)))) {
            GLOG("DEV confirm zero -> background or changed destination; keep source for retry");
            setMsg(U("保存失败，请重试")); dirtyAll(); return;
        }
        GLOG(QString("DEV confirm zero -> no usable nr0 (%1); submit direct 0-level final").arg(nr0.isEmpty() ? "missing" : "rename failed"));
        submitDevFinalNr(0);
        if (m_devFinalizing) { m_devConfirmWait = true; m_anim->start(); dirtyAll(); GLOG("DEV confirm zero -> start direct 0-level final; wait"); return; }
        setMsg(U("保存未启动，请重试")); dirtyAll();
        return;
    }
    if (m_devFinalizing) { m_lutWorker->setSkipNr0(true); m_devConfirmWait = true; m_anim->start(); dirtyAll(); GLOG("DEV confirm -> wait final (nr0 backup skipped: leaving)"); return; }
    const bool outUsable = devOutputFileValid(m_devOut) && m_devOut != m_devPath;
    if (outUsable && m_devOutNr == m_nr) { finishDevConfirmed(); return; }
    GLOG(QString("DEV confirm -> no matching final (outValid=%1 outNr=%2 needNr=%3); submit current NR").arg(outUsable ? 1 : 0).arg(m_devOutNr).arg(m_nr));
    m_devOut.clear(); m_devOutNr = -1;
    m_lutWorker->setSkipNr0(true);
    submitDevFinalNr(m_nr);
    if (m_devFinalizing) { m_devConfirmWait = true; m_anim->start(); dirtyAll(); }
    else { setMsg(U("保存未启动，请重试")); dirtyAll(); }
}

void PCamWindow::devTap(const QPoint &pt0)
{
    if (m_devDiscardPending) return;   // 2026-12-25：删除等待/重试期间所有 tap 忽略，直到成功删除或重试用尽才恢复交互
    // r23：回到用「抬起点」判定（pt0）；r20 改成 m_press 可能用到过期的按下点 → 第一下点空
    const QPoint pt = portrait() && (m_devCancel || pt0.y()>=480) ? UprightUi::devControl(pt0,m_devCancel) : pt0;
    GLOG(QString("DEV tap %1,%2 busy=%3 st=%4 nr=%5 choice=%6 showLut=%7").arg(pt.x()).arg(pt.y()).arg(m_devBusy ? 1 : 0).arg(m_devStage).arg(m_nr).arg(m_devChoice).arg(m_devShowLut ? 1 : 0));
    // The old Stop rectangle covers the picture after dismissal. Never let
    // its queued repeats form a texture double tap. Other targets stay live.
    if (!m_devCancel && m_dz.dismissed.isValid()) {
        const qint64 ms=m_dz.dismissed.elapsed();
        const QPoint dialogPt=portrait() ? UprightUi::devControl(pt0,true) : pt0;
        if (!m_drag && ms>=0 && ms<1200 && ms-m_dz.echoMs<=(m_dz.echoMs ? 350 : 650) &&
            UprightUi::discardKey(true).contains(dialogPt)) {
            m_dz.echoMs=int(ms);
            m_devLastTapT=0;
            return;
        }
        m_dz.dismissed=GosClock();
    }
    // r41：双击图片（左侧画面区）→ 质感调节归零（取代原来“点名称归零”的位置）
    if (!m_devCancel && devUiReady() && devTextureAtRest() && pt.x() < m_dz.view.width() && pt.y() >= 0 && pt.y() < m_dz.view.height()) {   // r67：读秒覆盖层时不触发双击归零
        const qint64 tnow = QDateTime::currentMSecsSinceEpoch();
        const qint64 dt = tnow - m_devLastTapT;
        // 2026-12-23：07:25日志显示大量二击间隔落在600–1000ms被600ms拒（位移都≤30px）→ 放宽900ms/72px；dt>=0防时钟回拨。
        // 图片区单击没有其它动作，放宽只提高二击容错；未命中写 dt/dist 供日志复核。
        const qint64 tapDoubleMs = 900; const int tapDoublePx = 72;
        const int tapDist = (pt - m_devLastTapPt).manhattanLength();
        if (m_devLastTapT > 0 && dt >= 0 && dt <= tapDoubleMs && tapDist <= tapDoublePx) {
            m_devLastTapT = 0;
            // 双击=实际生效档位切换（用户确认）：生效0档时确定保存0档；再双击恢复调整档并按调整参数保存，可循环。
            // 本操作只切换选择/显示源，不启动预览/定稿重处理（参数只执行一次）；m_nr始终保留调整档用于切回与这一次正常定稿。
            if (!m_devFade && m_nr != 0 && !m_devGraded.isNull() && !m_devGraded0.isNull()) {
                m_devShowLut = true;   // 若此前在看原片：双击对比必须先切回成片视图，否则只改档位/滑块但画面仍是原片，看不到对比
                m_devNrZeroActive = !m_devNrZeroActive;
                GLOG(QString("DEV double-tap -> active NR %1 (m_nr=%2 kept, view=final, cached previews only; no reprocess)").arg(m_devNrZeroActive ? "zero" : "adjusted").arg(m_nr));
                dirtyAll();
            } else if (m_nr == 0) GLOG("DEV double-tap ignored (NR=0, nothing to toggle)");
            else GLOG("DEV double-tap ignored (no cached previews or fade busy)");
            return;
        } else if (m_devLastTapT > 0 && !m_drag && dt >= 0)
            GLOG(QString("DEV double-tap rejected dt=%1ms dist=%2px (limits %3/%4)").arg(dt).arg(tapDist).arg(tapDoubleMs).arg(tapDoublePx));
        if (!m_drag) { m_devLastTapT = tnow; m_devLastTapPt = pt; }
        else m_devLastTapT = 0;                 // r102：拖动的 release（tapDist<=16）不算首击
    } else m_devLastTapT = 0;
    if (m_devCancel) {
        // 读秒确认：全部删除=立即删原片+成片并退出；中断=停止读秒回冲洗界面重选
        if (m_cancelSec>0 && UprightUi::discardKey(false).contains(pt)) {
            m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock();
            devDiscardAll();   // U23：「全部删除」= 立即彻底放弃当前照片（原片+成片+.nr0/.tmp 全删，马上退出）
        } else if (UprightUi::discardKey(true).contains(pt)) {
            m_early.clear();
            m_cancelT->stop();
            m_devCancel=false; m_devConfirmWait=false; m_cancelSec=0;
            m_devLastTapT=0; m_dz.dismissed.start(); m_dz.echoMs=0;
            repaint(); // same immediate feedback as X, after disarming deletion
            GLOG("DEV discard interrupted");
        }
        return;
    }
    if ((devCancelAllowed() || devButtonsReady()) && UprightUi::cancelHit(false).contains(pt)) {
        m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock();
        if (!m_devFileReady) { m_early.clear(); m_devConfirmWait=false; }
        clearDevZoom(); m_devCancel = true; m_cancelSec = 0;
        // Prioritize a single complete, opaque-backed frame over pending previews.
        // No nested event loop and no file operation on the input path.
        m_cancelT->stop();
        repaint();
        if (m_devCancel && !m_cancelSec) dirtyAll(); // occluded or deferred by Qt
        return;
    }
    if (!devButtonsReady() && m_restore0AfterFinal && QRect(489, 12, 140, 50).contains(pt)) {
        m_devShowLut = !m_devShowLut; if (m_dz.zoom > 1.01) devZoomChanged();   // r91：等 0 档定稿交备份窗口里，仍可切换「看原图/看成片」（只改显示，不动处理）
        dirtyAll();   // r92：整屏重绘（原局部 rect 盖不全画面边框线 x=480/y=33/356）
        return;
    }
    if (devButtonsReady()) {
        if (QRect(489, 12, 140, 50).contains(pt)) { if (devButtonsReady()) { m_devShowLut = !m_devShowLut; if (m_dz.zoom > 1.01) devZoomChanged(); dirtyAll(); } return; }   // r92：整屏重绘（局部 rect 漏边框线）
        for (int i = 0; i < 3; i++) {                                   // 三个保留选项：单选，仅高亮不执行
            if (QRect(489, 80 + i * 68, 140, 50).contains(pt)) {
                if (m_discardRawDone && i!=1) setMsg(U("原片已删除，未继续删除"));
                else m_devChoice = i;
                dirtyAll(); return;
            }
        }
        if (QRect(491, 284, 60, 60).contains(pt)) { confirmDev(); return; }   // r27：确定 → 跑全尺寸定稿；完成后再删/离开

    }
}
