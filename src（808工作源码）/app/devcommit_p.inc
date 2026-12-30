// U15/U18：本程序冲图输出名严格为 <stem>_LUT.jpg 或 <stem>_LUT<digits>.jpg。
static bool isLutOutputJpgName(const QString &name)
{
    const QString low = name.toLower();
    if (!low.endsWith(QString(".jpg"))) return false;
    const int p = low.lastIndexOf(QString("_lut"));
    if (p < 0) return false;
    const QString tail = low.mid(p + 4, low.length() - 4 - (p + 4));
    return tail.isEmpty() || allDigitsOnly(tail);
}

// r89：保守替换文件 —— 先把旧目标改名到 <dst>.old（不直接删），再把 tmp rename 成 dst；
//      成功才删 .old；失败把 .old 改名回来（旧目标绝不会因为 rename 失败而丢）。
static bool safeReplaceFile(const QString &tmp, const QString &dst, bool requireEmpty = false, bool createOnly = false,
                            const QString &expectedDst = QString(), const QString &expectedSrc = QString(),
                            bool *savedZero = 0, const QByteArray &dstSample = QByteArray())
{
    if ((expectedSrc.isEmpty() && !devOutputFileValid(tmp)) || dst.isEmpty() || tmp.compare(dst, Qt::CaseInsensitive) == 0) return false;
    // Qt 4 can fall back to copying all bytes on rename failure, even during rollback.
    // One file-server connection per transaction. RFs::Rename refuses an occupied target.
    struct CommitSession {
#ifdef Q_OS_SYMBIAN
        RFs fs;
        ~CommitSession() { fs.Close(); }
        bool move(const QString &src, const QString &target) {
            QString a = src, b = target;
            a.replace('/', QChar('\\'));
            b.replace('/', QChar('\\'));
            const TInt rc = fs.Rename(TPtrC((const TText*)a.utf16(), a.size()),
                                      TPtrC((const TText*)b.utf16(), b.size()));
            if (rc != KErrNone) GLOG(QString("DEV rename err=%1 %2 -> %3").arg(rc).arg(a).arg(b));
            return rc == KErrNone;
        }
#else
        bool move(const QString &src, const QString &target) { return QFile::rename(src, target); }
#endif
    } commit;
#ifdef Q_OS_SYMBIAN
    // Fail before touching the previous output if the proposed move cannot be local.
    if (tmp.size() < 4 || dst.size() < 4 || tmp.at(1) != ':' || dst.at(1) != ':' ||
        (tmp.at(2) != '/' && tmp.at(2) != '\\') || (dst.at(2) != '/' && dst.at(2) != '\\') ||
        tmp.at(0).toUpper() != dst.at(0).toUpper() || commit.fs.Connect() != KErrNone) return false;
#endif
    const QString old = dst + ".old";
    // New camera outputs never stage a conflicting file as a replaceable
    // backup. RFs::Rename itself refuses a late collision.
    if (createOnly) return !QFile::exists(old) && (expectedSrc.isEmpty() || lutInputStamp(tmp)==expectedSrc)
                           && commit.move(tmp,dst);
    const QFileInfo original(dst), recovery(old);
    const bool hadDst = original.exists(), hadOld = recovery.exists();
    if (!expectedDst.isEmpty() && (!hadDst || hadOld)) return false;
    if ((hadDst && !original.isFile()) || (hadOld && !recovery.isFile())) return false;
    // r100b：上次回滚失败可能留下 .old 而 dst 缺失（那是唯一旧稿）→ 先救回来再继续；dst 在时 .old 才是可覆盖备份
    if (!hadDst && hadOld) { if (!commit.move(old, dst)) return false; }
    else if (hadOld) {   // 审计修复：外部/历史遗留的 .old 不能当“本次备份”删除；改名保留为 .keep<ms>（唯一旧稿不丢）
        const QString keep = old + QString(".keep%1").arg(QDateTime::currentMSecsSinceEpoch());
        if (!commit.move(old, keep)) return false;
        GLOG(QString("safeReplaceFile: preserved pre-existing .old -> %1").arg(keep));
    }
    bool moved = false;
    if (hadDst || hadOld) {
        if (!commit.move(dst, old)) return false;   // 旧文件挪不走 → 不动旧文件，失败返回（tmp 由调用方清）
        moved = true;
        if (requireEmpty || !expectedDst.isEmpty()) {
            const QFileInfo placeholder(old);
            // Verify the actual file moved aside, including a replacement
            // that arrived after the caller's last check of the target.
            if (!placeholder.isFile() || (requireEmpty && !devVerifiedEmpty(old)) ||
                // FAT size and time alone do not identify the staged photo.
                (!expectedDst.isEmpty() && (lutInputStamp(old)!=expectedDst || dstSample.isEmpty() ||
                    PcamPhoto::Frame::readSample(old)!=dstSample))) {
                // 重新占名后目标被外部写入。原样退回，绝不将真实图片当作空占位删除。
                if (!commit.move(old, dst)) {
                    const QString keep = old + QString(".keep%1").arg(QDateTime::currentMSecsSinceEpoch());
                    if (!commit.move(old, keep)) GLOG("LUTPICK occupied target rollback failed " + old);
                }
                return false;
            }
        }
    } else if (requireEmpty) return false;
    if ((expectedSrc.isEmpty() || lutInputStamp(tmp)==expectedSrc) && commit.move(tmp, dst)) {
        // Keep dst visible until this commit. The staged previous JPEG
        // becomes the zero backup only after the new JPEG owns dst.
        if (moved && savedZero) {
            *savedZero=commit.move(old,dst+".nr0");
            if (!*savedZero) GLOG("NR0 move failed, prior image retained in .old");
        } else if (moved && !removeFileChecked(old, "safeReplace previous .old")) GLOG(QString("safeReplaceFile: previous backup left -> %1").arg(old));
        return true;
    }
    if (moved) {
        // r100：回滚结果要检查 —— 回滚失败就留着 .old（它是最后一份完整旧稿，后续清理/扫描会还原）
        if (!commit.move(old, dst)) GLOG(QString("safeReplaceFile: rollback FAILED, keep .old -> %1").arg(old));
    }
    return false;
}

