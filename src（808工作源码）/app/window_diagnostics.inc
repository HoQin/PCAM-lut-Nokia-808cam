static bool copyDiagPart(QFile &src, QFile &out, qint64 left)
{
    if (left < 0) return false;
    while (left > 0) {
        const QByteArray block = src.read(qMin(left, (qint64)16384));
        if (block.isEmpty() || src.error() != QFile::NoError ||
            out.write(block) != block.size()) return false;
        left -= block.size();
    }
    return src.error() == QFile::NoError;
}

class DiagExportWriter : public QThread
{
public:
    const QString path, stamp;
    QString snap;
    bool ok;
    DiagExportWriter(const QString &file, const QString &time, const QString &state)
        : path(file), stamp(time), snap(state), ok(false), owned(false) {}
protected:
    void run()
    {
        try {
            PcamResources::Active exporting(PcamResources::Export);
            writeSnapshot();
        } catch (...) {
            ok=false;
            if (owned) removeFileChecked(path,"DIAG export exception");
        }
        if (ok) GLOG("DIAG export OK -> " + path);
        else GLOG("DIAG export FAILED");
    }
private:
    bool owned;
    void writeSnapshot()
    {
        owned=false;
        QDir().mkpath(QFileInfo(path).path());
        const bool logReady = glogFlush();
        QFile in(HP("E:/Pcam/diag/pcam.log"));
        QFile oldf(HP("E:/Pcam/diag/pcam.log.old"));
        const bool hasOld = logReady && oldf.exists();
        if (logReady && in.open(QIODevice::ReadOnly) && (!hasOld || oldf.open(QIODevice::ReadOnly))) {
            // 复制前固定两段的大小。后台追加的记录留到下次导出。
            const qint64 currentSize = in.size();
            const qint64 oldSize = hasOld ? oldf.size() : 0;
            if (currentSize > 0 && oldSize >= 0 && reserveNewPickFile(path)) {
                owned=true;
                QFile out(path);
                snap += QString("logSize=%1 hasOld=%2 oldSize=%3\n")
                        .arg(currentSize).arg(hasOld ? 1 : 0).arg(oldSize);
                snap += "==========================================\n";
                const QByteArray header = snap.toUtf8();
                const QByteArray history("===== HISTORY pcam.log.old =====\n");
                const QByteArray current("\n===== CURRENT pcam.log =====\n");
                const QByteArray footer = QString("\n========== PCAM DIAG END %1 ==========\n").arg(stamp).toUtf8();
                if (out.open(QIODevice::WriteOnly)) {
                    ok = out.write(header) == header.size();
                    if (ok && hasOld)
                        ok = out.write(history) == history.size() && copyDiagPart(oldf, out, oldSize);
                    ok = ok && out.write(current) == current.size() && copyDiagPart(in, out, currentSize)
                        && out.write(footer) == footer.size() && flushAndSyncFile(out);
                    out.close();
                    ok = ok && out.error() == QFile::NoError;
                }
                if (!ok) removeFileChecked(path, "DIAG incomplete export");
            }
        }
    }
};

void PCamWindow::onDiagExportFinished()
{
    DiagExportWriter *job=static_cast<DiagExportWriter*>(m_diagWriter);
    if (!job) return;
    job->wait();  // queued finished(), before reading data from another thread
    const bool ok=job->ok;
    const QString path=job->path;
    m_diagWriter=0;
    delete job;
    if (!m_exiting && m_surf==SSettings && m_setSel==SetDiag) {
        m_setNote=ok ? QString(U("已导出：\n%1")).arg(path) : U("导出失败：无法写入\nE:/Pcam/diag/");
        dirtyAll();
    }
}

