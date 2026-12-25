#include "tone.h"
#include "glog.h"
#include <e32std.h>
#include <e32base.h>
#include <mdaaudiosampleplayer.h>

class TonePriv : public MMdaAudioPlayerCallback
{
public:
    TonePriv() : player(0), ok(false), initializing(false), volume(50), pending(false) {}
    CMdaAudioPlayerUtility *player;
    bool ok;
    bool initializing;   // NewFilePlayerL 已发出、MapcInitComplete 未到：play 只挂 pending，不可再 reset
    int volume;   // percent 0..100
    bool pending; // init 完成后立即播放（play 时正好在异步 init）
    QString path;
    void open()
    {
        if (player || path.isEmpty()) return;
        ok = false; initializing = true;
        QString native = path; native.replace(QChar('/'), QChar(0x5c));
        TPtrC16 p(reinterpret_cast<const TUint16 *>(native.utf16()), native.length());
        TRAPD(e, player = CMdaAudioPlayerUtility::NewFilePlayerL(p, *this));
        if (e != KErrNone) { initializing = false; player = 0; GLOG("TONE NewFilePlayerL " + errName(e) + " " + path); }
    }
    void MapcInitComplete(TInt err, const TTimeIntervalMicroSeconds &)
    {
        initializing = false;
        ok = (err == KErrNone);
        int mv = -1;
        if (ok && player) { mv = player->MaxVolume(); player->SetVolume(mv * volume / 100); }
        GLOG(QString("TONE init %1 maxVolume=%2").arg(errName(err)).arg(mv));
        if (ok && pending && player) { pending = false; player->Play(); }
    }
    void MapcPlayComplete(TInt err)
    {
        if (err != KErrNone) {
            GLOG("TONE play complete " + errName(err));
            ok = false;   // 会话被 USB 大容量储存等打断；下次 play/reset 会重建 player
        }
    }
};

Tone::Tone() : d(new TonePriv) {}

Tone::~Tone()
{
    if (d->player) { d->player->Stop(); d->player->Close(); delete d->player; }
    delete d;
}

bool Tone::ready() const { return d->ok; }

void Tone::prepare(const QString &path)
{
    d->path = path;
    d->open();
}

void Tone::reset()
{
    if (d->player) { d->player->Stop(); d->player->Close(); delete d->player; d->player = 0; }
    d->ok = false; d->initializing = false; d->pending = false;
    d->open();
    GLOG(QString("TONE reset %1").arg(d->path));
}

void Tone::setVolumePercent(int pct)
{
    if (pct < 0) pct = 0; if (pct > 100) pct = 100;
    d->volume = pct;
    if (d->player && d->ok) d->player->SetVolume(d->player->MaxVolume() * pct / 100);
}

void Tone::play()
{
    if (!d->player) {
        d->pending = true;
        d->open();
        return;
    }
    if (d->initializing) { d->pending = true; return; }   // 等正在进行的 init，不重启 init
    if (!d->ok) {
        d->pending = true;
        reset();
        d->pending = true;   // reset 清 pending；本次待播意图保留到 init 回调
        return;
    }
    d->player->Stop();
    d->player->Play();
}
