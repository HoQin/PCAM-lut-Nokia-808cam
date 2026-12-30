// P cam - 纯拍照相机窗口（基于 ΔCam 汉化版改造，移除视频/远程/autotest）。
#include "resources_p.h"
#include "pcamwindow.h"
#include "startup_p.h"
#include <stdlib.h>   // 2026-12-24：退出收尾超时 force exit
#include "camengine.h"
#include "camsys.h"
#include "shotnames_p.h"
#include "tone.h"
#include "glog.h"
#include "senslevel.h"
#include "jpegmeta.h"
#include "noisered.h"
#include <QPainter>
#include <QPushButton>
#include <QWindowsStyle>
#include <QStyleOptionSlider>
#include <QStyle>
#include <string.h>
#include <math.h>
#include <QVBoxLayout>
#include <QPainterPath>
#include <QLinearGradient>
#include <QRadialGradient>
#include <QTransform>
#include <QHash>
#include <QPaintEvent>
#include <QMouseEvent>
#include <QTouchEvent>
#include <QKeyEvent>
#include <QTimer>
#include <QDateTime>
#include <QSettings>
#include <QVariant>
#include <QDesktopServices>
#include <QUrl>
#include <QDir>
#include <QDirIterator>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QBuffer>
#include <QPixmap>
#include <QApplication>
#include <QtAlgorithms>
#include <QSet>
#include <QDesktopWidget>
#include <QThread>
#include <QPointer>
#include <QAtomicInt>
#include <QMutex>
#include <QMutexLocker>
#include <QWaitCondition>
#ifdef Q_OS_SYMBIAN
#include <ecam.h>
#include <f32file.h>
#include <apgcli.h>
#include <apacmdln.h>
#include <apgtask.h>
#endif
#include "hostpath.h"
#ifdef Q_OS_SYMBIAN
#include <e32std.h>
#include <e32keys.h>
#include <hal.h>
#include <fcntl.h>
#include <unistd.h>
#include <e32property.h>   // 2026-12-23：只读查询自动锁/键盘锁 P&S 状态，定位FG0锁屏原因
#include <coemain.h>
#include <coecntrl.h>
#include <w32std.h>
#else
// build host: the few Symbian constants the window uses
struct CCamera { enum { EExposureNight = 0x1, EExposureSport = 0x8, EExposureVeryLong = 0x10, EWBDaylight = 0x1, EWBCloudy = 0x2, EWBTungsten = 0x4, EWBFluorescent = 0x8 }; };
enum { EStdKeyApplication1E = 0xe7, EStdKeyDevice7 = 0xab, EStdKeyIncVolume = 0xa2, EStdKeyDecVolume = 0xa3, EStdKeyApplicationC = 0xc0, EStdKeyApplicationD = 0xc1 };
#endif

// A late or missed S60 frame should not turn a 220 ms return into a jump.
// Each real tick moves the fallback past the next frame. Both drive the
// same elapsed-time calculation and stop together on input or completion.
class PcamZoomTimer : public QObject {
    QTimer frame, deadline;
public:
    PcamZoomTimer(QObject *owner,const char *slot) : QObject(owner) {
        frame.setInterval(16);
        deadline.setInterval(34);
        frame.setSingleShot(true);
        connect(&frame,SIGNAL(timeout()),&frame,SLOT(start()));
        connect(&frame,SIGNAL(timeout()),&deadline,SLOT(start()));
        connect(&deadline,SIGNAL(timeout()),&frame,SLOT(start()));
        connect(&frame,SIGNAL(timeout()),owner,slot);
        connect(&deadline,SIGNAL(timeout()),owner,slot);
    }
    bool isActive() const { return frame.isActive() || deadline.isActive(); }
    void stop() { frame.stop(); deadline.stop(); }
    void start() {
        frame.start();
        deadline.start();
    }
};

#include "window_strings.inc"
#include "window_preview.inc"
#include "window_develop_io.inc"
#include "window_appearance.inc"
#include "window_preview_color.inc"
#include "window_icons.inc"
#include "window_decode.inc"
void PcamStartup::run()
{
    PcamResources::Active active(PcamResources::Index);
    try {
        const int swept=devSweepStaleAux(drive,&stopped);
        const qint64 cleaned=age.elapsed();
        if (stopping()) return;
        scan(HP("E:/Pcam/luts"));
        if (stopping() || !valid) return;
        const qint64 scanned=age.elapsed();
        // Never fall back to a stale row when an explicit path went missing.
        if (enabled) {
            const int row=savedPath.isEmpty() ? savedIndex : files.indexOf(savedPath);
            if (row>=0 && row<files.size()) table.load(files.at(row));
        }
        if (stopping()) return;
        QImage image(":/car.jpg");
        if (!image.isNull()) base=image.convertToFormat(QImage::Format_RGB32);
        if (!base.isNull() && table.isValid()) {
            card=lutPreviewCardFrom(base);
            if (!card.isNull()) table.applyInto(card,graded);
        }
        GLOG(QString("STARTUP snapshot sweep=%1ms files=%2 scan=%3ms total=%4ms")
             .arg(cleaned).arg(swept).arg(scanned-cleaned).arg(age.elapsed()));
    } catch (...) {
        GLOG("STARTUP snapshot incomplete");
    }
}

