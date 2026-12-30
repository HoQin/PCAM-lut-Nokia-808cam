// Build one optional row per tick, exclusively on the idle LUT list.
void PCamWindow::onLutWarmTick()
{
    if (m_lq.pending()) return;
    if (!m_lutPickPath.isEmpty() || m_lutPickSaving) { m_lutWarmT->stop(); return; }   // beta：择图套色期间停止预热
    // 2026-12-25：主界面取景期间绝不构建行位图——首次中文字形栅格化每行可达数百毫秒，会让启动后前几秒显著掉帧。
    // 只在 LUT 静态页空闲时继续预热；首进 LUT 页可见行由 drawLuts 懒建 + onLutBuildTick 补建。
    if (!m_fg || m_surf != SLut) { if (m_lutWarmT) m_lutWarmT->stop(); return; }   // 2026-12-25：只在LUT静态页运行，离页/后台即停，不再常驻主界面200ms唤醒
    if (m_ui.travel) return; // The moving page already has its own snapshot.
    if (m_camState != CamEngine::Ready) return;
    if (m_devPending) return;
    if (startClock && startClock->elapsed() < 3000) return;
    if (m_pressId != 0 || m_touchScr || m_drag || (m_kinSurf==2 && m_kinT->isActive()) || m_zoomSwApp || m_zoomSwPending || m_zoomT->isActive() || m_af == 1) return;   // 取景滑动/变焦/对焦时绝不后台建行，免得抢CPU卡画面
    const int n = m_lutVis.size();
    if (n <= 0) return;
    const int cap = qMin(n, 36);
    { static bool warmLogged = false; if (!warmLogged) { warmLogged = true; GLOG(QString("LUT prewarm start (%1 of %2 rows)").arg(cap).arg(n)); } }   // r70：预热只做前 36 行（不足 36 就全建），其余留给页面内懒建
    if (m_lutRows.size() != n) {
        const int k = m_lutVis.indexOf(m_lutSel);
        const int selKey = (m_lutOn && m_lutSel >= 0 && k >= 0) ? k : -1;
        m_lutRows.clear(); m_lutRows.resize(n); m_lutRowsSel = selKey;
    }
    for (int j = 0; j < cap; j++) {
        if (m_lutRows[j].isNull()) {
            const int vh=portrait()?288:308;
            const int top=qBound(0,m_lutScroll,qMax(0,n*36-vh));
            if ((j*36>=top+vh || (j+1)*36<=top) && deferOptionalWork(false)) return;
            m_lutRows[j] = lutRowImage(m_lutVis[j], m_lutFiles, m_lutOn, m_lutSel, m_lutPins.contains(m_lutFiles[m_lutVis[j]]));
            return;
        }
    }
    m_lutWarmT->stop();
    GLOG(QString("LUT prewarm done (%1 of %2 rows)").arg(cap).arg(n));
}

void PCamWindow::onLutBuildTick()
{
    if (!m_fg || m_surf != SLut) { m_lutBuildT->stop(); return; }
    if (m_ui.travel) return; // The moving page already has its own snapshot.
    if (m_touchScr || m_drag || (m_kinSurf == 2 && m_kinT->isActive()) || m_pressId) return;   // 2026-12-24 性能：滚动/触摸期间不后台补行，停手后自然恢复
    const int n = m_lutVis.size();
    if (m_lutRows.size() != n) { m_lutBuildT->stop(); return; }
    const int ih=36, vh=portrait()?288:308;
    const int scroll=qBound(0,m_lutScroll,qMax(0,n*ih-vh));
    const int end=qMin(n,(scroll+vh+ih-1)/ih);
    for (int j=scroll/ih;j<end;++j) {
        if (m_lutRows[j].isNull()) { update(); return; }   // r110：整屏 update
    }
    if (m_lq.pending()) return;   // 等待换表时仍补齐可见行，只暂停屏外预建。
    if (!m_lutPickPath.isEmpty() || m_lutPickSaving) { m_lutBuildT->stop(); GLOG("LUT rows: pick mode -> pause offscreen prebuild"); return; }   // beta：择图/保存中不后台预建不可见行
    int built = 0;
    for (int j = 0; j < n && built < 1; j++) {
        if (m_lutRows[j].isNull()) {
            if (deferOptionalWork(false)) return;
            m_lutRows[j] = lutRowImage(m_lutVis[j], m_lutFiles, m_lutOn, m_lutSel, m_lutPins.contains(m_lutFiles[m_lutVis[j]]));
            built++;
        }
    }
    if (built == 0) { m_lutBuildT->stop(); GLOG("LUT rows: all built (background)"); }
}

