// P cam - 纯拍照相机（基于 ΔCam 汉化版改造）：主取景界面、LUT 套色、模式、手动面板。
#ifndef PCAMWINDOW_H
#define PCAMWINDOW_H
#include <QWidget>
#include <QImage>
#include <QPixmap>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QByteArray>
#include <QStringList>
#include <QHash>
#include <QSet>
#include <QVector>
#include <QTimer>
#include <QRunnable>
#include <QScopedPointer>
#include "gosclock.h"
#include "galleryphoto_p.h"
#include "cameraops_p.h"
#include "idlework_p.h"
#include "upright.h"
#include "pages_p.h"
#include "devintent_p.h"
#include "devraster_p.h"
#include "lutcatalog_p.h"
#include "devviewport_p.h"
#include "devfade_p.h"
#include "lutbackdrop_p.h"
#include "lut.h"

#define DCAM_VERSION "1.22"

class PcamZoomTimer;
class CamEngine;
class PcamStartup;
class LutQuickJob;
class LutWorker;
class SettingsWriter;
class GalDec;
class GalleryIndex;
class RailIndex;
class DevZoomDec;
class SensLevel;

#include <QThread>
#include "galleryjobs_p.h"
class PCamWindow : public QWidget
{
    Q_OBJECT
public:
    explicit PCamWindow(bool direct, QWidget *parent = 0, PcamStartup *startup = 0);
    ~PCamWindow();
    void hwKey(int scan, bool down);
    void setForeground(bool fg);
    void observeGridPointer(int phase, int id, const QPoint &raw);
#ifdef Q_OS_SYMBIAN
    void noteGridWindow(int type, int subType = -1, int id = -1, qint64 stamp = 0);
    void observeNativePointer(int id,PcamNativeRelease::Phase phase,qint64 stamp) {
        if (m_fg) m_ui.contacts.native.observe(id,phase,stamp);
    }
private:
    struct GridDelivery {
        int total, pointer, primary, down, drag, up, other, lastType, lastSub;
        int frames, paintMax, tickMax, releases;
        GosClock lastDown,lastPulse;
        qint64 serverDown;
        GridDelivery() : total(0), pointer(0), primary(0), down(0), drag(0), up(0),
            other(0), lastType(-1), lastSub(-1), frames(0), paintMax(0), tickMax(0), releases(0), serverDown(0) {}
    } m_gridDelivery;
public:
#endif
    static GosClock *startClock;

protected:
    bool event(QEvent *e);              // 触摸滚动（SOpt/SLut/SGallery 顺滑滑动）
    void customEvent(QEvent *e);
    void paintEvent(QPaintEvent *);
    void mousePressEvent(QMouseEvent *);
    void mouseMoveEvent(QMouseEvent *);
    void mouseReleaseEvent(QMouseEvent *);
    void keyPressEvent(QKeyEvent *);        // 实体键（相机半按对焦 / 全按拍照 / 音量键变焦）
    void keyReleaseEvent(QKeyEvent *);

private slots:
    void requestUiPose(int value);
    void applyUiPose();
    void onUiSlideTick();
    void onStartupReady();
    void openEngine();
    void openEngineDeferred();   // v82：延后开的10ms间隙保持m_openPending锁
    void onCamState(int);
    void onFocusInfo(int,int);
    void onZoomApplied(int,int,int,int);
    void onReadyInfo(const QString&,const QString&,const QString&,int,int,int,int,int,int,int,const QString&,int);
    void onErrorText(const QString&);
    void onFrame(const QImage &frame);
    void onAfDone(bool, int attemptId);
    void onCaptured(const QString &path, int bytes, int err, int ms, const QByteArray &rawSample);
    void onImageBuffer(const QString &path, const QByteArray &data);   // r33：相机缓冲一到 → 立即开始 800 宽预览（不等写盘）
    void onDevSnapshot(const QByteArray &jpeg, int orient, const QString &path);   // 相机拍摄瞬间小图（CCameraSnapshot）→ 冲图页快速真图
    void onAnim();
    void onCountdown();
    void onTick();
    void msgClear();
    void applyLutTo(const QString &path);
    void nrReprocess();                                          // r15：降噪滑块改动 → 重新冲洗（后台线程）
    bool takeInFlightZero();
    void nrRestore0();                                           // r17：滑块回 0 → 恢复 0 档备份（不运算）
    void lutStage(const QString &src, int st, int jobId);       // 冲洗阶段：1显影 2调色 3保存（jobId 校验防陈旧回调）
    void lutDone(const QString &src, const QString &dst, bool ok, int jobId, bool nrSkipped);
    void onLutPickSaveDone(const QString &src, const QString &dst, bool ok, int jobId);   // beta：LUT库择图套色保存完成
    void onLutPickPrepDone(const QString &src, const QString &dst, bool ok, int jobId);   // 2026-12-23：选LUT后立即全尺寸预执行完成（temp命名）
    void onLutPickNoteTimeout();        // beta：LUT库操作提示5秒自动清除，恢复LUT名称
    void onLutCatalogTick();
    void onLutQuickTick();
    void onLutPickPrepDebounce();       // U10：选LUT后真正静置1600ms才启动全尺寸预执行
    void onLutPickSaveWatch();          // U4：择图保存看门狗（worker失联/超时解锁）
    void onDevZoomHiTick();
    void onDevCapsTick();
    void onDevFinalReady(int id);
    void pollDevFinal();
    void onDevFinalWatch();             // U7：冲图全尺寸定稿看门狗
    void retryDevDiscard();             // 取消保存时worker正读原片：等其结束后重试全部删除
    void edgeBackSwipe();               // 左缘右滑返回（鼠标/触摸列表页共用）