// One camera session at a time. The writer records a receipt even if its
// queued UI callback has not arrived. Copy only while holding the publication gate.
struct DevShotFiles {
    QString dst, zero, imageStamp, zeroStamp;
    QByteArray imageSample, zeroSample;
    // Bounded journal of *unfinished* camera jobs. No heap or I/O under
    // this lock. A legacy prefix scan remains available on overflow.
    enum { MaxPending = 8 };
    int pending[MaxPending], count;
    bool scan;
    DevShotFiles() : count(0), scan(false) {
        for (int i=0;i<MaxPending;++i) pending[i]=0;
    }
    void note(int id) {
        for (int i=0;i<count;++i) if (pending[i]==id) return;
        if (id<=0 || count==MaxPending) scan=true;
        else pending[count++]=id;
    }
    void retire(int id) {
        for (int i=0;i<count;++i) if (pending[i]==id) {
            --count; pending[i]=pending[count]; return;
        }
    }
    void begin(const QString &name) {
        dst=name; zero=name.isEmpty()?QString():name+".nr0";
        imageStamp.clear(); zeroStamp.clear(); count=0; scan=false;
        imageSample.clear(); zeroSample.clear();
    }
    bool owns(const QString &path,const QString &current,const QString &actual=QString(),bool *unreadable=0) const {
        if (unreadable) *unreadable=false;
        if (current.isEmpty() || (path!=dst && path!=zero)) return false;
        const QByteArray &prior=path==zero ? zeroSample : imageSample;
        if (current!=(path==zero ? zeroStamp : imageStamp) || prior.isEmpty()) return false;
        const QByteArray sample=PcamPhoto::Frame::readSample(actual.isEmpty() ? path : actual);
        if (unreadable) *unreadable=sample.isEmpty();
        return sample==prior;
    }
};
// The camera samples the encoded original before starting the writer.
// A new file can have both the same size and the same FAT modification time.
struct DevShotSource {
    QString path, stamp;
    QByteArray sample;
    bool sameOutput() const {
        return !stamp.isEmpty() && !sample.isEmpty() && lutInputStamp(path)==stamp &&
               PcamPhoto::Frame::unchanged(path,sample);
    }
    // Retry only a failed removal of a verified stage. A missing,
    // replaced or unreadable receipt ends our authority over its name.
    bool retireOutput() const {
        try {
            return !sameOutput() || removeFileChecked(path,"cancelled LUT preparation");
        } catch (...) { return true; }
    }
    bool current(const QString &version) const {
        return sample.isEmpty() || (!version.isEmpty() && stamp==path+"|"+version &&
               PcamPhoto::Frame::unchanged(path,sample));
    }
};
class DevCommitGate {
    Q_DISABLE_COPY(DevCommitGate)
    QMutex mutex;
    QAtomicInt allowed;
    DevShotFiles files;
    DevShotSource original;
    int heldZero;
public:
    DevCommitGate() : allowed(0), heldZero(0) {}
    void begin(const QString &path) {
        QMutexLocker lock(&mutex);
        heldZero=0; files.begin(path); original=DevShotSource();
    }
    bool noteTemps(int id,const QString &path,const DevShotSource &raw) {
        QMutexLocker lock(&mutex);
        if (!accepts(id)) return false;
        if (path==files.dst) { files.note(id); original=raw; }
        return true;
    }
    void retireTemps(int id,const QString &path) {
        QMutexLocker lock(&mutex);
        if (path==files.dst && accepts(id)) files.retire(id);
    }
    // Only confirmed discard and keep-original can retire a writer asynchronously.
    // An already started move finishes atomically. busyForDiscard() must clear
    // before looking up the receipt or touching any file.
    void requestDiscard() { allowed.fetchAndStoreRelease(0); }
    void set(int jobId) {
        QMutexLocker lock(&mutex);
        heldZero=0; allowed.fetchAndStoreRelease(jobId);
    }
    // ONLY after beginDrain, detachOwner and the 90 second timeout.
    // No producer can arm another job. A rename that already passed its
    // final guard may finish, but no queued job can make a new commit.
    // Do not wait on the I/O mutex while the shutdown watchdog is running.
    void cancelDrainedWriter() {
        allowed.fetchAndStoreRelease(0);
        g_jobAbort.fetchAndStoreRelease(1);
    }
    bool accepts(int jobId) {
        return allowed.fetchAndAddAcquire(0)==jobId;
    }
    DevShotFiles revokeAndSnapshot() {
        QMutexLocker lock(&mutex);
        allowed.fetchAndStoreRelease(0);
        return files;
    }
    // An unadjusted JPEG is already at the public name. While grading,
    // the UI can revoke this job and keep that exact file, without a copy.
    bool holdZero(int id,const QString &dst,const QString &stamp) {
        QMutexLocker lock(&mutex);
        if (!accepts(id) || files.dst!=dst || !files.zeroStamp.isEmpty() ||
            QFile::exists(files.zero) || QFile::exists(files.zero+".old") ||
            !files.owns(dst,stamp)) return false;
        heldZero=id;
        return true;
    }
    bool takeZero(int id,const QString &dst,QString &receipt) {
        QMutexLocker lock(&mutex);
        if (heldZero!=id || id<=0 || !accepts(id) || files.dst!=dst ||
            !files.owns(dst,lutInputStamp(dst))) return false;
        receipt=dst+"|"+files.imageStamp;
        heldZero=0; allowed.fetchAndStoreRelease(0);
        return true;
    }
    QByteArray outputSample(const QString &dst) {
        QMutexLocker lock(&mutex);
        return dst==files.dst ? files.imageSample : QByteArray();
    }
    QString outputReceipt(const QString &dst) {
        QMutexLocker lock(&mutex);
        if (dst!=files.dst || files.imageStamp.isEmpty()) return QString();
        return dst+"|"+files.imageStamp;
    }
    // The worker issued both receipts under this lock. A path or a new
    // stat on the UI thread cannot establish ownership. Return 0 for a
    // missing backup or a failed move, -1 when a new output name is needed.
    int promoteZero(const QString &backup,const QString &dst,QString &outStamp) {
        QMutexLocker lock(&mutex);
        if (dst.isEmpty() || files.dst!=dst || files.zero!=backup) return -1;
        if (!original.sample.isEmpty() && !original.current(lutInputStamp(original.path))) return -1;
        const bool vacant=!QFile::exists(dst);
        if ((!vacant && !files.owns(dst,lutInputStamp(dst))) || QFile::exists(dst+".old")) return -1;
        if (!QFile::exists(backup)) return 0;
        if (!files.owns(backup,lutInputStamp(backup))) return -1;
        const QString receipt=dst+"|"+files.zeroStamp;
        if (!safeReplaceFile(backup,dst,false,vacant,files.imageStamp,files.zeroStamp,0,files.imageSample)) {
            if (QFile::exists(dst+".old") || (QFile::exists(dst) && !files.owns(dst,lutInputStamp(dst))) ||
                (QFile::exists(backup) && !files.owns(backup,lutInputStamp(backup)))) return -1;
            return 0;
        }
        files.imageStamp=files.zeroStamp; files.imageSample=files.zeroSample;
        files.zeroStamp.clear(); files.zeroSample.clear(); heldZero=0;
        outStamp=receipt;
        return 1;
    }
    // 1 published, 0 obsolete, -1 storage error. The cheap per-chunk check
    // never takes the filesystem lock. Recheck under lock before rename.
    int publish(int jobId,const QString &tmp,const QString &dst,DevShotSource *published=0) {
        QMutexLocker lock(&mutex);
        if (!accepts(jobId)) return 0;
        if (!files.dst.isEmpty() && (dst==files.dst || dst==files.zero)) {
            const bool isZero=dst==files.zero;
            const bool first=(isZero ? files.zeroStamp.isEmpty() :
                (files.imageStamp.isEmpty() && files.zeroStamp.isEmpty()));
            const bool vacant=first || !QFile::exists(dst);
            if (!vacant && !files.owns(dst,lutInputStamp(dst))) {
                removeFileChecked(tmp,"DEV output conflict");
                GLOG("DEV output changed externally, refusing replacement");
                return -1;
            }
            // Capture the writer's file revision before making the name
            // public. A late stat of dst may already describe another JPEG.
            const QString produced=lutInputStamp(tmp);
            const QByteArray sample=PcamPhoto::Frame::readSample(tmp);
            bool kept=false;
            const bool hold=!isZero && !vacant && heldZero==jobId;
            if (!accepts(jobId)) return 0;
            if (!produced.isEmpty() && !sample.isEmpty() && safeReplaceFile(tmp,dst,false,vacant,
                    isZero ? files.zeroStamp : files.imageStamp,produced,hold ? &kept : 0,
                    isZero ? files.zeroSample : files.imageSample)) {
                if (kept) { files.zeroStamp=files.imageStamp; files.zeroSample=files.imageSample; }
                if (isZero) { files.zeroStamp=produced; files.zeroSample=sample; }
                else {
                    files.imageStamp=produced; files.imageSample=sample;
                    // The exact file committed here. A zero restore or a later
                    // adjustment may change the public name immediately after unlock.
                    if (published) {
                        published->path=dst; published->stamp=produced; published->sample=sample;
                    }
                }
                heldZero=0;
                return 1;
            }
        } else if (published && published->path==tmp && !published->sample.isEmpty()) {
            // Never move aside an occupied stage or remove a replaced temp.
            if (!published->sameOutput()) return -1;
            if (safeReplaceFile(tmp,dst,false,true,QString(),published->stamp)) return 1;
            published->retireOutput();
            return -1;
        } else if (safeReplaceFile(tmp, dst)) return 1;
        removeFileChecked(tmp, "lutGateCommit failed temp");
        return -1;
    }
};
static DevCommitGate devCommit;
static void lutGateAllow(int jobId) { devCommit.set(jobId); }
static void lutGateRevoke() { devCommit.set(0); }
static bool lutGateAllows(int jobId) { return devCommit.accepts(jobId); }
static int lutGateCommit(int jobId,const QString &tmp,const QString &dst,DevShotSource *published=0)
{
    return devCommit.publish(jobId,tmp,dst,published);
}

