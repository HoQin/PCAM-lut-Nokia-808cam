static int iniInt(QSettings &s, const char *k, int def) { bool ok; int v = s.value(k, def).toInt(&ok); return ok ? v : def; }

void PCamWindow::loadSettings()
{
    QSettings s(HP("E:/Pcam/pcam.ini"), QSettings::IniFormat);
    m_mode = iniInt(s, "mode", 0); if (m_mode != MPhoto && m_mode != MNight) m_mode = MPhoto;   // 旧版 HDR 残留值回落到拍照
    m_flash = iniInt(s, "flash", 0); m_aspect = iniInt(s, "aspect", 0);
    m_timer = iniInt(s, "timer", 0);                        // 延时拍照：0=关 / 3 / 5 / 9 秒
    if (m_timer != 3 && m_timer != 5 && m_timer != 9) m_timer = 0;
    if (m_flash != 0 && m_flash != 1 && m_flash != 2 && m_flash != 8) m_flash = 0;   // 关/自动/开/去红眼
    m_iso = iniInt(s, "iso", 0); m_scene = iniInt(s, "scene", 0); m_ev = iniInt(s, "ev", 0); m_wb = iniInt(s, "wb", 0);
    // 白名单校验：防止被篡改的 pcam.ini 向 ECam 下发非法值
    if (m_ev < -400 || m_ev > 400) m_ev = 0;
    if (m_wb != 0 && m_wb != 1 && m_wb != 2 && m_wb != 4 && m_wb != 8) m_wb = 0;
    if (m_iso < 0 || m_iso > 3200) m_iso = 0;
    if (m_scene != 0 && m_scene != 1 && m_scene != 2) m_scene = 0;
    if (m_aspect != 0 && m_aspect != 1) m_aspect = 0;
    m_focus = iniInt(s, "focus", 0);
    if (m_focus != 0x00 && m_focus != 0x01 && m_focus != 0x20 && m_focus != 0x40) m_focus = 0;   // 仅允许 自动/特写/超焦/无穷远
    m_comp = qBound(0, iniInt(s, "comp", 0), 4);
    m_sat = qBound(-50, iniInt(s, "sat", 0), 50);
    m_contrast = qBound(-50, iniInt(s, "contrast", 0), 50);
    m_bright = qBound(-50, iniInt(s, "bright", 0), 50);
    m_zoomStep = 0;
    m_afLight = iniInt(s, "aflight", 1) != 0;
    m_screenBoost = iniInt(s, "boost", 0) != 0;       // r20：屏幕高亮
    // main already restored the user's switch before starting the log writer.
    // A temporary storage outage must never get persisted as a request to disable logging.
    if (s.contains("logEnabled")) {
        const QString lv = s.value("logEnabled").toString().trimmed();
        if (lv == "0" || lv == "1") m_logEnabled = (lv == "1");
    }
    if (!m_logEnabled) glogSetEnabled(false);
    else if (!glogEnabled()) glogSetEnabled(true);
    m_langEn = iniInt(s, "lang", 0) != 0; g_uiEn = m_langEn;   // 中英切换：启动读取，之后所有 U() 统一翻译
    m_sound = iniInt(s, "shutterSound", 1) != 0 ? 1 : 0;     // v34：设置→快门声开关；新键默认开（旧 sound 键不再影响它）
    m_ui.readMode(iniInt(s, "screenOrientation", 0));
    m_ui.pose=m_ui.requested=m_ui.preferred();
    m_vfHist.enabled = iniInt(s, "viewHistogram", 0) == 1;
    m_grainEnabled = iniInt(s, "grainEnabled", 1) != 0;   // 旧配置保持原正档颗粒，只有明确关闭才跳过
    g_uiTall = portrait();
    m_galleryTarget = qBound(0, iniInt(s, "galleryTarget", 0), 2);
    m_saveLoc = qBound(0, iniInt(s, "saveLoc", 0), 2);          // 0自动 1手机 2储存卡
    m_afSound = qBound(0, iniInt(s, "afSound", 1), 3);   // v15: 0关闭 1低 2中 3高（老INI里1=打开→低）
    m_fileNo = iniInt(s, "fileno", 0);
    // 储存卡盘符（ini 可改；默认 F = 808 的 microSD）。白名单：单个字母且不能是系统盘/回退盘
    m_sdDrive = s.value("sddrive", "F").toString().trimmed().toUpper();
    if (m_sdDrive.size() != 1 || m_sdDrive[0] < 'A' || m_sdDrive[0] > 'Z'
        || m_sdDrive[0] == 'C' || m_sdDrive[0] == 'D' || m_sdDrive[0] == 'E' || m_sdDrive[0] == 'Z')
        m_sdDrive = "F";
    m_lutOn = iniInt(s, "lut", 0) != 0;
    m_lutPreview = iniInt(s, "lutpreview", 1) != 0; m_lutSel = iniInt(s, "lutsel", -1);
    m_lutPins = s.value("lutpins").toStringList();     // r47：置顶(收藏)的 LUT
    m_lutPath = s.value("lutpath").toString();          // r87：选中 LUT 的完整路径（跨重扫保持选择）
    m_jpegQ = iniInt(s, "jpegq", 80);
    if (m_jpegQ != 80 && m_jpegQ != 90 && m_jpegQ != 100) m_jpegQ = 80;
    m_nd = qBound(0, iniInt(s, "nd", 0), 2);
    // r18：记住上次的尺寸选择（"WxH"）；没有存档 → 走软件默认 16:9 8MP（defaultRes）
    m_resChoice = QSize();
    {
        const QString rs = s.value("ressize", "").toString();
        const QStringList ab = rs.split('x');
        if (ab.size() == 2) {
            bool ok1 = false, ok2 = false;
            const int ww = ab[0].toInt(&ok1), hh = ab[1].toInt(&ok2);
            if (ok1 && ok2 && ww > 0 && hh > 0 && (qint64)ww * hh <= 12000000) m_resChoice = QSize(ww, hh);   // 审计修复：旧版ini>12MP显式尺寸不再绕过上限（N8已有n8SizeOk）
        }
    }
    // r18 旧档没有 resauto：有具体 ressize 当作显式选择（保守，不擅自改用户尺寸）；没有存档→自动。
    m_resAuto = !m_resChoice.isValid();
    if (s.contains("resauto")) m_resAuto = iniInt(s, "resauto", m_resAuto ? 1 : 0) != 0;
}

