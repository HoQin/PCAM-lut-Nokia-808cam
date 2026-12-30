// ================================================================ LUT（软件 3D LUT 套色，参考 sony-lut-camera）
// LUT 所属文件夹（相对 luts 根；根目录文件返回空串）
static QString lutFolderOf(const QString &path)
{
    const int i = path.indexOf("luts/", 0, Qt::CaseInsensitive);
    const QString s = (i >= 0) ? path.mid(i + 5) : QFileInfo(path).fileName();
    const int slash = s.lastIndexOf('/');
    return slash > 0 ? s.left(slash) : QString();
}

void PCamWindow::rebuildLutVis()
{
    QVector<int> nv;
    QVector<int> cand;
    if (m_lutFolderSel == 0) {
        for (int i = 0; i < m_lutFiles.size(); i++) cand << i;     // 全部
    } else {
        const QString dir = m_lutDirs.value(m_lutFolderSel - 1);       // 越界安全返回空串
        for (int i = 0; i < m_lutFiles.size(); i++)
            if (lutFolderOf(m_lutFiles[i]) == dir) cand << i;
    }
    // r47：置顶（收藏）项排最前（按 m_lutPins 顺序：最新置顶在最上），其余保持原名称排序
    QVector<bool> used(cand.size(), false);
    for (int pi = 0; pi < m_lutPins.size(); pi++) {
        for (int c = 0; c < cand.size(); c++) {
            if (!used[c] && m_lutFiles[cand[c]] == m_lutPins[pi]) { nv << cand[c]; used[c] = true; }
        }
    }
    for (int c = 0; c < cand.size(); c++) if (!used[c]) nv << cand[c];
    const bool same = (nv == m_lutVis) && (m_lutRows.size() == nv.size());
    m_lutVis = nv;
    m_lutScroll = 0;
    if (!same) { m_lutRows.clear(); m_lutRowsSel = -9999; }   // r58：列表没变（重进 LUT 页）→ 保留行位图缓存，不再重建 71 行
}

void PCamWindow::scanLuts()
{
    // Synchronous compatibility path for a window constructed without main().
    m_catalog.scan(HP("E:/Pcam/luts"));
    applyLutCatalog();
}

void PCamWindow::restoreStartupSnapshot(PcamStartup *job)
{
    // loadSettings() is authoritative. A USB mode change during font
    // registration can change the mounted volume or the selected path.
    if (!job || job->drive!=m_sdDrive) {
        const int swept=devSweepStaleAux(m_sdDrive);
        if (swept>0) GLOG(QString("STARTUP recovered %1").arg(swept));
    }
    if (job) {
        m_carBase=job->base;
        if (job->valid && !job->stopping()) {
            m_catalog.files=job->files; m_catalog.dirs=job->dirs;
            m_catalog.valid=true;
            applyLutCatalog();
        } else {
            // Failed scan: never trust a partial enumeration or stale index.
            m_lutOn=false; m_lutSel=-1;
        }
    } else scanLuts();
    if (m_carBase.isNull()) {
        QImage car(":/car.jpg");
        if (!car.isNull()) m_carBase=car.convertToFormat(QImage::Format_RGB32);
    }
    if (m_lutOn && m_lutSel>=0 && m_lutSel<m_lutFiles.size()) {
        const QString path=m_lutFiles.at(m_lutSel);
        if (job && job->table.isValid() && job->table.path()==path) {
            m_lut=job->table;
            m_lutGraded=job->graded;
            if (!job->card.isNull()) {
                m_lutCardBase=job->card;
                m_lutBaseCardKey=m_carBase.cacheKey();
            }
        } else if ((!job || job->table.path()!=path) && m_lut.load(path)) {
            m_lutGraded=lutGradedCard(m_carBase,m_lut);
        } else {
            m_lutOn=false; m_lutSel=-1; m_lutPath.clear();
        }
    } else m_lutOn=false;
    if (job) job->releaseSnapshot();
}

