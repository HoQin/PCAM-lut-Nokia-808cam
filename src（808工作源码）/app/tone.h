// GOS Camera - shutter tone. A bare ECam capture is silent on the 808 (the stock tone is played by cxengine),
// so the tone is ours to play or not: \system\sounds\digital\capture.wav through CMdaAudioPlayerUtility.
#ifndef TONE_H
#define TONE_H
#include <QString>
class TonePriv;
class Tone
{
public:
    Tone();
    ~Tone();
    void prepare(const QString &path);  // asynchronous open; logs the result
    void play();                        // no-op until prepared
    void setVolumePercent(int pct);      // v15：对焦提示音音量挡位（0..100）
    bool ready() const;
    void reset();                       // 大容量储存/切后台后音频会话可能失效：关闭并重开当前文件
private:
    TonePriv *d;
};
#endif
