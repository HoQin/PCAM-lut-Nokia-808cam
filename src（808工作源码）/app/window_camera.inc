// ================================================================ engines
bool PCamWindow::camLive() const
{
    return m_camState == CamEngine::Ready || m_camState == CamEngine::Capturing;
}

// 储存卡剩余空间（字节）；-1 = 未插卡 / 不可用（camFreeBytes 走 RFs 会话，实测 808 的 microSD 为 F:）
qint64 PCamWindow::sdFreeBytes() const
{
    return camFreeBytes(m_sdDrive.isEmpty() ? QChar('F') : m_sdDrive.at(0));
}

// r31：两个卷都读不到（Volume() 失败）→ 大容量存储模式把 E:/F: 交给了电脑（存储被其他设备占用）→ 直接禁拍
bool PCamWindow::storageBlocked() const
{
    return sdFreeBytes() < 0 && camFreeBytes('E') < 0;
}

// r18：软件默认尺寸 = 16:9 的 8MP 档（枚举里取宽幅、面积最接近 8MP 的；没有就返回无效）
QSize PCamWindow::defaultRes() const
{
    const QList<QSize> s = m_sizesSnap;
    QSize best; qint64 bd = -1;
    for (int i = 0; i < s.size(); i++) {
        const qint64 a = (qint64)s[i].width() * s[i].height();
        if (a < 5000000 || a > 12000000) continue;
        if ((double)s[i].width() / qMax(1, s[i].height()) <= 1.6) continue;   // 16:9 宽幅
        const qint64 d = qAbs(a - Q_INT64_C(8000000));
        if (bd < 0 || d < bd) { bd = d; best = s[i]; }
    }
    return best;
}

QSize PCamWindow::resFor() const
{
    QList<QSize> s = m_sizesSnap;
    if (s.isEmpty()) {
        if (m_resChoice.isValid()) return m_resChoice;
        // 2026-12-25：首次安装 ini 无 ressize 时，不再以 0x0 让引擎挑最大 38MP 再 RESIZE 重开（白多 2-3 秒）。
        // 这里直接给出各机型 defaultRes() 对应的默认档；拿到枚举后 resFor 结果相同，不会触发重开。
#ifdef PCAM_TARGET_N8
        if (m_resAuto && m_mode != MNight) return QSize(4000, 2248);
#else
        if (m_resAuto && m_mode != MNight) return QSize(3840, 2160);
#endif
        return QSize(0, 0);
    }
    // 用户显式选择的 PureView 尺寸优先（自动档 m_resAuto 不能把上次实际值当成显式选择）
    if (!m_resAuto && m_resChoice.isValid() && s.contains(m_resChoice)) return m_resChoice;
    const bool nightSmall = (m_mode == MNight && (m_resAuto || !m_resChoice.isValid()));   // 夜景自动档：5MP PureView 超采样；显式选尺寸仍以用户为准
    const QSize dr = defaultRes();
    if (dr.isValid() && !nightSmall) return dr;                            // r18：未选/自动 → 软件默认 16:9 8MP（不再默认 5MP）；夜景自动例外走5MP
    const bool lutSmall = m_lutOn && m_lut.isValid();          // LUT 套色：用 5MP 档保证冲洗 ≤5 秒
    const bool wide = (m_aspect == 1);
    // 第一遍：目标比例 + [5MP, 12MP]；枚举缺失目标档时放宽比例再来一遍（808 枚举偶尔不完整，导致随机落到 4MP）
    QSize best; qint64 ba = 0;
    for (int pass = 0; pass < 2 && !best.isValid(); pass++) {
        for (int i = 0; i < s.size(); i++) {
            const double r = (double)s[i].width() / qMax(1, s[i].height());
            const bool isWide = r > 1.6;
            if (pass == 0 && isWide != wide) continue;
            qint64 a = (qint64)s[i].width() * s[i].height();
            if (a > 12000000) continue;                         // 全分辨率（38/34MP）已从软件中移除
            if (a < 5000000) continue;                          // 5MP 以下一律删除（用户要求，杜绝随机 4MP）
            if ((lutSmall || nightSmall) && a > 5200000) continue;   // LUT/夜景自动档：5 Mp 档
            if (a > ba) { ba = a; best = s[i]; }
        }
    }
    if (!best.isValid()) {                                      // 兜底：枚举异常时取 ≤12MP 的最大档，绝不落到 38MP
        ba = 0;
        for (int i = 0; i < s.size(); i++) {
            qint64 a = (qint64)s[i].width() * s[i].height();
            if (a > 12000000) continue;
            if (a > ba) { ba = a; best = s[i]; }
        }
    }
    return best.isValid() ? best : QSize(0, 0);
}