    void onLutPickHiTick();            // beta：轮询竖图高分辨率预览底图解码完成并替换
    void onDevPreviews(const QString &src, const QImage &base, const QImage &neg, const QImage &graded, int jobId);
    void submitDevFinal();                                       // r28：650ms 渐显后 → 自动提交全尺寸定稿（后台）
    void resumeVf();                                            // 延迟恢复取景器（避开引擎捕获回调窗口，防界面撕裂）
    void onFgCloseTimeout();                                    // 2026-12-23：FG0 800ms宽限后仍后台才真正关相机
    void afRelock();                                            // 静默自动锁焦：回到拍摄界面后提前对好焦（消除快门时二次对焦）
    void retryCaptureAfterReopen();                              // 2026-12-25：-18自动重开Ready后仅自动重拍一次
    void afRetargetStart();                                     // v4：等旧 AF 排空后，从最新用户点重新开始
    void afterAfCapture();                                      // 官方100ms延时后复核再拍
    void onCancelTick();                                        // 「全部不保留」读秒
    void onKin();                                               // 惯性滚动衰减
    void onOptTransTick();                                     // 2026-12-25：选项页 192ms OutCubic 快照转场 tick
    void onDevZoomMotion();
    void onPinchFrame();
    void onGalZoomAnim();                                      // 2026-12-25：双击缩放动画
    void onDiagExportFinished();
    void commitListTap();
    void commitPanelTap();
    void onGalTick();                                           // 素材库缩略图后台逐张解码
    void onRailDecDone();                                       // 2026-12-23：rail最新缩略图后台解码完成（不阻塞取景框返回）
    void onGalleryIndexDone();
    void onRailIndexDone();
    void finishGalleryOpen();                                  // 图库页先画出来后再 scan/pause
    void refreshRailLatest();                                  // 延后扫描最新照片并解码入口缩略图（不挡退页首帧）
    void onLutMarq();                                           // r48：LUT 名横向循环滚动 tick
    void onLutBuildTick();                                      // r64：LUT 行后台补建 tick
    void onLutWarmTick();                                       // r69：静态页空闲预热 LUT 行位图 tick
    void flushPendingSave();                                    // 2026-12-25：延迟保存到点/离页/退后台/退出时落盘
    void onZoomSend();                                          // r65：变焦合并下发 tick
    void onAdjPaintTick();                                      // r74：画面调节滑块 25ms 合并刷新 tick
    void deliverTexturePreview();
    void onNrPaintTick();                                       // r75：质感调节滑块 25ms 合并刷新 tick
    void enterDevNow();                                         // 闪光灯闪完后立即进入冲洗界面（视觉流程提前运转）
    void applyScreenBoost();                                    // r20：屏幕高亮开关生效/恢复（亮度 + 防熄屏）
    void onBoostTick();                                         // r20：高亮期间 1s 重置活动计时

public:
    enum Surface { SMain = 0, SLut, SModes, SDev, SGallery, SOpt, SSettings };
    enum Mode { MPhoto = 0, MNight, MCount };

private:
    PcamPageGuard<GosClock> m_pageGuard;
    // ---- state
    void restoreStartupSnapshot(PcamStartup *job);
    PcamStartup *m_startup;
    QTimer m_startupWatch;
    bool m_startupOpen;
    Surface m_startupTarget;
    unsigned m_startupRevision;
    bool m_direct;                  // viewfinder straight to the display (ini vf=direct, default)
    bool startCameraOwner();
    CamEngine *m_waitingCamera;
    CamEngine *m_cam;
    QThread *m_camThread;               // v61：camera-owner 线程，持有CamEngine
    int m_camState;                      // v50：UI本地相机状态快照，取代同步 m_cam->state() 读取
    bool m_openPending;                  // v62：已向相机线程发过open，等待Opening/Ready前不接受重复openEngine
    bool m_openSizeAfterReady;           // v90fix(同V90包内修订)：重开/Opening期间点了顶部尺寸条，等Ready后再自动打开尺寸页，避免用过渡态建空页
    bool m_captureCmdPending;            // v74：CmdCapture已发出、等待Capturing/拒绝回调；防异步窗口重复拍摄
    PcamCaptureRecovery m_recovery;
    QTimer *m_retryT;
    void cancelPendingRetry();
    int m_fgCloseRetries;                // Failed Close posts in this background interval.
    bool m_closeAfterCapturePending;     // 切后台时 Capturing/CmdCapture 在途：延迟到 onCaptured 终态再关相机，避免固件取消丢片/假失败
    bool m_reopenAfterSizeChange;        // v63：切尺寸时先关后开，Closed不能清掉待开标记
    int m_afAttemptSnap;                 // v53：UI本地AF代次
    int m_focusModeSnap, m_focusDistSnap; // v54：UI本地对焦模式/距离
    QImage m_frameSnap;                  // v51：UI本地取景帧快照，取代直接引用 m_cam->frame()
    int m_framesSnap;                    // v58：UI本地帧计数（只用于取景缩放缓存去重）
    PcamZoomTransfer m_zoomTransfer;
    int m_zoomSendCount; qint64 m_zoomSendMS, m_zoomAckMaxMS;   // 同版修订：变焦手势遥测（仅松手摘要，不打高频日志）
    bool m_zoomTickLogged, m_zoomAfKeptLogged;                 // 同版修订：每次手势只记首次日志，避免GLOG同步flush拖慢变焦
    bool m_baselineLeversOn;            // v60：UI侧记录baseline lever是否仍启用
    QList<QSize> m_sizesSnap;            // v52：UI侧相机能力快照（onCamState Ready 时更新）
    QList<int> m_evStepsSnap, m_isoRatesSnap;
    unsigned m_flashModesSnap, m_wbModesSnap, m_sceneModesSnap, m_focusRangesSnap;
    int m_maxZoomSnap, m_focusModesSnap, m_afLightSupSnap;
    QSize m_capSizeSnap;
    QString m_lastErrorSnap;
    bool m_vfDirectSnap;
    SensLevel *m_orient;            // 加速度计拍照方向（EXIF Orientation）
    PcamNavigation<Surface> m_pages;
    const Surface &m_surf;
    PcamFrameState m_frames;
    int m_mode;
    bool m_fg, m_keys;
    int m_keyH[8];
    // photo settings
    int m_flash, m_timer, m_aspect, m_iso, m_scene, m_ev, m_wb, m_focus, m_zoomStep, m_sound;
    int m_galleryTarget, m_saveLoc, m_afSound;   // v13：图库入口0内置/1系统；存图0自动/1手机/2卡；对焦提示音
    int m_setScroll;                             // v18：设置页滚动偏移
    QImage m_setLeftCache;   // 2026-12-24：设置左列11项预渲染缓存（只随选中项失效）
    PcamLutBackdrop m_lutBackdrop;
    QImage m_lutPreviewCard;   // 2026-12-25：LUT右侧340×222预览(成片LUT态)已平滑缩放缓存，滚动直接贴图
    qint64 m_lutPreviewKey;
    QImage m_lutCardBase;      // 2026-12-25：同尺寸的「原片」预览卡缓存；与LUT态各自缓存，原片↔效果切换不再重新平滑缩放
    qint64 m_lutBaseCardKey;
    int m_setLeftSel;
    bool m_afLight;                 // 闪光灯辅助对焦开关
    bool m_screenBoost;             // r20：设置页「屏幕高亮」开关（ini boost）
    bool m_logEnabled;              // 同版修订：运行日志总开关；无历史键时沿用旧行为记录，仅用户拨动后写 ini logEnabled
    bool m_langEn;                  // 界面语言：false=中文，true=English（设置页语言项，即时切换并持久化）
    int m_boostBright;              // r20：开启前读到的系统亮度（-1=未接管）；关闭/切后台时恢复
    // runtime
    int m_af;                       // 0 idle, 1 focusing, 2 locked, 3 failed
    // No ECam id on OptimalFocus. Keep a short drain only for cancelled live attempts.
    qint64 m_afDrainUntil, m_afTapMs;
    bool m_afRearmPending;
    QPoint m_afPt;
    bool m_afHasPoint;              // true=m_afPt 是用户触摸点；false=无点(官方 ROI=-1,-1，不设1x1)
    bool m_shootAfterAf, m_halfDown;
    bool m_afShotPending;             // AF结果后100ms抓拍令牌：AF被用户点按/变焦短暂改动也不能丢快门
    int m_afRetry;                  // 未按快门时，点对焦失败可用同一焦段的框选区域重试一次
    bool m_afRetargetPending;       // v4：点按抢占后等旧 AF 事件排空（180ms）再 start，避免迟到 OptimalFocus 冒充新代
    bool m_afterShotHalf;           // v4：半按保持拍到→松键后补做“拍后重确认”（不把旧锁留到下一张）
    int m_fileNo, m_shots;
    QString m_sdDrive;              // 储存卡盘符（ini sddrive，默认 F）；照片优先存卡，无卡回退 E 盘
    int m_count;                    // self-timer seconds left, 0 = none
    QString m_msg, m_gallerySavedPath;
    QString m_bgCaptureError;
    int m_lastBytes;
    // LUT（软件 3D LUT 套色，参考 sony-lut-camera）
    Lut m_lut;                      // 当前加载的 LUT
    bool m_lutOn;                   // LUT 总开关
    bool m_lutPreview;              // 取景实时套 LUT 预览
    QStringList m_lutFiles;         // E:/Pcam/luts 下的 .cube 文件（递归，含子文件夹）
    QStringList m_lutPins;          // r47：置顶(收藏)的 LUT 完整路径，最新置顶在最前
    QString m_lutPath;             // r87：当前选中 LUT 的完整路径（跨重扫保持选择）
    int m_lutSel;                   // 当前选中索引（-1 = 无）
    int m_lutScroll;                // LUT 右栏列表滚动偏移（像素）
    int m_lutMarq;                  // r48：LUT 名称跑马灯滚动偏移（px）
    QTimer *m_lutMarqT;             // r48：跑马灯定时器（仅 LUT 页 & 有长名时运行）
    QTimer *m_lutBuildT;            // r64：LUT 行后台补建定时器（可见区先建，其余默默补）
    QTimer *m_lutWarmT;             // r69：静态页空闲 LUT 行预热（200ms 一行，不重绘；2026-12-25 起不在取景主界面运行）
    QTimer *m_saveDelayT;           // 2026-12-25：LUT交互后延迟落盘定时器（先出画面再写ini）
    bool m_savePending;             // 延迟设置保存待落盘
    QThread *m_diagWriter;
    SettingsWriter *m_settingsWriter;   // 2026-12-25：设置异步写线程（QSettings同步写实测可卡~600ms）
    bool m_exiting;                     // 析构开始：设置改同步并等写线程排空，保证最后设置不丢
    QTimer *m_lutPickNoteT;         // beta：LUT库提示（已保存/失败等）5秒后自动消失
    QTimer *m_lutPickSaveWatchT;    // U4：择图保存看门狗（1s 周期）
    GosClock m_lutPickSaveClock;  // Elapsed time of the active save, independent of calendar changes.
    QTimer *m_lutPickPrepDebounceT; // U10：选 LUT 后静置预执行去抖
    struct DevZoomHi {
        DevZoomDec *reader;
        QTimer *timer;
        QImage image;
        QString path;
        int job, mult, requested, failed, orientation;
        bool confirm; int deferRead;
        QSize pendingNative;  // One idle upgrade for a budget-limited original only.
        GosClock hold;
        DevZoomHi() : reader(0), timer(0), job(-1), mult(0), requested(0), failed(0), orientation(1), confirm(false), deferRead(false) {}
    } m_dh;
    // 两个左上角提示一同向上移出。动画独立于解码与手势，能在当前像素处反向。
    struct DevCapsSlide {
        QTimer *timer;
        GosClock clock;
        int from, to;
        DevCapsSlide() : timer(0), from(0), to(0) {}
        int at(qint64 ms) const {
            if (from == to || ms >= 128) return to;
            const int left = 128 - (int)ms;
            return (to * 16384 + (from - to) * left * left + 8192) / 16384;
        }
        int offset(bool hide) const {
            const int target = hide ? 36 : 0;
            return to == target ? at(clock.elapsed()) : target;
        }
        void slide(bool hide) {
            const int target = hide ? 36 : 0;
            if (to == target) return;
            from = at(clock.elapsed()); to = target;
            clock.start();
            if (from != to) timer->start(); else timer->stop();
        }
        void reset() { timer->stop(); from = to = 0; }
    } m_devCaps;
    bool keepDevOriginal() const;
    const QImage &devZoomImage() const;
    QImage devZoomPixels(int &orientation) const;
    QString devZoomSource() const;
    void devZoomChanged(bool paint=true);
    void clearDevZoom();
    bool deferDevZoomConfirm();
    bool devZoomReading() const;
    QTimer *m_devFinalWatchT;       // U7：全尺寸定稿看门狗
    QTimer *m_devDiscardT;          // 取消保存删除重试（worker读完原片后）
    bool m_devDiscardPending;       // 正在等待worker结束后删除（用户新操作立即取消）
    bool m_discardRawDone;
    bool m_discardRequested;         // 第二轮：用户已发起“全部不保留”；清理成功前禁止离页/须继续重试
    int m_devDiscardTries;          // 2026-12-25：原片被占用时短暂自动重试次数（避免取消保存后立即删除偶发失败）
    GosClock m_devDiscardWaitClock;  // One elapsed deadline shared by all retries of this discard.
    GosClock m_devFinalSubmitClock;  // Final processing or release of the previous result.
    // LUT 两栏列表：左=文件夹列，右=所选文件夹内的 LUT 列（两栏独立滑动）
    QStringList m_lutDirs;          // 文件夹相对路径列表（"" = luts 根目录）
    int m_lutFolderSel;             // 0=全部，1..=m_lutDirs 下标+1
    int m_lutFoldScroll, m_lutFoldScroll0;
    // beta：LUT 库「择图套色」自选图状态（只用于LUT库预览/另存，不改原片或正常拍照LUT选择流程）
    QSize m_lutPickDisplaySize; // Same identity as m_lutPickInputStamp, advisory only.
    QByteArray m_lutPickInputSample;
    QString m_lutPickInputStamp;   // 选择时记录源图大小和修改时间，防止同名替换后提交旧结果
    QString m_lutPickPath;          // 自选图片路径；空=用默认示例图
    QImage m_lutPickBase;           // 自选图片低像素预览底图（≤480宽，RGB32）
    bool m_lutPickGallery;          // 素材库当前为「择图」模式：单图右上角显示确认，不删除
    bool m_lutPickSaving;           // 「保存效果」确认等待/提交中（禁止切页/改LUT）
    int m_lutPickSaveId;            // 保存任务代号（校验回调）
    QString m_lutPickDst;           // 保存目标路径
    bool m_lutPickPrepReady;        // 选LUT后立即预执行：当前LUT全尺寸结果已在 .pickprep 就绪
    int m_lutPickPrepId;            // 预执行任务/当前结果的 jobId（用于回调与保存提交身份）
    QString m_lutPickPrepTmp;       // 预执行任务的逻辑名称，实际暂存路径由写入线程持有
    QString m_lutPickPrepLut;       // 该预执行结果对应的LUT名称（日志/显示）
    QString m_lutPickPrepPath;      // 2026-12-23：该预执行结果对应的LUT文件路径（身份校验，不能只看name；同名不同LUT不可复用）
    QString m_lutPickNote;          // LUT页提示：已保存/失败/超12MP等
    bool m_lutFromGallery;          // beta：素材库单图「择色套图」发起；保存点击后立即回素材库进入“保存中”锁定态
    // beta：LUT库底部「原生」来回切换记忆（点原生→记住当前LUT显示原图；再点原生→直接恢复刚选LUT，不需重读文件）
    bool m_lutPrevValid; Lut m_lutPrev; QImage m_lutPrevGraded; int m_lutPrevSel; QString m_lutPrevPath; bool m_lutNativeChosen;
    // U9：进入择图套色流程前的原 LUT 快照；取消/失败恢复，成功才提交新选择。
    bool m_lutPickSnapValid, m_lutPickSnapOn, m_lutPickSnapPrevValid, m_lutPickSnapNativeChosen;
    int m_lutPickSnapSel, m_lutPickSnapPrevSel;
    QString m_lutPickSnapPath, m_lutPickSnapPrevPath;
    Lut m_lutPickSnapLut, m_lutPickSnapPrevLut;
    bool m_lutPickHiBgPaused;       // U28：FG0 暂停了 hi 解码，FG1 需要重启
    // beta：竖图自选预览260宽同级底图（4:3→260×346；仅用于LUT预览，不用于保存；保存始终全尺寸源图）
    GalDec *m_lutPickHiDec; QTimer *m_lutPickHiT; QString m_lutPickHiPendingPath; int m_lutPickHiPendingIdx;
    QVector<int> m_lutVis;          // 右栏可见的 m_lutFiles 下标（随文件夹选择重建）
    bool m_lutScrFold;              // 本次滑动的目标列（左文件夹列=true）
    void rebuildLutVis();           // 按 m_lutFolderSel 重建右栏可见列表
    QVector<QImage> m_lutFoldRows;  // 文件夹列行缓存（滚动纯 blit）
    int m_lutFoldRowsSel;
    int m_lutFoldRowsCount;  // 2026-12-23：“全部:共N个”计数变化时失效文件夹行缓存
    struct WheelText {
        QFont font;
        QString label, number, sign;
        QRect ink, signInk;
    };
    QHash<int, WheelText> m_optRows;   // 仅当前页面的字形度量。八行循环槽 × 字号，不缓存实时取景、颜色或箭头。
    struct WheelSprite {
        QString label;
        QImage white;
        int refPx, width, height, signWidth, topPad;
    };
    WheelSprite m_wheelSprites[8];
    QImage m_wheelGold;
    QString m_wheelGoldLabel;
    struct WheelWarm {
        int type, next;
        bool queued;
        WheelWarm() : type(0), next(7), queued(false) {}
    } m_wheelWarm;
    const QImage &wheelImage(int i);
    void queueWheelWarm();
    int m_optRowsSel;
    // LUT 冲洗界面（拍摄后套色 + 前后对比）
    int m_jpegQ;                    // 套色输出画质：80 标准 / 90 高等 / 100 超精细
    int m_nr;                       // 质感滑块 −50..+50（>0 细节增强 / <0 降噪 / 0 关）
    bool m_grainEnabled;            // 正档颗粒，关闭时保留同档锐化
    int m_devDragNr;             // 单指试滑值，只有完整的单指松手才提交到 m_nr
    int m_nrAtPress;                // 降噪滑块按下时的值（松手比较，没变不重冲洗）
    int m_nrBeforeZeroSwipe;        // 2026-12-25：从“0档预览”起手滑 NR 前的实际调整档（滑回原点/FG0 回滚时恢复，防丢档）
    bool m_devNrZeroAtPress;        // U3：NR 按下时的“生效0档”标志（值回到原位/FG0回滚时恢复）
    GosClock m_nrTick;         // 降噪滑块换档反馈（旋钮短暂增亮）
    QString m_devPath;              // 原图路径
    QString m_devOutPath;           // U15：本次会话实际成片路径（唯一名，_LUT.jpg 被占用时 _LUT2.jpg…）
    QString m_devOut;               // 套色后路径
    int m_devOutNr;                 // U2/U6：m_devOut 实际对应的 NR 档位（-1=无）
    bool m_devBusy;                 // 预览管线进行中（阶段<2，锁 UI）
    bool m_devFileReady;            // r33：原片文件已落盘（写盘完成）→ 全尺寸定稿可以开始
    bool m_devPreviewStarted;       // r33：已用内存缓冲提前提交过预览 job（onCaptured 不再重复提交）
    bool m_devFinalizing;           // r28：预览上屏后自动在后台跑的全尺寸定稿（不锁 UI）
    bool m_devBaseCached;           // 2026-12-23：全尺寸LUT底图已缓存在worker，后续NR定稿复用不再解码/套LUT
    bool m_devConfirmWait;          // r28：已点确定但定稿未完成 → 等 lutDone 再执行选项并离开（锁 UI）
    bool m_devConfirmAfterBg;   // 2026-12-23：P1后台FG0时保留确认意图；FG1 pending重排真正启动后自动恢复confirmWait；任何触摸/openSurface先清
    bool m_devFinalBgPending;       // 后台期间到点的全尺寸定稿延后：停timer置标记，回前台满足条件再补排（防1Hz后台自续）
    int m_devJobId;                 // r28：当前任务代号（旧 job 的回调一律丢弃）
    int m_devFinalNr;               // r76：最近一次提交定稿时的 m_nr（用来判断完成的是不是 0 档结果）
    bool m_nrReprocessAfter;        // r76：等 0 档定稿产出 .nr0 备份后，再补做用户刚才要的非 0 档重冲洗
    bool m_devFinalWantsNr0;        // r84：这份定稿(nr!=0)会在 LUT 之后、NR 之前存 .nr0
    bool m_restore0AfterFinal;      // r84：等这份在跑的定稿交 0 档备份 → 再继续归零恢复
    int m_devJobNr;                 // r84：当前 job 提交时的 nr —— 判断回传预览是不是 0 档
    bool m_devPending;              // 已按快门，等存盘/闪光灯完成后进冲洗界面
    bool m_devFade;                 // 负片 → 成片 渐显进行中
    void makeDevPlaceholder(int shotO);
    QImage m_devVFBase;             // 快门时已按照片方向转正的灰阶小图
    QSize m_devPlaceholderSize;     // 真实预览像素比例，避免按小图网格取整
    QImage m_devSnap;               // 相机拍下瞬间的实际小图（CCameraSnapshot JPEG）→ 冲图页先显示真实画面
    bool m_devRefine;               // r15：降噪滑块重冲洗（不重播负片渐显，直接换新成片）
    bool m_afFallback;              // 当前使用框选区域重试
    bool m_afFallbackOk;            // 框选重试锁定，显示琥珀色
    GosClock m_devFadeStart;   // Monotonic phase, independent of wall-clock corrections.
    qint64 m_devFadeS;             // 当前渐显的起始标记，动画进度由 m_devFadeStart 计时
    int m_devFadeDur;               // 渐显时长（毫秒）
    QImage m_devFadeFrom;           // r35：渐显起点图（空 = 用负片）
    DevPhotoRaster m_devRaster;
    PcamFadePair m_fadePair;
    QImage m_devFadeBuf;            // 渐显中间帧缓冲（手动整数混合，比 Qt alpha 叠加更快）
    bool m_devShowLut;              // 对比切换：true=套色图，false=原图
    GosClock m_devAnimClock;        // Monotonic elapsed time for both developing views.
    int m_devStage;                 // 冲洗阶段：0等待 1显影 2调色 3保存
    QImage m_devBase;               // 冲洗界面：缩放后的原图
    QImage m_devNeg;                // 显影阶段：负片
    QImage m_devGraded;             // 调色阶段：缩放套色图
    // 808：手动归零待提交的缓存身份。只在归零、确认和退出访问文件元数据。
    QString m_devZeroStamp;
    QByteArray m_devRawSample;
    QString m_devRawStamp, m_devOutStamp;   // 本次拍摄的原片与已采用的成片，均绑定路径、长度和修改时间
    bool cachedZeroSelected() const;
    void finishCachedZeroOnExit();
    QString m_nr0Path;              // r17：降噪=0 时的成片备份（回 0 直接恢复，不再运算）
    bool m_restore0Pending;         // r38：归零恢复在等 worker 收尾
    qint64 m_devLastTapT;           // r41：双击图片 → 质感归零（上一次图片区点按时刻 ms）
    QPoint m_devLastTapPt;          // r41：上一次图片区点按位置
bool m_devNrZeroActive;          // NR双击实际生效档位：true=当前有效档0（m_nr保留上次调整档用于切回/单次定稿）；仅显示/保存选择，不重处理
qint64 m_lutLastTapT;            // LUT库预览区双击：上一次点按时刻ms
QPoint m_lutLastTapPt;           // LUT库预览区双击：上一次点按位置
    QImage m_devGraded0;            // r17：降噪=0 时的成片预览
    int m_devChoice;                // 0=全部保留 1=仅存成片 2=仅存原片
    bool m_devCancel;               // 「全部不保留」读秒确认中
    QImage m_cancelPanel; // 244x226. One face and four countdown patches, no photo data.
    int m_cancelSec;                // 读秒剩余
    LutWorker *m_lutWorker;         // 后台 LUT 冲洗线程
    // LUT 预览素材（黄色小车，来自 sony-lut-camera 项目）
    QImage m_carBase;               // 原始素材图
    QImage m_lutGraded;             // 当前 LUT 套上素材后的缓存
    struct LutMemEntry {
        Lut lut;
        qint64 size, mtime, baseKey;
        QImage graded;
    };
    QHash<QString, LutMemEntry> m_lutMem;   // 仅主线程读写，工作线程只持有快照
    struct LutQuick {
        enum After { Show, Back, Save, Pick };
        enum View { Effect, Native, Compare };
        LutQuickJob *job;
        QTimer *watch;
        GosClock age;
        QString path, source;
        QStringList recent;
        unsigned serial;
        int index, after, view;
        bool persist;
        LutQuick() : job(0), watch(0), serial(0), index(-1), after(Show), view(Effect), persist(false) {}
        bool pending() const { return index >= 0; }
    } m_lq;
    void cancelLutQuick(bool pause = false);
    void launchLutQuick();
    void finishLutQuick(bool ok, bool timeout);
    void rememberLutQuick(const LutQuickJob &job);
    bool leaveLutQuick(Surface target);
    void syncLutChoice(bool persist);
    // ND 滤镜（808 物理 ND）：0 自动，1 关闭，2 打开
    int m_nd;
    // 素材库（图库）
    QStringList m_galFiles;         // E:/DCIM/Pcam 下的照片
    PcamGalleryJob<GalleryIndex> m_galleryIndex;
    bool m_galScanPending;          // 先显示图库页，再延后扫描/暂停取景，避免点击后卡住
    QStringList m_galPendingDel;    // 只保留本次等待解码器退出的一个请求
    QString m_galDeleteStamp;
    GosClock m_galDeleteClock;
    QString m_galReopenPath;        // beta：从LUT保存立即返回素材库时，扫描后自动打开同一张单图
    int m_galScroll;
    PcamPhoto m_photo;
    void selectGalleryPhoto();
    qint64 m_galLastScrollMs;   // 2026-12-25：最后一次素材库实际滚动时刻（惯性/刚滚动后防误开图保护窗）
    int m_galView;                  // -1 = 网格，>=0 = 全屏查看该索引
    QHash<QString, QImage> m_galThumbs; // 缩略图缓存（key=源图绝对路径；跨进出素材库保留，源文件变更/删除失效）
    QHash<QString, QString> m_galThumbStamps; // 2026-12-23：内存缩略图对应的源size+mtime证书（与磁盘key同源；scan时校验，防同名替换后旧图长期命中）
    QHash<QString,QPair<QString,QImage> > m_galQuickTiles; // temporary visible camera previews only
    QSet<int> m_galBad;             // 当前网格窗口内未能读取的图片
    QImage m_optBg;                 // 选项页同一帧和同参数复用，拖动期间也随新帧刷新
    struct ViewHistogram {
        bool enabled, cover;
        int frame;
        GosClock age;
        QImage plot;
        QByteArray transition;
        ViewHistogram() : enabled(false), cover(false), frame(-1) {}
        void clear() { plot=QImage(); frame=-1; }
    } m_vfHist;
    void sampleViewHistogram(const QImage &img, bool cover);
    void drawViewHistogram(QPainter &p, bool cover);
    QByteArray m_histBins;          // 2026-12-25：EV 页直方图（128 列，每列 0..64 像素高；原生 128×72 布局）
    bool m_optBgDirty;              // 帧号、参数或脏位变化时重建选项背景
    // 全屏大图后台解码（消除点击素材库的 2-3 拍延迟）
    // Launch failure backoff is independent for grid, full and detail.
    PcamIdleWork m_idleWork;
    bool deferOptionalWork(bool prepare);
    GosClock m_thumbRetry;
    QSet<int> m_gridRetried; // one transient retry per retained row
    QString m_retriedPhoto; // one revision retry per explicit selection
    PcamGalleryJob<GalDec> m_galDec;
    bool m_galSweepPending; // quota pass due when grid queue is idle
    QThreadPool m_tilePool; // one optional cache write, no queue
    QScopedPointer<QRunnable> m_keptTiles; // at most two small cards, never a full frame
    PcamGalleryJob<GalDec> m_thumbDec;             // 缩略图后台解码（一次一张，GUI 永不阻塞）