// 原片路径 → LUT 成片路径（与既有各处推导一致）。
static QString devLutPathOf(const QString &path)
{
    if (path.isEmpty()) return QString();
    const int dot = path.lastIndexOf('.');
    return (dot > 0 ? path.left(dot) : path) + "_LUT.jpg";
}
// 审计修复：也把 .old 视为已占用，避免选中“仅剩 .old 旧稿”的名字后被 safeReplaceFile 救援再删除。
static bool lutOutputNameFree(const QString &path)
{
    return !path.isEmpty() && !QFile::exists(path) && !QFile::exists(path + ".old")
        && !QFile::exists(path + ".nr0") && !QFile::exists(path + ".nr0.old");
}

// 第二轮：素材库按文件名跨卷折叠（卡优先），LUT 成片名若只避开源卷，会在另一卷同名旧图存在时被隐藏/reopen 失配。
// 命名时两卷一起避让；取不到 sdDrive 时退回原单卷语义。
static bool lutOutputNameFreeEitherVolume(const QString &path, const QString &sdDrive)
{
    if (!lutOutputNameFree(path)) return false;
    if (sdDrive.isEmpty()) return true;
    const int sl = path.lastIndexOf('/');
    const QString name = (sl >= 0) ? path.mid(sl + 1) : path;
    if (name.isEmpty()) return true;
    const QString e = HP("E:/DCIM/Pcam/") + name;
    const QString c = sdDrive + QString(":/DCIM/Pcam/") + name;
    if (e != path && !lutOutputNameFree(e)) return false;
    if (c != path && !lutOutputNameFree(c)) return false;
    return true;
}