void PCamWindow::closeEngines()
{
    captureKeys(false);
    // Even Closed can have an Open queued before its first state notification.
    if (m_fgCloseT) m_fgCloseT->stop();
    bool posted = false;
    camSend(m_cam, CamEngine::CmdClose, 0, 0, 0, 0, QString(), &posted);
    if (m_cam && !posted) {
        // Capturing here means the terminal just ran. Never wait for it twice.
        // In foreground, -18 already schedules Open (with teardown); don't let
        // an old Ready or Capturing snapshot short-circuit that recovery.
        if (m_fg || m_camState == CamEngine::Capturing) m_camState = CamEngine::Failed;
        if (!m_fg) {
            if (m_fgCloseT && m_fgCloseRetries < 3) {
                ++m_fgCloseRetries;
                m_fgCloseT->start(200);
            }
            return;  // Preserve any in-flight Open until Close can be queued.
        }
    } else m_camState = CamEngine::Closed;
    m_openPending = false; m_reopenAfterSizeChange = false;   // v63：已发close，取消待开标记
    m_captureCmdPending = false;
    m_af = 0; m_afRetry = 0; m_afShotPending = false; m_shootAfterAf = false; m_afRetargetPending = false;   // 2026-12-24：关引擎清AF状态
    m_afRearmPending = false;
    if (m_afRetargetT) m_afRetargetT->stop();
    m_devPending = false;
    m_closeAfterCapturePending = false;
}

void PCamWindow::openEngine()
{
    if (!m_fg) return;
    if (m_startup) { m_startupOpen=true; return; }
    if (!m_cam && !startCameraOwner()) {
        m_openPending=false;
        setMsg(U("相机未就绪，已取消拍摄"));
        return;
    }
    if (m_camState == CamEngine::Opening || m_openPending) { GLOG("OPENENGINE: opening already requested -> ignore duplicate"); return; }   // v62：异步open，状态尚未回来时也不能重复发open
    if (m_camState == CamEngine::Capturing || m_captureCmdPending) { GLOG("OPENENGINE: capture in flight -> ignore (must not teardown/cancel capture by reopen)"); return; }
    // 强制位图取景器（硬件直通在真机导致启动崩溃，已禁用）：4:3 源帧 640×480，16:9 满屏
    QSize want = resFor();
    const QSize vfReq = (m_aspect == 1) ? QSize(640, 360) : QSize(640, 480);
    const bool resizing = m_camState == CamEngine::Ready;
    if (resizing) {
        if (want == m_capSizeSnap || !want.isValid()) { applyPhotoSettings(); return; }
        // r112：尺寸切换——先 teardown(close) 再 applyPhotoSettings：d->cam==0 时 setter 只存值；
        //       原顺序把 9 条 SET 打给马上销毁的旧相机（实测 74-155ms 白花）；onPowered()→applyAll() 会对新相机重发
        camSend(m_cam, CamEngine::CmdClose);
    }
    applyPhotoSettings();
    m_openPending = true;
    m_reopenAfterSizeChange = resizing;
    bool posted = false;
    try {
        camSend(m_cam, CamEngine::CmdOpen, want.width(), want.height(),
                vfReq.width(), vfReq.height(), QString(), &posted);
    } catch (...) { posted = false; }
    if (!posted) {
        // A rejected post cannot produce Opening. Release both GUI guards,
        // including the -18 reopen fence, so the next real request can run.
        m_openPending = false;
        m_reopenAfterSizeChange = false;
        m_recovery.failed(false);
        m_camState = CamEngine::Failed;
        GLOG("OPENENGINE: dispatch failed, pending state cleared");
        setMsg(U("相机未就绪，已取消拍摄"));
    }
    dirtyAll();
}

// v82：配合 QTimer::singleShot(10, SLOT(openEngineDeferred()))：排定期间保持 m_openPending 锁，防止这一小段窗口内起拍/起AF。
void PCamWindow::openEngineDeferred()
{
    m_openPending = false;
    openEngine();
}

