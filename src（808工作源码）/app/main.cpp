// ΔCam for Nokia 808 PureView - entry point.
#include <QApplication>
#include <QImageReader>
#include <stdlib.h>
#include <QSymbianEvent>
#include <QSettings>
#include <QFontDatabase>
#include <QFile>
#include <QStringList>
#include "pcamwindow.h"
#include "startup_p.h"
#include "glog.h"
#include "gosclock.h"
#include "hostpath.h"
#include <w32std.h>


extern QString g_famReg, g_famBold, g_famVision, g_famVisionBold;

class DcApp : public QApplication
{
public:
    DcApp(int &argc, char **argv) : QApplication(argc, argv), win(0) {}
    PCamWindow *win;
protected:
    bool symbianEventFilter(const QSymbianEvent *event)
    {
        if (win && event->type() == QSymbianEvent::WindowServerEvent) {
            const TWsEvent *we = event->windowServerEvent();
            if (we) {
                if (we->Type()!=EEventPointer) win->noteGridWindow(we->Type());
                switch (we->Type()) {
                // r101：不再吞 EEventKeyDown/Up —— Qt S60 的三态机会把随后的 EEventKey 当孤立键→ 合成 KeyPress+KeyRelease（半按刚 startAf 就被合成 KeyRelease cancelAf）。
                //       硬件键改走 keyPressEvent/keyReleaseEvent → hwKey（一直已有的路径）。
                // Observe only. Always let Qt deliver the original event to its normal target.
                case EEventPointer: {
                    const TAdvancedPointerEvent *pt=we->Pointer();
                    if (!pt) break;
                    const int id=pt->PointerNumber();
                    win->noteGridWindow(we->Type(),int(pt->iType),id,
                        id==0 && pt->iType==TPointerEvent::EButton1Down ? we->Time().Int64() : 0);
                    // Never infer a contact from a legacy pointer (always ID 0)
                    // or from an event for another control in this application.
                    if (pt->IsAdvancedPointerEvent() && we->Handle() &&
                        reinterpret_cast<WId>(we->Handle())==win->internalWinId()) {
                        if (pt->iType==TPointerEvent::EButton1Down)
                            win->observeNativePointer(id,PcamNativeRelease::Down,we->Time().Int64());
                        else if (pt->iType==TPointerEvent::EDrag || pt->iType==TPointerEvent::EEnterHighPressure)
                            win->observeNativePointer(id,PcamNativeRelease::Drag,0);
                        else if (pt->iType==TPointerEvent::EButton1Up || pt->iType==TPointerEvent::EExitCloseProximity ||
                                 pt->iType==TPointerEvent::EOutOfRange)
                            win->observeNativePointer(id,PcamNativeRelease::End,we->Time().Int64());
                    }
                    const int phase=pt->iType==TPointerEvent::EButton1Down?0:
                        pt->iType==TPointerEvent::EDrag?1:pt->iType==TPointerEvent::EButton1Up?2:-1;
                    if (phase>=0)
                        win->observeGridPointer(phase,id,QPoint(pt->iPosition.iX,pt->iPosition.iY));
                    break;
                }
                case EEventFocusLost:   win->setForeground(false); break;
                case EEventFocusGained: win->setForeground(true); break;
                default: break;
                }
            }
        }
        return false;
    }
};

// 字体（2026-12-19）：中文只带小米兰亭Pro正常（Normal），粗体由 Qt 合成（用户替换普惠体）；
// 纯英文/数字用 Vision（正常靠 Regular，粗体靠 Vision-Bold）。随 SIS 安装到 E:/Pcam/fonts，启动时注册。旧 DeltaGrid 不再使用。
// （不塞 qrc：大字体 rcc C++ 数组会令 GCCE cc1plus 内存不足）
static QString loadAppFont(const QString &path, const char *tag)
{
    // 注意 Qt4.8 Symbian 的坑：addApplicationFont(path) 只接受 <3.5MB 的 .ttf；
    // 我们这个小平汉字库是 253KB 子集、Vision 是 .otf，但路径式对.otf直接拒绝。
    // 统一读成 QByteArray 走 addApplicationFontFromData，可绕过后缀限制（大小上限仍受 <3.5MB）。
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { GLOG(QString("FONT %1 open FAILED %2").arg(tag).arg(path)); return QString(); }
    if (f.size() <= 0 || f.size() > 3490000) { GLOG(QString("FONT %1 TOO BIG %2 bytes").arg(tag).arg(f.size())); return QString(); }   // v39：先判大小，不把超大文件读进内存
    const QByteArray data = f.readAll();
    f.close();
    if (data.size() > 3490000) { GLOG(QString("FONT %1 TOO BIG %2 bytes").arg(tag).arg(data.size())); return QString(); }
    const int id = QFontDatabase::addApplicationFontFromData(data);
    if (id < 0) { GLOG(QString("FONT %1 load FAILED %2 (%3 bytes)").arg(tag).arg(path).arg(data.size())); return QString(); }
    const QStringList fam = QFontDatabase::applicationFontFamilies(id);
    if (fam.isEmpty()) { GLOG(QString("FONT %1 ADDED but family empty -> Qt Symbian rejected (size/format) %2").arg(tag).arg(path)); return QString(); }
    GLOG(QString("FONT %1 -> %2 (%3 bytes)").arg(tag).arg(fam.first()).arg(data.size()));
    return fam.first();
}