void PCamWindow::onStartupReady()
{
    PcamStartup *job=m_startup;
    if (!job || m_exiting) return;
    if (!job->settled()) {
        if (job->age.elapsed()>15000 && !job->stopping()) {
            // Stop at a file boundary. Never race an in-flight backup rename.
            GLOG("STARTUP storage timeout, retiring scan");
            job->requestStop();
            if (m_fg) setMsg(U("请重试"));
        }
        m_startupWatch.start(job->stopping() ? 100 : 40);
        return;
    }
    m_startupWatch.stop();
    restoreStartupSnapshot(job);
    m_startup=0;
    GLOG(QString("STARTUP late snapshot ready at %1ms").arg(job->age.elapsed()));
    const bool open=m_startupOpen && m_fg;
    m_startupOpen=false;
    const Surface target=m_startupTarget;
    m_startupTarget=SMain;
    if (open) openEngine();
    if (m_fg && (target==SLut || target==SGallery) && m_startupRevision==m_pages.revision())
        openSurface(target);
    if (m_fg) dirtyAll();
}

void PCamWindow::refreshLutCatalog()
{
    // A cancelled scan may finish after re-entry. Retrying it must not
    // move either column under an active contact or after a resume.
    if (!m_catalog.settled()) {
        m_catalog.cancel(); m_catalogTimer->start(40); return;
    }
    m_catalog.begin(HP("E:/Pcam/luts"),m_pages.revision());
    m_catalogTimer->start(40);
}

void PCamWindow::onLutCatalogTick()
{
    if (m_surf!=SLut || !m_fg) { m_catalog.cancel(); return; }
    if (!m_catalog.settled()) { m_catalogTimer->start(60); return; }
    if (m_catalog.revision!=m_pages.revision()) { refreshLutCatalog(); return; }
    if (!m_catalog.valid || m_catalog.files==m_lutFiles) { m_catalog.clear(); return; }
    // A row must never change owners underneath a finger, inertial list or
    // outstanding selection. The saving path retains its input and output.
    if (m_ui.touch || m_ui.mouse || m_touchScr || m_pressId || m_lq.pending() ||
        m_lutPickSaving || m_kinT->isActive() || m_listTapTimer->isActive() ||
        PcamResources::touching()) { m_catalogTimer->start(100); return; }
    if (!m_lutPath.isEmpty() && !m_catalog.files.contains(m_lutPath) && m_lutPickPrepId>0)
        cancelLutPickPrep();
    applyLutCatalog();
    dirtyAll();
}

void PCamWindow::applyLutCatalog()
{
    if (!m_catalog.valid) return;
    m_lutFiles=m_catalog.files;
    const QStringList dirs=m_catalog.dirs;
    m_catalog.clear();
    m_lutRows.clear(); m_lutRowsSel=-9999; m_lutFoldScroll=0;
    if (dirs != m_lutDirs) { m_lutDirs = dirs; m_lutFolderSel = 0; m_lutFoldRowsSel = -9999; }   // 目录变化：重置选择并失效左栏行缓存
    m_lutFoldScroll = 0;
    // r87：选中按完整路径保持（文件增删/重排后不错位到别的 LUT；找不到宁可关闭）
    const QString keep = !m_lutPath.isEmpty() ? m_lutPath : (m_lutSel >= 0 && m_lutSel < m_lutFiles.size() ? m_lutFiles[m_lutSel] : QString());
    if (keep.isEmpty()) { m_lutSel = -1; }
    else {
        const int at = m_lutFiles.indexOf(keep);
        if (at >= 0) { m_lutSel = at; m_lutPath = keep; }
        else if (m_lutFiles.isEmpty()) { m_lutSel = -1; if (m_lutOn) { GLOG("LUT path unavailable at scan -> turn OFF until volume is back"); m_lutOn = false; m_lutGraded = QImage(); } }   // E: 暂时离线不能伪装“已启用但无效”；路径保留
        else { m_lutSel = -1; m_lutPath.clear(); m_lutOn = false; m_lut = Lut(); m_lutGraded = QImage(); }
    }
    rebuildLutVis();
    GLOG(QString("LUTS %1 found, %2 dirs").arg(m_lutFiles.size()).arg(m_lutDirs.size()));
}

bool PCamWindow::lutApplies() const
{
    if (!m_lutOn || !m_lut.isValid()) return false;
    const QSize s = m_capSizeSnap;
    if (!s.isValid()) return false;
    return (qint64)s.width() * s.height() <= kLutMaxPixels;   // 5/9/12MP 均套用；38MP 不套用（处理过慢）
}