PCamWindow::PCamWindow(bool direct, QWidget *parent, PcamStartup *startup) : QWidget(parent),
    m_startup(startup), m_startupOpen(false), m_startupTarget(SMain), m_startupRevision(0),
    m_direct(direct),
    m_pages(SMain), m_surf(m_pages.current()), m_mode(MPhoto), m_fg(true), m_keys(false), m_flash(0),
    m_timer(0), m_aspect(0), m_iso(0), m_scene(0), m_ev(0), m_wb(0), m_focus(0), m_zoomStep(0), m_sound(0),
    m_galleryTarget(0), m_saveLoc(0), m_afSound(1), m_setScroll(0), m_lutPreviewKey(-1),
    m_setLeftSel(-9999), m_afLight(true), m_screenBoost(false), m_logEnabled(true), m_langEn(false),
    m_boostBright(-1), m_af(0), m_shootAfterAf(false), m_halfDown(false), m_afShotPending(false),
    m_afRetry(0), m_afRetargetPending(false), m_afterShotHalf(false), m_fileNo(0), m_shots(0), m_count(0),
    m_lastBytes(0), m_lutOn(false), m_lutPreview(true), m_lutSel(-1), m_lutScroll(0),
    m_lutMarq(0),
    m_devDiscardPending(false), m_lutFolderSel(0), m_lutFoldScroll(0), m_lutFoldScroll0(0),
    m_lutPickGallery(false), m_lutPickSaving(false), m_lutPickSaveId(0), m_lutPickPrepReady(false),
    m_lutPickPrepId(0), m_lutFromGallery(false), m_lutPrevValid(false), m_lutPrevSel(-1),
    m_lutNativeChosen(false), m_lutPickSnapValid(false), m_lutPickSnapOn(false),
    m_lutPickSnapPrevValid(false), m_lutPickSnapNativeChosen(false), m_lutPickSnapSel(-1),
    m_lutPickSnapPrevSel(-1), m_lutPickHiBgPaused(false), m_lutScrFold(false), m_lutFoldRowsSel(-9999),
    m_lutFoldRowsCount(-1),
    m_optRowsSel(-9999), m_jpegQ(80), m_nr(0), m_grainEnabled(true), m_devDragNr(0), m_nrAtPress(0),
    m_nrBeforeZeroSwipe(0), m_devNrZeroAtPress(false), m_devOutNr(-1), m_devBusy(false),
    m_devFileReady(false), m_devPreviewStarted(false), m_devFinalizing(false), m_devBaseCached(false),
    m_devConfirmWait(false), m_devConfirmAfterBg(false), m_devFinalBgPending(false), m_devJobId(0),
    m_devFinalNr(0), m_nrReprocessAfter(false), m_devFinalWantsNr0(false), m_restore0AfterFinal(false),
    m_devJobNr(0), m_devPending(false), m_devFade(false), m_devRefine(false), m_afFallback(false),
    m_afFallbackOk(false), m_devFadeS(0),
    m_devFadeDur(kDevFadeMs), m_devShowLut(true), m_devStage(0), m_restore0Pending(false),
    m_devLastTapT(0), m_devNrZeroActive(false), m_lutLastTapT(0),
    m_lutLastTapPt(), m_devChoice(0), m_devCancel(false), m_cancelSec(5), m_lutWorker(0),
    m_nd(0), m_galleryIndex(0), m_galScanPending(false), m_galScroll(0), m_galLastScrollMs(0),
    m_galView(-1),
    m_optBgDirty(true), m_galDec(0), m_galSweepPending(false), m_thumbDec(0), m_galZoomAnimT(0),
    m_galZoomAnimFrom(1.0), m_galZoomAnimTo(1.0), m_galZoomAnimDur(0), m_galZoomAnimPanTo(),
    m_galFlingVX(0), m_galFlingVY(0),
    m_galFlingT(0), m_galTouchLastT(0), m_galFling(false), m_optKind(0), m_optSel(-1), m_optScroll(0),
    m_pressId(0), m_drag(false), m_scroll0(0), m_touchScr(false), m_listTapCancelled(false),
    m_touchTapHandled(false), m_touchScrolledList(false), m_kinSurf(0), m_kinSpeed(0), m_lastDy(0),
    m_tsN(0), m_kinAcc(0), m_comp(0), m_afLightTmp(false), m_scaledFrame(-1),
    m_sat(0), m_contrast(0), m_bright(0), m_adjOpen(false), m_adjResetTap(false), m_pressSwallowed(false),
    m_clickPageReady(m_pages.painted()), m_panelDownUntil(0), m_pickNeedMousePress(false),
    m_pickNeedTouchBegin(false), m_pickTouchHeld(false),
    m_lutRowsSel(-9999), m_isoSimActive(false), m_railLatestMtime(-1), m_railLatestNeedScan(true),
    m_railLatestRefreshPending(false), m_railIndex(0), m_railOpenPending(0), m_railRetried(false), m_railDec(0),
    m_railLatestWantPath(), m_railLatestWantMtime(-1), m_railDirty(true), m_barDirty(true),
    m_railPaintedPress(-1), m_railPaintedThumb(0), m_optTransT(0), m_optTrans(false),
    m_optTransClosing(false), m_optTransPrepared(false), m_optTransSwallowTouch(false),
    m_optTransFirstMs(0), m_optReopen(false), m_optTransFrames(0), m_optTransLastMs(0), m_optTransMaxGap(0),
    m_zoomUi(false), m_zoomSwPending(false), m_zoomSwApp(false), m_resizeTries(0), m_resizeGaveUp(false),
    m_firstPaintLogged(false), m_readyLogged(false), m_triedBaseline(false), m_postLossRecovery(false),
    m_setSel(0), m_setNote()
{
    setAttribute(Qt::WA_TranslucentBackground, m_direct);
    setAttribute(Qt::WA_OpaquePaintEvent, !m_direct);
    setAttribute(Qt::WA_NoSystemBackground);
    setAttribute(Qt::WA_AcceptTouchEvents, true);          // 启用触摸事件：列表滚动走触摸增量（比鼠标合成更顺滑）
    setAutoFillBackground(false);
    for (int i = 0; i < 8; i++) m_keyH[i] = -1;
    m_lutPreviewKey = -1; m_lutBaseCardKey = -1; m_savePending = false; m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock();
    m_diagWriter=0;
    m_settingsWriter = 0; m_exiting = false; m_lutLiveKey.clear();
    m_camThread = new QThread;                    // v61：独立相机线程
    m_waitingCamera = 0;
    m_cam = new CamEngine(0);
    m_afAttemptSnap = 0;
    m_focusModeSnap = 1; m_focusDistSnap = 0;
    m_useShownPreview = false;
    m_framesSnap = 0; m_lutLiveKey.clear();
    m_afDrainUntil = m_afTapMs = 0; m_afRearmPending=false;
    m_zoomSendCount = 0; m_zoomSendMS = 0; m_zoomAckMaxMS = 0; m_zoomTickLogged = false; m_zoomAfKeptLogged = false;
    m_baselineLeversOn = true;
    m_camState = CamEngine::Closed;
    // v86：v52加入的能力快照成员必须在构造时全部初始化；此前只靠首个readyInfo赋值，首次Ready前读它们是未初始化值(UB)
    m_sizesSnap.clear(); m_isoRatesSnap.clear(); m_evStepsSnap.clear();
    m_flashModesSnap = 0; m_wbModesSnap = 0; m_sceneModesSnap = 0; m_focusRangesSnap = 0;
    m_maxZoomSnap = 0; m_focusModesSnap = 0; m_afLightSupSnap = -1; m_capSizeSnap = QSize(); m_lastErrorSnap.clear(); m_vfDirectSnap = false;
    m_openPending = false;
    m_openSizeAfterReady = false;
    m_captureCmdPending = false;
    m_closeAfterCapturePending = false;
    m_fgCloseRetries = 0;
    m_discardRawDone = false;
    m_discardRequested = false;
    m_retryT = new QTimer(this);
    m_retryT->setSingleShot(true);
    connect(m_retryT, SIGNAL(timeout()), this, SLOT(retryCaptureAfterReopen()));
    m_reopenAfterSizeChange = false;
    m_orient = new SensLevel(this);
    connect(m_orient,SIGNAL(uiPose(int)),this,SLOT(requestUiPose(int)));
    m_orient->start();   // 加速度计定姿：失败则 orientation()=1（旧行为）
    connect(m_cam, SIGNAL(stateChanged(int)), this, SLOT(onCamState(int)));
    connect(m_cam, SIGNAL(frameReady(QImage)), this, SLOT(onFrame(QImage)));   // v55
    connect(m_cam, SIGNAL(afDone(bool,int)), this, SLOT(onAfDone(bool,int)));
    connect(m_cam, SIGNAL(focusInfo(int,int)), this, SLOT(onFocusInfo(int,int)));   // v54
    connect(m_cam, SIGNAL(readyInfo(QString,QString,QString,int,int,int,int,int,int,int,QString,int)), this, SLOT(onReadyInfo(QString,QString,QString,int,int,int,int,int,int,int,QString,int)));   // v57
    connect(m_cam, SIGNAL(errorText(QString)), this, SLOT(onErrorText(QString)));
    connect(m_cam, SIGNAL(zoomApplied(int,int,int,int)), this, SLOT(onZoomApplied(int,int,int,int)));   // v71/v73
    connect(m_cam, SIGNAL(captured(QString,int,int,int,QByteArray)), this, SLOT(onCaptured(QString,int,int,int,QByteArray)));
    connect(m_cam, SIGNAL(imageBufferReady(QString,QByteArray)), this, SLOT(onImageBuffer(QString,QByteArray)));   // r33
    connect(m_cam, SIGNAL(snapshotReady(QByteArray,int,QString)), this, SLOT(onDevSnapshot(QByteArray,int,QString)));   // 相机拍摄瞬间小图
    m_waitingCamera=m_cam; m_cam=0;
    startCameraOwner();
    m_anim = new QTimer(this); m_anim->setInterval(33); connect(m_anim, SIGNAL(timeout()), this, SLOT(onAnim()));   // 33ms：负片渐显与转圈流畅（不跟随真实处理状态）
    m_countT = new QTimer(this); m_countT->setInterval(1000); connect(m_countT, SIGNAL(timeout()), this, SLOT(onCountdown()));
    m_tick = new QTimer(this); m_tick->setInterval(10000); connect(m_tick, SIGNAL(timeout()), this, SLOT(onTick()));
    m_msgT = new QTimer(this); m_msgT->setSingleShot(true); connect(m_msgT, SIGNAL(timeout()), this, SLOT(msgClear()));
    m_cancelT = new QTimer(this); m_cancelT->setInterval(1000); connect(m_cancelT, SIGNAL(timeout()), this, SLOT(onCancelTick()));
    m_listTapTimer=new QTimer(this); m_listTapTimer->setSingleShot(true);
    connect(m_listTapTimer,SIGNAL(timeout()),this,SLOT(commitListTap()));
    m_panelTapTimer=new QTimer(this); m_panelTapTimer->setSingleShot(true);
    connect(m_panelTapTimer,SIGNAL(timeout()),this,SLOT(commitPanelTap()));
    connect(&m_slideTimer,SIGNAL(timeout()),this,SLOT(onUiSlideTick()));
    m_kinT = new QTimer(this); m_kinT->setInterval(16); connect(m_kinT, SIGNAL(timeout()), this, SLOT(onKin()));
    m_optTransT = new QTimer(this); m_optTransT->setInterval(16); connect(m_optTransT, SIGNAL(timeout()), this, SLOT(onOptTransTick()));   // 2026-12-25：选项页 192ms OutCubic 快照转场
    m_devZoomMotionT = new PcamZoomTimer(this,SLOT(onDevZoomMotion()));
    connect(&m_pinch.due,SIGNAL(timeout()),this,SLOT(onPinchFrame()));
    m_galZoomAnimT = new PcamZoomTimer(this,SLOT(onGalZoomAnim()));
    m_galT = new QTimer(this); m_galT->setInterval(50); connect(m_galT, SIGNAL(timeout()), this, SLOT(onGalTick()));   // v36：120→50ms，点击后全图解码/上屏更快到
    m_lutMarqT = new QTimer(this); m_lutMarqT->setInterval(80); connect(m_lutMarqT, SIGNAL(timeout()), this, SLOT(onLutMarq()));   // r48：LUT 名跑马灯
    m_lutBuildT = new QTimer(this); m_lutBuildT->setInterval(50); connect(m_lutBuildT, SIGNAL(timeout()), this, SLOT(onLutBuildTick()));   // r64：LUT 行补建
    m_lutWarmT = new QTimer(this); m_lutWarmT->setInterval(200); connect(m_lutWarmT, SIGNAL(timeout()), this, SLOT(onLutWarmTick())); m_lutWarmT->start();   // r69：静态页空闲预热 LUT 行位图（主界面取景时不再构建）
    m_saveDelayT = new QTimer(this); m_saveDelayT->setSingleShot(true); m_saveDelayT->setInterval(200); connect(m_saveDelayT, SIGNAL(timeout()), this, SLOT(flushPendingSave()));   // 2026-12-25：LUT交互后延迟写设置，让选中帧先上屏
    m_lutPickNoteT = new QTimer(this); m_lutPickNoteT->setSingleShot(true); m_lutPickNoteT->setInterval(5000); connect(m_lutPickNoteT, SIGNAL(timeout()), this, SLOT(onLutPickNoteTimeout()));   // beta：提示显示5秒后自动消失
    m_lutPickPrepDebounceT = new QTimer(this); m_lutPickPrepDebounceT->setSingleShot(true); m_lutPickPrepDebounceT->setInterval(1600); connect(m_lutPickPrepDebounceT, SIGNAL(timeout()), this, SLOT(onLutPickPrepDebounce()));   // U10：真正静置1600ms
    m_catalogTimer = new QTimer(this);
    m_catalogTimer->setSingleShot(true);
    connect(m_catalogTimer,SIGNAL(timeout()),this,SLOT(onLutCatalogTick()));
    m_lq.watch = new QTimer(this); m_lq.watch->setInterval(100);
    connect(m_lq.watch, SIGNAL(timeout()), this, SLOT(onLutQuickTick()));   // 线程结束通知的兜底及超时检查
    m_lutPickSaveWatchT = new QTimer(this); m_lutPickSaveWatchT->setInterval(1000); connect(m_lutPickSaveWatchT, SIGNAL(timeout()), this, SLOT(onLutPickSaveWatch()));   // U4
    m_devCaps.timer = new QTimer(this); m_devCaps.timer->setInterval(16);
    connect(m_devCaps.timer, SIGNAL(timeout()), this, SLOT(onDevCapsTick()));
    m_dh.timer = new QTimer(this); m_dh.timer->setSingleShot(true);
    connect(m_dh.timer, SIGNAL(timeout()), this, SLOT(onDevZoomHiTick()));
    m_devFinalWatchT = new QTimer(this); m_devFinalWatchT->setInterval(1000); connect(m_devFinalWatchT, SIGNAL(timeout()), this, SLOT(pollDevFinal()));   // U7
    m_devDiscardT = new QTimer(this); m_devDiscardT->setInterval(100); connect(m_devDiscardT, SIGNAL(timeout()), this, SLOT(retryDevDiscard()));   // 取消保存删除等待worker读完原片
    m_lutPickHiT = new QTimer(this); m_lutPickHiT->setInterval(60); connect(m_lutPickHiT, SIGNAL(timeout()), this, SLOT(onLutPickHiTick()));   // beta：轮询竖图LUT预览高清底图线程
    m_boostT = new QTimer(this); m_boostT->setInterval(1000); connect(m_boostT, SIGNAL(timeout()), this, SLOT(onBoostTick()));
    m_resumeT = new QTimer(this); m_resumeT->setSingleShot(true); m_resumeT->setInterval(50); connect(m_resumeT, SIGNAL(timeout()), this, SLOT(resumeVf()));   // r55：200→50ms，返回主界面更快恢复取景
    m_fgCloseT = new QTimer(this); m_fgCloseT->setSingleShot(true); m_fgCloseT->setInterval(800); connect(m_fgCloseT, SIGNAL(timeout()), this, SLOT(onFgCloseTimeout()));   // 2026-12-23：FG0宽限
    m_zoomT = new QTimer(this); m_zoomT->setSingleShot(true); m_zoomT->setInterval(25); connect(m_zoomT, SIGNAL(timeout()), this, SLOT(onZoomSend()));   // r73：40→25ms 合并下发，变焦响应更快（r74：connect 曾被行中注释吞掉 → 恢复）
    m_adjPaintT = new QTimer(this); m_adjPaintT->setSingleShot(true); m_adjPaintT->setInterval(16); connect(m_adjPaintT, SIGNAL(timeout()), this, SLOT(onAdjPaintTick()));   // r74：画面调节滑块合并刷新
    m_textureT = new QTimer(this); m_textureT->setInterval(16);
    connect(m_textureT, SIGNAL(timeout()), this, SLOT(deliverTexturePreview()));
    m_nrPaintT = new QTimer(this); m_nrPaintT->setSingleShot(true); m_nrPaintT->setInterval(16); connect(m_nrPaintT, SIGNAL(timeout()), this, SLOT(onNrPaintTick()));   // r75：质感调节滑块合并刷新
    m_nrPulseT = new QTimer(this); m_nrPulseT->setSingleShot(true); m_nrPulseT->setInterval(130); connect(m_nrPulseT, SIGNAL(timeout()), this, SLOT(onNrPaintTick()));   // r92：120ms 亮色脉冲到点补一帧（防亮黄旋钮残留）
    m_devFinalT = new QTimer(this); m_devFinalT->setSingleShot(true); m_devFinalT->setInterval(650); connect(m_devFinalT, SIGNAL(timeout()), this, SLOT(submitDevFinal()));   // r28：渐显 600ms 跑完后再启动全尺寸定稿（别抢 CPU）
    m_relockT = new QTimer(this); m_relockT->setSingleShot(true); m_relockT->setInterval(600); connect(m_relockT, SIGNAL(timeout()), this, SLOT(afRelock()));
    m_afRetargetT = new QTimer(this); m_afRetargetT->setSingleShot(true); connect(m_afRetargetT, SIGNAL(timeout()), this, SLOT(afRetargetStart()));   // v83
    m_galZoom = 1.0; m_galZoom0 = 1.0; m_galPinchDist0 = 1.0; m_galPan = QPointF(); m_galPan0 = QPointF(); m_galPinchCenter0 = QPointF(); m_galPanAtTouch = QPointF(); m_galPinching = false; m_galReanchor = false; m_galPinchTail = false; m_galPinchId0 = -1; m_galPinchId1 = -1; m_galZoomIdx = -1; m_galFitW = 0; m_galFitH = 0; m_lutPickHiDec = 0; m_lutPickHiPendingIdx = -1;
    m_afHasPoint = false;
    m_optSnap = false; m_optSnapTo = 0; m_optTapFromWheel = false;
    m_lutWorker = new LutWorker(this,cacheSavedRail); m_lutWorker->start(QThread::LowPriority);   // r41：后台冲洗线程改 Low —— 解码/降噪满载时让主线程（转圈动画）先跑，转圈不卡
    qRegisterMetaType<QImage>("QImage");    // 跨线程回传预览图
    qRegisterMetaType<QStringList>("QStringList");   // HDR 回调携带临时文件清单（不注册则队列投递被静默丢弃）

    loadSettings();
    { GosClock t; t.start();
      m_cancelPanel=makeDiscardPanel();
      GLOG(QString("DEV init panel ready=%1 build=%2ms").arg(!m_cancelPanel.isNull()?1:0).arg(t.elapsed())); }
    m_tilePool.setMaxThreadCount(1);
    m_settingsWriter = new SettingsWriter();
    // 官方 cxengine 的 still 提示音路径：capture.wav=快门声，autoFocus.wav=对焦成功声。
    // 放在只读 Z 盘：不依赖 E:/Pcam/focus.wav，USB 大容量储存占用 E 盘时也不会丢文件。
    { g_tone = new Tone; const QString sp("Z:/system/sounds/digital/capture.wav"); g_tone->prepare(sp); g_tone->setVolumePercent(100); GLOG(QString("SHUTTER TONE prepare %1 exists=%2 volume=100").arg(sp).arg(QFile::exists(sp) ? 1 : 0)); }
    { const QString fp = HP("E:/Pcam/focus.wav"); if (!QFile::exists(fp)) QFile::copy(":/focus.wav", fp);
      const QString ap("Z:/system/sounds/digital/autoFocus.wav");
      const QString tp = QFile::exists(ap) ? ap : fp;   // 系统音不可读时回退到旧的内嵌提示音
      g_focusTone = new Tone; g_focusTone->prepare(tp); g_focusTone->setVolumePercent(afSoundPercent(m_afSound));
      GLOG(QString("FOCUS TONE prepare %1 exists=%2 level=%3 fallback=%4").arg(tp).arg(QFile::exists(tp) ? 1 : 0).arg(m_afSound).arg(tp == fp ? 1 : 0)); }
    if (m_startup && !m_startup->settled()) {
        // A late card should not hold up window display. The watchdog also
        // handles a missing finished event and Qt's thread teardown interval.
        m_startupWatch.setSingleShot(true);
        connect(&m_startupWatch,SIGNAL(timeout()),this,SLOT(onStartupReady()));
        connect(m_startup,SIGNAL(finished()),this,SLOT(onStartupReady()),Qt::QueuedConnection);
        m_startupWatch.start(25);
    } else { restoreStartupSnapshot(m_startup); m_startup=0; }
    m_tick->start();
    applyScreenBoost();                              // r20：启动时若开着「屏幕高亮」则生效
    GLOG(QString("STARTUP window built at %1 ms (vf %2)").arg(startClock ? startClock->elapsed() : -1).arg(m_direct ? "direct" : "bitmap"));
    QTimer::singleShot(120, this, SLOT(openEngine()));
}

