// 2026-12-23：设置说明文字改为14px并手动换行+额外2px行距，解决过小过挤（中文按字宽逐字换行，保留显式换行）
// Only the final CJK glyph in this 18 px label needs subpixel fitting.
// Keep the full title's ink bounds, normal baseline, original advances and hit box.
static bool drawAfSoundTitle(QPainter &p, const QRect &r, const QString &title, bool selected)
{
    if (g_uiEn || !title.endsWith(QChar(0x97F3))) return false;
    const QFont face=fntForText(18,true,title);
    const QFontMetrics fm(face,p.device());
    const QRect br=fm.tightBoundingRect(title);
    if (br.isEmpty()) return false;
    const QColor color=selected ? kInk : kCream;
    struct Slot { QFont face; QImage glyph; };
    static Slot slotsAf[2];
    Slot &item=slotsAf[selected ? 1 : 0];
    if (item.glyph.isNull() || item.face!=face) {
        QFont large=face;
        large.setPixelSize(72);
        large.setStyleStrategy(QFont::PreferAntialias);
        QImage high(88,96,QImage::Format_ARGB32_Premultiplied);
        if (high.isNull()) return false;
        high.fill(0);
        QPainter hp(&high);
        if (!hp.isActive()) return false;
        hp.setFont(large); hp.setPen(color);
        hp.setRenderHint(QPainter::TextAntialiasing,true);
        // At 18 px the first horizontal falls between rows. Move the
        // supersampled baseline up 2/4 px to keep that stroke on one row.
        hp.drawText(QPoint(8,72-2),title.right(1)); hp.end();
        QImage glyph=high.scaled(22,24,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
        if (glyph.isNull()) return false;
        item.glyph=glyph; item.face=face;
    }
    const QPoint base(r.x()+(r.width()-br.width()+1)/2-br.x(),
                      r.y()+(r.height()-br.height()+1)/2-br.y());
    const QString prefix=title.left(title.size()-1);
    p.save(); p.setFont(face); p.setPen(color);
    uiInk(p,base,prefix);
    p.drawImage(base+QPoint(fm.width(prefix)-2,-18),item.glyph);
    p.restore();
    return true;
}

static void drawSettingsDescWrap(QPainter &p, const QRect &rect, const QString &text, int px, int extraLeading, bool notice = false)
{
    QFont f = fntForText(px, false, text);
    QFontMetrics fm(f, p.device());
    // 2026-12-23：滚动重绘每帧都调用本函数；逐字测量结果按(文字,字号,宽度,行距)缓存，避免滚动时重复排版卡顿
    // Keep the description and the status separate so a visible status never evicts the wrapped description.
    struct Wrap { QString text; int width, size, extra; QFont font; QStringList lines;
        Wrap() : width(-1), size(-1), extra(-1) {} };
    static Wrap cache[2];
    Wrap &part=cache[notice ? 1 : 0];
    QStringList &cLines=part.lines;
    if (part.text!=text || part.width!=rect.width() || part.size!=px || part.extra!=extraLeading || part.font!=f) {
        part.text=text; part.width=rect.width(); part.size=px; part.extra=extraLeading;
        part.font=f; cLines.clear();
        const QStringList paras = text.split(QLatin1Char('\n'));
        for (int pi = 0; pi < paras.size(); ++pi) {
            QString para = paras.at(pi);
            if (notice && fm.width(para)>rect.width()-3) {
                const int file=para.lastIndexOf(QLatin1String("pcam_diag_"));
                if (file>=0 && fm.width(para.left(file+10))<=rect.width()-3) {
                    cLines<<para.left(file+10); para=para.mid(file+10);
                }
            }
            QString line;
            for (int i = 0; i < para.size(); ++i) {
                const QString cand = line + para.at(i);
                if (!line.isEmpty() && fm.width(cand) > rect.width()) {
                    int cut=g_uiEn ? cand.lastIndexOf(QLatin1Char(' ')) : -1;
                    if (cut>0) { cLines<<cand.left(cut); line=cand.mid(cut+1); }
                    else { cLines<<line; line=QString(para.at(i)); }
                }
                else line = cand;
            }
            if (!line.isEmpty()) cLines << line;
            if (para.isEmpty()) cLines << QString();
        }
    }
    p.save(); p.setFont(f); p.setPen(notice ? kYellow : kCream); p.setClipRect(rect, Qt::IntersectClip);
    int y = rect.top();
    const int lh = fm.height() + extraLeading;
    for (int i = 0; i < cLines.size(); ++i) {
        if (!cLines.at(i).isEmpty()) uiInk(p,QPoint(rect.left(), y + fm.ascent()), cLines.at(i));
        y += lh;
        if (y > rect.bottom()) break;
    }
    p.restore();
}

void PCamWindow::drawSettings(QPainter &p)
{
    // 左列滚动只重画一个连续矩形；其它区域有脏区时仍走完整路径。
    const bool leftOnly = p.hasClipping() && settingsScrollRect(portrait()).contains(p.clipRegion().boundingRect());
    p.fillRect(portrait()?QRect(0,0,360,640):rect(), QColor(0x12, 0x12, 0x12));
    if (!leftOnly) header(p, U("设置"),true,true,portrait()?360:640);
    const int step = kSetIH + kSetGap;
    const int yy0 = kSetY0 - m_setScroll;   // v18：滚动偏移
    p.save(); p.setClipRect(QRect(0, 50, 360, portrait() ? 590 : 310), Qt::IntersectClip);
    // 左列：设置项（r2：列宽缩短 2/5 = 126，与右列拉开层级）——2026-12-24：11行预渲染到缓存图，滚动仅贴图
    const int leftH = SetCount * step;
    const bool rebuild=m_setLeftCache.size()!=QSize(140,leftH);
    if (rebuild || m_setLeftSel!=m_setSel) {
        if (rebuild) {
            m_setLeftCache = QImage(140, leftH, QImage::Format_ARGB32_Premultiplied);
            m_setLeftCache.fill(0);
        }
        QPainter sp(&m_setLeftCache);
        for (int i = 0; i < SetCount; i++) {
            if (!rebuild) {
                if (i!=m_setLeftSel && i!=m_setSel) continue;
                // Clear antialiased edges before recolouring either of the two changed rows.
                sp.setCompositionMode(QPainter::CompositionMode_Source);
                sp.fillRect(QRect(0,i*step,140,step),Qt::transparent);
                sp.setCompositionMode(QPainter::CompositionMode_SourceOver);
            }
            const QRect r(12, i * step, 126, kSetIH);   // 2026-12-24：离屏幕边缘留12px空隙
            const bool cur = (i == m_setSel);
            if (cur) plateAmber(sp, r, false, 16, kYellow); else plate(sp, r, false, 16, kYellow);
            const QString label=U(kSetNames[i]);
            if (i!=SetAfSound || !drawAfSoundTitle(sp,r,label,cur))
                txtInkCentered(sp,r,label,18,true,cur?kInk:kCream);
        }
        m_setLeftSel = m_setSel;
    }
    p.drawImage(QPoint(0, yy0), m_setLeftCache);
    if (leftOnly) { p.restore(); return; }
    // 第二列：当前设置项的选项 / 开关 / 操作按钮（r3：选项统一灰底无描边；文字左对齐，选中文字金色 +
    // 按钮右侧纯扁平圆点（选中金 / 未选灰））
    const int x2 = 148, w2 = 200;
    int optionRows = 1;
    if (m_setSel < 0) { /* r97：未选择设置项 → 右列留空 */ }
    else if (m_setSel == SetDiag) {
        const QRect r(x2, kSetY0, w2, kSetIH);
        plateFlat(p, r, false);
        txtInkCentered(p, r, U("导出日志"), 15, false, kCream);
    } else {
        QStringList lab; int sel = -1;
        switch (m_setSel) {
        case SetMode: lab << U("拍照") << U("夜景"); sel = m_mode; break;
        case SetAfLight: lab << U("打开") << U("关闭"); sel = m_afLight ? 0 : 1; break;
        case SetComp: lab << U("无") << U("井字") << U("螺旋") << U("黄金") << U("十字"); sel = m_comp; break;
        case SetDelay: {
            static const int tv[4] = { 0, 3, 5, 9 };
            lab << U("关闭") << U("3 秒") << U("5 秒") << U("9 秒");
            sel = 0;
            for (int k = 0; k < 4; k++) if (m_timer == tv[k]) sel = k;
            break;
        }
        case SetBoost: lab << U("打开") << U("关闭"); sel = m_screenBoost ? 0 : 1; break;
        case SetOrientation: lab << U("自动方向") << U("横屏锁定") << U("竖屏锁定"); sel = m_ui.mode; break;
        case SetHistogram: lab << U("打开") << U("关闭"); sel = m_vfHist.enabled ? 0 : 1; break;
        case SetGrain: lab << U("打开") << U("关闭"); sel = m_grainEnabled ? 0 : 1; break;
        case SetGallery: lab << U("内置素材库") << U("系统多媒体资料") << U("最新拍摄"); sel = m_galleryTarget; break;
        case SetSaveLoc: lab << U("自动判断") << U("手机内存") << U("储存卡"); sel = m_saveLoc; break;
        case SetAfSound: lab << U("关闭") << U("低") << U("中") << U("高"); sel = m_afSound; break;
        case SetShutterSound: lab << U("打开") << U("关闭"); sel = m_sound ? 0 : 1; break;
        case SetLang: lab << U("中文") << U("English"); sel = m_langEn ? 1 : 0; break;
        case SetLog: lab << U("启用") << U("关闭"); sel = m_logEnabled ? 0 : 1; break;
        }
        optionRows=lab.size();
        for (int i = 0; i < lab.size(); i++) {
            const QRect r(x2, kSetY0 + i * step, w2, kSetIH);
            plateFlat(p, r, false);                       // 统一深灰底块（无描边）
            const bool cur = (i == sel);
            txtInkLeftVCentered(p, QRect(r.left() + 16, r.top(), r.width() - 60, r.height()),
                lab[i], 16, true, cur ? kYellow : kCream);
            p.save();
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setPen(Qt::NoPen);
            p.setBrush(cur ? QColor(0xD4, 0xAF, 0x37) : QColor(0x66, 0x66, 0x66));
            p.drawEllipse(QPointF(r.right() - 22, r.center().y()), 7.0, 7.0);
            p.restore();
        }
    }
    p.restore();

    // 最右：当前设置项的说明文字（r97：m_setSel==-1（尚未选择）时不画，也别越界读 kSetDesc[-1]）
    const bool saveError = m_settingsWriter && m_settingsWriter->failed();
    const QString note = saveError && m_setSel != SetDiag
        ? (m_langEn ? QString::fromLatin1("Settings not saved. Check E:") : U("设置未保存，请检查 E 盘"))
        : m_setNote;
    if (m_setSel >= 0) {
        const int infoY=kSetY0+optionRows*step+8;
        txt(p, (portrait()?QRect(x2+4,infoY,w2-4,24):QRect(366, 54, 266, 24)), Qt::AlignLeft | Qt::AlignVCenter, U("说明"), 15, true, kYellow);
        const QRect descR=portrait()?QRect(x2+4,infoY+29,w2-4,(note.isEmpty()?632:498)-infoY-29):QRect(366, 82, 266, note.isEmpty() ? 256 : 170);
        drawSettingsDescWrap(p, descR, U(kSetDesc[m_setSel]), 14, 2);   // 13px cramped -> 14px +2px行距
    }
    if (!note.isEmpty()) {
        const QRect box=portrait()?QRect(x2+4,502,w2-4,130):QRect(366,252,266,96);
        drawSettingsDescWrap(p,box,note,13,2,true);
    }
}

void PCamWindow::settingsTap(const QPoint &pt)
{
    GLOG(QString("SET tap %1,%2 sel=%3").arg(pt.x()).arg(pt.y()).arg(m_setSel));
    if (settingsBackHit(pt)) { openSurface(SMain); return; }
    const int step = kSetIH + kSetGap;
    const int yy = pt.y() + m_setScroll;   // v23：左列用滚动后的内容坐标；右列选项固定用屏幕坐标
    if (pt.y() >= 50 && pt.x() >= 0 && pt.x() < 140 && yy >= kSetY0-kSetGap/2) {
        const int row=(yy-kSetY0+kSetGap/2)/step;
        const int top=kSetY0+row*step-m_setScroll;
        if (row>=0 && row<SetCount && top+kSetIH>50 && top<(portrait()?640:360)) {
            if (row!=m_setSel) { m_setSel=row; m_setNote.clear(); dirtyAll(); }
        }
        return;
    }
    if (pt.x() >= 148 && pt.x() < 348 && pt.y() >= kSetY0-2) {
        // Keep a neutral strip between options. Logging, storage and
        // export retain the exact painted row, including both edges.
        const int pad=(m_setSel==SetLog || m_setSel==SetSaveLoc || m_setSel==SetDiag)?0:2;
        const int y=pt.y()-kSetY0+pad;
        if (y<0 || y%step>=kSetIH+2*pad) {
            GLOG(QString("SET gap sel=%1 y=%2").arg(m_setSel).arg(pt.y())); return;
        }
        const int row=y/step;
        switch (m_setSel) {
        case SetMode:
            if (row >= 0 && row < 2 && row != m_mode) setMode(row);   // 切模式后留在设置页
            return;
        case SetAfLight:
            if (row == 0 || row == 1) {
                const bool on = (row == 0);
                if (on != m_afLight) {
                    m_afLight = on;
                    camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired());
                    saveSettings();
                    dirtyAll();
                }
            }
            return;
        case SetComp:
            if (row >= 0 && row < 5 && row != m_comp) { m_comp = row; saveSettings(); dirtyAll(); }
            return;
        case SetDelay: {
            static const int tv[4] = { 0, 3, 5, 9 };
            if (row >= 0 && row < 4) { m_timer = tv[row]; saveSettings(); dirtyAll(); }
            return;
        }
        case SetBoost:
            if (row == 0 || row == 1) {
                const bool on = (row == 0);
                if (on != m_screenBoost) { m_screenBoost = on; saveSettings(); applyScreenBoost(); dirtyAll(); }
            }
            return;
        case SetOrientation:
            if (row>=0 && row<3 && row!=m_ui.mode) {
                m_ui.readMode(row); requestUiPose(m_ui.sensor);
                saveSettings(); m_setNote.clear(); dirtyAll();
                GLOG(QString("SET screenOrientation=%1 sensor=%2").arg(row).arg(m_ui.sensor));
            }
            return;
        case SetHistogram:
            if ((row==0 || row==1) && m_vfHist.enabled!=(row==0)) {
                m_vfHist.enabled=(row==0); m_vfHist.clear();
                m_setNote.clear(); saveSettings(); dirtyAll();
                GLOG(QString("SET viewHistogram=%1").arg(int(m_vfHist.enabled)));
            }
            return;
        case SetGrain:
            if ((row==0 || row==1) && m_grainEnabled!=(row==0)) {
                m_grainEnabled=(row==0);
                m_setNote.clear(); saveSettings(); dirtyAll();
                GLOG(QString("SET grainEnabled=%1").arg(int(m_grainEnabled)));
            }
            return;
        case SetGallery:
            if (row >= 0 && row <= 2) { m_galleryTarget = row; saveSettings(); GLOG(QString("SET galleryTarget=%1").arg(m_galleryTarget)); dirtyAll(); }
            return;
        case SetSaveLoc:
            if (row >= 0 && row <= 2) { m_saveLoc = row; saveSettings(); GLOG(QString("SET saveLoc=%1").arg(m_saveLoc)); dirtyAll(); }
            return;
        case SetAfSound:
            if (row >= 0 && row <= 3) {
                m_afSound = row; saveSettings();
                if (g_focusTone) g_focusTone->setVolumePercent(afSoundPercent(m_afSound));
                GLOG(QString("SET afSoundLevel=%1 (0 off 1low 2mid 3high)").arg(m_afSound)); dirtyAll();
            }
            return;
        case SetShutterSound:
            if (row == 0 || row == 1) {
                const bool on = (row == 0);
                if (on != (m_sound != 0)) { m_sound = on ? 1 : 0; saveSettings(); GLOG(QString("SET shutterSound=%1").arg(m_sound)); dirtyAll(); }
            }
            return;
        case SetLang:
            if (row == 0 || row == 1) {
                const bool en = (row == 1);
                if (en != m_langEn) {
                    m_langEn = en; g_uiEn = en;
                    m_cancelPanel=QImage();
                    m_cancelPanel=makeDiscardPanel();
                    saveSettings();
                    m_setLeftCache = QImage(); m_setLeftSel = -1; m_setNote.clear();
                    m_lutFoldRows.clear(); m_lutFoldRowsSel = -9999; m_lutFoldRowsCount = -1;   // 2026-12-25：切语言后LUT左栏预渲染行(“全部:共N个/根目录”)必须重建
                    m_barDirty = true; m_railDirty = true;
                    dirtyAll();
                    GLOG(QString("SET lang=%1").arg(en ? "en" : "zh"));
                }
            }
            return;
        case SetLog:
            if (row == 0 || row == 1) {
                const bool on = (row == 0);
                if (on != m_logEnabled) {
                    if (!on) GLOG("SET logEnabled=0 -> logging stopped");   // 关闭前留下最后一行（原开关仍开时）
                    const bool ok = glogSetEnabled(on);                     // 开启时以文件真正打开为成功；失败会回到 disabled
                    m_logEnabled = on && ok;
                    saveSettings();                                         // logEnabled与其它设置同一QSettings实例持久化
                    if (on && !ok) m_setNote = U("运行日志：开启失败\n无法写入 E:/Pcam/diag/pcam.log");
                    else if (on) { GLOG("SET logEnabled=1 -> logging resumed"); m_setNote = U("运行日志：已开启"); }
                    else m_setNote = U("运行日志：已关闭\n已有日志保留；下次启动也不写日志");
                    dirtyAll();
                }
            }
            return;
        case SetDiag:
            if (row == 0) exportDiagLog();
            return;
        }
        return;
    }
}