void PCamWindow::drawLuts(QPainter &target)
{
    const bool pending = m_lq.pending();
    const bool selected = pending ? m_lq.view == LutQuick::Effect : m_lutOn;
    const int index = pending ? m_lq.index : m_lutSel;
    const bool saving = m_lutPickSaving || m_lq.after == LutQuick::Save;
    const bool lutScrolling = m_touchScr || m_drag || (m_kinSurf == 2 && m_kinT->isActive());   // 2026-12-24：滚动中预览快采，停后平滑
    const bool lutPickBusy = (!m_lutPickPath.isEmpty() || m_lutPickSaving);   // beta：择图/保存中暂停非必要后台行预建；跑马灯不随pickPath冻结（仅保存中冻结）
    const LutPreviewLayout panel(portrait(),lutPreviewSize(m_lutPickBase.size()));
    const QRect pv=panel.photo;
    const QImage &basePreview = m_lutPickPath.isEmpty() ? m_carBase : m_lutPickBase;   // beta：自选图优先作预览底图
    const bool showGraded = selected && m_lutOn && !m_lutGraded.isNull();
    const QImage &disp = showGraded ? m_lutGraded : basePreview;
    // Keep the caption legible over both bright and dark photos. Only shade the text area.
    // beta：有操作提示（已保存/保存失败等）时在同一位置用同一字体参数显示提示，暂时替换LUT名称；5秒后提示消失恢复LUT名。
    const QString originalText=panel.vertical ? U("原图") : U("原生");
    const QString capName = m_lutOn ? m_lut.name() : originalText;
    const QString cap = pending ? (m_langEn ? QString::fromLatin1("Loading LUT...") : U("正在加载 LUT…"))
                                  : (m_lutPickNote.isEmpty() ? capName : m_lutPickNote);
    const bool saveMode = !m_lutPickPath.isEmpty() && selected && (pending || m_lut.isValid());
    const int flags = int(selected) | int(saveMode)*2 | int(saving)*4 | int(m_lutPreview)*8 | int(g_uiEn)*16;
    PcamLutBackdrop::Key state(m_ui.pose,flags,pv,disp.cacheKey(),cap);
    QPainter layer;
    if (!m_lutBackdrop.replay(target,layer,state,m_ui.transform())) {
        QPainter &p=layer.isActive()?layer:target;
        bool complete=true;
        p.fillRect(portrait()?QRect(0,0,360,640):rect(),QColor(0x12,0x12,0x12));
        // 顶栏：左上返回 + 标题居中（与其他二级页面统一）
        header(p, U("LUT · 库"), !saving, true, portrait()?360:640);   // beta：保存中返回键变灰
        // beta：右上角「择图套色 / 保存效果」；有自选图+当前LUT生效时保存，否则去素材库择图
        {
          const QRect tb(portrait()?244:524, 6, 108, 34); plate(p, tb, false, 12);
          // 2026-12-23 11:2x 用户反馈：选中LUT后右上角应直接是“保存效果”，不要在未点击保存时显示“应用中…”；
          // 点击保存后未完成为“保存中…”（m_lutPickSaving），就绪/完成后按原逻辑继续：择图套色留LUT库，择色套图回素材库。
          const QString bt = saving ? U("保存中…") : (saveMode ? U("保存效果") : U("择图套色"));
          txtInkCentered(p, tb, bt, 18, true, saving ? kDim : kCream); }   // 2026-12-23：右上按钮统一加大加粗17px，与冲图右侧按钮风格一致
        // 预览卡和按钮共用逻辑坐标，竖握时整块平移到金线下。
        if (portrait()) {
            p.fillRect(QRect(8,346,344,1),QColor(168,139,49));
            p.save(); p.translate(-285,302);
        }
        p.fillRect(pv, kInk);
        if (!disp.isNull()) {
            // 两态共享同一构图与尺寸，切回原图直接贴缓存。
            const qint64 dk = disp.cacheKey();
            QImage *card = showGraded ? &m_lutPreviewCard : &m_lutCardBase;   // 避免全屏重绘时反复缩放
            qint64 *cardKey = showGraded ? &m_lutPreviewKey : &m_lutBaseCardKey;
            if (card->size() != pv.size() || *cardKey != dk) {
                if (disp.size() == pv.size()) { *card = disp; }
                else { *card = lutPreviewCardFrom(disp); }
                *cardKey = dk;
            }
            complete=!card->isNull();
            p.drawImage(pv.topLeft(), *card);
            p.fillRect(QRect(pv.left() - 1, pv.top() - 1, pv.width() + 2, 1), QColor(255, 255, 255, 100));
            p.fillRect(QRect(pv.left() - 1, pv.bottom() + 1, pv.width() + 2, 1), QColor(255, 255, 255, 100));
            p.fillRect(QRect(pv.left() - 1, pv.top(), 1, pv.height()), QColor(255, 255, 255, 100));
            p.fillRect(QRect(pv.right() + 1, pv.top(), 1, pv.height()), QColor(255, 255, 255, 100));
        }
        drawLutCaption(p,pv,cap);
        const QRect bs=panel.original, bl=panel.toggle;
        if (panel.vertical) {
            drawLutVerticalButton(p,bl,true,m_lutPreview);
            drawLutVerticalButton(p,bs,false,!selected);
            drawLutVerticalHint(p,panel.hint);
        } else {
            if (!selected) plateAmber(p,bs,false,12); else plate(p,bs,false,12);
            txtInkCentered(p,bs,originalText,18,true,selected ? kCream : kInk);
            if (m_lutPreview) plateAmber(p,bl,false,12); else plate(p,bl,false,12);
            txtInkCentered(p,bl,m_lutPreview ? U("取景预览：开") : U("取景预览：关"),18,true,m_lutPreview ? kInk : kCream);
            txt(p,panel.hint,Qt::AlignCenter,U("【注：开启将致界面卡顿】"),12,false,kLav);
        }
        if (portrait()) p.restore();
        if (layer.isActive()) m_lutBackdrop.finish(target,layer,complete);
    }
    // Lists and marquee always remain live. Never cache a touch, a selection
    // highlight, a late row, or a scroll position in the background.
    QPainter &p=target;
    if (portrait()) { p.save(); p.translate(34,0); }
    const int y0 = 52, ih = 36, vh = portrait()?288:308;
    // 左栏：文件夹列表（行预渲染缓存：滚动纯 blit；选中/目录变化才重建）
    const int nFold = m_lutDirs.size() + 1;                     // +1 = 全部
    m_lutFoldScroll = qBound(0, m_lutFoldScroll, qMax(0, nFold * ih - vh));
    if (m_lutFoldRows.size()!=nFold || m_lutFoldRowsSel<0) {
        m_lutFoldRows.clear();
        m_lutFoldRows.resize(nFold);
    } else if (m_lutFoldRowsSel!=m_lutFolderSel) {
        if (m_lutFoldRowsSel<nFold) m_lutFoldRows[m_lutFoldRowsSel]=QImage();
        if (m_lutFolderSel>=0 && m_lutFolderSel<nFold) m_lutFoldRows[m_lutFolderSel]=QImage();
    }
    if (m_lutFoldRowsCount!=m_lutFiles.size()) m_lutFoldRows[0]=QImage();
    m_lutFoldRowsSel=m_lutFolderSel;
    m_lutFoldRowsCount=m_lutFiles.size();
    p.save();
    p.setClipRect(QRect(0, y0, 140, vh));
    const int endFold=qMin(nFold,(m_lutFoldScroll+vh+ih-1)/ih);
    for (int r=m_lutFoldScroll/ih;r<endFold;++r) {
        if (m_lutFoldRows.at(r).isNull()) {
            QString name;
            if (r == 0) name = QString(U("全部:共%1个")).arg(m_lutFiles.size());   // 2026-12-23：计数从标题下移到“全部”右侧
            else name = m_lutDirs[r - 1].isEmpty() ? U("根目录") : m_lutDirs[r - 1];
            const bool on = (r == 0) ? (m_lutFolderSel == 0) : (m_lutFolderSel == r);
            m_lutFoldRows[r]=lutFoldRowImage(name,on);
        }
        const int yy = y0 + r * ih - m_lutFoldScroll;
        p.drawImage(5, yy + 2, m_lutFoldRows[r]);               // 只 blit 缓存行
    }
    p.restore();
    // 右栏：所选文件夹内的 LUT 列表（行预渲染缓存：滚动只做 blit；选中变化只重建 2 行）
    const int nItems = m_lutVis.size();
    m_lutScroll = qBound(0, m_lutScroll, qMax(0, nItems * ih - vh));
    const int k = m_lutVis.indexOf(index);
    const int selKey = (selected && index >= 0 && k >= 0) ? k : -1;   // 选中项跨文件夹不可见时不高亮
    // r62：行位图懒构建 —— 数量变化时只放 nItems 个空占位，画到哪一行才建哪一行；
    // 首进 LUT 页只建可见的 ~9 行（原来一次建 71 行 → RSP 日志实测首开 1017ms）。
    if (m_lutRowsSel!=selKey || m_lutRows.size()!=nItems) m_lutMarq=0;
    if (m_lutRows.size() != nItems) {
        m_lutRows.clear(); m_lutRows.resize(nItems);            // QImage() 空占位
        m_lutRowsSel = selKey;
    } else if (m_lutRowsSel != selKey) {                        // 选中变化 → 新旧两行置空，画到时重建
        if (m_lutRowsSel >= 0 && m_lutRowsSel < nItems) m_lutRows[m_lutRowsSel] = QImage();
        if (selKey >= 0 && selKey < nItems) m_lutRows[selKey] = QImage();
        m_lutRowsSel = selKey;
    }
    p.save();
    p.setClipRect(QRect(140, y0, 152, vh));
    bool anyMarq = false;
    int builtNow = 0;                                         // r62：本次画出来现建的行走数
    const int firstRow=m_lutScroll/ih, endRow=qMin(nItems,(m_lutScroll+vh+ih-1)/ih);
    bool anyVisibleNull=false;
    for (int j=firstRow;j<endRow;++j) {
        const int yy = y0 + j * ih - m_lutScroll;
        if (m_lutRows[j].isNull()) {                          // r62：懒构建这一行；r64：一帧最多现建 2 行（页面先出来，其它下个 tick 再建）
            if (builtNow >= 2) { anyVisibleNull=true; continue; }
            m_lutRows[j] = lutRowImage(m_lutVis[j], m_lutFiles, selected, index, m_lutPins.contains(m_lutFiles[m_lutVis[j]]));
            ++builtNow;
        }
        p.drawImage(143, yy, m_lutRows[j]);                   // 整体左移 3px 后再单独左移 2px（148→143）
        // r48：名字放不下的行 → 横向循环滚动
        const int fi = m_lutVis[j];
        const bool onj = (selected && index == fi);
        if (!onj) continue;   // Only the selected item can need a marquee.
        const QString nm = QFileInfo(m_lutFiles[fi]).completeBaseName();
        if (QFontMetrics(fntForText(13, onj, nm)).width(nm) > 144 - 44) {   // r49：只滚当前选中的长名行
            anyMarq = true;
            drawLutMarquee(p, QRect(143 + 14, yy + 2, 144 - 44, 32), nm, onj, m_lutMarq);
        }
    }
    p.restore();
    if (builtNow) GLOG(QString("LUT rows built lazily: %1 (visible only)").arg(builtNow));   // r62
    {   // r64：还有空行（本帧预算用完的可见行 / 其余行）→ 启动后台补建 timer
        // An active timer finds the remaining offscreen work on its next idle tick.
        bool anyNull=m_lutBuildT->isActive();
        if (!anyVisibleNull && !anyNull && !lutPickBusy && !lutScrolling) {
            for (int j=0;j<nItems;++j) if (m_lutRows[j].isNull()) { anyNull=true; break; }
        }
        // beta：择图/保存优先性能——只补当前可见空行，不提前构建不可见行；无择图时照旧全量预热。
        if (anyVisibleNull || (anyNull && !lutPickBusy)) { if (!m_lutBuildT->isActive()) m_lutBuildT->start(); }
        else if (m_lutBuildT->isActive()) m_lutBuildT->stop();
    }
    if (anyMarq && !m_lutPickSaving) { if (!m_lutMarqT->isActive()) m_lutMarqT->start(); }   // beta修复：自选图浏览LUT时也滚；只在保存中停
    else if (m_lutMarqT->isActive()) m_lutMarqT->stop();
    if (portrait()) p.restore();
}

