class DevDetailFrames
{
public:
    DevDetailFrames() : m_id(-1), m_nr(0), m_orientation(1) {}
    void clear() {
        QImage a,b;
        QMutexLocker lock(&m_lock);
        a = m_zero; b = m_adjusted; m_zero = m_adjusted = QImage();
        m_id = -1; m_src.clear();
    }
    void publish(const QString &src, int id, int nr, int orientation, const QImage &pixels) {
        if (pixels.isNull()) return;
        QImage priorZero,priorAdjusted;
        QMutexLocker lock(&m_lock);
        if (!nr) {
            priorZero=m_zero; priorAdjusted=m_adjusted;
            m_adjusted=QImage(); m_nr=0;
            m_id = id; m_src = src; m_orientation = orientation;
            m_zero = pixels;   // 与 worker 的 LUT 底图共享，后续 NR 在已分离的图上做
        } else if (m_id == id && m_src == src) {
            priorAdjusted=m_adjusted; m_nr = nr; m_adjusted = pixels;
        }
    }
    QImage get(const QString &src, int id, int nr, int &orientation) {
        QMutexLocker lock(&m_lock);
        if (m_id != id || m_src != src || src.isEmpty() || (nr && m_nr != nr)) return QImage();
        orientation = m_orientation;
        return nr ? m_adjusted : m_zero;
    }
    void trim() {
#ifdef Q_OS_SYMBIAN
        TInt ram = 0;
        if (HAL::Get(HALData::EMemoryRAMFree, ram) != KErrNone || ram < 36 * 1024 * 1024) {
            QImage last;
            QMutexLocker lock(&m_lock);
            last = m_adjusted; m_adjusted = QImage();
        }
#endif
    }
private:
    QMutex m_lock;
    int m_id, m_nr, m_orientation;
    QString m_src;
    QImage m_zero, m_adjusted;
};

// 每个窗口最多一个冷读任务；LUT 路径元数据、解析和预览套色均在工作线程。
// 不读写窗口、全尺寸任务及其取消标志，只有完成后交给主线程的隐式共享副本。
static QImage lutPreviewCardFrom(const QImage &src);
class LutQuickJob : public QThread
{
public:
    unsigned serial;
    QString path;
    qint64 size, mtime, baseKey;
    Lut lut;
    QImage base, card, graded;
    QAtomicInt stopped;
    bool ok, cached;
    LutQuickJob(unsigned id, const QString &file, const QImage &image)
        : serial(id), path(file), size(-1), mtime(-1), baseKey(image.cacheKey()),
          base(image), stopped(0), ok(false), cached(false) {}
    void requestStop() { stopped.fetchAndStoreRelease(1); }
    void run() {
        try { render(); } catch (...) { ok = false; }  // 低内存或文件异常也走正常完成通知
    }
private:
    void render() {
        if (stopped) return;
        const QFileInfo before(path);
        if (!before.isFile() || before.size() <= 0) return;
        const qint64 bytes = before.size(), stamp = before.lastModified().toMSecsSinceEpoch();
        if (stopped) return;
        cached = lut.isValid() && lut.path() == path && size == bytes && mtime == stamp;
        if (!cached) {
            graded = QImage(); lut = Lut();
            if (!lut.load(path) || !lut.isValid() || stopped) return;
            const QFileInfo after(path);
            if (!after.isFile() || after.size() != bytes || after.lastModified().toMSecsSinceEpoch() != stamp) return;
            size = bytes; mtime = stamp;
        }
        if (stopped) return;
        if (!base.isNull() && graded.isNull()) {
            if (card.isNull()) card = base.size() == lutPreviewSize(base.size()) ? base : lutPreviewCardFrom(base);
            if (card.isNull() || stopped) return;
            lut.applyInto(card, graded, &stopped);
            if (graded.isNull()) return;
        }
        ok = !stopped;
    }
};