    QSet<int> m_galFullBad;         // v38：全屏解码失败索引（防坏图无限重试；重扫/删除时清）

    // 素材库全屏双指缩放/单指移动
    qreal m_galZoom;                // 1.0 = fit, max 10.0
    PcamZoomTimer *m_galZoomAnimT; qreal m_galZoomAnimFrom, m_galZoomAnimTo; int m_galZoomAnimDur; GosClock m_galZoomAnimClock; QPointF m_galZoomAnimPanFrom, m_galZoomAnimPanTo;
    // WSERV reports contacts separately. Commit the pair once, including
    // velocity, framing and the detail reader. A resting finger must not
    // starve a moving one, so the first unmatched report owns the deadline.
    struct PinchPair {
        QTimer due;
        QPointF a,b;
        GosClock sample;
        qreal speed;
        int changed;
        bool tail;
        PinchPair() : speed(0),changed(0),tail(false) { due.setSingleShot(true); }
        void begin(const QPointF &p,const QPointF &q,bool allowTail) {
            due.stop(); a=p; b=q; changed=0; speed=0; sample.start(); tail=allowTail;
        }
        bool ready(const QPointF &p,const QPointF &q) {
            if (p!=a) changed|=1;
            if (q!=b) changed|=2;
            a=p; b=q;
            if (changed==3) return true;
            if (changed && !due.isActive()) due.start(24);
            return false;
        }
        void commit(qreal delta) {
            due.stop(); changed=0;
            const qint64 dt=sample.elapsed();
            if (dt>5) {
                speed=(dt>160 || qAbs(delta)<0.0001) ? 0 : speed*0.4+delta*600/dt;
                sample.start();
            }
        }
        qreal releaseSpeed() const { return sample.elapsed()<=90 ? speed : 0; }
    } m_pinch;
    // Record the screen projection of one source point, without logging on
    // the paint path. A symmetric spread must keep this point stationary.
    bool prepareGalleryStart();
    enum { ZoomMarks=24 };
    struct ZoomPath {
        struct Mark { int ms,z,x,y; } marks[ZoomMarks];
        int kind,count;
        QPointF offset;
        GosClock elapsed;
        ZoomPath() : kind(0),count(0) {}
        void begin(int k,const QPointF &rel) {
            count=0; kind=k; offset=rel; elapsed.start();
        }
        void note(const QRectF &dr,qreal z) {
            if (count>=ZoomMarks) return;
            const QPointF xy=dr.center()+offset*z;
            Mark &m=marks[count++];
            m.ms=int(elapsed.elapsed()); m.z=qRound(100*z); m.x=qRound(xy.x()); m.y=qRound(xy.y());
        }
        QString report() const {
            QString s;
            for (int i=0;i<count;++i) {
                const Mark &m=marks[i];
                s+=QString(" %1/%2/%3/%4").arg(m.ms).arg(m.z).arg(m.x).arg(m.y);
            }
            return s;
        }
    } m_zoomPath;
    GosClock m_galPresent;
    struct GalleryFitPaint {
        // Fixed storage. Emit one trace after returning to 1x, never log per strip.
        struct Mark { int zoom,request,enter,before,after,end,blit; };
        Mark marks[ZoomMarks];
        int pending;
        void request(int elapsed) { if (pending<0) pending=elapsed; }
        void note(int z,int enter,int before,int after,int end,int ticks) {
            if (frames<ZoomMarks) {
                Mark &m=marks[frames];
                m.zoom=z; m.request=pending; m.enter=enter; m.before=before; m.after=after; m.end=end; m.blit=ticks;
            }
            pending=-1;
        }
        QString trace(int index) const {
            int hz=0;
#ifdef Q_OS_SYMBIAN
            if (HAL::Get(HALData::EFastCounterFrequency,hz)!=KErrNone) hz=0;
#endif
            QString out=QString("GAL cost idx=%1 z100/req/in/raster/drawn/out/blitUs").arg(index);
            for (int i=0;i<qMin(frames,int(ZoomMarks));++i) {
                const Mark &m=marks[i];
                out+=QString(" %1/%2/%3/%4/%5/%6/%7").arg(m.zoom).arg(m.request).arg(m.enter)
                    .arg(m.before).arg(m.after).arg(m.end).arg(hz>0 ? int(qint64(m.blit)*1000000/hz) : -1);
            }
            return out;
        }
        int row,frames,first,last,maxGap,lastGap,strips,moveGap;
        bool settled;
        GalleryFitPaint() { begin(false,-1); }
        void begin(bool fit,int index) {
            pending=row=-1; frames=first=last=maxGap=lastGap=strips=moveGap=0; settled=false;
            if (fit) row=index;
        }
        bool record(int index,bool moving,int ms) {
            if (row<0) return false;
            if (row!=index || (!moving && !settled) || ms<last) { row=-1; return false; }
            if (!frames) first=ms;
            else { lastGap=ms-last; maxGap=qMax(maxGap,lastGap); }
            if (moving) moveGap=maxGap;
            ++frames; last=ms;
            if (settled) row=-1;
            return settled;
        }
    } m_galFitPaint;
    qreal m_galFlingVX, m_galFlingVY; qint64 m_galFlingT, m_galTouchLastT; bool m_galFling;   // 审计修复：单图平移自管惯性（AKN物理坐标不匹配已停用）