void PCamWindow::lutsTap(const QPoint &pt)
{
    GLOG(QString("LUT tap %1,%2").arg(pt.x()).arg(pt.y()));
    if (m_lutPickSaving) { GLOG("LUTPICK save busy -> ignore tap"); return; }   // beta：保存中禁止切页/改LUT，防任务与状态竞态
    if (m_lq.after != LutQuick::Show) {
        if (m_lq.after != LutQuick::Save && QRect(0, 0, 80, 44).contains(pt)) {
            cancelLutQuick(); openSurface(SMain);   // 二次返回取消等待，未提交的结果不得在离页后生效。
        }
        return;
    }
    // 双击照片临时对比，不触发右侧或底部按钮。
    const LutPreviewLayout panel(portrait(),lutPreviewSize(m_lutPickBase.size()));
    if (!m_drag && panel.photo.contains(pt)) {
        const qint64 tnow = QDateTime::currentMSecsSinceEpoch();
        const qint64 dt = tnow - m_lutLastTapT;
        // LUT库预览区双击保持原600ms/56px（用户2026-12-23要求回撤本处之前的900/72放宽；不改变LUT双击语义）
        if (m_lutLastTapT > 0 && dt >= 0 && dt <= 600 && (pt - m_lutLastTapPt).manhattanLength() <= 56) {
            m_lutLastTapT = 0;
            if (m_lq.pending()) {
                if (m_lq.view != LutQuick::Native) m_lq.view = m_lq.view == LutQuick::Effect ? LutQuick::Compare : LutQuick::Effect;
                update(); return;
            }
            if (m_lutOn && m_lut.isValid()) {          // 效果 → 原片：记住当前 LUT，显示原样（双击对比是临时的，离页仍恢复旧LUT）
                m_lutPrev = m_lut; m_lutPrevSel = m_lutSel; m_lutPrevPath = m_lutPath; m_lutPrevGraded = m_lutGraded; m_lutPrevValid = true;
                setLut(-1, false); m_lutNativeChosen = false;   // 双击原片是临时对比，不当作“记住原生”
                GLOG(QString("LUT double-tap -> original (remember LUT idx=%1 path=%2)").arg(m_lutPrevSel).arg(m_lutPrevPath));
                return;
            }
            if (m_lutPrevValid && !m_lutNativeChosen) {   // 原片 → 效果：仅临时对比态恢复；主动选原生时不被双击覆盖
                int ri = m_lutPrevSel;
                if (ri < 0 || ri >= m_lutFiles.size() || m_lutFiles[ri] != m_lutPrevPath) ri = m_lutFiles.indexOf(m_lutPrevPath);
                m_lut = m_lutPrev; m_lutOn = true; m_lutSel = (ri >= 0 ? ri : m_lutPrevSel); m_lutPath = m_lutPrevPath; m_lutGraded = m_lutPrevGraded;
                m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear(); m_lutNativeChosen = false;
                m_lutPickNote.clear(); if (m_lutPickNoteT) m_lutPickNoteT->stop();
                if (!m_lutPickSnapValid) scheduleSaveSettings(); dirtyAll();   // U9：择图临时操作不持久化
                GLOG(QString("LUT double-tap -> restored LUT idx=%1 path=%2").arg(m_lutSel).arg(m_lutPath));
                if (m_surf == SLut && !m_lutPickPath.isEmpty() && !m_lutPickSaving && m_lutPickPrepId == 0) scheduleLutPickPrep();   // 2026-12-23视觉优先：恢复LUT只布置静置后Low重试
                return;
            }
            return;
        }
        m_lutLastTapT = tnow; m_lutLastTapPt = pt;
        return;
    } else m_lutLastTapT = 0;
    if (lutHeaderAction(pt)) {                               // beta：右上角「择图套色 / 保存效果」
        if (m_lq.pending()) {
            m_lq.after = !m_lq.source.isEmpty() && m_lq.view == LutQuick::Effect ? LutQuick::Save : LutQuick::Pick;
            update(); return;
        }
        if (!m_lutPickPath.isEmpty() && m_lutOn && m_lut.isValid()) { startLutPickSave(); return; }
        snapshotLutForPick();   // U9：进入择图前捕获原LUT/原生对比记忆，取消/失败可完整恢复
        m_lutPickGallery = true; m_lutPickNote.clear(); if (m_lutPickNoteT) m_lutPickNoteT->stop();   // beta：保留m_lutFromGallery；从选择器取消/确认新图都保持原来源（素材库发起的择色套图全程回素材库；普通LUT库择图仍回主界面）
        m_lutWarmT->stop(); m_lutBuildT->stop(); m_lutMarqT->stop();   // beta：进入择图流程暂停非必要后台任务，性能优先
        GLOG("LUTPICK perf-priority ON: warm/build/marquee timers stopped, gallery pick mode");
        openSurface(SGallery);
        if (m_surf != SGallery) {
            m_lutPickGallery = false;
            if (m_lutPickSnapValid && m_lutPickPath.isEmpty()) restoreLutForPick();   // 审计修复：没进入素材库→撤销快照，正常 LUT 浏览不再被回滚
            if (!m_lutWarmT->isActive()) m_lutWarmT->start();
        }
        return;
    }
    if (QRect(0, 0, 80, 44).contains(pt)) { openSurface(SMain); return; }    // 返回
    const int y0 = 52, ih = 36;
    if (pt.x() >= 140 && pt.x() < 292 && pt.y() >= y0) {
        // 右栏：选择 LUT（选 LUT 后「原生」按钮自动取消高亮）
        const int j = (pt.y() - y0 + m_lutScroll) / ih;
        if (j >= 0 && j < m_lutVis.size()) {
            if (pt.x() >= 143 + 144 - 26) {                    // r47：行最右边的星标区 → 置顶/取消置顶（不改当前选用的 LUT）
                const int fi = m_lutVis[j];
                const QString &lp = m_lutFiles[fi];
                const int pi = m_lutPins.indexOf(lp);
                if (pi >= 0) { m_lutPins.removeAt(pi); GLOG("LUT unpin " + lp); }
                else { m_lutPins.prepend(lp); GLOG("LUT pin " + lp); }
                scheduleSaveSettings();
                m_lutRows.clear(); m_lutRowsSel = -9999;   // r58：置顶状态变了（列表可能同序）→ 强制行重建
                rebuildLutVis();
                dirtyAll();
                return;
            }
            setLut(m_lutVis[j], !m_lutPickSnapValid); return;   // U9 审计修复：择图流程中列表选 LUT 只临时生效，不写设置
        }
        return;
    }
    if (pt.x() >= 5 && pt.x() < 140 && pt.y() >= y0) {
        // 左栏：选择文件夹（0=全部，r-1=目录下标）
        const int row = (pt.y() - y0 + m_lutFoldScroll) / ih;
        if (row == 0) m_lutFolderSel = 0;
        else if (row >= 1 && row - 1 < m_lutDirs.size()) m_lutFolderSel = row;
        rebuildLutVis(); dirtyAll();
        return;
    }
    if (panel.toggleHit.contains(pt)) {
        // r111：只切显示开关（drawLiveFrame 每帧读它）；LUT 页取景器本就 paused → 不需要重开相机
        //       （旧代码 closeEngines+openEngine 白花 ~1.0s，日志实测 1.01-1.04s）
        m_lutPreview = !m_lutPreview; GLOG(QString("LUT preview toggle -> %1").arg(m_lutPreview ? "ON" : "OFF")); scheduleSaveSettings(); dirtyAll();
        return;
    }
    if (panel.originalHit.contains(pt)) {   // 原生↔原生之前所选LUT 循环切换（正常LUT库/择色套图/择图套色共用）
        if (m_lq.pending()) {
            m_lq.view = m_lq.view == LutQuick::Effect ? LutQuick::Native : LutQuick::Effect;
            update(); return;
        }
        if (m_lutOn && m_lut.isValid()) {          // 当前在LUT效果 → 记住它并显示原生（本次选择=原生，退出也保持原生）
            m_lutPrev = m_lut; m_lutPrevSel = m_lutSel; m_lutPrevPath = m_lutPath; m_lutPrevGraded = m_lutGraded; m_lutPrevValid = true;
            setLut(-1, true);   // 立即记住“原生”为上次选择（择图快照有效时saveSettings只落快照原LUT）
            m_lutNativeChosen = true;
            GLOG(QString("LUT native toggle -> original (remember LUT idx=%1 path=%2; persist last choice)").arg(m_lutPrevSel).arg(m_lutPrevPath));
            return;
        }
        if (m_lutPrevValid) {                      // 再点原生 → 恢复原生之前所选LUT（循环）
            int ri = m_lutPrevSel;
            if (ri < 0 || ri >= m_lutFiles.size() || m_lutFiles[ri] != m_lutPrevPath) ri = m_lutFiles.indexOf(m_lutPrevPath);
            m_lut = m_lutPrev; m_lutOn = true; m_lutSel = (ri >= 0 ? ri : m_lutPrevSel); m_lutPath = m_lutPrevPath; m_lutGraded = m_lutPrevGraded;
            m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear(); m_lutNativeChosen = false;
            m_lutPickNote.clear(); if (m_lutPickNoteT) m_lutPickNoteT->stop();
            if (!m_lutPickSnapValid) scheduleSaveSettings(); dirtyAll();
            GLOG(QString("LUT native toggle -> restored LUT idx=%1 path=%2 (persist last choice)").arg(m_lutSel).arg(m_lutPath));
            if (m_surf == SLut && !m_lutPickPath.isEmpty() && !m_lutPickSaving && m_lutPickPrepId == 0) scheduleLutPickPrep();
            return;
        }
        return;                                   // 已是原生且无记忆：无操作
    }
}