void PCamWindow::saveSettings()
{
    // 2026-12-25：不再在 UI 线程同步 QSettings 写盘——组装完整快照交后台 SettingsWriter；
    // 排空写线程之后（m_exiting）或无写线程时才走同步兜底。
    QHash<QString, QVariant> kv;
    kv.insert("mode", m_mode); kv.insert("flash", m_flash); kv.insert("timer", m_timer); kv.insert("aspect", m_aspect);
    kv.insert("iso", m_iso); kv.insert("scene", m_scene); kv.insert("ev", m_ev); kv.insert("wb", m_wb); kv.insert("focus", m_focus);
    kv.insert("comp", m_comp);
    kv.insert("sat", m_sat); kv.insert("contrast", m_contrast); kv.insert("bright", m_bright);
    kv.insert("sound", m_sound); kv.insert("shutterSound", m_sound);
    kv.insert("galleryTarget", m_galleryTarget); kv.insert("saveLoc", m_saveLoc); kv.insert("afSound", m_afSound);
    kv.insert("aflight", m_afLight ? 1 : 0);
    kv.insert("boost", m_screenBoost ? 1 : 0);
    kv.insert("fileno", m_fileNo);
    // U9 审计修复：择图快照仍有效时，任何 saveSettings（FG0/置顶/预览开关/相机状态等）都只落原 LUT，绝不把临时 LUT 写入 ini。
    const bool lsnap = m_lutPickSnapValid;
    // 双击原片临时对比时若触发saveSettings（置顶/预览开关等），ini仍保存之前选中的LUT，避免异常退出变成持久原生
    const bool tempOriginal = (!lsnap && m_lutPrevValid && !m_lutNativeChosen && !m_lutOn && m_lutPrev.isValid());
    // 2026-12-25：若在“双击临时原片”状态下进入择图（快照本身 on=false/path空，prev才是原持久LUT），
    // FG0/置顶触发的 saveSettings 不能把临时原片写进 ini；对齐 tempOriginal，落快照 prev。
    const bool snapTempOriginal = (lsnap && !m_lutPickSnapOn && m_lutPickSnapPrevValid && !m_lutPickSnapNativeChosen && m_lutPickSnapPrevLut.isValid());
    kv.insert("lut", (lsnap ? (snapTempOriginal ? true : m_lutPickSnapOn) : (tempOriginal ? true : m_lutOn)) ? 1 : 0);
    kv.insert("lutpreview", m_lutPreview ? 1 : 0);
    kv.insert("lutsel", lsnap ? (snapTempOriginal ? m_lutPickSnapPrevSel : m_lutPickSnapSel) : (tempOriginal ? m_lutPrevSel : m_lutSel));
    kv.insert("lutpath", lsnap ? (snapTempOriginal ? m_lutPickSnapPrevPath : m_lutPickSnapPath) : (tempOriginal ? m_lutPrevPath : m_lutPath));
    kv.insert("lutpins", QVariant(m_lutPins));          // r47：置顶(收藏)的 LUT
    kv.insert("jpegq", m_jpegQ);
    kv.insert("nd", m_nd);
    kv.insert("sddrive", m_sdDrive);
    kv.insert("ressize", m_resChoice.isValid() ? QString("%1x%2").arg(m_resChoice.width()).arg(m_resChoice.height()) : QString("auto"));
    kv.insert("resauto", m_resAuto ? 1 : 0);
    kv.insert("logEnabled", m_logEnabled ? 1 : 0);   // 与全部设置同一快照持久化，避免切换时另开QSettings写被覆盖/丢失
    kv.insert("lang", m_langEn ? 1 : 0);
    kv.insert("screenOrientation", m_ui.mode);
    kv.insert("viewHistogram", m_vfHist.enabled ? 1 : 0);
    kv.insert("grainEnabled", m_grainEnabled ? 1 : 0);
    if (m_exiting || !m_settingsWriter) {
        const qint64 t0 = QDateTime::currentMSecsSinceEpoch();
        QSettings s(HP("E:/Pcam/pcam.ini"), QSettings::IniFormat);
        for (QHash<QString, QVariant>::const_iterator it = kv.constBegin(); it != kv.constEnd(); ++it)
            s.setValue(it.key(), it.value());
        s.sync();
        if (s.status() != QSettings::NoError)
            GLOG(QString("SETTINGS sync FAILED status=%1").arg((int)s.status()));
        else GLOG(QString("SETTINGS saved sync keys=%1 ms=%2").arg(kv.size()).arg(QDateTime::currentMSecsSinceEpoch() - t0));
        return;
    }
    m_settingsWriter->submit(kv);
}

// 2026-12-25：LUT 选中/原片切换等高频交互后，延迟 200ms 合并写一次 ini，避免每次 QSettings 同步写卡把响应拖慢。
void PCamWindow::scheduleSaveSettings()
{
    m_savePending = true;
    if (m_saveDelayT) m_saveDelayT->start();
    else { m_savePending = false; saveSettings(); }
}

void PCamWindow::flushPendingSave()
{
    if (!m_savePending) return;
    if (m_saveDelayT) m_saveDelayT->stop();
    m_savePending = false;
    saveSettings();
}