// Until start succeeds the engine stays on its creating thread, unopened
// and unreachable by camSend. A foreground open can retry the same owner.
bool PCamWindow::startCameraOwner()
{
    if (m_cam) return true;
    if (!m_waitingCamera || !m_camThread) return false;
    if (!m_camThread->isRunning()) m_camThread->start(QThread::NormalPriority);
    if (!m_camThread->isRunning()) { GLOG("CAM owner failed to start"); return false; }
    if (!connect(m_camThread,SIGNAL(finished()),m_waitingCamera,SLOT(deleteLater()))) return false;
    m_waitingCamera->moveToThread(m_camThread);
    if (m_waitingCamera->thread()!=m_camThread) {
        disconnect(m_camThread,SIGNAL(finished()),m_waitingCamera,SLOT(deleteLater()));
        return false;
    }
    m_cam=m_waitingCamera; m_waitingCamera=0;
    return true;
}

// Exit only. Never destroy a running Qt thread or wait indefinitely.
static void exitWaitThread(QThread *t, const char *name)
{
    if (!t) return;
    if (!t->wait(3000)) {
        // A forced exit here would also kill a copied original mid-write,
        // even when a different worker timed out first. Match the settings
        // writer's bounded grace period only while CapWriter is running.
        const bool writing = PcamResources::active(PcamResources::Capture) > 0;
        if (writing) {
            GLOG(QString("EXIT %1 slow with original still writing, allow another 12000ms").arg(name));
            if (t->wait(12000)) return;
        }
        // 2026-12-24：绝不terminate正在跑Qt/QImage/ECam/持日志锁的线程（可能死锁或破坏堆）。
        // 超时说明退出收尾确实卡住：flush日志后进程立即退出，由OS统一回收线程/相机资源，避免整机界面永久冻结。
        GLOG(QString("EXIT %1 wait TIMEOUT %2ms -> force process exit").arg(name).arg(writing ? 15000 : 3000));
        glogFlush();
        ::exit(0);
    }
}

