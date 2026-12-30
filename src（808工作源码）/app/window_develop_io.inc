// ================================================================ r88：LUT 成片/备份的临时文件、提交闸门与派生文件清理
// 约定（全部与原片同目录、与最终名同卷 → QFile::rename 才是原子替换）：
//   成片临时  <dst>.tmp<jobId>       （dst = <原片去扩展名>_LUT.jpg）
//   .nr0 临时 <dst>.nr0.tmp<jobId>
// 只有整条链路成功、且提交闸门仍允许本 jobId 时，worker 才把临时文件 rename 成最终名；
// abort/失败只删自己的临时文件，绝不删除 / 截断上一版有效的 *_LUT.jpg。
// 预览 job（finalStep=false）只回传内存里的缩小预览图，从不写 dst —— 最终名的唯一写者是定稿 job。
//
// 提交闸门：单靠 g_jobAbort 的协作检查有一个竞态窗口 —— 窗口已 abort 并开始清理后，worker 可能刚过完
// 最后一个检查点，仍把 temp rename 回来（清理完又「复活」）。这里用一把文件级锁把「jobId 是否仍是
// 当前被允许的任务」和「temp→最终名的提交」串行化：submit() 在锁内放行新 jobId；abort/stop/清理
// 在锁内撤销；worker 只在锁内、且闸门仍等于自己 jobId 时才能 rename。闸门撤销后 worker 即使跑过
// 检查点也无法提交（会删掉自己的 temp），旧 job 不可能覆盖新结果。
// The worker is the sole publisher. UI cancellation and cleanup use the
// same authority. No window code can mutate a destination receipt directly.
// A failed query on an ejected, locked or faulty volume is not proof of
// absence. Used by both worker and UI callers, only on the failure path.
static bool confirmedMissing(const QString &path)
{
#ifdef Q_OS_SYMBIAN
    QString native=path;
    native.replace('/','\\');
    const TPtrC name(reinterpret_cast<const TUint16*>(native.utf16()),native.length());
    TEntry entry;
    RFs fs;
    if (fs.Connect()!=KErrNone) return false;
    const TInt rc=fs.Entry(name,entry);
    fs.Close();
    return rc==KErrNotFound;
#else
    return QFileInfo(path).dir().exists() && !QFileInfo(path).exists();
#endif
}
// 统一删除入口：成功/本来就不存在返回 true；删除失败写日志并返回 false。
// 关键用户文件路径必须检查返回值，不能把“界面已移走”误当成“磁盘已删除”。
static bool removeFileChecked(const QString &path, const char *why)
{
    if (path.isEmpty()) return true;
    if (QFile::remove(path)) return true;
    if (confirmedMissing(path)) return true;
    GLOG(QString("REMOVE FAILED [%1] %2").arg(QString::fromLatin1(why ? why : "file")).arg(path));
    return false;
}

static bool allDigitsOnly(const QString &s)
{
    if (s.isEmpty()) return false;
    for (int i = 0; i < s.length(); i++) if (!s.at(i).isDigit()) return false;
    return true;
}

// QFileInfo::size() can report zero on a locked or disappearing volume.
// Never delete a "zero-byte" photo on a directory hint alone.
static bool devVerifiedEmpty(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) && f.size()==0 && f.error()==QFile::NoError;
}

static bool devOutputFileValid(const QString &path)
{
    if (path.isEmpty()) return false;
    const QFileInfo fi(path);
    return fi.isFile() && fi.size() > 0;
}

// 文件身份只在选图、提交和后台处理时复核，拖动和绘制时不访问文件。
static QString lutInputStamp(const QString &src)
{
    const QFileInfo fi(src);
    if (!fi.isFile() || fi.size() <= 0) return QString();
    return QString::number(fi.size()) + "|" + QString::number(fi.lastModified().toMSecsSinceEpoch());
}

