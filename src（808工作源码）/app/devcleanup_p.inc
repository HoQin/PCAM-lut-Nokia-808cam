// 清理某张照片的全部派生文件（path = 原片路径）：
//   removeFinal=false：只清 *.nr0 与所有 *.tmp<jobId>（保留已提交的最终 *_LUT.jpg）
//   removeFinal=true ：连同最终 *_LUT.jpg 一起清（仅存原片 / 全部不保留）
// 优先按会话回执和未结任务号精确清理。旧流程与日志溢出才按前缀枚举。清理前先在同一把锁里撤销提交闸门：
// 一旦开始清理，在途 worker 就不能再把 temp rename 回来（它会在下一次 lutGateCommit 被拒并删掉自己的 temp）。
static bool devCleanupLutFiles(const QString &path, bool removeFinal, const QString &finalPath = QString())
{
    const QString dst = finalPath.isEmpty() ? devLutPathOf(path) : finalPath;
    const DevShotFiles session=devCommit.revokeAndSnapshot();
    if (dst.isEmpty()) return true;
    // An output name reserved before capture is not evidence of ownership.
    // Capture failure / teardown must not remove unrelated or previous files.
    if (!finalPath.isEmpty() && dst!=session.dst) return true;
    const int sl = dst.lastIndexOf('/');
    const QString dirPath = (sl >= 0) ? dst.left(sl) : QString(".");
    const QString base = (sl >= 0) ? dst.mid(sl + 1) : dst;      // 例：DCM_0001_LUT.jpg
    GLOG(QString("DEV cleanup %1 removeFinal=%2").arg(dst).arg(removeFinal ? 1 : 0));
    QDir d(dirPath);
    bool allOk = true;
    QStringList fl;
    const bool exact = dst==session.dst && !session.scan;
    if (exact) {
        // The gallery may contain thousands of photos. Only probe names
        // established by this writer, including an interrupted rollback.
        if (!session.imageStamp.isEmpty() || !session.zeroStamp.isEmpty()) {
            if (removeFinal) fl << base;
            fl << base+".old";
        }
        if (!session.zeroStamp.isEmpty()) fl << base+".nr0" << base+".nr0.old";
        for (int i=0;i<session.count;++i) {
            const QString tail=QString(".tmp%1").arg(session.pending[i]);
            const QString temp=base+tail, backup=base+".nr0"+tail;
            fl << temp << backup << temp+".exif" << backup+".exif";
        }
    } else {
        if (!d.exists()) return dst!=session.dst ||
            ((!removeFinal || session.imageStamp.isEmpty()) && session.zeroStamp.isEmpty());
        fl = d.entryList(QStringList() << (base + "*"), QDir::Files, QDir::Unsorted);
        // A failed enumeration may also look empty. Probe the names for
        // which this writer has a receipt before reporting success.
        if (dst==session.dst) {
            if (removeFinal && !session.imageStamp.isEmpty() && !fl.contains(base,Qt::CaseInsensitive)) fl << base;
            if (!session.zeroStamp.isEmpty() && !fl.contains(base+".nr0",Qt::CaseInsensitive)) fl << base+".nr0";
        }
    }
    const QString bl = base.toLower();   // r90：大小写不敏感（统一 toLower 比较）
    for (int i = 0; i < fl.size(); i++) {
        const QString &n = fl[i];
        const QString nl = n.toLower();
        const QString tmpNr0 = bl + ".nr0.tmp";
        const QString tmpFin = bl + ".tmp";
        if (dst==session.dst && (nl==bl || nl==bl+".nr0" || nl==bl+".old" || nl==bl+".nr0.old")) {
            if (nl==bl && !removeFinal) continue;
            const QString wanted=nl.startsWith(bl+".nr0") ? session.zero : session.dst;
            const QString stamp=lutInputStamp(d.filePath(n));
            if (stamp.isEmpty()) {
                const bool obligated=(nl==bl && !session.imageStamp.isEmpty()) ||
                                     (nl==bl+".nr0" && !session.zeroStamp.isEmpty());
                if (obligated && !confirmedMissing(d.filePath(n))) {
                    GLOG(QString("DEV cleanup cannot confirm absence ")+n);
                    allOk=false;
                }
                continue;
            }
            // Same revision but the file cannot be read yet. Keep it and
            // report the failure so the caller can retry after it unlocks.
            bool unreadable=false;
            if (!session.owns(wanted,stamp,d.filePath(n),&unreadable)) {
                if (unreadable) allOk=false;
                GLOG(QString(unreadable ? "DEV cleanup cannot verify " : "DEV cleanup retained unowned file ")+n);
                continue;
            }
        } else if (exact && !QFileInfo(d.filePath(n)).isFile()) continue;
        if (nl == bl) { if (removeFinal && !removeFileChecked(d.filePath(n), "DEV cleanup final")) allOk = false; }
        else if (nl == bl + ".nr0") { if (!removeFileChecked(d.filePath(n), "DEV cleanup nr0")) allOk = false; }
        else if ((nl.startsWith(tmpNr0) && allDigitsOnly(nl.mid(tmpNr0.length()))) ||
                 (nl.startsWith(tmpFin) && allDigitsOnly(nl.mid(tmpFin.length())))) {
            if (!removeFileChecked(d.filePath(n), "DEV cleanup temp")) allOk = false;
        }
        else if (nl.endsWith(".exif")) {   // U22 审计修复：fallback 的 <dst>.tmp<id>.exif / <dst>.nr0.tmp<id>.exif 也要按白名单清理
            const QString core = nl.left(nl.length() - 5);
            const int et = core.lastIndexOf(".tmp");
            bool exOk = false;
            if (et > 0 && allDigitsOnly(core.mid(et + 4))) {
                const QString eb = core.left(et);
                exOk = (eb == bl || eb == bl + ".nr0");
            }
            if (exOk && !removeFileChecked(d.filePath(n), "DEV cleanup exif temp")) allOk = false;
        }
        else if (nl == bl + ".nr0.old") {
            // 审计修复：.nr0.old 是辅助备份，直接清；不再按枚举顺序“先删 .nr0 再还原 .nr0.old”留下残留
            if (!removeFileChecked(d.filePath(n), "DEV cleanup nr0 old")) allOk = false;
        }
        else if (nl == bl + ".old") {
            // A rollback can leave the owner's one good image in .old.
            // The public name may have been re-created by another writer.
            const QString cur = d.filePath(n);
            if (removeFinal) { if (!removeFileChecked(cur, "DEV cleanup old backup")) allOk = false; continue; }   // r100b：要删成片时不能把 .old 还原回来（否则成片复活）
            const QString tgt = cur.left(cur.length() - 4);
            if (QFile::exists(tgt)) continue; // Preserve both, including an empty reservation.
            if (!QFile::rename(cur, tgt)) {
                GLOG(QString("DEV cleanup restore .old FAILED -> %1").arg(tgt));
                allOk = false;
            }
        }
        // 其余（base 开头的其它文件）一律不动
    }
    return allOk;
}