void PCamWindow::applyPhotoSettings()
{
    camSend(m_cam, CamEngine::CmdSetFlash, m_flash);
    camSend(m_cam, CamEngine::CmdSetIso, m_iso);
    camSend(m_cam, CamEngine::CmdSetEv, m_ev);
    camSend(m_cam, CamEngine::CmdSetWb, m_wb);
    camSend(m_cam, CamEngine::CmdSetScene, m_mode == MNight ? (int)CCamera::EExposureNight : m_scene);
    camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
    camSend(m_cam, CamEngine::CmdSetJpegQuality, m_jpegQ);                                 // 画质设置下发相机直出 JPEG
    // 画面调节：由相机 ISP 在拍摄时烘焙进原片（原片与成片都生效）；成片=原片再套 LUT，无双重调节
    { const bool swA = lutSoftwareAdjust(); camSend(m_cam, CamEngine::CmdSetImageAdjust, swA ? 0 : m_bright * 2, swA ? 0 : m_contrast * 2, swA ? 0 : m_sat * 2); }   // LUT开=软件LUT后调一次(硬件0)；LUT关=硬件±100调一次
    camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired());                        // 夜景+开启辅助对焦→AF 灯常开；其余仅触摸对焦瞬间亮灯
    const int zoom = m_maxZoomSnap * m_zoomStep / 100;
    camSend(m_cam, CamEngine::CmdSetZoom, zoom, 0, m_zoomTransfer.preset(zoom));   // 变焦滑条对所有模式生效
}

// 辅助对焦灯目标状态：夜景模式 + 用户开启辅助对焦 → 常开（每次对焦都亮灯，暗处合焦率大幅提升）；
// 其余时刻仅触摸对焦瞬间亮灯
int PCamWindow::afLightDesired() const
{
    if (m_mode == MNight && m_afLight) return 1;
    if (m_afLightTmp) return 1;
    return 0;
}

void PCamWindow::onFocusInfo(int mode, int dist) { m_focusModeSnap = mode; m_focusDistSnap = dist; }   // v54
void PCamWindow::onReadyInfo(const QString &sizes, const QString &isoRates, const QString &evSteps, int maxZoom, int flash, int wb, int scene, int focusRanges, int focusModes, int afLightSup, const QString &capSize, int vfDirect)
{
    m_sizesSnap.clear(); const QStringList sl = sizes.split(';', QString::SkipEmptyParts);
    for (int i = 0; i < sl.size(); i++) { const QStringList xy = sl[i].split('x'); if (xy.size() == 2) m_sizesSnap << QSize(xy[0].toInt(), xy[1].toInt()); }
    m_isoRatesSnap.clear(); const QStringList il = isoRates.split(',', QString::SkipEmptyParts); for (int i = 0; i < il.size(); i++) m_isoRatesSnap << il[i].toInt();
    m_evStepsSnap.clear(); const QStringList el = evSteps.split(',', QString::SkipEmptyParts); for (int i = 0; i < el.size(); i++) m_evStepsSnap << el[i].toInt();
    m_maxZoomSnap = maxZoom; m_flashModesSnap = flash; m_wbModesSnap = wb; m_sceneModesSnap = scene; m_focusRangesSnap = focusRanges;
    m_focusModesSnap = focusModes; m_afLightSupSnap = afLightSup; m_vfDirectSnap = vfDirect != 0;
    const QStringList xy = capSize.split('x'); if (xy.size() == 2) m_capSizeSnap = QSize(xy[0].toInt(), xy[1].toInt());
}
void PCamWindow::onErrorText(const QString &err) { m_lastErrorSnap = err; }