// U12：择图全尺寸处理前的内存预检。解码 + LUT + 编码工作副本按约 6 字节/像素估算，另留 12MB 波动余量。
// 与 NR 的堆预检同口径：堆空闲 + 系统空闲 RAM 相加；读不到读数时不误判，交给分配失败兜底。
static bool lutPickMemoryOk(qint64 pixels, qint64 *availOut = 0)
{
    const qint64 need = pixels * 6 + Q_INT64_C(12) * 1024 * 1024;
    if (availOut) *availOut = -1;
#ifdef Q_OS_SYMBIAN
    TInt biggest = 0;
    const TInt heapFree = User::Available(biggest);
    TInt ramFree = 0;
    const bool haveRam = (HAL::Get(HALData::EMemoryRAMFree, ramFree) == KErrNone && ramFree >= 0);
    if (haveRam && heapFree > 0) {
        const qint64 avail = (qint64)(heapFree > 0 ? heapFree : 0) + (qint64)(haveRam ? ramFree : 0);
        if (availOut) *availOut = avail;
        if (avail < need) {
            GLOG(QString("LUTPICK memory precheck FAIL pixels=%1 avail=%2KB need=%3KB").arg(pixels).arg(avail / 1024).arg(need / 1024));
            return false;
        }
        GLOG(QString("LUTPICK memory precheck OK pixels=%1 avail=%2KB need=%3KB").arg(pixels).arg(avail / 1024).arg(need / 1024));
    }
#else
    Q_UNUSED(pixels);
#endif
    return true;
}

#include "devcommit_p.inc"

// 供「从LUT库择图确认」与「素材库单图择色套图」两条入口共用，保证预览规则一致；不影响全尺寸保存源图。
static QSize lutPreviewSize(const QSize &source)
{
    if (source.width()<=0 || source.height()<=source.width()) return QSize(340,222);
    QSize fit=source;
    fit.scale(245,280,Qt::KeepAspectRatio);
    // Near-square portrait crops must stay portrait even after integer rounding.
    const int w=qMax(1,fit.width());
    return QSize(w,qMax(w+1,fit.height()));
}

static QImage lutPickPreviewBase(const QImage &src)
{
    // GalDec already applied EXIF orientation. Keep the full upright frame
    // and scale once, straight to a reusable card for both handset poses.
    if (src.isNull()) return QImage();
    const bool vertical=src.height()>src.width();
    const QSize box=vertical ? lutPreviewSize(src.size()) : QSize(520,360);
    QImage base=src;
    if (vertical || src.width()>box.width() || src.height()>box.height())
        base=src.scaled(box,vertical ? Qt::IgnoreAspectRatio : Qt::KeepAspectRatio,Qt::SmoothTransformation);
    return base.convertToFormat(QImage::Format_RGB32);
}

#include "devcleanup_p.inc"

void PCamWindow::snapshotLutForPick()
{
    if (m_lutPickSnapValid) return;
    m_lutPickSnapValid = true;
    m_lutPickSnapOn = m_lutOn; m_lutPickSnapSel = m_lutSel; m_lutPickSnapPath = m_lutPath; m_lutPickSnapLut = m_lut;
    m_lutPickSnapPrevValid = m_lutPrevValid; m_lutPickSnapPrevSel = m_lutPrevSel; m_lutPickSnapPrevPath = m_lutPrevPath; m_lutPickSnapPrevLut = m_lutPrev;
    m_lutPickSnapNativeChosen = m_lutNativeChosen;
    GLOG(QString("LUTPICK snapshot original lut on=%1 sel=%2 path=%3 prevValid=%4").arg(m_lutOn ? 1 : 0).arg(m_lutSel).arg(m_lutPath).arg(m_lutPrevValid ? 1 : 0));
}

// 2026-12-25：QSettings 同步写 ini 在 808 实测可阻塞约 600ms（LUT 返回主界面日志 SURF 前空白 618ms）。
// 设置保存改为后台线程落盘：UI 线程只拷贝一份完整键值快照；后台串行写入并合并为最新快照。
#include "settingswriter_p.h"

// U9：取消/失败离开择图流程时恢复原 LUT、原选择与原「原生对比」记忆，并重新计算默认示例预览。
void PCamWindow::restoreLutForPick()
{
    if (!m_lutPickSnapValid) return;
    m_lutOn = m_lutPickSnapOn; m_lutSel = m_lutPickSnapSel; m_lutPath = m_lutPickSnapPath; m_lut = m_lutPickSnapLut;
    if (!m_lutPath.isEmpty()) { const int ri = m_lutFiles.indexOf(m_lutPath); if (ri >= 0) m_lutSel = ri; }   // 审计修复：列表增删/重排后按 path 重定位，别用旧索引高亮错行
    m_lutPrevValid = m_lutPickSnapPrevValid; m_lutPrevSel = m_lutPickSnapPrevSel; m_lutPrevPath = m_lutPickSnapPrevPath; m_lutPrev = m_lutPickSnapPrevLut;
    m_lutNativeChosen = m_lutPickSnapNativeChosen;
    m_lutGraded = QImage(); m_lutPrevGraded = QImage();
    if (m_lutOn && m_lut.isValid() && !m_carBase.isNull()) { m_lutGraded = lutGradedCard(m_carBase, m_lut); }
    if (m_lutPrevValid && m_lutPrev.isValid() && !m_carBase.isNull()) { m_lutPrevGraded = lutGradedCard(m_carBase, m_lutPrev); }
    GLOG(QString("LUTPICK restore original lut on=%1 sel=%2 path=%3").arg(m_lutOn ? 1 : 0).arg(m_lutSel).arg(m_lutPath));
    finishLutPickSnapshot(m_lutPickSnapSel!=m_lutSel);
}