// 2026-12-25：把 LUT 预览底图一次性按预览区 340×222 cover 裁切并平滑缩放。
// 初次载入、换色、高清补图和原生对比共用同一张原片卡，避免先后次序改变颜色。
static QImage lutPreviewCardFrom(const QImage &src)
{
    if (src.isNull()) return QImage();
    const QSize size=lutPreviewSize(src.size());
    if (src.size()==size) return src;
    if (src.height()>src.width())
        return src.scaled(size,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
    const int pw=size.width(), ph=size.height();
    const int iw = src.width(), ihh = src.height();
    int sx = 0, sy = 0, sw = iw, sh = ihh;
    if (iw * ph > ihh * pw) { sw = qMax(1, ihh * pw / ph); sx = (iw - sw) / 2; }
    else { sh = qMax(1, iw * ph / pw); sy = (ihh - sh) / 2; }
    QImage card(pw, ph, QImage::Format_RGB32);
    if (card.isNull()) return QImage();
    QPainter ip(&card);
    ip.setRenderHint(QPainter::SmoothPixmapTransform, true);
    ip.drawImage(QRect(0, 0, pw, ph), src, QRect(sx, sy, sw, sh));
    return card;
}


// 非线性 LUT 和平滑缩放不可交换。先按绘制区域裁切缩放，再从只读原片卡写入独立效果图。
// 只用于 340×222 预览，原生对比仍保留自己的效果图，定稿继续从原文件解码。
QImage PCamWindow::lutGradedCard(const QImage &base, const Lut &lut)
{
    if (base.isNull() || !lut.isValid()) return QImage();
    const QSize size=lutPreviewSize(base.size());
    const qint64 key = base.cacheKey();
    if (m_lutCardBase.size() != size || m_lutBaseCardKey != key) {
        m_lutCardBase = (base.size() == size) ? base : lutPreviewCardFrom(base);
        m_lutBaseCardKey = key;
    }
    if (m_lutCardBase.isNull()) return QImage();
    QImage graded;
    lut.applyInto(m_lutCardBase, graded);
    return graded;
}

// 快选只保存一个待处理目标。UI 不等待读盘，旧任务即使迟到也不能改选择、存图或切页。
void PCamWindow::cancelLutQuick(bool pause)
{
    ++m_lq.serial;
    if (m_lq.job) m_lq.job->requestStop();
    m_lq.after = LutQuick::Show;
    if (!pause) {
        m_lq.index = -1; m_lq.path.clear(); m_lq.source.clear();
        m_lq.view = LutQuick::Effect;
    }
    if (m_lq.watch && !m_lq.job) m_lq.watch->stop();
}

bool PCamWindow::leaveLutQuick(Surface target)
{
    if (!m_lq.pending() || m_surf != SLut || target == SLut) return true;
    if (m_lq.after == LutQuick::Save) return false;
    if (target == SMain && m_lq.source.isEmpty() && !m_lutPickSnapValid && m_fg) {
        m_lq.after = LutQuick::Back; update(); return false;
    }
    cancelLutQuick();   // 择图流程的返回是取消，直接由原有快照恢复。
    return true;
}

void PCamWindow::launchLutQuick()
{
    if (!m_lq.pending() || !m_fg || m_surf != SLut || m_lutPickSaving) return;
    if (!m_lq.watch->isActive()) m_lq.watch->start();
    if (m_lq.job) return;
    const QImage &base = m_lutPickPath.isEmpty() ? m_carBase : m_lutPickBase;
    LutQuickJob *j = 0;
    try {
        j = new LutQuickJob(m_lq.serial, m_lq.path, base);
        if (j) {
            m_lq.job = j;
            if (m_lutBaseCardKey == j->baseKey && m_lutCardBase.size() == lutPreviewSize(base.size())) j->card = m_lutCardBase;
            QHash<QString, LutMemEntry>::const_iterator hit = m_lutMem.constFind(j->path);
            if (hit != m_lutMem.constEnd()) {
                j->lut = hit.value().lut; j->size = hit.value().size; j->mtime = hit.value().mtime;
                if (hit.value().baseKey == j->baseKey) j->graded = hit.value().graded;
            }
            connect(j, SIGNAL(finished()), this, SLOT(onLutQuickTick()), Qt::QueuedConnection);
            j->start(QThread::NormalPriority);
            if (j->isRunning() || j->isFinished()) return;
        }
    } catch (...) {}
    if (j && !j->isRunning()) { m_lq.job = 0; delete j; }
    m_lutMem.clear(); m_lq.recent.clear();
    finishLutQuick(false, false);
}

void PCamWindow::rememberLutQuick(const LutQuickJob &job)
{
    LutMemEntry e;
    e.lut = job.lut; e.size = job.size; e.mtime = job.mtime;
    e.baseKey = job.baseKey; e.graded = job.graded;
    m_lutMem.insert(job.path, e);
    m_lq.recent.removeAll(job.path); m_lq.recent.prepend(job.path);
#ifdef PCAM_TARGET_N8
    const int budget = 6 * 1024 * 1024, cards = 3;
#else
    const int budget = 8 * 1024 * 1024, cards = 4;
#endif
    // 65³ 比 33³ 表大得多，按实际字节逐出旧项，不再到 32 个整批清空。
    int used = 0;
    for (int i = 0; i < m_lq.recent.size(); ++i) {
        LutMemEntry &item = m_lutMem[m_lq.recent.at(i)];
        if (i >= cards) item.graded = QImage();
        const int n = item.lut.size();
        used += n*n*n*6 + item.graded.byteCount();
        if (used > budget || i >= 32) {
            while (m_lq.recent.size() > i) m_lutMem.remove(m_lq.recent.takeLast());
            break;
        }
    }
}

void PCamWindow::onLutQuickTick()
{
    if (m_lq.pending() && m_fg && m_surf == SLut && m_lq.age.elapsed() >= 15000)
        finishLutQuick(false, true);   // 即使 finished 与看护事件同时到达，也不能提交逾期结果
    LutQuickJob *j = m_lq.job;
    // Qt 4 可能先投递 finished 再撤销 isRunning；下轮重试，取消/离页也收回旧任务。
    if (j && sender() == j && j->isRunning()) {
        QTimer::singleShot(1, this, SLOT(onLutQuickTick()));
        return;
    }
    if (j && !j->isRunning()) {
        if (!j->wait(0)) { QTimer::singleShot(10, this, SLOT(onLutQuickTick())); return; }
        m_lq.job = 0;
        if (m_lq.pending() && j->serial == m_lq.serial && m_fg && m_surf == SLut && !m_lutPickSaving) {
            if (m_lq.index >= m_lutFiles.size() || m_lutFiles.at(m_lq.index) != j->path ||
                m_lq.path != j->path || m_lq.source != m_lutPickPath) {
                cancelLutQuick(); update();
            } else if (!j->isFinished() || !j->ok) {
                finishLutQuick(false, false);
            } else {
                try { rememberLutQuick(*j); }
                catch (...) { m_lutMem.clear(); m_lq.recent.clear(); }   // 缓存分配失败不影响本次有效结果
                const QImage &base = m_lutPickPath.isEmpty() ? m_carBase : m_lutPickBase;
                if (base.cacheKey() == j->baseKey) {
                    if (!j->card.isNull()) { m_lutCardBase = j->card; m_lutBaseCardKey = j->baseKey; }
                    if (!m_lutPickPath.isEmpty() && m_lut.dataKey() != j->lut.dataKey() &&
                        (m_lutPickPrepId || m_lutPickPrepReady || !m_lutPickPrepTmp.isEmpty())) cancelLutPickPrep();
                    m_lut = j->lut; m_lutGraded = j->graded;
                    GLOG(QString("LUT quick idx=%1 cached=%2 ms=%3").arg(m_lq.index).arg(j->cached ? 1 : 0).arg(m_lq.age.elapsed()));
                    finishLutQuick(true, false);
                }   // 高清底图刚换入：复用已解析的表，按新底图重新生成效果卡。
            }
        }
        delete j;
    }
    if (!m_lq.pending() || !m_fg || m_surf != SLut || m_lutPickSaving) {
        if (!m_lq.job) m_lq.watch->stop();
        return;
    }
    launchLutQuick();
}

void PCamWindow::syncLutChoice(bool persist)
{
    const bool swA = lutSoftwareAdjust();
    camSend(m_cam, CamEngine::CmdSetImageAdjust, swA ? 0 : m_bright * 2, swA ? 0 : m_contrast * 2, swA ? 0 : m_sat * 2);
    if (persist) scheduleSaveSettings();
    dirtyAll();
}

void PCamWindow::finishLutQuick(bool ok, bool timeout)
{
    const int idx = m_lq.index, after = m_lq.after, view = m_lq.view;
    const QString file = m_lq.path;
    const bool persist = m_lq.persist && !m_lutPickSnapValid;
    cancelLutQuick();
    if (!ok) {
        m_lutMem.remove(file); m_lq.recent.removeAll(file);
        // 择图失败不能让下一次保存误用旧表。普通库单次加载失败保留之前的有效选择。
        if (!m_lutPickPath.isEmpty() || file == m_lutPath) setLut(-1, false);
        m_lutPickNote = timeout ? (m_langEn ? QString::fromLatin1("LUT timeout. Retry") : U("LUT 加载超时，请重试")) : U("LUT 加载失败");
        m_lutPickNoteT->start(5000); dirtyAll(); return;
    }
    // 新表成功提交后才替换对比记忆。失败、取消或切后台时保留原先选择。
    m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear(); m_lutNativeChosen = false;
    m_lutOn = true; m_lutSel = idx; m_lutPath = file;
    m_lutPickNote.clear(); m_lutPickNoteT->stop();
    if (view != LutQuick::Effect) {
        m_lutPrev = m_lut; m_lutPrevSel = idx; m_lutPrevPath = file; m_lutPrevGraded = m_lutGraded; m_lutPrevValid = true;
        m_lutNativeChosen = view == LutQuick::Native;
        m_lut = Lut(); m_lutOn = false; m_lutSel = -1; m_lutPath.clear(); m_lutGraded = QImage();
    }
    syncLutChoice(persist);
    if (after == LutQuick::Back) { openSurface(SMain); return; }
    if (after == LutQuick::Save) { startLutPickSave(); return; }
    if (after == LutQuick::Pick) { lutsTap(QPoint(570, 24)); return; }
    if (!m_lutPickPath.isEmpty() && m_lutOn) scheduleLutPickPrep();
}

void PCamWindow::setLut(int idx, bool persist)
{
    if (m_lutPickSaving) return;
    m_lutPickNote.clear(); m_lutPickNoteT->stop();
    if (idx < 0 || idx >= m_lutFiles.size()) {
        cancelLutQuick();
        if (!m_lutPrevValid) m_lutNativeChosen = false;
        m_lut = Lut(); m_lutOn = false; m_lutSel = -1; m_lutPath.clear(); m_lutGraded = QImage();
        syncLutChoice(persist);
        if (m_surf == SLut && !m_lutPickPath.isEmpty() && !m_lutPrevValid) cancelLutPickPrep();
        return;
    }
    if (m_lq.pending() && m_lq.index == idx && m_lq.path == m_lutFiles.at(idx) && m_lq.source == m_lutPickPath) {
        m_lq.view = LutQuick::Effect; update(); return;
    }
    cancelLutQuick();
    m_lutPickPrepDebounceT->stop();
    if (!m_lutPickPath.isEmpty() && m_lutPickPrepPath != m_lutFiles.at(idx) &&
        (m_lutPickPrepId || m_lutPickPrepReady || !m_lutPickPrepTmp.isEmpty())) cancelLutPickPrep();
    m_lq.index = idx; m_lq.path = m_lutFiles.at(idx); m_lq.source = m_lutPickPath;
    m_lq.persist = persist; m_lq.age.start();
    update(); launchLutQuick();
}

void PCamWindow::applyLutTo(const QString &path)
{
    if (m_surf == SDev && (path != m_devPath || !m_devBusy || !m_devFileReady)) return;
    if (m_surf != SMain && m_surf != SDev) { GLOG(QString("applyLutTo skipped on surf=%1 (protect LUT prep / non-dev page)").arg((int)m_surf)); return; }
    if (m_lutPickPrepId > 0 && !m_lutPickPrepReady) { GLOG("applyLutTo skipped: LUT pick prep active (do not revoke its gate)"); return; }
    if (!m_lut.isValid()) {
        // LUT 在任务提交前被关闭：恢复冲洗界面，避免「正在写入…」永久转圈
        m_devBusy = false; m_devStage = 0; m_anim->stop();
        if (m_surf == SDev) { m_devShowLut = false; dirtyAll(); }
        return;
    }
    const QString gpath = devOutputPath();
    m_devJobId++;
    m_lutWorker->clearQueue();   // r87：队列只保留最新 job（旧 job 回调本就全作废，别再逐个跑）
    m_devJobNr = m_nr;   // r84：记住这个 job 的 nr
    if (!m_lutWorker->submit(m_lut, path, gpath, false, m_jpegQ, m_nr, false, m_devJobId, QByteArray(), false, false, false, m_bright, m_contrast, m_sat, m_grainEnabled)) {
        GLOG(QString("LUT disk preview REJECTED id=%1").arg(m_devJobId));
        if (m_surf == SDev) lutDone(path, gpath, false, m_devJobId, false);
        return;
    }
    GLOG(QString("LUT preview job submitted %1 id=%2").arg(path).arg(m_devJobId));
}