void PCamWindow::onCamState(int st)
{
    if (st == CamEngine::Ready && m_recovery.awaitingOpen()) {
        GLOG("CAPTURE retry: ignore Ready before Opening");
        return;
    }
    if (st != CamEngine::Ready) { m_retryT->stop(); m_afTapMs=m_afDrainUntil=0; }
    // A capture completed in background. Its terminal callback owns the close.
    // Ready may also arrive after closeEngines() has already posted CmdClose.
    if (st==CamEngine::Ready && !m_fg && (m_closeAfterCapturePending || m_camState==CamEngine::Closed)) {
        GLOG("BG capture: skip retiring Ready replay");
        return;
    }
    if (st == CamEngine::Opening) m_recovery.opening();
    // Preserve the retake only for a recoverable failure.
    const bool willAutoReopen = st == CamEngine::Failed && !m_postLossRecovery &&
        (m_lastErrorSnap == QString::fromLatin1("camera taken by another app") ||
         (!m_triedBaseline && m_baselineLeversOn));
    if (st == CamEngine::Failed) m_recovery.failed(willAutoReopen);
    m_camState = st;   // v50：任何状态变化先写入UI快照
    m_captureCmdPending = false;   // v74：任何状态信号都说明上一条CmdCapture已被相机线程处理/状态已变化
    // v83：Opening已到说明请求已生效，m_camState==Opening 本身就能防重复；不能在这里把旧Opening重新置pending，
    // 否则后台closeEngines清掉pending后，迟到Opening会复活pending，随后Closed分支误以为前台open在途而卡死不开相机。
    if (st == CamEngine::Opening) { m_openPending = false; m_reopenAfterSizeChange = false; }
    else if (st == CamEngine::Closed) {
        // v78：若前台已有打开请求在途（如后台CmdClose后回前台已排队CmdOpen），旧Closed不能清pending也不能再补open；
        // 只有确实没有在途打开请求时才走50ms兜底重开（也兼顾超时内部重建）。
        if (!(m_fg && m_openPending)) {
            if (!m_reopenAfterSizeChange) m_openPending = false;
            if (m_fg && !m_reopenAfterSizeChange) QTimer::singleShot(50, this, SLOT(openEngine()));
        }
    }
    else if (st == CamEngine::Ready || st == CamEngine::Failed) { m_openPending = false; m_reopenAfterSizeChange = false; m_zoomTransfer.reset(); if (m_zoomT) m_zoomT->stop(); }
    if (st == CamEngine::Opening) { m_slide.liveCost=0; m_scaledFrame = -1; m_vfDisp = QImage(); m_frameSnap = QImage(); m_framesSnap = 0; m_lutLiveKey.clear(); m_lutPrevBuf = QImage(); m_zoomTransfer.reset(); if (m_zoomT) m_zoomT->stop(); }   // r115 + v71/v74：新一代相机，旧取景帧/缩放缓存/变焦在飞状态全部作废
    if (st != CamEngine::Ready) { m_vfHist.clear(); m_histBins.clear(); }   // 2026-12-25：非 Ready 不保留过期的 EV 直方图
    if (st == CamEngine::Ready) {
        if (m_fg) captureKeys(true);   // v90：后台Ready也保留参数/ND/尺寸校正；只有键捕获要等回前台
        m_postLossRecovery = false;   // 相机已恢复 Ready → 本次 onLost 自愈窗口结束
        if (!m_readyLogged && startClock) { m_readyLogged = true; GLOG(QString("STARTUP camera ready (viewfinder %1) at %2 ms").arg(m_vfDirectSnap ? "DIRECT" : "bitmap").arg(startClock->elapsed())); }
        // 一次重放包含变焦，勿在 Ready 重复写相机。
        applyPhotoSettings();   // 审计修复：Opening/Capturing 中 setMode 被 openEngine 拒绝时，Ready 统一重放场景/参数，避免新夜景模式/设置静默丢失
        { static const int ndv[3] = { 0x01, 0x02, 0x20 }; camSend(m_cam, CamEngine::CmdNdSet, ndv[m_nd]); }   // ND 滤镜重放（引擎重启后硬件回默认，需恢复）
        if (!m_resChoice.isValid() || m_resAuto) { const QSize dr0 = resFor(); if (dr0.isValid() && (!m_resChoice.isValid() || dr0 != m_resChoice)) { m_resChoice = dr0; m_aspect = (dr0.width() > dr0.height() * 1.6) ? 1 : 0; saveSettings(); } }   // r18/r33：自动内存最后实际值；夜景自动可正确落5MP，下次首开直接用
        // 尺寸自校正：首开时尺寸未知引擎会选最大档（38MP），此时按策略重选（LUT 开→5MP，否则自动≤12MP），避免「图片过大未套 LUT」
        {
            const QSize cs = m_capSizeSnap;
            const QSize want = resFor();
            if (cs.isValid() && want.isValid() && want != cs) {
                if (!m_resizeGaveUp) {          // 放弃后不再计数/刷日志；等尺寸匹配或用户手动选尺寸时复位再校
                    if (++m_resizeTries > 3) {   // 引擎持续返回异常尺寸：放弃校正，防止 open/close 死循环（放弃只记一次）
                        m_resizeGaveUp = true;
                        GLOG(QString("RESIZE: giving up after %1 tries (engine keeps %2x%3); suppress repeated resize attempts/log until rearmed").arg(m_resizeTries - 1).arg(cs.width()).arg(cs.height()));
                    } else {
                        GLOG(QString("RESIZE: engine picked %1x%2, re-opening with %3x%4").arg(cs.width()).arg(cs.height()).arg(want.width()).arg(want.height()));
                        // r20：同样不再先 closeEngines()（openEngine → m_cam->open 自带 teardown）
                        m_openPending = true; QTimer::singleShot(10, this, SLOT(openEngineDeferred()));   // v82：排定期间锁住起拍/AF
                        return;
                    }
                }
            } else { m_resizeTries = 0; m_resizeGaveUp = false; }
        }
        const bool vfPausedPage = (m_surf == SLut || m_surf == SSettings || m_surf == SDev || m_surf == SGallery);
        if (vfPausedPage) camSend(m_cam, CamEngine::CmdSetVfPaused, true);   // 静态页/冲洗页重新暂停取景器
        else if (m_fg) camSend(m_cam, CamEngine::CmdSetVfPaused, false);   // 新相机Ready时若处于实时取景页，必须清掉可能遗留的暂停意图，否则一直显示“正在启动传感器…”（直到切页再回才恢复）
        QTimer::singleShot(800, this, SLOT(afRelock()));    // 引擎就绪后静默锁焦（自动模式提前对好焦）
        if (m_recovery.waiting()) {   // 2026-12-25：-18自动重开后，等afRelock起焦，Ready+1100ms自动重拍一次
            if (m_fg && m_surf == SMain) {
                GLOG("CAPTURE retry armed -> auto shoot 1100ms after camera Ready");
                m_retryT->start(1100);
            }
            else { m_recovery.finish(); GLOG("CAPTURE retry canceled at Ready (not foreground/main)"); }
        }
    } else if (st == CamEngine::Failed && m_lastErrorSnap == QString::fromLatin1("camera taken by another app") && !m_postLossRecovery) {
        // 被其他 App 临时抢占相机：与基线 lever 无关，不消耗唯一降级机会；保留一次无降级重开恢复
        m_postLossRecovery = true;
        GLOG("CAMERA LOST: camera taken by another app -> retry open once without disabling baseline levers");
        QTimer::singleShot(600, this, SLOT(openEngine()));
    } else if (st == CamEngine::Failed && m_postLossRecovery) {
        // onLost 恢复重开也失败（或再次被抢）：本轮结束自愈，保持 lever 不降级，显示实际错误
        m_postLossRecovery = false;
        m_openSizeAfterReady = false;
        GLOG("CAMERA LOST recovery failed: " + m_lastErrorSnap + " (baseline levers preserved)");
        setMsg(U("错误: ") + m_lastErrorSnap);
        if (m_direct) GLOG("direct viewfinder was refused earlier in this run");
    } else if (st == CamEngine::Failed && !m_triedBaseline && m_baselineLeversOn) {
        m_triedBaseline = true;
        GLOG("FALLBACK: open failed with levers (" + m_lastErrorSnap + ") - retrying without orientation override / usage orientation / hint");
        m_baselineLeversOn = false; camSend(m_cam, CamEngine::CmdDisableBaselineLevers);
        QTimer::singleShot(600, this, SLOT(openEngine()));
    } else if (st == CamEngine::Failed) {
        m_openSizeAfterReady = false;
        setMsg(U("错误: ") + m_lastErrorSnap);
        if (m_direct) GLOG("direct viewfinder was refused earlier in this run");
    }
    if (st != CamEngine::Capturing && st != CamEngine::Ready) {
        // Never inherit a timed shutter after sensor loss. Keep a terminal
        // error visible when the camera will not recover automatically.
        if (m_count>0 || m_shootAfterAf || m_afShotPending) {
            m_countT->stop(); m_count=0;
            if (m_fg && m_surf==SMain && (st!=CamEngine::Failed || willAutoReopen))
                setMsg(U("相机未就绪，已取消拍摄"));
        }
        // Retire focus tokens from the old engine, including delayed 100 ms
        // shots and the 300 ms retarget timer. Keep a waiting -18 retry armed.
        m_af = 0; m_afRetry = 0;
        m_afFallback = m_afFallbackOk = m_afLightTmp = false;
        m_shootAfterAf = m_afShotPending = false;
        m_afRetargetPending = m_afRearmPending = false;
        if (m_afRetargetT) m_afRetargetT->stop();
        m_recovery.dispatched(false);
    }
    dirtyAll();
    // v90fix：重开期间点过顶部尺寸条 → 等完整Ready（含尺寸自校正成功，自校正分支会提前return保留标志）后自动打开尺寸页
    if (st == CamEngine::Ready && m_openSizeAfterReady) {
        m_openSizeAfterReady = false;
        if (m_fg && m_surf == SMain && !m_devPending) { GLOG("OPTOPEN(6) deferred -> open on Ready"); openOpt(6); }
    }
}