// The common path pays no directory access. After 16 consecutive conflicts,
// use one non-recursive mask per volume (Qt 4 Symbian passes it to RDir).
// A hit may only skip a number. A miss is NEVER proof that the name is free.
class LutNameConflicts {
    bool ready;
    unsigned char used[125]; // numbered variants 2..999
    void scan(const QString &folder, const QString &prefix) {
        QDirIterator it(folder, QStringList() << (prefix + "*.jpg*"),
                        QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        for (int n=0; n<4096 && it.hasNext(); ++n) {
            it.next();
            const QString file=it.fileName();
            if (!file.startsWith(prefix,Qt::CaseInsensitive)) continue;
            const int dot=file.indexOf('.',prefix.size());
            const int len=dot-prefix.size();
            if (len<1 || len>3 || file.at(prefix.size())=='0') continue;
            int index=0;
            for (int k=prefix.size(); k<dot; ++k) {
                const int digit=int(file.at(k).unicode())-int('0');
                if (digit<0 || digit>9) { index=0; break; }
                index=index*10+digit;
            }
            if (index<17) continue;
            const QString suffix=file.mid(dot).toLower();
            if (suffix==".jpg" || suffix==".jpg.old" || suffix==".jpg.nr0" || suffix==".jpg.nr0.old")
                used[index>>3] |= 1u << (index&7);
        }
    }
public:
    LutNameConflicts() : ready(false) {}
    bool skip(int index, const QString &stem, const QString &sdDrive) {
        if (index<17 || index>999) return false;
        if (!ready) {
            ready=true;
            memset(used,0,sizeof(used));
            try {
                const int cut=stem.lastIndexOf('/');
                const QString name=stem.mid(cut+1);
                if (cut<0 || name.isEmpty() || name.contains('*') || name.contains('?') ||
                    name.contains('[') || name.contains(']')) return false;
                const QString dir=stem.left(cut+1);
                scan(dir,name);
                if (!sdDrive.isEmpty()) {
                    const QString e=HP("E:/DCIM/Pcam/");
                    const QString c=sdDrive + QString(":/DCIM/Pcam/");
                    if (e.compare(dir,Qt::CaseInsensitive)!=0) scan(e,name);
                    if (c.compare(dir,Qt::CaseInsensitive)!=0 && c.compare(e,Qt::CaseInsensitive)!=0)
                        scan(c,name);
                }
            } catch (...) { /* Keep the partial hints. Every gap is rechecked. */ }
        }
        return (used[index>>3] & (1u << (index&7))) != 0;
    }
};

// beta：择图套色保存另取新名，绝不覆盖原图或已有成片（_LUT.jpg 存在则 _LUT2.jpg…）
static QString uniqueLutPickPath(const QString &src, const QString &sdDrive = QString())
{
    const QString base = devLutPathOf(src);
    if (base.isEmpty()) return QString();
    if (lutOutputNameFreeEitherVolume(base, sdDrive)) return base;
    const int dot = base.lastIndexOf('.');
    const QString stem = (dot > 0) ? base.left(dot) : base;
    const QString ext = (dot > 0) ? base.mid(dot) : QString(".jpg");
    LutNameConflicts occupied;
    for (int i = 2; i < 1000; i++) {
        if (occupied.skip(i, stem, sdDrive)) continue;
        const QString p = stem + QString::number(i) + ext;
        if (lutOutputNameFreeEitherVolume(p, sdDrive)) return p;
    }
    return QString();
}

// Diagnostics still create a new file exclusively before writing it.
static bool reserveNewPickFile(const QString &path)
{
#ifdef Q_OS_SYMBIAN
    QString nativePath = path;                 // 审计修复：libc wopen 走原生反斜杠路径，避免正斜杠在设备上不可用
    nativePath.replace('/', QChar('\\'));
    const int fd = ::wopen(reinterpret_cast<const wchar_t *>(nativePath.utf16()), O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) return false;
    ::close(fd);
    return true;
#else
    QFile f(path);
    if (f.exists() || !f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    f.close();
    return true;
#endif
}