    qreal m_galZoom0, m_galPinchDist0;
    QPointF m_galPan, m_galPan0, m_galPinchCenter0, m_galPanAtTouch;
    bool m_galPinching;
    bool m_galReanchor;              // 捏合结束变单指 → 重新锚定平移起点
    bool m_galPinchTail;             // 当前单指序列来自捏合余指 → 不当作单击
    int m_galPinchId0, m_galPinchId1; // 上轮捏合用的两触点ID：换指/加第三指后重新锚定，防跳
    int m_galZoomIdx, m_galFitW, m_galFitH;

    // 二级选项页（闪光灯/曝光/白平衡/ISO/ND/定时/尺寸）
    int m_optKind;                  // 0闪光灯 1曝光 2白平衡 3ISO 4ND 5定时 6尺寸
    QString m_optTitle;
    QStringList m_optLabels;
    QList<int> m_optVals;           // kind<6 时的值
    QList<QSize> m_optSizes;        // kind==6（尺寸）时的值
    int m_optSel;
    int m_optScroll;
    int m_optSnapFrom, m_optSnapTo; bool m_optSnap;             // option wheel snap animation
    bool m_optTapFromWheel;         // 2026-12-25：滚轮吸附/惯性应用中心项的程序化optTap，不触发“选中项单击回默认”热区
    QSize m_resChoice;              // 用户显式选择的尺寸（无效=自动最大 PureView）
    bool m_resAuto;                 // true=尺寸自动：拍照自动8MP，夜景自动5MP超采样；false=用户显式选的尺寸
    // touch
    QPoint m_press, m_last; int m_pressId; bool m_drag; int m_scroll0;
    QPoint m_touchStart, m_touchLast; bool m_touchScr;   // 触摸滚动（比鼠标合成事件更连续）
    bool m_listTapCancelled;   // Leaving the tap slop cancels selection even if the finger returns.
    bool m_touchTapHandled;   // v1.22 r120 修订：TouchEnd 已处理点按 → 合成 mouseRelease 不重复
    bool m_touchScrolledList; // v1.22 r120 修订：本次手势真的滚动过列表才允许惯性
    // 惯性滚动（列表流畅度）
    int m_kinSurf;                  // 惯性滚动目标：0无 1=SOpt 2=SLut 3=SGallery 4=SSettings
    int m_kinSpeed, m_lastDy;       // 惯性速度（像素/16ms）与最近一次移动增量
    // r14：触摸速度采样（时间戳 → px/ms）→ 时间基惯性；取代"最后一段位移×1.5"的拍脑袋系数
    int m_tsY[8]; qint64 m_tsT[8]; int m_tsN;
    GosClock m_touchClk, m_kinClk;
    GosClock m_setMouseMoveClk;   // 设置鼠标路径单独判断停指，不改变触摸采样时基
    qint64 m_kinAcc;
    // 构图辅助（0无 1井字 2螺旋 3黄金 4十字）
    int m_comp;
    QVector<QPoint> m_spiral;       // 黄金螺旋折线（一次计算缓存）
    bool m_afLightTmp;              // 辅助对焦灯：仅触摸对焦期间临时开启
    QImage m_vfDisp;                // 每帧预缩放显示缓冲：绘制只做 1:1 贴图（帧率对齐系统相机）
    QImage m_lutPrevBuf;            // 单帧派生结果。LUT 与普通增益/软件调节共用一个槽，不额外持有取景源。
    QString m_lutLiveKey;           // 2026-12-25：m_lutPrevBuf 对应的帧/参数键；同帧重绘直接复用，不再重复套LUT
    bool m_useShownPreview;       // 仅用于转场和主界面小块打底，不影响滚轮实时绘制
    int m_scaledFrame;              // 已预缩放的帧序号（同帧多次绘制不重复缩放）
    void prescaleVf();              // 在绘制时用最新帧预缩放（低延迟、低 CPU）
    void drawCompOverlay(QPainter &p, const QRect &t);   // 构图辅助线（位图/直通取景器共用）
    bool lutSoftwareAdjust() const { return m_lutOn && m_lut.isValid() && lutApplies(); }   // LUT开启时画面调节由软件在LUT后应用，硬件下发0避免双重调节
    QRect drawLiveFrame(QPainter &p, bool cover = false, bool skipLut = false, bool forceLut = false);   // 实时取景帧绘制链（取景/画面调节面板/选项页背景共用），返回显示区
    QString lutLiveKeyFor(bool cover, const QSize &target, int g16) const;   // 2026-12-25：实时预览缓存键（帧号/源缓存键/增益/调节/LUT身份/目标尺寸）
    void drawAdjBackdrop(QPainter &p);
    void drawAdjPanel(QPainter &p);     // 画面调节面板：实时背景（铺满） + 三条横向滑块
    // 画面调节（饱和度/对比度/锐化，档位 -7..+7，默认 0；调节优先烘焙进原片，LUT 叠加）
    int m_sat, m_contrast, m_bright;
    bool m_adjOpen;                 // 画面调节面板展开
    bool m_adjResetTap;             // 审计修复：本次调节手势为归零点击，不跟手拖动
    bool m_pressSwallowed;          // 审计修复：冷却期内按下的手势，其释放也吞掉
    const bool &m_clickPageReady;         // 当前页面已完整绘制，允许新按下的安全操作提前响应
    qint64 m_panelDownUntil;    // paired touch and mouse share the initial action
    bool m_pickNeedMousePress, m_pickNeedTouchBegin, m_pickTouchHeld;
    GosClock m_adjTick;        // 换档反馈：旋钮短暂增亮
    QImage m_topPills;              // 顶部两胶囊预渲染缓存（每帧只 blit）
    struct TopPillKey {
        QSize size;
        QString lut;
        int aspect, quality;
        bool on, tall, english;
        TopPillKey() : aspect(-1), quality(-1), on(false), tall(false), english(false) {}
        bool operator!=(const TopPillKey &k) const {
            return size != k.size || aspect != k.aspect || quality != k.quality ||
                   on != k.on || tall != k.tall || english != k.english || lut != k.lut;
        }
    } m_topSig, m_otherTopSig;
    QImage m_otherPills, m_otherBar;
    QString m_otherBarKey;
    // LUT 列表行缓存：滚动时零绘制开销（只 blit）
    QVector<QImage> m_lutRows;
    int m_lutRowsSel;
    // ISO 实时预览模拟：瞬时亮度增益（淡出交给硬件）
    bool m_isoSimActive;
    GosClock m_isoClock;
    // caches
    QImage m_rail, m_bar, m_barIdle;
    QString m_barIdleKey;
    QImage m_railLatestThumb;       // 图库入口=最新拍摄时，按钮位置显示的1:1缩略图
    QString m_railLatestPath; qint64 m_railLatestMtime;
    QString m_railLatestHint;             // 最近拍摄/保留的最新jpg路径：refreshRailLatest优先用它，避免每次回主界面全目录Time排序扫描（用户日志RAIL延迟2-3秒）
    QString m_railLatestPrevHint;         // 丢弃/删除最新图时的回退候选（上一条已知最新）
    bool m_railLatestNeedScan, m_railLatestRefreshPending;   // 目录扫描/缩略图解码延后到页面画出之后再跑
    PcamGalleryJob<RailIndex> m_railIndex;
    int m_railOpenPending;   // 0 none, otherwise the external destination requested on this page
    bool m_railRetried;
    PcamGalleryJob<GalDec> m_railDec; QString m_railLatestWantPath; qint64 m_railLatestWantMtime;   // 2026-12-23：rail最新缩略图异步解码，不再在主线程卡2.6–3.3s
    bool m_railDirty, m_barDirty;
    int m_railPaintedPress;
    qint64 m_railPaintedThumb;
    QTimer *m_anim, *m_countT, *m_tick, *m_msgT, *m_cancelT, *m_kinT, *m_galT, *m_boostT, *m_devFinalT;
    QString m_optBgKey;             // 选项页实时预览缓存签名(帧号+参数)
    // 2026-12-25：保留现有界面/交互，仅加左栏选项页 192ms OutCubic 转场（预渲染快照补间）
    QTimer *m_optTransT;
    bool m_optTrans, m_optTransClosing, m_optTransPrepared, m_optTransSwallowTouch;
    GosClock m_optTransClock;
    QRect m_optMotionRegion;
    QImage m_openWheel;
    int m_openWheelKind, m_openWheelScroll, m_openWheelSel;
    qint64 m_optDrawSum, m_optDrawMax;
    qint64 m_optTransFirstMs;
    bool m_optReopen;
    QImage m_optTransFromBg, m_optTransToBg, m_optTransWheel, m_optTransBar;
    QVector<QRect> m_optTransWheelParts;   // 同一张转场图的有效源区，最多六块
    QRect m_optTransWheelRect, m_optTransBarRect;   // 2026-12-26：透明边裁掉后的实际绘制区（减少 808 每帧 alpha 扫描）
    int m_optTransFrames; qint64 m_optTransLastMs, m_optTransMaxGap;   // 2026-12-26：真机转场帧率日志
    QTimer *m_resumeT, *m_relockT;          // resumeVf / afRelock 单飞定时器（重复调度合并，防取景器多次重启）
    QTimer *m_fgCloseT;                     // 2026-12-23：短暂FG0宽限800ms，避免系统悬浮按钮/焦点抖动反复关开相机
QTimer *m_afRetargetT;                   // v83：AF抢占后的排空等待单飞定时器（重排会取消旧等待，防旧singleShot提前消费新pending）
    QTimer *m_zoomT;                        // r65：变焦 ECam 下发合并（拖动 25ms 最多一次，取最新档位）
    QTimer *m_adjPaintT;                    // r74：画面调节滑块拖动 → 25ms 合并刷新（同变焦的跟手节流）
    QTimer *m_textureT;
    void requestTexturePreview();
    void cancelTexturePreview();
    QTimer *m_nrPaintT;                     // r75：冲洗页「质感调节」滑块 → 25ms 合并刷新（同变焦/画面调节）
    QTimer *m_nrPulseT;                     // r92：120ms 亮色脉冲到点补一帧（否则亮黄旋钮会残留在屏上）
    bool m_zoomUi;                          // r72：变焦模块可见（仅滑动变焦时显示）
    bool m_zoomSwPending;                   // r72：按下在 4:3 区域内、待判定是否沿机身短边滑动
    bool m_zoomSwApp;                       // r72：本次手势已判定为变焦滑动
    int m_resizeTries;                      // 尺寸自校正次数上限（防 open/close 死循环）
    bool m_resizeGaveUp;                   // 尺寸自校正已放弃：不再重复计数/刷日志；尺寸匹配或用户手动选尺寸时复位
    bool m_firstPaintLogged, m_readyLogged;