// 仅在启动时清扫上次崩溃、断电、被系统杀进程留下的孤儿。
// U17/U18：只认本程序严格命名：_LUT.jpg / _LUT<digits>.jpg 的 .nr0、.old、.nr0.old、
// .tmp<digits>、.nr0.tmp<digits>。择图准备件只有本次写入者持有回执，启动时不凭后缀清除。
// 不删最终成片、不删 .old 对应的正式文件，也绝不用宽通配后缀。
static int devSweepStaleAux(const QString &sdDrive, QAtomicInt *stop=0)
{
    QStringList roots;
    roots << HP("E:/DCIM/Pcam");
    if (!sdDrive.isEmpty()) roots << (sdDrive + QString(":/DCIM/Pcam"));
    int removed = 0;
    for (int r = 0; r < roots.size(); r++) {
        if (stop && stop->fetchAndAddAcquire(0)) return removed;
        QDir d(roots[r]);
        if (!d.exists()) continue;
        const QString otherRoot = (roots[r] == HP("E:/DCIM/Pcam"))
            ? (sdDrive.isEmpty() ? QString() : (sdDrive + QString(":/DCIM/Pcam")))
            : HP("E:/DCIM/Pcam");
        // One unsorted enumeration. Avoid building three complete directory
        // lists, and close the iterator before the first delete or rename.
        QStringList co,all;
        {
            QDirIterator it(d.path(),QDir::Files);
            while (it.hasNext()) {
                if (stop && stop->fetchAndAddAcquire(0)) return removed;
                it.next();
                const QString n=it.fileName();
                const QString low=n.toLower();
                if (low.endsWith(".jpg")) continue; // Length cannot prove ownership.
                if (low.endsWith(".jpg.old") && isLutOutputJpgName(low.left(low.size()-4))) {
                    co<<n;
                    continue;
                }
                if (low.size()==16 && low.startsWith("dcm_") && allDigitsOnly(low.mid(4,4))) {
                    // Only the owning writer can discard a raw temp. A completed JPEG
                    // may await rename, and even an empty file may still be in use.
                    // Keep it hidden and let PcamShotNames reserve this number.
                    if (low.endsWith(".jpg.tmp")) continue;
                    if (low.endsWith(".jpg.old")) { co<<n; continue; }
                }
                if (low.contains(".jpg.") && !low.contains(".jpg.pickprep")) all<<n;
            }
        }
        for (int i = 0; i < co.size(); ++i) {
            if (stop && stop->fetchAndAddAcquire(0)) return removed;
            const QString cur = d.filePath(co[i]);
            const QString tgt = cur.left(cur.length() - 4);
            const QString otherTgt = (otherRoot.isEmpty() || otherRoot == roots[r]) ? QString()
                : (otherRoot + "/" + co[i].left(co[i].length() - 4));
            // Preserve both sides of any collision, including a zero-length file.
            if (QFile::exists(tgt) || (!otherTgt.isEmpty() && QFile::exists(otherTgt))) continue;
            QFile saved(cur);
            if (!saved.open(QIODevice::ReadOnly) || saved.read(2)!=QByteArray("\xff\xd8",2) ||
                !jpegReadEnded(saved,saved.size())) continue;
            saved.close();
            if (QFile::rename(cur,tgt)) ++removed;
        }
        for (int i = 0; i < all.size(); i++) {
            if (stop && stop->fetchAndAddAcquire(0)) return removed;
            const QString n = all[i];
            const QString low = n.toLower();
            const QString cur = d.filePath(n);
            if (low.endsWith(".exif")) {   // U22 审计修复：清理 fallback 的 .exif 临时件（严格 *_LUT*.jpg[.nr0].tmp<digits>.exif）
                const QString core = low.left(low.length() - 5);
                const int et = core.lastIndexOf(".tmp");
                bool exOk = false;
                if (et > 0 && allDigitsOnly(core.mid(et + 4))) {
                    QString eb = core.left(et);
                    if (eb.endsWith(QString(".nr0"))) eb = eb.left(eb.length() - 4);
                    exOk = isLutOutputJpgName(eb);
                }
                if (exOk && removeFileChecked(cur, "sweep exif temp")) removed++;
                continue;
            }
            // 仅处理 *_LUT*.jpg 的辅助后缀；最终成片本身绝不在此删除。
            QString base;
            if (low.endsWith(".nr0.old")) base=low.left(low.length()-8);
            else if (low.endsWith(".nr0")) base=low.left(low.length()-4);
            else {
                const int t = low.lastIndexOf(QString(".tmp"));
                if (t > 0 && allDigitsOnly(low.mid(t + 4))) {
                    QString b = low.left(t);
                    if (b.endsWith(QString(".nr0"))) b = b.left(b.length() - 4);
                    base = b;
                }
            }
            if (base.isEmpty() || !isLutOutputJpgName(base)) continue;
            if (removeFileChecked(cur, "sweep LUT aux")) removed++;
        }
    }
    return removed;
}


