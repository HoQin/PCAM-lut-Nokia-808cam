// GOS Camera - native ECam engine (CCamera / MCameraObserver2), bitmap viewfinder, still capture.
#ifndef CAMENGINE_H
#define CAMENGINE_H

#include <QObject>
#include <QAtomicInt>
#include <QPointer>
#include <QImage>
#include <QSize>
#include <QRect>
#include <QList>
#include <QString>
#include <QByteArray>
#include "gosclock.h"

class CamEnginePriv;
class CapWriter;

class CamEngine : public QObject
{
    Q_OBJECT
public:
    enum State { Closed = 0, Opening, Ready, Capturing, Failed };
    enum CamCmdOp {   // v56：UI→相机线程的统一命令号
        CmdOpen = 0, CmdClose, CmdSetIso, CmdSetEv, CmdSetWb, CmdSetFlash, CmdSetScene,
        CmdSetFocusRange, CmdSetZoom, CmdSetJpegQuality, CmdSetImageAdjust, CmdSetAfLight,
        CmdSetFocusMode, CmdSetFocusDistance, CmdStartAf, CmdStartAfContinuous, CmdCancelAf,
        CmdSetFocusPoint, CmdResetFocusPoint, CmdSetVfPaused, CmdCapture, CmdNdSet, CmdDisableBaselineLevers
    };

    explicit CamEngine(QObject *parent = 0);
    ~CamEngine();

    State state() const { return m_state; }
    QString lastError() const { return m_lastError; }

    // options (set before open)
    bool optOrientOverride;     // MCameraUIOrientationOverride -> landscape CamSpecs (full-res sizes)
    bool optUseCaseHint;        // MCameraUseCaseHint::HintStillCaptureL before Reserve (stock behaviour)
    QSize vfRequest;            // viewfinder bitmap size to ask for
    // hypothesis knobs (goscam.ini / autotest "opt"): all logged at open
    int optOrientMode;          // -1 = first screen mode rotated 90 (stock), else screen-mode index
    bool optUsageOrient;        // CCameraUsageOrientation::SetCameraUsageOrientation(Landscape) before Reserve (stock lever A)
    int optAutoRot;             // -1 leave, 0/1 SetAutomaticStillRotationL
    int optPriority;            // New2L priority (stock -1, bridge 0)
    int optCamIndex;            // camera index (0 = main)
    int optHintIdx;             // -1 = index of the wanted size, else forced size index for the hint
    int optFormat;              // 0 = Exif if supported, else CCamera::TFormat bit (0x10 Jpeg, 0x20 Exif ...)
    int optSizeIdx;             // -1 = by wanted size, else forced size index for PrepareImageCaptureL
    bool optVf;                 // false = no viewfinder at all (bridge-style blind capture)
    bool optPrepareAfterVf;     // true = start viewfinder first, then prepare (known to give -18 on the 808)
    int optBurst;               // 0 leave; >0 SetDriveMode(burst)+SetBurstImages(n) before prepare (experiment)
    bool optVfGate;
    // ΔCam: direct (display) viewfinder. directWindow = RWindowBase* of the top-level window, directRect in screen pixels.
    bool optDirect;
    void *directWindow;
    QRect directRect;
    bool vfDirect() const { return m_vfDirect; }      // the running viewfinder is the direct one
    QRect directShown() const { return m_directShown; }
    bool restartVf() { return startVf(); }             // v0.7: stop the viewfinder for a moment when its frames starve Qt's event loop (default on)

    void open(const QSize &wantSize);   // asynchronous; stateChanged(Ready|Failed) follows
    void close();

    // capabilities, valid in Ready
    QList<QSize> sizes() const { return m_sizes; }
    QSize captureSize() const { return m_capSize; }
    QList<int> isoRates() const { return m_isoRates; }
    QList<int> evSteps() const { return m_evSteps; }
    unsigned flashModes() const { return m_flashModes; }
    unsigned wbModes() const { return m_wbModes; }
    unsigned sceneModes() const { return m_sceneModes; }
    unsigned focusRanges() const { return m_focusRanges; }
    int maxDigitalZoom() const { return m_maxZoom; }
    // r122-N8：设备能力探测结果（onPowered 后有效，teardown 清零）
    bool ndAvailable() const { return m_ndSupported; }
    unsigned imageAdjustMask() const { return m_adjMask; }   // bit0 亮度 1 对比度 2 饱和度
    bool autoFocusAvailable() const { return m_hasAf; }
    bool capsKnown() const { return m_capsKnown; }   // r122-N8：能力探测已完成（左栏收缩依据）