// U9：保存成功才提交当前所选 LUT 为持久选择；丢弃快照，之后离开 LUT 页不再回滚。
void PCamWindow::commitLutForPick()
{
    const bool had = m_lutPickSnapValid;
    GLOG(QString("LUTPICK commit selected lut on=%1 sel=%2 path=%3 (hadSnapshot=%4)").arg(m_lutOn ? 1 : 0).arg(m_lutSel).arg(m_lutPath).arg(had ? 1 : 0));
    // A successful save of the already-selected colour changes no INI
    // key. Native comparisons and missing snapshots still commit normally.
    const bool unchanged=had && m_lutOn && m_lutPickSnapOn &&
        m_lutPickSnapSel==m_lutSel && m_lutPickSnapPath==m_lutPath &&
        m_lut.isValid() && m_lutPickSnapLut.isValid();
    finishLutPickSnapshot(!unchanged);
}

void PCamWindow::finishLutPickSnapshot(bool changed)
{
    m_lutPickSnapValid = false; m_lutPickSnapPrevValid = false; m_lutPickSnapNativeChosen = false;
    m_lutPickSnapLut = Lut(); m_lutPickSnapPrevLut = Lut(); m_lutPickSnapPath.clear(); m_lutPickSnapPrevPath.clear(); m_lutPickSnapSel = -1; m_lutPickSnapPrevSel = -1;
    // Flush pending or uncertain state even if this selection is identical.
    if (changed || m_savePending || m_exiting || !m_settingsWriter ||
        !m_settingsWriter->idleAndHealthy()) saveSettings();
}

// The JPEG pipeline owns its block storage, file handles and failure cleanup.
#include "jpegout_p.h"

// 画面调节（饱和度/对比度/亮度）软件应用：放在 LUT 之后，保证最低饱和度在预览与成片里都真正变黑白（不被LUT重新染色）。
static void applyImageAdjustOnly(QImage &img, int sat, int contrast, int bright)
{
    if (img.isNull() || (sat == 0 && contrast == 0 && bright == 0)) return;
    const QImage::Format f = img.format();
    if (f != QImage::Format_RGB32 && f != QImage::Format_ARGB32 && f != QImage::Format_ARGB32_Premultiplied)
        img = img.convertToFormat(QImage::Format_RGB32);
    img.detach();
    const int ks = (sat < 0) ? sat * 65536 / 50 : sat * 65536 / 100;   // −50=0%(黑白) … +50=150%
    const int kc = contrast * 65536 / 100;
    // 对比度可产生超出 0..255 的中间值，保留有符号精度，仍在饱和度后限幅。
    const int width = img.width(), height = img.height();
    int tone[256], delta[256];
    for (int v = 0; v < 256; ++v) {
        tone[v] = (((v - 128) * (65536 + kc)) >> 16) + 128;
        if (bright == 0 && sat == 0) tone[v] = qBound(0, tone[v], 255);
    }
    if (bright != 0) {
        const int t = qAbs(bright);
        for (int x = 0; x < 256; x++) {
            int out;
            if (bright > 0) { const int sc = 255 - (255 - x) * (255 - x) / 255; out = x + (sc - x) * t / 50; }
            else { const int mu = x * x / 255; out = x + (mu - x) * t / 50; }
            delta[x] = qBound(0, out, 255) - x;
        }
    }
    for (int y = 0; y < height; ++y) {
        QRgb *ln = (QRgb *)img.scanLine(y);
        if (!ln) return;
        if (bright == 0 && sat == 0) {
            for (int x = 0; x < width; ++x) {
                const QRgb c = ln[x];
                ln[x] = qRgb(tone[qRed(c)], tone[qGreen(c)], tone[qBlue(c)]);
            }
            continue;
        }
        for (int x = 0; x < width; ++x) {
            const QRgb c = ln[x];
            int r = tone[qRed(c)], g = tone[qGreen(c)], b = tone[qBlue(c)];
            int l = (r * 77 + g * 150 + b * 29) >> 8;
            // 77 + 150 + 29 = 256，同加一个整数亮度差后亮度也只增加这个差。
            if (bright != 0) {
                const int dl = delta[qBound(0, l, 255)];
                r += dl; g += dl; b += dl; l += dl;
            }
            if (sat != 0) {
                r = l + (((r - l) * (65536 + ks)) >> 16);
                g = l + (((g - l) * (65536 + ks)) >> 16);
                b = l + (((b - l) * (65536 + ks)) >> 16);
            }
            ln[x] = qRgb(qBound(0, r, 255), qBound(0, g, 255), qBound(0, b, 255));
        }
    }
}