// r20：屏幕高亮开关
//  · 尽量把显示亮度设到设备最大（HAL EDisplayBrightness，需系统许可；失败则只做防熄屏）；
//  · 每秒 User::ResetInactivityTime() 重置活动计时 → 系统不会因空闲把屏幕调暗/熄灭；
//  · 只在「开关打开 && 应用前台」时生效；关闭或切后台立即恢复原亮度并停计时 → 不改系统亮度设置。
void PCamWindow::applyScreenBoost()
{
#ifdef Q_OS_SYMBIAN
    if (m_screenBoost && m_fg) {
        if (m_boostBright < 0) {
            TInt cur = 0, mx = 0;
            if (HAL::Get(HALData::EDisplayBrightness, cur) == KErrNone) {
                if (HAL::Get(HALData::EDisplayBrightnessMax, mx) != KErrNone || mx <= 0) mx = cur;
                if (mx > cur) {
                    TInt e = HAL::Set(HALData::EDisplayBrightness, mx);
                    if (e == KErrNone) { m_boostBright = cur; GLOG(QString("BOOST brightness %1 -> %2").arg(cur).arg(mx)); }
                    else GLOG(QString("BOOST brightness set failed %1").arg(errName(e)));
                }
            }
        }
        User::ResetInactivityTime();
        if (!m_boostT->isActive()) m_boostT->start();
    } else {
        if (m_boostBright >= 0) {
            HAL::Set(HALData::EDisplayBrightness, m_boostBright);
            m_boostBright = -1;
            GLOG("BOOST brightness restored");
        }
        if (m_boostT->isActive()) m_boostT->stop();
    }
#endif
}

void PCamWindow::onBoostTick()
{
#ifdef Q_OS_SYMBIAN
    if (m_screenBoost && m_fg) {
        static int s_boostTicks = 0; static qint64 s_boostLast = 0;
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        const qint64 gapMs = s_boostLast ? (nowMs - s_boostLast) : -1;
        s_boostLast = nowMs; ++s_boostTicks;
        const TInt inactBefore = (TInt)User::InactivityTime().Int();   // 重置前本应用看到的 inactivity（秒）
        User::ResetInactivityTime();
        const TInt inactAfter = (TInt)User::InactivityTime().Int();
        if (s_boostTicks <= 3 || (s_boostTicks % 5) == 0 || gapMs > 2500) GLOG(QString("BOOST tick n=%1 gapMs=%2 inactBefore=%3 inactAfter=%4 fg=%5 surf=%6").arg(s_boostTicks).arg(gapMs).arg(inactBefore).arg(inactAfter).arg(m_fg ? 1 : 0).arg((int)m_surf));   // 2026-12-23：证明每秒Reset确实被执行及是否卡顿
    } else m_boostT->stop();
#endif
}