    // settings: stored always, applied immediately when the camera is up (and again on every open)
    void setIso(int iso);               // 0 = auto
    void setEv(int step);               // value from evSteps() (EV x 100)
    // HDR series: apply this EV as soon as the current capture's image buffer arrives (before the file is written),
    // so the exposure settles while the file is being saved. Cleared by every capture end / teardown.
    void setEvAfterCapture(int step) { m_nextEv = step; m_hasNextEv = true; }
    void clearEvAfterCapture() { m_hasNextEv = false; }
    int msSinceEv() const;              // time since the last EV change was sent to the camera
    int ev() const { return m_ev; }     // EV step last sent to the camera
    int iso() const { return m_iso; }   // ISO last sent to the camera (0 = auto)
    void setWb(int wb);                 // CCamera::TWhiteBalance
    void setFlash(int flash);           // CCamera::TFlash: 0 off, 1 auto, 2 forced
    void setScene(int scene);           // CCamera::TExposure
    void setFocusRange(int range);      // CCameraAdvancedSettings::TFocusRange
    int setZoom(int z, int *applied = 0);   // ECam status; applied=-1 if unknown
    void setJpegQuality(int q);
    void setImageAdjust(int brightness, int contrast, int saturation);   // -100..100, 0 = neutral
    void setAfLight(int mode);          // -1 leave, 0 off, 2 auto

    void startAf();                     // afDone(bool) follows (or timeout)
void startAfContinuous();           // r34：混合对焦第2步 —— AF Servo 连续对焦（同样 afDone(bool) 回报）
    void setFocusPoint(int x, int y, int refW, int refH);   // r29：触摸对焦 ROI（可见取景区域坐标）
    void resetFocusPoint();             // r29：清掉 ROI → 默认对焦区域
    void cancelAf();
    bool capture(const QString &path, int exifOrientation = 1);  // captured(...) follows；exifOrientation=1/3/6/8
    // ND filter (hidden custom interface 0x2003E147; slot order inferred from the firmware - experimental, autotest only)
    QString ndQuery();                  // "present=1 supported=0x.. current=0x.." or the reason it is unavailable
    int ndSet(int mode);                // 0x01 auto, 0x02 off, 0x20 on; returns the leave code

    // v0.6: capability probe (everything logged as "PROBE ..."/"MF probe ..."), manual focus, exposure readbacks
    void probe();
    QString expInfo();                  // "shutter=.. iso=.. ev=.. focusmode=.. focusdist=.."
    int supportedFocusModes() const { return m_focusModes; }
    void setFocusMode(int mode);        // CCameraAdvancedSettings::TFocusMode (1 auto, 2 fixed, 4 manual)
    void setFocusDistance(int d);
    int focusDistance();
int focusMode() const;               // r44：当前 FocusMode（1 auto, 4 manual）
    int afAttemptId() const { return m_afAttemptId; }   // v3.2：当前 AF attempt 代次（每次 start/cancel/teardown 变化）
    void setShutter(int v);             // experiments (autotest)
    void setExposureMode(int v);
    void setAeLock(int on);
    int afLightSupported() const { return m_afLightSup; }   // bit mask of TAFAssistantLight, -1 unknown
    int afLightReadback();              // current TAFAssistantLight or negative error
    int lastExpUs, lastIso, lastBias;   // EXIF of the last capture: exposure time (us), ISO, bias x100 (0 when absent)

    // v0.7: viewfinder off while the camera stays reserved and prepared (merge running, nobody at the controls)
    void setVfPaused(bool on);
    bool vfPaused() const { return m_vfPaused; }
    void frameConsumed() { m_frameNotifyPending.fetchAndStoreRelease(0); }   // v64：UI处理完一帧后允许下一帧通知
    int vfGateTrips() const { return m_gateTrips; }
#ifndef Q_OS_SYMBIAN
    void hostState(State s) { setState(s); }            // build-host renders only
    void hostFrame(const QImage &img) { m_frame = img; m_frames++; if (m_frameNotifyPending.testAndSetAcquire(0, 1)) emit frameReady(m_frame); }
#endif