    bool m_triedBaseline;           // v0.1.1: the open with the stock levers failed once -> plain open (as the bridge)
    bool m_postLossRecovery;          // onLost 后的一次无降级重开恢复窗口：不消耗 baseline 重试，下一 Failed 也不降级

    // 设置页（两栏：左=设置项，右=选项/开关；最右显示当前项说明）
    int m_setSel;                   // 当前选中的设置项（左栏索引）
    QString m_setNote;              // 设置页操作反馈（如诊断日志导出路径）
    // ---- helpers
    QRect vfRect() const { return QRect(0, 0, 640, 360); }
    QRect focusViewRect() const;      // 当前尺寸的实际取景显示矩形（随640×360 / 640×480帧变化）
    int optScrollMax() const;      // r87：选项页滚动上限统一（尺寸页两列 / 普通页一致）
    int optAppliedIndex() const;   // 当前已实际下发的选项索引（松手回原档不重设 ISO/AF）
    void startOptWheelSnap();       // 中心线滚轮：松手后吸附到中心选项并应用
    // 2026-12-25：选项页转场（不改交互/布局；快照层补间）
    void ensureOptBgSnapshot();
    void beginOptMotion();
    void captureMainTransitionLayers(QImage &bg, QImage &bar);
    void captureOptionTransitionLayers(QImage &bg, QImage &wheel, bool captureBackground);
    QImage renderOptionWheelOverlay();
    void startOptOpenTransition(const QImage &fromBg, const QImage &fromBar);
    void prepareOptCloseTransition();
    void startPreparedOptCloseTransition();
    void finishOptTransition();
    void drawOptTransition(QPainter &p);
    bool camLive() const;
    void closeEngines();
    void trimGalleryCards();
    void cacheKeptShots(int choice,const QByteArray &outputSample);
    void rememberSavedCard(const QString &dst,const QString &key,const QImage &card);
    bool canJoinPickedSource() const;
    bool retirePickedReader();
    void closeGallery();            // 释放素材库列表/缓存/在途已完成解码线程
    QSize resFor() const;
    QSize defaultRes() const;              // r18：软件默认尺寸 = 16:9 的 8MP 档
    qint64 sdFreeBytes() const;     // 储存卡剩余空间（字节，-1=未插卡/不可用）
    bool storageBlocked() const;    // r31：存储被其他设备占用（USB 大容量存储）→ 禁拍提示
    void loadSettings();
    void saveSettings();
    void scheduleSaveSettings();    // 2026-12-25：LUT交互后合并延迟写设置（不阻塞选中帧）
    void applyPhotoSettings();
    void captureKeys(bool on);
    void setMsg(const QString &s, int durationMs=4000);
    int afLightDesired() const;         // 辅助对焦灯目标状态（夜景+开启→常开；触摸对焦→临时开；其余关闭）
    void dirtyAll() { m_railDirty = m_barDirty = true; m_optBgDirty = true; update(); }
    DevCaptureIntent m_early;
    // File-backed editing stays separate from the preview and the safe initial X.
    bool devUiReady() const { return !m_devBusy && !m_devConfirmWait && !m_devDiscardPending && m_devFileReady; }
    bool devButtonsReady() const { return devUiReady() || (m_fg && m_devPending && m_devPreviewStarted && m_devStage==2 && !m_devBusy && !m_devConfirmWait && !m_devDiscardPending); }
    bool devCancelAllowed() const { return !m_devCancel && !m_devDiscardPending && ((m_devFileReady && (m_devBusy || m_devConfirmWait)) || (m_fg && m_devPending)); }
    bool devCleanupFiles(const QString &path, bool removeFinal);   // r88：清该照片的派生文件（*.nr0 / *.tmp<jobId>；removeFinal 时含实际成片）
    QString devOutputPath() const;                                // U15：当前会话成片实际路径
    bool finishDevConfirmed();                                    // U2/U6/U25：校验成片后按选项删/留并离页；删除失败则不离开
    void submitDevFinalNr(int nr);                                // U7/U26：按指定 NR 提交全尺寸定稿（0档确认用）
    void snapshotLutForPick();                                    // U9
    void restoreLutForPick();                                     // U9
    void finishLutPickSnapshot(bool changed);
    void commitLutForPick();                                      // U9
    void failLutPickSaveState(const QString &note, const QString &why);   // U4/U5：保存失败/超时统一解锁、释放占位、恢复原LUT
    void devDiscardAll();                                          // r98：彻底放弃当前照片（原片+成片+辅助文件全删，立即退出冲洗页）
    // actions
    void shutter();
    void shootNow();
    void captureOne();
    bool listScroll(int surf, int dy);  // 统一列表滚动：1=SOpt 2=SLut 3=SGallery 4=SSettings；返回是否真的滚动了
    void postAfCommand(int op);
    void startAf(const QPoint &pt, bool shootPending = false, bool fromTap = false, bool deferredRearm = false);
    void cancelAfForZoomChange();                               // v6：变焦改了画面，正在飞的旧ROI AF立即作废（成功锁不动）
    void setMode(int m);
    void openSurface(Surface s);
    void barTap(int slot);
    void manualStep(int row, int dir);
    PcamLutCatalog m_catalog;
    QTimer *m_catalogTimer;
    void applyLutCatalog();
    void refreshLutCatalog();
    void scanLuts();                // 扫描 E:/Pcam/luts/*.cube
    bool lutApplies() const;        // LUT 是否应套用（开启 + 已加载 + 分辨率 ≤12MP）
    QImage lutGradedCard(const QImage &base, const Lut &lut);
    void setLut(int idx, bool persist = true);   // 选择并加载 LUT；U9：择图流程中临时选择不持久化
    int lutHeaderAction(const QPoint &pt) const;
    void lutsTap(const QPoint &pt);
    void startLutPickSave();        // beta：LUT库「保存效果」→立即落盘已预执行结果/等待在途预执行
    void startLutPickPrep();        // 2026-12-23：选LUT后立即全尺寸套色预执行；改选时中止旧任务并清理temp
    void scheduleLutPickPrep();     // 2026-12-23：视觉/后台剥离——视觉同步预览后立即IdlePriority启动全尺寸后台（对齐冲图页）
    void scheduleLutPickPrepNow();  // U10：去抖到期后真正启动
    void cancelLutPickPrep();       // 取消预执行、清理 .pickprep/.tmp、作废旧回调
    void finalizeLutPickPrepared(); // 预执行就绪后，用原子改名提交到最终名并走既有保存完成逻辑
    bool matchesPickedFile(const QString &path) const;
    void checkLutPickRevision();
    void startLutPickHiRes(const QString &path, int idx);   // beta：竖图LUT预览底图按260宽从源图快解码（4:3→260×346，仅预览）
    void cancelLutPickHiRes();      // beta：取消/离页/保存时停掉未完成的预览底图解码
    // drawing
    void drawVf(QPainter &p);
    UprightUi m_ui;
    QTimer m_slideTimer;
    struct PageSlide {
        GosClock clock;
        int page, frames, photo;
        bool pending, scan, panel;
        int prep, backdrop, liveCost, gap, last;
        bool hold, baked;
        QPoint focus;
        int focusState;
        bool hasFocus, railOnTop;
        QImage image;
        PageSlide() : page(-1), frames(0), photo(-1), pending(false), scan(false), panel(false), prep(0), backdrop(0), liveCost(0), gap(0), last(0), hold(false), baked(false), focusState(0), hasFocus(false), railOnTop(false) {}
    } m_slide;
    void resetUiFonts();
    bool slideCanMove() const;
    bool slideStatic() const;
    void startUiSlide();
    void stopUiSlide();
    bool drawUiSlide(QPainter &p);
    void drawUiPage(QPainter &p);
    bool portrait() const { return m_ui.tall(); }
    bool mapUiEvent(QEvent *event);
    QPointF uiPoint(const QPointF &raw, bool begin);
    using QWidget::update;
    void update(const QRect &area);
    void drawPortrait(QPainter &p);
    void drawOverlays(QPainter &p);
    void buildRail();
    void buildBar();
    void drawLuts(QPainter &p);
    // 冲图缩放与素材库独立。MOC 只需要外层窗口的计时槽。
    struct DevZoomGesture {
        enum Mode { Idle, Legacy, Pan, Pinch, Shield };
        qreal zoom, zoom0, gap, target;
        QPointF pan, pan0, anchor, last, velocity, panTarget, tap;
        QSize fit, view;
        bool active, nativeTouch, moved, canTap, priorLut, priorZero, priorZeroPress;
        int mode, first, second, duration, priorNr, priorBefore, priorPress;
        GosClock sample;
        GosClock dismissed;
        int echoMs;
        GosClock tapTime;
        int fitFrames, fitFirst, fitLast, fitGap;
        bool returningToFit() const { return duration==220 && target==1; }
        DevZoomGesture() : zoom(1), zoom0(1), gap(1), target(1), view(480,360),
            active(false), nativeTouch(false), moved(false), canTap(false), priorLut(true),
            priorZero(false), priorZeroPress(false), mode(Idle), first(-1), second(-1),
            duration(0), priorNr(0), priorBefore(0), priorPress(0), echoMs(0),
            fitFrames(-1), fitFirst(0), fitLast(0), fitGap(0) {}
        struct ButtonPress {
            int key;
            bool valid;
            ButtonPress() : key(0), valid(false) {}
        } button;
    } m_dz;
    PcamZoomTimer *m_devZoomMotionT;
    void resetDevZoomGesture();
    void cancelDevZoomStroke();
    bool devZoomEvent(QEvent *e);
    void devZoomAnimate(qreal target, int duration);
    void devZoomRelease();
    void devZoomPan(const QPointF &at);
    bool devTextureAtRest() const {
        return !m_discardRawDone && m_dz.zoom == qreal(1) && !m_dz.active &&
            (m_dz.mode == DevZoomGesture::Idle || m_dz.mode == DevZoomGesture::Legacy);
    }
    struct DevWaitFrame {
        QImage image;
        int pose, job, choice;
        qint64 base, graded, panelAt;
        bool lut;
        DevWaitFrame() : pose(0), job(-1), choice(-1), base(0), graded(0), panelAt(0), lut(false) {}
    } m_waitFrame;
    bool drawDevWaitFrame(QPainter &p);
    void drawDev(QPainter &p, bool omitArc=false);          // LUT 冲洗界面
    void devTap(const QPoint &pt);
    void confirmDev();                   // r27：点确定 → 提交全尺寸定稿 job（lutDone 里执行选项并离开）
    void resetGalleryOrientation(bool wasPortrait);
    void drawGallery(QPainter &p);      // 素材库
    QTimer *m_listTapTimer;
#include "contactstate_p.inc"