void PCamWindow::exportDiagLog()
{
    if (!m_logEnabled) {
        m_setNote = U("运行日志已关闭，无法导出。\n请先在设置中打开「运行日志」。");
        dirtyAll();
        return;
    }
    if (!glogEnabled() && !glogSetEnabled(true)) {
        m_setNote = U("运行日志：开启失败\n无法写入 E:/Pcam/diag/pcam.log");
        dirtyAll();
        return;
    }
    // Keep one active writer. The UI only takes a snapshot and enqueues the export.
    // 加4s防抖并拒绝重入：一次导出只产一个文件；间隔≥4s才能再次导出。
    static GosClock s_lastExport;
    const qint64 dt = s_lastExport.isValid() ? s_lastExport.elapsed() : -1;
    if (m_diagWriter || (dt >= 0 && dt < 4000)) {
        GLOG(QString("DIAG export ignored (debounce/exporting) dt=%1ms").arg(dt));
        return;
    }
    s_lastExport.start();   // 避免手机时钟回调后一直无法再次导出
    m_setNote = U("正在导出诊断日志…"); dirtyAll();
    // 导出诊断日志：当前日志 + 状态快照 → E:/Pcam/diag/pcam_diag_YYYYMMDD_HHmmss.log
    const QDateTime now = QDateTime::currentDateTime();
    const QString dir = HP("E:/Pcam/diag");
    const QString path = dir + QString("/pcam_diag_%1.log").arg(now.toString("yyyyMMdd_HHmmss"));

    const QString stamp = now.toString("yyyy-MM-dd hh:mm:ss.zzz");
    QString snap = QString("========== PCAM DIAG SNAPSHOT %1 ==========\n").arg(stamp);
#ifdef Q_OS_SYMBIAN
    // HandleCount takes a pseudo-handle. One observation per explicit export.
    TInt processHandles=0,uiHandles=0;
    RThread().HandleCount(processHandles,uiHandles);
    snap += QString("handles process=%1 ui=%2 allocatedCells=%3 activeSave=%4 detail=%5 reservedKiB=%6\n")
            .arg(processHandles).arg(uiHandles).arg(User::CountAllocCells())
            .arg(PcamResources::saving()?1:0).arg(PcamResources::active(PcamResources::Detail))
            .arg(PcamResources::plannedKiB());
#endif
    snap += QString("version=%1 surf=%2 mode=%3 camState=%4 af=%5\n").arg(DCAM_VERSION).arg((int)m_surf).arg(m_mode).arg((int)m_camState).arg(m_af);
    snap += QString("devBusy=%1 devPending=%2 devStage=%3 count=%4 timer=%5 fileNo=%6 shots=%7 lastBytes=%8\n")
                .arg(m_devBusy ? 1 : 0).arg(m_devPending ? 1 : 0).arg(m_devStage).arg(m_count).arg(m_timer).arg(m_fileNo).arg(m_shots).arg(m_lastBytes);
    snap += QString("flash=%1 iso=%2 ev=%3 wb=%4 focus=%5 comp=%6 afLight=%7 jpegQ=%8 sound=%9\n")
                .arg(m_flash).arg(m_iso).arg(m_ev).arg(m_wb).arg(m_focus).arg(m_comp).arg(m_afLight ? 1 : 0).arg(m_jpegQ).arg(m_sound);
    snap += QString("lutOn=%1 lut=%2 lutPreview=%3 lutSel=%4 lutFiles=%5 lutDirs=%6\n")
                .arg(m_lutOn ? 1 : 0).arg(m_lutOn ? m_lut.name() : QString("-")).arg(m_lutPreview ? 1 : 0).arg(m_lutSel).arg(m_lutFiles.size()).arg(m_lutDirs.size());
    // 仅在导出时采样一次。自动模式按容量估算，实际目录可写性仍在快门前检查。
    const qint64 cardFree = sdFreeBytes(), phoneFree = camFreeBytes('E');
    const qint64 selectedFree = (m_saveLoc==1 || (m_saveLoc==0 && cardFree < 20LL*1024*1024)) ? phoneFree : cardFree;
    snap += QString("sdDrive=%1 sdFree=%2 eFree=%3 m_free=%4 galleryFiles=%5\n").arg(m_sdDrive).arg(cardFree).arg(phoneFree).arg(selectedFree).arg(m_galFiles.size());
    snap += QString("devPath=%1 devOut=%2\n").arg(m_devPath.isEmpty() ? QString("-") : m_devPath).arg(m_devOut.isEmpty() ? QString("-") : m_devOut);
    snap += QString("grainEnabled=%1\n").arg(int(m_grainEnabled));
    snap += QString("uptime=%1ms nr=%2 bright=%3 contrast=%4 sat=%5 boost=%6\n")
                .arg(startClock ? startClock->elapsed() : -1).arg(m_nr).arg(m_bright).arg(m_contrast).arg(m_sat).arg(m_screenBoost ? 1 : 0);
    // 当前快照只写入导出文件。运行日志保留时间标记，不再反复夹带整段快照。
    GLOG(QString("DIAG capture %1").arg(stamp));
    m_diagWriter=new DiagExportWriter(path,stamp,snap);
    if (!connect(m_diagWriter,SIGNAL(finished()),this,SLOT(onDiagExportFinished()),Qt::QueuedConnection)) {
        delete m_diagWriter; m_diagWriter=0;
        m_setNote=U("导出失败：无法写入\nE:/Pcam/diag/");
        dirtyAll(); return;
    }
    m_diagWriter->start(QThread::LowPriority);
    if (!m_diagWriter->isRunning() && !m_diagWriter->isFinished()) onDiagExportFinished();
}