void PCamWindow::onFrame(const QImage &frame)
{
    m_frameSnap = frame;   // v55：帧随信号带回，UI不再跨线程读相机对象
    ++m_framesSnap;        // v58
    if (m_cam) m_cam->frameConsumed();   // v64/v79：只触碰QAtomicInt的ack；加空指针保护
    if (m_optTrans) return;   // 2026-12-25：192ms 转场期间不触发取景刷新；用预渲染快照补间
    if (!m_firstPaintLogged) return;
    // Keep receiving/acknowledging frames. A cached transition already has its own paint tick.
    if (m_surf==SMain && m_ui.travel && m_slide.hold && !m_slide.image.isNull() && m_slide.pending) return;
    // 触摸、惯性和吸附期间也接收最新帧。update 允许 Qt 合并同轮重绘，转场仍由上面的快照接管。
    if (m_surf == SOpt) { update(vfRect()); return; }
    if (m_surf != SMain) return;
    update(vfRect());                       // bitmap viewfinder only: the viewfinder area, never the whole screen
}

// 高光柔和压缩（仅取景显示）：≤192 原样；192..255 线性压缩到 192..246。
// 808 的取景器白点常常直接硬裁剪成 255 的"死白块"（原生相机也一样，属硬件 VF 管线特性）；
// 这里对显示缓冲做轻微肩部压缩，让白色区域保留层次过渡 —— 只影响取景显示，成片不受影响。
static inline int hlSoft(int v)
{
    if (v <= 192) return v;
    if (v >= 255) return 246;
    return 192 + (v - 192) * 54 / 63;
}