// 只共享当前定稿已算完的像素。锁内不做解码、旋转、磁盘操作或大图析构。
#include "developworker_p.h"

// Check the exact sampled JPEG the worker published before removing
// the original. Reuse that one read for the SOI and EOI checks.
static bool devJpegEnvelope(const QString &path,const QByteArray &expected)
{
    if (expected.size()<32) return false;
    const int n=expected.size();
    return uchar(expected.at(0))==0xff && uchar(expected.at(1))==0xd8 &&
           uchar(expected.at(n-2))==0xff && uchar(expected.at(n-1))==0xd9 &&
           PcamPhoto::Frame::unchanged(path,expected);
}

// U2/U6/U25：成片已落盘且与当前选择一致后，按保留选项执行删除并离页；任何删除失败都留在冲洗页提示，绝不假成功。
bool PCamWindow::finishDevConfirmed()
{
    if (m_surf != SDev || m_devPath.isEmpty()) return false;
    if (m_discardRequested || m_discardRawDone) {
        GLOG("DEV finish blocked: discard in progress or original deleted");
        return false;
    }
    if (m_devFinalizing) {   // 防御：定稿仍在写，先撤销，避免删除与新写入竞争
        m_lutWorker->abortJob();
        m_devJobId++;
        m_devFinalizing = false;
        m_anim->stop();
    }
    m_devFinalT->stop();
    if (m_devFinalWatchT) m_devFinalWatchT->stop();
    const int ch = m_devChoice;
    QByteArray outputSample;
    // Both choices that retain the developed photo require its writer receipt.
    if (ch != 2) {
        if (!m_devOut.isEmpty() && m_devOut==m_devOutPath) outputSample=devCommit.outputSample(m_devOut);
        const QString stamp = !outputSample.isEmpty() && devJpegEnvelope(m_devOut,outputSample)
                            ? lutInputStamp(m_devOut) : QString();
        if (stamp.isEmpty() || m_devOutStamp != m_devOut + "|" + stamp) {
            GLOG("DEV confirm blocked: output missing, replaced or incomplete; keep original");
            // Never overwrite a suspect file on retry. Request a fresh session name.
            m_devConfirmWait = false; m_devOut.clear(); m_devOutNr = -1;
            m_devOutStamp.clear(); m_devOutPath.clear(); m_nr0Path.clear(); m_devZeroStamp.clear();
            setMsg(U("成片尚未就绪，请重试")); dirtyAll(); return false;
        }
    }
    // Validate the original last. Reading the output envelope can block on
    // a removable drive. Changes during that read must prevent deletion.
    {
        // Recheck here too: the worker or zoom reader may have delayed confirmation.
        const QString rawStamp = lutInputStamp(m_devPath);
        if (!m_devFileReady || m_lastBytes <= 0 || rawStamp.isEmpty()
            || m_devRawStamp != m_devPath + "|" + rawStamp
            || QFileInfo(m_devPath).size() != m_lastBytes
            || m_devPath.compare(m_devOutPath, Qt::CaseInsensitive) == 0
            || m_devRawSample.isEmpty() || !PcamPhoto::Frame::unchanged(m_devPath,m_devRawSample)) {
            GLOG("DEV confirm blocked: original changed or names overlap");
            m_devConfirmWait = false;
            // Back selects keep-both. A replaced original must not trap the
            // user here or silently turn a failed verification into success.
            if (ch == 0) openSurface(SMain);
            setMsg(U("原片校验失败，未删除成片")); dirtyAll(); return false;
        }
    }
    if (ch == 2) {
        // 仅存原片：删除本次实际成片 + .nr0 + 临时文件；失败保留状态可重试。
        if (!devCleanupFiles(m_devPath, true)) {
            GLOG(QString("DEV confirm choice=2 cleanup FAILED -> stay dev path=%1").arg(m_devPath));
            setMsg(U("清理成片失败，请重试"));
            if (m_surf == SDev) dirtyAll();
            return false;
        }
        m_devOutPath.clear(); // cleanup succeeded; leaving must not scan a second time
    } else if (ch == 1) {
        // 仅存成片：原片必须确实删掉；失败不离开、不清理已写好的成片。
        if (!removeFileChecked(m_devPath, "DEV confirm delete original")) {
            setMsg(U("原片删除失败，请重试"));
            if (m_surf == SDev) dirtyAll();
            return false;
        }
    }
    m_cancelT->stop(); m_devCancel = false; m_cancelSec = 0;
    m_devConfirmWait = false; m_devFinalizing = false; m_devFinalT->stop();
    m_lutWorker->setSkipNr0(false);
    m_anim->stop();
    cacheKeptShots(ch,outputSample);
    GLOG(QString("DEV confirm -> leave choice=%1 out=%2 outNr=%3").arg(ch).arg(m_devOut).arg(m_devOutNr));
    openSurface(SMain);
    return true;
}