PCamWindow::~PCamWindow()
{
    if (m_startup) {
        m_startupWatch.stop();
        m_startup->requestStop();
        exitWaitThread(m_startup,"startup");
        m_startup->releaseSnapshot();
        m_startup=0;
    }
    m_catalogTimer->stop();
    m_catalog.cancel();
    exitWaitThread(&m_catalog,"LUT catalog");
    m_textureT->stop();
    LutWorker *closingPicks=m_lutWorker;
    PcamTexturePreview *closingPreview=m_lutWorker ? &m_lutWorker->texture : 0;
    if (closingPreview) closingPreview->shutdown();
    suspendRailWork();
    suspendGalleryReads();
    if (m_lutPickHiDec) m_lutPickHiDec->requestStop();
    cancelLutQuick();
    m_devCaps.reset();
    m_dh.timer->stop();
    if (m_dh.reader) m_dh.reader->requestStop();   // 等最后一次正式存图排空，再等预览线程
    m_dh.image = QImage();
    // 退出时先把延迟快照交给原写线程，和成片、相机排空并行。此前失败时补交当前值。
    if (m_settingsWriter && m_settingsWriter->failed()) m_savePending = true;
    flushPendingSave();
#ifdef Q_OS_SYMBIAN
    if (m_boostT) m_boostT->stop();
    if (m_boostBright >= 0) {                        // r100：退出时恢复原亮度（只有先前 HAL::Set 成功才 != -1）
        TInt e = HAL::Set(HALData::EDisplayBrightness, m_boostBright);
        GLOG(QString("BOOST brightness restore at exit -> %1 (err %2)").arg(m_boostBright).arg(e));
        m_boostBright = -1;
    }
#endif
    if (m_lutWorker) {
        // U1/U20：先停止新的 UI 定时器与定时重排，再由 worker 自己排空当前/最后一个定稿任务。
        // 保留用户明确要求的保存。未点保存的预执行无需在退出时继续编码。
        // detachOwner 先解绑窗口，排空期间/迟到的回调不再触碰正在析构的界面对象。
        // A foreground timer and its background deferral represent the same
        // pending final. Do not abort a usable job before its successor is accepted.
        const bool deferred = m_devFinalBgPending || m_devConfirmAfterBg ||
                              (m_devFinalT && m_devFinalT->isActive());
        if (m_lutPickSaveWatchT) m_lutPickSaveWatchT->stop();
        if (m_lutPickPrepDebounceT) m_lutPickPrepDebounceT->stop();
        if (m_devFinalWatchT) m_devFinalWatchT->stop();
        if (m_devFinalT) m_devFinalT->stop();
        const bool waiting = m_devConfirmWait && m_devChoice != 2 && !m_devCancel;
        const int desired = (waiting || m_devConfirmAfterBg) && m_devNrZeroActive ? 0 : m_nr;
        const bool pending = deferred && !m_devFinalizing && m_devOut.isEmpty();
        const bool superseded = waiting && (!m_devFinalizing || m_devFinalNr != desired);
        if ((pending || superseded) && m_surf == SDev && m_devFileReady && !m_devBusy &&
            m_devChoice != 2 && !m_devCancel && !m_devDiscardPending && !m_discardRequested &&
            !m_discardRawDone && m_pressId != 31 && m_pressId != 32 && !cachedZeroSelected() &&
            m_lut.isValid() && !m_devPath.isEmpty() && !m_devOutPath.isEmpty()) {
            // Only queue this capture. A same-size replacement can keep its date.
            const bool same = !m_devRawSample.isEmpty() && m_lastBytes > 0 &&
                QFileInfo(m_devPath).size() == m_lastBytes &&
                m_devRawStamp == m_devPath + "|" + lutInputStamp(m_devPath) &&
                PcamPhoto::Frame::unchanged(m_devPath,m_devRawSample);
            if (same && m_lutWorker->submit(m_lut,m_devPath,m_devOutPath,false,m_jpegQ,desired,
                    true,m_devJobId+1,m_devRawSample,false,false,false,m_bright,m_contrast,m_sat,
                    m_grainEnabled,m_devRawStamp)) {
                ++m_devJobId;
                m_devFinalizing = true;
                m_devFinalNr = desired;
                GLOG(QString("EXIT queued latest final nr=%1 id=%2").arg(desired).arg(m_devJobId));
            } else GLOG("EXIT final not queued, keep original and existing output");
        }
        m_lutWorker->beginDrain(m_lutPickSaving ? 0 : m_lutPickPrepId);
        m_lutWorker->detachOwner();
        GLOG("EXIT draining LUT worker (keep last final, wait up to 90000ms)...");
        const qint64 wt0 = QDateTime::currentMSecsSinceEpoch();
        if (m_lutWorker->wait(90000)) {
            GLOG(QString("EXIT lut worker drain done in %1ms").arg(QDateTime::currentMSecsSinceEpoch() - wt0));
            m_lutWorker = 0;
        } else {
            // 排空超时（解码/编码确实不可中断）：才退回到强制中止，并给 3 秒收尾；仍卡住则 flush 日志后退出进程。
            GLOG("EXIT lut worker drain TIMEOUT 90000ms -> abort + wait 3000ms");
            devCommit.cancelDrainedWriter();
            if (m_lutWorker->wait(3000)) {
                GLOG("EXIT lut worker stopped after drain timeout");
                m_lutWorker = 0;
            } else {
                GLOG("EXIT lut worker stop TIMEOUT 3000ms -> flush log + force process exit");
                glogFlush();
                ::exit(0);
            }
        }
    }
    // LutWorker remains a QObject child through the window destructor.
    // Its preview is independent of the final writer and was signalled above.
    exitWaitThread(closingPreview,"texture preview");
    // A queued publish has already run during drain. Its failure must also
    // be final. Submit only if the UI never got the preparation callback.
    if (m_lutPickSaving && closingPicks) {
        const int id=m_lutPickPrepId;
        PcamFinalReceipt r;
        const bool sent=m_lutPickSaveId>0 ? m_lutPickSaveId==id :
            closingPicks->publishPick(id,m_lutPickPath,m_lutPickPrepTmp,m_lutPickInputStamp,
                                      m_sdDrive,&uniqueLutPickPath,m_lutPickInputSample,true);
        if (sent && closingPicks->takePublished(id,r) && r.ok && !r.output.isEmpty() &&
            r.source==m_lutPickPath && r.stamp==m_lutPickInputStamp) {
            GLOG(QString("EXIT LUTPICK save materialized -> %1").arg(r.output));
            m_lutPickPrepTmp.clear(); m_lutPickSaving=false;
            commitLutForPick();
        } else GLOG("EXIT LUTPICK save unavailable or rejected");
    }
    if (m_dh.reader) {
        exitWaitThread(m_dh.reader, "dev zoom");
        delete m_dh.reader; m_dh.reader = 0;
    }
    finishCachedZeroOnExit();
    // r88：正常退出：worker 已停（不会再有在途提交）→ 只清当前照片的 .nr0 与临时文件；原片与已提交的 *_LUT.jpg 保留。
    // 退出只清理当前会话，避免枚举整册和误动其他写入者的文件。
    devCleanupFiles(m_devPath, m_discardRequested && m_discardRawDone);
    GLOG("EXIT dev cleanup returned");

    // v39：所有 GalDec 都等真正结束再 delete（等待 2s 超时即脱管会让线程在 app 析构后仍访问 Qt/GLOG）。
    m_railIndex.shutdown(exitWaitThread,"rail index");
    m_galleryIndex.shutdown(exitWaitThread,"gallery index");
    m_galDec.shutdown(exitWaitThread,"gal dec");
    m_thumbDec.shutdown(exitWaitThread,"thumb dec");
    if (m_lq.job) { exitWaitThread(m_lq.job, "LUT quick"); delete m_lq.job; m_lq.job = 0; }
    if (m_lutPickHiDec) { m_lutPickHiDec->requestStop(); exitWaitThread(m_lutPickHiDec, "lutPickHi dec"); delete m_lutPickHiDec; m_lutPickHiDec = 0; }   // beta：竖图预览底图线程退出前等完
    m_railDec.shutdown(exitWaitThread,"rail dec");
    GLOG("EXIT dec threads done");
    if (m_camThread) {   // v61/v77：关闭相机线程；CamEngine由线程 finished→deleteLater 在自己的线程销毁
        if (m_cam) {
            if (m_camState != CamEngine::Closed) {
                // Quit in camera-thread order after close(). No GUI spin or wall-clock loop.
                if (QMetaObject::invokeMethod(m_cam, "shutdownForExit", Qt::QueuedConnection))
                    m_camThread->wait(250);
            } else GLOG("EXIT camera already Closed -> skip CmdClose; just quit camera thread");
            m_camThread->quit(); exitWaitThread(m_camThread, "camera");
            GLOG("EXIT camera thread wait done");
            m_cam = 0;   // 对象已由finished→deleteLater销毁，禁止在UI线程再delete
        } else { m_camThread->quit(); exitWaitThread(m_camThread, "camera"); GLOG("EXIT camera thread wait done"); }
        delete m_camThread; m_camThread = 0;
    }
    delete m_waitingCamera; m_waitingCamera=0; // only if ownership never transferred
    GLOG("EXIT camera thread done");
    // 此时退出中的择图提交也已入队。实机慢盘单次超过 6s，给在写和最新两份快照留有界时间。
    m_exiting = true;
    // No worker owns a window reference. Let a pending file close before the logger shuts down.
    if (m_diagWriter) {
        if (!m_diagWriter->wait(12000)) exitWaitThread(m_diagWriter,"diag export");
        delete m_diagWriter; m_diagWriter=0;
    }
    if (m_settingsWriter) {
        if (!m_settingsWriter->finish(3000)) {
            GLOG("EXIT settings writer slow after 3000ms -> allow another 12000ms");
            if (!m_settingsWriter->finish(12000)) {
                GLOG("EXIT settings writer wait TIMEOUT 15000ms -> flush log + force process exit");
                glogFlush();
                ::exit(0);
            }
        }
        if (m_settingsWriter->failed()) GLOG("EXIT settings save FAILED after drain");
        delete m_settingsWriter; m_settingsWriter = 0;
    }
    // Both producers, required saves and the camera have retired.
    // Symbian's QtCore import library lacks waitForDone(int). Both
    // producers are joined; tryStart never leaves a queued job.
    GosClock drain; drain.start();
    // The LUT table writer runs on the global pool with an Auxiliary permit.
    while ((m_tilePool.activeThreadCount()>0 || PcamResources::active(PcamResources::Auxiliary)) && drain.elapsed()<3000) {
#ifdef Q_OS_SYMBIAN
        User::After(10000);
#else
        QThread::yieldCurrentThread();
#endif
    }
    if (m_tilePool.activeThreadCount()>0 || PcamResources::active(PcamResources::Auxiliary)) {
        GLOG("EXIT cache writer wait TIMEOUT 3000ms -> force process exit");
        glogFlush();
        ::exit(0);
    }
    m_tilePool.waitForDone();
    if (g_tone) { delete g_tone; g_tone = 0; }   // v1.22 r120 修订：修复开启快门声时 Tone 泄漏
    if (g_focusTone) { delete g_focusTone; g_focusTone = 0; }
    glogFlush();   // 2026-12-25：日志批量缓冲；析构尾部 EXIT 行落盘（main 的 exit 行 flush 早于窗口析构）
}

#include "window_preferences.inc"
#include "window_camera.inc"
#include "window_foreground.inc"
#include "window_shoot.inc"
#include "window_focus.inc"
#include "window_capture.inc"
#include "window_hardware_keys.inc"
#include "window_navigation.inc"
#include "window_lut_library.inc"
#include "window_texture.inc"
#include "window_discard.inc"
#include "window_pick_preview.inc"
#include "window_detail.inc"
#include "window_develop_result.inc"
#include "window_pointer.inc"
#include "window_events.inc"
#include "window_motion.inc"
#include "window_frame.inc"
#include "window_overlays.inc"
#include "window_bars.inc"
#include "window_zoom.inc"
#include "window_lut_view.inc"
#include "window_pick_save.inc"
#include "window_shortcuts.inc"
#include "window_gallery_session.inc"
#include "window_gallery_queue.inc"
#include "window_gallery_view.inc"
#include "window_gallery_tap.inc"
#include "window_wheel.inc"
#include "window_wheel_animation.inc"
#include "window_preferences_view.inc"
#include "window_rail.inc"
#include "window_diagnostics.inc"
#include "window_develop_view.inc"
#include "window_develop_controls.inc"