class LutWorker : public QThread
{
public:
    struct Job { Lut lut; QString src, dst; bool only; int quality; int nr; bool finalStep; int jobId; QByteArray data; bool wantNr0; bool pickSave; bool pickPrep; int adjBright; int adjContrast; int adjSat; bool grainEnabled; };   // pickPrep：选LUT即时预执行（temp），与pickSave共用全尺寸路径但回调/用途不同   // beta pickSave：择图套色保存任务，回调onLutPickSaveDone
    LutWorker(QObject *owner) : QThread(owner), m_owner(owner), m_quit(false), m_busy(false), m_draining(false), m_clearDevBase(false), m_clearPickBase(false), m_skipNr0(0) {}
    QImage detailFrame(const QString &src, int job, int nr, int &orientation) {
        return m_detail.get(src,job,nr,orientation);
    }
private:
    DevDetailFrames m_detail;
public:
    bool busy() { QMutexLocker l(&m_mutex); return m_busy; }   // r87：锁内读（与 run 的置位互斥）
    bool submit(const Lut &lut, const QString &src, const QString &dst, bool only, int quality, int nr, bool finalStep = false, int jobId = 0, const QByteArray &data = QByteArray(), bool wantNr0 = false, bool pickSave = false, bool pickPrep = false, int adjBright = 0, int adjContrast = 0, int adjSat = 0, bool grainEnabled = true)
    {
        Job j; j.lut = lut; j.src = src; j.dst = dst; j.only = only; j.quality = quality; j.nr = nr; j.finalStep = finalStep; j.jobId = jobId; j.data = data; j.wantNr0 = wantNr0; j.pickSave = pickSave; j.pickPrep = pickPrep; j.adjBright = adjBright; j.adjContrast = adjContrast; j.adjSat = adjSat;
        j.grainEnabled = grainEnabled;   // Snapshot the choice on the GUI thread before enqueueing.
        QMutexLocker l(&m_mutex);
        if (m_quit || m_draining || !isRunning() || isFinished()) { GLOG(QString("LutWorker submit REJECTED (draining=%1 finished=%2) id=%3").arg(m_draining ? 1 : 0).arg(isFinished() ? 1 : 0).arg(jobId)); return false; }
        m_queue.append(j);
        lutGateAllow(jobId);   // r88：锁内放行最新 jobId（更早 job 的提交随之失效）
        m_cond.wakeOne();
        return true;
    }
    // U1：析构排空。停止接收新 job、不撤当前 final 的提交闸门、不置 abort；
    // 只保留队列中最后一个定稿 job，让在跑 job 与它按原顺序完成后再自然退出线程。
    void beginDrain()
    {
        QMutexLocker l(&m_mutex);
        if (m_draining) return;
        m_draining = true;
        int lastFinal = -1;
        for (int i = 0; i < m_queue.size(); i++) if (m_queue[i].finalStep) lastFinal = i;
        Job keep;
        if (lastFinal >= 0) keep = m_queue[lastFinal];
        m_queue.clear();
        if (lastFinal >= 0) { m_queue.append(keep); lutGateAllow(keep.jobId); }
        GLOG(QString("LutWorker beginDrain busy=%1 keepFinal=%2").arg(m_busy ? 1 : 0).arg(lastFinal >= 0 ? keep.jobId : 0));
        m_cond.wakeOne();
    }
    void stop() { QMutexLocker l(&m_mutex); m_quit = true; m_queue.clear(); if (m_busy) g_jobAbort = true; lutGateRevoke(); m_cond.wakeOne(); }   // r87/r88：退出中止在跑 job + 撤销提交闸门
    void abortJob() { QMutexLocker l(&m_mutex); m_queue.clear(); if (m_busy) g_jobAbort = true; lutGateRevoke(); }   // r87/r88：只中止在跑 job，但闸门始终撤销（排队 job 也作废）
    void clearQueue() { QMutexLocker l(&m_mutex); m_queue.clear(); lutGateRevoke(); }   // r84/r88：丢弃排队旧 job；闸门由紧接着的 submit() 重新放行
    void clearDevBaseCache() { QMutexLocker l(&m_mutex); m_clearDevBase = true; m_cond.wakeOne(); }   // 离开冲洗页/换图：worker空闲后释放全尺寸LUT底图
    void clearPickBaseCache() { QMutexLocker l(&m_mutex); m_clearPickBase = true; m_cond.wakeOne(); }   // 2026-12-23：离开LUT择图流程释放全尺寸源图缓存（~48MB）
    void setSkipNr0(bool skip) { m_skipNr0.fetchAndStoreOrdered(skip ? 1 : 0); }   // 2026-12-23：用户已确认离开→跳过不再需要的.nr0（防白做pre-NR Q100保存/2.8s复制）
    void detachOwner() { QMutexLocker l(&m_ownerMutex); m_owner = 0; }   // r101：析构超时解绑（之后 worker 不再回调窗口）
private:
    // 2026-12-23：LUT择图全尺寸源图缓存（原始像素，不带LUT；改选LUT只重套LUT，不再解码）
    QImage m_pickBase; QString m_pickBaseStamp; QString m_pickBaseSrc; bool m_clearPickBase;
    QAtomicInt m_skipNr0;   // 主线程在confirmDev置位；worker在NR前备份/nr=0复制前读取（只跳过辅助.nr0，不跳过成片）
    // v1.22 r120 修订：worker 线程「判空 m_owner + invokeMethod」与主线程 detachOwner 用专用锁互斥
    //            （原 QPointer 无锁读 → 退出时 worker 在跑可能 UAF/TOCTOU）
    bool callOwner(const char *method,
                   const QGenericArgument &a1 = QGenericArgument(), const QGenericArgument &a2 = QGenericArgument(),
                   const QGenericArgument &a3 = QGenericArgument(), const QGenericArgument &a4 = QGenericArgument(),
                   const QGenericArgument &a5 = QGenericArgument())
    {
        QMutexLocker l(&m_ownerMutex);
        if (!m_owner) return false;
        return QMetaObject::invokeMethod(m_owner, method, Qt::QueuedConnection, a1, a2, a3, a4, a5);
    }
    // beta：全尺寸定稿完成回调分流——择图套色保存走onLutPickSaveDone，正常拍照冲洗仍走lutDone。
    void notifyFinal(const Job &j, bool ok, bool nrSkipped = false)
    {
        if (j.pickPrep) callOwner("onLutPickPrepDone", Q_ARG(QString, j.src), Q_ARG(QString, j.dst), Q_ARG(bool, ok), Q_ARG(int, j.jobId));
        else if (j.pickSave) callOwner("onLutPickSaveDone", Q_ARG(QString, j.src), Q_ARG(QString, j.dst), Q_ARG(bool, ok), Q_ARG(int, j.jobId));
        else callOwner("lutDone", Q_ARG(QString, j.src), Q_ARG(QString, j.dst), Q_ARG(bool, ok), Q_ARG(int, j.jobId), Q_ARG(bool, nrSkipped));
    }
    // 缩放预览图回传主线程（主线程零解码，动画不卡）；src 用于主线程校验任务身份，防止陈旧回调踩踏新任务
    bool sendPreviews(const QString &src, const QImage &base, const QImage &neg, const QImage &graded, int jobId)
    {
        return callOwner("onDevPreviews", Q_ARG(QString, src), Q_ARG(QImage, base), Q_ARG(QImage, neg), Q_ARG(QImage, graded), Q_ARG(int, jobId));
    }
protected:
    void run()
    {
        for (;;) {
            Job j; bool haveJob = false; bool lockHeld = false;   // 审计修复：异常路径也要知道当前 job/锁状态并回传终态
            try {
            m_mutex.lock(); lockHeld = true;
            m_busy = false;
            // r87：只在锁内、只在 idle 时清中止位（主线程 abortJob 也在锁内 → 置位/清零不再互相吞）。
            //      r79 的「g_jobAbort 一直 true → 主界面实时 LUT 预览首行 return 定格」仍被这里覆盖。
            g_jobAbort = false;
            while (m_queue.isEmpty() && !m_quit && !m_draining && !m_clearDevBase && !m_clearPickBase) m_cond.wait(&m_mutex);
            if (m_clearDevBase || m_clearPickBase) {
                const bool dropDev=m_clearDevBase, dropPick=m_clearPickBase;
                m_clearDevBase=m_clearPickBase=false;
                lockHeld=false; m_mutex.unlock();
                // These caches are worker-owned. Never make a user gesture wait
                // on a full-frame free. Recheck stop/drain/new requests afterward.
                if (dropDev) {
                    m_detail.clear(); m_devBase=QImage(); m_devBaseSrc.clear();
                    m_devBaseStamp.clear(); m_devBaseLut.clear(); m_devBaseFilter=Lut();
                }
                if (dropPick) { m_pickBase=QImage(); m_pickBaseSrc.clear(); m_pickBaseStamp.clear(); }
                continue;
            }
            if (m_draining && m_queue.isEmpty()) { lockHeld = false; m_mutex.unlock(); GLOG("LutWorker drain complete"); break; }
            if (m_queue.isEmpty() && !m_quit) { lockHeld = false; m_mutex.unlock(); continue; }
            if (m_quit) { lockHeld = false; m_mutex.unlock(); break; }
            j = m_queue.takeFirst();
            m_busy = true; haveJob = true;
            lockHeld = false; m_mutex.unlock();
            m_detail.clear();   // 新任务分配任何全尺寸图前先交还上一档

            bool ok = false;
            QImage img;

            if (j.finalStep) {
                // r88：定稿只写自己的临时文件（同目录同卷）→ 全链成功且提交闸门仍允许才 rename 成最终名。
                //      任何 abort/失败都只删自己的 temp，绝不再碰上一版有效的 *_LUT.jpg。
                const QString tmp = j.dst + QString(".tmp%1").arg(j.jobId);
                const QString nr0 = j.dst + ".nr0";
                const QString tmp0 = nr0 + QString(".tmp%1").arg(j.jobId);
                QFile::remove(tmp); QFile::remove(tmp0);           // r90：先清同名陈留（上次崩溃）—— gate 早退也要清，不靠 jobId 永不重号
                if (!lutGateAllows(j.jobId)) { GLOG(QString("JOB FINAL skipped (stale) id=%1").arg(j.jobId)); continue; }   // 已被更新的任务/清理作废 → 不必算
                // 2026-12-23：全尺寸LUT底图缓存。同一冲洗会话（同src+同LUT）只解原图+套LUT一次；
                // 后续NR改动/定稿复用m_devBase，只做NR(若有)+编码保存，不再重复解码/LUT。
                const QString inputStamp = lutInputStamp(j.src);
                if (inputStamp.isEmpty()) { notifyFinal(j, false); haveJob = false; continue; }
                bool reusedBase = false;
                if (!j.pickSave && !m_devBase.isNull() && m_devBaseSrc == j.src && m_devBaseLut == j.lut.path()
                    && m_devBaseStamp == inputStamp && m_devBaseFilter.dataKey() == j.lut.dataKey()
                    && m_devBaseSat == j.adjSat && m_devBaseContrast == j.adjContrast && m_devBaseBright == j.adjBright) {
                    img = m_devBase;
                    reusedBase = true;
                    GLOG(QString("JOB FINAL reuse cached full-size LUT base id=%1 (no decode/LUT)").arg(j.jobId));
                    callOwner("lutStage", Q_ARG(QString, j.src), Q_ARG(int, 98), Q_ARG(int, j.jobId));   // 再次确认主线程缓存标志（防st98在旧jobId下被丢弃后永远为false）
                } else {
                    bool pickReused = false;
                    if (j.pickSave && !m_pickBase.isNull() && m_pickBaseSrc == j.src && m_pickBaseStamp == inputStamp) {   // 2026-12-23：选LUT即时预执行：同一源图复用全尺寸解码底图，只重套新LUT
                        img = m_pickBase; pickReused = true; reusedBase = true;
                        GLOG(QString("LUTPICK reuse cached full-size source id=%1 (no decode)").arg(j.jobId));
                        if (g_jobAbort || !lutGateAllows(j.jobId)) { QFile::remove(tmp); QFile::remove(tmp0); continue; }
                    } else {
                        {
                            // 先问同一个解码器尺寸，尽量避免为超限图片分配整帧。无尺寸时保留实际解码后的复核。
                            const bool cameraDev = !j.pickSave && !j.pickPrep;
                            DevJpegSource input(j.src, j.jobId);
                            QImageReader reader;
                            if (cameraDev) {
                                if (!input.start()) {
                                    if (!input.cancelled()) notifyFinal(j, false);
                                    haveJob = false; continue;
                                }
                                reader.setDevice(&input);
                                reader.setFormat("jpg");
                            } else reader.setFileName(j.src);
                            const QSize header = reader.size();
                            if (cameraDev && input.cancelled()) { haveJob = false; continue; }
                            if (header.isValid() && (qint64)header.width() * header.height() > kLutMaxPixels) {
                                GLOG(QString("JOB FINAL REJECTED header %1x%2 limit=%3 id=%4").arg(header.width()).arg(header.height()).arg(kLutMaxPixels).arg(j.jobId));
                                notifyFinal(j, false); haveJob = false; continue;
                            }
                            if (g_jobAbort || !lutGateAllows(j.jobId)) continue;
                            const bool decoded = reader.read(&img);
                            // JPEG 插件在提早 EOF 时可能返回“成功”和半张图，绝不将其缓存、套色或提交。
                            if (cameraDev && input.cancelled()) {
                                GLOG(QString("DEV final decode cancelled id=%1").arg(j.jobId));
                                haveJob = false; continue;
                            }
                            if (!decoded || img.isNull() || (cameraDev && input.failed())) {
                                notifyFinal(j, false); haveJob = false; continue;
                            }
                        }
                        if (g_jobAbort || !lutGateAllows(j.jobId)) { QFile::remove(tmp); QFile::remove(tmp0); continue; }
                        GLOG(QString("JOB FINAL decode done %1x%2 id=%3").arg(img.width()).arg(img.height()).arg(j.jobId));
                        // U24：以实际解码像素为准，而不是只信请求尺寸/EXIF头。
                        if ((qint64)img.width() * img.height() > kLutMaxPixels) {
                            GLOG(QString("JOB FINAL REJECTED actual decode %1x%2 limit=%3 id=%4%5").arg(img.width()).arg(img.height()).arg(kLutMaxPixels).arg(j.jobId).arg(j.pickSave ? " (pick)" : ""));
                            if (j.pickSave && m_pickBaseSrc == j.src) { m_pickBase = QImage(); m_pickBaseSrc.clear(); }
                            QFile::remove(tmp); QFile::remove(tmp0);
                            notifyFinal(j, false); haveJob = false;
                            continue;
                        }
                        // U12：12MP 不在 worker 同时缓存原始全尺寸图（避免 load + 缓存 + detach 双份 48MB）；
                        // <=6MP 才保留复用缓存，让低像素机型的“换LUT不重解码”收益仍存在。
                        if (j.pickSave && (qint64)img.width() * img.height() <= Q_INT64_C(6000000)) {
                            m_pickBase = img; m_pickBaseSrc = j.src; m_pickBaseStamp = inputStamp; GLOG(QString("LUTPICK full-size source cached id=%1 (%2x%3)").arg(j.jobId).arg(img.width()).arg(img.height()));
                        } else if (j.pickSave) {
                            m_pickBase = QImage(); m_pickBaseSrc.clear();
                            GLOG(QString("LUTPICK source cache bypassed for memory id=%1 (%2x%3)").arg(j.jobId).arg(img.width()).arg(img.height()));
                        }
                    }
                    if ((qint64)img.width() * img.height() > kLutMaxPixels) {   // 复用缓存也做同一实测闸
                        GLOG(QString("JOB FINAL REJECTED actual decode %1x%2 limit=%3 id=%4").arg(img.width()).arg(img.height()).arg(kLutMaxPixels).arg(j.jobId));
                        QFile::remove(tmp); QFile::remove(tmp0); notifyFinal(j, false); haveJob = false; continue;
                    }
                    j.lut.applyAbortable(img);
                    if (g_jobAbort || !lutGateAllows(j.jobId)) { QFile::remove(tmp); QFile::remove(tmp0); continue; }
                    // 在底图共享前完成相机调节，避免 0 档大图因写时复制额外分配一整帧。
                    if (j.adjSat != 0 || j.adjContrast != 0 || j.adjBright != 0) { applyImageAdjustOnly(img, j.adjSat, j.adjContrast, j.adjBright); GLOG(QString("JOB FINAL software adjust sat=%1 contrast=%2 bright=%3 post-LUT").arg(j.adjSat).arg(j.adjContrast).arg(j.adjBright)); }
                    if (g_jobAbort || !lutGateAllows(j.jobId)) continue;
                    if (!j.pickSave) {
                        m_devBaseStamp = inputStamp; m_devBaseFilter = j.lut;
                        m_devBaseSat = j.adjSat; m_devBaseContrast = j.adjContrast; m_devBaseBright = j.adjBright;
                        m_devBase = img; m_devBaseSrc = j.src; m_devBaseLut = j.lut.path();
                        GLOG(QString("DEV full-size LUT base cached id=%1 (%2x%3)").arg(j.jobId).arg(img.width()).arg(img.height()));
                        callOwner("lutStage", Q_ARG(QString, j.src), Q_ARG(int, 98), Q_ARG(int, j.jobId));
                    }
                    (void)pickReused;
                }
                int exifO = 1;   // 原片方向，写入成片 EXIF（不转像素）
                QByteArray exifSeg = jpegExifSegmentFromFile(j.src, &exifO);   // 原片完整Exif，套LUT后原样保留（含方向）
                // 同版修订：在LUT作业准备EXIF段时注入名称备注（只改小段；之后随exifSeg一次性随成片写入，不再追加已编码JPEG）
                if (!j.lut.name().trimmed().isEmpty()) {
                    QByteArray noted;
                    if (jpegMakeExifLutNoteSegment(exifSeg, exifO, j.lut.name(), &noted)) exifSeg = noted;
                    else GLOG(QString("LUT note EXIF prepare failed, save continues without note: %1").arg(j.lut.name()));
                }
                if (g_jobAbort || !lutGateAllows(j.jobId)) { QFile::remove(tmp); QFile::remove(tmp0); continue; }
                if (!j.pickSave && !j.pickPrep) m_detail.publish(j.src, j.jobId, 0, exifO, img);
                GLOG(reusedBase ? "JOB FINAL lut done (reused cached base)" : "JOB FINAL lut done");
                const bool skipNr0 = (m_skipNr0.fetchAndAddOrdered(0) != 0);   // 2026-12-23：确认离开时.nr0不再需要
                if (j.nr != 0 && j.wantNr0 && skipNr0) {
                    GLOG("NR0 backup skipped: user confirmed leaving (pre-NR save no longer needed)");
                } else if (j.nr != 0 && j.wantNr0) {   // r78：NR 之前的 0 档结果（LUT 后）存一份 .nr0（0 档定稿被中止也能恢复）
                    bool ok0 = saveJpegWithExif(img, tmp0, j.quality, exifSeg, exifO, j.jobId);
                    if (!ok0) GLOG("NR0 save FAILED");
                    if (inputStamp != lutInputStamp(j.src)) {
                        QFile::remove(tmp); QFile::remove(tmp0); notifyFinal(j, false); haveJob = false; continue;
                    }
                    const int c0 = ok0 ? lutGateCommit(j.jobId, tmp0, nr0) : -1;   // r88：临时文件写完才原子提交
                    if (c0 != 1) QFile::remove(tmp0);
                    GLOG(QString("NR0 backup (pre-NR stage) ok=%1%2").arg(c0 == 1 ? 1 : 0).arg(c0 == 0 ? QString(" (aborted)") : QString("")));
                    if (c0 == 1) callOwner("lutStage", Q_ARG(QString, j.src), Q_ARG(int, 99), Q_ARG(int, j.jobId));   // 提前通知主线程：pre-NR .nr0 已可用来保存0档，不必等剩余NR/成片保存
                    if (c0 == 0) { QFile::remove(tmp); continue; }   // 闸门已撤销 = 本 job 作废，别再往下算
                }
                bool nrOk = true;
                const quint32 nrSeed = nrSeedFor(j.src, j.nr);
                if (j.nr != 0) nrOk = nrApply(img, j.nr, 0, j.quality, nrSeed, j.grainEnabled);   // U30：按源路径+档位固定 seed；成片颗粒按实际宽度+JPEG质量自适应
                if (g_jobAbort || !lutGateAllows(j.jobId)) { QFile::remove(tmp); continue; }
                if (!nrOk) {   // 审计修复：非中止的 nrApply=false 多为预检跳过（例如低内存下预检余量不足）或分配失败；img 仍是完整 LUT 图 → 明确降级保存 LUT-only，不再让整张成片失败。
                    GLOG("JOB FINAL NR skipped/failed (non-abort) -> save LUT-only output without texture adjustment");
                } else {
                    if (j.nr && !j.pickSave && !j.pickPrep) m_detail.publish(j.src, j.jobId, j.nr, exifO, img);
                    GLOG("JOB FINAL nr done");
                }
                const qint64 tSave0 = QDateTime::currentMSecsSinceEpoch();   // r103：分段计时（「保存很久」到底慢在哪）
                ok = saveJpegWithExif(img, tmp, j.quality, exifSeg, exifO, j.jobId);   // 完整EXIF随成片一次写入（LUT备注已在exifSeg中注入，不追加已编码JPEG）
                if (!ok) QFile::remove(tmp);
                const qint64 tSave1 = QDateTime::currentMSecsSinceEpoch();
                GLOG(QString("JOB FINAL img.save %1ms ok=%2").arg(tSave1 - tSave0).arg(ok ? 1 : 0));
                // nr==0 的定稿本身就是 nr0：worker 内复制到 .nr0（不再让主线程 QFile::copy 冻结 UI）。
                if (ok && j.nr == 0 && j.wantNr0 && m_skipNr0.fetchAndAddOrdered(0) != 0) {
                    GLOG("NR0 backup skipped: user confirmed leaving (nr0 copy no longer needed)");
                } else if (ok && j.nr == 0 && j.wantNr0) {
                    QFile::remove(tmp0);
                    bool ok0 = copyDevBackup(tmp, tmp0, j.jobId, m_skipNr0);
                    if (ok0) {   // 审计修复：复制出的 .nr0 也 flush/fsync/error/size 后再提交
                        ok0 = flushAndSyncExistingFile(tmp0) && QFileInfo(tmp0).size() == QFileInfo(tmp).size();
                        if (!ok0) { QFile::remove(tmp0); GLOG("NR0 backup FAILED sync/size verify (nr=0 worker copy)"); }
                    }
                    if (ok0) {
                        if (inputStamp != lutInputStamp(j.src)) {
                            QFile::remove(tmp); QFile::remove(tmp0); notifyFinal(j, false); haveJob = false; continue;
                        }
                        const int c0 = lutGateCommit(j.jobId, tmp0, nr0);
                        if (c0 == 0) { QFile::remove(tmp0); QFile::remove(tmp); continue; }   // 闸门撤销 → 整个 job 不再提交
                        if (c0 < 0) { ok0 = false; QFile::remove(tmp0); }
                    }
                    GLOG(QString("NR0 backup (nr=0 worker copy) ok=%1").arg(ok0 ? 1 : 0));
                }
                if (g_jobAbort || !lutGateAllows(j.jobId)) { QFile::remove(tmp); continue; }
                if (ok) {
                    if (inputStamp != lutInputStamp(j.src)) {
                        QFile::remove(tmp); QFile::remove(tmp0); notifyFinal(j, false); haveJob = false; continue;
                    }
                    const int c = lutGateCommit(j.jobId, tmp, j.dst);
                    if (c == 0) { GLOG(QString("JOB FINAL commit skipped (stale) id=%1").arg(j.jobId)); QFile::remove(tmp); continue; }   // 被新任务/清理作废：不回调、不覆盖
                    if (c < 0) ok = false;                          // rename 失败：只丢本 job 的临时文件
                }
                GLOG(QString("JOB FINAL save done ok=%1 (save %2ms, commit %3ms)").arg(ok ? 1 : 0).arg(tSave1 - tSave0).arg(QDateTime::currentMSecsSinceEpoch() - tSave1));
                m_detail.trim();
                notifyFinal(j, ok, ok && !nrOk); haveJob = false;
                GLOG(QString("JOB FINAL lutDone posted id=%1").arg(j.jobId));   // r103：验证「save done 之后还有没有投递」
                continue;
            }

            // ============ r28：快速预览管线（800 宽小图 → 预览上屏即解锁） ============
            QSize os;
            // r45：nr==0 的首次预览直接缩到 480 显示宽（原来 800 宽做 LUT 再缩 → 白做一倍像素的 LUT/缩放）
#ifdef PCAM_TARGET_N8
            const int prevW = 480;   // 2026-12-26 N8性能：按实际480×360图区解码/预览，减少解码、LUT、NR、缩放像素量
#else
            const int prevW = 820;   // 2026-12-23：预览解码统一820宽，配合460高显示框
#endif
            const qint64 tpv0 = QDateTime::currentMSecsSinceEpoch();
            QString pvMode;
            QImage pv = pcamPreviewDecode(j.src, prevW, &os, j.data, &pvMode);   // j.data 非空=用内存缓冲（还没写盘）
            const qint64 tpv1 = QDateTime::currentMSecsSinceEpoch();
            if (pv.isNull()) {
                callOwner("lutDone", Q_ARG(QString, j.src), Q_ARG(QString, j.dst), Q_ARG(bool, false), Q_ARG(int, j.jobId), Q_ARG(bool, false)); haveJob = false;
                continue;
            }
            const int fullW = (os.isValid() && os.width() > 0) ? os.width() : pv.width();
            GLOG(QString("JOB preview decoded %1x%2 (full %3) id=%4 decode=%5ms mode=%6").arg(pv.width()).arg(pv.height()).arg(fullW).arg(j.jobId).arg(tpv1 - tpv0).arg(pvMode));
            QImage pvBase = pv.scaled(kDevPreviewFit.width(), kDevPreviewFit.height(), Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
            QImage pvNeg = pvBase.copy();
            for (int y = 0; y < pvNeg.height(); y++) {
                QRgb *line = (QRgb *)pvNeg.scanLine(y);
                for (int x = 0; x < pvNeg.width(); x++) {
                    const QRgb px = line[x];
                    line[x] = qRgb(255 - qRed(px), 255 - qGreen(px), 255 - qBlue(px)) | (px & 0xff000000);
                }
            }
            if (pvBase.isNull() || pvNeg.isNull() ||
                !sendPreviews(j.src, pvBase, pvNeg, pvNeg, j.jobId) ||
                !callOwner("lutStage", Q_ARG(QString, j.src), Q_ARG(int, 1), Q_ARG(int, j.jobId))) {
                callOwner("lutDone", Q_ARG(QString, j.src), Q_ARG(QString, j.dst), Q_ARG(bool, false), Q_ARG(int, j.jobId), Q_ARG(bool, false));
                haveJob=false; continue;
            }
            QImage pvGraded = pv;
            pv = QImage();   // LUT 原地写，释放最后一个不再读取的预览别名
            j.lut.applyAbortable(pvGraded);
            if (j.adjSat != 0 || j.adjContrast != 0 || j.adjBright != 0) applyImageAdjustOnly(pvGraded, j.adjSat, j.adjContrast, j.adjBright);
            if (j.nr != 0) nrApply(pvGraded, j.nr, fullW, j.quality, nrSeedFor(j.src, j.nr), j.grainEnabled);   // U30：预览/成片共享同一确定性 seed；空间尺度仍按显示比例缩放
            QImage pvGradedD = pvGraded.scaled(kDevPreviewFit.width(), kDevPreviewFit.height(), Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
            if (pvGradedD.isNull() || !sendPreviews(j.src, pvBase, pvNeg, pvGradedD, j.jobId)) {
                callOwner("lutDone", Q_ARG(QString, j.src), Q_ARG(QString, j.dst), Q_ARG(bool, false), Q_ARG(int, j.jobId), Q_ARG(bool, false));
                haveJob=false; continue;
            }
            haveJob=false;
            GLOG("JOB preview graded done");
            } catch (...) {
                if (lockHeld) { lockHeld = false; m_mutex.unlock(); }   // 先释放锁/复位 busy，再写日志，防 OOM 二次抛出时仍持锁/线程死亡卡死主线程
                { QMutexLocker lk(&m_mutex); m_busy = false; }
                try { GLOG("LutWorker exception caught (per-job cleanup, terminal callback, continue)"); } catch (...) {}
                if (haveJob) {   // 审计修复：异常不能让 prep/final 静默消失（否则 pick 保存要等 90s / 预览永久转圈）
                    try {
                        const QString etmp = j.dst + QString(".tmp%1").arg(j.jobId);
                        const QString etmp0 = j.dst + QString(".nr0.tmp%1").arg(j.jobId);
                        if (j.finalStep && !j.dst.isEmpty()) { QFile::remove(etmp); QFile::remove(etmp0); }
                        if (j.finalStep) notifyFinal(j, false);
                        else callOwner("lutDone", Q_ARG(QString, j.src), Q_ARG(QString, j.dst), Q_ARG(bool, false), Q_ARG(int, j.jobId), Q_ARG(bool, false));
                        try { GLOG(QString("LutWorker exception terminal callback posted id=%1 final=%2").arg(j.jobId).arg(j.finalStep ? 1 : 0)); } catch (...) {}
                    } catch (...) { try { GLOG("LutWorker exception terminal callback FAILED"); } catch (...) {} }
                }
            }
        }
    }
private:
    QPointer<QObject> m_owner;   // r101：QPointer → 窗口销毁后自动变空，detach 后 invokeMethod 判空跳过
    QMutex m_ownerMutex;         // v1.22 r120 修订：保护 m_owner（worker 读写 vs detachOwner）
    QMutex m_mutex;
    QWaitCondition m_cond;
    QList<Job> m_queue;
    bool m_quit;
    bool m_draining;              // U1：析构排空，不再接收新 job，但不中止在跑 final/保留末个 final
    volatile bool m_busy;
    QImage m_devBase;         // 2026-12-23：全尺寸、已套LUT的底图（同一会话NR改动复用；仅worker线程读写）
    QString m_devBaseSrc;     // 该底图对应的原片路径
    QString m_devBaseStamp;
    Lut m_devBaseFilter;     // 隐式共享，持有原表使同路径重载后的 dataKey 不会被误认
    int m_devBaseSat, m_devBaseContrast, m_devBaseBright;
    QString m_devBaseLut;     // 该底图对应的LUT名（冲洗会话内不变）
    bool m_clearDevBase;      // 主线程请求离开/换图后释放底图（mutex保护）
};