// U7/U26：按指定 NR 档位提交全尺寸定稿（0档确认时即使 .nr0 缺失也可直接生成 0 档成片）。
void PCamWindow::submitDevFinalNr(int nr)
{
    if (m_discardRequested || m_discardRawDone) return;
    if (!m_fg) { m_devFinalBgPending = true; if (m_devFinalT->isActive()) m_devFinalT->stop(); GLOG("BG final deferred (submit ignored in background)"); return; }
    if (m_surf != SDev || m_devBusy || m_devConfirmWait || m_devFinalizing) return;
    if (m_pressId == 31 || m_pressId == 32) { m_devFinalT->start(150); return; }
    if (!m_lut.isValid() || m_devPath.isEmpty()) return;
    if (!m_devFileReady) { GLOG("submitDevFinal: file not ready yet -> deferred"); return; }
    if (m_devRawSample.isEmpty() || m_devRawStamp.isEmpty()) {
        setMsg(U("原片校验失败，未保存成片")); dirtyAll(); return;
    }
    if (m_devOutPath.isEmpty()) {   // 审计修复：uniqueLutPickPath 返回空时必须显式失败，不能经 devOutputPath() 回退覆盖旧 _LUT.jpg
        m_devOutPath = uniqueLutPickPath(m_devPath, m_sdDrive);
        if (m_devOutPath.isEmpty()) { setMsg(U("保存失败：没有可用文件名")); dirtyAll(); return; }
        // A retry after a suspect output must enforce first-publication
        // ownership on the replacement name, just as on initial capture.
        devCommit.begin(m_devOutPath);
    }
    const QString gpath = devOutputPath();
    if (gpath.isEmpty()) { setMsg(U("保存失败：没有可用文件名")); dirtyAll(); return; }
    m_devFinalT->stop();
    m_devJobId++;
    m_devFinalizing = true;
    m_devFinalNr = nr;
    m_devOut.clear(); m_devOutStamp.clear();
    m_devOutNr = -1;
    // The UI waits for a zero result. Only a non-zero job needs a separate zero backup.
    m_devFinalWantsNr0 = (nr == 0 || m_nr0Path.isEmpty() || !devOutputFileValid(m_nr0Path));
    const bool queued = m_lutWorker->submit(m_lut, m_devPath, gpath, false, m_jpegQ, nr, true, m_devJobId, m_devRawSample, nr != 0 && m_devFinalWantsNr0, false, false, m_bright, m_contrast, m_sat, m_grainEnabled, m_devRawStamp);
    if (!queued) {
        GLOG(QString("LUT FINAL submit REJECTED %1 nr=%2 id=%3").arg(m_devPath).arg(nr).arg(m_devJobId));
        m_devFinalizing = false; m_devFinalWantsNr0 = false;
        setMsg(U("保存未启动，请重试")); dirtyAll();
        return;
    }
    m_devFinalSubmitClock.start();
    if (m_devFinalWatchT) m_devFinalWatchT->start();
    GLOG(QString("LUT FINAL job submitted %1 nr=%2 id=%3 dst=%4").arg(m_devPath).arg(nr).arg(m_devJobId).arg(gpath));
    if (m_devConfirmAfterBg && nr == m_nr) {
        m_lutWorker->setSkipNr0(true);
        m_devConfirmAfterBg = false; m_devConfirmWait = true; if (!m_anim->isActive()) m_anim->start(); dirtyAll();
        GLOG("BG deferred confirm -> restore wait for latest final (after FG1 reschedule)");
    }
}