static void pcamMsgHandler(QtMsgType, const char *msg)
{
    if (msg) GLOG(QString("[QT] ") + QString::fromLocal8Bit(msg));
}

int main(int argc, char *argv[])
{
    static GosClock clk; clk.start();
    PCamWindow::startClock = &clk;
    // 同版修订：启动首条日志前先读持久化开关；关闭时 main 后面所有 GLOG/Qt日志都被全局短路（不写启动日志/不创建日志文件）。
    // v1.2-beta r13：硬件直通取景早已禁用（真机崩溃）→ 窗口不再按 direct 设为"半透明背景"。
    // 之前 m_direct 仍被 ini 默认值 "direct" 置真 → 窗口带 WA_TranslucentBackground 且不透明绘制标记关闭，
    // 位图取景却画在半透明合成窗口上 → 偶发画面破碎/闪烁的根因。现强制：位图取景 + 不透明窗口。
    bool direct = false;
    QString drive, savedPath;
    int savedIndex=-1;
    bool lutOn=false;
    {
        QSettings s(HP("E:/Pcam/pcam.ini"), QSettings::IniFormat);
        drive=s.value("sddrive","F").toString().trimmed().toUpper();
        if (drive.size()!=1 || drive[0]<'A' || drive[0]>'Z' ||
            drive[0]=='C' || drive[0]=='D' || drive[0]=='E' || drive[0]=='Z') drive="F";
        savedPath=s.value("lutpath").toString();
        bool indexOk=false;
        savedIndex=s.value("lutsel",-1).toInt(&indexOk);
        if (!indexOk) savedIndex=-1;
        lutOn=s.value("lut",0).toInt()!=0;
        QApplication::setGraphicsSystem(s.value("gfx", "raster").toString());
        // 不设内置默认值：没有历史键时沿用旧行为（记录）；只有用户拨过开关才存在 logEnabled=0/1。
        if (s.contains("logEnabled")) { const QString lv = s.value("logEnabled").toString().trimmed(); if (lv == "0" || lv == "1") glogSetEnabled(lv == "1"); }
    }
    glogInit(HP("E:/Pcam/diag/pcam.log"));       // r21：尽量早就开日志（最早的启动行也别丢）；关闭时 glogInit 不开文件
    GLOG(QString("Pcam v%1 starting 808 r155 final 20261230").arg(DCAM_VERSION));
    DcApp app(argc, argv);
    glogInit(HP("E:/Pcam/diag/pcam.log"));       // QApplication 就绪后再确保一次（append 重开，不丢前面行）
    glogAsync();   // 打开应用后，普通日志只入队
    // Overlap disk recovery and initial colour processing with GUI-only font registration.
    PcamStartup startup;
    startup.drive=drive; startup.savedPath=savedPath;
    startup.enabled=lutOn; startup.savedIndex=savedIndex;
    // Qt 4 discovers image plugins on the first read. Construct their
    // factories here so they outlive the short-lived startup worker.
    // The worker still decodes the preview and applies the selected LUT.
    QImageReader::supportedImageFormats();
    startup.launch();
    g_famReg = loadAppFont(QString::fromLatin1("E:/Pcam/fonts/XiaoMiLanTingPro.ttf"), "CN-Regular");
    g_famBold = g_famReg;   // 中文只带小米兰亭Pro正常，粗体由 Qt 合成
    g_famVision = loadAppFont(QString::fromLatin1("E:/Pcam/fonts/Vision.ttf"), "EN-Regular");
    g_famVisionBold = loadAppFont(QString::fromLatin1("E:/Pcam/fonts/Vision-Bold.ttf"), "EN-Bold");
    if (g_famVision.isEmpty()) g_famVision = g_famReg;
    if (!g_famReg.isEmpty()) { QFont af = app.font(); af.setFamily(g_famReg); app.setFont(af); }
    qInstallMsgHandler(pcamMsgHandler);           // r21：Qt 的警告/断言也收进诊断日志
    GLOG(QString("Pcam v%1 diagnostic logging ON -> E:/Pcam/diag/pcam.log").arg(DCAM_VERSION));
    GLOG(QString("STARTUP QApplication at %1 ms").arg(clk.elapsed()));
    GLOG(QString("QT RUNTIME version=%1 built=%2").arg(QString::fromLatin1(qVersion())).arg(QT_VERSION_STR));
    int rc;
    {
        PCamWindow w(direct,0,&startup);
        if (direct) w.setAttribute(Qt::WA_TranslucentBackground, true);   // the direct viewfinder shows through our transparent pixels
        w.setAttribute(Qt::WA_LockLandscapeOrientation, true);
        app.win = &w;
        w.showFullScreen();
        GLOG(QString("STARTUP window shown %1x%2 at %3 ms").arg(w.width()).arg(w.height()).arg(clk.elapsed()));
        rc = app.exec();
        app.win = 0;
        GLOG(QString("exit rc=%1").arg(rc));
        glogFlush();    // 2026-12-25：日志改为批量缓冲；正常退出前强制落盘
    }   // 窗口析构前保留日志线程
    qInstallMsgHandler(0);
    if (!glogShutdown()) ::exit(0);   // 沿用现有工作线程超时退出策略
    return rc;
}