// 在绘制时用最新帧预缩放（双线性整数定点）：比"每帧后台缩放"少一帧延迟、未绘制的帧不浪费 CPU
void PCamWindow::prescaleVf()
{
    const int fc = m_framesSnap;   // v58
    if (fc == m_scaledFrame && !m_vfDisp.isNull()) return;   // 同帧重复绘制不重复缩放
    m_scaledFrame = fc;
    const QImage &src = m_frameSnap;
    if (src.isNull()) { m_vfDisp = QImage(); return; }
    int w = 640, h = w * src.height() / qMax(1, src.width());
    if (h > 360) { h = 360; w = h * src.width() / qMax(1, src.height()); }
    w &= ~1; h &= ~1;
    // 2026-12-25 回退：恢复08:02的预缩放/高光肩处理（1:1快路径改变观感，先回退保画质）。
    if (m_vfDisp.size() != QSize(w, h)) m_vfDisp = QImage(w, h, QImage::Format_RGB32);
    if (m_vfDisp.isNull()) {
        static bool warned = false;
        if (!warned) { warned = true; GLOG("VF prescale allocation failed -> use source"); }
        return;
    }
    const int sw = src.width(), sh = src.height(), sw1 = sw - 1, sh1 = sh - 1;
    // 采样因子预计算（尺寸稳定，一次计算）
    static int gXp[640], gXf[640], gXq[640], gYp[360], gYf[360], gYq[360];
    static int gXnf[640], gYnf[360];
    static unsigned char gMap5[32], gMap6[64], gMap8[256];
    static bool gMapReady = false;
    static QSize gKey;
    static int gSw = -1, gSh = -1;
    if (!gMapReady) { gMapReady = true; for (int v = 0; v < 32; v++) gMap5[v] = (unsigned char)hlSoft((v * 255 + 15) / 31); for (int v = 0; v < 64; v++) gMap6[v] = (unsigned char)hlSoft((v * 255 + 31) / 63); for (int v = 0; v < 256; v++) gMap8[v] = (unsigned char)hlSoft(v); }
    // r25：缓存键必须带「源帧尺寸」！4000x2248 的取景帧是 636x358，缩放到 640x360 时与 640x360 源的 dest 尺寸相同，
    // 旧代码只比 dest(w,h) → 采样表残留 640x360 源的表 → sx 最大 639 > 635、sy 359 > 357 → 越界读 → 偶发闪退。
    if (gKey != QSize(w, h) || gSw != sw || gSh != sh) {
        gKey = QSize(w, h); gSw = sw; gSh = sh;
        for (int x = 0; x < w; x++) { const int f = x * sw * 256 / w; gXp[x] = f >> 8; gXf[x] = f & 255; gXnf[x] = 256 - gXf[x]; gXq[x] = qMin(gXp[x] + 1, sw1); }
        for (int y = 0; y < h; y++) { const int f = y * sh * 256 / h; gYp[y] = f >> 8; gYf[y] = f & 255; gYnf[y] = 256 - gYf[y]; gYq[y] = qMin(gYp[y] + 1, sh1); }
    }
    const QImage::Format f = src.format();
    const bool rgb16 = (f == QImage::Format_RGB16);
    // 1:1 的原双线性权重恒为 (256,0)。仍按原位深查高光肩表，不直接复制相机帧。
    if (sw == w && sh == h) {
        for (int y = 0; y < h; ++y) {
            QRgb *dst = (QRgb *)m_vfDisp.scanLine(y);
            if (rgb16) {
                const ushort *s = (const ushort *)src.constScanLine(y);
                for (int x = 0; x < w; ++x) {
                    const ushort v = s[x];
                    dst[x] = qRgb(gMap5[v >> 11], gMap6[(v >> 5) & 63], gMap5[v & 31]);
                }
            } else {
                const QRgb *s = (const QRgb *)src.constScanLine(y);
                for (int x = 0; x < w; ++x) {
                    const QRgb v = s[x];
                    dst[x] = qRgb(gMap8[qRed(v)], gMap8[qGreen(v)], gMap8[qBlue(v)]);
                }
            }
        }
        return;
    }
    // 808 常用的 4:3 取景每 4 列取 3 点，小数部分依次为 0、85、170。
    // 行权重沿用通用表；横纵插值最后才截断，保留 565 的原始位深和原高光肩。
    if (sw == 640 && sh == 480 && w == 480 && h == 360) {
        struct Bilinear {
            static inline int mix(int a, int b, int c, int d, int fx, int fy) {
                const int top = (a << 8) + (b - a) * fx;
                const int bottom = (c << 8) + (d - c) * fx;
                return ((top << 8) + (bottom - top) * fy) >> 16;
            }
            static inline QRgb read(const ushort *u, const ushort *v, int fx, int fy) {
                const ushort a = u[0], b = u[1], c = v[0], d = v[1];
                const int r = mix(a >> 11, b >> 11, c >> 11, d >> 11, fx, fy);
                const int g = mix((a >> 5) & 63, (b >> 5) & 63, (c >> 5) & 63, (d >> 5) & 63, fx, fy);
                const int bl = mix(a & 31, b & 31, c & 31, d & 31, fx, fy);
                return qRgb(gMap5[r], gMap6[g], gMap5[bl]);
            }
            static inline QRgb read(const QRgb *u, const QRgb *v, int fx, int fy) {
                const QRgb a = u[0], b = u[1], c = v[0], d = v[1];
                const int r = mix(qRed(a), qRed(b), qRed(c), qRed(d), fx, fy);
                const int g = mix(qGreen(a), qGreen(b), qGreen(c), qGreen(d), fx, fy);
                const int bl = mix(qBlue(a), qBlue(b), qBlue(c), qBlue(d), fx, fy);
                return qRgb(gMap8[r], gMap8[g], gMap8[bl]);
            }
        };
        for (int y = 0; y < h; ++y) {
            QRgb *dst = (QRgb *)m_vfDisp.scanLine(y);
            const int fy = gYf[y];
            if (rgb16) {
                const ushort *u = (const ushort *)src.constScanLine(gYp[y]);
                const ushort *v = (const ushort *)src.constScanLine(gYq[y]);
                for (int x = 0; x < w; x += 3, u += 4, v += 4) {
                    dst[x] = Bilinear::read(u, v, 0, fy);
                    dst[x+1] = Bilinear::read(u+1, v+1, 85, fy);
                    dst[x+2] = Bilinear::read(u+2, v+2, 170, fy);
                }
            } else {
                const QRgb *u = (const QRgb *)src.constScanLine(gYp[y]);
                if (fy == 0) {   // 每三行有一行纵向权重为零，编译期消去下行读取与纵向插值。
                    for (int x = 0; x < w; x += 3, u += 4) {
                        dst[x] = Bilinear::read(u, u, 0, 0);
                        dst[x+1] = Bilinear::read(u+1, u+1, 85, 0);
                        dst[x+2] = Bilinear::read(u+2, u+2, 170, 0);
                    }
                    continue;
                }
                const QRgb *v = (const QRgb *)src.constScanLine(gYq[y]);
                for (int x = 0; x < w; x += 3, u += 4, v += 4) {
                    dst[x] = Bilinear::read(u, v, 0, fy);
                    dst[x+1] = Bilinear::read(u+1, v+1, 85, fy);
                    dst[x+2] = Bilinear::read(u+2, v+2, 170, fy);
                }
            }
        }
        return;
    }
    for (int y = 0; y < h; y++) {
        const int sy = gYp[y], fy = gYf[y], sy2 = gYq[y], nfy = gYnf[y];
        QRgb *dln = (QRgb *)m_vfDisp.scanLine(y);
        if (rgb16) {
            const ushort *r1 = (const ushort *)src.scanLine(sy);
            const ushort *r2 = (const ushort *)src.scanLine(sy2);
            for (int x = 0; x < w; x++) {
                const int sx = gXp[x], fx = gXf[x], sx2 = gXq[x], nfx = gXnf[x];
                const ushort a = r1[sx], b = r1[sx2], c = r2[sx], dd = r2[sx2];
                const int ar = (a >> 11) & 31, br = (b >> 11) & 31, cr = (c >> 11) & 31, dr = (dd >> 11) & 31;
                const int ag = (a >> 5) & 63, bg = (b >> 5) & 63, cg = (c >> 5) & 63, dg = (dd >> 5) & 63;
                const int ab = a & 31, bb = b & 31, cb = c & 31, db = dd & 31;
                const int rr16 = ((ar * nfx + br * fx) * nfy + (cr * nfx + dr * fx) * fy) >> 16;
                const int gg16 = ((ag * nfx + bg * fx) * nfy + (cg * nfx + dg * fx) * fy) >> 16;
                const int bb16 = ((ab * nfx + bb * fx) * nfy + (cb * nfx + db * fx) * fy) >> 16;
                dln[x] = qRgb(gMap5[rr16], gMap6[gg16], gMap5[bb16]);   // 预表：5/6位→8位+高光肩，去掉每像素3次除法和hlSoft
            }
        } else {
            const QRgb *r1 = (const QRgb *)src.scanLine(sy);
            const QRgb *r2 = (const QRgb *)src.scanLine(sy2);
            for (int x = 0; x < w; x++) {
                const int sx = gXp[x], fx = gXf[x], sx2 = gXq[x], nfx = gXnf[x];
                const QRgb a = r1[sx], b = r1[sx2], c = r2[sx], dd = r2[sx2];
                const int r = ((qRed(a) * nfx + qRed(b) * fx) * nfy + (qRed(c) * nfx + qRed(dd) * fx) * fy) >> 16;
                const int g = ((qGreen(a) * nfx + qGreen(b) * fx) * nfy + (qGreen(c) * nfx + qGreen(dd) * fx) * fy) >> 16;
                const int bl = ((qBlue(a) * nfx + qBlue(b) * fx) * nfy + (qBlue(c) * nfx + qBlue(dd) * fx) * fy) >> 16;
                dln[x] = qRgb(gMap8[r], gMap8[g], gMap8[bl]);
            }
        }
    }
}