// U4/U5：保存失败/超时的统一收尾。清锁、停表、释放本次临时文件。
// LUT库内择图失败：保留自选图与当前LUT/snapshot，可原地重试，最终取消仍由 openSurface 恢复原LUT；
// 素材库来源失败：结束择色套图、恢复原LUT并返回素材库同一张单图。
void PCamWindow::failLutPickSaveState(const QString &note, const QString &why)
{
    GLOG(QString("LUTPICK save FAIL/ABORT: %1 (gallery=%2)").arg(why).arg(m_lutFromGallery ? 1 : 0));
    if (m_lutPickSaveWatchT) m_lutPickSaveWatchT->stop();
    if (m_lutPickPrepDebounceT) m_lutPickPrepDebounceT->stop();
    const bool back = m_lutFromGallery;
    const QString backPath = m_lutPickPath;
    if (m_lutWorker) m_lutWorker->retirePick(m_lutPickPrepId);
    m_lutPickPrepReady = false; m_lutPickPrepId = 0; m_lutPickPrepTmp.clear(); m_lutPickPrepLut.clear(); m_lutPickPrepPath.clear();
    m_lutPickSaving = false; m_lutPickSaveId = 0;
    if (m_lutWorker && m_lutWorker->isRunning()) m_lutWorker->setPriority(QThread::LowPriority);
    if (m_lutWorker) m_lutWorker->clearPickBaseCache();   // U12：失败/超时也释放择图源图缓存
    m_lutPickDst.clear();
    if (!back) {   // 留在LUT库：保留自选底图/当前LUT/原LUT快照，允许直接重试；不改持久设置
        m_lutPickNote = note; if (m_lutPickNoteT) { m_lutPickNoteT->stop(); m_lutPickNoteT->start(5000); }
        GLOG("LUTPICK save failed in LUT pick mode -> keep picked image/current LUT for retry (original snapshot kept)");
        // 审计修复：失败后回到可重试状态；重新调度预执行/高清底图，避免预览永远停在 640 底图、必须先手动改 LUT 才恢复。
        if (m_surf == SLut && !m_lutPickPath.isEmpty()) {
            // Save cancelled any cold card. Its old worker may still be
            // waiting for the next tick to reap it. Queue its successor.
            if (m_lutPickBase.isNull()) {
                if (m_fg) startLutPickHiRes(m_lutPickPath, -1);
                else m_lutPickHiBgPaused = true;
            }
            if (m_fg && m_lutWorker && m_lutWorker->isRunning()) scheduleLutPickPrep();
        }
        dirtyAll();
        return;
    }
    m_lutPickBase = QImage(); m_lutPickPath.clear(); m_lutPickNote.clear();
    if (m_lutPickNoteT) m_lutPickNoteT->stop();
    m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear();
    m_lutPickGallery = false; m_lutFromGallery = false;
    restoreLutForPick();
    if (!backPath.isEmpty()) { m_galReopenPath = backPath; m_galScanPending = true; openSurface(SGallery); }
    else openSurface(SMain);
    setMsg(note);
    dirtyAll();
}

GosClock *PCamWindow::startClock = 0;
QString g_famReg, g_famBold;            // 小米兰亭Pro正常（中文；bold由Qt合成，g_famBold仅兼容旧变量）
QString g_famVision, g_famVisionBold;   // Vision（纯英文/数字）；Bold 必须单独 family，Symbian 加同 family 第二 face 会被据回
static Tone *g_tone = 0;
static Tone *g_focusTone = 0;   // v13：对焦提示音（官方内嵌WAV）

// v35：原 12/28/60 在官方 autoFocus.wav 上明显偏小；三个挡位整体抬高，高档到播放器 MaxVolume。
// 2026-12-25：用户反馈低档仍太低 → 低 40→50（中70/高100不变）。
static int afSoundPercent(int level)
{
    return level == 1 ? 50 : (level == 2 ? 70 : (level == 3 ? 100 : 0));
}

