#ifndef PCAM_SHOTNAMES_P_H
#define PCAM_SHOTNAMES_P_H

#include <QBitArray>
#include <QDirIterator>
#include <QFile>
#ifdef Q_OS_SYMBIAN
#include <coemain.h>
#include <f32file.h>
#endif

// One shutter attempt, never shared with another capture or a different mount.
// Lookup failures must not turn an existing destination into an available one.
class PcamShotNames
{
public:
    PcamShotNames(const QString &root, const QString &peer)
        : m_root(root), m_peer(peer), m_offline(peer.isEmpty() || peer==root), m_error(0), m_probes(0) {}

    QString raw(int &number) {
        // A corrupt fileno key must never overflow or become a negative bit index.
        if (number<0 || number>=10000) number=0;
        QBitArray occupied;
        for (int tries=0; tries<10000; ++tries) {
            // Only scan when the sequence is substantially behind. A positive
            // hit can skip a name. Negative results always require live checks.
            if (tries==8) {
                occupied.fill(false,10000);
                index(m_root,occupied);
                if (!m_offline) index(m_peer,occupied);
            }
            number=(number+1)%10000;
            if (!occupied.isEmpty() && occupied.testBit(number)) continue;
            const QString name=QString("DCM_%1.jpg").arg(number,4,10,QChar('0'));
            if (vacant(name,false)) return m_root+"/"+name;
            if (m_error) return QString();
        }
        return QString();
    }
    QString output(const QString &raw) {
        if (raw.isEmpty() || m_error) return QString();
        const QString stem=raw.mid(raw.lastIndexOf('/')+1,8)+"_LUT";
        for (int i=1;i<1000;++i) {
            const QString name=stem+(i==1 ? QString() : QString::number(i))+".jpg";
            if (vacant(name,true)) return m_root+"/"+name;
            if (m_error) break;
        }
        return QString();
    }
    int error() const { return m_error; }
    int probes() const { return m_probes; }
    bool offline() const { return m_offline; }
private:
    bool vacant(const QString &name, bool lut) {
        for (int peer=0;peer<2;++peer) {
            if (peer && m_offline) break;
            const QString p=(peer ? m_peer : m_root)+"/"+name;
            if (!missing(p,peer) || !missing(p+".old",peer)) return false;
            if (lut) {
                if (!missing(p+".nr0",peer) || !missing(p+".nr0.old",peer)) return false;
            } else if (!peer && !missing(p+".tmp",false)) return false; // CapWriter uses Create.
        }
        return true;
    }
    bool missing(const QString &path, bool peer) {
        if (peer && m_offline) return true;
        ++m_probes;
#ifdef Q_OS_SYMBIAN
        // Same file-server session as camFreeBytes. No QFile engine or private
        // RFs connection per candidate. Do not treat arbitrary I/O errors as free.
        CCoeEnv *env=CCoeEnv::Static();
        if (!env) { m_error=KErrNotReady; return false; }
        QString native=path;
        native.replace('/','\\');
        TEntry entry;
        const TPtrC name(reinterpret_cast<const TUint16*>(native.utf16()),native.length());
        const TInt rc=env->FsSession().Entry(name,entry);
        if (rc==KErrNone) return false;
        if (rc==KErrNotFound) return true;
        if (peer && (rc==KErrPathNotFound || rc==KErrNotReady || rc==KErrDisMounted)) {
            m_offline=true;
            return true;
        }
        m_error=rc;
        return false;
#else
        return !QFile::exists(path);
#endif
    }
    void index(const QString &root,QBitArray &occupied) const {
        QDirIterator files(root,QStringList()<<"DCM_????.jpg*",QDir::Files|QDir::Hidden|QDir::System);
        while (files.hasNext()) {
            files.next();
            const QString name=files.fileName().toLower();
            if (name.size()!=12 && !(name.size()==16 && (name.endsWith(".old") ||
                (root==m_root && name.endsWith(".tmp"))))) continue;
            int n=0;
            for (int i=4;i<8;++i) {
                const int digit=int(name.at(i).unicode())-'0';
                if (digit<0 || digit>9) { n=-1; break; }
                n=10*n+digit;
            }
            if (n>=0) occupied.setBit(n);
        }
    }
    const QString m_root, m_peer;
    bool m_offline;
    int m_error, m_probes;
};
#endif