    void expireGridStroke();
    bool galleryGridEvent(QEvent *e);
    bool reopeningPhotoAt(const QPoint &pt) const;
    int photoPressKey(const QPoint &pt,int off) const;
    void galleryTap(const QPoint &pt);
    bool deleteGalleryCurrent(const QString &dpath, const QString &stamp, bool deferred);
    void drawOpt(QPainter &p);          // 二级选项页
    void optTap(const QPoint &pt);
    void drawSettings(QPainter &p);     // 设置页（两栏）
    void settingsTap(const QPoint &pt);
    void exportDiagLog();               // 导出诊断日志（日志 + 当前状态快照 → E:/Pcam/diag/）
private slots:
private slots:
private:
    void queueRailIndex(bool open);
    void clearRailImage();
    void retryRailThumb();
    void suspendRailWork();
    void suspendGalleryReads();
    bool railAvailable() const;
    void openLatestShot();               // 最新拍摄：用系统多媒体资料打开最新一张 jpg
    void openGlxGallery();               // v27：尝试官方 GlxMediaModel 内嵌相册
    void openOpt(int kind);             // 打开二级选项页
    void flashCycle();                  // 闪光灯：关/自动/开/去红眼
    void evCycle();                     // 曝光补偿循环
    void wbCycle();                     // 白平衡：自动/日光/阴天/白炽灯/荧光灯
    void isoCycle();                    // ISO 循环（自动 + 档位）
    void ndCycle();                     // ND 滤镜：自动/关/开
    void scanGallery();                 // 扫描 E:/DCIM/Pcam
    QString barValue(int slot) const;
};
#endif