void PCamWindow::captureKeys(bool on)
{
#ifndef Q_OS_SYMBIAN
    m_keys = on;
#else
    CCoeEnv *env = CCoeEnv::Static();
    if (!env) return;
    RWindowGroup &g = env->RootWin();
    if (on && !m_keys) {
        m_keyH[0] = g.CaptureKeyUpAndDowns(EStdKeyDevice7, 0, 0, 1);
        m_keyH[1] = g.CaptureKeyUpAndDowns(EStdKeyApplication1E, 0, 0, 1);
        m_keyH[2] = g.CaptureKey(EKeyDevice7, 0, 0, 1);
        m_keyH[3] = g.CaptureKey(EKeyApplication1E, 0, 0, 1);
#ifndef PCAM_TARGET_N8
        // 808 下方三键最左是绿色呼叫/拨号键：Belle 实体键表里它报 EStdKeyYes(0xc4)/EKeyYes（与 E6 等一致），
        // 不是 EStdKeyDial(0xa1)。两者都注册（0xa1 兼容旧固件），优先级从 1 提到 1000 防系统拨号键抢先。
        // N8 下方只有1个系统菜单键(0xb4)且无AF，不做此映射。
        m_keyH[4] = g.CaptureKeyUpAndDowns(EStdKeyYes, 0, 0, 1000);
        m_keyH[5] = g.CaptureKey(EKeyYes, 0, 0, 1000);
        m_keyH[6] = g.CaptureKeyUpAndDowns(EStdKeyDial, 0, 0, 1000);
        m_keyH[7] = g.CaptureKey(EKeyDial, 0, 0, 1000);
        GLOG(QString("KEYCAP dial yes updown=%1 key=%2 dial updown=%3 key=%4 prio=1000").arg(m_keyH[4]).arg(m_keyH[5]).arg(m_keyH[6]).arg(m_keyH[7]));
#endif
        m_keys = true;
    } else if (!on && m_keys) {
        if (m_keyH[0] >= 0) g.CancelCaptureKeyUpAndDowns(m_keyH[0]);
        if (m_keyH[1] >= 0) g.CancelCaptureKeyUpAndDowns(m_keyH[1]);
        if (m_keyH[2] >= 0) g.CancelCaptureKey(m_keyH[2]);
        if (m_keyH[3] >= 0) g.CancelCaptureKey(m_keyH[3]);
#ifndef PCAM_TARGET_N8
        if (m_keyH[4] >= 0) g.CancelCaptureKeyUpAndDowns(m_keyH[4]);
        if (m_keyH[5] >= 0) g.CancelCaptureKey(m_keyH[5]);
        if (m_keyH[6] >= 0) g.CancelCaptureKeyUpAndDowns(m_keyH[6]);
        if (m_keyH[7] >= 0) g.CancelCaptureKey(m_keyH[7]);
#endif
        m_keys = false;
    }
#endif
}

