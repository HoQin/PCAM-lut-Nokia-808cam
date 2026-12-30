// senslevel.h - 加速度计：拍照方向识别（Symbian Sensor Framework）
#ifndef SENSLEVEL_H
#define SENSLEVEL_H
#include <QObject>
#include "upright.h"
#include <sensrvdatalistener.h>

class CSensrvChannel;

class SensLevel : public QObject, public MSensrvDataListener
{
    Q_OBJECT
public:
    explicit SensLevel(QObject *parent = 0);
    ~SensLevel();
    bool ok() const { return m_ok; }
    int angle() const { return m_angle; }           // 横滚角（度 ×10，0=竖屏正立）
    int orientation() const;                         // EXIF Orientation：1/3/6/8；无有效样本→1
    int rawX() const { return m_rawX; }
    int rawY() const { return m_rawY; }
    int rawZ() const { return m_rawZ; }
    void start();
signals:
    void uiPose(int pose);
private:
    void closeChannel();
    UiTilt m_uiTilt;
    void DataReceived(CSensrvChannel &aChannel, TInt aCount, TInt aDataLost);
    void DataError(CSensrvChannel &aChannel, TSensrvErrorSeverity aError);
    void GetDataListenerInterfaceL(TUid aInterfaceUid, TAny *&aInterface);
    bool m_ok;
    int m_angle;
    int m_orient;                                    // 当前已稳定的 EXIF 方向
    int m_candidate;                                 // 候选方向
    qint64 m_candidateMs, m_axisMs, m_lastMs;
    int m_rawX, m_rawY, m_rawZ;
    CSensrvChannel *m_channel;
};
#endif