    const QImage &frame() const { return m_frame; }
    int frameCount() const { return m_frames; }

signals:
    void stateChanged(int state);
    void afAttemptChanged(int attempt);   // v53：每次 start/cancel 递增后发最新代次给UI
    void focusInfo(int focusMode, int focusDistance);   // v54：对焦结果/Ready时同步当前对焦信息给UI
    void zoomApplied(int requested, int applied, int status, int ticket);   // ticket 0 is a settings replay
    void readyInfo(const QString &sizes, const QString &isoRates, const QString &evSteps, int maxZoom, int flash, int wb, int scene, int focusRanges, int focusModes, int afLightSup, const QString &capSize, int vfDirect);
    void errorText(const QString &err);
    void n8Caps(int hasAf, int ndAvail, int adjMask, int capsKnown);   // v59：N8专属能力快照
    void frameReady(const QImage &frame);   // v55：帧随信号传回UI，避免跨线程读 m_frame
    void afDone(bool ok, int attemptId);   // v3.2：AF attempt 代次随结果回传，窗口校验旧代迟到结果
    void captured(const QString &path, int bytes, int err, int ms);
    void imageBufferReady(const QString &path, const QByteArray &jpeg);   // r33：缓冲一到（还没写盘）就通知窗口做预览
    void snapshotReady(const QByteArray &jpeg, int exifOrientation, const QString &path);   // 相机快照：拍摄瞬间的实际小图（JPEG，480×360）

public slots:
    void camCmd(int op, int a = 0, int b = 0, int c = 0, int d = 0, const QString &s = QString());   // v56：相机线程统一命令入口

private slots:
    void shutdownForExit();
    void onPowered(int serial);
    void continuePrepare();
    void onOpenTimeout();
    void onAfTimeout();
    void onCaptureTimeout();
    void onWriteTimeout();               // U8：缓冲到达后写盘看门狗（60s），卡死则作废旧 serial 并重建相机
    void rebuildAfterCaptureTimeout();   // v49：45s超时后强制重建相机，隔离旧ImageBufferReady
    void afterCapture();
    void onCaptureWriterFinished();
    void onCaptureWritten(int serial, const QString &path, int bytes, int rc, int ms);   // 后台写盘完成（带拍照代次）：置回 Ready 并恢复取景器
    void onLost(int serial);
    void onVfWatch();
    void onAsyncFail(int serial);
    void onVfGate();
    void onVfGateRestart();

private:
    friend class CamEnginePriv;
    void setState(State s);
    void emitFocusInfo();
    void emitFrameReady();
    void emitReadyInfo();
    void fail(const QString &what, int err);
    void applyAll();
    bool startVf();
    void teardown(bool keepWrite = false);
    void finishDetachedWrite();

    CamEnginePriv *d;
    QSize m_delivered;
public:
    QSize deliveredSize() const { return m_delivered; }   // from the JPEG SOF marker of the last shot
private:
    State m_state;
    QString m_lastError;
    QList<QSize> m_sizes;
    QList<int> m_sizeIdx;
    QSize m_capSize, m_want;
    QList<int> m_isoRates, m_evSteps;
    unsigned m_flashModes, m_wbModes, m_sceneModes, m_focusRanges;
    int m_maxZoom;
    unsigned m_adjMask;                  // r122-N8：ImageProcessing Adjust 支持位
    bool m_ndSupported;                  // r122-N8：808 Gos ND 私有接口存在
    bool m_hasAf;                        // r122-N8：支持 Single AF
    bool m_capsKnown;                    // r122-N8：onPowered 能力探测完成
    int m_iso, m_ev, m_wb, m_flash, m_scene, m_focusRange, m_zoom, m_jpegq, m_bright, m_contrast, m_sat, m_afLight;
    QImage m_frame;                         // 别名：最后一次成功 emit 的取景帧（保持 frame()/hostFrame 接口）
    QImage m_frameRing[3];                  // 三槽取景帧环：写入槽与 UI/待处理帧分离，避免 QImage::scanLine() 因共享引用逐帧 detach 深拷贝
    int m_frameWriteSlot;                   // 当前写入槽（仅相机线程；成功 emit 后轮换到下一槽）
    QAtomicInt m_frameNotifyPending;     // v64：同一时刻最多一帧排队，防UI忙时帧队列积压吃内存
    int m_frames;
    bool m_afPending;
    bool m_afContinuous;              // v5：本 pending 是 Continuous (CAF) 尝试；结果一到立刻发 Off
    bool m_afCafCandidate;            // v6：CAF 收到首个 err0 只算候选，静置400ms不复失才确认
    int m_afAttemptId;                  // v3.2：AF attempt 代次
    int m_afPendingAttempt;             // 本 pending AF 的代次（afDone 回传用）
    qint64 m_afStartMs;                 // 本次 startAf 时刻（过滤 cancel→新 start 间的过早旧事件）
    int m_openSerial;
    int m_captureSerial;                 // 拍照代次：旧一代写盘结果作废（capture() 自增，teardown/timeout 作废旧 writer）
    int m_captureOrient;                 // 本次拍摄的 EXIF Orientation（拍摄瞬间锁定）
    QList<QPointer<CapWriter> > m_writers;   // 在途写盘线程：QPointer 防野指针，析构时 wait/delete 收尾
    int m_vfLastProgress, m_vfRestarts;
    bool m_vfStalled;                    // v47：active=1 却无帧的卡死态，禁止再同步StopViewFinder
    QString m_failWhat; int m_failErr;
    int m_nextEv; bool m_hasNextEv;
    int m_focusModes, m_afLightSup;
    int m_landScreenMode;                // v76：UI线程构造时算好的横屏模式编号，相机线程 orientationOverride 只读此值
    GosClock m_evClock;
    bool m_vfPaused;
    int m_gateTrips, m_gateRun;
    GosClock m_gateClock;
    bool m_vfDirect;
    QRect m_directShown;
};

#endif