// r88：成员包装 —— 清 path 对应照片的派生文件，并作废窗口里登记的 .nr0 路径（m_nr0Path 只属于当前照片）。
bool PCamWindow::devCleanupFiles(const QString &path, bool removeFinal)
{
    const QString fin = (!path.isEmpty() && path == m_devPath && !m_devOutPath.isEmpty()) ? m_devOutPath : QString();
    if (fin.isEmpty()) {
        lutGateRevoke();
        if (path == m_devPath) m_nr0Path.clear();
        if (removeFinal) GLOG("DEV cleanup skipped: no session output name");
        return true;
    }
    bool ok = devCleanupLutFiles(path, removeFinal, fin);
    if (!m_nr0Path.isEmpty()) {
        // r90：只有清的就是当前照片（path==m_devPath）或登记路径正好是这张的 .nr0 时才撤销登记；别的 path 不动它
        if (path.isEmpty() || path == m_devPath || m_nr0Path == devLutPathOf(path) + ".nr0" || m_nr0Path == fin + ".nr0") m_nr0Path.clear();
    }
    return ok;
}

// U15：本次冲洗会话的成片实际路径。_LUT.jpg 已被占用时使用 _LUT2.jpg…，全流程所有 gpath/dst 必须走这里。
QString PCamWindow::devOutputPath() const
{
    return m_devOutPath;
}

// U9：进入择图/素材库套图前保存原 LUT 状态；只保存第一次，后续临时切换不覆盖。
