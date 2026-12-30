// P cam - 纯拍照相机窗口（基于 ΔCam 汉化版改造，移除视频/远程/autotest）。
#include "pcamwindow.h"
#include "shotnames_p.h"
#include <thumbnailmanager_qt.h>
#include <stdlib.h>   // 2026-12-24：退出收尾超时 force exit
#include "camengine.h"
#include "camsys.h"
#include "tone.h"
#include "glog.h"
#include "senslevel.h"
#include "jpegmeta.h"
#include "noisered.h"
#include <QPainter>
#include <QPushButton>
#include <QAbstractItemModel>
#include <QListView>
#include <QIcon>
#include <QStandardItemModel>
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

// 中英切换：集中词表（按 UTF-8 字节序排序，二分查找）；词表不改逻辑/日志/数据。
static bool g_uiEn = false;
struct UiTrEntry { const char *zh; const char *en; };
static const UiTrEntry kUiTr[] = {
    { "3 秒", "3 s" },
    { "5 秒", "5 s" },
    { "9 秒", "9 s" },
    { "LUT · 库", "LUT Library" },
    { "LUT 冲洗失败 ", "LUT develop failed " },
    { "LUT 加载失败", "LUT load failed" },
    { "LUT 处理失败，请重试", "LUT failed, retry" },
    { "LUT 处理未启动，请重试", "LUT not started, retry" },
    { "LUT 套用失败", "LUT apply failed" },
    { "LUT 已应用，可保存效果", "LUT applied; can save" },
    { "SD卡已满！请及时清理！", "SD card full! Free space." },
    { "SD卡已满！请及时清理！已选E盘储存！", "SD full! Using E: storage." },
    { "UI language: Chinese / English.\nApplies immediately and is saved.", "UI language: Chinese / English.\nApplies immediately and is saved." },
    { "【注：开启将致界面卡顿】", "Note: may slow UI" },
    { "中", "Med" },
    { "中文", "Chinese" },
    { "中断", "Cancel" },
    { "井字", "Grid" },
    { "亮度", "Brightness" },
    { "仅存原片", "Original" },
    { "仅存成片", "Final Only" },
    { "低", "Low" },
    { "保存中...", "Saving..." },
    { "保存中…", "Saving…" },
    { "保存失败，请重试", "Save failed, retry" },
    { "保存失败：没有可用文件名", "Save failed: no filename" },
    { "保存效果", "Save LUT" },
    { "保存未启动，请重试", "Save not started, retry" },
    { "保存状态失效，请重试", "Save state lost, retry" },
    { "保存线程异常，请重启应用", "Save thread error; restart" },
    { "保存超时，请重试", "Save timeout, retry" },
    { "保存高清成片…", "Saving HD…" },
    { "储存卡", "Card" },
    { "储存卡已满或不可写！", "Card full or read-only!" },
    { "储存正在其他设备占用", "Storage in use by PC" },
    { "全部:", "All:" },
    { "全部:共%1个", "All:%1" },
    { "全部不保留", "Discard All" },
    { "全部保留", "Keep All" },
    { "全部删除", "Delete All" },
    { "关", "Off" },
    { "关闭", "Off" },
    { "内存已满！请及时清理！", "Memory full! Free space." },
    { "内置素材库", "Built-in" },
    { "分辨率过高，未套 LUT", "Too large; no LUT" },
    { "切换拍摄模式。\n拍照：标准自动曝光。\n夜景：夜景曝光程序，暗处更亮，自动联动辅助对焦灯与 5MP 超采样。", "Shooting mode.\nPhoto: standard auto exposure.\nNight: night exposure; brighter, AF light + 5MP." },
    { "删除", "Delete" },
    { "删除失败，请稍后重试", "Delete failed, retry" },
    { "加载中…", "Loading…" },
    { "十字", "Cross" },
    { "原图", "Original" },
    { "原片删除失败，请重试", "Delete original failed" },
    { "原片校验失败，未删除成片", "Original invalid, final kept" },
    { "原生", "Native" },
    { "去红眼", "Red-eye" },
    { "取景区直方图", "Histogram" },
    { "取景画面上的构图参考线：\n无 / 井字 / 螺旋 / 黄金 / 十字。", "Framing guides:\nNone / Grid / Spiral / Golden / Cross." },
    { "取景预览：关", "Preview: Off" },
    { "取景预览：开", "Preview: On" },
    { "可用内存不足，请关闭其他程序或换小图", "Low memory; use a smaller image" },
    { "后执行", "then delete" },
    { "启用", "On" },
    { "启用会致卡顿", "May slow UI" },
    { "噪点开关", "Film grain" },
    { "图库入口", "Gallery" },
    { "图片已更改，请重新选择", "Photo changed, reselect" },
    { "图片超过12MP，不支持LUT效果", "Over 12MP; no LUT" },
    { "图片超过9MP，不支持LUT效果", "Over 9MP; no LUT" },
    { "夜景", "Night" },
    { "存图位置", "Save To" },
    { "对比度", "Contrast" },
    { "对焦", "Focus" },
    { "对焦成功后的提示音：关闭 / 低 / 中 / 高。", "Focus beep: Off / Low / Med / High." },
    { "对焦提示音", "AF Beep" },
    { "导出失败：无法写入\nE:/Pcam/diag/", "Export failed: cannot write\nE:/Pcam/diag/" },
    { "导出日志", "Export Log" },
    { "导出诊断日志", "Diag Export" },
    { "导出诊断日志：把运行日志与当前状态快照保存到 E:/Pcam/diag/ 目录。\n需先打开「运行日志」。", "Export logs + state snapshot to E:/Pcam/diag/.\nEnable Run Log first." },
    { "尺寸 · 画质", "Size & Quality" },
    { "尺寸画质:%1 %2 %3", "Size:%1 %2 %3" },
    { "屏幕常亮", "Stay On" },
    { "屏幕常亮：打开后每秒重置一次活动计时，防止自动熄屏变暗。\n屏幕亮度由系统管控（本应用没有权限调高，保持原亮度）；只在应用前台生效，关闭/切后台即停止。", "Keep screen on (resets idle timer).\nBrightness is system-controlled; foreground only." },
    { "屏幕方向", "Orientation" },
    { "已保存：", "Saved: " },
    { "已取消定时", "Timer cancelled" },
    { "已导出：\n%1", "Exported:\n%1" },
    { "延时拍照", "Timer" },
    { "延时拍照：按下快门后倒计时 3 / 5 / 9 秒再拍。\n等待期间自动对好焦；再按一次快门可取消。", "Self-timer: 3 / 5 / 9 s after shutter.\nPress shutter again to cancel." },
    { "开", "On" },
    { "当前原片", "Original" },
    { "当前成片", "Final" },
    { "快门声", "Shutter" },
    { "成片尚未就绪，请重试", "Final not ready, retry" },
    { "所选图片不存在", "Image not found" },
    { "手机内存", "Phone" },
    { "打开", "On" },
    { "打开后在取景区左上方显示亮度分布。关闭后仅在曝光补偿页显示。", "Show the brightness histogram at the top left of the viewfinder. When off, it appears only in Exposure." },
    { "打开后，正档锐化并加颗粒。\n关闭后，正档只锐化。\n零档和负档不变。", "Positive texture levels sharpen and add film grain. Turn off for sharpening only. Negative levels still reduce noise." },
    { "拍照", "Photo" },
    { "拍照失败, ", "Capture failed, " },
    { "拍照时的官方快门声开关。\n打开：每次按下快门后播放系统 capture.wav。\n关闭：拍照不播放快门声；对焦提示音不受影响。", "System shutter sound.\nOn: plays capture.wav.\nOff: silent." },
    { "拍照模式", "Mode" },
    { "择图套色", "Pick Photo" },
    { "择色套图", "Pick LUT" },
    { "整", "Adjust" },
    { "文件号已满！请清理照片", "File number full; clear photos" },
    { "无", "None" },
    { "无法查看此图", "Cannot view image" },
    { "无法预览", "No preview" },
    { "无穷远", "Infinity" },
    { "日光", "Daylight" },
    { "暂无照片\n拍照后会显示在这里", "No photos\nShots appear here" },
    { "曝光", "EV" },
    { "曝光补偿", "EV Comp" },
    { "最新拍摄", "Latest" },
    { "未检测到储存卡，请插入或改用自动/手机内存", "No card; use Auto or Phone." },
    { "构图", "Guides" },
    { "标准", "Std" },
    { "根目录", "Root" },
    { "横屏锁定", "Landscape lock" },
    { "正在保存，请稍候", "Saving…" },
    { "正在删除…", "Deleting…" },
    { "正在启动传感器…", "Starting sensor…" },
    { "正在导出诊断日志…", "Exporting logs…" },
    { "清理成片失败，请重试", "Cleanup final failed" },
    { "清理成片超时，请重试", "Cleanup timed out, retry" },
    { "清理文件失败，请重试", "Cleanup failed, retry" },
    { "滑动调节质感", "Swipe to adjust" },
    { "点 击 看 原 片", "Tap for original" },
    { "点 击 看 成 片", "Tap for final" },
    { "点击切换", "Tap to switch" },
    { "照片冲洗中…", "Developing…" },
    { "照片的保存位置：自动判断 → 优先储存卡；也可固定手机内存或储存卡。", "Photo storage:\nAuto (card first) / Phone / Card." },
    { "特写", "Macro" },
    { "画质", "Quality" },
    { "界面语言：中文 / English。\n切换后立即生效，设置会记住。", "UI language: Chinese / English.\nApplied and saved immediately." },
    { "白平衡", "WB" },
    { "白炽灯", "Tungsten" },
    { "相机未就绪，已取消拍摄", "Camera not ready; cancelled" },
    { "确认", "OK" },
    { "竖屏锁定", "Portrait lock" },
    { "系统多媒体资料", "System" },
    { "素材库", "Gallery" },
    { "素材库按钮的入口：\n内置素材库 / 系统多媒体资料 / 最新拍摄（用系统多媒体资料打开最新一张照片）。", "Gallery button opens:\nBuilt-in / System / Latest shot." },
    { "自动", "Auto" },
    { "自动判断", "Auto" },
    { "自动方向", "Auto rotate" },
    { "自动方向随手机转动。锁定后界面保持所选方向，拍摄方向仍由传感器判断。", "Auto rotate follows the phone. A lock fixes the interface only. The sensor still determines photo orientation." },
    { "荧光灯", "Fluorescent" },
    { "螺旋", "Spiral" },
    { "设置", "Settings" },
    { "语言", "Language" },
    { "说明", "Info" },
    { "调", "Adj" },
    { "调整", "Adjust" },
    { "质感未应用，请重试或选0档", "Texture skipped. Retry or choose 0" },
    { "超焦", "Hyperfocal" },
    { "超精细", "Fine" },
    { "辅助对焦", "AF Light" },
    { "辅助对焦灯开关。\n打开：夜景模式下每次对焦都亮灯辅助合焦；拍照模式下仅触摸对焦瞬间亮灯。\n关闭：对焦灯始终不亮。", "AF-assist light.\nOn: night AF and touch AF.\nOff: never." },
    { "运行日志", "Run Log" },
    { "运行日志已关闭，无法导出。\n请先在设置中打开「运行日志」。", "Run log is off. Enable it in Settings." },
    { "运行日志开关。\n启用：照旧记录运行日志，便于排查问题。\n关闭：全局停止日志记录（所有线程都不再写，导出也不可用）；已有日志文件保留，下次启动仍保持关闭。", "Run log.\nOn: record diagnostics.\nOff: stop all logging; export disabled." },
    { "运行日志：已关闭\n已有日志保留；下次启动也不写日志", "Run Log: Off\nExisting logs kept; stays off." },
    { "运行日志：已开启", "Run Log: On" },
    { "运行日志：开启失败\n无法写入 E:/Pcam/diag/pcam.log", "Log enable failed:\ncannot write E:/Pcam/diag/pcam.log" },
    { "还没有照片", "No photos yet" },
    { "错误: ", "Error: " },
    { "闪光灯", "Flash" },
    { "阴天", "Cloudy" },
    { "饱和度", "Saturation" },
    { "高", "High" },
    { "高清预览准备中，请稍候", "Preparing HD preview…" },
    { "高等", "High" },
    { "黄金", "Golden" },
};
static QString uiTr(const char *zh)
{
    int lo = 0, hi = (int)(sizeof(kUiTr) / sizeof(kUiTr[0])) - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        const int c = ::strcmp(kUiTr[mid].zh, zh);
        if (c == 0) return QString::fromUtf8(kUiTr[mid].en);
        if (c < 0) lo = mid + 1; else hi = mid - 1;
    }
    return QString::fromUtf8(zh);
}
#define U(s) (g_uiEn ? uiTr(s) : QString::fromUtf8(s))

// ================================================================ 后台冲洗线程
// LUT 套色在此线程做，主线程保持响应。
// 画面调节（前置声明：LutWorker 后台线程使用；实现见下方）
static void applyAdjPreview(QImage &img, int sat, int contrast, int bright);
#ifdef PCAM_TARGET_N8
static const qint64 kLutMaxPixels = Q_INT64_C(9000000);
#else
static const qint64 kLutMaxPixels = Q_INT64_C(12000000);
#endif
static void applyPreviewGains(QImage &img, int ev, int wb, int g16);
static void drawGalleryToast(QPainter &p, const QString &msg);   // 居中金色 toast（素材库/冲图/主界面统一）

// U30：FNV-1a(源路径) + 档位 → 固定 seed；同一张图同一档的预览/即时预览/成片颗粒随机序列一致，可重复验收。
static quint32 nrSeedFor(const QString &src, int nr)
{
    quint32 h = 2166136261u;
    for (int i = 0; i < src.length(); i++) { h ^= (quint32)src.at(i).unicode(); h *= 16777619u; }
    h ^= (quint32)nr * 2654435761u;
    h ^= 0x6A09E667u;
    return h ? h : 1u;
}

#ifdef PCAM_TARGET_N8
static const QSize kDevPreviewFit(480, 360);  // 2026-12-26 N8性能：图区实际480×360，预览/即时NR按1:1像素处理，避免820×460超采样
#else
static const QSize kDevPreviewFit(820, 460);   // 2026-12-23：冲洗预览像素高于屏幕约100（屏高360→460），4:3约613×460、16:9约818×460，保清晰度
#endif
// 2026-12-26 N8触控手感：4px作为滑动阈值太低，N8手指按压漂移5–16px很常见 → 被误判滑动，LUT/选项点不中、返回/双击失效。
// 抬手容差同步放宽；808保持原值不变。
#ifdef PCAM_TARGET_N8
static const int kTouchSlop = 24;       // 垂直列表：移动超过24px才进入滚动（此前4px）
static const int kGalTouchSlop = 30;    // 看单图：平移判定门限（此前4px），避免点按/双击被识别为拖动
static const int kTapTolMove = 24;      // 列表点按抬手容差
static const int kGalTapTol = 32;       // 看单图点按/双击抬手容差
static const int kGalGridTapTol = 24;   // 素材库网格点按容差
#else
static const int kTouchSlop = 4;
static const int kGalTouchSlop = 4;
static const int kTapTolMove = 16;
static const int kGalTapTol = 16;
static const int kGalGridTapTol = 8;
#endif
// 2026-12-23：快速预览解码 —— 与内置素材库快速预览同一策略：JPEG 直接按目标宽 DCT 缩印（setScaledSize），
// 并 setQuality(49) 让 Qt JPEG 用 JDCT_IFAST、关闭 fancy upsampling。首屏480档按约1/8解码(500x375)、
// 调NR的800档按约1/4解码(1000x750)，不再为小预览整幅解 4000x3000；失败回退整幅 load 再 scaled（正确性兜底）。
// fullSize 回传原图尺寸（供 NR 半径按 w/fullW 缩放）。mode 回传实际路径（写日志验证）。
static QImage pcamPreviewDecode(const QString &path, int targetW, QSize *fullSize, const QByteArray &data = QByteArray(), QString *mode = 0)
{
    QBuffer buf;
    QImageReader rd;
    if (!data.isEmpty()) { buf.setData(data); buf.open(QIODevice::ReadOnly); rd.setDevice(&buf); }
    else rd.setFileName(path);
    const QSize os = rd.size();
    if (fullSize) *fullSize = os;
    QString used = "full";
    QImage im;
    if (os.isValid() && os.width() > targetW + 4) {
        const QSize t(targetW, qMax(1, (int)((qint64)targetW * os.height() / os.width())));
        if (t.isValid()) {
            rd.setQuality(49);            // Qt JPEG: <50 → JDCT_IFAST + 不做 fancy upsampling/平滑二次缩放
            rd.setScaledSize(t);          // DCT 缩印，避免整幅12MP解码
            im = rd.read();
            if (!im.isNull()) used = QString("fast-jpeg-scaled q49 target=%1").arg(targetW);
        }
    }
    if (im.isNull()) {
        QImage t;
        if (data.isEmpty() ? t.load(path) : t.loadFromData(data)) im = t;
    }
    if (!im.isNull() && im.width() > targetW + 4)
        im = im.scaled(targetW, qMax(1, (int)((qint64)targetW * im.height() / im.width())), Qt::IgnoreAspectRatio,
                       (targetW <= 500) ? Qt::SmoothTransformation : Qt::FastTransformation);   // 整幅回退路径仍自适应缩到目标
    // 审计修复：缓冲预览的 path 可能还在 CapWriter .tmp 未rename；有内存 data 时直接从JPEG数据读方向（相机缓冲已写Exif），避免首张竖拍预览横显
    const int eo = !data.isEmpty() ? jpegExifOrientation(data) : jpegExifOrientationFile(path);
    if (eo != 1) { im = jpegOrientImage(im, eo); if (fullSize && (eo == 5 || eo == 6 || eo == 7 || eo == 8)) { const QSize fs = *fullSize; *fullSize = QSize(fs.height(), fs.width()); } }
    if (mode) *mode = used;
    return im;
}

// 审计修复：即时预览/FG1 的 NR 负档参考宽按 EXIF 显示方向（与 worker 预览/fullSize 交换一致），避免竖拍基准不一致。
static int previewDisplayWidth(const QString &path)
{
    QImageReader rr(path);
    const QSize sz = rr.size();
    if (!sz.isValid() || sz.width() <= 0 || sz.height() <= 0) return 0;
    const int eo = jpegExifOrientationFile(path);
    if (eo == 5 || eo == 6 || eo == 7 || eo == 8) return sz.height();
    return sz.width();
}

// ================================================================ r88：LUT 成片/备份的临时文件、提交闸门与派生文件清理
// 约定（全部与原片同目录、与最终名同卷 → QFile::rename 才是原子替换）：
//   成片临时  <dst>.tmp<jobId>       （dst = <原片去扩展名>_LUT.jpg）
//   .nr0 临时 <dst>.nr0.tmp<jobId>
// 只有整条链路成功、且提交闸门仍允许本 jobId 时，worker 才把临时文件 rename 成最终名；
// abort/失败只删自己的临时文件，绝不删除 / 截断上一版有效的 *_LUT.jpg。
// 预览 job（finalStep=false）只回传内存里的缩小预览图，从不写 dst —— 最终名的唯一写者是定稿 job。
//
// 提交闸门：单靠 g_jobAbort 的协作检查有一个竞态窗口 —— 窗口已 abort 并开始清理后，worker 可能刚过完
// 最后一个检查点，仍把 temp rename 回来（清理完又「复活」）。这里用一把文件级锁把「jobId 是否仍是
// 当前被允许的任务」和「temp→最终名的提交」串行化：submit() 在锁内放行新 jobId；abort/stop/清理
// 在锁内撤销；worker 只在锁内、且闸门仍等于自己 jobId 时才能 rename。闸门撤销后 worker 即使跑过
// 检查点也无法提交（会删掉自己的 temp），旧 job 不可能覆盖新结果。
static QMutex g_lutCommitMutex;          // 只保护 g_lutCommitJobId 与 temp→最终名的 rename（临界区很短）
static int g_lutCommitJobId = 0;         // 当前唯一允许提交最终名的 jobId（0 = 无）
static void lutGateAllow(int jobId) { QMutexLocker l(&g_lutCommitMutex); g_lutCommitJobId = jobId; }
static void lutGateRevoke() { QMutexLocker l(&g_lutCommitMutex); g_lutCommitJobId = 0; }
static bool lutGateAllows(int jobId) { QMutexLocker l(&g_lutCommitMutex); return g_lutCommitJobId == jobId; }

// 统一删除入口：成功/本来就不存在返回 true；删除失败写日志并返回 false。
// 关键用户文件路径必须检查返回值，不能把“界面已移走”误当成“磁盘已删除”。
static bool confirmedMissing(const QString &path)
{
#ifdef Q_OS_SYMBIAN
    QString native=path;
    native.replace('/','\\');
    const TPtrC name(reinterpret_cast<const TUint16*>(native.utf16()),native.length());
    TEntry entry;
    RFs fs;
    if (fs.Connect()!=KErrNone) return false;
    const TInt rc=fs.Entry(name,entry);
    fs.Close();
    return rc==KErrNotFound;
#else
    return QFileInfo(path).dir().exists() && !QFileInfo(path).exists();
#endif
}
// 统一删除入口：成功/本来就不存在返回 true；删除失败写日志并返回 false。
// 关键用户文件路径必须检查返回值，不能把“界面已移走”误当成“磁盘已删除”。
static bool removeFileChecked(const QString &path, const char *why)
{
    if (path.isEmpty()) return true;
    if (QFile::remove(path)) return true;
    if (confirmedMissing(path)) return true;
    GLOG(QString("REMOVE FAILED [%1] %2").arg(QString::fromLatin1(why ? why : "file")).arg(path));
    return false;
}

static bool allDigitsOnly(const QString &s)
{
    if (s.isEmpty()) return false;
    for (int i = 0; i < s.length(); i++) if (!s.at(i).isDigit()) return false;
    return true;
}

// QFileInfo::size() can report zero on a locked or disappearing volume.
// Never delete a "zero-byte" photo on a directory hint alone.
static bool devVerifiedEmpty(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) && f.size()==0 && f.error()==QFile::NoError;
}

static bool devOutputFileValid(const QString &path)
{
    if (path.isEmpty()) return false;
    const QFileInfo fi(path);
    return fi.isFile() && fi.size() > 0;
}

// 文件身份只在选图、提交和后台处理时复核，拖动和绘制时不访问文件。
static QString lutInputStamp(const QString &src)
{
    // FAT timestamps can be identical after a same-size replacement. Sample
    // both ends as on 808, without reading an entire large JPEG on the UI.
    QFile f(src);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    const qint64 bytes=f.size();
    if (bytes<=0) return QString();
    const int n=bytes<=32*1024 ? int(bytes) : 1024;
    QByteArray sample=f.read(n);
    if (sample.size()!=n) return QString();
    if (bytes>n) {
        if (!f.seek(bytes-n)) return QString();
        sample+=f.read(n);
        if (sample.size()!=2*n) return QString();
    }
    const QFileInfo fi(f);
    if (fi.size()!=bytes || !fi.lastModified().isValid() || f.error()!=QFile::NoError) return QString();
    const QByteArray tag=QCryptographicHash::hash(sample,QCryptographicHash::Sha1).toHex().left(16);
    return QString::fromLatin1(tag)+"_"+QString::number(bytes)+"_"+QString::number(fi.lastModified().toMSecsSinceEpoch());
}

// U12：择图全尺寸处理前的内存预检。解码 + LUT + 编码工作副本按约 6 字节/像素估算，另留 12MB 波动余量。
// 与 NR 的堆预检同口径：堆空闲 + 系统空闲 RAM 相加；读不到读数时不误判，交给分配失败兜底。
static bool lutPickMemoryOk(qint64 pixels, qint64 *availOut = 0)
{
    const qint64 need = pixels * 6 + Q_INT64_C(12) * 1024 * 1024;
    if (availOut) *availOut = -1;
#ifdef Q_OS_SYMBIAN
    TInt biggest = 0;
    const TInt heapFree = User::Available(biggest);
    TInt ramFree = 0;
    const bool haveRam = (HAL::Get(HALData::EMemoryRAMFree, ramFree) == KErrNone && ramFree >= 0);
    if (haveRam && heapFree > 0) {
        const qint64 avail = (qint64)(heapFree > 0 ? heapFree : 0) + (qint64)(haveRam ? ramFree : 0);
        if (availOut) *availOut = avail;
        if (avail < need) {
            GLOG(QString("LUTPICK memory precheck FAIL pixels=%1 avail=%2KB need=%3KB").arg(pixels).arg(avail / 1024).arg(need / 1024));
            return false;
        }
        GLOG(QString("LUTPICK memory precheck OK pixels=%1 avail=%2KB need=%3KB").arg(pixels).arg(avail / 1024).arg(need / 1024));
    }
#else
    Q_UNUSED(pixels);
#endif
    return true;
}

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
static bool safeReplaceFile(const QString &tmp, const QString &dst, bool requireEmpty = false,
                            bool createOnly = false, const QString &expectedDst = QString(),
                            const QString &expectedSrc = QString())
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
                (!expectedDst.isEmpty() && lutInputStamp(old)!=expectedDst)) {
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
        if (moved && !removeFileChecked(old, "safeReplace previous .old")) GLOG(QString("safeReplaceFile: previous backup left -> %1").arg(old));
        return true;
    }
    if (moved) {
        // r100：回滚结果要检查 —— 回滚失败就留着 .old（它是最后一份完整旧稿，后续清理/扫描会还原）
        if (!commit.move(old, dst)) GLOG(QString("safeReplaceFile: rollback FAILED, keep .old -> %1").arg(old));
    }
    return false;
}

// A free name is not proof that this process created the file.
// The writer and UI both use the existing commit lock for these receipts.
struct DevReceipts {
    QString raw, dst, zero, rawTag, dstTag, zeroTag;
    bool owns(const QString &path) const {
        if (path.isEmpty()) return false;
        const QString tag=path==raw ? rawTag : path==dst ? dstTag : path==zero ? zeroTag : QString();
        return !tag.isEmpty() && tag==lutInputStamp(path);
    }
    bool publish(const QString &from,const QString &to) {
        if (to.isEmpty() || (to!=dst && to!=zero) || !owns(raw)) return false;
        QString &prior=to==dst ? dstTag : zeroTag;
        const QString tag=lutInputStamp(from);
        if (tag.isEmpty()) return false;
        const bool create=prior.isEmpty() || confirmedMissing(to);
        if (!safeReplaceFile(from,to,false,create,prior,tag)) return false;
        prior=tag;
        if (from==zero) zeroTag.clear();
        return true;
    }
};
static DevReceipts g_devFiles;
static void devBegin(const QString &raw,const QString &dst)
{
    DevReceipts shot;
    shot.raw=raw; shot.dst=dst;
    if (!dst.isEmpty()) shot.zero=dst+".nr0";
    shot.rawTag=lutInputStamp(raw);
    QMutexLocker lock(&g_lutCommitMutex);
    g_devFiles=shot;
}
static bool devOwns(const QString &path)
{
    QMutexLocker lock(&g_lutCommitMutex);
    return g_devFiles.owns(path);
}


// 在闸门锁内提交临时文件 → 最终名。返回 1=已提交；0=闸门已撤销（调用方删 temp、不回调）；-1=改名失败（temp 由调用方清）。
static int lutGateCommit(int jobId, const QString &tmp, const QString &dst)
{
    QMutexLocker l(&g_lutCommitMutex);
    if (g_lutCommitJobId != jobId) return 0;
    if (!dst.isEmpty() && (dst==g_devFiles.dst || dst==g_devFiles.zero)) {
        if (g_devFiles.publish(tmp,dst)) return 1;
    } else if (safeReplaceFile(tmp,dst,false,true)) return 1;
    removeFileChecked(tmp, "lutGateCommit failed temp");
    return -1;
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

// beta：择图套色保存另取新名，绝不覆盖原图或已有成片（_LUT.jpg 存在则 _LUT2.jpg…）
static QString uniqueLutPickPath(const QString &src, const QString &sdDrive = QString())
{
    const QString base = devLutPathOf(src);
    if (base.isEmpty()) return QString();
    if (lutOutputNameFreeEitherVolume(base, sdDrive)) return base;
    const int dot = base.lastIndexOf('.');
    const QString stem = (dot > 0) ? base.left(dot) : base;
    const QString ext = (dot > 0) ? base.mid(dot) : QString(".jpg");
    for (int i = 2; i < 1000; i++) { const QString p = stem + QString::number(i) + ext; if (lutOutputNameFreeEitherVolume(p, sdDrive)) return p; }
    return QString();
}

// U5：择图保存用 O_EXCL 原子占名。零字节占位符在整段保存期间保留，
// finalize 时用 safeReplaceFile 原子换入成片；失败/超时只删仍然为 0 字节的自家占位符。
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

static QString reserveUniqueLutPickPath(const QString &src, const QString &sdDrive = QString())
{
    const QString base = devLutPathOf(src);
    if (base.isEmpty()) return QString();
    if (lutOutputNameFreeEitherVolume(base, sdDrive)) {
        if (reserveNewPickFile(base)) return base;
        if (!QFile::exists(base)) return QString();   // 第二轮：名称空闲却建不出（只读/掉卷/空间不足）→ 立即失败，不再空扫 999 个名
    }
    const int dot = base.lastIndexOf('.');
    const QString stem = (dot > 0) ? base.left(dot) : base;
    const QString ext = (dot > 0) ? base.mid(dot) : QString(".jpg");
    for (int i = 2; i < 1000; i++) {
        const QString p = stem + QString::number(i) + ext;
        if (!lutOutputNameFreeEitherVolume(p, sdDrive)) continue;
        if (reserveNewPickFile(p)) return p;
        if (!QFile::exists(p)) return QString();
    }
    return QString();
}

// U11：只删本次预执行的确定路径（.pickprep、.pickprep.tmp<jobId>、可选 .pickprep.old），绝不枚举目录通配。
static int removeLutPickPrepExactFiles(const QString &prep, int jobId, bool includeOld)
{
    int n = 0;
    if (prep.isEmpty()) return n;
    QStringList paths;
    paths << prep;
    if (includeOld) paths << (prep + ".old");
    if (jobId > 0) paths << (prep + QString(".tmp%1").arg(jobId));
    for (int i = 0; i < paths.size(); i++) {
        if (!QFile::exists(paths[i])) continue;
        if (removeFileChecked(paths[i], "LUT pick prep temp")) n++;
    }
    return n;
}

// 供「从LUT库择图确认」与「素材库单图择色套图」两条入口共用，保证预览规则一致；不影响全尺寸保存源图。
static QSize lutPreviewSize(const QSize &source)
{
    if (source.width()<=0 || source.height()<=source.width()) return QSize(340,222);
    QSize fit=source;
    fit.scale(245,280,Qt::KeepAspectRatio);
    // Near-square portrait crops must stay portrait even after integer rounding.
    const int w=qMax(1,fit.width());
    return QSize(w,qMax(w+1,fit.height()));
}

static QImage lutPickPreviewBase(const QImage &src)
{
    // GalDec already applied EXIF orientation. Keep the full upright frame
    // and scale once, straight to a reusable card for both handset poses.
    if (src.isNull()) return QImage();
    const bool vertical=src.height()>src.width();
    const QSize box=vertical ? lutPreviewSize(src.size()) : QSize(520,360);
    QImage base=src;
    if (vertical || src.width()>box.width() || src.height()>box.height())
        base=src.scaled(box,vertical ? Qt::IgnoreAspectRatio : Qt::KeepAspectRatio,Qt::SmoothTransformation);
    return base.convertToFormat(QImage::Format_RGB32);
}

// 清理某张照片的全部派生文件（path = 原片路径）：
//   removeFinal=false：只清 *.nr0 与所有 *.tmp<jobId>（保留已提交的最终 *_LUT.jpg）
//   removeFinal=true ：连同最终 *_LUT.jpg 一起清（仅存原片 / 全部不保留）
// 目录枚举按完整成片文件名做前缀匹配，只认精确后缀，不会误删其它照片。清理前先在同一把锁里撤销提交闸门：
// 一旦开始清理，在途 worker 就不能再把 temp rename 回来（它会在下一次 lutGateCommit 被拒并删掉自己的 temp）。
static bool devCleanupLutFiles(const QString &path, bool removeFinal, const QString &finalPath = QString())
{
    const QString dst = finalPath.isEmpty() ? devLutPathOf(path) : finalPath;
    DevReceipts session;
    { QMutexLocker gate(&g_lutCommitMutex); g_lutCommitJobId=0; session=g_devFiles; }
    if (!finalPath.isEmpty() && session.dst!=finalPath) return true;
    if (dst.isEmpty()) return true;
    const int sl = dst.lastIndexOf('/');
    const QString dirPath = (sl >= 0) ? dst.left(sl) : QString(".");
    const QString base = (sl >= 0) ? dst.mid(sl + 1) : dst;      // 例：DCM_0001_LUT.jpg
    GLOG(QString("DEV cleanup %1 removeFinal=%2").arg(dst).arg(removeFinal ? 1 : 0));
    QDir d(dirPath);
    const bool tracked=!dst.isEmpty() && dst==session.dst;
    if (!d.exists()) return !tracked || ((!removeFinal || session.dstTag.isEmpty()) && session.zeroTag.isEmpty());
    bool allOk = true;
    QStringList fl = d.entryList(QStringList() << (base + "*"), QDir::Files);
    if (tracked && removeFinal && !session.dstTag.isEmpty() && !fl.contains(base,Qt::CaseInsensitive)) fl << base;
    if (tracked && !session.zeroTag.isEmpty() && !fl.contains(base+".nr0",Qt::CaseInsensitive)) fl << base+".nr0";
    const QString bl = base.toLower();   // r90：大小写不敏感（统一 toLower 比较）
    for (int i = 0; i < fl.size(); i++) {
        const QString &n = fl[i];
        const QString nl = n.toLower();
        const QString tmpNr0 = bl + ".nr0.tmp";
        const QString tmpFin = bl + ".tmp";
        if (tracked && (nl==bl || nl==bl+".nr0" || nl==bl+".old" || nl==bl+".nr0.old")) {
            if (nl==bl && !removeFinal) continue;
            const QString expected=nl.startsWith(bl+".nr0") ? session.zeroTag : session.dstTag;
            if (expected.isEmpty()) continue;
            const QString current=lutInputStamp(d.filePath(n));
            if (current!=expected) {
                if (current.isEmpty() && !confirmedMissing(d.filePath(n))) allOk=false;
                continue; // a different file at the same path is never ours to discard
            }
        }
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
            // r100：回滚失败留下的 .old 是最后一份完整旧稿 → 正式文件有效时才删；缺失/0字节时还原（0字节旧稿不复活）
            const QString cur = d.filePath(n);
            if (removeFinal) { if (!removeFileChecked(cur, "DEV cleanup old backup")) allOk = false; continue; }   // r100b：要删成片时不能把 .old 还原回来（否则成片复活）
            const QString tgt = cur.left(cur.length() - 4);
            if (devOutputFileValid(tgt)) { if (!removeFileChecked(cur, "DEV cleanup old shadow")) allOk = false; }
            else {
                if (QFile::exists(tgt)) { if (!devVerifiedEmpty(tgt) || !removeFileChecked(tgt, "DEV cleanup invalid shadow")) { allOk = false; continue; } }
                if (!QFile::rename(cur, tgt)) { GLOG(QString("DEV cleanup restore .old FAILED -> %1").arg(tgt)); allOk = false; }
                else if (devVerifiedEmpty(tgt)) { if (!removeFileChecked(tgt, "DEV cleanup empty restored old")) allOk = false; }
            }
        }
        // 其余（base 开头的其它文件）一律不动
    }
    return allOk;
}

// 窗口侧的原子复制（nr0 备份 / 归零恢复）：src → <dst>.tmp<tag> → dst。
// 先把临时文件完整写好；成功后才删旧目标并 rename。失败只清自己的临时文件（旧 dst 不会被提前删除）。
static bool devAtomicCopy(const QString &src, const QString &dst, int tag)
{
    if (!devOwns(src)) return false;
    const QString tmp = dst + QString(".tmp%1").arg(tag);
    if (!removeFileChecked(tmp, "devAtomicCopy stale temp")) return false;
    if (!QFile::copy(src, tmp)) { removeFileChecked(tmp, "devAtomicCopy failed temp"); return false; }
    // U19：复制出来的临时件也先 flush/fsync 并核对大小，再交给 safeReplaceFile 原子替换。
    {
        QFile tf(tmp);
        bool ok = tf.open(QIODevice::ReadWrite);
        if (ok) {
            ok = tf.flush();
#ifdef Q_OS_SYMBIAN
            // 根因修复：Symbian Qt4 QFile 是 RFile 后端，handle() 返回 -1（非POSIX fd）；QFile::flush() 已调用 RFile::Flush()，不再对 -1 调用 ::fsync。
#endif
            if (ok && tf.error() != QFile::NoError) ok = false;
            tf.close();
        }
        if (!ok || QFileInfo(tmp).size() != QFileInfo(src).size()) {
            GLOG(QString("devAtomicCopy sync/size FAIL tmp=%1").arg(tmp));
            removeFileChecked(tmp, "devAtomicCopy unverified temp");
            return false;
        }
    }
    {
        QMutexLocker lock(&g_lutCommitMutex);
        if (g_devFiles.owns(src) && g_devFiles.publish(tmp,dst)) return true;
    }
    removeFileChecked(tmp, "devAtomicCopy replace failed temp");
    return false;
}

// 2026-12-23：0档确定时 .nr0 已是完整成片，直接同卷改名落最终名（毫秒级；避免主线程整份复制被worker大图保存写卡拖住）；
// 改名失败才回退旧的 temp+copy+安全替换。safeReplaceFile 会先备份旧目标，失败回滚，旧目标不丢。
static bool devAtomicMoveOrCopy(const QString &src, const QString &dst, int tag)
{
    if (src.isEmpty() || dst.isEmpty() || src == dst) return false;
    if (!QFile::exists(src)) return false;
    {
        QMutexLocker lock(&g_lutCommitMutex);
        if (!g_devFiles.owns(src)) return false;
        if (g_devFiles.publish(src,dst)) return true;
    }
    return devAtomicCopy(src, dst, tag);
}

// 启动 / 退出时清扫上次崩溃、断电、被系统杀进程留下的孤儿。
// U17/U18：只认本程序严格命名：_LUT.jpg / _LUT<digits>.jpg 的 .nr0、.old、.nr0.old、
// .tmp<digits>、.nr0.tmp<digits>；以及 .jpg.pickprep、.pickprep.old、.pickprep.tmp<digits>。
// 不删最终成片、不删 .old 对应的正式文件，也绝不用宽通配后缀。
static int devSweepStaleAux(const QString &sdDrive)
{
    QStringList roots;
    roots << HP("E:/DCIM/Pcam");
    if (!sdDrive.isEmpty()) roots << (sdDrive + QString(":/DCIM/Pcam"));
    int removed = 0;
    for (int r = 0; r < roots.size(); r++) {
        QDir d(roots[r]);
        if (!d.exists()) continue;
        const QString otherRoot = (roots[r] == HP("E:/DCIM/Pcam"))
            ? (sdDrive.isEmpty() ? QString() : (sdDrive + QString(":/DCIM/Pcam")))
            : HP("E:/DCIM/Pcam");
        // A completed raw JPEG may remain in .tmp after a failed rename. Never sweep it.
        const QStringList co = d.entryList(QStringList() << "DCM_????.jpg.old" << "DCM_????.JPG.old", QDir::Files);
        for (int i = 0; i < co.size(); ++i) {
            const QString cur = d.filePath(co[i]);
            const QString tgt = cur.left(cur.length() - 4);
            const QString otherTgt = (otherRoot.isEmpty() || otherRoot == roots[r]) ? QString()
                : (otherRoot + "/" + co[i].left(co[i].length() - 4));
            // 第二轮（W1 遗漏）：另一卷已有同名正式件（例如离线卡上线前刚拍的 E 盘新片）→ 不把旧 .old 复活去遮蔽它
            if (QFile::exists(tgt) || (!otherTgt.isEmpty() && QFile::exists(otherTgt))) GLOG("SWEEP keep conflicting original backup " + cur);
            else if (QFile::rename(cur, tgt)) removed++;
        }
        const QStringList all = d.entryList(QDir::Files);
        for (int i = 0; i < all.size(); i++) {
            const QString n = all[i];
            const QString low = n.toLower();
            const QString cur = d.filePath(n);
            const int pickAt = low.indexOf(QString(".jpg.pickprep"));
            if (pickAt >= 0) {
                const QString suf = low.mid(pickAt + 13);   // ".jpg.pickprep" 长度 13
                const bool okSuf = suf.isEmpty() || suf == QString(".old")
                    || (suf.startsWith(QString(".tmp")) && allDigitsOnly(suf.mid(4)))
                    || (suf.startsWith(QString(".tmp")) && suf.endsWith(QString(".exif")) && suf.length() > 9 && allDigitsOnly(suf.mid(4, suf.length() - 9)));
                if (okSuf && removeFileChecked(cur, "sweep pickprep orphan")) removed++;
                continue;
            }
            // U5：崩溃/断电留下的零字节 O_EXCL 占位成片不是有效照片，启动清扫时归零回收（有效成片 size>0 绝不动）。
            if (isLutOutputJpgName(low) && devVerifiedEmpty(cur)) {
                if (removeFileChecked(cur, "sweep empty LUT placeholder")) { removed++; GLOG(QString("SWEEP removed empty placeholder %1").arg(cur)); }
                continue;
            }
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
            QString targetSuffix;
            bool isOld = false;
            if (low.endsWith(QString(".nr0.old"))) { base = low.left(low.length() - 8); targetSuffix = ".nr0"; isOld = true; }
            else if (low.endsWith(QString(".old"))) { base = low.left(low.length() - 4); isOld = true; }
            else if (low.endsWith(QString(".nr0"))) { base = low.left(low.length() - 4); }
            else {
                const int t = low.lastIndexOf(QString(".tmp"));
                if (t > 0 && allDigitsOnly(low.mid(t + 4))) {
                    QString b = low.left(t);
                    if (b.endsWith(QString(".nr0"))) b = b.left(b.length() - 4);
                    base = b;
                }
            }
            if (base.isEmpty() || !isLutOutputJpgName(base)) continue;
            if (isOld) {
                if (targetSuffix == QString(".nr0")) {   // 审计修复：.nr0.old 为辅助备份，直接清（避免顺序依赖残留）
                    if (removeFileChecked(cur, "sweep nr0 old")) removed++;
                    continue;
                }
                const QString tgt = cur.left(cur.length() - 4);   // 保留原文件名大小写
                const QString tgtName = tgt.mid(tgt.lastIndexOf('/') + 1);
                const QString otherTgt = (otherRoot.isEmpty() || otherRoot == roots[r]) ? QString() : (otherRoot + "/" + tgtName);
                if (devOutputFileValid(tgt)) { if (removeFileChecked(cur, "sweep shadowed .old")) removed++; }
                else if (!otherTgt.isEmpty() && devOutputFileValid(otherTgt)) { GLOG("SWEEP keep conflicting .old (other volume has target) " + cur); }
                else {
                    if (QFile::exists(tgt)) { if (!devVerifiedEmpty(tgt) || !removeFileChecked(tgt, "sweep invalid target before .old restore")) { GLOG(QString("SWEEP cannot remove invalid target before .old restore -> %1").arg(tgt)); continue; } }
                    if (QFile::rename(cur, tgt)) {
                        if (devVerifiedEmpty(tgt)) { if (removeFileChecked(tgt, "sweep restored empty .old")) removed++; GLOG(QString("SWEEP dropped empty restored .old -> %1").arg(tgt)); }
                        else { removed++; GLOG(QString("SWEEP restored %1").arg(tgt)); }
                    } else GLOG(QString("SWEEP restore .old FAILED -> %1").arg(tgt));
                }
            } else if (removeFileChecked(cur, "sweep LUT aux")) removed++;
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
void PCamWindow::snapshotLutForPick()
{
    if (m_lutPickSnapValid) return;
    m_lutPickSnapValid = true;
    m_lutPickSnapOn = m_lutOn; m_lutPickSnapSel = m_lutSel; m_lutPickSnapPath = m_lutPath; m_lutPickSnapLut = m_lut;
    m_lutPickSnapPrevValid = m_lutPrevValid; m_lutPickSnapPrevSel = m_lutPrevSel; m_lutPickSnapPrevPath = m_lutPrevPath; m_lutPickSnapPrevLut = m_lutPrev;
    m_lutPickSnapNativeChosen = m_lutNativeChosen;
    GLOG(QString("LUTPICK snapshot original lut on=%1 sel=%2 path=%3 prevValid=%4").arg(m_lutOn ? 1 : 0).arg(m_lutSel).arg(m_lutPath).arg(m_lutPrevValid ? 1 : 0));
}

// U9：取消/失败离开择图流程时恢复原 LUT、原选择与原「原生对比」记忆，并重新计算默认示例预览。
void PCamWindow::restoreLutForPick()
{
    if (!m_lutPickSnapValid) return;
    m_lutOn = m_lutPickSnapOn; m_lutSel = m_lutPickSnapSel; m_lutPath = m_lutPickSnapPath; m_lut = m_lutPickSnapLut;
    if (!m_lutPath.isEmpty()) { const int ri = m_lutFiles.indexOf(m_lutPath); if (ri >= 0) m_lutSel = ri; }   // 审计修复：列表增删/重排后按 path 重定位，别用旧索引高亮错行
    m_lutPrevValid = m_lutPickSnapPrevValid; m_lutPrevSel = m_lutPickSnapPrevSel; m_lutPrevPath = m_lutPickSnapPrevPath; m_lutPrev = m_lutPickSnapPrevLut;
    m_lutNativeChosen = m_lutPickSnapNativeChosen;
    m_lutGraded = QImage(); m_lutPrevGraded = QImage();
    if (m_lutOn && m_lut.isValid() && !m_carBase.isNull()) { m_lutGraded = lutGradedCard(m_carBase, m_lut); }
    if (m_lutPrevValid && m_lutPrev.isValid() && !m_carBase.isNull()) { m_lutPrevGraded = lutGradedCard(m_carBase, m_lutPrev); }
    m_lutPickSnapValid = false; m_lutPickSnapPrevValid = false; m_lutPickSnapNativeChosen = false;
    m_lutPickSnapLut = Lut(); m_lutPickSnapPrevLut = Lut(); m_lutPickSnapPath.clear(); m_lutPickSnapPrevPath.clear(); m_lutPickSnapSel = -1; m_lutPickSnapPrevSel = -1;
    GLOG(QString("LUTPICK restore original lut on=%1 sel=%2 path=%3").arg(m_lutOn ? 1 : 0).arg(m_lutSel).arg(m_lutPath));
    saveSettings();
}

// U9：保存成功才提交当前所选 LUT 为持久选择；丢弃快照，之后离开 LUT 页不再回滚。
void PCamWindow::commitLutForPick()
{
    const bool had = m_lutPickSnapValid;
    m_lutPickSnapValid = false; m_lutPickSnapPrevValid = false; m_lutPickSnapNativeChosen = false;
    m_lutPickSnapLut = Lut(); m_lutPickSnapPrevLut = Lut(); m_lutPickSnapPath.clear(); m_lutPickSnapPrevPath.clear(); m_lutPickSnapSel = -1; m_lutPickSnapPrevSel = -1;
    GLOG(QString("LUTPICK commit selected lut on=%1 sel=%2 path=%3 (hadSnapshot=%4)").arg(m_lutOn ? 1 : 0).arg(m_lutSel).arg(m_lutPath).arg(had ? 1 : 0));
    saveSettings();
}

// U5：释放 O_EXCL 占名。只删除仍为 0 字节的自家占位，绝不删除已有内容的文件。
void PCamWindow::releaseLutPickReservation()
{
    const QString p = m_lutPickReservedDst;
    m_lutPickReservedDst.clear();
    if (p.isEmpty()) return;
    const QFileInfo fi(p);
    if (fi.exists() && devVerifiedEmpty(p)) {
        if (!removeFileChecked(p, "U5 release placeholder")) GLOG(QString("LUTPICK placeholder release FAILED %1").arg(p));
        return;
    }
    if (fi.exists()) { GLOG(QString("LUTPICK placeholder kept non-empty (not ours) %1 size=%2").arg(p).arg(fi.size())); return; }
    const QString oldp = p + ".old";
    const QFileInfo ofi(oldp);
    if (ofi.exists() && devVerifiedEmpty(oldp) && !removeFileChecked(oldp, "U5 release placeholder .old")) GLOG(QString("LUTPICK placeholder .old release FAILED %1").arg(oldp));
}

// U5：提交前复核占位仍是自家 0 字节；被外部写入/删除时重新占新名，绝不覆盖已有内容。
bool PCamWindow::ensureLutPickReservation()
{
    if (!m_lutPickSaving || m_lutPickPath.isEmpty()) return false;
    if (!m_lutPickReservedDst.isEmpty()) {
        const QFileInfo fi(m_lutPickReservedDst);
        if (!fi.exists() && reserveNewPickFile(m_lutPickReservedDst)) { m_lutPickDst = m_lutPickReservedDst; return true; }
        if (fi.exists() && devVerifiedEmpty(m_lutPickReservedDst)) { m_lutPickDst = m_lutPickReservedDst; return true; }
        GLOG(QString("LUTPICK reservation changed externally -> choose another name old=%1 exists=%2 size=%3").arg(m_lutPickReservedDst).arg(fi.exists() ? 1 : 0).arg(fi.exists() ? fi.size() : -1));
    }
    const QString old = m_lutPickReservedDst;
    m_lutPickReservedDst.clear();
    const QString nd = reserveUniqueLutPickPath(m_lutPickPath, m_sdDrive);
    if (nd.isEmpty()) { m_lutPickDst.clear(); GLOG("LUTPICK reserve new destination FAILED (no free name)"); return false; }
    m_lutPickReservedDst = nd; m_lutPickDst = nd;
    if (!old.isEmpty()) GLOG(QString("LUTPICK reservation moved %1 -> %2").arg(old).arg(nd));
    return true;
}

// U13：编码设备可协作中止（JPEG 编码插件按块 writeData），写盘按 256KB 分块并检查 job 代次。
static bool lutJobStale(int jobId)
{
    if (jobId <= 0) return false;
    return g_jobAbort.fetchAndAddOrdered(0) != 0 || !lutGateAllows(jobId);
}

// 冲图定稿按需读取，不额外缓存整张压缩图。包装 QIODevice 防止插件绕过取消检查。
// 与写盘相同，撤销只影响当前任务，读侧退出并关闭文件后 UI 仍须确认 worker 空闲。
class DevJpegSource : public QIODevice
{
public:
    DevJpegSource(const QString &path, int jobId)
        : m_file(path), m_job(jobId), m_length(0), m_failed(false), m_aborted(false) {}
    bool start()
    {
        if (cancelled() || !m_file.open(QIODevice::ReadOnly)) return false;
        m_length = m_file.size();
        return m_length > 0 && QIODevice::open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }
    qint64 size() const { return m_length; }
    bool seek(qint64 pos)
    {
        if (cancelled() || m_failed || pos < 0 || pos > m_length) return false;
        if (!m_file.seek(pos) || !QIODevice::seek(pos)) { m_failed = true; return false; }
        return true;
    }
    bool cancelled()
    {
        if (!m_aborted && lutJobStale(m_job)) {
            m_aborted = true;
            m_file.close();
        }
        return m_aborted;
    }
    bool failed() const { return m_failed; }
protected:
    qint64 readData(char *data, qint64 length)
    {
        if (cancelled() || m_failed) return -1;
        const qint64 wanted = qMin(length, m_length - m_file.pos());
        qint64 done = 0;
        while (done < wanted) {
            const qint64 n = m_file.read(data + done, qMin<qint64>(65536, wanted - done));
            if (cancelled()) return -1;
            if (n <= 0 || m_file.error() != QFile::NoError) { m_failed = true; return -1; }
            done += n;
        }
        return done;
    }
    qint64 writeData(const char *, qint64) { return -1; }
private:
    QFile m_file;
    int m_job;
    qint64 m_length;
    bool m_failed, m_aborted;
};

class AbortableJpegBuffer : public QBuffer
{
public:
    AbortableJpegBuffer(QByteArray *ba, int jobId) : QBuffer(ba), m_jobId(jobId) {}
protected:
    qint64 writeData(const char *data, qint64 len)
    {
        if (lutJobStale(m_jobId)) { try { GLOG(QString("JPEG buffer abort job=%1 abortFlag=%2 gateAllows=%3").arg(m_jobId).arg(g_jobAbort.fetchAndAddOrdered(0) != 0 ? 1 : 0).arg(lutGateAllows(m_jobId) ? 1 : 0)); } catch (...) {} return -1; }
        return QBuffer::writeData(data, len);
    }
private:
    int m_jobId;
};

static bool flushAndSyncFile(QFile &f)
{
    if (!f.flush()) return false;
#ifdef Q_OS_SYMBIAN
    // 根因修复：Symbian QFile 是 RFile 后端，handle() 返回 -1；::fsync(-1) 必失败。QFile::flush() 已调用 RFile::Flush() 落盘刷新，
    // 后续用 f.error() 与调用方文件大小校验，不再使用无效的 POSIX fsync。
#endif
    return f.error() == QFile::NoError;
}

// 审计修复：对已存在的临时文件补 flush/fsync/error（用于 worker 复制出的 .nr0）。
static bool flushAndSyncExistingFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadWrite)) return false;
    bool ok = f.flush();
#ifdef Q_OS_SYMBIAN
    // 根因同上：QFile::flush() 已是 Symbian RFile::Flush()，不调用无效 ::fsync(handle()==-1)
#endif
    if (ok && f.error() != QFile::NoError) ok = false;
    f.close();
    if (ok && f.error() != QFile::NoError) ok = false;
    return ok;
}

// 只复制本任务的临时文件；取消或已决定离开时无需把整份可选的 NR0 写完。
static bool copyDevBackup(const QString &src, const QString &tmp0, int jobId, QAtomicInt &skip)
{
    QFile in(src);
    PcamJpegFile out(tmp0);
    if (lutJobStale(jobId) || skip.fetchAndAddOrdered(0) || !in.open(QIODevice::ReadOnly)) return false;
    const qint64 expected = in.size();
    qint64 left = expected;
    if (left <= 0 || out.exists()) return false;
    QByteArray buf;
    try { buf.resize(65536); } catch (...) { return false; }
    if (buf.size() != 65536 || !out.openForBlocks(QIODevice::WriteOnly)) return false;
    while (left > 0 && !lutJobStale(jobId) && !skip.fetchAndAddOrdered(0)) {
        const qint64 n = qMin<qint64>(left, buf.size());
        if (in.read(buf.data(), n) != n || in.error() != QFile::NoError) break;
        if (lutJobStale(jobId) || skip.fetchAndAddOrdered(0)) break;
        if (out.write(buf.constData(), n) != n || out.error() != QFile::NoError) break;
        left -= n;
    }
    bool ok = !left && !lutJobStale(jobId) && !skip.fetchAndAddOrdered(0) && flushAndSyncFile(out);
    out.close();
    if (!ok || out.error() != QFile::NoError || QFileInfo(tmp0).size()!=expected || lutJobStale(jobId) || skip.fetchAndAddOrdered(0)) {
        QFile::remove(tmp0);
        return false;
    }
    return true;
}

static bool writeFileChunks(QFile &f, const QByteArray &data, int jobId)
{
    const int chunk = 256 * 1024;
    for (int off = 0; off < data.size(); off += chunk) {
        if (lutJobStale(jobId)) return false;
        const int n = qMin(chunk, data.size() - off);
        if (f.write(data.constData() + off, n) != n) return false;
    }
    return !lutJobStale(jobId);
}

// U22：OOM 降级为直接编码时仍把原片完整 EXIF（含 LUT 备注）流式插回；若只有方向也至少生成最小 EXIF。
// 不再用整张 JPEG 的 readAll；1MB 的异常缓冲都分配不到时，分段 256KB 拷贝仍可尽量保住方向/备注。
static bool saveJpegDirectFallback(QImage &img, const QString &path, int quality, const QByteArray &exifSeg, int exifO, int jobId)
{
    if (lutJobStale(jobId)) return false;
    if (!img.save(path, "JPG", quality)) { removeFileChecked(path, "JPEG fallback save failed"); return false; }
    if (lutJobStale(jobId)) { removeFileChecked(path, "JPEG fallback stale"); return false; }
    // U19/U22 审计修复：OOM fallback 无论是否注入 EXIF，都先 flush/fsync/error/size 校验再允许早退/后续 rename。
    {
        QFile sf(path);
        bool synced = sf.open(QIODevice::ReadWrite);
        if (synced) {
            synced = sf.flush();
#ifdef Q_OS_SYMBIAN
            // 根因同上：QFile::flush() 已是 RFile::Flush()，不使用无效 POSIX fsync
#endif
            if (synced && sf.error() != QFile::NoError) synced = false;
            sf.close();
            if (synced && sf.error() != QFile::NoError) synced = false;
        }
        if (!synced || QFileInfo(path).size() <= 0) {
            removeFileChecked(path, "JPEG fallback sync failed");
            GLOG("JPEG fallback ERROR: sync/size verify FAILED (orientation=" + QString::number(exifO) + ")");
            return false;
        }
    }
    if (exifSeg.isEmpty() && (exifO <= 1 || exifO > 8)) { GLOG("JPEG fallback OK (source had no EXIF; orientation=1)"); return true; }
    QByteArray seg = exifSeg;
    if (seg.isEmpty()) {
        QByteArray tiny;
        tiny.append((char)0xFF); tiny.append((char)0xD8); tiny.append((char)0xFF); tiny.append((char)0xD9);
        if (jpegSetExifOrientation(tiny, exifO) && tiny.size() > 4) seg = tiny.mid(2, tiny.size() - 4);
    }
    if (seg.isEmpty() || !seg.startsWith(QByteArray("\xFF\xE1", 2))) {
        GLOG(QString("JPEG fallback WARNING: metadata segment unavailable (orientation=%1); encoded pixels kept").arg(exifO));
        return true;
    }
    const QString tmp = path + ".exif";
    removeFileChecked(tmp, "JPEG fallback stale exif temp");
    QFile src(path);
    PcamJpegFile dst(tmp);
    if (!src.open(QIODevice::ReadOnly) || src.size() < 2 || !dst.openForBlocks(QIODevice::WriteOnly | QIODevice::Truncate)) {
        src.close(); dst.close(); removeFileChecked(tmp, "JPEG fallback exif open fail");
        GLOG(QString("JPEG fallback WARNING: EXIF stream inject open FAILED (orientation=%1); plain JPEG kept").arg(exifO));
        return true;
    }
    const char soi[2] = { (char)0xFF, (char)0xD8 };
    bool ok = (dst.write(soi, 2) == 2) && (dst.write(seg) == seg.size());
    if (ok && src.seek(2)) {
        const int chunk = 256 * 1024;
        while (!src.atEnd()) {
            if (lutJobStale(jobId)) { ok = false; break; }
            const QByteArray b = src.read(chunk);
            if (b.isEmpty()) break;
            if (dst.write(b) != b.size()) { ok = false; break; }
        }
    } else ok = false;
    const qint64 wantSize = src.size() + seg.size();
    src.close();
    if (ok) ok = flushAndSyncFile(dst);
    dst.close();
    if (ok && dst.error() != QFile::NoError) ok = false;
    if (ok) ok = (QFileInfo(tmp).size() == wantSize);
    if (!ok || !safeReplaceFile(tmp, path)) {
        removeFileChecked(tmp, "JPEG fallback exif temp cleanup");
        if (!ok) { removeFileChecked(path, "JPEG fallback unverified output"); return false; }
        if (!devOutputFileValid(path)) {   // 替换失败时尝试恢复 .old 中的 plain JPEG；仍无有效文件则必须失败
            const QString oldp = path + ".old";
            if (QFile::exists(oldp) && QFile::rename(oldp, path) && devOutputFileValid(path)) {
                GLOG(QString("JPEG fallback WARNING: EXIF replace FAILED, restored plain JPEG from .old (orientation=%1)").arg(exifO));
                return true;
            }
            removeFileChecked(oldp, "JPEG fallback failed old cleanup");
            GLOG(QString("JPEG fallback ERROR: EXIF replace FAILED and plain JPEG missing (orientation=%1)").arg(exifO));
            return false;
        }
        GLOG(QString("JPEG fallback WARNING: EXIF temp replace FAILED (orientation=%1); plain JPEG kept").arg(exifO));
        return true;
    }
    GLOG(QString("JPEG fallback EXIF stream injected bytes=%1 orientation=%2").arg(seg.size()).arg(exifO));
    return true;
}

// r101/r103：成片带原片完整 EXIF（拍摄时间/曝光/ISO/机型/方向/缩略图等）。
// U13/U19/U22：可中止的编码/分块写 + flush/fsync/size 校验后再交给提交闸门；
// OOM 降级仍保留方向与 EXIF（流式注入，显式记录任何降级）。
static bool saveJpegWithExif(QImage &img, const QString &path, int quality, const QByteArray &exifSeg, int exifO, int jobId = 0)
{
    try {
        if (lutJobStale(jobId)) { GLOG(QString("JPEG buffer pre-check stale job=%1 abortFlag=%2 gateAllows=%3").arg(jobId).arg(g_jobAbort.fetchAndAddOrdered(0) != 0 ? 1 : 0).arg(lutGateAllows(jobId) ? 1 : 0)); return false; }
        QByteArray out;
        AbortableJpegBuffer buf(&out, jobId);
        if (!buf.open(QIODevice::WriteOnly)) return false;
        const qint64 encStart = glogEnabled() ? QDateTime::currentMSecsSinceEpoch() : 0;
        const bool enc = img.save(&buf, "JPG", quality);
        buf.close();
        const qint64 encEnd = encStart ? QDateTime::currentMSecsSinceEpoch() : 0;
        if (lutJobStale(jobId)) {
            GLOG(QString("JPEG buffer aborted job=%1 enc=%2 out=%3 abortFlag=%4 gateAllows=%5").arg(jobId).arg(enc ? 1 : 0).arg(out.size()).arg(g_jobAbort.fetchAndAddOrdered(0) != 0 ? 1 : 0).arg(lutGateAllows(jobId) ? 1 : 0));
            return false;
        }
        if (!enc || out.size() < 4) {
            // 审计修复（真机日志 12-23 20:08：4.9s 后 JOB FINAL img.save ok=0 且无OOM日志）：QBuffer 编码失败不能静默丢保存，降级到直接写盘流式编码
            GLOG(QString("JPEG buffer encode FAILED job=%1 enc=%2 out=%3 -> direct streaming fallback").arg(jobId).arg(enc ? 1 : 0).arg(out.size()));
            out.clear();   // 直接编码兜底前先释放之前失败的 JPEG 大缓冲
            removeFileChecked(path, "JPEG buffer encode failed pre-clean");
            return saveJpegDirectFallback(img, path, quality, exifSeg, exifO, jobId);
        }
        bool metaOk = false;
        if (!exifSeg.isEmpty()) {
            metaOk = jpegApplyExifSegment(out, exifSeg);
            if (!metaOk) { try { GLOG("EXIF copy failed, save continues without full EXIF"); } catch (...) {} }
        }
        if ((!metaOk || exifSeg.isEmpty()) && exifO >= 1 && exifO <= 8 && exifO != 1) metaOk = jpegSetExifOrientation(out, exifO);   // 老原片无Exif但方向!=1的兜底
        if (lutJobStale(jobId)) return false;
        const qint64 writeStart = encStart ? QDateTime::currentMSecsSinceEpoch() : 0;
        PcamJpegFile f(path);
        if (!f.openForBlocks(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
        bool w = writeFileChunks(f, out, jobId);
        const bool wChunks = w;
        if (w) w = flushAndSyncFile(f);
        const QFile::FileError err = f.error();
        f.close();
        if (!w || err != QFile::NoError || f.error() != QFile::NoError || QFileInfo(path).size() != out.size()) {
            if (!wChunks && err==QFile::NoError && f.error()==QFile::NoError && lutJobStale(jobId)) {
                GLOG(QString("JPEG write cancelled stale id=%1 path=%2").arg(jobId).arg(path));
            } else GLOG(QString("JPEG write verify FAILED path=%1 err=%2 size=%3/%4 chunks=%5 flush=%6 stale=%7").arg(path).arg((int)err).arg(QFileInfo(path).size()).arg(out.size()).arg(wChunks ? 1 : 0).arg(w ? 1 : 0).arg(lutJobStale(jobId) ? 1 : 0));
            removeFileChecked(path, "JPEG write verify failed");
            return false;
        }
        if (encStart) GLOG(QString("JPEG stage id=%1 encode=%2ms meta=%3ms writeVerify=%4ms bytes=%5")
            .arg(jobId).arg(encEnd - encStart).arg(writeStart - encEnd).arg(QDateTime::currentMSecsSinceEpoch() - writeStart).arg(out.size()));
        return true;
    } catch (const std::bad_alloc &) {
        try { GLOG("JPEG+EXIF buffer save OOM -> streaming fallback with EXIF/orientation preserved"); } catch (...) {}
    } catch (...) {
        try { GLOG("JPEG+EXIF buffer save exception -> streaming fallback with EXIF/orientation preserved"); } catch (...) {}
    }
    removeFileChecked(path, "JPEG fallback pre-clean");   // 清掉可能写了一半的临时文件，再退回直接保存
    return saveJpegDirectFallback(img, path, quality, exifSeg, exifO, jobId);
}

// 画面调节（饱和度/对比度/亮度）软件应用：放在 LUT 之后，保证最低饱和度在预览与成片里都真正变黑白（不被LUT重新染色）。
static void applyImageAdjustOnly(QImage &img, int sat, int contrast, int bright)
{
    if (img.isNull() || (sat == 0 && contrast == 0 && bright == 0)) return;
    const QImage::Format f = img.format();
    if (f != QImage::Format_RGB32 && f != QImage::Format_ARGB32 && f != QImage::Format_ARGB32_Premultiplied)
        img = img.convertToFormat(QImage::Format_RGB32);
    img.detach();
    const int ks = (sat < 0) ? sat * 65536 / 50 : sat * 65536 / 100;
    const int kc = contrast * 65536 / 100;
    int blut[256];
    if (bright != 0) {
        const int t = qAbs(bright);
        for (int x = 0; x < 256; x++) {
            int out;
            if (bright > 0) { const int sc = 255 - (255 - x) * (255 - x) / 255; out = x + (sc - x) * t / 50; }
            else { const int mu = x * x / 255; out = x + (mu - x) * t / 50; }
            blut[x] = qBound(0, out, 255);
        }
    }
    for (int y = 0; y < img.height(); y++) {
        QRgb *ln = (QRgb *)img.scanLine(y);
        for (int x = 0; x < img.width(); x++) {
            const QRgb c = ln[x];
            int r = qRed(c), g = qGreen(c), b = qBlue(c);
            r = ((r - 128) * (65536 + kc) >> 16) + 128; g = ((g - 128) * (65536 + kc) >> 16) + 128; b = ((b - 128) * (65536 + kc) >> 16) + 128;
            if (bright != 0) { const int l0 = qBound(0, (r * 77 + g * 150 + b * 29) >> 8, 255); const int dl = blut[l0] - l0; r += dl; g += dl; b += dl; }
            const int l = (r * 77 + g * 150 + b * 29) >> 8;
            r = l + ((r - l) * (65536 + ks) >> 16); g = l + ((g - l) * (65536 + ks) >> 16); b = l + ((b - l) * (65536 + ks) >> 16);
            ln[x] = qRgb(qBound(0, r, 255), qBound(0, g, 255), qBound(0, b, 255));
        }
    }
}

// 只共享当前定稿已算完的像素。锁内不做解码、旋转、磁盘操作或大图析构。
#include "developworker_p.h"

// U2/U6/U25：成片已落盘且与当前选择一致后，按保留选项执行删除并离页；任何删除失败都留在冲洗页提示，绝不假成功。
bool PCamWindow::finishDevConfirmed()
{
    if (m_surf != SDev || m_devPath.isEmpty()) return false;
    if (m_discardRequested) {   // 第二轮：全删还没清完，任何确认/自动完成都必须回到清理流程
        GLOG("DEV finish blocked: discard-all cleanup incomplete");
        devDiscardAll();
        return false;
    }
    if (m_devFinalizing) {   // 防御：定稿仍在写，先撤销，避免删除与新写入竞争
        m_lutWorker->abortJob();
        m_devJobId++;
        m_devFinalizing = false;
        m_anim->stop();
    }
    m_devFinalT->stop();
    if (m_devFinalWatchT) m_devFinalWatchT->stop();
    const int ch = m_devChoice;
    const bool outOk = m_devOut==m_devOutPath && m_devOut!=m_devPath && devOwns(m_devOut);
    if (ch != 2 && !outOk) {
        GLOG(QString("DEV confirm REFUSED: output missing/invalid choice=%1 out=%2").arg(ch).arg(m_devOut));
        setMsg(U("成片尚未就绪，请重试"));
        if (m_surf == SDev) dirtyAll();
        return false;
    }
    if (ch == 2 && (!devOwns(m_devPath) || m_lastBytes <= 0 ||
                    QFileInfo(m_devPath).size() != m_lastBytes ||
                    m_devPath.compare(m_devOutPath, Qt::CaseInsensitive) == 0)) {
        GLOG("DEV keep original: source unavailable, keep output");
        setMsg(U("原片不可用，未删除成片"));
        dirtyAll();
        return false;
    }
    if (ch == 2) {
        // 仅存原片：删除本次实际成片 + .nr0 + 临时文件；失败保留状态可重试。
        if (!devCleanupFiles(m_devPath, true)) {
            GLOG(QString("DEV confirm choice=2 cleanup FAILED -> stay dev path=%1").arg(m_devPath));
            setMsg(U("清理成片失败，请重试"));
            if (m_surf == SDev) dirtyAll();
            return false;
        }
    } else if (ch == 1) {
        // 仅存成片：原片必须确实删掉；失败不离开、不清理已写好的成片。
        if (!confirmedMissing(m_devPath) && (!devOwns(m_devPath) || !removeFileChecked(m_devPath, "DEV confirm delete original"))) {
            setMsg(U("原片删除失败，请重试"));
            if (m_surf == SDev) dirtyAll();
            return false;
        }
    }
    m_cancelT->stop(); m_devCancel = false; m_cancelSec = 0;
    m_devConfirmWait = false; m_devFinalizing = false; m_devFinalT->stop();
    m_lutWorker->setSkipNr0(false);
    m_anim->stop();
    GLOG(QString("DEV confirm -> leave choice=%1 out=%2 outNr=%3").arg(ch).arg(m_devOut).arg(m_devOutNr));
    openSurface(SMain);
    return true;
}

// U7/U26：按指定 NR 档位提交全尺寸定稿（0档确认时即使 .nr0 缺失也可直接生成 0 档成片）。
void PCamWindow::submitDevFinalNr(int nr)
{
    if (!m_fg) { m_devFinalBgPending = true; if (m_devFinalT->isActive()) m_devFinalT->stop(); GLOG("BG final deferred (submit ignored in background)"); return; }
    if (m_surf != SDev || m_devBusy || m_devConfirmWait || m_devFinalizing) return;
    if (m_pressId == 31 || m_pressId == 32) { m_devFinalT->start(150); return; }
    if (!m_lut.isValid() || m_devPath.isEmpty()) return;
    if (!m_devFileReady) { GLOG("submitDevFinal: file not ready yet -> deferred"); return; }
    if (!devOwns(m_devPath)) { setMsg(U("原片不可用，未删除成片")); dirtyAll(); return; }
    if (m_devOutPath.isEmpty()) {   // 审计修复：uniqueLutPickPath 返回空时必须显式失败，不能经 devOutputPath() 回退覆盖旧 _LUT.jpg
        m_devOutPath = uniqueLutPickPath(m_devPath, m_sdDrive);
        if (m_devOutPath.isEmpty()) { setMsg(U("保存失败：没有可用文件名")); dirtyAll(); return; }
        devBegin(m_devPath,m_devOutPath);
    }
    const QString gpath = devOutputPath();
    if (gpath.isEmpty()) { setMsg(U("保存失败：没有可用文件名")); dirtyAll(); return; }
    m_devFinalT->stop();
    m_devJobId++;
    m_devFinalizing = true;
    m_devFinalNr = nr;
    m_devOut.clear();
    m_devOutNr = -1;
    m_devFinalWantsNr0 = (nr == 0 || m_nr0Path.isEmpty() || !QFile::exists(m_nr0Path));
    const bool queued = m_lutWorker->submit(m_lut, m_devPath, gpath, false, m_jpegQ, nr, true, m_devJobId, QByteArray(), m_devFinalWantsNr0, false, false, m_bright, m_contrast, m_sat, m_grainEnabled);
    if (!queued) {
        GLOG(QString("LUT FINAL submit REJECTED %1 nr=%2 id=%3").arg(m_devPath).arg(nr).arg(m_devJobId));
        m_devFinalizing = false; m_devFinalWantsNr0 = false;
        setMsg(U("保存未启动，请重试")); dirtyAll();
        return;
    }
    m_devFinalSubmitClock.start();
    if (m_devFinalWatchT) m_devFinalWatchT->start();
    GLOG(QString("LUT FINAL job submitted %1 nr=%2 id=%3 dst=%4").arg(m_devPath).arg(nr).arg(m_devJobId).arg(gpath));
    if (m_devConfirmAfterBg && nr == m_nr) {
        m_lutWorker->setSkipNr0(true);
        m_devConfirmAfterBg = false; m_devConfirmWait = true; if (!m_anim->isActive()) m_anim->start(); dirtyAll();
        GLOG("BG deferred confirm -> restore wait for latest final (after FG1 reschedule)");
    }
}

// U4/U5：保存失败/超时的统一收尾。清锁、停表、释放占位与本次临时文件。
// LUT库内择图失败：保留自选图与当前LUT/snapshot，可原地重试，最终取消仍由 openSurface 恢复原LUT；
// 素材库来源失败：结束择色套图、恢复原LUT并返回素材库同一张单图。
void PCamWindow::failLutPickSaveState(const QString &note, const QString &why)
{
    GLOG(QString("LUTPICK save FAIL/ABORT: %1 (gallery=%2)").arg(why).arg(m_lutFromGallery ? 1 : 0));
    if (m_lutPickSaveWatchT) m_lutPickSaveWatchT->stop();
    if (m_lutPickPrepDebounceT) m_lutPickPrepDebounceT->stop();
    const bool back = m_lutFromGallery;
    const QString backPath = m_lutPickPath;
    const QString prep = !m_lutPickPrepTmp.isEmpty() ? m_lutPickPrepTmp : (!m_lutPickPath.isEmpty() ? (m_lutPickPath + ".pickprep") : QString());
    const int pid = m_lutPickPrepId;
    if (!prep.isEmpty()) removeLutPickPrepExactFiles(prep, pid, true);
    m_lutPickPrepReady = false; m_lutPickPrepId = 0; m_lutPickPrepTmp.clear(); m_lutPickPrepLut.clear(); m_lutPickPrepPath.clear();
    releaseLutPickReservation();
    m_lutPickSaving = false; m_lutPickSaveId = 0;
    if (m_lutWorker && m_lutWorker->isRunning()) m_lutWorker->setPriority(QThread::LowPriority);
    if (m_lutWorker) m_lutWorker->clearPickBaseCache();   // U12：失败/超时也释放择图源图缓存
    m_lutPickDst.clear();
    if (!back) {   // 留在LUT库：保留自选底图/当前LUT/原LUT快照，允许直接重试；不改持久设置
        m_lutPickNote = note; if (m_lutPickNoteT) { m_lutPickNoteT->stop(); m_lutPickNoteT->start(5000); }
        GLOG("LUTPICK save failed in LUT pick mode -> keep picked image/current LUT for retry (original snapshot kept)");
        // 审计修复：失败后回到可重试状态；重新调度预执行/高清底图，避免预览永远停在 640 底图、必须先手动改 LUT 才恢复。
        if (m_fg && m_surf == SLut && m_lutWorker && m_lutWorker->isRunning() && !m_lutPickPath.isEmpty()) {
            if (!m_lutPickHiDec && m_lutPickHiPendingPath.isEmpty()) startLutPickHiRes(m_lutPickPath, -1);
            scheduleLutPickPrep();
        }
        dirtyAll();
        return;
    }
    m_lutPickBase = QImage(); m_lutPickPath.clear(); m_lutPickNote.clear();
    if (m_lutPickNoteT) m_lutPickNoteT->stop();
    m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear();
    m_lutPickGallery = false; m_lutFromGallery = false;
    restoreLutForPick();
    if (!backPath.isEmpty()) { m_galReopenPath = backPath; m_galScanPending = true; openSurface(SGallery); }
    else openSurface(SMain);
    setMsg(note);
    dirtyAll();
}

GosClock *PCamWindow::startClock = 0;
QString g_famReg, g_famBold;            // 小米兰亭Pro正常（中文；bold由Qt合成，g_famBold仅兼容旧变量）
QString g_famVision, g_famVisionBold;   // Vision（纯英文/数字）；Bold 必须单独 family，Symbian 加同 family 第二 face 会被据回
static Tone *g_tone = 0;
static Tone *g_focusTone = 0;   // v13：对焦提示音（官方内嵌WAV）

// v35：原 12/28/60 在官方 autoFocus.wav 上明显偏小；三个挡位整体抬高，高档到播放器 MaxVolume。
// 2026-12-25：用户反馈低档仍太低 → 低 40→50（中70/高100不变）。
static int afSoundPercent(int level)
{
    return level == 1 ? 50 : (level == 2 ? 70 : (level == 3 ? 100 : 0));
}

// 2026-12-25：QSettings 同步写 ini 在 808 实测可阻塞约 600ms（LUT 返回主界面日志 SURF 前空白 618ms）。
// 设置保存改为后台线程落盘：UI 线程只拷贝一份完整键值快照；后台串行写入并合并为最新快照。
#include "settingswriter_p.h"

// ---------------------------------------------------------------- P cam 调色板（黑金：深灰底 + 金色强调，黑白灰金和谐）
static const QColor kInk(0x0A, 0x0A, 0x0A);
static const QColor kViolet(0x1C, 0x1C, 0x1C);
static const QColor kViolet2(0x28, 0x28, 0x28);
static const QColor kCream(0xF3, 0xE9, 0xD2);
static const QColor kYellow(0xD4, 0xAF, 0x37);
static const QColor kRed(0xFF, 0x3B, 0x30);
static const QColor kLime(0xB6, 0xFF, 0x3B);
static const QColor kDim(0x7E, 0x7A, 0x6E);

// Qt/Symbian synthesizes Bold by overstriking the only available CJK face.
static bool g_uiTall = false;
static QFont fnt(int px, bool bold = false)
{
    bold=false;   // XiaoMiLanTingPro is Regular only. Avoid synthetic strokes in either orientation.
    static QHash<int, QFont> fc;                 // r43：按 (px,bold) 缓存 QFont —— 每次重绘几十次 fnt() 不再重复构造
    const int k = px * 4 + (g_uiTall ? 2 : 0) + (bold ? 1 : 0);
    QHash<int, QFont>::const_iterator it = fc.find(k);
    if (it != fc.end()) return it.value();
    QFont f(g_famReg);
    f.setPixelSize(px);
    if (g_uiTall) f.setStyleStrategy(QFont::PreferAntialias);
    f.setBold(false);
    fc.insert(k, f);
    return f;
}

// 纯英文/数字字符串用 Vision（Regular/Bold），含中文的用小米兰亭Pro常规字重。
static QFont fntLatin(int px, bool bold = false)
{
    if (px<=24 || g_famVisionBold.isEmpty()) bold=false;
    static QHash<int, QFont> fc;
    const int k = px * 4 + (g_uiTall ? 2 : 0) + (bold ? 1 : 0);
    QHash<int, QFont>::const_iterator it = fc.find(k);
    if (it != fc.end()) return it.value();
    // Symbian 应用字体：同一 family 加第二个人 face 时 fontsOnServerAfter.count() 不增，
    // qt_symbian registerFont 会判失败并返回 -1（日志 Vision-Bold load FAILED）。所以把 Bold 的
    // family 改名为独立的 "Vision Bold"，这里显式选它；若它没加载成功就用正常字重。
    const bool useBoldFace = bold && !g_famVisionBold.isEmpty();
    QFont f(useBoldFace ? g_famVisionBold : (g_famVision.isEmpty() ? g_famReg : g_famVision));
    f.setPixelSize(px);
    if (g_uiTall) f.setStyleStrategy(QFont::PreferAntialias);
    f.setBold(false);
    fc.insert(k, f);
    return f;
}
static bool onlyLatinText(const QString &s)
{
    if (s.isEmpty()) return false;
    for (int i = 0; i < s.size(); ++i) {
        const ushort u = s.at(i).unicode();
        if (u > 0x024F || (u >= 0x80 && u < 0xA0)) return false;
    }
    return true;
}
static QFont fntForText(int px, bool bold, const QString &s)
{
    if (!s.isEmpty() && onlyLatinText(s) && !g_famVision.isEmpty()) return fntLatin(px, bold);
    return fnt(px, bold);
}

// v56：UI → 相机线程统一入口。同一线程时直接调用（保持原时序），跨线程时排队执行。
// Symbian raster text can acquire heavy stems if the font engine sees a 90 degree matrix.
static bool transformedText(const QPainter &p)
{
    const QTransform &m=p.worldTransform();
    return (m.m11()<0 && m.m22()<0) || (g_uiTall && m.isRotating());
}
// Do not let an empty font-server bitmap outlive a failed paint.
static bool hasLabelPixels(const QImage &bitmap)
{
    for (int y=0;y<bitmap.height();++y) {
        const QRgb *row=reinterpret_cast<const QRgb *>(bitmap.constScanLine(y));
        for (int x=0;x<bitmap.width();++x)
            if (qAlpha(row[x])) return true;
    }
    return false;
}
static void uiInk(QPainter &p,const QPoint &base,const QString &s)
{
    if (s.isEmpty()) return;
    if (!transformedText(p)) { p.drawText(base,s); return; }
    struct Run { QFont font; QString text; QColor color; QImage image; QPoint xy; };
    static Run runs[16];
    static unsigned cursor=0;
    const QColor c=p.pen().color();
    const QFont font=p.font();
    for (int i=0;i<16;++i) {
        const Run &r=runs[i];
        if (r.text==s && r.color==c && r.font==font && !r.image.isNull()) {
            p.drawImage(base+r.xy,r.image); return;
        }
    }
    const QFontMetrics fm(font,p.device());
    QRect ink=fm.tightBoundingRect(s);
    if (ink.isEmpty()) ink=fm.boundingRect(s);
    ink.adjust(-2,-2,2,2);
    const bool cacheable=s.size()<=96 && qint64(ink.width())*ink.height()<=8192;
    if (!cacheable && p.device()) {
        const QRect device(0,0,p.device()->width(),p.device()->height());
        ink &= p.worldTransform().inverted().mapRect(device).translated(-base);
    }
    if (ink.isEmpty()) return;
    QImage glyph(ink.size(),QImage::Format_ARGB32_Premultiplied);
    if (glyph.isNull()) { p.drawText(base,s); return; }
    glyph.fill(0);
    QPainter gp(&glyph);
    if (!gp.isActive()) { p.drawText(base,s); return; }
    gp.setFont(font); gp.setPen(c); gp.setRenderHint(QPainter::TextAntialiasing,true);
    gp.drawText(-ink.topLeft(),s); gp.end();
    if (!cacheable) { p.drawImage(base+ink.topLeft(),glyph); return; }
    if (!hasLabelPixels(glyph)) {
        if (s.trimmed().isEmpty()) return;
        // Keep the original baseline and orientation. Never cache a fallback
        // under the requested face, even when the system font succeeds.
        QFont system(font);
        system.setFamily(font.defaultFamily());
        const QFontMetrics metrics(system);
        const QRect box=metrics.boundingRect(s).adjusted(-2,-2,2,2);
        if (box.isEmpty() || box.width()>1024 || box.height()>128) return;
        QImage retry(box.size(),QImage::Format_ARGB32_Premultiplied);
        if (retry.isNull()) return;
        retry.fill(0);
        QPainter out(&retry);
        if (!out.isActive()) return;
        out.setFont(system); out.setPen(c); out.drawText(-box.topLeft(),s); out.end();
        static int reports=0;
        if (reports<4) {
            ++reports;
            GLOG(QString("FONT empty run px=%1 len=%2 fallback=%3")
                 .arg(font.pixelSize()).arg(s.size()).arg(int(hasLabelPixels(retry))));
        }
        p.drawImage(base+box.topLeft(),retry);
        return;
    }
    Run &r=runs[cursor++ & 15];
    r.xy=ink.topLeft(); r.font=font; r.color=c; r.text=s; r.image=glyph;
    p.drawImage(base+r.xy,glyph);
}
static void camSend(CamEngine *cam, int op, int a = 0, int b = 0, int c = 0, int d = 0, const QString &s = QString(), bool *posted = 0)
{
    if (posted) *posted = cam != 0;
    if (!cam) return;
    if (QThread::currentThread() == cam->thread()) { cam->camCmd(op, a, b, c, d, s); return; }
    // Across threads no command has started until the post succeeds. Preserve
    // the normal rejection path if Qt cannot allocate its queued arguments.
    bool accepted = false;
    try {
        accepted = QMetaObject::invokeMethod(cam, "camCmd", Qt::QueuedConnection,
                                   Q_ARG(int, op), Q_ARG(int, a), Q_ARG(int, b), Q_ARG(int, c), Q_ARG(int, d), Q_ARG(QString, s));
    } catch (...) {}
    if (posted) *posted = accepted;
    if (!accepted) {
        try { GLOG(QString("CAMCMD invoke failed op=%1").arg(op)); } catch (...) {}
    }
}

static void txt(QPainter &p, const QRect &r, int flags, const QString &s, int px, bool bold, const QColor &c)
{
    p.setFont(fntForText(px, bold, s)); p.setPen(c);
    if (!transformedText(p)) { p.drawText(r, flags, s); return; }
    if (s.isEmpty() || r.isEmpty()) return;
    if ((flags & Qt::TextWordWrap) || s.contains(QLatin1Char('\n'))) {
        QImage label(r.size(),QImage::Format_ARGB32_Premultiplied);
        if (!label.isNull()) {
            label.fill(0);
            QPainter out(&label);
            if (out.isActive()) {
                out.setFont(p.font()); out.setPen(c);
                out.setRenderHint(QPainter::TextAntialiasing,true);
                out.drawText(label.rect(),flags,s);
                out.end();
                p.drawImage(r.topLeft(),label);
                return;
            }
        }
        p.drawText(r,flags,s);
        return;
    }
    {
        const QFontMetrics fm(p.font());
        int x=r.left(), y=r.top();
        if (flags & Qt::AlignHCenter) x+=(r.width()-fm.width(s))/2;
        else if (flags & Qt::AlignRight) x+=r.width()-fm.width(s);
        if (flags & Qt::AlignVCenter) y+=(r.height()-fm.height())/2;
        else if (flags & Qt::AlignBottom) y+=r.height()-fm.height();
        p.save(); p.setClipRect(r,Qt::IntersectClip);
        uiInk(p,QPoint(x,y+fm.ascent()),s); p.restore();
    }
}
// beta：按实际字形墨迹包围盒做水平+垂直居中（不是行框AlignCenter，也不用固定偏移）；用于右上角按钮文字。
static void txtInkCenteredFont(QPainter &p, const QRect &r, const QString &s, const QFont &f, const QColor &c)
{
    QFontMetrics fm(f, p.device());   // 用实际绘制设备度量（与屏幕一致），避免默认设备DPI差异
    QRect br = fm.tightBoundingRect(s);
    if (br.isEmpty()) br = fm.boundingRect(s);
    p.save();
    p.setFont(f); p.setPen(c);
    const int bx = r.x() + (r.width() - br.width() + 1) / 2 - br.x();
    const int by = r.y() + (r.height() - br.height() + 1) / 2 - br.y();
    uiInk(p,QPoint(bx, by),s);
    p.restore();
}
static void txtInkCentered(QPainter &p, const QRect &r, const QString &s, int px, bool bold, const QColor &c)
{
    txtInkCenteredFont(p, r, s, fntForText(px, bold, s), c);
}

// Only the LUT preview uses this cached badge. Center the actual painted pixels,
// including fallback glyphs and descenders, in the same raster for both orientations.
static void drawLutCaption(QPainter &p, const QRect &pv, const QString &caption)
{
    if (caption.isEmpty()) return;
    const int h=24, maxW=qBound(32,pv.width()-12,328);
    const QColor gold(235,201,97), shade(12,12,12,190);
    const QFont face=fntForText(15,false,caption);
    static QFont lastFace;
    static QString lastCaption;
    static QImage badge;
    const int top=pv.bottom()-29;
    static int lastMaxW=0;
    if (badge.isNull() || lastCaption!=caption || lastFace!=face || lastMaxW!=maxW) {
        const QFontMetrics fm(face);
        const QString shown=fm.elidedText(caption,Qt::ElideMiddle,maxW-20);
        if (shown.isEmpty()) return;
        const QRect box=fm.boundingRect(shown).adjusted(-4,-4,4,4);
        QImage glyph(qMin(maxW+8,box.width()),qMin(48,box.height()),QImage::Format_ARGB32_Premultiplied);
        QRect ink;
        if (!glyph.isNull()) {
            glyph.fill(0);
            QPainter gp(&glyph);
            gp.setRenderHint(QPainter::TextAntialiasing,true);
            gp.setFont(face); gp.setPen(gold);
            gp.drawText(-box.topLeft(),shown);
            gp.end();
            for (int y=0;y<glyph.height();++y) {
                const QRgb *line=reinterpret_cast<const QRgb *>(glyph.constScanLine(y));
                int l=0,r=glyph.width()-1;
                while (l<=r && !qAlpha(line[l])) ++l;
                if (l>r) continue;
                while (r>l && !qAlpha(line[r])) --r;
                ink |= QRect(l,y,r-l+1,1);
            }
        }
        // Match the ink parity. An odd-height run gets a half-pixel outline offset,
        // keeping the diameter at 24 and the glyphs on integer pixels.
        const int iw=ink.isEmpty()?fm.width(shown):ink.width();
        const int w=qBound(h+(iw&1),iw+16,maxW-(iw&1));
        const int extra=ink.height()&1;
        QImage next(w,h+extra,QImage::Format_ARGB32_Premultiplied);
        if (ink.isEmpty() || next.isNull()) {
            const QRect fallback(pv.x()+(pv.width()-w)/2,top,w,h);
            p.save(); p.setRenderHint(QPainter::Antialiasing,true);
            p.setBrush(shade); p.setPen(Qt::NoPen);
            p.drawRoundedRect(QRectF(fallback),h/2,h/2); p.restore();
            txtInkCenteredFont(p,fallback,shown,face,gold);
            return;
        }
        next.fill(0);
        QPainter cp(&next);
        cp.setRenderHint(QPainter::Antialiasing,true);
        cp.setBrush(shade); cp.setPen(Qt::NoPen);
        cp.drawRoundedRect(QRectF(0,extra*0.5,w,h),h/2,h/2);
        cp.drawImage(QPoint((w-ink.width())/2,(next.height()-ink.height())/2),glyph,ink);
        cp.end();
        badge=next; lastCaption=caption; lastFace=face; lastMaxW=maxW;
    }
    p.drawImage(pv.x()+(pv.width()-badge.width())/2,top,badge);
}

// 2026-12-23：左对齐按钮文字的墨迹包围盒纵向居中（保留按钮内左内边距，不用字体行框VCenter）。
static void txtInkLeftVCenteredFont(QPainter &p, const QRect &r, const QString &s, const QFont &f, const QColor &c)
{
    QFontMetrics fm(f, p.device());
    QRect br = fm.tightBoundingRect(s);
    if (br.isEmpty()) br = fm.boundingRect(s);
    p.save();
    p.setFont(f); p.setPen(c);
    const int bx = r.x() - br.x();
    const int by = r.y() + (r.height() - br.height() + 1) / 2 - br.y();
    uiInk(p,QPoint(bx, by),s);
    p.restore();
}
static void txtInkLeftVCentered(QPainter &p, const QRect &r, const QString &s, int px, bool bold, const QColor &c)
{
    txtInkLeftVCenteredFont(p, r, s, fntForText(px, bold, s), c);
}

// rectangle with a hard shadow (no blur), 2 px border
static void box(QPainter &p, const QRect &r, const QColor &fill, const QColor &border, bool pressed = false, int sh = 4)
{
    QRect rr = pressed ? r.translated(sh - 1, sh) : r;
    if (!pressed) p.fillRect(r.translated(sh - 1, sh), kInk);
    p.fillRect(rr, fill);
    p.fillRect(QRect(rr.left(), rr.top(), rr.width(), 2), border);
    p.fillRect(QRect(rr.left(), rr.bottom() - 1, rr.width(), 2), border);
    p.fillRect(QRect(rr.left(), rr.top(), 2, rr.height()), border);
    p.fillRect(QRect(rr.right() - 1, rr.top(), 2, rr.height()), border);
}

// ---------------------------------------------------------------- 纯色块按钮（无渐变无高光：黑金统一风格，绘制轻量）
static const QColor kLav(0xA4, 0x9C, 0x8C);
static void plate(QPainter &p, const QRectF &r, bool pressed = false, qreal rad = 14, const QColor &edge = QColor())        // 深灰圆角色块（edge有效时用指定描边色）
{
    const QRectF rr = pressed ? r.translated(0, 2) : r;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);   // 2026-12-23：全局按钮取消描边（唯一例外：取景框上方两胶囊手工描边保留）
    p.setBrush(QColor(0x2A, 0x2A, 0x2A));
    p.drawRoundedRect(rr, rad, rad);
    p.restore();
}
static void plateAmber(QPainter &p, const QRectF &r, bool pressed = false, qreal rad = 14, const QColor &edge = QColor())   // 金色圆角色块（选中/开）
{
    const QRectF rr = pressed ? r.translated(0, 2) : r;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);   // 2026-12-23：全局按钮取消描边（顶栏两胶囊手工描边除外）
    p.setBrush(QColor(0xD4, 0xAF, 0x37));
    p.drawRoundedRect(rr, rad, rad);
    p.restore();
}

// Shared with the viewfinder Adjust button. Measure each painted glyph,
// then centre its ink on the same axis. Called only on a stamp cache miss.
static void drawVerticalInk(QPainter &ip, const QString &labels, int top, const QColor &ink)
{
    QImage cell(34,24,QImage::Format_ARGB32_Premultiplied);
    for (int i=0;i<labels.size();++i) {
        const QRect line(0,top+18*i,34,24);
        if (cell.isNull()) { txtInkCentered(ip,line,labels.mid(i,1),14,false,ink); continue; }
        cell.fill(0);
        QPainter glyph(&cell);
        glyph.setRenderHint(QPainter::TextAntialiasing,true);
        txtInkCentered(glyph,cell.rect(),labels.mid(i,1),14,false,ink);
        glyph.end();
        int l=34,r=-1,t=24,b=-1;
        for (int y=0;y<24;++y) {
            const QRgb *row=reinterpret_cast<const QRgb *>(cell.constScanLine(y));
            // Ignore the faint antialias fringe when measuring the body of a stroke.
            for (int x=0;x<34;++x) if (qAlpha(row[x])>=96) {
                l=qMin(l,x); r=qMax(r,x); t=qMin(t,y); b=qMax(b,y);
            }
        }
        if (r>=l) ip.drawImage((34-r+l)/2-l,line.y()+(24-b+t)/2-t,cell);
        else txtInkCentered(ip,line,labels.mid(i,1),14,false,ink);
    }
}

static void drawLutColumn(QPainter &ip, const QRect &col, const QString &label,
                          int size, int pitch, const QColor &ink)
{
    // Align the actual strokes, not the font bearings. Measure at 4x
    // so odd and even glyph widths share the same half-pixel centre.
    const int scale=4;
    QFont face=fnt(size*scale,false);
    face.setStyleStrategy(QFont::PreferAntialias);
    QImage cell(24*scale,24*scale,QImage::Format_ARGB32_Premultiplied);
    for (int i=0;i<label.size();++i) {
        const QString ch=label.mid(i,1);
        const QRect line(col.left(),col.top()+pitch*i,col.width(),pitch);
        if (cell.isNull()) { txtInkCentered(ip,line,ch,size,false,ink); continue; }
        cell.fill(0);
        QPainter gp(&cell);
        if (!gp.isActive()) { txtInkCentered(ip,line,ch,size,false,ink); continue; }
        gp.setRenderHint(QPainter::TextAntialiasing,true);
        txtInkCenteredFont(gp,cell.rect(),ch,face,ink);
        gp.end();
        int left=cell.width(),right=-1;
        for (int y=0;y<cell.height();++y) {
            const QRgb *row=reinterpret_cast<const QRgb *>(cell.constScanLine(y));
            for (int x=0;x<cell.width();++x) if (qAlpha(row[x])>=96) {
                left=qMin(left,x); right=qMax(right,x);
            }
        }
        if (right<left) { txtInkCentered(ip,line,ch,size,false,ink); continue; }
        const int x=(left+right+1-col.width()*scale)/2;
        QImage glyph=cell.copy(x,(24-pitch)*scale/2,col.width()*scale,pitch*scale)
            .scaled(line.size(),Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
        if (glyph.isNull()) { txtInkCentered(ip,line,ch,size,false,ink); continue; }
        // Keep the faintest resampling fringe out of the visible box.
        for (int y=0;y<glyph.height();++y) {
            QRgb *row=reinterpret_cast<QRgb *>(glyph.scanLine(y));
            for (int j=0;j<glyph.width();++j) if (qAlpha(row[j])<24 ||
                (size==14 && (j<3 || j>=glyph.width()-3) && qAlpha(row[j])<52)) row[j]=0;
        }
        ip.drawImage(line.topLeft(),glyph);
    }
}

static void drawLutVerticalHint(QPainter &p, const QRect &box)
{
    static QImage hints[2];
    QImage &stamp=hints[g_uiEn?1:0];
    if (stamp.isNull() || stamp.size()!=box.size()) {
        QImage tile(box.size(),QImage::Format_ARGB32_Premultiplied);
        if (tile.isNull()) return;
        tile.fill(0);
        QPainter ip(&tile);
        if (!ip.isActive()) return;
        const QString label=U("启用会致卡顿");
        ip.setRenderHint(QPainter::TextAntialiasing,true);
        if (g_uiEn) {
            ip.translate(0,box.height()); ip.rotate(-90);
            txtInkCentered(ip,QRect(0,0,box.height(),box.width()),label,12,false,kLav);
        } else {
            drawLutColumn(ip,QRect(0,(box.height()-14*label.size())/2,box.width(),14*label.size()),label,12,14,kLav);
        }
        ip.end();
        stamp=tile;
    }
    p.drawImage(box.topLeft(),stamp);
}

static void drawLutVerticalButton(QPainter &p, const QRect &box, bool preview, bool active)
{
    static QImage cache[8];
    QImage &stamp=cache[(preview?1:0)|(active?2:0)|(g_uiEn?4:0)];
    const QString label=preview ? (active ? U("取景预览：开") : U("取景预览：关")) : U("原图");
    const QColor &ink=active ? kInk : kCream;
    if (stamp.isNull() || stamp.size()!=box.size()) {
        QImage tile(box.size(),QImage::Format_ARGB32_Premultiplied);
        QPainter ip;
        if (!tile.isNull()) { tile.fill(0); ip.begin(&tile); }
        QPainter &out=ip.isActive()?ip:p;
        out.save();
        if (!ip.isActive()) out.translate(box.topLeft());
        const QRect r(QPoint(),box.size());
        if (active) plateAmber(out,r,false,12); else plate(out,r,false,12);
        out.setRenderHint(QPainter::TextAntialiasing,true);
        if (g_uiEn) {
            out.translate(0,r.height()); out.rotate(-90);
            txtInkCentered(out,QRect(0,0,r.height(),r.width()),label,preview?14:12,false,ink);
        } else if (preview) {
            const int pad=(r.height()-120)/2;
            const int left=(r.width()-18)/2;
            drawLutColumn(out,QRect(left,pad+12,18,72),label.left(4),14,18,ink);
            out.fillRect(QRect(10,pad+86,14,1),QColor(ink.red(),ink.green(),ink.blue(),115));
            drawLutColumn(out,QRect(left,pad+92,18,18),label.right(1),14,18,ink);
        } else {
            drawLutColumn(out,QRect((r.width()-18)/2,(r.height()-36)/2,18,36),label,14,18,ink);
        }
        out.restore();
        if (!ip.isActive()) return;
        ip.end();
        stamp=tile;
    }
    p.drawImage(box.topLeft(),stamp);
}

// Centre the *rasterised* strokes on one column before rotating the layout.
// Qt 4 font bearings on the phone can differ from tightBoundingRect by a pixel.
static void drawAdjustStamp(QPainter &p, const QPoint &at, bool adjOn, bool tall)
{
    static QImage g_adjBtnCache[8];
    const int slot=(adjOn?1:0)|(tall?2:0)|(g_uiEn?4:0);
    QImage &stamp=g_adjBtnCache[slot];
    if (stamp.isNull()) {
        static const QImage off(QString::fromLatin1(":/btn6_off.png"));
        static const QImage active(QString::fromLatin1(":/btn6_on.png"));
        const QImage &base=adjOn?active:off;
        QImage tile(tall?34:56,tall?56:34,QImage::Format_ARGB32_Premultiplied);
        if (tile.isNull()) return;
        tile.fill(0);
        QPainter ip(&tile);
        if (!ip.isActive()) return;
        ip.save();
        if (tall) { ip.translate(0,56); ip.rotate(-90); }
        ip.setRenderHint(QPainter::SmoothPixmapTransform,true);
        if (!base.isNull()) ip.drawImage(QRect(0,0,56,34),base);
        if (!tall || g_uiEn) txtInkCentered(ip,QRect(0,0,56,34),U("调整"),14,true,adjOn?kInk:kCream);
        ip.restore();
        if (tall && !g_uiEn) {
            drawVerticalInk(ip,U("调整"),7,adjOn?kInk:kCream);
        }
        ip.end();
        stamp=tile;
    }
    p.drawImage(at,stamp);
}


// small marks drawn instead of the ▸ ● ✕ glyphs (DeltaGrid has none of them)
enum { MkNone = 0, MkArrow, MkDot, MkCross, MkBack };

// 曝光补偿增益（2^(ev/100) 固定点 ×65536）：对任意档位值都恒为正、无表洞、不反相
static int evGain16(int ev)
{
    ev = qBound(-400, ev, 400);
    const int ip = ev / 100;                // 整数档
    const int fp = ev - ip * 100;           // 小数部分
    int g = 65536 + fp * 454;               // 2^(fp/100) ≈ 1 + fp·0.00693
    if (ip >= 0) g <<= ip; else g >>= -ip;
    return qMax(1024, g);
}

// 曝光/白平衡三通道增益（16 位定点，65536=1×）；供分步 applyPreview 与熔合 LUT 管线共用
// v1.2-beta r10 白平衡预览校准：
//   · 以「自动白平衡 = 中性」为基准，方向与真实白平衡一致：假设光源越暖 → 补偿越冷（红↓蓝↑）；
//   · 阴天的假设光源比日光更冷（6500K vs 5500K）→ 补偿更暖（红↑蓝↓）——旧值方向反了（阴天反而偏冷）；
//   · 荧光灯光色偏绿 → 需要洋红补偿（绿↓）；旧值只做了蓝↑，没压绿；
//   · 日光：轻微暖调（+3%R / −4%B）；白炽灯：强冷（−20%R / +32%B）。
static void previewGainRGB(int ev, int wb, int &gr, int &gg, int &gb)
{
    if (ev == 0 && wb == 0) return;                 // 全 1×
    const int evg = ev == 0 ? 65536 : evGain16(ev);
    gr = 65536; gg = 65536; gb = 65536;
    switch (wb) {
    case 1: gr = 67502; gb = 62915; break;              // 日光：轻微暖（R+3% B−4%）
    case 2: gr = 70779; gb = 58982; break;              // 阴天：更暖（R+8% B−10%）
    case 4: gr = 52429; gb = 86508; break;              // 白炽灯：强冷（R−20% B+32%）
    case 8: gg = 58982; gb = 69468; break;              // 荧光灯：洋红补偿（G−10% B+6%）
    }
    gr = qMax(1024, (int)(((qint64)gr * evg) >> 16));
    gg = qMax(1024, (int)(((qint64)gg * evg) >> 16));
    gb = qMax(1024, (int)(((qint64)gb * evg) >> 16));
}

// 曝光/白平衡软件增益预览：808 取景器不实时反映这些设置，软件近似预览；成片仍由硬件真实应用
static void applyPreview(QImage &img, int ev, int wb)
{
    if (ev == 0 && wb == 0) return;
    if (img.isNull()) return;
    int gr = 65536, gg = 65536, gb = 65536;
    previewGainRGB(ev, wb, gr, gg, gb);
    const QImage::Format f = img.format();
    if (f != QImage::Format_RGB32 && f != QImage::Format_ARGB32 && f != QImage::Format_ARGB32_Premultiplied)
        img = img.convertToFormat(QImage::Format_RGB32);
    img.detach();                       // 绝不在共享缓冲上原地写（scanLine 不触发深拷贝，写穿会污染共享同一数据的 QImage）
    for (int y = 0; y < img.height(); y++) {
        QRgb *ln = (QRgb *)img.scanLine(y);
        for (int x = 0; x < img.width(); x++) {
            const QRgb c = ln[x];
            ln[x] = qRgb(qMin(255, (qRed(c) * gr) >> 16),
                         qMin(255, (qGreen(c) * gg) >> 16),
                         qMin(255, (qBlue(c) * gb) >> 16));
        }
    }
}

// 生成 ISO 噪点预览纹理（已移除：颗粒模拟观感不真实）
// ISO 亮度增益（基准 ISO 400，×65536）：50→0.35× 100→0.5× 400→1× 800→1.4× 1600→2×
static int isoGain16(int iso)
{
    switch (iso) {
    case 50:   return 23170;
    case 100:  return 32768;
    case 200:  return 46341;
    case 400:  return 65536;
    case 800:  return 92682;
    case 1600: return 131072;
    case 3200: return 185364;
    }
    if (iso <= 0) return 65536;
    return 65536 + (iso - 400) * 30;        // 其他档位线性近似
}

// 单通道总增益：img *= g16/65536（固定点整数，格式自动规整）
static void applyGain16(QImage &img, int g16)
{
    if (img.isNull() || g16 == 65536) return;
    const QImage::Format f = img.format();
    if (f != QImage::Format_RGB32 && f != QImage::Format_ARGB32 && f != QImage::Format_ARGB32_Premultiplied)
        img = img.convertToFormat(QImage::Format_RGB32);
    img.detach();                       // 防写穿共享缓冲（同 applyPreview）
    const int g = qMax(1024, g16);
    for (int y = 0; y < img.height(); y++) {
        QRgb *ln = (QRgb *)img.scanLine(y);
        for (int x = 0; x < img.width(); x++) {
            const QRgb c = ln[x];
            ln[x] = qRgb(qMin(255, (qRed(c) * g) >> 16),
                         qMin(255, (qGreen(c) * g) >> 16),
                         qMin(255, (qBlue(c) * g) >> 16));
        }
    }
}

// 画面调节预览（r17：对比度 → 亮度 → 饱和度；档位 −50..+50，锐化已移除→亮度）
// 亮度：亮度域曲线（正值 screen 提亮中间调、负值 multiply 压暗），三通道同加一个偏移 → 色相不变
static void applyAdjPreview(QImage &img, int sat, int contrast, int bright)
{
    if (sat == 0 && contrast == 0 && bright == 0) return;
    if (img.isNull()) return;
    const QImage::Format f = img.format();
    if (f != QImage::Format_RGB32 && f != QImage::Format_ARGB32 && f != QImage::Format_ARGB32_Premultiplied)
        img = img.convertToFormat(QImage::Format_RGB32);
    img.detach();                                   // 与 applyPreview/applyGain16 对齐：防共享缓冲写穿
    const int ks = (sat < 0) ? sat * 65536 / 50 : sat * 65536 / 100;   // −50=0%(黑白) … +50=150%
    const int kc = contrast * 65536 / 100;                             // ±50 → ±50%（−50 明显变平，+50 提对比）
    int blut[256];                                                     // 亮度曲线查表（每像素 O(1)）
    if (bright != 0) {
        const int t = qAbs(bright);
        for (int x = 0; x < 256; x++) {
            int out;
            if (bright > 0) {
                const int sc = 255 - (255 - x) * (255 - x) / 255;      // screen：提亮中间调，255 仍是 255
                out = x + (sc - x) * t / 50;
            } else {
                const int mu = x * x / 255;                            // multiply：压暗，0 仍是 0
                out = x + (mu - x) * t / 50;
            }
            blut[x] = qBound(0, out, 255);
        }
    }
    for (int y = 0; y < img.height(); y++) {
        QRgb *ln = (QRgb *)img.scanLine(y);
        for (int x = 0; x < img.width(); x++) {
            const QRgb c = ln[x];
            int r = qRed(c), g = qGreen(c), b = qBlue(c);
            // 对比度（围绕 128）
            r = ((r - 128) * (65536 + kc) >> 16) + 128;
            g = ((g - 128) * (65536 + kc) >> 16) + 128;
            b = ((b - 128) * (65536 + kc) >> 16) + 128;
            // 亮度（亮度域曲线 → 三通道同加一个偏移，色相不变）
            if (bright != 0) {
                const int l0 = qBound(0, (r * 77 + g * 150 + b * 29) >> 8, 255);
                const int dl = blut[l0] - l0;
                r += dl; g += dl; b += dl;
            }
            // 饱和度（围绕亮度）
            const int l = (r * 77 + g * 150 + b * 29) >> 8;
            r = l + ((r - l) * (65536 + ks) >> 16);
            g = l + ((g - l) * (65536 + ks) >> 16);
            b = l + ((b - l) * (65536 + ks) >> 16);
            ln[x] = qRgb(qBound(0, r, 255), qBound(0, g, 255), qBound(0, b, 255));
        }
    }
}

// 画面调节面板三滑块命中（横向滑条）：21=饱和度 22=对比度 23=亮度
static int adjHit(const QPoint &p)
{
    for (int k = 0; k < 3; k++) {
        const int y = 118 + k * 82;
        if (p.x() >= 0 && p.x() <= 510 && p.y() >= y - 30 && p.y() <= y + 30) return 21 + k;   // r18：含左侧名称区（点名称→归零）
    }
    return 0;
}

// 横向滑条：像素位置 → 档位（r17：−50..+50，101 档）
static int adjPosToStep(int px)
{
    return qBound(-50, ((px - 150) * 100 + 170) / 340 - 50, 50);
}

static void mark(QPainter &p, int x, int yc, int kind, const QColor &c)
{
    if (kind == MkArrow) { for (int k = 0; k < 4; k++) p.fillRect(x + k, yc - 3 + k, 1, 7 - 2 * k, c); return; }
    if (kind == MkBack) { for (int k = 0; k < 4; k++) p.fillRect(x + 6 - k, yc - 3 + k, 1, 7 - 2 * k, c); return; }
    p.save(); p.setRenderHint(QPainter::Antialiasing, true);
    if (kind == MkDot) { p.setPen(Qt::NoPen); p.setBrush(c); p.drawEllipse(QRectF(x, yc - 3.5, 7, 7)); }
    else if (kind == MkCross) { p.setPen(QPen(c, 2, Qt::SolidLine, Qt::RoundCap)); p.drawLine(QPointF(x + 1, yc - 3), QPointF(x + 7, yc + 3)); p.drawLine(QPointF(x + 7, yc - 3), QPointF(x + 1, yc + 3)); }
    p.restore();
}
// text with a mark, vertically centred in r: the arrow goes after the text, dot and cross before it
static void txtMark(QPainter &p, const QRect &r, int hflags, const QString &s, int px, bool bold, const QColor &c, int kind)
{
    const int w = QFontMetrics(fntForText(px, bold, s)).width(s), mw = kind == MkArrow ? 4 : 8, gap = 4, tw = w + gap + mw;
    int x = r.left();
    if (hflags & Qt::AlignHCenter) x = r.left() + (r.width() - tw) / 2;
    else if (hflags & Qt::AlignRight) x = r.right() + 1 - tw;
    const int tx = kind == MkArrow ? x : x + mw + gap;
    txt(p, QRect(tx, r.top(), w + 2, r.height()), Qt::AlignLeft | Qt::AlignVCenter, s, px, bold, c);
    mark(p, kind == MkArrow ? x + w + gap : x, r.top() + r.height() / 2, kind, c);
}

// ---------------------------------------------------------------- Belle 风格线条图标（QPainter 矢量描边，可缩放到任意尺寸）
enum { ILook = 0, IFlash, ITimer, IAspect, IManual, IPhoto, IVideo, INight, IBurst, ILapse, IZoom, ILight, IGear, IBack, IMic, IGallery, ICount };

static void belleIcon(QPainter &p, int x, int y, int id, int size, const QColor &c)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal s = size / 48.0;                       // 以 48px 为基准盒
    QPen pen(c, qMax<qreal>(1.6, 3.2 * s), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    switch (id) {
    case ILook: {   // LUT：3×3 网格
        p.drawRoundedRect(QRectF(x + 5*s, y + 5*s, 38*s, 38*s), 7*s, 7*s);
        p.drawLine(QPointF(x + 17.6*s, y + 5*s), QPointF(x + 17.6*s, y + 43*s));
        p.drawLine(QPointF(x + 30.4*s, y + 5*s), QPointF(x + 30.4*s, y + 43*s));
        p.drawLine(QPointF(x + 5*s, y + 17.6*s), QPointF(x + 43*s, y + 17.6*s));
        p.drawLine(QPointF(x + 5*s, y + 30.4*s), QPointF(x + 43*s, y + 30.4*s));
        break;
    }
    case IFlash: {  // 闪电
        QPointF pl[6] = { QPointF(x + 27*s, y + 3*s), QPointF(x + 12*s, y + 27*s), QPointF(x + 23*s, y + 27*s),
                          QPointF(x + 20*s, y + 45*s), QPointF(x + 36*s, y + 20*s), QPointF(x + 25*s, y + 20*s) };
        p.drawPolyline(pl, 6);
        break;
    }
    case ITimer: {  // 时钟
        p.drawEllipse(QRectF(x + 6*s, y + 6*s, 36*s, 36*s));
        p.drawLine(QPointF(x + 24*s, y + 24*s), QPointF(x + 24*s, y + 13*s));
        p.drawLine(QPointF(x + 24*s, y + 24*s), QPointF(x + 33*s, y + 27*s));
        break;
    }
    case IAspect: { // 取景框四角 + 内框
        const QRectF r(x + 8*s, y + 8*s, 32*s, 32*s);
        const qreal L = 10*s;
        p.drawLine(QPointF(r.left(), r.top() + L), QPointF(r.left(), r.top()));
        p.drawLine(QPointF(r.left(), r.top()), QPointF(r.left() + L, r.top()));
        p.drawLine(QPointF(r.right() - L, r.top()), QPointF(r.right(), r.top()));
        p.drawLine(QPointF(r.right(), r.top()), QPointF(r.right(), r.top() + L));
        p.drawLine(QPointF(r.left(), r.bottom() - L), QPointF(r.left(), r.bottom()));
        p.drawLine(QPointF(r.left(), r.bottom()), QPointF(r.left() + L, r.bottom()));
        p.drawLine(QPointF(r.right() - L, r.bottom()), QPointF(r.right(), r.bottom()));
        p.drawLine(QPointF(r.right(), r.bottom()), QPointF(r.right(), r.bottom() - L));
        p.drawRect(QRectF(x + 13*s, y + 15*s, 22*s, 18*s));      // 4:3 内框
        break;
    }
    case IManual: { // 三条滑轨 + 滑块
        p.drawLine(QPointF(x + 8*s, y + 14*s), QPointF(x + 40*s, y + 14*s));
        p.drawLine(QPointF(x + 8*s, y + 24*s), QPointF(x + 40*s, y + 24*s));
        p.drawLine(QPointF(x + 8*s, y + 34*s), QPointF(x + 40*s, y + 34*s));
        p.setBrush(c);
        p.drawEllipse(QPointF(x + 17*s, y + 14*s), 4.5*s, 4.5*s);
        p.drawEllipse(QPointF(x + 33*s, y + 24*s), 4.5*s, 4.5*s);
        p.drawEllipse(QPointF(x + 23*s, y + 34*s), 4.5*s, 4.5*s);
        break;
    }
    case IPhoto: {  // 相机
        p.drawRoundedRect(QRectF(x + 4*s, y + 12*s, 40*s, 28*s), 6*s, 6*s);
        p.drawLine(QPointF(x + 16*s, y + 12*s), QPointF(x + 16*s, y + 7*s));
        p.drawLine(QPointF(x + 16*s, y + 7*s), QPointF(x + 26*s, y + 7*s));
        p.drawLine(QPointF(x + 26*s, y + 7*s), QPointF(x + 26*s, y + 12*s));
        p.drawEllipse(QRectF(x + 16*s, y + 18*s, 16*s, 16*s));
        break;
    }
    case IVideo: {  // 视频
        p.drawRoundedRect(QRectF(x + 6*s, y + 13*s, 26*s, 22*s), 5*s, 5*s);
        QPointF tr[3] = { QPointF(x + 32*s, y + 19*s), QPointF(x + 42*s, y + 13*s), QPointF(x + 42*s, y + 35*s) };
        p.drawPolyline(tr, 3);
        break;
    }
    case INight:    // 月牙（开口的粗圆弧）
        p.drawArc(QRectF(x + 8*s, y + 8*s, 32*s, 32*s), 40 * 16, 280 * 16);
        break;
    case IBurst: {  // 叠帧
        p.drawRoundedRect(QRectF(x + 5*s, y + 5*s, 27*s, 27*s), 4*s, 4*s);
        p.drawRoundedRect(QRectF(x + 12*s, y + 12*s, 27*s, 27*s), 4*s, 4*s);
        p.drawRoundedRect(QRectF(x + 19*s, y + 19*s, 24*s, 21*s), 4*s, 4*s);
        break;
    }
    case ILapse: {  // 沙漏
        p.drawLine(QPointF(x + 14*s, y + 6*s), QPointF(x + 34*s, y + 6*s));
        p.drawLine(QPointF(x + 14*s, y + 42*s), QPointF(x + 34*s, y + 42*s));
        p.drawLine(QPointF(x + 14*s, y + 6*s), QPointF(x + 14*s, y + 42*s));
        p.drawLine(QPointF(x + 34*s, y + 6*s), QPointF(x + 34*s, y + 42*s));
        p.drawLine(QPointF(x + 24*s, y + 6*s), QPointF(x + 24*s, y + 24*s));
        p.drawLine(QPointF(x + 24*s, y + 24*s), QPointF(x + 24*s, y + 42*s));
        break;
    }
    case IZoom: {   // 放大镜
        p.drawEllipse(QRectF(x + 7*s, y + 7*s, 26*s, 26*s));
        p.drawLine(QPointF(x + 40*s, y + 40*s), QPointF(x + 27*s, y + 27*s));
        p.drawLine(QPointF(x + 20*s, y + 15*s), QPointF(x + 20*s, y + 25*s));
        p.drawLine(QPointF(x + 15*s, y + 20*s), QPointF(x + 25*s, y + 20*s));
        break;
    }
    case ILight: {  // 灯泡
        p.drawEllipse(QRectF(x + 12*s, y + 6*s, 24*s, 24*s));
        p.drawLine(QPointF(x + 20*s, y + 40*s), QPointF(x + 28*s, y + 40*s));
        p.drawLine(QPointF(x + 22*s, y + 35*s), QPointF(x + 26*s, y + 35*s));
        break;
    }
    case IGear: {   // 齿轮（圆 + 8 辐条）
        p.drawEllipse(QRectF(x + 15*s, y + 15*s, 18*s, 18*s));
        static const int GX[8] = { 21, 15, 0, -15, -21, -15, 0, 15 };
        static const int GY[8] = { 0, 15, 21, 15, 0, -15, -21, -15 };
        for (int i = 0; i < 8; i++)
            p.drawLine(QPointF(x + 24*s + GX[i] * 10 / 21 * s, y + 24*s + GY[i] * 10 / 21 * s),
                       QPointF(x + 24*s + GX[i] * s, y + 24*s + GY[i] * s));
        break;
    }
    case IBack: {   // 左箭头
        QPointF b[3] = { QPointF(x + 31*s, y + 12*s), QPointF(x + 17*s, y + 24*s), QPointF(x + 31*s, y + 36*s) };
        p.drawPolyline(b, 3);
        break;
    }
    case IMic: {    // 麦克风
        p.drawRoundedRect(QRectF(x + 19*s, y + 6*s, 10*s, 24*s), 5*s, 5*s);
        p.drawArc(QRectF(x + 12*s, y + 18*s, 24*s, 22*s), 0, 180 * 16);
        p.drawLine(QPointF(x + 24*s, y + 40*s), QPointF(x + 24*s, y + 44*s));
        p.drawLine(QPointF(x + 16*s, y + 44*s), QPointF(x + 32*s, y + 44*s));
        break;
    }
    case IGallery: { // 图库：相框 + 山 + 太阳
        p.drawRoundedRect(QRectF(x + 6*s, y + 8*s, 36*s, 32*s), 5*s, 5*s);
        p.drawLine(QPointF(x + 11*s, y + 33*s), QPointF(x + 19*s, y + 24*s));
        p.drawLine(QPointF(x + 19*s, y + 24*s), QPointF(x + 28*s, y + 33*s));
        p.drawLine(QPointF(x + 28*s, y + 33*s), QPointF(x + 37*s, y + 33*s));
        p.drawEllipse(QPointF(x + 33*s, y + 14*s), 3*s, 3*s);
        break;
    }
    default: break;
    }
    p.restore();
}
static void gico(QPainter &p, int x, int y, int id, bool active, int size)
{
    // active = 置于暖棕金高亮板上，用深色图标；否则奶油色
    belleIcon(p, x, y, id, size, active ? QColor(0x3A, 0x2A, 0x12) : kCream);
}

// 大圆形快门（黑金风格）：金边圆描边 + 深灰填充（无中心图案）；延时 = 实心金点；dim = 未就绪。无渐变。
static void glossShutter(QPainter &p, const QRectF &box, int mode, bool dim)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    const QPointF c(box.center());
    const qreal R = qMin(box.width(), box.height()) / 2.0 - 1.5;
    const QColor gold = dim ? QColor(0x6A, 0x67, 0x5C) : QColor(0xD4, 0xAF, 0x37);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x2A, 0x2A, 0x2A));
    p.drawEllipse(c, R, R);
    p.setPen(QPen(gold, 3, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(c, R - 2, R - 2);
    if (mode == 1) {                        // 延时：实心金点
        p.setPen(Qt::NoPen);
        p.setBrush(gold);
        p.drawEllipse(c, R * 0.3, R * 0.3);
    }
    p.restore();
}

// 正圆按钮（模式/素材库）：深灰填充 + 金边
static void roundBtn(QPainter &p, const QRectF &r, bool pressed)
{
    const QRectF rr = pressed ? r.translated(0, 2) : r;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(QColor(212, 175, 55, 150), 2.5));
    p.setBrush(QColor(0x2A, 0x2A, 0x2A));
    p.drawEllipse(rr);
    p.restore();
}

// 右栏图标按钮：只画金色图标（v1.2-beta r10：去掉灰色圆角底块 → 背景透明，只保留热区）
static void drawIconButton(QPainter &p, const QRectF &r, bool pressed, const QImage &img, qreal iconPx = 48)
{
    const QRectF rr = pressed ? r.translated(0, 2) : r;
    if (img.isNull()) return;
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const qreal s = iconPx;
    const QRectF ir(rr.left() + (rr.width() - s) / 2, rr.top() + (rr.height() - s) / 2, s, s);
    p.drawImage(ir, img);
    p.restore();
}

// 无描边圆角色块（设置页第二列选项：去掉白边，层级更清晰）
static void plateFlat(QPainter &p, const QRectF &r, bool on)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);   // 设置页第二列选项：不要描边（用户定稿）
    p.setBrush(on ? QColor(0xD4, 0xAF, 0x37) : QColor(0x2A, 0x2A, 0x2A));
    p.drawRoundedRect(r, 16, 16);
    p.restore();
}

static const char *kModeName[PCamWindow::MCount] = { "拍照", "夜景" };
static const int kModeIcon[PCamWindow::MCount] = { IPhoto, INight };

// ================================================================ construction / settings
// 全屏大图/缩略图后台解码线程（QThread：本 SDK 无 QtConcurrent；解码在子线程完成，UI 永不阻塞）

#ifdef Q_OS_SYMBIAN
#include <imageconversion.h>
#include <IclExtJpegApi.h>
#include <icl/imageconversionextension.h>
#include <fbs.h>
#ifdef Q_OS_SYMBIAN
#include <aknphysics.h>
#include <aknphysicsobserveriface.h>
#include <coecntrl.h>
#endif
#include <e32base.h>
static QImage symbianNativeJpegDecode(const QString &path, const QSize &target, bool fast, int *errOut = 0, int *stageOut = 0, const QByteArray *jpeg = 0, int pixelLimit = 0, const QAtomicInt *stop = 0)
{
    QImage out; int stage = 0;
    if (target.width() <= 0 || target.height() <= 0) return out;
    QString npath = path; npath.replace('/', '\\');   // 2026-12-25：Symbian RFs/CImageDecoder要反斜杠路径；Qt QString路径是'/'，原生找不到文件会返回KErrNotFound(-1)
    RFs fs; if (fs.Connect() != KErrNone) return out;
    const TInt fbsConn = RFbsSession::Connect(fs);   // 2026-12-25：QThread没有主线程FBS会话，必须先连接RFbsSession，否则CFbsBitmap::Create报-34(KErrNoMemory)
    if (fbsConn != KErrNone) { fs.Close(); return out; }
    CImageDecoder *dec = 0; CFbsBitmap *bmp = 0; TInt err = KErrNone;
    TPtrC8 input;
    if (jpeg) input.Set(reinterpret_cast<const TUint8 *>(jpeg->constData()), jpeg->size());
    TRAP(err, {
        // 反汇编Gallery：FileNewL实参r3=2=EOptionAlwaysThread；不能加IgnoreExif/PreferFast（CExt可能不认→Leave）
        CImageDecoder::TOptions opt = CImageDecoder::EOptionAlwaysThread;
        CExtJpegDecoder *ext = 0;
        stage = 1;
        // 反汇编原生Gallery：先EHwImplementation，失败再ESwImplementation；用ReductionFactor/ReducedSize缩小解码，不用Scaler
        if (jpeg) {
            TRAPD(d1, ext = CExtJpegDecoder::DataNewL(CExtJpegDecoder::EHwImplementation, fs, input, opt));
            if (!ext) { TRAPD(d2, ext = CExtJpegDecoder::DataNewL(CExtJpegDecoder::ESwImplementation, fs, input, opt)); }
            if (ext) dec = ext;
            else { TRAPD(d3, dec = CImageDecoder::DataNewL(fs, input, opt)); }
        } else {
            TRAPD(e1, ext = CExtJpegDecoder::FileNewL(CExtJpegDecoder::EHwImplementation, fs, TPtrC((const TText*)npath.utf16()), opt));
            stage = 2;
            if (!ext) { TRAPD(e2, ext = CExtJpegDecoder::FileNewL(CExtJpegDecoder::ESwImplementation, fs, TPtrC((const TText*)npath.utf16()), opt)); }
            if (ext) dec = ext;
            else {
                stage = 21;   // 反汇编89dc：CExt失败→通用CImageDecoder兜底
                TRAPD(e3, dec = CImageDecoder::FileNewL(fs, TPtrC((const TText*)npath.utf16()), opt));
            }
        }
        if (!dec) User::Leave(KErrNotFound);
        stage = 3;
        const TFrameInfo &fi = dec->FrameInfo(0);
        TSize orig = fi.iFrameSizeInPixels;
        if (orig.iWidth <= 0 || orig.iHeight <= 0) orig = fi.iOverallSizeInPixels;
        if (orig.iWidth <= 0 || orig.iHeight <= 0) User::Leave(KErrGeneral);
        stage = 4;
        const TInt rf = dec->ReductionFactor(orig, TSize(target.width(), target.height()));
        TSize reduced(0, 0);
        User::LeaveIfError(dec->ReducedSize(orig, rf, reduced));
        if (reduced.iWidth <= 0 || reduced.iHeight <= 0) reduced = orig;
        if (pixelLimit > 0 && (qint64)reduced.iWidth * reduced.iHeight > pixelLimit) User::Leave(KErrTooBig);
        // Symbian 经常返回低于目标近一半的边长。只在冲图预算允许时提高一个原生 DCT 档。
        if (jpeg && pixelLimit > 0 && rf > 0 && (reduced.iWidth < target.width() || reduced.iHeight < target.height())) {
            TSize larger(0,0);
            if (dec->ReducedSize(orig, rf - 1, larger) == KErrNone && larger.iWidth > 0 && larger.iHeight > 0 &&
                (qint64)larger.iWidth * larger.iHeight <= pixelLimit) reduced = larger;
        }
        bmp = new(ELeave) CFbsBitmap();
        stage = 5;
        User::LeaveIfError(bmp->Create(reduced, EColor16MU));
        TRequestStatus st;
        stage = 6;
        if (stop && int(*stop)) User::Leave(KErrCancel);
        dec->Convert(&st, *bmp);
        // Keep Cancel and the request buffers on the decoder's owning thread.
        // Wait for both completions before releasing the bitmap or either status.
        RTimer timer;
        if (!stop || timer.CreateLocal()!=KErrNone) User::WaitForRequest(st);
        else {
            for (;;) {
                TRequestStatus wake;
                timer.After(wake, 50000);
                User::WaitForRequest(st, wake);
                if (wake==KRequestPending) { timer.Cancel(); User::WaitForRequest(wake); }
                if (st!=KRequestPending) break;
                if (int(*stop)) { dec->Cancel(); User::WaitForRequest(st); break; }
            }
            timer.Close();
        }
        User::LeaveIfError(st.Int());
    });
    if (errOut) *errOut = err; if (stageOut) *stageOut = stage;
    if (err == KErrNone && bmp && !(stop && int(*stop))) {
        const TSize sz = bmp->SizeInPixels();
        // Complete allocations before locking the bitmap. Even on allocation
        // failure release the decoder, bitmap and both native sessions below.
        try { out = QImage(sz.iWidth, sz.iHeight, QImage::Format_RGB32); }
        catch (...) { out = QImage(); }
        if (!out.isNull()) {
            bmp->LockHeap(true);
            const TUint8 *base = (const TUint8*)bmp->DataAddress();
            const int stride = bmp->DataStride();
            for (int y = 0; y < sz.iHeight; y++) {
                if (!(y & 31) && stop && int(*stop)) break;
                const TUint32 *src = (const TUint32*)(base + y * stride);
                QRgb *ln = (QRgb*)out.scanLine(y);
                for (int x = 0; x < sz.iWidth; x++) ln[x] = (QRgb)(0xff000000u | (src[x] & 0x00ffffffu));
            }
            bmp->UnlockHeap(true);
            if (stop && int(*stop)) out = QImage();
        }
    }
    delete bmp; delete dec; if (fbsConn == KErrNone) RFbsSession::Disconnect(); fs.Close();
    return out;
}
#endif

// 2026-12-25：素材库单张大预览持久缓存（仿原生Gallery的ThumbnailManager）：源路径/大小/mtime key，fit×2级
static QMutex g_galPreviewWriteMutex;   // 审计修复：同源缩略图/全图并发写固定 <cp>.tmp 互踩
static QString galPreviewCacheDir() { return HP("E:/Pcam/previewcache"); }
static QString galThumbCachePathFor(const QString &src);
static QString galCacheSibling(const QString &stamp, bool rail)
{
    if (stamp.isEmpty()) return QString();
    const QString name=QFileInfo(stamp).fileName();
    if (name.mid(20,6)!="_t640_") return QString();
    return (rail ? HP("E:/Pcam/railcache") + "/" : galPreviewCacheDir() + "/v2_")
        + name.left(20) + (rail ? "_rail_" : "_p_") + name.mid(26);
}
static QString galPreviewCachePathFor(const QString &src, const QSize &target)
{
    return target.isEmpty() ? QString() : galCacheSibling(galThumbCachePathFor(src),false);
}

// 冲图只处理当前照片。先分块读入压缩数据，解码期间不占用原片、成片或 .nr0 的文件句柄。
// 对比原片走与定稿相同的 Qt JPEG 解码，避免额外的系统整图位图和等待原生 Convert。
// 素材库仍沿用独立的原生解码流程。
// Qt JPEG 先解到 1/1、1/2、1/4 或 1/8，再缩到请求尺寸。预算按实际中间图和两个目标帧检查。
static QSize devZoomQtTarget(const QSize &raw, QSize request, qint64 budget)
{
    if (raw.isEmpty() || request.isEmpty() || budget <= 0) return QSize();
    for (int div = 1; div <= 8; div *= 2) {
        const int w = raw.width() / div, h = raw.height() / div;
        if (!w || !h) return QSize();
        if (request.width() > w || request.height() > h)
            request = QSize(w, h);
        if (div < 8 && raw.width() / request.width() >= div*2 &&
                       raw.height() / request.height() >= div*2) continue;
        const qint64 decoded = (qint64)((raw.width()+div-1)/div) * ((raw.height()+div-1)/div);
        const qint64 scaled = (qint64)request.width() * request.height();
        if (decoded * 4 + scaled * 8 <= budget) return request;
    }
    return QSize();
}

// 两机堆上限同为 256 MiB。JPEG 在内存里解，另给系统、解码行缓冲和编码器留余量。
static qint64 devZoomBudget(qint64 available, qint64 allocated, qint64 bytes, bool writing)
{
    const qint64 mb = Q_INT64_C(1048576);
    const qint64 left = qMin(available, 256 * mb - allocated) - bytes - (writing ? 72 : 24) * mb;
    return qMax<qint64>(0, qMin<qint64>(90 * mb, left));
}

static bool devZoomFullSize(const QSize &size, qint64 budget)
{
    const qint64 n = (qint64)size.width() * size.height();
    // 不缩放、不旋转，一张 RGB32。仅用于与冲图同一尺寸范围的 JPEG。
    return !size.isEmpty() && n <= Q_INT64_C(12000000) && n * 4 <= budget;
}

class DevZoomDec : public QThread
{
public:
    DevZoomDec(const QString &path, int mult, bool original = false, bool writing = false)
        : m_path(path), m_mult(mult), m_original(original), m_writing(writing), m_stop(0), m_closed(0),
          m_orientation(1), m_native(false) {}
    bool writing() const { return m_writing; }
    bool nativeSize() const { return m_native; }
    QSize sourceSize() const { return m_sourceSize; }
    void requestStop() { m_stop.fetchAndStoreRelease(1); }
    bool stopped() const { return int(m_stop) != 0; }
    bool reading() const { return int(m_closed) == 0 && isRunning(); }
    QImage image() const { return m_image; }
    int orientation() const { return m_orientation; }
protected:
    void run()
    {
        try { decode(); } catch (...) { m_image = QImage(); }
        m_closed.fetchAndStoreRelease(1);
        if (stopped()) m_image = QImage();
    }
private:
    QString m_path;
    int m_mult;
    bool m_original, m_writing;
    QAtomicInt m_stop, m_closed;
    int m_orientation;
    bool m_native;
    QSize m_sourceSize;
    QImage m_image;

    void decode()
    {
        if (stopped()) return;
        QFile file(m_path);
        if (!file.open(QIODevice::ReadOnly)) return;
        const qint64 bytes = file.size();
        if (bytes < 4 || bytes > Q_INT64_C(25165824)) return;
#ifdef PCAM_TARGET_N8
        int cap = 3000000;
#else
        int cap = 6000000;
#endif
#ifdef Q_OS_SYMBIAN
        qint64 qtBudget = Q_INT64_C(16777216);
        TInt biggest = 0, ram = 0, allocated = 0;
        const TInt heap = User::Available(biggest);
        User::AllocSize(allocated);
        if (HAL::Get(HALData::EMemoryRAMFree, ram) == KErrNone && ram >= 0 && allocated > 0) {
            qtBudget = devZoomBudget((qint64)qMax(0, (int)heap) + ram, allocated, bytes, m_writing);
        } else if (m_writing || bytes > 8 * 1024 * 1024) {
            GLOG(QString("DEV zoom defer memory query writing=%1 src=%2").arg(int(m_writing)).arg(bytes));
            return;
        }
#else
        const qint64 qtBudget = devZoomBudget(Q_INT64_C(268435456), 0, bytes, m_writing);
#endif
        if (qtBudget < 12 * 300000 || (m_writing && qtBudget < Q_INT64_C(48000000))) {
            GLOG(QString("DEV zoom defer budget=%1 writing=%2 src=%3").arg(qtBudget).arg(int(m_writing)).arg(bytes));
            return;
        }
        cap = qMin(cap, (int)(qtBudget / 12));
        QByteArray data;
        data.resize((int)bytes);
        for (int pos = 0; pos < data.size();) {
            if (stopped()) return;
            const int n = (int)file.read(data.data() + pos, qMin(65536, data.size() - pos));
            if (n <= 0) return;
            pos += n;
        }
        file.close();
        m_closed.fetchAndStoreRelease(1);
        if (stopped()) return;
        QBuffer buf(&data);
        if (!buf.open(QIODevice::ReadOnly)) return;
        QImageReader rd(&buf, "JPEG");
        const QSize raw = rd.size();
        if (!raw.isValid() || raw.isEmpty() || (qint64)raw.width() * raw.height() > Q_INT64_C(12000000)) return;
        const int longSide = qMax(raw.width(), raw.height()), shortSide = qMin(raw.width(), raw.height());
        m_sourceSize = raw;
        const int orient = jpegExifOrientation(data);
        if (m_original && m_mult >= 10 && devZoomFullSize(raw, qtBudget)) {
            // 最大档不再先限到 480×360 的整数倍，EXIF 由画笔在当前视区处理。
            // 解码器必须真的交回 JPEG 头声明的原尺寸，否则释放后走降档。
            {
                QImage full;
                if (stopped()) return;
                try { full = rd.read(); } catch (...) { full = QImage(); }
                if (stopped()) return;
                if (!full.isNull() && full.size() == raw) {
                    m_orientation = orient; m_image = full; m_native = true;
                    return;
                }
            }
            if (m_writing) return;
        }
        QSize target(longSide, shortSide);
        if (longSide > 480 * m_mult || shortSide > 360 * m_mult)
            target.scale(480 * m_mult, 360 * m_mult, Qt::KeepAspectRatio);
        if ((qint64)target.width() * target.height() > cap) {
            int low = 1, high = target.width();
            while (low < high) {
                const int mid = (low + high + 1) / 2;
                if ((qint64)mid * qMax(1, mid * shortSide / longSide) <= cap) low = mid;
                else high = mid - 1;
            }
            target = QSize(low, qMax(1, low * shortSide / longSide));
        }
        if (raw.height() > raw.width()) target.transpose();
        if (stopped() || target.isEmpty()) return;
        const QSize safeSize = devZoomQtTarget(raw, target, qtBudget);
        if (safeSize.isEmpty() || stopped()) return;
        QBuffer reduced(&data);
        if (!reduced.open(QIODevice::ReadOnly)) return;
        QImageReader fallback(&reduced, "JPEG");
        if (m_mult == 2) fallback.setQuality(49);
        fallback.setScaledSize(safeSize);
        QImage frame = fallback.read();
        if (stopped() || frame.isNull() || (qint64)frame.width() * frame.height() > cap) return;
        m_native = safeSize == raw && frame.size() == raw;
        // 大图在绘制当前视区时才转方向，避免整幅旋转的第二份像素和停顿。
        if (orient != 1 && (qint64)frame.width() * frame.height() <= 3000000)
            frame = jpegOrientImage(frame, orient);
        else m_orientation = orient;
        if (!stopped()) m_image = frame;
    }
};

static QImage galThumbCacheLoad(const QString &stamp);
static void galThumbCacheStore(const QString &stamp, const QImage &im);

#include "gallerydecode_p.h"
#include "galleryindex_p.h"

// 当前首行、下一行、上一行、下两行，最多四行。超出者优先淘汰。
// 素材库的点击、可见行、缩略图预热和绘制共用同一个逻辑坐标系。
struct GalleryLayout {
    bool tall;
    int w, h, cols, cw, ch, stepX, stepY;
    explicit GalleryLayout(bool portrait) : tall(portrait), w(tall ? 360 : 640), h(tall ? 640 : 360),
        cols(tall ? 2 : 3), cw(tall ? 168 : 196), ch(tall ? 158 : 185),
        stepX(cw + (tall ? 8 : 16)), stepY(ch + 8) {}
    QRect screen() const { return QRect(0, 0, w, h); }
    QRect grid() const { return QRect(0, 46, w, h - 46); }
    QSize fit() const { return QSize(w - 40, h - 100); }
    int limit(int count) const { return qMax(0, (count + cols - 1) / cols * stepY + 44 - h); }
    // Both thumb and hitbox live in the logical grid, outside the photo area.
    // The track has no painted background and never takes a whole column of taps.
    int thumbTravel(int maximum) const {
        const int track=h-58;
        const int view=h-46;
        const qint64 total=qint64(view)+maximum;
        return maximum<=0 ? 0 : track-qMax(42,int((qint64(track)*view+total/2)/total));
    }
    QRect thumb(int maximum,int scroll) const {
        const int travel=thumbTravel(maximum);
        if (travel<=0) return QRect();
        const int offset=int((qint64(qBound(0,scroll,maximum))*travel+maximum/2)/maximum);
        return QRect(w-7,52+offset,6,h-58-travel);
    }
    bool thumbHit(const QPoint &pt,int maximum,int scroll) const {
        return maximum>0 && pt.x()>=w-14 && pt.x()<w &&
            thumb(maximum,scroll).adjusted(-7,-4,1,4).contains(pt);
    }
    int thumbPosition(int maximum,int origin,int dy) const {
        const int travel=thumbTravel(maximum);
        if (travel<=0) return 0;
        // Keep the unrounded press position. Tiny reversals on long lists
        // must not accumulate a row of drift or change the initial grip.
        const qint64 pos=qint64(origin)*travel+qint64(dy)*maximum;
        if (pos<=0) return 0;
        if (pos>=qint64(maximum)*travel) return maximum;
        return int((pos+travel/2)/travel);
    }
    int row(int scroll) const { return qMax(0, scroll / stepY); }
    int ahead() const { return tall ? 5 : 3; }   // 含首尾两行局部露出的最坏情况
    int rank(int index, int cur) const {
        const int d = index / cols - cur;
        if (tall) return d >= 0 && d < ahead() ? d : ahead() + qAbs(d);   // 当前 5 行优先于上一行
        return 2 * qAbs(d) - (d > 0 ? 1 : 0);
    }
    QRect cell(int i, int scroll) const {
        const int x = (w - cw - (cols - 1) * stepX) / 2 + (i % cols) * stepX;
        return QRect(x, 52 + (i / cols) * stepY - scroll, cw, ch);
    }
    QRect photo(const QRect &r) const {
        return tall ? QRect(r.x() + 6, r.y() + 23, 156, 104) : QRect(r.x() + 7, r.y() + 27, 182, 122);
    }
    QRect action(int off = 0) const { return QRect(w - 80, 6 - off, 72, 34); }
    bool actionAligned(const QPoint &down,const QPoint &up,int off) const {
        const QRect box=action(off);
        return box.contains(down)==box.contains(up);
    }
    QRect color(int off = 0) const { return QRect(w - 194, 6 - off, 108, 34); }
    QRect arrow(bool right) const {
        const int left = tall ? 6 : 36;
        return QRect(right ? w - left - 44 : left, h / 2 - 14, 44, 44);
    }
};

// 2026-12-23：素材库缩略图持久缓存。key = 源图绝对路径SHA1前20hex + 源size + 源mtime；同目录缓存JPG。
// 源文件被改/覆盖 -> 新key找不到旧缓存；删除时按当前版本清理三种缓存，旧版留给下次扫描清理；内存缓存按源路径key跨进出保留。
static QString galThumbSrcPrefix(const QString &src)
{
    const QByteArray h = QCryptographicHash::hash(QFileInfo(src).absoluteFilePath().toUtf8(), QCryptographicHash::Sha1).toHex();
    return QString::fromLatin1(h.left(20));
}
static QString galThumbCacheDir() { return HP("E:/Pcam/thumbcache"); }
static QString railThumbCachePathFor(const QString &src)
{
    return galCacheSibling(galThumbCachePathFor(src),true);
}
static QString galThumbCachePathFor(const QString &src)
{
    const QString stamp=lutInputStamp(src);
    if (stamp.isEmpty()) return QString();
    return galThumbCacheDir()+"/"+galThumbSrcPrefix(src)+"_t640_"+stamp+".jpg";
}
static QImage galThumbCacheLoad(const QString &stamp)
{
    QFile file(stamp);
    if (!file.open(QIODevice::ReadOnly)) return QImage();
    QImageReader reader(&file,"JPG");
    const QSize size=reader.size();
    // Don't allocate a full-size image for a damaged or replaced thumbnail.
    if (!size.isValid() || size.isEmpty() || qint64(size.width())*size.height()>640*480*2) return QImage();
    return reader.read(); // on failure the worker falls back to decoding the original
}
static void galThumbCacheStore(const QString &stamp, const QImage &im)
{
    if (stamp.isEmpty() || im.isNull()) return;
    // N8 has no startup sweep. Retain per-photo cleanup in the background worker.
    QDir d(galThumbCacheDir()); if (!d.exists()) QDir().mkpath(galThumbCacheDir());
    const QString prefix = QFileInfo(stamp).fileName().section('_',0,0) + "_";
    const QStringList oldf=d.entryList(QStringList() << (prefix+"*.jpg") << (prefix+"*.jpg.tmp"), QDir::Files);
    for (int i=0;i<oldf.size();++i) {
        const QString old=d.filePath(oldf.at(i));
        if (old!=stamp) QFile::remove(old);
    }
    const QString tmp = stamp + ".tmp";
    QFile::remove(tmp);
    if (im.save(tmp, "JPG", 82)) { QFile::remove(stamp); if (!QFile::rename(tmp, stamp)) QFile::remove(tmp); }
    else QFile::remove(tmp);
}
static void galThumbCacheRemove(const QString &stamp)
{
    // One pre-delete stat identifies all three current cache entries. No directory listing.
    const QString key=QFileInfo(stamp).fileName();
    if (key.mid(20,6)!="_t640_" || !key.endsWith(".jpg") || stamp!=galThumbCacheDir()+"/"+key) return;
    QFile::remove(stamp);
    QFile::remove(galCacheSibling(stamp,false));
    QFile::remove(galCacheSibling(stamp,true));
}

// 扫描只持有本次的文件属性。缓存条目复用目录枚举得到的 QFileInfo，超过配额才按时间排序。
static void galSweepCacheDir(const QDir &dir, const QSet<QString> &keep)
{
    const QFileInfoList entries = dir.entryInfoList(QStringList() << "*.jpg" << "*.jpg.tmp", QDir::Files, QDir::Unsorted);
    const qint64 quota = Q_INT64_C(64) * 1024 * 1024;
    qint64 total = 0;
    for (int i = 0; i < entries.size(); ++i) {
        const QFileInfo &fi = entries.at(i);
        if (!keep.contains(fi.fileName())) { QFile::remove(fi.filePath()); continue; }   // keep 仅含本次生成的 .jpg，排除 .tmp 和旧版本
        total += fi.size();
    }
    if (total <= quota) return;
    QList<QPair<qint64, QString> > olds;
    for (int i = 0; i < entries.size(); ++i) {
        const QFileInfo &fi = entries.at(i);
        if (keep.contains(fi.fileName())) olds.append(qMakePair(fi.lastModified().toMSecsSinceEpoch(), fi.filePath()));
    }
    qSort(olds.begin(), olds.end());
    for (int i = 0; i < olds.size() && total > quota; ++i) {
        const QString &file = olds.at(i).second;
        const qint64 sz = QFileInfo(file).size();
        if (QFile::remove(file)) total -= sz;
    }
}

// 每个入选源文件只取一次大小、修改时间和路径摘要。stamps 只保存已有内存缩略图对应项。
static void galThumbCacheSweep(const QStringList &liveFiles, QHash<QString, QString> &stamps)
{
    const QDir thumbs(galThumbCacheDir()), previews(galPreviewCacheDir());
    const bool sweep = thumbs.exists();
    const bool preview = sweep && previews.exists();
    QSet<QString> keep, keepPreview;
    for (int i = 0; i < liveFiles.size(); ++i) {
        const QString &src = liveFiles.at(i);
        const bool inMemory = stamps.contains(src);
        if (!sweep && !inMemory) continue;
        const QFileInfo fi(src);
        if (!fi.isFile()) continue;
        const QString prefix = QString::fromLatin1(QCryptographicHash::hash(fi.absoluteFilePath().toUtf8(), QCryptographicHash::Sha1).toHex().left(20));
        const QString suffix = QString::number(fi.size()) + "_" + QString::number(fi.lastModified().toMSecsSinceEpoch()) + ".jpg";
        const QString name = prefix + "_t640_" + suffix;
        if (inMemory) stamps[src] = galThumbCacheDir() + "/" + name;
        if (sweep) keep.insert(name);
        if (preview) keepPreview.insert("v2_" + prefix + "_p_" + suffix);
    }
    if (sweep) galSweepCacheDir(thumbs, keep);
    if (preview) galSweepCacheDir(previews, keepPreview);
}

// v42：高清预解码目标 = 源图原始显示宽高（含 EXIF 方向），不封顶、不缩放；
// 小图保持原尺寸，大图（如 4000×3000）按原始全像素解码。所有尺寸/比例统一规则。
static QSize galleryHiTargetFor(const QString &path, int mult, const QSize &viewport)
{
    QImageReader rd(path);
    const QSize sz = rd.size();
    if (!sz.isValid() || sz.width() <= 0 || sz.height() <= 0) return QSize();
    const int exifO = jpegExifOrientationFile(path); const bool swap = (exifO == 5 || exifO == 6 || exifO == 7 || exifO == 8); QSize d(swap ? sz.height() : sz.width(), swap ? sz.width() : sz.height());   // 2026-12-24：统一按EXIF显示方向目标
    // 2026-12-25：Hi只需满足“600×260 fit后最大4×”的屏幕显示像素，不再解12MP全图。
    // 例：3000×4000竖图 fit=195×260 → Hi=780×1040(0.81MP)而非12MP；横图同样按fit×4且不超过原图。
    QSize fit = d;
    fit.scale(viewport, Qt::KeepAspectRatio);
    if (mult == 1) return fit;   // 2026-12-24 P2：初始fit始终是显示方向fit框，小图也不取源尺寸
    QSize hi(qMin(d.width(), fit.width() * mult), qMin(d.height(), fit.height() * mult));
    // 审计修复：fit×10 refine 在12MP源上可达36–41MB/张（EXIF旋转再翻倍），加 6MP 像素硬上限，防图库放大 OOM。
    while ((qint64)hi.width() * hi.height() > Q_INT64_C(6000000)) { hi.setWidth(qMax(1, hi.width() * 3 / 4)); hi.setHeight(qMax(1, hi.height() * 3 / 4)); }
    // 注意：QSize::scale(d)会“缩放填满”目标框，可能把已缩小的hi又放大回原图！这里已用min保证不超过原图，不能再scale。
    return hi;
}

PCamWindow::PCamWindow(bool direct, QWidget *parent) : QWidget(parent),
    m_direct(direct), m_galZoomAnimT(0), m_galZoomAnimFrom(1.0), m_galZoomAnimTo(1.0), m_galZoomAnimDur(0), m_galZoomAnimPanTo(), m_galPinchVel(0), m_galPinchPrevZoom(1.0), m_galPinchPrevT(0), m_galFling(false), m_galFlingVX(0), m_galFlingVY(0), m_galFlingT(0), m_galTouchLastT(0), m_galHiMult(0), m_galHiPrevMult(2), m_galHiRetryMs(0), m_tnm(0), m_galPhys(0), m_galPhysObs(0), m_galTouchStartUs(0), m_inputBlockedUntil(0), m_tnmWaiting(false), m_tnmReqView(-1), m_tnmReqId(-1), m_tnmReqMs(0), m_galLastScrollMs(0), m_lutPreviewKey(-1), m_setLeftSel(-9999), m_surf(SMain), m_mode(MPhoto), m_fg(true), m_keys(false),
    m_flash(0), m_timer(0), m_aspect(0), m_iso(0), m_scene(0), m_ev(0), m_wb(0), m_focus(0), m_zoomStep(0), m_zoomUi(false), m_zoomSwPending(false), m_zoomSwApp(false), m_sound(0), m_galleryTarget(0), m_saveLoc(0), m_afSound(1), m_setScroll(0), m_langEn(false), m_afLight(true), m_screenBoost(false), m_logEnabled(true), m_boostBright(-1),
    m_af(0), m_shootAfterAf(false), m_afShotPending(false), m_halfDown(false), m_afRetry(0), m_afFallback(false), m_afFallbackOk(false), m_afRetargetPending(false), m_afterShotHalf(false), m_fileNo(0), m_shots(0),
    m_count(0), m_shutFrame(0), m_lastBytes(0),
    m_jpegQ(80), m_nr(0), m_grainEnabled(true), m_devDragNr(0), m_nrAtPress(0), m_nrBeforeZeroSwipe(0), m_devNrZeroAtPress(false), m_restore0Pending(false), m_mfOn(false), m_mfIdx(0), m_mfBestD(0), m_mfBestS(-1), m_devLastTapT(0), m_devNrZeroActive(false), m_lutLastTapT(0), m_lutLastTapPt(),
    m_lutOn(false), m_lutPreview(true), m_lutSel(-1), m_lutScroll(0), m_lutMarq(0), m_lutPickGallery(false), m_lutPickSaving(false), m_lutPickSaveId(0), m_lutPickPrepReady(false), m_lutPickPrepId(0), m_lutFromGallery(false), m_lutPrevValid(false), m_lutNativeChosen(false), m_lutPrevSel(-1),
    m_lutPickSnapValid(false), m_lutPickSnapOn(false), m_lutPickSnapPrevValid(false), m_lutPickSnapNativeChosen(false), m_lutPickSnapSel(-1), m_lutPickSnapPrevSel(-1), m_lutPickHiBgPaused(false),
    m_devOutNr(-1),
    m_devBusy(false), m_devFileReady(false), m_devPreviewStarted(false), m_devFinalizing(false), m_devBaseCached(false), m_devConfirmWait(false), m_devFinalBgPending(false), m_devConfirmAfterBg(false), m_devDiscardPending(false), m_devJobId(0), m_devFinalNr(0), m_nrReprocessAfter(false), m_devFinalWantsNr0(false), m_restore0AfterFinal(false), m_devJobNr(0), m_devShowLut(true), m_devStage(0), m_devChoice(0), m_devCancel(false), m_cancelSec(5), m_lutWorker(0),
    m_nd(0), m_galScroll(0), m_galView(-1), m_galFullIdx(-1), m_galleryIndex(0), m_galScanPending(false),
    m_railLatestNeedScan(true), m_railLatestRefreshPending(false),
    m_touchScr(false), m_listTapCancelled(false), m_touchTapHandled(false), m_touchScrolledList(false), m_kinSurf(0), m_kinSpeed(0), m_lastDy(0), m_tsN(0), m_kinAcc(0),
    m_comp(0), m_afLightTmp(false), m_galDec(0), m_thumbDec(0), m_railDec(0), m_railLatestWantMtime(-1), m_railLatestWantPath(), m_galFullBusy(false), m_galFullDecIdx(-1),
    m_isoSimActive(false), m_lutRowsSel(-9999), m_scaledFrame(-1),
    m_lutFolderSel(0), m_lutFoldScroll(0), m_lutFoldScroll0(0), m_lutScrFold(false),
    m_lutFoldRowsSel(-9999), m_lutFoldRowsCount(-1), m_optRowsSel(-9999),
    m_sat(0), m_contrast(0), m_bright(0), m_adjOpen(false), m_adjResetTap(false), m_pressSwallowed(false), m_clickPageReady(false), m_panelDownUntil(0),
    m_pickNeedMousePress(false), m_pickNeedTouchBegin(false), m_pickTouchHeld(false),
    m_devPending(false), m_devFade(false), m_devFadeT0(0), m_devFadeS(0), m_devFadeDur(3000), m_devRefine(false), m_devDelOutAfterSave(false),
    m_optKind(0), m_optSel(-1), m_optScroll(0), m_optTransT(0), m_optTrans(false), m_optTransClosing(false), m_optTransPrepared(false), m_optTransSwallowTouch(false), m_optTransFrames(0), m_optTransLastMs(0), m_optTransMaxGap(0),
    m_pressId(0), m_drag(false), m_scroll0(0),
    m_resizeTries(0), m_resizeGaveUp(false),
    m_railDirty(true), m_barDirty(true), m_railPaintedPress(-1), m_railPaintedThumb(0), m_firstPaintLogged(false), m_readyLogged(false), m_lastPaintLayout(-1), m_lastPaintPhoto(-1), m_repairQueued(false), m_triedBaseline(false), m_postLossRecovery(false),
    m_setSel(0), m_setNote()
{
    setAttribute(Qt::WA_TranslucentBackground, m_direct);
    setAttribute(Qt::WA_OpaquePaintEvent, !m_direct);
    setAttribute(Qt::WA_NoSystemBackground);
    setAttribute(Qt::WA_AcceptTouchEvents, true);          // 启用触摸事件：列表滚动走触摸增量（比鼠标合成更顺滑）
    setAutoFillBackground(false);
    for (int i = 0; i < 8; i++) m_keyH[i] = -1;
    m_lutPreviewKey = -1; m_lutBaseCardKey = -1; m_savePending = false; m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock();
    m_diagWriter=0; m_nrTick.invalidate(); m_adjTick.invalidate();
    m_settingsWriter = 0; m_exiting = false; m_lutLiveKey.clear();
    m_camThread = new QThread;                    // v61：独立相机线程
    m_cam = new CamEngine(0);
    m_cam->moveToThread(m_camThread);
    connect(m_camThread, SIGNAL(finished()), m_cam, SLOT(deleteLater()));   // v77：CamEngine必须在自己的线程收尾时销毁（不能在UI线程delete）
    m_camThread->start(QThread::NormalPriority);   // v71：恢复正常优先级——之前Low会让变焦/取景帧被UI压住，变焦滑动更卡
    m_afAttemptSnap = 0;
    m_focusModeSnap = 1; m_focusDistSnap = 0;
    m_framesSnap = 0; m_lutLiveKey.clear();
    m_useShownPreview = false;
    m_afDrainUntil = m_afTapMs = 0; m_afRearmPending=false;
    m_zoomInFlight = false; m_zoomSentZoom = -1; m_zoomTicket = 0; m_zoomCorrection = -1; m_zoomSendCount = 0; m_zoomSendMS = 0; m_zoomAckMaxMS = 0; m_zoomTickLogged = false; m_zoomAfKeptLogged = false;
    m_baselineLeversOn = true;
    m_hasAfSnap = 0; m_ndAvailSnap = 0; m_adjMaskSnap = 0; m_capsKnownSnap = 0;   // 与CamEngine初始 m_hasAf=false 一致
    m_camState = CamEngine::Closed;
    // v86：v52加入的能力快照成员必须在构造时全部初始化；此前只靠首个readyInfo赋值，首次Ready前读它们是未初始化值(UB)
    m_sizesSnap.clear(); m_isoRatesSnap.clear(); m_evStepsSnap.clear();
    m_flashModesSnap = 0; m_wbModesSnap = 0; m_sceneModesSnap = 0; m_focusRangesSnap = 0;
    m_maxZoomSnap = 0; m_focusModesSnap = 0; m_afLightSupSnap = -1; m_capSizeSnap = QSize(); m_lastErrorSnap.clear(); m_vfDirectSnap = false;
    m_hasAfSnap = 0; m_ndAvailSnap = 0; m_adjMaskSnap = 0; m_capsKnownSnap = 0;   // N8专用快照（808无这些成员时由宏保护？见下）
    m_openPending = false;
    m_openSizeAfterReady = false;
    m_captureCmdPending = false;
    m_closeAfterCapturePending = false;
    m_discardRawDone = false;
    m_discardRequested = false;
    m_captureRetry = 0;
    m_retryAwaitOpen = false;
    m_retryFrameChecks = 0;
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
    connect(m_cam, SIGNAL(afAttemptChanged(int)), this, SLOT(onAfAttempt(int)));   // v53
    connect(m_cam, SIGNAL(focusInfo(int,int)), this, SLOT(onFocusInfo(int,int)));   // v54
    connect(m_cam, SIGNAL(readyInfo(QString,QString,QString,int,int,int,int,int,int,int,QString,int)), this, SLOT(onReadyInfo(QString,QString,QString,int,int,int,int,int,int,int,QString,int)));   // v57
    connect(m_cam, SIGNAL(errorText(QString)), this, SLOT(onErrorText(QString)));
    connect(m_cam, SIGNAL(zoomApplied(int,int,int,int)), this, SLOT(onZoomApplied(int,int,int,int)));   // v71/v73
    connect(m_cam, SIGNAL(n8Caps(int,int,int,int)), this, SLOT(onN8Caps(int,int,int,int)));   // v59
    connect(m_cam, SIGNAL(captured(QString,int,int,int)), this, SLOT(onCaptured(QString,int,int,int)));
    connect(m_cam, SIGNAL(imageBufferReady(QString,QByteArray)), this, SLOT(onImageBuffer(QString,QByteArray)));   // r33
    connect(m_cam, SIGNAL(snapshotReady(QByteArray,int,QString)), this, SLOT(onDevSnapshot(QByteArray,int,QString)));   // 相机拍摄瞬间小图
    m_anim = new QTimer(this); m_anim->setInterval(33); connect(m_anim, SIGNAL(timeout()), this, SLOT(onAnim()));   // 33ms：负片渐显与转圈流畅（不跟随真实处理状态）
    m_countT = new QTimer(this); m_countT->setInterval(1000); connect(m_countT, SIGNAL(timeout()), this, SLOT(onCountdown()));
    m_tick = new QTimer(this); m_tick->setInterval(10000); connect(m_tick, SIGNAL(timeout()), this, SLOT(onTick()));
    m_msgT = new QTimer(this); m_msgT->setSingleShot(true); m_msgT->setInterval(4000); connect(m_msgT, SIGNAL(timeout()), this, SLOT(msgClear()));
    m_cancelT = new QTimer(this); m_cancelT->setInterval(1000); connect(m_cancelT, SIGNAL(timeout()), this, SLOT(onCancelTick()));
    m_listTapTimer=new QTimer(this); m_listTapTimer->setSingleShot(true);
    connect(m_listTapTimer,SIGNAL(timeout()),this,SLOT(commitListTap()));
    m_panelTapTimer=new QTimer(this); m_panelTapTimer->setSingleShot(true);
    connect(m_panelTapTimer,SIGNAL(timeout()),this,SLOT(commitPanelTap()));
    connect(&m_slideTimer,SIGNAL(timeout()),this,SLOT(onUiSlideTick()));
    m_kinT = new QTimer(this); m_kinT->setInterval(16); connect(m_kinT, SIGNAL(timeout()), this, SLOT(onKin()));
    m_optTransT = new QTimer(this); m_optTransT->setInterval(16); connect(m_optTransT, SIGNAL(timeout()), this, SLOT(onOptTransTick()));   // 2026-12-25：选项页 400ms OutCubic 快照转场
    m_devZoomMotionT = new QTimer(this); m_devZoomMotionT->setInterval(16); connect(m_devZoomMotionT, SIGNAL(timeout()), this, SLOT(onDevZoomMotion()));
    m_galZoomAnimT = new QTimer(this); m_galZoomAnimT->setInterval(16); connect(m_galZoomAnimT, SIGNAL(timeout()), this, SLOT(onGalZoomAnim()));   // 双击缩放每 16ms 请求刷新，倍率与平移同步
    m_galT = new QTimer(this); m_galT->setInterval(50); connect(m_galT, SIGNAL(timeout()), this, SLOT(onGalTick()));   // v36：120→50ms，点击后全图解码/上屏更快到
    m_lutMarqT = new QTimer(this); m_lutMarqT->setInterval(80); connect(m_lutMarqT, SIGNAL(timeout()), this, SLOT(onLutMarq()));   // r48：LUT 名跑马灯
    m_lutBuildT = new QTimer(this); m_lutBuildT->setInterval(50); connect(m_lutBuildT, SIGNAL(timeout()), this, SLOT(onLutBuildTick()));   // r64：LUT 行补建
    m_lutWarmT = new QTimer(this); m_lutWarmT->setInterval(200); connect(m_lutWarmT, SIGNAL(timeout()), this, SLOT(onLutWarmTick())); m_lutWarmT->start();   // r69：静态页空闲预热 LUT 行位图（主界面取景时不再构建）
    m_saveDelayT = new QTimer(this); m_saveDelayT->setSingleShot(true); m_saveDelayT->setInterval(200); connect(m_saveDelayT, SIGNAL(timeout()), this, SLOT(flushPendingSave()));   // 2026-12-25：LUT交互后延迟写设置，让选中帧先上屏
    m_lutPickNoteT = new QTimer(this); m_lutPickNoteT->setSingleShot(true); m_lutPickNoteT->setInterval(5000); connect(m_lutPickNoteT, SIGNAL(timeout()), this, SLOT(onLutPickNoteTimeout()));   // beta：提示显示5秒后自动消失
    m_lutPickPrepDebounceT = new QTimer(this); m_lutPickPrepDebounceT->setSingleShot(true); m_lutPickPrepDebounceT->setInterval(1600); connect(m_lutPickPrepDebounceT, SIGNAL(timeout()), this, SLOT(onLutPickPrepDebounce()));   // U10：真正静置1600ms
    m_lq.watch = new QTimer(this); m_lq.watch->setInterval(100);
    connect(m_lq.watch, SIGNAL(timeout()), this, SLOT(onLutQuickTick()));   // 线程结束通知的兜底及超时检查
    m_lutPickSaveWatchT = new QTimer(this); m_lutPickSaveWatchT->setInterval(1000); connect(m_lutPickSaveWatchT, SIGNAL(timeout()), this, SLOT(onLutPickSaveWatch()));   // U4
    m_devCaps.timer = new QTimer(this); m_devCaps.timer->setInterval(16);
    connect(m_devCaps.timer, SIGNAL(timeout()), this, SLOT(onDevCapsTick()));
    m_dh.timer = new QTimer(this); m_dh.timer->setSingleShot(true);
    connect(m_dh.timer, SIGNAL(timeout()), this, SLOT(onDevZoomHiTick()));
    m_devFinalWatchT = new QTimer(this); m_devFinalWatchT->setInterval(1000); connect(m_devFinalWatchT, SIGNAL(timeout()), this, SLOT(onDevFinalWatch()));   // U7
    m_devDiscardT = new QTimer(this); m_devDiscardT->setInterval(100); connect(m_devDiscardT, SIGNAL(timeout()), this, SLOT(retryDevDiscard()));   // 取消保存删除等待worker读完原片
    m_lutPickHiT = new QTimer(this); m_lutPickHiT->setInterval(60); connect(m_lutPickHiT, SIGNAL(timeout()), this, SLOT(onLutPickHiTick()));   // beta：轮询竖图LUT预览高清底图线程
    m_boostT = new QTimer(this); m_boostT->setInterval(1000); connect(m_boostT, SIGNAL(timeout()), this, SLOT(onBoostTick()));
    m_resumeT = new QTimer(this); m_resumeT->setSingleShot(true); m_resumeT->setInterval(50); connect(m_resumeT, SIGNAL(timeout()), this, SLOT(resumeVf()));   // r55：200→50ms，返回主界面更快恢复取景
    m_fgCloseT = new QTimer(this); m_fgCloseT->setSingleShot(true); m_fgCloseT->setInterval(800); connect(m_fgCloseT, SIGNAL(timeout()), this, SLOT(onFgCloseTimeout()));   // 2026-12-23：FG0宽限
    m_zoomT = new QTimer(this); m_zoomT->setSingleShot(true); m_zoomT->setInterval(25); connect(m_zoomT, SIGNAL(timeout()), this, SLOT(onZoomSend()));   // r73：40→25ms 合并下发，变焦响应更快（r74：connect 曾被行中注释吞掉 → 恢复）
    m_adjPaintT = new QTimer(this); m_adjPaintT->setSingleShot(true); m_adjPaintT->setInterval(16); connect(m_adjPaintT, SIGNAL(timeout()), this, SLOT(onAdjPaintTick()));   // r74：画面调节滑块合并刷新
    m_nrPaintT = new QTimer(this); m_nrPaintT->setSingleShot(true); m_nrPaintT->setInterval(16); connect(m_nrPaintT, SIGNAL(timeout()), this, SLOT(onNrPaintTick()));   // r75：质感调节滑块合并刷新
    m_nrPulseT = new QTimer(this); m_nrPulseT->setSingleShot(true); m_nrPulseT->setInterval(130); connect(m_nrPulseT, SIGNAL(timeout()), this, SLOT(onNrPaintTick()));   // r92：120ms 亮色脉冲到点补一帧（防亮黄旋钮残留）
    m_devFinalT = new QTimer(this); m_devFinalT->setSingleShot(true); m_devFinalT->setInterval(650); connect(m_devFinalT, SIGNAL(timeout()), this, SLOT(submitDevFinal()));   // r28：渐显 600ms 跑完后再启动全尺寸定稿（别抢 CPU）
    m_relockT = new QTimer(this); m_relockT->setSingleShot(true); m_relockT->setInterval(600); connect(m_relockT, SIGNAL(timeout()), this, SLOT(afRelock()));
    m_afRetargetT = new QTimer(this); m_afRetargetT->setSingleShot(true); connect(m_afRetargetT, SIGNAL(timeout()), this, SLOT(afRetargetStart()));   // v83
    m_galDecIdx = 0;
    m_galZoom = 1.0; m_galZoom0 = 1.0; m_galPinchDist0 = 1.0; m_galPan = QPointF(); m_galPan0 = QPointF(); m_galPinchCenter0 = QPointF(); m_galPanAtTouch = QPointF(); m_galPinching = false; m_galReanchor = false; m_galPinchTail = false; m_galPinchId0 = -1; m_galPinchId1 = -1; m_galZoomIdx = -1; m_galFitW = 0; m_galFitH = 0; m_galHiIdx = -1; m_galHiFinal = false; m_galHiRefinePending = false; m_galHiRefining = false; m_galHiMult = 0; m_galHiRetryMs = 0; m_galHiDec = 0; m_lutPickHiDec = 0; m_lutPickHiPendingIdx = -1;
    m_afHasPoint = false;
    m_optSnap = false; m_optSnapTo = 0; m_optTapFromWheel = false;
    m_lutWorker = new LutWorker(this); m_lutWorker->start(QThread::LowPriority);   // r41：后台冲洗线程改 Low —— 解码/降噪满载时让主线程（转圈动画）先跑，转圈不卡
    qRegisterMetaType<QImage>("QImage");    // 跨线程回传预览图
    qRegisterMetaType<QStringList>("QStringList");   // HDR 回调携带临时文件清单（不注册则队列投递被静默丢弃）

    // LUT 默认山景已按 340×222 预览区编码，加载后直接复用。
    { QImage car(":/car.jpg"); if (!car.isNull()) m_carBase = car.convertToFormat(QImage::Format_RGB32); }

    loadSettings();
    m_settingsWriter = new SettingsWriter();
    { const int swept = devSweepStaleAux(m_sdDrive); if (swept > 0) GLOG(QString("STARTUP sweep stale LUT aux files=%1").arg(swept)); }   // r88：清上次崩溃残留的 .nr0 / *.tmp
    scanLuts();
    if (m_lutOn && m_lutSel >= 0 && m_lutSel < m_lutFiles.size() && !m_lut.load(m_lutFiles[m_lutSel])) {
        m_lutOn = false; m_lutSel = -1; m_lutPath.clear();
    }
    if (m_lutOn) { m_lutGraded = lutGradedCard(m_carBase, m_lut); }
    // 官方 cxengine 的 still 提示音路径：capture.wav=快门声，autoFocus.wav=对焦成功声。
    // 放在只读 Z 盘：不依赖 E:/Pcam/focus.wav，USB 大容量储存占用 E 盘时也不会丢文件。
    { g_tone = new Tone; const QString sp("Z:/system/sounds/digital/capture.wav"); g_tone->prepare(sp); g_tone->setVolumePercent(100); GLOG(QString("SHUTTER TONE prepare %1 exists=%2 volume=100").arg(sp).arg(QFile::exists(sp) ? 1 : 0)); }
    { const QString fp = HP("E:/Pcam/focus.wav"); if (!QFile::exists(fp)) QFile::copy(":/focus.wav", fp);
      const QString ap("Z:/system/sounds/digital/autoFocus.wav");
      const QString tp = QFile::exists(ap) ? ap : fp;   // 系统音不可读时回退到旧的内嵌提示音
      g_focusTone = new Tone; g_focusTone->prepare(tp); g_focusTone->setVolumePercent(afSoundPercent(m_afSound));
      GLOG(QString("FOCUS TONE prepare %1 exists=%2 level=%3 fallback=%4").arg(tp).arg(QFile::exists(tp) ? 1 : 0).arg(m_afSound).arg(tp == fp ? 1 : 0)); }
    m_tick->start();
    applyScreenBoost();                              // r20：启动时若开着「屏幕高亮」则生效
    GLOG(QString("STARTUP window built at %1 ms (vf %2)").arg(startClock ? startClock->elapsed() : -1).arg(m_direct ? "direct" : "bitmap"));
    QTimer::singleShot(120, this, SLOT(openEngine()));
}

// Exit only. Never destroy a running Qt thread or wait indefinitely.
static void exitWaitThread(QThread *t, const char *name)
{
    if (!t) return;
    if (!t->wait(3000)) {
        // 2026-12-24：绝不terminate正在跑Qt/QImage/ECam/持日志锁的线程（可能死锁或破坏堆）。
        // 超时说明退出收尾确实卡住：flush日志后进程立即退出，由OS统一回收线程/相机资源，避免整机界面永久冻结。
        GLOG(QString("EXIT %1 wait TIMEOUT 3000ms -> force process exit").arg(name));
        glogFlush();
        ::exit(0);
    }
}

PCamWindow::~PCamWindow()
{
    if (m_galleryIndex) m_galleryIndex->requestStop();
    cancelLutQuick();
    m_devCaps.reset();
    m_dh.timer->stop();
    if (m_dh.reader) m_dh.reader->requestStop();   // 等最后一次正式存图排空，再等预览线程
    m_dh.image = QImage();
    // 退出时先把延迟快照交给原写线程，和成片、相机排空并行。此前失败时补交当前值。
    if (m_settingsWriter && m_settingsWriter->failed()) m_savePending = true;
    flushPendingSave();
#ifdef Q_OS_SYMBIAN
    if (m_galPhys) { m_galPhys->StopPhysics(); delete m_galPhys; m_galPhys = 0; }
    delete m_galPhysObs; m_galPhysObs = 0;
#endif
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
        // beginDrain 不撤当前 final 的提交闸门、不置 abort，已完成的保存不会在退出时被半途丢弃；
        // detachOwner 先解绑窗口，排空期间/迟到的回调不再触碰正在析构的界面对象。
        // 审计修复：自动定稿定时器尚未到点（650ms/渐显结束）时退出，也先提交当前 final 再排空，避免已显示成片却无输出（原片仍保留）。
        if (m_surf == SDev && m_devFileReady && !m_devBusy && !m_devConfirmWait && !m_devFinalizing && m_devOut.isEmpty() && m_devFinalT && m_devFinalT->isActive() && m_lut.isValid() && !m_devPath.isEmpty()) {
            GLOG("EXIT pending auto final timer -> submit before drain");
            submitDevFinalNr(m_nr);
        }
        if (m_lutPickSaveWatchT) m_lutPickSaveWatchT->stop();
        if (m_lutPickPrepDebounceT) m_lutPickPrepDebounceT->stop();
        if (m_devFinalWatchT) m_devFinalWatchT->stop();
        if (m_devFinalT) m_devFinalT->stop();
        // 审计修复：退出时正“确认等待”且目标档位与在途 final 不同（尤其等 nr0 的 0 档确认）→ 排空前重排目标 final，
        // 避免只留下旧调整档；确认选项的删除动作不在退出时执行（原片/成片都保留更安全）。
        if (m_surf == SDev && m_devConfirmWait && m_devChoice != 2 && !m_devCancel && m_devFileReady && m_lut.isValid() && !m_devPath.isEmpty()) {
            const bool needZero = m_devNrZeroActive && !(m_devFinalizing && m_devFinalNr == 0);
            const bool needNr = !m_devNrZeroActive && m_devFinalNr != m_nr;
            if (needZero || needNr) {
                m_lutWorker->abortJob();
                ++m_devJobId;
                m_devFinalizing = true;
                m_devFinalNr = m_devNrZeroActive ? 0 : m_nr;
                m_devFinalWantsNr0 = false;
                m_devOut.clear(); m_devOutNr = -1;
                const QString exitGpath = devOutputPath();
                const bool exitQueued = !exitGpath.isEmpty() && m_lutWorker->submit(m_lut, m_devPath, exitGpath, false, m_jpegQ, m_devFinalNr, true, m_devJobId, QByteArray(), false, false, false, m_bright, m_contrast, m_sat, m_grainEnabled);
                if (exitQueued) GLOG(QString("EXIT confirm wait -> resubmit final nr=%1 id=%2 before drain").arg(m_devFinalNr).arg(m_devJobId));
                else { m_devFinalizing = false; GLOG("EXIT confirm wait -> resubmit final REJECTED; drain existing"); }
            }
        }
        m_lutWorker->beginDrain();
        m_lutWorker->detachOwner();
        GLOG("EXIT draining LUT worker (keep last final, wait up to 90000ms)...");
        const qint64 wt0 = QDateTime::currentMSecsSinceEpoch();
        if (m_lutWorker->wait(90000)) {
            GLOG(QString("EXIT lut worker drain done in %1ms").arg(QDateTime::currentMSecsSinceEpoch() - wt0));
            m_lutWorker = 0;
        } else {
            // 排空超时（解码/编码确实不可中断）：才退回到强制中止，并给 3 秒收尾；仍卡住则 flush 日志后退出进程。
            GLOG("EXIT lut worker drain TIMEOUT 90000ms -> abort + wait 3000ms");
            m_lutWorker->stop();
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
    // U1 审计修复：择图“保存效果”等待期间退出 → worker 已把完整结果落为 .pickprep；在清理/退出 sweep 前直接物化到已占最终名，不再丢保存。
    if (m_lutPickSaving && !m_lutPickPrepTmp.isEmpty() && devOutputFileValid(m_lutPickPrepTmp)
        && !m_lutPickInputStamp.isEmpty() && m_lutPickInputStamp == lutInputStamp(m_lutPickPath)) {
        if (ensureLutPickReservation() && m_lutPickInputStamp == lutInputStamp(m_lutPickPath)
            && safeReplaceFile(m_lutPickPrepTmp, m_lutPickDst, true)) {
            GLOG(QString("EXIT LUTPICK save materialized -> %1").arg(m_lutPickDst));
            m_lutPickReservedDst.clear(); m_lutPickPrepTmp.clear();
            commitLutForPick();   // 退出已物化成片：向同一写线程提交当前LUT选择，避免重启后成片用B而默认仍A
        } else {
            GLOG("EXIT LUTPICK save materialize FAILED -> prep/placeholder will be cleaned by sweep");
        }
    } else if (m_lutPickSaving) {
        GLOG("EXIT LUTPICK save pending but prep result unavailable -> not materialized");
    }
    if (m_dh.reader) {
        exitWaitThread(m_dh.reader, "dev zoom");
        delete m_dh.reader; m_dh.reader = 0;
    }
    // r88：正常退出：worker 已停（不会再有在途提交）→ 只清当前照片的 .nr0 与临时文件；原片与已提交的 *_LUT.jpg 保留。
    //      再扫一遍历史崩溃残留（幂等）。
    devCleanupFiles(m_devPath, m_discardRequested && m_discardRawDone);
    GLOG("EXIT dev cleanup returned");

    // v39：这三个 GalDec 都等真正结束再 delete（等待 2s 超时即脱管会让线程在 app 析构后仍访问 Qt/GLOG）。
    if (m_galleryIndex) { exitWaitThread(m_galleryIndex, "gallery index"); delete m_galleryIndex; m_galleryIndex=0; }
    if (m_galDec) { m_galDec->requestStop(); exitWaitThread(m_galDec, "gal dec"); delete m_galDec; m_galDec = 0; }
    if (m_galHiDec) { m_galHiDec->requestStop(); exitWaitThread(m_galHiDec, "gal hi dec"); delete m_galHiDec; m_galHiDec = 0; }
    if (m_thumbDec) { m_thumbDec->requestStop(); exitWaitThread(m_thumbDec, "thumb dec"); delete m_thumbDec; m_thumbDec = 0; }
    if (m_lq.job) { exitWaitThread(m_lq.job, "LUT quick"); delete m_lq.job; m_lq.job = 0; }
    if (m_lutPickHiDec) { m_lutPickHiDec->requestStop(); exitWaitThread(m_lutPickHiDec, "lutPickHi dec"); delete m_lutPickHiDec; m_lutPickHiDec = 0; }   // beta：竖图预览底图线程退出前等完
    if (m_railDec) { m_railDec->requestStop(); exitWaitThread(m_railDec, "rail dec"); delete m_railDec; m_railDec = 0; }   // 2026-12-23：rail后台解码线程退出前等完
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
    // 审计修复：原 sweep 在相机线程 join 前会删 DCM_????.jpg.tmp（CapWriter 正在写盘的原片临时件）；移到相机线程结束后再清扫。
    { const int swept = devSweepStaleAux(m_sdDrive); if (swept > 0) GLOG(QString("EXIT sweep stale LUT aux files=%1").arg(swept)); }
    if (g_tone) { delete g_tone; g_tone = 0; }   // v1.22 r120 修订：修复开启快门声时 Tone 泄漏
    if (g_focusTone) { delete g_focusTone; g_focusTone = 0; }
    glogFlush();   // 2026-12-25：日志批量缓冲；析构尾部 EXIT 行落盘（main 的 exit 行 flush 早于窗口析构）
}

static int iniInt(QSettings &s, const char *k, int def) { bool ok; int v = s.value(k, def).toInt(&ok); return ok ? v : def; }
#ifdef PCAM_TARGET_N8
// r125-n8：彻底删除 12MP 档；N8 可用尺寸 5–9MP
static bool n8SizeOk(const QSize &s)
{
    if (!s.isValid()) return false;
    const qint64 a = (qint64)s.width() * s.height();
    return a >= 5000000 && a <= 9000000;
}
#endif

void PCamWindow::loadSettings()
{
    QSettings s(HP("E:/Pcam/pcam.ini"), QSettings::IniFormat);
    m_mode = iniInt(s, "mode", 0); if (m_mode != MPhoto && m_mode != MNight) m_mode = MPhoto;   // 旧版 HDR 残留值回落到拍照
    m_flash = iniInt(s, "flash", 0); m_aspect = iniInt(s, "aspect", 0);
    m_timer = iniInt(s, "timer", 0);                        // 延时拍照：0=关 / 3 / 5 / 9 秒
    if (m_timer != 3 && m_timer != 5 && m_timer != 9) m_timer = 0;
    if (m_flash != 0 && m_flash != 1 && m_flash != 2 && m_flash != 8) m_flash = 0;   // 关/自动/开/去红眼
    m_iso = iniInt(s, "iso", 0); m_scene = iniInt(s, "scene", 0); m_ev = iniInt(s, "ev", 0); m_wb = iniInt(s, "wb", 0);
    // 白名单校验：防止被篡改的 pcam.ini 向 ECam 下发非法值
    if (m_ev < -400 || m_ev > 400) m_ev = 0;
    if (m_wb != 0 && m_wb != 1 && m_wb != 2 && m_wb != 4 && m_wb != 8) m_wb = 0;
    if (m_iso < 0 || m_iso > 3200) m_iso = 0;
    if (m_scene != 0 && m_scene != 1 && m_scene != 2) m_scene = 0;
    if (m_aspect != 0 && m_aspect != 1) m_aspect = 0;
    m_focus = iniInt(s, "focus", 0);
    if (m_focus != 0x00 && m_focus != 0x01 && m_focus != 0x20 && m_focus != 0x40) m_focus = 0;   // 仅允许 自动/特写/超焦/无穷远
    m_comp = qBound(0, iniInt(s, "comp", 0), 4);
    m_sat = qBound(-50, iniInt(s, "sat", 0), 50);
    m_contrast = qBound(-50, iniInt(s, "contrast", 0), 50);
    m_bright = qBound(-50, iniInt(s, "bright", 0), 50);
    m_zoomStep = 0;
    m_afLight = iniInt(s, "aflight", 1) != 0;
    m_screenBoost = iniInt(s, "boost", 0) != 0;       // r20：屏幕高亮
    // main already restored the user's switch before starting the log writer.
    // A temporary storage outage must never get persisted as a request to disable logging.
    if (s.contains("logEnabled")) {
        const QString lv = s.value("logEnabled").toString().trimmed();
        if (lv == "0" || lv == "1") m_logEnabled = (lv == "1");
    }
    if (!m_logEnabled) glogSetEnabled(false);
    else if (!glogEnabled()) glogSetEnabled(true);
    m_langEn = iniInt(s, "lang", 0) != 0; g_uiEn = m_langEn;   // 中英切换：启动读取，之后所有 U() 统一翻译
    m_sound = iniInt(s, "shutterSound", 1) != 0 ? 1 : 0;     // v34：设置→快门声开关；新键默认开（旧 sound 键不再影响它）
    m_ui.readMode(iniInt(s, "screenOrientation", 0));
    m_ui.pose=m_ui.requested=m_ui.preferred();
    m_vfHist.enabled = iniInt(s, "viewHistogram", 0) == 1;
    m_grainEnabled = iniInt(s, "grainEnabled", 1) != 0;   // 旧配置保持原正档颗粒，只有明确关闭才跳过
    g_uiTall = portrait();
    m_galleryTarget = qBound(0, iniInt(s, "galleryTarget", 0), 2);
    m_saveLoc = qBound(0, iniInt(s, "saveLoc", 0), 2);          // 0自动 1手机 2储存卡
    m_afSound = qBound(0, iniInt(s, "afSound", 1), 3);   // v15: 0关闭 1低 2中 3高（老INI里1=打开→低）
    m_fileNo = iniInt(s, "fileno", 0);
    // 储存卡盘符（ini 可改；默认 F = 808 的 microSD）。白名单：单个字母且不能是系统盘/回退盘
    m_sdDrive = s.value("sddrive", "F").toString().trimmed().toUpper();
    if (m_sdDrive.size() != 1 || m_sdDrive[0] < 'A' || m_sdDrive[0] > 'Z'
        || m_sdDrive[0] == 'C' || m_sdDrive[0] == 'D' || m_sdDrive[0] == 'E' || m_sdDrive[0] == 'Z')
        m_sdDrive = "F";
    m_lutOn = iniInt(s, "lut", 0) != 0;
#ifdef PCAM_TARGET_N8
    m_lutPreview = iniInt(s, "lutpreview", 0) != 0; m_lutSel = iniInt(s, "lutsel", -1);   // 2026-12-26 N8性能：新装默认关实时LUT取景预览（UI提示会卡）；用户手动开启仍保留
#else
    m_lutPreview = iniInt(s, "lutpreview", 1) != 0; m_lutSel = iniInt(s, "lutsel", -1);
#endif
    m_lutPins = s.value("lutpins").toStringList();     // r47：置顶(收藏)的 LUT
    m_lutPath = s.value("lutpath").toString();          // r87：选中 LUT 的完整路径（跨重扫保持选择）
    m_jpegQ = iniInt(s, "jpegq", 80);
    if (m_jpegQ != 80 && m_jpegQ != 90 && m_jpegQ != 100) m_jpegQ = 80;
    m_nd = qBound(0, iniInt(s, "nd", 0), 2);
    // r18：记住上次的尺寸选择（"WxH"）；没有存档 → 走软件默认 16:9 8MP（defaultRes）
    m_resChoice = QSize();
    {
        const QString rs = s.value("ressize", "").toString();
        const QStringList ab = rs.split('x');
        if (ab.size() == 2) {
            bool ok1 = false, ok2 = false;
            const int ww = ab[0].toInt(&ok1), hh = ab[1].toInt(&ok2);
            if (ok1 && ok2 && ww > 0 && hh > 0) m_resChoice = QSize(ww, hh);
        }
    }
    // r18 旧档没有 resauto：有具体 ressize 当作显式选择（保守，不擅自改用户尺寸）；没有存档→自动。
    m_resAuto = !m_resChoice.isValid();
    if (s.contains("resauto")) m_resAuto = iniInt(s, "resauto", m_resAuto ? 1 : 0) != 0;
#ifdef PCAM_TARGET_N8
    // r125-n8：N8 只允许 5–9MP；存档超出范围（如旧 12MP）→ 回自动并用 9MP 带默认。
    if (m_resChoice.isValid() && !n8SizeOk(m_resChoice)) {
        GLOG(QString("SIZE POLICY r124-N8: reject saved ressize %1x%2 -> default 16:9 9MP").arg(m_resChoice.width()).arg(m_resChoice.height()));
        m_resChoice = QSize(); m_resAuto = true;
    }
    if (!m_resChoice.isValid()) { m_resChoice = QSize(4000, 2248); m_resAuto = true; }
    m_aspect = (m_resChoice.width() * 10 > m_resChoice.height() * 16) ? 1 : 0;
#endif
}

void PCamWindow::saveSettings()
{
    // 2026-12-25：不再在 UI 线程同步 QSettings 写盘——组装完整快照交后台 SettingsWriter；
    // 排空写线程之后（m_exiting）或无写线程时才走同步兜底。
    QHash<QString, QVariant> kv;
    kv.insert("mode", m_mode); kv.insert("flash", m_flash); kv.insert("timer", m_timer); kv.insert("aspect", m_aspect);
    kv.insert("iso", m_iso); kv.insert("scene", m_scene); kv.insert("ev", m_ev); kv.insert("wb", m_wb); kv.insert("focus", m_focus);
    kv.insert("comp", m_comp);
    kv.insert("sat", m_sat); kv.insert("contrast", m_contrast); kv.insert("bright", m_bright);
    kv.insert("sound", m_sound); kv.insert("shutterSound", m_sound);
    kv.insert("galleryTarget", m_galleryTarget); kv.insert("saveLoc", m_saveLoc); kv.insert("afSound", m_afSound);
    kv.insert("aflight", m_afLight ? 1 : 0);
    kv.insert("boost", m_screenBoost ? 1 : 0);
    kv.insert("fileno", m_fileNo);
    // U9 审计修复：择图快照仍有效时，任何 saveSettings（FG0/置顶/预览开关/相机状态等）都只落原 LUT，绝不把临时 LUT 写入 ini。
    const bool lsnap = m_lutPickSnapValid;
    // 双击原片临时对比时若触发saveSettings（置顶/预览开关等），ini仍保存之前选中的LUT，避免异常退出变成持久原生
    const bool tempOriginal = (!lsnap && m_lutPrevValid && !m_lutNativeChosen && !m_lutOn && m_lutPrev.isValid());
    // 2026-12-25：若在“双击临时原片”状态下进入择图（快照本身 on=false/path空，prev才是原持久LUT），
    // FG0/置顶触发的 saveSettings 不能把临时原片写进 ini；对齐 tempOriginal，落快照 prev。
    const bool snapTempOriginal = (lsnap && !m_lutPickSnapOn && m_lutPickSnapPrevValid && !m_lutPickSnapNativeChosen && m_lutPickSnapPrevLut.isValid());
    kv.insert("lut", (lsnap ? (snapTempOriginal ? true : m_lutPickSnapOn) : (tempOriginal ? true : m_lutOn)) ? 1 : 0);
    kv.insert("lutpreview", m_lutPreview ? 1 : 0);
    kv.insert("lutsel", lsnap ? (snapTempOriginal ? m_lutPickSnapPrevSel : m_lutPickSnapSel) : (tempOriginal ? m_lutPrevSel : m_lutSel));
    kv.insert("lutpath", lsnap ? (snapTempOriginal ? m_lutPickSnapPrevPath : m_lutPickSnapPath) : (tempOriginal ? m_lutPrevPath : m_lutPath));
    kv.insert("lutpins", QVariant(m_lutPins));          // r47：置顶(收藏)的 LUT
    kv.insert("jpegq", m_jpegQ);
    kv.insert("nd", m_nd);
    kv.insert("sddrive", m_sdDrive);
    kv.insert("ressize", m_resChoice.isValid() ? QString("%1x%2").arg(m_resChoice.width()).arg(m_resChoice.height()) : QString("auto"));
    kv.insert("resauto", m_resAuto ? 1 : 0);
    kv.insert("logEnabled", m_logEnabled ? 1 : 0);   // 与全部设置同一快照持久化，避免切换时另开QSettings写被覆盖/丢失
    kv.insert("lang", m_langEn ? 1 : 0);
    kv.insert("screenOrientation", m_ui.mode);
    kv.insert("viewHistogram", m_vfHist.enabled ? 1 : 0);
    kv.insert("grainEnabled", m_grainEnabled ? 1 : 0);
    if (m_exiting || !m_settingsWriter) {
        const qint64 t0 = QDateTime::currentMSecsSinceEpoch();
        QSettings s(HP("E:/Pcam/pcam.ini"), QSettings::IniFormat);
        for (QHash<QString, QVariant>::const_iterator it = kv.constBegin(); it != kv.constEnd(); ++it)
            s.setValue(it.key(), it.value());
        s.sync();
        if (s.status() != QSettings::NoError)
            GLOG(QString("SETTINGS sync FAILED status=%1").arg((int)s.status()));
        else GLOG(QString("SETTINGS saved sync keys=%1 ms=%2").arg(kv.size()).arg(QDateTime::currentMSecsSinceEpoch() - t0));
        return;
    }
    m_settingsWriter->submit(kv);
}

// 2026-12-25：LUT 选中/原片切换等高频交互后，延迟 200ms 合并写一次 ini，避免每次 QSettings 同步写卡把响应拖慢。
void PCamWindow::scheduleSaveSettings()
{
    m_savePending = true;
    if (m_saveDelayT) m_saveDelayT->start();
    else { m_savePending = false; saveSettings(); }
}

void PCamWindow::flushPendingSave()
{
    if (!m_savePending) return;
    if (m_saveDelayT) m_saveDelayT->stop();
    m_savePending = false;
    saveSettings();
}

// ================================================================ engines
bool PCamWindow::camLive() const
{
    return m_camState == CamEngine::Ready || m_camState == CamEngine::Capturing;
}

// 储存卡剩余空间（字节）；-1 = 未插卡 / 不可用（camFreeBytes 走 RFs 会话，实测 808 的 microSD 为 F:）
qint64 PCamWindow::sdFreeBytes() const
{
    return camFreeBytes(m_sdDrive.isEmpty() ? QChar('F') : m_sdDrive.at(0));
}

// r31：两个卷都读不到（Volume() 失败）→ 大容量存储模式把 E:/F: 交给了电脑（存储被其他设备占用）→ 直接禁拍
bool PCamWindow::storageBlocked() const
{
    return sdFreeBytes() < 0 && camFreeBytes('E') < 0;
}

// r18：软件默认尺寸 = 16:9 的 8MP 档（枚举里取宽幅、面积最接近 8MP 的；没有就返回无效）
QSize PCamWindow::defaultRes() const
{
    const QList<QSize> s = m_sizesSnap;
    QSize best; qint64 bd = -1;
    for (int i = 0; i < s.size(); i++) {
        const qint64 a = (qint64)s[i].width() * s[i].height();
        if (a < 5000000 || a > 12000000) continue;
#ifdef PCAM_TARGET_N8
        if (!n8SizeOk(s[i])) continue;   // r125-n8：5–9MP
#endif
        if ((double)s[i].width() / qMax(1, s[i].height()) <= 1.6) continue;   // 16:9 宽幅
        const qint64 d = qAbs(a - Q_INT64_C(8000000));
        if (bd < 0 || d < bd) { bd = d; best = s[i]; }
    }
    return best;
}

QSize PCamWindow::resFor() const
{
    QList<QSize> s = m_sizesSnap;
#ifdef PCAM_TARGET_N8
    if (s.isEmpty()) return n8SizeOk(m_resChoice) ? m_resChoice : QSize(4000, 2248);   // r123-N8：首开直接 9MP 16:9，不让引擎先挑 12MP
#else
    if (s.isEmpty()) return m_resChoice.isValid() ? m_resChoice : QSize(0, 0);   // r33
#endif
    // 用户显式选择的 PureView 尺寸优先（自动档 m_resAuto 不能把上次实际值当成显式选择）
#ifdef PCAM_TARGET_N8
    if (!m_resAuto && m_resChoice.isValid() && n8SizeOk(m_resChoice) && s.contains(m_resChoice)) return m_resChoice;
#else
    if (!m_resAuto && m_resChoice.isValid() && s.contains(m_resChoice)) return m_resChoice;
#endif
#ifdef PCAM_TARGET_N8
    const bool nightSmall = false;   // r122-N8：N8 无 5MP PureView 超采样
#else
    const bool nightSmall = (m_mode == MNight && (m_resAuto || !m_resChoice.isValid()));
#endif
    const QSize dr = defaultRes();
    if (dr.isValid() && !nightSmall) return dr;                            // r18：未选/自动 → 软件默认 16:9 8MP（不再默认 5MP）；夜景自动例外走5MP
    const bool lutSmall = m_lutOn && m_lut.isValid();          // LUT 套色：用 5MP 档保证冲洗 ≤5 秒
    const bool wide = (m_aspect == 1);
    // 第一遍：目标比例 + [5MP, 12MP]；枚举缺失目标档时放宽比例再来一遍（808 枚举偶尔不完整，导致随机落到 4MP）
    QSize best; qint64 ba = 0;
    for (int pass = 0; pass < 2 && !best.isValid(); pass++) {
        for (int i = 0; i < s.size(); i++) {
            const double r = (double)s[i].width() / qMax(1, s[i].height());
            const bool isWide = r > 1.6;
            if (pass == 0 && isWide != wide) continue;
            qint64 a = (qint64)s[i].width() * s[i].height();
#ifdef PCAM_TARGET_N8
            if (!n8SizeOk(s[i])) continue;
#endif
            if (a > 12000000) continue;                         // 全分辨率（38/34MP）已从软件中移除
            if (a < 5000000) continue;                          // 5MP 以下一律删除（用户要求，杜绝随机 4MP）
            if ((lutSmall || nightSmall) && a > 5200000) continue;   // LUT/夜景自动档：5 Mp 档
            if (a > ba) { ba = a; best = s[i]; }
        }
    }
    if (!best.isValid()) {                                      // 兜底：枚举异常时取 ≤12MP 的最大档，绝不落到 38MP
        ba = 0;
        for (int i = 0; i < s.size(); i++) {
            qint64 a = (qint64)s[i].width() * s[i].height();
#ifdef PCAM_TARGET_N8
            if (!n8SizeOk(s[i])) continue;
#endif
            if (a > 12000000) continue;
            if (a > ba) { ba = a; best = s[i]; }
        }
    }
    return best.isValid() ? best : QSize(0, 0);
}

void PCamWindow::closeEngines()
{
    captureKeys(false);
    camSend(m_cam, CamEngine::CmdClose);   // v83：无条件发close（CamEngine::close幂等）。只按本地快照==Closed会漏掉“CmdOpen已发但Opening还没到”的在途open，导致后台相机仍被打开
    m_camState = CamEngine::Closed;   // v65：命令已排队，界面先按已关闭处理；否则回前台openEngine可能因旧Ready不重新打开
    m_openPending = false; m_reopenAfterSizeChange = false;   // v63：已发close，取消待开标记
    m_captureCmdPending = false;
    m_af = 0; m_afRetry = 0; m_afShotPending = false; m_shootAfterAf = false; m_afRetargetPending = false;   // 2026-12-24：关引擎清AF状态
    m_devPending = false;
    m_closeAfterCapturePending = false;
}

void PCamWindow::openEngine()
{
    if (!m_fg) return;
    if (m_camState == CamEngine::Opening || m_openPending) { GLOG("OPENENGINE: opening already requested -> ignore duplicate"); return; }   // v62：异步open，状态尚未回来时也不能重复发open
    if (m_camState == CamEngine::Capturing || m_captureCmdPending) { GLOG("OPENENGINE: capture in flight -> ignore (must not teardown/cancel capture by reopen)"); return; }
    // 强制位图取景器（硬件直通在真机导致启动崩溃，已禁用）：4:3 源帧 640×480，16:9 满屏
    QSize want = resFor();
    const QSize vfReq = (m_aspect == 1) ? QSize(640, 360) : QSize(640, 480);
    if (m_camState == CamEngine::Ready) {
        if (want == m_capSizeSnap || !want.isValid()) { applyPhotoSettings(); return; }
        // r112：尺寸切换——先 teardown(close) 再 applyPhotoSettings：d->cam==0 时 setter 只存值；
        //       原顺序把 9 条 SET 打给马上销毁的旧相机（实测 74-155ms 白花）；onPowered()→applyAll() 会对新相机重发
        camSend(m_cam, CamEngine::CmdClose);
        applyPhotoSettings();
        m_openPending = true; m_reopenAfterSizeChange = true; camSend(m_cam, CamEngine::CmdOpen, want.width(), want.height(), vfReq.width(), vfReq.height());   // v63
        dirtyAll();
        return;
    }
    applyPhotoSettings();
    m_openPending = true; camSend(m_cam, CamEngine::CmdOpen, want.width(), want.height(), vfReq.width(), vfReq.height());   // v62
    dirtyAll();
}

// v82：配合 QTimer::singleShot(10, SLOT(openEngineDeferred()))：排定期间保持 m_openPending 锁，防止这一小段窗口内起拍/起AF。
void PCamWindow::openEngineDeferred()
{
    m_openPending = false;
    openEngine();
}

void PCamWindow::applyPhotoSettings()
{
    camSend(m_cam, CamEngine::CmdSetFlash, m_flash);
    camSend(m_cam, CamEngine::CmdSetIso, m_iso);
    camSend(m_cam, CamEngine::CmdSetEv, m_ev);
    camSend(m_cam, CamEngine::CmdSetWb, m_wb);
    camSend(m_cam, CamEngine::CmdSetScene, m_mode == MNight ? (int)CCamera::EExposureNight : m_scene);
    camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
    camSend(m_cam, CamEngine::CmdSetJpegQuality, m_jpegQ);                                 // 画质设置下发相机直出 JPEG
    // 画面调节：由相机 ISP 在拍摄时烘焙进原片（原片与成片都生效）；成片=原片再套 LUT，无双重调节
    { const bool swA = lutSoftwareAdjust(); camSend(m_cam, CamEngine::CmdSetImageAdjust, swA ? 0 : m_bright * 2, swA ? 0 : m_contrast * 2, swA ? 0 : m_sat * 2); }   // LUT开=软件LUT后调一次(硬件0)；LUT关=硬件±100调一次
    camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired());                        // 夜景+开启辅助对焦→AF 灯常开；其余仅触摸对焦瞬间亮灯
    camSend(m_cam, CamEngine::CmdSetZoom, m_maxZoomSnap * m_zoomStep / 100);   // 变焦滑条对所有模式生效
}

// 辅助对焦灯目标状态：夜景模式 + 用户开启辅助对焦 → 常开（每次对焦都亮灯，暗处合焦率大幅提升）；
// 其余时刻仅触摸对焦瞬间亮灯
int PCamWindow::afLightDesired() const
{
    if (m_mode == MNight && m_afLight) return 1;
    if (m_afLightTmp) return 1;
    return 0;
}

void PCamWindow::onAfAttempt(int a) { m_afAttemptSnap = a; }   // v53
void PCamWindow::onFocusInfo(int mode, int dist) { m_focusModeSnap = mode; m_focusDistSnap = dist; }   // v54
void PCamWindow::onReadyInfo(const QString &sizes, const QString &isoRates, const QString &evSteps, int maxZoom, int flash, int wb, int scene, int focusRanges, int focusModes, int afLightSup, const QString &capSize, int vfDirect)
{
    m_sizesSnap.clear(); const QStringList sl = sizes.split(';', QString::SkipEmptyParts);
    for (int i = 0; i < sl.size(); i++) { const QStringList xy = sl[i].split('x'); if (xy.size() == 2) m_sizesSnap << QSize(xy[0].toInt(), xy[1].toInt()); }
    m_isoRatesSnap.clear(); const QStringList il = isoRates.split(',', QString::SkipEmptyParts); for (int i = 0; i < il.size(); i++) m_isoRatesSnap << il[i].toInt();
    m_evStepsSnap.clear(); const QStringList el = evSteps.split(',', QString::SkipEmptyParts); for (int i = 0; i < el.size(); i++) m_evStepsSnap << el[i].toInt();
    m_maxZoomSnap = maxZoom; m_flashModesSnap = flash; m_wbModesSnap = wb; m_sceneModesSnap = scene; m_focusRangesSnap = focusRanges;
    m_focusModesSnap = focusModes; m_afLightSupSnap = afLightSup; m_vfDirectSnap = vfDirect != 0;
    const QStringList xy = capSize.split('x'); if (xy.size() == 2) m_capSizeSnap = QSize(xy[0].toInt(), xy[1].toInt());
}
void PCamWindow::onErrorText(const QString &err) { m_lastErrorSnap = err; }
void PCamWindow::onN8Caps(int hasAf, int ndAvail, int adjMask, int capsKnown) { m_hasAfSnap = hasAf; m_ndAvailSnap = ndAvail; m_adjMaskSnap = adjMask; m_capsKnownSnap = capsKnown; }

void PCamWindow::onCamState(int st)
{
    if (st == CamEngine::Ready && m_retryAwaitOpen) {
        GLOG("CAPTURE retry: ignore Ready before Opening");
        return;
    }
    if (st != CamEngine::Ready) { m_retryT->stop(); m_afTapMs=m_afDrainUntil=0; }
    // A capture completed in background. Its terminal callback owns the close.
    // Ready may also arrive after closeEngines() has already posted CmdClose.
    if (st==CamEngine::Ready && !m_fg && (m_closeAfterCapturePending || m_camState==CamEngine::Closed)) {
        GLOG("BG capture: skip retiring Ready replay");
        return;
    }
    if (st == CamEngine::Opening || st == CamEngine::Failed) m_retryAwaitOpen = false;
    {   // 第二轮（R1 回归）：Failed 可能还会自动重开（抢机自愈 / baseline 降级）；只有不会自动重开时才清补拍承诺
        const bool willAutoReopen = (st == CamEngine::Failed) && !m_postLossRecovery
            && (m_lastErrorSnap == QString::fromLatin1("camera taken by another app")
                || (!m_triedBaseline && m_baselineLeversOn));
        if (st == CamEngine::Failed && !(m_captureRetry == 1 && willAutoReopen)) m_captureRetry = 0;
    }
    m_camState = st;   // v50：任何状态变化先写入UI快照
    m_captureCmdPending = false;   // v74：任何状态信号都说明上一条CmdCapture已被相机线程处理/状态已变化
    // v83：Opening已到说明请求已生效，m_camState==Opening 本身就能防重复；不能在这里把旧Opening重新置pending，
    // 否则后台closeEngines清掉pending后，迟到Opening会复活pending，随后Closed分支误以为前台open在途而卡死不开相机。
    if (st == CamEngine::Opening) { m_openPending = false; m_reopenAfterSizeChange = false; }
    else if (st == CamEngine::Closed) {
        // v78：若前台已有打开请求在途（如后台CmdClose后回前台已排队CmdOpen），旧Closed不能清pending也不能再补open；
        // 只有确实没有在途打开请求时才走50ms兜底重开（也兼顾超时内部重建）。
        if (!(m_fg && m_openPending)) {
            if (!m_reopenAfterSizeChange) m_openPending = false;
            if (m_fg && !m_reopenAfterSizeChange) QTimer::singleShot(50, this, SLOT(openEngine()));
        }
    }
    else if (st == CamEngine::Ready || st == CamEngine::Failed) { m_openPending = false; m_reopenAfterSizeChange = false; m_zoomInFlight = false; m_zoomSentZoom = -1; m_zoomCorrection = -1; if (m_zoomT) m_zoomT->stop(); }
    if (st == CamEngine::Opening) { m_slide.liveCost=0; m_scaledFrame = -1; m_vfDisp = QImage(); m_frameSnap = QImage(); m_framesSnap = 0; m_lutLiveKey.clear(); m_zoomInFlight = false; m_zoomSentZoom = -1; m_zoomCorrection = -1; if (m_zoomT) m_zoomT->stop(); }   // r115 + v71/v74：新一代相机，旧取景帧/缩放缓存/变焦在飞状态全部作废
    if (st != CamEngine::Ready) { m_vfHist.clear(); m_histBins.clear(); }   // 2026-12-25：非 Ready 不保留过期的 EV 直方图
    if (st == CamEngine::Ready) {
        m_barDirty = true;   // r122-N8：按真实能力重排左栏（ND/对焦按需隐藏）
        if (((unsigned)m_adjMaskSnap & 7) != 7) { m_sat = m_contrast = m_bright = 0; m_adjOpen = false; camSend(m_cam, CamEngine::CmdSetImageAdjust, 0, 0, 0); }   // r122-N8：不支持调整 → 运行值归零并撤销可能已下发的旧值
        if (m_fg) captureKeys(true);   // v90：后台Ready也保留参数/ND/尺寸校正；只有键捕获要等回前台
        m_postLossRecovery = false;   // 相机已恢复 Ready → 本次 onLost 自愈窗口结束
        if (!m_readyLogged && startClock) { m_readyLogged = true; GLOG(QString("STARTUP camera ready (viewfinder %1) at %2 ms").arg(m_vfDirectSnap ? "DIRECT" : "bitmap").arg(startClock->elapsed())); }
        // 一次重放包含变焦，勿在 Ready 重复写相机。
        applyPhotoSettings();   // 审计修复：Opening/Capturing 中 setMode 被 openEngine 拒绝时，Ready 统一重放场景/参数
        if (m_ndAvailSnap != 0) { static const int ndv[3] = { 0x01, 0x02, 0x20 }; camSend(m_cam, CamEngine::CmdNdSet, ndv[m_nd]); }   // r122-N8：无 ND 不下发 808 私有接口
        if (!m_resChoice.isValid() || m_resAuto) { const QSize dr0 = resFor(); if (dr0.isValid() && (!m_resChoice.isValid() || dr0 != m_resChoice)) { m_resChoice = dr0; m_aspect = (dr0.width() > dr0.height() * 1.6) ? 1 : 0; saveSettings(); } }   // r18/r33：自动内存最后实际值；夜景自动可正确落5MP，下次首开直接用
#ifdef PCAM_TARGET_N8
        // r125-n8：存档 5–9MP 若不在 N8 实际枚举里（手改 ini/跨机）→ 用 real 默认档修正并写回
        if (m_resChoice.isValid() && !m_sizesSnap.isEmpty() && !m_sizesSnap.contains(m_resChoice)) {
            const QSize fix = resFor();
            if (fix.isValid()) {
                GLOG(QString("SIZE FIX: saved %1x%2 not in N8 sizes -> %3x%4").arg(m_resChoice.width()).arg(m_resChoice.height()).arg(fix.width()).arg(fix.height()));
                m_resChoice = fix;
                m_aspect = (m_resChoice.width() * 10 > m_resChoice.height() * 16) ? 1 : 0;
                saveSettings();
            }
        }
#endif

        // 尺寸自校正：首开时尺寸未知引擎会选最大档（38MP），此时按策略重选（LUT 开→5MP，否则自动≤12MP），避免「图片过大未套 LUT」
        {
            const QSize cs = m_capSizeSnap;
            const QSize want = resFor();
            if (cs.isValid() && want.isValid() && want != cs) {
                if (!m_resizeGaveUp) {          // 放弃后不再计数/刷日志；等尺寸匹配或用户手动选尺寸时复位再校
                    if (++m_resizeTries > 3) {   // 引擎持续返回异常尺寸：放弃校正，防止 open/close 死循环（放弃只记一次）
                        m_resizeGaveUp = true;
                        GLOG(QString("RESIZE: giving up after %1 tries (engine keeps %2x%3); suppress repeated resize attempts/log until rearmed").arg(m_resizeTries - 1).arg(cs.width()).arg(cs.height()));
                    } else {
                        GLOG(QString("RESIZE: engine picked %1x%2, re-opening with %3x%4").arg(cs.width()).arg(cs.height()).arg(want.width()).arg(want.height()));
                        // r20：同样不再先 closeEngines()（openEngine → m_cam->open 自带 teardown）
                        m_openPending = true; QTimer::singleShot(10, this, SLOT(openEngineDeferred()));   // v82：排定期间锁住起拍/AF
                        return;
                    }
                }
            } else { m_resizeTries = 0; m_resizeGaveUp = false; }
        }
        const bool vfPausedPage = (m_surf == SLut || m_surf == SSettings || m_surf == SDev || m_surf == SGallery || m_surf == SOpt);   // 用户明确：N8选项页保持灰色，不恢复实时预览
        if (vfPausedPage) camSend(m_cam, CamEngine::CmdSetVfPaused, true);   // 静态页/冲洗页重新暂停取景器
        else if (m_fg) camSend(m_cam, CamEngine::CmdSetVfPaused, false);   // 新相机Ready时若处于实时取景页，必须清掉可能遗留的暂停意图，否则一直显示“正在启动传感器…”（直到切页再回才恢复）
        QTimer::singleShot(800, this, SLOT(afRelock()));    // 引擎就绪后静默锁焦（自动模式提前对好焦）
        if (m_captureRetry == 1) {   // 2026-12-25：-18自动重开后，等afRelock起焦，Ready+1100ms自动重拍一次
            if (m_fg && m_surf == SMain) {
                GLOG("CAPTURE retry armed -> auto shoot 1100ms after camera Ready");
                m_retryT->start(1100);
            }
            else { m_captureRetry = 0; GLOG("CAPTURE retry canceled at Ready (not foreground/main)"); }
        }
    } else if (st == CamEngine::Failed && m_lastErrorSnap == QString::fromLatin1("camera taken by another app") && !m_postLossRecovery) {
        // 被其他 App 临时抢占相机：与基线 lever 无关，不消耗唯一降级机会；保留一次无降级重开恢复
        m_postLossRecovery = true;
        GLOG("CAMERA LOST: camera taken by another app -> retry open once without disabling baseline levers");
        QTimer::singleShot(600, this, SLOT(openEngine()));
    } else if (st == CamEngine::Failed && m_postLossRecovery) {
        // onLost 恢复重开也失败（或再次被抢）：本轮结束自愈，保持 lever 不降级，显示实际错误
        m_postLossRecovery = false;
        m_openSizeAfterReady = false;
        GLOG("CAMERA LOST recovery failed: " + m_lastErrorSnap + " (baseline levers preserved)");
        setMsg(U("错误: ") + m_lastErrorSnap);
        if (m_direct) GLOG("direct viewfinder was refused earlier in this run");
    } else if (st == CamEngine::Failed && !m_triedBaseline && m_baselineLeversOn) {
        m_triedBaseline = true;
        GLOG("FALLBACK: open failed with levers (" + m_lastErrorSnap + ") - retrying without orientation override / usage orientation / hint");
        m_baselineLeversOn = false; camSend(m_cam, CamEngine::CmdDisableBaselineLevers);
        QTimer::singleShot(600, this, SLOT(openEngine()));
    } else if (st == CamEngine::Failed) {
        m_openSizeAfterReady = false;
        setMsg(U("错误: ") + m_lastErrorSnap);
        if (m_direct) GLOG("direct viewfinder was refused earlier in this run");
    }
    if (st != CamEngine::Capturing && st != CamEngine::Ready) { m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_shootAfterAf = false; m_mfOn = false; m_afLightTmp = false; }   // 重开时 applyPhotoSettings 按 afLightDesired 重设灯
    dirtyAll();
    // v90fix：重开期间点过顶部尺寸条 → 等完整Ready（含尺寸自校正成功，自校正分支会提前return保留标志）后自动打开尺寸页
    if (st == CamEngine::Ready && m_openSizeAfterReady) {
        m_openSizeAfterReady = false;
        if (m_fg && m_surf == SMain && !m_devPending) { GLOG("OPTOPEN(6) deferred -> open on Ready"); openOpt(6); }
    }
}

void PCamWindow::onFrame(const QImage &frame)
{
    m_frameSnap = frame;   // v55：帧随信号带回，UI不再跨线程读相机对象
    ++m_framesSnap;        // v58
    if (m_cam) m_cam->frameConsumed();   // v64/v79：只触碰QAtomicInt的ack；加空指针保护
    if (m_optTrans) return;   // 2026-12-25：400ms 转场期间不触发取景刷新；用预渲染快照补间
    if (!m_firstPaintLogged) return;
    // Keep receiving/acknowledging frames. A cached transition already has its own paint tick.
    if (m_surf==SMain && m_ui.travel && m_slide.hold && !m_slide.image.isNull() && m_slide.pending) return;
    // 静态全屏页面（设置 / LUT 库）：取景帧继续来但不必逐帧重绘（省 CPU；LUT 列表滚动时尤其明显）
#ifdef PCAM_TARGET_N8
    if (m_surf != SMain) return;   // r123-N8：SOpt 保持灰色/暂停取景器（用户确认 N8 不用实时预览）
    {   // 2026-12-26 N8 诊断：记录主界面 onFrame 到达间隔（区分相机限速 vs 绘制耗时；每120帧一条，开销可忽略）
        static int s_n8vfN = 0; static qint64 s_n8vfT0 = 0, s_n8vfPrev = 0, s_n8vfMax = 0;
        const qint64 nowF = QDateTime::currentMSecsSinceEpoch();
        if (s_n8vfT0 == 0) { s_n8vfT0 = nowF; s_n8vfPrev = nowF; }
        else { const qint64 gap = nowF - s_n8vfPrev; if (gap > s_n8vfMax) s_n8vfMax = gap; s_n8vfPrev = nowF; }
        if (++s_n8vfN >= 120) {
            GLOG(QString("N8 VFUI frames=%1 avgGap=%2ms maxGap=%3ms").arg(s_n8vfN).arg((nowF - s_n8vfT0) / qMax(1, s_n8vfN - 1)).arg(s_n8vfMax));
            s_n8vfN = 0; s_n8vfT0 = 0; s_n8vfPrev = 0; s_n8vfMax = 0;
        }
    }
#else
    if (m_surf != SMain && m_surf != SOpt) return;
    if (m_surf == SOpt && (m_touchScr || m_optSnap || (m_kinSurf == 1 && m_kinT->isActive()))) return;
#endif
    update(vfRect());                       // bitmap viewfinder only: the viewfinder area, never the whole screen
}

// 高光柔和压缩（仅取景显示）：≤192 原样；192..255 线性压缩到 192..246。
// 808 的取景器白点常常直接硬裁剪成 255 的"死白块"（原生相机也一样，属硬件 VF 管线特性）；
// 这里对显示缓冲做轻微肩部压缩，让白色区域保留层次过渡 —— 只影响取景显示，成片不受影响。
static inline int hlSoft(int v)
{
    if (v <= 192) return v;
    if (v >= 255) return 246;
    return 192 + (v - 192) * 54 / 63;
}

// 在绘制时用最新帧预缩放（双线性整数定点）：比"每帧后台缩放"少一帧延迟、未绘制的帧不浪费 CPU
void PCamWindow::prescaleVf()
{
    const int fc = m_framesSnap;   // v58
    if (fc == m_scaledFrame && !m_vfDisp.isNull()) return;   // 同帧重复绘制不重复缩放
    m_scaledFrame = fc;
    const QImage &src = m_frameSnap;
    if (src.isNull()) { m_vfDisp = QImage(); return; }
    int w = 640, h = w * src.height() / qMax(1, src.width());
    if (h > 360) { h = 360; w = h * src.width() / qMax(1, src.height()); }
    w &= ~1; h &= ~1;
    const int sw = src.width(), sh = src.height();
#ifdef PCAM_TARGET_N8
    // 2026-12-26 N8性能：源与目标≤4px差（480×360，或636×358→640×360）时，直接最近邻展开到目标640×360，
    // 只做一次高光肩查表；不做4点双线性，也不把636×358交给QPainter缩放（目标与屏幕1:1 blit）。
    if (qAbs(sw - w) <= 4 && qAbs(sh - h) <= 4) {
        if (m_vfDisp.size() != QSize(w, h)) m_vfDisp = QImage(w, h, QImage::Format_RGB32);
        if (m_vfDisp.isNull()) { GLOG("VF prescale N8 allocation failed -> use source"); return; }
        static unsigned char gMap5f[32], gMap6f[64], gMap8f[256];
        static bool gMapFastReady = false;
        if (!gMapFastReady) {
            gMapFastReady = true;
            for (int v = 0; v < 32; v++) gMap5f[v] = (unsigned char)hlSoft((v * 255 + 15) / 31);
            for (int v = 0; v < 64; v++) gMap6f[v] = (unsigned char)hlSoft((v * 255 + 31) / 63);
            for (int v = 0; v < 256; v++) gMap8f[v] = (unsigned char)hlSoft(v);
        }
        static int gXn[640], gYn[360]; static int gNsw = -1, gNsh = -1, gNw = -1, gNh = -1;
        if (gNsw != sw || gNsh != sh || gNw != w || gNh != h) {
            gNsw = sw; gNsh = sh; gNw = w; gNh = h;
            for (int x = 0; x < w; x++) gXn[x] = qMin(sw - 1, x * sw / w);
            for (int y = 0; y < h; y++) gYn[y] = qMin(sh - 1, y * sh / h);
        }
        if (src.format() == QImage::Format_RGB16) {
            for (int y = 0; y < h; y++) {
                const ushort *sln = (const ushort *)src.constScanLine(gYn[y]);
                QRgb *dln = (QRgb *)m_vfDisp.scanLine(y);
                for (int x = 0; x < w; x++) { const ushort v = sln[gXn[x]]; dln[x] = qRgb(gMap5f[(v >> 11) & 31], gMap6f[(v >> 5) & 63], gMap5f[v & 31]); }
            }
        } else {
            for (int y = 0; y < h; y++) {
                const QRgb *sln = (const QRgb *)src.constScanLine(gYn[y]);
                QRgb *dln = (QRgb *)m_vfDisp.scanLine(y);
                for (int x = 0; x < w; x++) { const QRgb c = sln[gXn[x]]; dln[x] = qRgb(gMap8f[qRed(c)], gMap8f[qGreen(c)], gMap8f[qBlue(c)]); }
            }
        }
        return;
    }
#endif
    // 2026-12-25 回退：恢复08:02的预缩放/高光肩处理（1:1快路径改变观感，先回退保画质）。
    if (m_vfDisp.size() != QSize(w, h)) m_vfDisp = QImage(w, h, QImage::Format_RGB32);
    if (m_vfDisp.isNull()) {
        static bool warned = false;
        if (!warned) { warned = true; GLOG("VF prescale allocation failed -> use source"); }
        return;
    }
    const int sw1 = sw - 1, sh1 = sh - 1;
    // 采样因子预计算（尺寸稳定，一次计算）
    static int gXp[640], gXf[640], gXq[640], gYp[360], gYf[360], gYq[360];
    static int gXnf[640], gYnf[360];
    static unsigned char gMap5[32], gMap6[64], gMap8[256];
    static bool gMapReady = false;
    static QSize gKey;
    static int gSw = -1, gSh = -1;
    if (!gMapReady) { gMapReady = true; for (int v = 0; v < 32; v++) gMap5[v] = (unsigned char)hlSoft((v * 255 + 15) / 31); for (int v = 0; v < 64; v++) gMap6[v] = (unsigned char)hlSoft((v * 255 + 31) / 63); for (int v = 0; v < 256; v++) gMap8[v] = (unsigned char)hlSoft(v); }
    // r25：缓存键必须带「源帧尺寸」！4000x2248 的取景帧是 636x358，缩放到 640x360 时与 640x360 源的 dest 尺寸相同，
    // 旧代码只比 dest(w,h) → 采样表残留 640x360 源的表 → sx 最大 639 > 635、sy 359 > 357 → 越界读 → 偶发闪退。
    if (gKey != QSize(w, h) || gSw != sw || gSh != sh) {
        gKey = QSize(w, h); gSw = sw; gSh = sh;
        for (int x = 0; x < w; x++) { const int f = x * sw * 256 / w; gXp[x] = f >> 8; gXf[x] = f & 255; gXnf[x] = 256 - gXf[x]; gXq[x] = qMin(gXp[x] + 1, sw1); }
        for (int y = 0; y < h; y++) { const int f = y * sh * 256 / h; gYp[y] = f >> 8; gYf[y] = f & 255; gYnf[y] = 256 - gYf[y]; gYq[y] = qMin(gYp[y] + 1, sh1); }
    }
    const QImage::Format f = src.format();
    const bool rgb16 = (f == QImage::Format_RGB16);
    for (int y = 0; y < h; y++) {
        const int sy = gYp[y], fy = gYf[y], sy2 = gYq[y], nfy = gYnf[y];
        QRgb *dln = (QRgb *)m_vfDisp.scanLine(y);
        if (rgb16) {
            const ushort *r1 = (const ushort *)src.scanLine(sy);
            const ushort *r2 = (const ushort *)src.scanLine(sy2);
            for (int x = 0; x < w; x++) {
                const int sx = gXp[x], fx = gXf[x], sx2 = gXq[x], nfx = gXnf[x];
                const ushort a = r1[sx], b = r1[sx2], c = r2[sx], dd = r2[sx2];
                const int ar = (a >> 11) & 31, br = (b >> 11) & 31, cr = (c >> 11) & 31, dr = (dd >> 11) & 31;
                const int ag = (a >> 5) & 63, bg = (b >> 5) & 63, cg = (c >> 5) & 63, dg = (dd >> 5) & 63;
                const int ab = a & 31, bb = b & 31, cb = c & 31, db = dd & 31;
                const int rr16 = ((ar * nfx + br * fx) * nfy + (cr * nfx + dr * fx) * fy) >> 16;
                const int gg16 = ((ag * nfx + bg * fx) * nfy + (cg * nfx + dg * fx) * fy) >> 16;
                const int bb16 = ((ab * nfx + bb * fx) * nfy + (cb * nfx + db * fx) * fy) >> 16;
                dln[x] = qRgb(gMap5[rr16], gMap6[gg16], gMap5[bb16]);   // 预表：5/6位→8位+高光肩，去掉每像素3次除法和hlSoft
            }
        } else {
            const QRgb *r1 = (const QRgb *)src.scanLine(sy);
            const QRgb *r2 = (const QRgb *)src.scanLine(sy2);
            for (int x = 0; x < w; x++) {
                const int sx = gXp[x], fx = gXf[x], sx2 = gXq[x], nfx = gXnf[x];
                const QRgb a = r1[sx], b = r1[sx2], c = r2[sx], dd = r2[sx2];
                const int r = ((qRed(a) * nfx + qRed(b) * fx) * nfy + (qRed(c) * nfx + qRed(dd) * fx) * fy) >> 16;
                const int g = ((qGreen(a) * nfx + qGreen(b) * fx) * nfy + (qGreen(c) * nfx + qGreen(dd) * fx) * fy) >> 16;
                const int bl = ((qBlue(a) * nfx + qBlue(b) * fx) * nfy + (qBlue(c) * nfx + qBlue(dd) * fx) * fy) >> 16;
                dln[x] = qRgb(gMap8[r], gMap8[g], gMap8[bl]);
            }
        }
    }
}

void PCamWindow::captureKeys(bool on)
{
#ifndef Q_OS_SYMBIAN
    m_keys = on;
#else
    CCoeEnv *env = CCoeEnv::Static();
    if (!env) return;
    RWindowGroup &g = env->RootWin();
    if (on && !m_keys) {
        m_keyH[0] = g.CaptureKeyUpAndDowns(EStdKeyDevice7, 0, 0, 1);
        m_keyH[1] = g.CaptureKeyUpAndDowns(EStdKeyApplication1E, 0, 0, 1);
        m_keyH[2] = g.CaptureKey(EKeyDevice7, 0, 0, 1);
        m_keyH[3] = g.CaptureKey(EKeyApplication1E, 0, 0, 1);
#ifndef PCAM_TARGET_N8
        // 808 下方三键最左是绿色呼叫/拨号键：Belle 实体键表里它报 EStdKeyYes(0xc4)/EKeyYes（与 E6 等一致），
        // 不是 EStdKeyDial(0xa1)。两者都注册（0xa1 兼容旧固件），优先级从 1 提到 1000 防系统拨号键抢先。
        // N8 下方只有1个系统菜单键(0xb4)且无AF，不做此映射。
        m_keyH[4] = g.CaptureKeyUpAndDowns(EStdKeyYes, 0, 0, 1000);
        m_keyH[5] = g.CaptureKey(EKeyYes, 0, 0, 1000);
        m_keyH[6] = g.CaptureKeyUpAndDowns(EStdKeyDial, 0, 0, 1000);
        m_keyH[7] = g.CaptureKey(EKeyDial, 0, 0, 1000);
        GLOG(QString("KEYCAP dial yes updown=%1 key=%2 dial updown=%3 key=%4 prio=1000").arg(m_keyH[4]).arg(m_keyH[5]).arg(m_keyH[6]).arg(m_keyH[7]));
#endif
        m_keys = true;
    } else if (!on && m_keys) {
        if (m_keyH[0] >= 0) g.CancelCaptureKeyUpAndDowns(m_keyH[0]);
        if (m_keyH[1] >= 0) g.CancelCaptureKeyUpAndDowns(m_keyH[1]);
        if (m_keyH[2] >= 0) g.CancelCaptureKey(m_keyH[2]);
        if (m_keyH[3] >= 0) g.CancelCaptureKey(m_keyH[3]);
#ifndef PCAM_TARGET_N8
        if (m_keyH[4] >= 0) g.CancelCaptureKeyUpAndDowns(m_keyH[4]);
        if (m_keyH[5] >= 0) g.CancelCaptureKey(m_keyH[5]);
        if (m_keyH[6] >= 0) g.CancelCaptureKeyUpAndDowns(m_keyH[6]);
        if (m_keyH[7] >= 0) g.CancelCaptureKey(m_keyH[7]);
#endif
        m_keys = false;
    }
#endif
}

static qint64 s_galTapT = 0;  // 素材库全屏双击计时（pinch/pan 一发生就清）
static QPoint s_galTapPt;

void PCamWindow::setForeground(bool fg)
{
    if (fg == m_fg) return;
    m_fg = fg;
    if (!fg && m_galleryIndex) m_galleryIndex->requestStop();
    if (!fg) m_retrySource.clear(); // A quick return to foreground must not re-arm an old shutter.
    if (!fg) {
        m_panelTapTimer->stop(); m_panelContact=PanelContact(); m_panelDownUntil=0;
        m_listTapTimer->stop();
        if (m_surf==SLut || (m_surf==SGallery && m_galView<0)) {
            m_gridGesture=GridGesture(); m_gridPointer=GridPointer(); s_galTapT=0;
            m_touchScrolledList=m_touchScr=m_drag=false;
            m_pickNeedTouchBegin=m_pickNeedMousePress=true;
        }
        m_ui.touch=m_ui.mouse=false; m_ui.touchOffset=m_ui.mouseOffset=QPoint(); stopUiSlide();
        // Foreground loss may be the final release of a failed zoom gesture.
        if (!m_zoomInFlight && m_zoomCorrection>=0 && m_maxZoomSnap*m_zoomStep/100==m_zoomSentZoom)
            m_zoomStep=m_zoomCorrection;
        m_zoomCorrection=-1;
    }
    if (m_lq.pending()) {
        if (!fg) cancelLutQuick(true);   // 取消未提交的保存、择图或返回意图
        else if (m_surf == SLut) { m_lq.age.start(); launchLutQuick(); }
        else cancelLutQuick();
    }
    if (!fg && m_surf == SDev) { m_waitFrame.image=QImage(); clearDevZoom(); }
    GLOG(QString("FOREGROUND %1").arg(fg));
    if (!fg && m_optTrans) finishOptTransition();   // 2026-12-25：切后台立即结束选项页转场
    if (fg && m_fgCloseT && m_fgCloseT->isActive()) { m_fgCloseT->stop(); GLOG("FG1 within 800ms grace -> cancel deferred close; keep camera alive (no sensor reload)"); }
#ifdef Q_OS_SYMBIAN
    TInt fgDisp = -1, fgBack = -1, fgBright = -1, fgAuto = -999, fgGu = -999, fgInact = -1;
    TInt fgDispErr = HAL::Get(HALData::EDisplayState, fgDisp);
    TInt fgBackErr = HAL::Get(HALData::EBacklightState, fgBack);
    TInt fgBrightErr = HAL::Get(HALData::EDisplayBrightness, fgBright);
    TInt fgAutoErr = RProperty::Get(TUid::Uid(0x101F8767), 0x00000501, fgAuto);   // KCoreAppUIsAutolockStatus
    TInt fgGuErr = RProperty::Get(TUid::Uid(0x101F8767), 0x00000102, fgGu);       // KCoreAppUIsDisableKeyguard
    fgInact = (TInt)User::InactivityTime().Int();
    GLOG(QString("FG%1 screen disp=%2(err%3) backlight=%4(err%5) bright=%6(err%7) autolock=%8(err%9) keyguardDisable=%10(err%11) inactSec=%12").arg(fg ? 1 : 0).arg(fgDisp).arg(fgDispErr).arg(fgBack).arg(fgBackErr).arg(fgBright).arg(fgBrightErr).arg(fgAuto).arg(fgAutoErr).arg(fgGu).arg(fgGuErr).arg(fgInact));   // 2026-12-23：失焦瞬间是熄屏/自动锁/亮屏被抢焦点，用状态区分
#endif
    if (!fg) GLOG(QString("FG0 detail surf=%1 pressId=%2 nr=%3 finalizing=%4 nrAgeMs=%5 boost=%6 boostTimer=%7").arg((int)m_surf).arg(m_pressId).arg(m_nr).arg(m_devFinalizing ? 1 : 0).arg(m_nrTick.isValid() ? (qint64)m_nrTick.elapsed() : -1).arg(m_screenBoost ? 1 : 0).arg(m_boostT && m_boostT->isActive() ? 1 : 0));   // 2026-12-23：黑屏/锁屏诊断（锁屏键误触 vs 自动锁）
    applyScreenBoost();                              // r20：切后台恢复原亮度/停防熄屏，回前台重新生效
    if (!fg) {
        if (!m_galPendingDel.isEmpty()) {
            m_galPendingDel.clear();
            setMsg(U("删除失败，请稍后重试"));
            GLOG("GAL pending delete canceled on FG0");
        }
        // ADJ: interrupted gesture. Restore the last committed value before any pending settings flush.
        if (m_adjOpen && m_pressId>=21 && m_pressId<=23) {
            if (m_pressId==21) m_sat=m_scroll0;
            else if (m_pressId==22) m_contrast=m_scroll0;
            else m_bright=m_scroll0;
            m_adjPaintT->stop();
            m_adjResetTap=false;
        }
        flushPendingSave();          // 2026-12-25：退后台前落盘延迟保存的设置
        m_countT->stop(); m_count = 0;
#ifdef Q_OS_SYMBIAN
        if (m_galPhys) m_galPhys->StopPhysics();   // 后台停官方平移物理
#endif
        m_cancelT->stop(); m_devCancel = false; m_devConfirmWait = false;   // 2026-12-24：后台同时清除确认等待，防final完成照旧执行原确认
        if (m_pressId == 31 || m_pressId == 32) {   // U3 审计修复：即使值被边界夹紧/回到原值，FG0 也恢复按下前生效档位
            const bool nrChanged = (m_nr != m_nrAtPress);
            m_nr = m_devNrZeroAtPress ? m_nrBeforeZeroSwipe : m_nrAtPress;   // 2026-12-25：从0档视图起手时 m_nrAtPress=0；FG0回滚要回原调整档
            m_devNrZeroActive = m_devNrZeroAtPress; m_nrPaintT->stop();
            GLOG(QString("NR swipe rollback on foreground loss -> %1 changed=%2 restore zeroActive=%3").arg(m_nr).arg(nrChanged ? 1 : 0).arg(m_devNrZeroActive ? 1 : 0));
        }
        m_pressId = 0; m_drag = false; m_zoomUi = false; m_zoomSwPending = false; m_zoomSwApp = false; m_zoomT->stop();   // r85：切后台 → 清触摸/变焦瞬时状态（release 可能收不到）
        m_devLastTapT = 0;                             // r102：切后台 → 清双击首击（手势可能被系统打断）；保留m_nr实际档位与上次档恢复缓存，回前台仍可双击恢复
        m_mfOn = false; m_shootAfterAf = false; m_halfDown = false;
        cancelPendingRetry();
        // 审计修复：FG0前先取消在飞 AF 并恢复超焦兜底焦段/辅助灯；否则宽限内回前台会复用旧 AF，N8 硬件焦段停留 0x02/0x20
        if (m_af == 1 || m_afRetargetPending) camSend(m_cam, CamEngine::CmdCancelAf);
        if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
        if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }
        m_af = 0; m_afRetry = 0; m_afShotPending = false; m_afRetargetPending = false; m_afFallback = false; m_afFallbackOk = false;   // FG0清AF在飞状态，避免后台丢弃结果后m_af永为1
        m_openSizeAfterReady = false;   // v90fix：切后台取消延迟打开的尺寸页
        m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0;   // r101：切后台 → 停 UI 定时器（m_anim 33ms 全屏刷新/相册解码/LUT 构建等别在后台烧 CPU）
        m_pickTouchHeld = false;   // 系统可能没有送出 TouchEnd，回前台后允许新的鼠标按下。
        m_optSnap = false; m_touchScr = false; m_galPinching = false; m_galReanchor = false; m_touchScrolledList = false; m_touchTapHandled = false; m_afShotPending = false;   // 手势可能被系统打断，回前台后第一下仍可响应：别让 onFrame 的滚轮暂停标志/余指重锚卡到回前台
        m_anim->stop(); m_galT->stop(); m_lutBuildT->stop(); m_lutWarmT->stop(); m_lutMarqT->stop(); if (m_lutPickHiT) m_lutPickHiT->stop();   // beta：后台停竖图预览高清线程轮询（线程结束回前台再收）
        if (m_surf == SLut && !m_lutPickSaving) {
            // U28：后台暂停 LUT 择图预览工作（不触碰保存任务；保存中的 prep/final/hi 全部保持原样）
            const bool hadHi = (m_lutPickHiDec != 0 || !m_lutPickHiPendingPath.isEmpty());
            if (m_lutPickPrepDebounceT) m_lutPickPrepDebounceT->stop();
            cancelLutPickHiRes();
            // 审计修复：已 ready 的完整 .pickprep 是可用结果，FG0 不再删除逼 FG1 重算；只取消在途 prep
            const bool canceledPrep = !m_lutPickPrepReady;
            if (canceledPrep) cancelLutPickPrep();
            if (hadHi) m_lutPickHiBgPaused = true;
            GLOG(QString("FG0 LUT pick bg pause: hiWasActive=%1 paused=%2 prepCanceled=%3").arg(hadHi ? 1 : 0).arg(m_lutPickHiBgPaused ? 1 : 0).arg(canceledPrep ? 1 : 0));
        } else if (m_surf == SLut && m_lutPickSaving) {
            GLOG("FG0 LUT pick save in progress -> keep save/prep/final untouched (watchdog remains active)");
        }
        if (m_surf == SLut && !m_lutPickSaving && m_lutPickHiT) m_lutPickHiT->stop();   // U28：后台不轮询，FG1 再启动回收/续跑
        m_resumeT->stop(); m_relockT->stop();
        if (m_devFinalT->isActive()) { m_devFinalT->stop(); m_devFinalBgPending = true; GLOG("BG final deferred (timer stopped in background)"); }   // 后台停止定稿延时timer，回前台再补排，禁止1Hz自续
        if (m_camState == CamEngine::Capturing || m_captureCmdPending) {
            // 拍摄在途保护：不能在固件还没给出照片缓冲/CapWriter 还没结束时关相机（会取消固件拍照或丢写盘成功回调）。
            // 前后台失焦只是延迟关相机，等 onCaptured 终态再安全收尾；若期间回前台则让本次拍摄按正常流程继续。
            m_closeAfterCapturePending = true;
            GLOG(QString("FOREGROUND LOST during capture (state=%1 cmdPending=%2) -> defer close until captured terminal").arg((int)m_camState).arg(m_captureCmdPending ? 1 : 0));
        } else if (m_fgCloseT) {
            m_fgCloseT->start();   // 800ms宽限：系统悬浮按钮/解锁界面造成短暂FG抖动时不关相机，FG1回来即取消
            GLOG(QString("FG close deferred 800ms grace (camState=%1) - avoid closing sensor on transient focus flaps").arg((int)m_camState));
        } else {
            closeEngines();
        }
        if (m_lutPrevValid && !m_lutPickSnapValid && !m_lutPickSaving) {
            if (m_lutNativeChosen && !m_lutOn) {   // 原生按钮主动选择：切后台保持原生且保留循环切换记忆，回前台仍可点原生切回旧LUT
                GLOG("FG0: keep user-chosen native + toggle memory");
            } else {   // 双击原片临时对比：FG0前恢复之前LUT
                m_lut = m_lutPrev; m_lutOn = true; m_lutSel = m_lutPrevSel; m_lutPath = m_lutPrevPath; m_lutGraded = m_lutPrevGraded;
                m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear();
                GLOG("FG0: restored previous LUT from native temp toggle before saveSettings");
            }
        }
        saveSettings();
    } else {
        if (!m_bgCaptureError.isEmpty()) {
            setMsg(m_bgCaptureError);
            m_bgCaptureError.clear();
            GLOG("BG_CAPTURE error replayed on foreground");
        }
        if (m_camState == CamEngine::Ready) captureKeys(true);   // v90：若重建在后台到Ready，回前台补键捕获
        if (m_surf == SDev && (m_devBusy || m_devConfirmWait || m_devFade)) m_anim->start();   // r101：回前台恢复必要的动画
        if (m_surf == SDev) {   // 2026-12-23：锁屏/切后台回来重算当前档即时预览，保证显示与m_nr一致（0档视图保留0档不重算）
            const bool needNr = m_nr != 0 && !m_devNrZeroActive && !m_devGraded0.isNull();
            if (needNr) {
                QImage pv = m_devGraded0; const int fw0 = previewDisplayWidth(m_devPath);
                const bool ok = nrApplyNoAbort(pv, m_nr, fw0, m_jpegQ, nrSeedFor(m_devPath, m_nr), m_grainEnabled);
                if (ok) { m_devGraded = pv; GLOG(QString("FG1 restore NR %1 preview from cached 0-level ok=1").arg(m_nr)); }
                else GLOG(QString("FG1 restore NR %1 preview FAILED (kept previous preview)").arg(m_nr));
            }
            GLOG(QString("FG1 dev state nr=%1 zeroActive=%2 gradedNull=%3 showLut=%4 restoreNr=%5").arg(m_nr).arg(m_devNrZeroActive ? 1 : 0).arg(m_devGraded.isNull() ? 1 : 0).arg(m_devShowLut ? 1 : 0).arg(needNr ? 1 : 0));
        }
        m_railDirty = true; m_railLatestNeedScan = true;   // 回前台时再刷新一次最新照片缩略图（不再用每10秒扫目录，避免取景卡顿）
        // USB 大容量储存/切后台会打断 MdaAudio 会话；回前台必须重建 player，不能沿用 ok=true 的旧对象。
        if (g_focusTone) g_focusTone->reset();
        if (g_tone) g_tone->reset();
        if (m_surf == SGallery) m_galT->start();
        else if (m_galHiDec || m_galDec || m_thumbDec) m_galT->start();   // v43：回前台回收刚离开时仍在结束的解码线程
            if (m_surf == SGallery && m_galScanPending) QTimer::singleShot(0, this, SLOT(finishGalleryOpen()));   // v38：失焦时丢掉的一次性扫描在回前台恢复
        if (m_surf == SLut) m_lutBuildT->start();
        if (m_surf == SLut && m_lutPickHiBgPaused && !m_lutPickSaving && !m_lutPickPath.isEmpty()) {
            // U28：回前台恢复 LUT 择图高清预览底图（先回收仍在结束的旧解码，再续目标）；随后仍按去抖重新预执行。
            m_lutPickHiBgPaused = false;
            if (!m_lutPickHiDec) startLutPickHiRes(m_lutPickPath, -1);
            else {
                m_lutPickHiPendingPath = m_lutPickPath; m_lutPickHiPendingIdx = -1;
                if (m_lutPickHiT && !m_lutPickHiT->isActive()) m_lutPickHiT->start();
            }
            GLOG("FG1 resume LUT pick hi-res base decode");
        } else if (m_surf != SLut || m_lutPickSaving) {
            m_lutPickHiBgPaused = false;
        }
        if (m_lutPickHiT && (m_lutPickHiDec || !m_lutPickHiPendingPath.isEmpty())) m_lutPickHiT->start();   // beta：回前台继续收竖图LUT预览底图
        if (m_surf == SLut && !m_lutPickPath.isEmpty() && m_lutOn && m_lut.isValid() && !m_lutPickSaving) scheduleLutPickPrep();   // 2026-12-23：回前台后重新静置计时（不立即抢UI）
        m_lutWarmT->start();
        if (m_devFinalBgPending) {   // 后台到点的定稿延后：仅当前台、冲洗页、文件就绪、无busy/等待/在途定稿/已有成片时补排一次
            m_devFinalBgPending = false;
            const bool canSubmit = m_surf == SDev && m_fg && m_devFileReady && !m_devBusy && !m_devConfirmWait && !m_devFinalizing && m_devOut.isEmpty();
            if (canSubmit) { GLOG("BG final deferred -> reschedule on foreground"); m_devFinalT->start(650); }
            else { m_devConfirmAfterBg = false; GLOG(QString("BG final pending cleared (not eligible) surf=%1 fileReady=%2 busy=%3 wait=%4 fin=%5 out=%6").arg((int)m_surf).arg(m_devFileReady ? 1 : 0).arg(m_devBusy ? 1 : 0).arg(m_devConfirmWait ? 1 : 0).arg(m_devFinalizing ? 1 : 0).arg(m_devOut.isEmpty() ? 0 : 1)); }
        }
        if (m_closeAfterCapturePending) {
            m_closeAfterCapturePending = false;
            GLOG("FOREGROUND back during in-flight capture -> cancel deferred close; let captured finish normally");
        } else if (m_camState == CamEngine::Capturing || m_captureCmdPending) {
            GLOG("FOREGROUND back while capture in flight -> no openEngine/reopen, wait captured/Ready");
        } else {
            QTimer::singleShot(250, this, SLOT(openEngine()));
            m_resumeT->start();   // 回前台补恢复取景：后台/切页窗口里的 resumeVf() 可能因 !m_fg 早退且无人重排，导致 m_vfPaused 遗留为 true，重开相机也不出帧
        }
        // A pose reported while locked may already be obsolete. Let queued sensor events
        // replace it after foreground work, without delaying normal rotations or input.
        if (m_ui.requested!=m_ui.pose && !m_ui.scheduled) {
            if (m_ui.mode==0) {
                m_ui.scheduled=true;
                GLOG(QString("UI wake pose=%1 pending=%2").arg(m_ui.pose).arg(m_ui.requested));
                QTimer::singleShot(48, this, SLOT(applyUiPose()));
            } else requestUiPose(m_ui.sensor);
        }
    }
}

void PCamWindow::onFgCloseTimeout()
{
    if (m_fg) return;   // FG1已恢复（正常应已stop）
    if (m_camState == CamEngine::Capturing || m_captureCmdPending) { m_closeAfterCapturePending = true; GLOG("FG close grace expired during capture -> defer until captured terminal"); return; }
    GLOG(QString("FG close grace expired -> closeEngines (camState=%1)").arg((int)m_camState));
    closeEngines();
}

void PCamWindow::onTick()
{
    // 日志线程会在首条入队后 200ms 内主动刷尾段，UI 的周期回调不再等待磁盘。
    if (m_fg && m_surf == SSettings) update(QRect(362, 50, 278, 310));
    static int hb = 0;
    if (++hb % 3 == 0) {                             // r21：每 ~30s 一条心跳（崩溃后最后一条心跳即线索）
        TInt ramFree = -1;
        HAL::Get(HALData::EMemoryRAMFree, ramFree);   // v44：文字渲染失效时区分是否低内存
        const int fh = QFontMetrics(fnt(13, true)).height();   // v44：字体引擎活着的旁证
        GLOG(QString("HB surf=%1 cam=%2 af=%3 devBusy=%4 fg=%5 shots=%6 t=%7ms ramFree=%8 fontH=%9")
             .arg((int)m_surf).arg((int)m_camState).arg(m_af).arg(m_devBusy ? 1 : 0).arg(m_fg ? 1 : 0).arg(m_shots)
             .arg(startClock ? startClock->elapsed() : -1).arg((int)ramFree).arg(fh));
    }
}

void PCamWindow::setMsg(const QString &s) { m_msg = s; m_msgT->start(); update(vfRect()); }
void PCamWindow::msgClear() { m_msg.clear(); update(vfRect()); }

// ================================================================ shooting
void PCamWindow::shutter()
{
    if (m_surf != SMain) return;                       // 仅主界面可拍摄（二级页面/冲洗界面按键无效）
    if (m_count > 0) { m_countT->stop(); m_count = 0; setMsg(U("已取消定时")); update(vfRect()); return; }
    if (m_camState != CamEngine::Ready || m_devBusy || m_devPending || m_openPending || m_captureCmdPending) return;   // 冲洗/待进冲洗/打开切换/拍摄在途期间禁止重入
    cancelPendingRetry();
    if (storageBlocked()) { GLOG("SHOT BLOCKED: storage occupied by other device"); setMsg(U("储存正在其他设备占用")); update(vfRect()); return; }   // r31：USB大容量存储占用时直接禁拍
    if (m_timer > 0) {
        m_count = m_timer; m_countT->start();
        m_shootAfterAf = false;              // 倒计时期间完成的对焦不触发拍摄（到点由 shootNow 统一拍）
        m_afRetry = 0;
        // 延时等待过程中自动对焦：倒计时开始立即发起 AF，等完若还在对焦则拍时静默等待完成
        if (m_af != 1) startAf(m_afPt.isNull() ? vfRect().center() : m_afPt);
        update(vfRect()); return;
    }
    shootNow();
}

void PCamWindow::onCountdown()
{
    if (--m_count <= 0) { m_countT->stop(); m_count = 0; shootNow(); }
    update(vfRect());
}

void PCamWindow::shootNow()
{
    // 冲洗界面读秒删除与新拍摄互斥：立即终止读秒，防止倒计时回调误删新照片
    if (m_surf != SMain) return;   // r85：非主界面不拍（选项页/设置页里的倒计时残留不会被误触发）
    if (m_openPending || m_captureCmdPending) return;   // v74：异步open/capture在途，不重复起拍
    if (m_camState != CamEngine::Ready || m_devBusy || m_devPending) {
        // v38 稳定性：倒计时结束可能恰逢相机 Failed/Capturing；旧代码会在这里置 m_shootAfterAf 后
        // startAf 静默 return，承诺悬挂到恢复 Ready 又被 afRelock 清掉 → 快门凭空丢失。
        m_countT->stop(); m_count = 0; m_shootAfterAf = false; m_afShotPending = false;
        GLOG(QString("SHOOT ABORTED: camera not ready state=%1 devBusy=%2 devPending=%3").arg((int)m_camState).arg(m_devBusy ? 1 : 0).arg(m_devPending ? 1 : 0));
        setMsg(U("相机未就绪，已取消拍摄")); update(vfRect());
        return;
    }
    if (m_devCancel) { m_cancelT->stop(); m_devCancel = false; }
    if (storageBlocked()) { m_shootAfterAf = false; setMsg(U("储存正在其他设备占用")); update(vfRect()); return; }   // r31
    m_afRetry = 0;
    if (!m_hasAfSnap != 0) { captureOne(); return; }   // r122-N8：无 AF 能力 → 直接拍
    if (m_mfOn) { m_shootAfterAf = true; return; }   // r85：焦点扫描进行中 → 等扫完再拍，别用扫描途中的中间焦距拍照
    if (m_af == 3) { captureOne(); return; }                        // r44：上次对焦已失败 → 直接拍（不再重跑阶梯「拉风箱抽搐」）
    if (m_af == 2) { captureOne(); return; }                        // 已锁定：零对焦直接拍（对焦锁保持到下次场景变化）
    if (m_af == 1) { m_shootAfterAf = true; return; }               // 静默对焦进行中：等待完成直接拍，绝不打断重启拉风箱
    if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }   // 快门触发对焦：触摸对焦的临时亮灯结束（夜景常开则保持）
    m_shootAfterAf = true;
    startAf(m_afPt.isNull() ? vfRect().center() : m_afPt, true);
}

void PCamWindow::captureOne()
{
    m_afShotPending = false;
    if (m_openPending || m_captureCmdPending) return;   // v74：已有open/capture在途
    // v3 修复：若在「红框等待重试」的 150ms 内按快门，会走 shootNow 的 m_af==3 直拍；此处先把仍亮的 AF 临时灯关掉
    if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }
    if (m_mfOn) { m_mfOn = false; GLOG("MF sweep cancelled by capture"); }   // r44
    if (storageBlocked()) { m_shootAfterAf = false; setMsg(U("储存正在其他设备占用")); update(vfRect()); return; }   // r31：占用中禁拍（含 AF 完成时刚好被 USB 占用的情形）
    // ---- 存储盘选择：储存卡(默认 F:)优先；卡满/不可写 → 提示并自动回退 E:；无卡 → E:；E: 也满 → 提示且不拍 ----
    const qint64 kMinFree = 20LL * 1024 * 1024;            // 预留余量：8MP 原片 + LUT 成片约需 ≤20MB
    const QString eRoot = HP("E:/DCIM/Pcam");
    const QString cardRoot = m_sdDrive + QString(":/DCIM/Pcam");
    QString dir = eRoot;
    bool cardFallback = false;
    const qint64 sdFree = m_saveLoc == 1 ? -1 : sdFreeBytes();
    if (m_saveLoc == 1) {                                 // v13：固定手机内存
        dir = eRoot;
    } else if (m_saveLoc == 2) {                           // v13：固定储存卡
        if (sdFree < 0) { setMsg(U("未检测到储存卡，请插入或改用自动/手机内存")); return; }
        if (sdFree < kMinFree || !QDir().mkpath(cardRoot)) { setMsg(U("储存卡已满或不可写！")); return; }
        dir = cardRoot;
    } else if (sdFree >= 0) {                              // 自动：卡片优先
        if (sdFree < kMinFree) cardFallback = true;
        else if (!QDir().mkpath(cardRoot)) cardFallback = true;
        else dir = cardRoot;
    }
    if (dir == eRoot) {
        const qint64 eFree = camFreeBytes('E');
        if (eFree < 0 || eFree < kMinFree || !QDir().mkpath(eRoot)) {
            GLOG(QString("STORE E unavailable free=%1").arg(eFree));
            setMsg(eFree >= 0 && eFree < kMinFree ? U("内存已满！请及时清理！")
                   : U("手机内存不可用，请检查 E 盘"));
            return;
        }
        if (cardFallback) setMsg(U("SD卡已满！请及时清理！已选E盘储存！"));
    }
    GLOG(QString("STORE dir=%1 (sdFree=%2 fallback=%3 saveLoc=%4)").arg(dir).arg((qint64)sdFree).arg(cardFallback ? 1 : 0).arg(m_saveLoc));

    const QString peer = dir != eRoot ? eRoot : (m_sdDrive.isEmpty() ? QString() : cardRoot);
    PcamShotNames names(dir,peer);
    const QString path = names.raw(m_fileNo);
    if (path.isEmpty()) {
        GLOG(QString("CAPTURE refused name error=%1").arg(names.error()));
        setMsg(names.error() ? U("存储不可用，请检查存储位置") : U("文件号已满！请清理照片"));
        return;
    }
    GLOG(QString("CAPTURE %1 af=%2 range=0x%3").arg(path).arg(m_af == 2 ? "locked" : (m_af == 3 ? "FAILED" : (m_af == 1 ? "running" : "none"))).arg(m_focus, 0, 16));
    const int shotO = m_orient ? m_orient->orientation() : 1;
    if (m_orient) GLOG(QString("SHOT ORIENT exif=%1 angle=%2 raw=%3,%4,%5").arg(shotO).arg(m_orient->angle()).arg(m_orient->rawX()).arg(m_orient->rawY()).arg(m_orient->rawZ()));
    if (m_camState != CamEngine::Ready) { GLOG("capture refused"); return; }
    const bool lutWillApply = m_lutOn && m_lut.isValid() && lutApplies();
    QString capOutPath;
    if (lutWillApply) {   // 第二轮：发送快门命令前就确认能拿到唯一成片名，避免拍完才发现无输出名
        capOutPath = names.output(path);
        if (capOutPath.isEmpty()) { GLOG("CAPTURE refused: no unique LUT output name"); setMsg(U("保存失败：没有可用文件名")); return; }
    }
    if (m_captureRetry == 1) { m_captureRetry = 0; GLOG("CAPTURE retry superseded by a new capture"); }   // 用户手动新拍 → 取消已排自动重拍；自动重拍时此处为2不会自清
    m_retrySource = (m_captureRetry==0 && m_fg && m_surf==SMain) ? path : QString();
    m_captureCmdPending = true;   // v74：先锁再发
    camSend(m_cam, CamEngine::CmdCapture, shotO, 0, 0, 0, path);
    if (m_sound && g_tone) g_tone->play();
    // 单张 + LUT：闪光灯亮起时仍留在取景，闪完（无闪 0.3s / 有闪 1.1s）立即进冲洗界面运转流程——
    // 负片→渐显成片就是为这段等待时间准备的趣味视觉
    if (lutWillApply) {
        if (m_surf == SGallery) closeGallery();         // 素材库内按相机键：先释放素材库
        // r88：新照片开始前：作废上一张可能残留的在途 job，清掉上一张的 .nr0 / 临时文件（原片与已提交成片不动）。
        m_lutWorker->abortJob();
        m_devJobId++;
        devCleanupFiles(m_devPath, false);
        m_devFinalizing = false; m_devConfirmWait = false; m_devFinalT->stop();
        if (m_devFinalWatchT) m_devFinalWatchT->stop();
        m_devFinalWantsNr0 = false; m_devFinalNr = 0;
        m_nrReprocessAfter = false; m_restore0AfterFinal = false;
        m_devPath = path; m_devOut.clear(); m_devOutNr = -1; m_devOutPath = capOutPath; m_devPending = true;   // U15：本会话唯一成片名
        m_discardRawDone = false; m_discardRequested = false;
        m_devFileReady = false; m_devPreviewStarted = false;   // r33：这张新照片的缓冲预览/写盘状态
        m_devChoice = 0;               // r99：选项按张重置（原来沿用上一张的「仅存成片/仅存原片」→ 新照片会被误删原片/成片）
        m_devBase = QImage(); m_devGraded = QImage();
        m_nr = 0; m_devDragNr = 0; m_nrAtPress = 0; m_nrBeforeZeroSwipe = 0; m_devNrZeroAtPress = false;                     // r17：每张新图降噪归 0（不动 → 不运算）
        m_devDelOutAfterSave = false;
        m_devGraded0 = QImage();
        m_restore0Pending = false;
        makeDevPlaceholder(shotO);
    enterDevNow();                                  // 用户要求：拍完马上进入冲图界面开始3秒渐显，不再等闪光/300ms静止画面
    }
    update(vfRect());
}

QRect PCamWindow::focusViewRect() const
{
    // 所有拍摄尺寸共用：以当前取景帧的真实宽高比算可见显示矩形（4:3 → 480×360 x=80；16:9 → 640×360）。
    const QImage &fr = m_frameSnap;
    if (!fr.isNull() && fr.width() > 0 && fr.height() > 0) {
        int vw = 640, vh = 640 * fr.height() / fr.width();
        if (vh > 360) { vh = 360; vw = 360 * fr.width() / fr.height(); }
        return QRect((640 - vw) / 2, (360 - vh) / 2, vw, vh);
    }
    if (m_aspect == 1) return QRect(0, 0, 640, 360);
    return QRect(80, 0, 480, 360);
}

void PCamWindow::startAf(const QPoint &pt, bool shootPending, bool fromTap, bool deferredRearm)
{
    if (!m_fg) return;   // v90：后台不发起AF
    if (!m_hasAfSnap != 0) return;   // r122-N8：无 AF 能力 → 不设 ROI、不点灯、不发 AF（保留 N8 gate）
    if (m_camState != CamEngine::Ready || m_openPending || m_captureCmdPending) return;   // v74
    if (m_afRetargetPending && m_af == 1) {   // 已在等旧 AF 排空：只更新“最后意图”，不重复取消/起表
        if (shootPending || m_shootAfterAf) return;
        if (fromTap) { m_afPt = pt; m_afHasPoint = true; }
        update(vfRect());
        return;
    }
    m_afRearmPending=false;
    if (m_afRetargetPending) m_afRetargetPending = false;   // 已被其他清理路径取消 → 旧 pending 作废
    if (m_af == 1) {
        // v4：点按=最新用户意图。旧版先改 m_afPt 再 m_af==1 return → 屏幕框移到用户点而硬件 ROI 还在旧点。
        // 待拍的 AF 不能偷换成别的目标；否则取消旧 AF、复原焦段/灯，再从用户点重新开始。
        if (shootPending || m_shootAfterAf) return;   // 等待拍摄中：不打断旧 AF；且不写 m_afPt，框不漂移
        // On the 808 this is the one bracket retry, not CAF. Do not swallow a nearby new target.
        if (m_afRetry==1 && m_afFallback && (pt-m_afPt).manhattanLength()<=8) {
            GLOG("AF same tap during box retry"); return;
        }
        GLOG("AF preempt: user retarget -> cancel old AF; defer 300ms to drain");
        camSend(m_cam, CamEngine::CmdCancelAf);
        if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
        if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }
        m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false;
        if (fromTap) { m_afPt = pt; m_afHasPoint = true; }
        m_af = 1;                       // 逻辑上仍 busy：afRelock/shootNow 不会抢入；旧 afDone 因 attemptId 不符被丢
        m_afAttemptSnap = -1; m_afRetargetPending = true;   // v75：旧代立即失效，等新的afAttemptChanged
        update(vfRect());
        m_afDrainUntil=QDateTime::currentMSecsSinceEpoch()+300;
        m_afRetargetT->start(300);   // 旧代取消后留300ms排空：日志曾见取消后239ms才来的OptimalFocus；加100ms tooSoon覆盖约400ms
        return;
    }
    const qint64 now=QDateTime::currentMSecsSinceEpoch();
    const bool userPoint=fromTap && !shootPending && !m_shootAfterAf && !m_afShotPending &&
                         m_surf==SMain && !m_mfOn && m_focus!=0x20 && m_focus!=0x40;
    const bool repeat=userPoint && m_af==2 && m_zoomStep>0 && m_afHasPoint &&
                      m_afTapMs>0 && now>=m_afTapMs && now-m_afTapMs<=4000;
    const bool rearm=(userPoint && (m_af==3 || repeat)) ||
                     (deferredRearm && m_focus!=0x20 && m_focus!=0x40);
    m_afTapMs=userPoint && !rearm ? now : 0;
    if (fromTap) { m_afPt=pt; m_afHasPoint=true; }
    // Wait only for outstanding work. Never pause a normal tap after an acknowledged zoom.
    const qint64 drain=m_afDrainUntil-now;
    const bool zoomTail=m_zoomInFlight && now>=m_zoomSendMS && now-m_zoomSendMS<500;
    if ((drain>0 && drain<=300) || zoomTail || m_zoomT->isActive() || m_zoomSwApp) {
        if (m_relockT) m_relockT->stop();
        if (m_af==3 && m_afFallback) camSend(m_cam,CamEngine::CmdSetFocusRange,m_focus);
        m_af=1; m_afAttemptSnap=-1; m_afRetargetPending=true; m_afRetry=0;
        m_afRearmPending=rearm;
        m_afFallback=m_afFallbackOk=false; m_mfOn=false;
        if (shootPending) m_shootAfterAf=true;
        m_afRetargetT->start(drain>0 && drain<=300 ? int(drain) : 25);
        update(vfRect()); return;
    }
    m_afDrainUntil=0;
    if (m_relockT) m_relockT->stop();   // 新 AF 取代任何定时到的“空闲预对焦”
    if (!shootPending) m_shootAfterAf = false;   // 新的一次非快门对焦：清掉上一轮残留的「等焦后即拍」
    m_afRetry = 0;                      // r35：新的一次对焦 → 重试阶梯清零（旧的 600ms 红框定时器也作废）
    m_afFallbackOk = false;             // r32：新的 AF 开始 → 清掉「超焦兜底锁定」标记
    m_afFallback = false;                // r67：新 AF → 清掉可能残留的兜底标志（否则普通成功也显示琥珀）
    if (m_mfOn) { m_mfOn = false; GLOG("MF sweep cancelled by new AF tap"); }
    if (rearm) {
        // The last Single already completed. Re-arm on explicit user intent only.
        GLOG(QString("AF rearm state=%1 zoom=%2 range=%3").arg(m_af).arg(m_zoomStep).arg(m_focus));
        camSend(m_cam, CamEngine::CmdCancelAf);
    }
    camSend(m_cam, CamEngine::CmdSetFocusMode, 1);
    if (rearm) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
    // 2026-12-25 回退：保留每 tap SetFocusMode(1)+ResetROIs（15:35 实测成功的序列）；上一版删掉后 4:3/高倍变焦对焦大面积失败。
    // 官方 QML：仅用户触摸才 setFocusROI；未触摸、超焦(0x20)、无穷远(0x40)不设 1x1 ROI（官方 Cxe 对这些 mode 会拒收 point）。
    const bool roiAllowed = (m_focus != 0x20 && m_focus != 0x40);
    if (!roiAllowed) m_afHasPoint = false;   // 超焦/无穷远实际走resetFocusPoint，不能把框画在触点
    if (m_afHasPoint && roiAllowed) {
        const QRect fv = focusViewRect();
        const int dx = qBound(0, m_afPt.x() - fv.x(), fv.width() - 1);
        const int dy = qBound(0, m_afPt.y() - fv.y(), fv.height() - 1);
        camSend(m_cam, CamEngine::CmdSetFocusPoint, dx, dy, fv.width(), fv.height());
    } else {
        camSend(m_cam, CamEngine::CmdResetFocusPoint);   // ROI=-1,-1 哨兵：用固件默认 AF 区
    }
    if (m_afLight) { camSend(m_cam, CamEngine::CmdSetAfLight, 1); m_afLightTmp = true; }   // r96：每次真正发起 AF 都先点亮辅助灯（静默锁焦/快门/重试同）
    m_af = 1; camSend(m_cam, CamEngine::CmdStartAf);
    update(vfRect());
}

// v4：点按抢占的排空回调——等 300ms 让取消前的旧 OptimalFocus 过期（期间 m_afPending=false，引擎会丢；日志实测迟到239ms）
// 然后真正用最新用户点设 ROI 并 startAf。若期间用户又点/快门，m_afPt/m_shootAfterAf 已是最终意图。
void PCamWindow::afRetargetStart()
{
    if (!m_fg) { m_afRetargetPending = false; return; }   // v90：后台不消费/不继续排空重对焦
    if (!m_afRetargetPending) return;
    const qint64 now=QDateTime::currentMSecsSinceEpoch();
    if (m_surf==SMain && m_camState==CamEngine::Ready && m_af==1 &&
        (m_zoomT->isActive() || m_zoomSwApp ||
         (m_zoomInFlight && now>=m_zoomSendMS && now-m_zoomSendMS<500) ||
         (m_afDrainUntil>now && m_afDrainUntil-now<=300))) {
        m_afRetargetT->start(25); return;
    }
    m_afRetargetPending = false;
    if (m_af != 1) return;                       // 已被清理/页切换作废
    if (m_surf != SMain || m_camState != CamEngine::Ready) {
        m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_shootAfterAf = false; m_mfOn = false; m_afShotPending = false; m_afRetargetPending = false;   // v47
        update(vfRect());
        return;
    }
    const bool shoot = m_shootAfterAf;
    m_af = 0;                                    // 让 startAf 作为一次正常的全新 AF 进入
    GLOG("AF preempt: drain done -> start at last tapped point");
    const bool rearm=m_afRearmPending;
    m_afRearmPending=false;
    startAf(m_afPt, shoot, false, rearm);
}

void PCamWindow::afterAfCapture()
{
    // 官方 QML 在 AF 结果后等 100ms 才 startCapture。用独立抓拍令牌：这100ms内用户点按/滑动变焦造成 m_af 变化，
    // 不能把已经按下快门的这一张悄悄丢掉。只有离开主界面/切后台/相机不再 Ready/存储忙才取消。
    if (!m_afShotPending) return;
    if (!m_fg || m_surf != SMain || m_camState != CamEngine::Ready || m_devBusy || m_devPending || m_openPending || m_captureCmdPending) {
        m_afShotPending = false;
        GLOG(QString("AF capture pending canceled: fg=%1 surf=%2 cam=%3").arg(m_fg ? 1 : 0).arg((int)m_surf).arg((int)m_camState));
        return;
    }
    m_afShotPending = false;
    if (m_af == 1) {                 // 期间又被点按/换对焦：等这次新AF出结果，仍要拍（m_shootAfterAf 会再次排100ms）
        m_shootAfterAf = true;
        GLOG("AF capture pending: new AF in progress -> wait for its result");
        return;
    }
    if (m_af == 0) {                 // 期间变焦清了锁：重新按快门流程对焦后拍，不能直接把这次意图扔了
        m_shootAfterAf = true;
        GLOG("AF capture pending: AF was cleared by zoom -> restart shutter flow");
        shootNow();
        return;
    }
    captureOne();                    // m_af==2/3：成功/失败都照官方直接拍
}

// 2026-12-25：KErrNotReady(-18)自动重开相机后仅自动重拍一次；Ready+800ms的afRelock先起焦，Ready+1100ms触发。
void PCamWindow::cancelPendingRetry()
{
    m_retryT->stop();
    if (m_captureRetry==0 || (m_captureRetry==2 && (m_captureCmdPending || m_camState==CamEngine::Capturing))) return;
    if (m_captureRetry == 2) { m_shootAfterAf = false; m_afShotPending = false; }
    m_captureRetry = 0;
    GLOG("CAPTURE retry canceled by user or foreground loss");
}

void PCamWindow::retryCaptureAfterReopen()
{
    if (m_captureRetry != 1) return;
    if (!m_fg || m_surf != SMain || m_camState != CamEngine::Ready || m_openPending || m_devPending || m_devBusy || m_captureCmdPending ||
        m_retryAwaitOpen || m_adjOpen || m_count>0 || m_closeAfterCapturePending) {
        m_captureRetry = 0;
        GLOG("CAPTURE retry canceled (state changed before auto shot)");
        return;
    }
    // Only the exceptional -18 recovery path waits for the reopened bitmap
    // stream. Opening resets m_framesSnap. Direct VF has no bitmap callbacks.
    if (!m_vfDirectSnap && m_framesSnap<=0) {
        if (m_retryFrameChecks<4) {
            ++m_retryFrameChecks;
            m_retryT->start(250);
            GLOG("CAPTURE retry awaiting first frame");
        } else {
            m_captureRetry=0;
            GLOG("CAPTURE retry canceled: no frame after reopen");
            setMsg(U("相机未就绪，已取消拍摄"));
        }
        return;
    }
    m_captureRetry = 2;
    GLOG("CAPTURE retry: camera Ready -> auto shoot once");
    shootNow();
    if (m_captureRetry==2 && !m_captureCmdPending && !m_shootAfterAf && !m_afShotPending)
        m_captureRetry=0;   // e.g. unavailable storage before the command could be posted
}

void PCamWindow::onAfDone(bool ok, int attemptId)
{
    if (m_afRetargetPending) { GLOG(QString("AF result ignored (retarget pending) gotAttempt=%1 ok=%2").arg(attemptId).arg(ok ? 1 : 0)); return; }   // v75：拆旧AF等待期间，旧代结果不能在排队后抢先被接受
    if (m_af != 1 || attemptId != m_afAttemptSnap) { GLOG(QString("AF result ignored (stale) state=%1 gotAttempt=%2 curAttempt=%3 ok=%4").arg(m_af).arg(attemptId).arg(m_afAttemptSnap).arg(ok ? 1 : 0)); return; }   // v3.2：attempt 代次校验；cancel/切页/新代后迟到回调不能写状态
    if (!m_fg || m_camState != CamEngine::Ready) { GLOG(QString("AF result ignored (background/not ready) fg=%1 cam=%2 ok=%3 -> reset AF state for relock").arg(m_fg ? 1 : 0).arg((int)m_camState).arg(ok ? 1 : 0)); m_af = 0; m_afRetry = 0; m_afShotPending = false; m_shootAfterAf = false; m_afRetargetPending = false; return; }   // 后台/非Ready迟到AF：复位AF状态，回前台可afRelock；不再永停m_af=1
    m_af = ok ? 2 : 3;
    if (ok && m_afSound && g_focusTone) { g_focusTone->setVolumePercent(afSoundPercent(m_afSound)); g_focusTone->play(); }   // v35：低40%/中70%/高100%
#ifdef PCAM_TARGET_N8
    // N8 无 ROI 接口（启动 ROI NewL -5 / AF area supported=0x0）→ v10 官方 1×1 点 ROI 在 N8 是空操作；
    // 只打一发 Single 失败就直接红，体感是“点按没对焦”。恢复 N8 的保守兜底：Single→Normal→Hyper（灯保持）。
    const bool afWillRetry = (m_surf == SMain) && !ok && !m_shootAfterAf && (m_afRetry == 0 || m_afRetry == 2);
#else
    const bool afWillRetry = false;   // v10：搬运官方 still 流程——一次 Single，不再自动 CAF/Normal/Hyper 兜底；失败就红
#endif
    if (m_afLightTmp && !afWillRetry) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }   // v3：重试阶梯期间灯保持亮，终态/取消才灭（避免600ms红框段全暗）
    GLOG(QString("AF %1 (focus range 0x%2) dist=%3mm").arg(ok ? "LOCKED" : "FAILED").arg(m_focus, 0, 16).arg(m_focusDistSnap));
    const bool wasFallback = m_afFallback;
    GLOG(QString("AF stage retry=%1 fallback=%2 shootAfter=%3 surf=%4").arg(m_afRetry).arg(wasFallback ? 1 : 0).arg(m_shootAfterAf ? 1 : 0).arg((int)m_surf));
    if (wasFallback) { m_afFallback = false; camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus); }   // r30：兜底结束 → 恢复用户焦段设置
    if (wasFallback && ok) m_afFallbackOk = true;   // r32：超焦兜底锁上（不是点对焦成功）→ 框琥珀色，提醒"没对在点上"
    if (!wasFallback) m_afFallbackOk = false;   // 官方对焦点成功统一显示成功，不因超焦/无穷远另判琥珀
    if (m_surf != SMain && m_surf != SOpt) { m_af = 0; m_afFallbackOk = false; m_mfOn = false; m_shootAfterAf = false; m_afRetry = 0; update(vfRect()); return; }   // 其他二级页面：结果不保留成旧锁；普通选项页要保留换档后的对焦结果
    if (!ok && m_shootAfterAf) {       // r44：按快门触发的对焦失败 → 直接拍，不再走红框/换焦段重试整个阶梯
        m_shootAfterAf = false; m_afRetry = 0; m_afShotPending = true;
        GLOG("AF failed (shoot pending) -> capture after official 100ms delay");
        QTimer::singleShot(100, this, SLOT(afterAfCapture()));
        update(vfRect());
        return;
    }
    if (!ok) {
#ifdef PCAM_TARGET_N8
        // 2026-12-19：N8 没 ROI（ROI NewL -5 / AF area supported=0x0）→ 官方 1×1 点 ROI 空操作；Single 失败就放弃太容易“完全对不上”。
        // 恢复 N8 保守兜底（与 v3.2 同）：当前焦段 Single 失败 → 150ms 后 Normal 0x02 再 Single → 还失败 → Hyperfocal 0x20 再 Single → 红。
        if (m_surf != SMain) { m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; update(vfRect()); return; }   // SOpt 等不排重试（afNormalStart 只接受 SMain，避免残留 retry=2/fallback）
        if (m_afRetry == 0) {
            m_afRetry = 2; m_afFallback = true;
            GLOG("AF failed -> RED frame 150ms, then normal-range retry (N8 no-ROI fallback)");
            update(vfRect());
            QTimer::singleShot(150, this, SLOT(afNormalStart()));
            return;
        }
        if (m_afRetry == 2) {
            m_afRetry = 3; m_afFallback = true;
            camSend(m_cam, CamEngine::CmdSetFocusRange, 0x20);      // EFocusRangeHyperfocal
            if (m_afLight) { camSend(m_cam, CamEngine::CmdSetAfLight, 1); m_afLightTmp = true; }
            m_af = 1;
            camSend(m_cam, CamEngine::CmdStartAf);
            GLOG("AF failed -> hyperfocal fallback AF (0x08 skipped: unsupported)");
            update(vfRect());
            return;
        }
        GLOG("AF failed -> fallback exhausted");
        m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false;
        update(vfRect());
        return;
#else
        m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false;
        GLOG("AF failed -> single-shot done (official-style: no retry ladder)");
        update(vfRect());
        return;
#endif
    }
    if (ok && wasFallback && m_afRetry >= 3 && !m_shootAfterAf) {
        // 超焦兜底锁上：只有设备真的支持手动对焦（focusModes 的 0x04 位）才做步进扫描。
        // 808 的 focusModes=0x1：setFocusMode(4) 读回1，之前 27/27 次 MF sweep 都在 0 步进后 abort。
        if (m_focusModesSnap & 0x04) {
            m_afRetry = 0;
            startMfSweep();
            update(vfRect());
            return;
        }
        GLOG("AF hyperfocal fallback locked (amber); manual focus unavailable -> skip MF sweep");
    }
    if (m_shootAfterAf) {
        // 官方 QML 在 AF state2/8 后 singleShot(100) 再 startCapture。
        m_shootAfterAf = false; m_afRetry = 0; m_afShotPending = true;
        GLOG("AF done (shoot pending) -> capture after official 100ms delay");
        QTimer::singleShot(100, this, SLOT(afterAfCapture()));
    } else m_afRetry = 0;
    update(vfRect());
}

// r35：点对焦失败 → 红框显示 600ms 后 → 超焦兜底 AF
void PCamWindow::afFallbackStart()
{
    if (m_surf != SMain || m_af != 3 || m_afRetry != 1) return;   // 用户又点/离开了 → 作废
    if (m_camState != CamEngine::Ready) return;   // r85：相机正在 Capturing/Opening 时不再重入 AF 阶梯
    m_afFallback = false;                // v5：CAF 同 ROI/同焦段 → 成功是点对焦成功，要绿
    if (m_afLight) { camSend(m_cam, CamEngine::CmdSetAfLight, 1); m_afLightTmp = true; }
    m_af = 1;
    camSend(m_cam, CamEngine::CmdStartAfContinuous);          // v5：Single 失败后的第二次尝试，同 ROI 不同 AF 类型
    GLOG("AF failed -> continuous retry (same ROI)");
    update(vfRect());
}

// v5：CAF 失败（已在 engine 发 Off）→ 150ms 后 Normal 焦段
void PCamWindow::afNormalStart()
{
    if (m_surf != SMain || m_af != 3 || m_afRetry != 2) return;
    if (m_camState != CamEngine::Ready) return;
    if (!m_fg || m_openPending || m_captureCmdPending) return;   // v83：快门已在途/后台/正在重开时不得再插入重试AF命令
    m_afFallback = true;
    camSend(m_cam, CamEngine::CmdSetFocusRange, 0x02);          // EFocusRangeNormal
    if (m_afLight) { camSend(m_cam, CamEngine::CmdSetAfLight, 1); m_afLightTmp = true; }
    m_af = 1;
    camSend(m_cam, CamEngine::CmdStartAf);
    GLOG("AF failed -> normal range retry (N8 no-ROI fallback)");
    update(vfRect());
}

// ============ r44：手动焦点步进扫描 + 对比度选优（AF 各焦段全失败后的重活兜底） ============
static const int kMfDists[] = { 150, 230, 350, 550, 800, 1200, 1800, 2700, 4000, 8000 };   // mm
static const int kMfND = 10;

void PCamWindow::startMfSweep()
{
    if (m_surf != SMain || m_camState != CamEngine::Ready || m_mfOn) return;
    if (!(m_focusModesSnap & 0x04)) { GLOG("MF sweep skipped: manual focus mode not supported"); return; }   // v2：808 focusModes=0x1，别空进 manual/sweep
    m_mfOn = true; m_mfIdx = 0; m_mfBestD = 0; m_mfBestS = -1;
    GLOG(QString("MF sweep start: focusModes=0x%1 focusMode=%2 focusDistance=%3mm").arg((unsigned)m_focusModesSnap, 0, 16).arg(m_focusModeSnap).arg(m_focusDistSnap));
    camSend(m_cam, CamEngine::CmdSetFocusMode, 4);                        // EFocusModeManual（支持性已在上方按能力快照预检）
    GLOG("MF sweep setFocusMode(4) queued");   // v75：禁止读发命令前的旧快照当回读
    mfSweepStep();
}

void PCamWindow::mfSweepStep()
{
    if (!m_mfOn) return;
    if (m_surf != SMain || m_camState != CamEngine::Ready) { m_mfOn = false; m_shootAfterAf = false; GLOG("MF sweep aborted (state)"); return; }
    if (m_mfIdx >= kMfND) { mfSweepFinish(); return; }
    camSend(m_cam, CamEngine::CmdSetFocusDistance, kMfDists[m_mfIdx]);
    QTimer::singleShot(400, this, SLOT(mfSweepMeasure()));     // 等镜头移动 + 新取景帧
}

void PCamWindow::mfSweepMeasure()
{
    if (!m_mfOn) return;
    const int sc = mfSharpness();
    GLOG(QString("MF sweep d=%1mm score=%2").arg(kMfDists[m_mfIdx]).arg(sc));
    if (sc > m_mfBestS) { m_mfBestS = sc; m_mfBestD = kMfDists[m_mfIdx]; }
    m_mfIdx++;
    if (m_mfIdx >= kMfND) { mfSweepFinish(); return; }
    mfSweepStep();
}

void PCamWindow::mfSweepFinish()
{
    m_mfOn = false;
    if (m_mfBestD > 0) {
        camSend(m_cam, CamEngine::CmdSetFocusDistance, m_mfBestD);
        GLOG(QString("MF sweep done: best=%1mm score=%2").arg(m_mfBestD).arg(m_mfBestS));
        m_af = 2; m_afFallbackOk = true;
    } else GLOG("MF sweep done: no valid score");
    dirtyAll();
    if (m_shootAfterAf) { m_shootAfterAf = false; shootNow(); }   // r85：扫描期间按过快门 → 选好焦点后立刻拍
}

// 以 m_afPt 为中心的取景帧锐度：相邻像素绿色通道梯度绝对值和（步长 2 采样）
int PCamWindow::mfSharpness()
{
    QImage fr = m_frameSnap;
    if (fr.isNull()) return -1;
    if (fr.format() != QImage::Format_RGB32 && fr.format() != QImage::Format_ARGB32) fr = fr.convertToFormat(QImage::Format_RGB32);   // r99：EColor64K 取景帧是 RGB16 → 按 QRgb 读会越界
    int vw = 640, vh = 640 * fr.height() / qMax(1, fr.width());
    if (vh > 360) { vh = 360; vw = 360 * fr.width() / qMax(1, fr.height()); }
    const int left = (640 - vw) / 2, top = (360 - vh) / 2;
    const int cx = qBound(0, m_afPt.x() - left, vw - 1), cy = qBound(0, m_afPt.y() - top, vh - 1);
    const int fx = cx * fr.width() / qMax(1, vw), fy = cy * fr.height() / qMax(1, vh);
    const int half = qMax(24, qMin(fr.width(), fr.height()) / 8);
    const int x0 = qMax(0, fx - half), x1 = qMin(fr.width() - 1, fx + half);
    const int y0 = qMax(0, fy - half), y1 = qMin(fr.height() - 1, fy + half);
    if (x1 - x0 < 8 || y1 - y0 < 8) return -1;
    qint64 sum = 0; int cnt = 0;
    for (int y = y0; y < y1; y += 2) {
        const QRgb *ln = (const QRgb *)fr.constScanLine(y);
        const QRgb *ln2 = (const QRgb *)fr.constScanLine(qMin(y + 2, y1 - 1));
        for (int x = x0; x < x1 - 2; x += 2) {
            const int g = qGreen(ln[x]);
            sum += qAbs(qGreen(ln[x + 2]) - g) + qAbs(qGreen(ln2[x]) - g);
            cnt++;
        }
    }
    return cnt > 0 ? (int)(sum / cnt) : -1;
}

// 2026-12-26 N8性能：取消3秒负片渐显（33ms整屏blend+平滑缩放会与预览/定稿抢CPU）；808保持原效果
static inline bool devFadeEnabled()
{
#ifdef PCAM_TARGET_N8
    return false;
#else
    return true;
#endif
}

// 占位只显示取景帧的灰阶缩略图。快门 EXIF 与 UI 锁向相互独立，转屏时不再读传感器。
void PCamWindow::makeDevPlaceholder(int shotO)
{
    m_devVFBase = QImage();
    m_devPlaceholderSize = QSize();
    const QImage &src = (m_scaledFrame == m_framesSnap && !m_vfDisp.isNull()) || m_frameSnap.isNull()
                        ? m_vfDisp : m_frameSnap;
    if (src.isNull()) return;
    const qint64 t0 = glogEnabled() ? QDateTime::currentMSecsSinceEpoch() : 0;
    // 与 pcamPreviewDecode 及 worker 取整相同，避免预览到达时边框位移。
    QSize size = !m_capSizeSnap.isEmpty() ? m_capSizeSnap : (!m_resChoice.isEmpty() ? m_resChoice : src.size());
    const int targetW = kDevPreviewFit.width();
    if (size.width() > targetW + 4)
        size = QSize(targetW, qMax(1, int(qint64(targetW) * size.height() / size.width())));
    QSize rawFit = size;
    rawFit.scale(kDevPreviewFit, Qt::KeepAspectRatio);
    if (shotO >= 5 && shotO <= 8) size.transpose();
    size.scale(kDevPreviewFit, Qt::KeepAspectRatio);
    if (size.isEmpty() || rawFit.isEmpty()) return;
    const QSize grid(qMax(8, rawFit.width() / 24), qMax(6, rawFit.height() / 24));
    // 只在小格上计算灰阶，忽略取景与出片比例的细微舍入误差，较大差异按中心裁切。
    const qint64 delta = qint64(src.width()) * rawFit.height() - qint64(src.height()) * rawFit.width();
    const bool crop = qAbs(delta) * 100 > qint64(src.height()) * rawFit.width();
    QImage q = src.scaled(grid, crop ? Qt::KeepAspectRatioByExpanding : Qt::IgnoreAspectRatio,
                          Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    if (q.isNull()) return;
    if (q.size() != grid) {
        q = q.copy((q.width() - grid.width()) / 2, (q.height() - grid.height()) / 2, grid.width(), grid.height());
        if (q.isNull()) return;
    }
    for (int y = 0; y < q.height(); ++y) {
        QRgb *line = (QRgb *)q.scanLine(y);
        for (int x = 0; x < q.width(); ++x) {
            const QRgb px = line[x];
            const int l = (77 * qRed(px) + 150 * qGreen(px) + 29 * qBlue(px)) >> 8;
            const int v = l * 46 / 100;
            line[x] = qRgb(v, v, v);
        }
    }
    m_devVFBase = jpegOrientImage(q, shotO);
    m_devPlaceholderSize = size;
    if (t0) GLOG(QString("DEV placeholder exif=%1 grid=%2x%3 preview=%4x%5 ms=%6")
        .arg(shotO).arg(m_devVFBase.width()).arg(m_devVFBase.height()).arg(size.width()).arg(size.height())
        .arg(QDateTime::currentMSecsSinceEpoch() - t0));
}

// 闪光灯闪完后立即进入冲洗界面（负片/渐显视觉流程提前运转；成片任务仍等存盘完成后提交）
void PCamWindow::enterDevNow()
{
    if (!m_devPending) return;                      // 已进入或已取消
    if (!m_fg) { GLOG("enterDevNow skipped while background (pending close/capture guard; onCaptured will clean)"); return; }   // 后台不切冲洗页/不启动渐显动画；回前台且拍摄仍在途时由 onCaptured 正常进入
    if (m_camState != CamEngine::Capturing && m_camState != CamEngine::Ready) { m_devPending = false; return; }
    m_devBusy = true; m_devFinalizing = false; m_devConfirmWait = false; m_devShowLut = true; m_devStage = 0;
    m_devBase = QImage(); m_devGraded = QImage(); m_devGraded0 = QImage(); m_devNeg = QImage(); m_devSnap = QImage();
    m_devFade = false; m_devFadeS = 0; m_devFadeDur = 3000; m_devFadeFrom = QImage();
        m_devRefine = false;
    m_adjOpen = false;
    m_zoomUi = false; m_zoomSwPending = false; m_zoomSwApp = false; m_zoomT->stop();   // r85：进冲洗页 → 变焦手势状态复位
    m_devLastTapT = 0; m_devNrZeroActive = false; m_devBaseCached = false;
    if (m_lutWorker) m_lutWorker->clearDevBaseCache();
    m_surf = SDev;
    m_devAnimClock.start();
    m_devAnimT0 = QDateTime::currentMSecsSinceEpoch();
    m_devFadeT0 = m_devAnimT0;
    m_anim->start();
    camSend(m_cam, CamEngine::CmdSetVfPaused, true);
    dirtyAll();
}

// r33：相机缓冲一到（还没写盘）就立刻用内存里的 JPEG 开始 800 宽预览 —— 不等 4MB 写 SD 卡（约 5 秒）
void PCamWindow::onImageBuffer(const QString &path, const QByteArray &data)
{
    if (m_surf != SDev || !m_devBusy || m_devPreviewStarted || m_devFileReady || path != m_devPath) return;
    if (!m_lut.isValid() || data.isEmpty()) return;
    const QString gpath = devOutputPath();
    if (gpath.isEmpty()) { GLOG("LUT preview skipped: no session output name"); return; }
    m_devJobId++;
    m_lutWorker->clearQueue();   // r87：队列只保留最新 job（旧 job 回调本就全作废，别再逐个跑）
    m_devJobNr = m_nr;   // r84：记住这个 job 的 nr
    m_devPreviewStarted = m_lutWorker->submit(m_lut, path, gpath, false, m_jpegQ, m_nr, false, m_devJobId, data, false, false, false, m_bright, m_contrast, m_sat, m_grainEnabled);
    if (!m_devPreviewStarted) {
        // onCaptured will retry from disk only after a successful original write.
        GLOG(QString("LUT buffer preview REJECTED id=%1; wait for capture result").arg(m_devJobId));
        return;
    }
    GLOG(QString("LUT preview job submitted (from buffer) %1 id=%2 bytes=%3").arg(path).arg(m_devJobId).arg(data.size()));
}

// 相机拍摄瞬间快照（CCameraSnapshot）：实际拍摄像素的小图；先于高清预览上屏，避免用取景帧冒充成片。
void PCamWindow::onDevSnapshot(const QByteArray &jpeg, int orient, const QString &path)
{
    if (jpeg.isEmpty()) return;
    if (path.isEmpty() || path != m_devPath) { GLOG("DEV camera snapshot ignored (stale path)"); return; }
    if (!m_devPending && !(m_surf == SDev && (m_devBusy || m_devFinalizing || m_devConfirmWait))) { GLOG("DEV camera snapshot ignored (outside capture session)"); return; }
    QImage im = QImage::fromData(jpeg);
    if (im.isNull()) { GLOG("DEV camera snapshot decode FAILED bytes=" + QString::number(jpeg.size())); return; }
    if (orient >= 1 && orient <= 8 && orient != 1) im = jpegOrientImage(im, orient);
    m_devSnap = im.convertToFormat(QImage::Format_RGB32);
    GLOG(QString("DEV real camera snapshot ready %1x%2 orient=%3 bytes=%4").arg(m_devSnap.width()).arg(m_devSnap.height()).arg(orient).arg(jpeg.size()));
    if (devFadeEnabled() && !m_devRefine && m_devGraded.isNull() && !m_devFade && m_devFadeS == 0) {
        // 仪式感：用相机拍下的真实小图做3秒「真实负片→真实正片」渐显；正片目标必须套当前LUT+画面调节，才是成片所见即所得
        QImage rawSnap = m_devSnap;
        QImage pos = rawSnap;
        if (m_lutOn && m_lut.isValid()) m_lut.apply(pos);
        applyImageAdjustOnly(pos, m_sat, m_contrast, m_bright);
        QImage neg = rawSnap.copy();
        for (int y = 0; y < neg.height(); ++y) {
            QRgb *ln = (QRgb *)neg.scanLine(y);
            for (int x = 0; x < neg.width(); ++x) { const QRgb px = ln[x]; ln[x] = qRgb(255 - qRed(px), 255 - qGreen(px), 255 - qBlue(px)) | (px & 0xff000000); }
        }
        m_devSnap = pos; m_devNeg = neg; m_devFadeFrom = neg; m_devGraded = pos;
        if (!pos.isNull()) m_devVFBase = QImage();
        m_devFade = true; m_devFadeS = QDateTime::currentMSecsSinceEpoch(); m_devFadeStart.start(); m_devFadeDur = 3000;
        if (m_anim && !m_anim->isActive()) m_anim->start();
        GLOG("DEV camera snapshot -> start 3s negative->positive fade (actual captured pixels, LUT+adjust applied to target)");
        if (m_surf == SDev) update(vfRect());   // 立刻以负片刷新第一帧，不等下一个动画节拍
    }
    if (m_surf == SDev && m_devGraded.isNull() && !m_devFade) update(vfRect());
}

void PCamWindow::onCaptured(const QString &path, int bytes, int err, int ms)
{
    // Check eligibility before leaving the develop page resets its flags.
    const bool mayRetry = err==-18 && bytes==0 && m_fg && m_captureRetry==0 &&
        !m_retrySource.isEmpty() && m_retrySource==path && !m_closeAfterCapturePending &&
        (m_surf==SMain || (m_surf==SDev && m_devPath==path && !m_devFileReady && !m_devPreviewStarted &&
                           !m_devCancel && !m_discardRequested));
    m_retrySource.clear();
    m_captureCmdPending = false;   // v74
    if (m_closeAfterCapturePending) {
        m_captureRetry = 0;
        // 后台期间拍摄到终态（buffer/CapWriter 已走完）：保留原片，跳过 dev/LUT 处理，随后立即关相机。
        // 这样既不会让固件缓冲因后台强关而丢，也不会在后台继续跑预览/定稿。
        m_closeAfterCapturePending = false;
        GLOG(QString("BG_CAPTURE terminal while background err=%1 path=%2 bytes=%3 -> %4").arg(err).arg(path).arg(bytes).arg(err == 0 ? "keep original, skip LUT/dev, close camera" : "failed/cancelled while background, close camera"));
        if (err == 0) {
            m_shots++; m_lastBytes = bytes; m_railDirty = true; m_railLatestNeedScan = true;
            if (!m_railLatestHint.isEmpty() && m_railLatestHint != path) m_railLatestPrevHint = m_railLatestHint;
            m_railLatestHint = path;
            GLOG(QString("SHOT_BG %1 %2 B %3 ms (LUT/dev skipped in background; original kept)").arg(path).arg(bytes).arg(ms));
        }
        if (err != 0) m_bgCaptureError = U("拍照失败, ") + errName(err);
        m_devPending = false; m_devFileReady = false; m_devPreviewStarted = false;
        if (m_surf == SDev) {
            openSurface(SMain);   // wasDev：abortJob/jobId++/清理派生临时/图像/标志；原片保留（removeFinal=false）
        } else {
            // U14：相机缓冲区写盘与 LUT 择图预执行/保存可同时在途；后者未完成时不可撤其提交闸门。
            const bool protectPickPrep = (m_surf == SLut && ((m_lutPickPrepId > 0 && !m_lutPickPrepReady) || m_lutPickSaving));
            if (!protectPickPrep) { m_lutWorker->abortJob(); ++m_devJobId; }
            else GLOG("BG_CAPTURE terminal: protect in-flight LUT pick prep/save (skip worker abort/jobId)");
            m_devFinalT->stop(); m_devFinalizing = false; m_devConfirmWait = false;
            m_devBusy = false; m_anim->stop(); m_devFade = false; m_devStage = 0;
            if (m_cancelT->isActive()) m_cancelT->stop();
            m_devCancel = false; m_cancelSec = 0;
        }
        m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_shootAfterAf = false;
        m_mfOn = false; m_afRetargetPending = false; m_afterShotHalf = false; m_afLightTmp = false;
        closeEngines();
        dirtyAll();
        return;
    }
    if (err != 0) {
        m_devPending = false;                                   // 拍摄失败：取消待进入冲洗界面的标记
        const bool protectPickPrep = (m_surf == SLut && ((m_lutPickPrepId > 0 && !m_lutPickPrepReady) || m_lutPickSaving));
        if (!protectPickPrep) { m_lutWorker->abortJob(); ++m_devJobId; }   // v83：写盘失败/拒拍/超时 → 作废在途预览job；2026-12-23 P2：LUT页pickPrep在途时不可撤gate
        else GLOG("onCaptured err: protect in-flight LUT pick prep (skip worker abort/jobId)");
        m_devFinalT->stop(); m_devFinalizing = false; m_devConfirmWait = false; m_devPreviewStarted = false;
        m_devFade = false; m_devStage = 0;
        if (m_halfDown) m_afterShotHalf = true;                 // v4：半按保持时拍/写失败，松键后仍须重确认旧锁，不能残留到下一张
        // r85：写入失败（盘满/拒访问）→ 不管预览是否已解锁/有没有成片，都完整清理回主界面（以前预览已解锁时会卡在冲洗页，确定/返回都没反应）
        if (m_surf == SDev) { m_devFinalT->stop(); m_devFinalizing = false; m_devConfirmWait = false; m_devPreviewStarted = false; m_devBusy = false; m_anim->stop(); openSurface(SMain); }
        else { m_devBusy = false; m_anim->stop(); }
        if (err == -26 || err == -43) {                         // KErrDiskFull / KErrDirFull：写盘时盘满了
            setMsg(path.startsWith(m_sdDrive + ":", Qt::CaseInsensitive) ? U("SD卡已满！请及时清理！") : U("内存已满！请及时清理！"));
        } else if (err == KErrAccessDenied || storageBlocked()) setMsg(U("储存正在其他设备占用"));
        else setMsg(U("拍照失败, ") + errName(err));
        GLOG(QString("CAPTURE error notice err=%1 surf=%2").arg(err).arg((int)m_surf));
        // v83：失败/超时/拒拍同样做拍后AF复位（原成功路径才做）；否则 m_af==2 旧锁/兜底状态残留，下一张快门直接用旧焦平面不重新对焦
        if (!m_halfDown) {
            if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
            m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_shootAfterAf = false; m_mfOn = false; m_afRetargetPending = false;
            camSend(m_cam, CamEngine::CmdCancelAf);
            QTimer::singleShot(900, this, SLOT(afRelock()));
            m_afterShotHalf = false;
        } else m_afterShotHalf = true;
        if (err == -18 && m_fg) {   // KErrNotReady：重启后相机处于坏capture态；自动关/重开一次（与改尺寸恢复同理）
            const bool autoRetry = mayRetry && m_surf==SMain && !m_adjOpen;
            m_retryFrameChecks=0;
            m_captureRetry = autoRetry ? 1 : 0;
            m_retryT->stop();
            m_retryAwaitOpen = true;
            GLOG("CAPTURE err=-18 (KErrNotReady): auto close+reopen camera to recover capture pipeline");
            GLOG(autoRetry ? "CAPTURE retry armed: auto shoot once after camera Ready"
                           : "CAPTURE retry skipped: no eligible foreground request");
            if (autoRetry) setMsg(U("相机未就绪，正在重启并自动重试…"));
            closeEngines();
            QTimer::singleShot(250, this, SLOT(openEngine()));
        } else if (err == -18) {
            m_captureRetry = 0;
            GLOG("CAPTURE retry canceled: not foreground");
        } else if (m_captureRetry != 0) m_captureRetry = 0;
        dirtyAll();
        return;
    }
    m_shots++; m_lastBytes = bytes; m_railDirty = true; m_railLatestNeedScan = true;   // 最新拍摄缩略图需在回主界面时更新
    m_captureRetry = 0;   // 2026-12-25：拍成功清掉-18自动重试状态（含用户手动拍成功覆盖已排重试）
    if (!m_railLatestHint.isEmpty() && m_railLatestHint != path) m_railLatestPrevHint = m_railLatestHint;
    m_railLatestHint = path;   // 返回主界面rail优先用本次已知最新路径，避免全目录Time排序
    GLOG(QString("SHOT %1 %2 B %3 ms mode=%4").arg(path).arg(bytes).arg(ms).arg(U(kModeName[m_mode])));
    if (m_devPending) {
        // 存盘完成：若闪光灯闪完时已提前进入冲洗界面则保持现状，否则现在进入；随后提交冲洗任务
        m_devPending = false;
        if (m_surf != SDev) {
            m_devPath = path; m_devOut.clear(); m_devOutNr = -1; if (m_devOutPath.isEmpty()) m_devOutPath = uniqueLutPickPath(path, m_sdDrive); m_devBusy = true; m_devFinalizing = false; m_devConfirmWait = false; m_devShowLut = true; m_devStage = 0;
            m_devBase = QImage(); m_devGraded = QImage(); m_devGraded0 = QImage(); m_devNeg = QImage(); m_devSnap = QImage();
            m_devFade = false; m_devFadeS = 0; m_devFadeDur = 3000; m_devFadeFrom = QImage();
        m_devRefine = false;
            m_adjOpen = false;
            m_zoomUi = false; m_zoomSwPending = false; m_zoomSwApp = false; m_zoomT->stop();   // r85：进冲洗页 → 变焦手势状态复位
            m_devLastTapT = 0; m_devNrZeroActive = false; m_devBaseCached = false;
            if (m_lutWorker) m_lutWorker->clearDevBaseCache();
            m_surf = SDev;
            m_devAnimClock.start();
            m_devAnimT0 = QDateTime::currentMSecsSinceEpoch();
            m_devFadeT0 = m_devAnimT0;
            m_anim->start();
            camSend(m_cam, CamEngine::CmdSetVfPaused, true);
        }
        dirtyAll();
        devBegin(path,m_devOutPath);
        m_devFileReady = true;                          // r33：原片已落盘
        if (m_devPreviewStarted) {                      // r33：缓冲预览已提前提交 → 不重复提交；若预览已到 stage2（先前因无文件 deferred）→ 现在补交全尺寸定稿
            if (m_devStage >= 2 && !m_devFinalizing && m_surf == SDev) { m_devFinalT->stop(); submitDevFinal(); }   // r100：先停已排队的 650ms 定时器（否则首轮定稿完还会再交一整轮）
        } else {
            QMetaObject::invokeMethod(this, "applyLutTo", Qt::QueuedConnection, Q_ARG(QString, path));
        }
        // 拍后复位对焦状态（808 拍照后镜头位置不可假设，必须重新确认），随后 0.9s 静默重锁：
        // 下一张快门要么直接拍（锁已恢复），要么等正在进行的静默对焦——绝不在快门时拉风箱
        if (!m_halfDown) {
            if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);   // v2：清状态前先恢复焦段
            m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_shootAfterAf = false; m_mfOn = false; camSend(m_cam, CamEngine::CmdCancelAf);
            QTimer::singleShot(900, this, SLOT(afRelock()));
            m_afterShotHalf = false;
        } else m_afterShotHalf = true;   // v4：半按仍按住拍到 → 松键后补做拍后重确认
        saveSettings();
        dirtyAll();
        return;
    }
    if (m_lutOn && m_lut.isValid() && lutApplies() && m_surf == SMain) {
        // 冲洗任务提交兜底（正常路径在 m_devPending 分支提交）；仅主界面提交，别在LUT库/图库页撤销pickPrep gate
        QMetaObject::invokeMethod(this, "applyLutTo", Qt::QueuedConnection, Q_ARG(QString, path));
    } else if (m_lutOn && m_lut.isValid() && lutApplies() && m_surf != SMain) {
        GLOG(QString("CAPTURE fallback LUT apply skipped on surf=%1 (keep active LUT pick prep intact)").arg((int)m_surf));
    } else if (m_lutOn && m_lut.isValid()) setMsg(U("分辨率过高，未套 LUT"));
    if (!m_halfDown) {
        if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);   // v2：清状态前先恢复焦段
        m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_shootAfterAf = false; m_mfOn = false; camSend(m_cam, CamEngine::CmdCancelAf);
        QTimer::singleShot(900, this, SLOT(afRelock()));
        m_afterShotHalf = false;
    } else m_afterShotHalf = true;   // v4：半按仍按住拍到 → 松键后补做拍后重确认
    saveSettings();
    dirtyAll();
}

// ================================================================ hardware keys
// 实体键路由：Symbian 扫描码经 QKeyEvent::nativeScanCode 送达（此前版本无此路由，实体键全部失灵）
void PCamWindow::keyPressEvent(QKeyEvent *e)
{
    if (m_optTrans) { e->accept(); return; }   // 2026-12-26：转场期间忽略实体键，防半按/快门在动画中切入
#ifdef PCAM_TARGET_N8
    if (!m_fg) setForeground(true);   // r123-N8：EEventFocusGained 丢失（实测 FOREGROUND 0 后再无 1，但输入仍到）→ 收到输入即视为回前台
#endif
    if (e->isAutoRepeat()) return;   // r101：Qt S60 的 autorepeat 是 KeyRelease+KeyPress 成对 → 长按会反复 cancelAf/startAf；忽略 repeat
    const int sc = e->nativeScanCode();
    GLOG(QString("KEY press sc=0x%1 key=0x%2 repeat=%3").arg(sc, 0, 16).arg((uint)e->key(), 0, 16).arg(e->isAutoRepeat() ? 1 : 0));   // r101：验证用日志（真机 A/B）
    if (sc) { hwKey(sc, true); return; }
#ifndef PCAM_TARGET_N8
    // 兜底：若窗口服务把呼叫键映射成 Qt::Key_Yes/Key_Call 但没带 nativeScanCode，也走同一个对焦入口
    if (e->key() == Qt::Key_Yes) { hwKey(0xc4, true); return; }
    if (e->key() == Qt::Key_Call) { hwKey(0xa1, true); return; }
#endif
    QWidget::keyPressEvent(e);
}

void PCamWindow::keyReleaseEvent(QKeyEvent *e)
{
    if (m_optTrans) { e->accept(); return; }   // 2026-12-26：与 keyPress 成对吞掉，避免释放串到下一完整按键
    if (e->isAutoRepeat()) return;   // r101
    const int sc = e->nativeScanCode();
    if (sc) GLOG(QString("KEY release sc=0x%1 key=0x%2 repeat=%3").arg(sc, 0, 16).arg((uint)e->key(), 0, 16).arg(e->isAutoRepeat() ? 1 : 0));   // r101：验证用日志
    if (sc) { hwKey(sc, false); return; }
    QWidget::keyReleaseEvent(e);
}

void PCamWindow::hwKey(int scan, bool down)
{
    GLOG(QString("HWKEY %1 scan=0x%2").arg(down ? "down" : "up").arg(scan, 0, 16));   // r101：验证用日志
    // v83/v89：半按相机键的释放事件必须在页面/调整面板过滤之前复位 m_halfDown，否则按住半键时切页面/打开调整面板，
    // 释放事件被早退吞掉，m_halfDown 永久粘住，回主界面后触摸拍照会跳过拍后AF复位。
    // 注意：正常主界面的 m_afterShotHalf 语义必须保留，只在早退拦截(非Main/非Dev或调整面板开)时才一并清掉，不能提前清。
    const bool keyBlocked = (m_surf != SMain && m_surf != SDev) || m_adjOpen;
    if (scan == EStdKeyApplication1E && !down) { m_halfDown = false; if (keyBlocked) m_afterShotHalf = false; }
    // 二级页面不响应拍摄相关实体键（快门/对焦只在主界面生效）；画面调节面板展开时实体键一律隔离
    // 音量键：本应用不使用（无任何反应）
    if (keyBlocked) return;
#ifndef PCAM_TARGET_N8
    if (scan == 0xc4 || scan == 0xa1) {              // 808 下方左侧绿色拨号/呼叫键（实际 EStdKeyYes=0xc4；0xa1 兼容旧固件）：对焦当前框，不拍照
        if (!down) return;
        if (m_surf != SMain || !camLive()) return;
        if (m_devBusy || m_devPending || m_devConfirmWait || m_openPending || m_captureCmdPending) return;
        if (m_af == 1) { GLOG("HWKEY dial -> AF already in progress (ignore)"); return; }
        const QPoint afp = m_afPt.isNull() ? vfRect().center() : m_afPt;
        GLOG(QString("HWKEY dial -> focus current box %1,%2 (af was %3, sc=0x%4)").arg(afp.x()).arg(afp.y()).arg(m_af).arg(scan, 0, 16));
        m_afterShotHalf = false; m_halfDown = false;
        startAf(afp, false, false);
        return;
    }
#endif
    if (scan == 0xb4) {                               // v18：0xb4=系统导航键(返回/切后台)。绝不能拍照；只吞掉不动作
        GLOG("HWKEY 0xb4 ignored (system navigation key)");
        return;
    }
    if (scan == 0xe2) {                               // v25：用户明确：对焦/相机键的第一段已老化，轻触就直接拍照（不再只对焦）
        if (!down) return;
        if (!camLive() || m_surf != SMain) return;
        m_halfDown = false; m_afterShotHalf = false;
        GLOG(QString("HWKEY 0xe2 -> shutter (light-press capture, af was %1)").arg(m_af));
        shutter();                                    // 未对焦→对焦后拍；对焦中→等锁后拍；已锁/失败→直接拍
        return;
    }
    if (scan == EStdKeyApplication1E) {             // camera key, half press: focus
        m_halfDown = down;
        if (down && camLive() && m_surf == SMain) {
            m_afterShotHalf = false;   // 新半按手势开始（此前拍到状态已由 onCaptured 设置；若在 up 时已处理则此处清零无害）
            // v4：半按也只对已选点；已锁定(2)不重跑，正在对焦(1)不打断（否则会把好锁改成中心）
            if (m_af == 0 || m_af == 3) startAf(m_afPt.isNull() ? vfRect().center() : m_afPt);
        } else if (!down && !m_shootAfterAf && m_camState == CamEngine::Ready) {
            if (m_af == 1 && !m_afRetargetPending) {   // 只取消“还没完成的半按尝试”；m_af==2 的成功锁保留，m_af==0/3 不动
                camSend(m_cam, CamEngine::CmdCancelAf);
                if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);   // v2：半按松手取消也必须恢复焦段
                m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_shootAfterAf = false; m_mfOn = false; m_afShotPending = false; m_afRetargetPending = false;   // v47
                if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }
                update(vfRect());
                if (m_surf == SMain) m_relockT->start();   // 同一已选点、有限一次；afRelock 只在 Idle 生效
            } else if (m_afterShotHalf && (m_af == 2 || m_af == 3)) {
                // v4 P1：半按保持拍完时 onCaptured 跳过清状态；松键补做拍后重确认，避免下一张直拍旧锁
                camSend(m_cam, CamEngine::CmdCancelAf);
                if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
                m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_shootAfterAf = false; m_mfOn = false; m_afShotPending = false; m_afRetargetPending = false;   // v47
                if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }
                update(vfRect());
                if (m_surf == SMain) m_relockT->start();
            }
            m_afterShotHalf = false;
        }
    } else if (scan == EStdKeyDevice7) {            // full press
        if (down) shutter();
    }
}

// ================================================================ surfaces and taps
void PCamWindow::setMode(int m)
{
    if (m == m_mode) { if (m_surf != SSettings) openSurface(SMain); return; }
    m_count = 0; m_countT->stop();
    const bool fromSettings = (m_surf == SSettings);   // 设置页内切换模式：切换后留在设置页
    m_mode = m;
    GLOG(QString("MODE %1").arg(U(kModeName[m])));
    saveSettings();
    m_surf = fromSettings ? SSettings : SMain;
    openEngine();
    dirtyAll();
}

void PCamWindow::openSurface(Surface s)
{
    if (!leaveLutQuick(s)) return;
    if (m_surf != s && (m_surf == SDev || s == SDev)) clearDevZoom();
    if (s != SMain) cancelPendingRetry();
    flushPendingSave();              // 2026-12-25：切页前落盘延迟保存的设置
#ifdef PCAM_TARGET_N8
    m_inputBlockedUntil = QDateTime::currentMSecsSinceEpoch() + 250;
    m_pageGuardSpan=250; m_pageGuardAge.start();   // 2026-12-26 N8：无转场后页面立即可用，仅留250ms防误触（原600ms吞掉紧随其后的点击）
#else
    m_inputBlockedUntil = QDateTime::currentMSecsSinceEpoch() + 600;
    m_pageGuardSpan=600; m_pageGuardAge.start();
#endif
    m_touchTapHandled = true; m_touchScr = false; m_touchScrolledList = false; m_galPinching = false; m_galReanchor = false; m_galPinchTail = false; m_drag = false;   // 切页冷却防误触

    GLOG(QString("SURF %1 -> %2").arg((int)m_surf).arg((int)s));
    // beta：保存中禁止离开锁定页面（返回箭头/左右切换/边缘划返/相机键/异步回调等所有切页路径统一拦截）
    if (m_surf == SGallery && m_lutPickSaving && s != SGallery) { GLOG("GAL LUT save busy -> openSurface blocked"); return; }
    if (m_surf == SLut && m_lutPickSaving && s != SLut && !(s == SGallery && m_lutFromGallery)) { GLOG("LUT LUT save busy -> openSurface blocked"); return; }
    m_openSizeAfterReady = false;   // v90fix：任何页面切换都取消“等Ready自动开尺寸页”
    if (m_surf == SDev && s != SDev && m_discardRequested) {   // 第二轮（D1 回归）：全删清到一半不能离页，否则 wasDev 的 removeFinal=false 会保留/复活待删文件
        GLOG("SURF -> blocked: discard-all cleanup incomplete");
        setMsg(U("清理文件失败，请重试")); dirtyAll(); return;
    }
    if (m_devDiscardT && m_surf == SDev && s != SDev) m_devDiscardT->stop();
    if (m_surf == SDev && s != SDev) { m_devDiscardPending = false; m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock(); }
    if (m_devPending && s != SMain) return;   // r100：正在等进冲洗页（闪光等待 0.3–1.1s）→ 不允许切页改 LUT/设置（会把冲洗页搞成空白）
    if (s == SGallery && (m_camState == CamEngine::Capturing || m_captureCmdPending || m_devFinalizing)) { setMsg(U("正在保存，请稍候")); update(vfRect()); return; }   // r87 + 审计修复：capture 指令在飞也拦，防进入图库后才收到 Capturing 漏刷新
    // 2026-12-23 审查修复（P2）：拍摄在途禁止进入LUT页。否则onCaptured后到会applyLutTo→clearQueue/撤gate，
    // 使在途pickPrep无回调；“应用中…”/“保存中…”永久挂起。等拍摄终态后再进（拍摄主流程仍可正常完成）。
    if (s == SLut && (m_camState == CamEngine::Capturing || m_captureCmdPending)) { GLOG("SURF -> SLut blocked: capture in flight (protect LUT prep gate)"); setMsg(U("正在保存，请稍候")); update(vfRect()); return; }
    // 2026-12-23：离开LUT页/换图先中止并清理选LUT即时预执行temp（确认成功已改名提交的走finalize，不在此误删）
    if (m_surf == SLut && s != SLut) { if (m_lutPickPrepDebounceT) m_lutPickPrepDebounceT->stop(); cancelLutPickPrep(); }
    // beta：从素材库单图「择色套图」进入LUT库后，未开始保存就按返回/划返 → 取消本次套LUT并回素材库同一张单图（不是主界面）
    if (m_surf == SLut && s == SMain && m_lutFromGallery && !m_lutPickSaving) {
        const QString backPath = m_lutPickPath;
        cancelLutPickHiRes();   // beta：取消本次套LUT，同时停掉未完成的竖图高分辨率预览底图解码
        m_lutPickGallery = false;
        if (m_lutPickNoteT) m_lutPickNoteT->stop();
        m_lutPickNote.clear(); m_lutPickDst.clear(); m_lutPickBase = QImage(); m_lutPickPath.clear();
        m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear();
        if (m_lutPickSnapValid) restoreLutForPick();   // U9：取消择色套图恢复进入前的LUT
        else if (m_lutOn && m_lut.isValid() && !m_carBase.isNull()) { m_lutGraded = lutGradedCard(m_carBase, m_lut); } else m_lutGraded = QImage();
        m_lutFromGallery = false;
        if (m_msgT) m_msgT->stop(); m_msg.clear();
        if (!backPath.isEmpty()) { m_galReopenPath = backPath; s = SGallery; GLOG(QString("LUTCOLOR cancel -> back to gallery single path=%1").arg(backPath)); }
        else GLOG("LUTCOLOR cancel with empty pick path -> stay SMain");
    }
#ifndef PCAM_TARGET_N8
    if (m_surf == SOpt && s == SMain && m_optKind != 6) prepareOptCloseTransition();   // 2026-12-25：现有界面/交互不变，仅先拍快照，返回后做 400ms 反向转场
#endif
    const bool wasGal = (m_surf == SGallery);
    const bool wasLut = (m_surf == SLut);
    // U9 审计修复：进素材库择图后直接取消返回 LUT、尚未选图时，结束临时快照；否则后续正常选 LUT 会在离页时被回滚。
    if (wasGal && s == SLut && m_lutPickPath.isEmpty() && !m_lutPickSaving && m_lutPickSnapValid) restoreLutForPick();
    if (wasLut && s != SLut && !m_lutPickSaving && !(s == SGallery && (m_lutPickGallery || m_lutFromGallery)) && m_lutPickSnapValid) restoreLutForPick();   // U9：真正离开择图流程→恢复原LUT
    const bool wasDev = (m_surf == SDev);
    const bool wasVfPausedPage = (m_surf == SLut || m_surf == SSettings || m_surf == SDev || m_surf == SGallery
#ifdef PCAM_TARGET_N8
        || m_surf == SOpt
#endif
    );
    if (s != SMain) m_afShotPending = false;   // 明确离开主界面：取消AF后排队抓拍
    if (s != SMain) {   // 离开主界面：清旧锁/待拍 flag；对焦中则取消（回主界面 afRelock 会重新锁）
        if (m_af == 1) camSend(m_cam, CamEngine::CmdCancelAf);
        if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);   // v2 关键修复：取消/切页不能把 0x20 超焦档留在硬件里
        if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }   // cancel 抑制 onAfDone → 手动灭辅助灯
        m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_shootAfterAf = false; m_mfOn = false; m_afShotPending = false; m_afRetargetPending = false;   // v47
    }
    if (s != SMain) { m_zoomUi = false; m_zoomSwPending = false; m_zoomSwApp = false; }   // r72：离开主界面 → 变焦模块状态复位
    if (s!=SMain || m_surf!=SMain) m_vfHist.clear();
    if (m_surf == SOpt && s != SOpt) m_histBins.clear();   // 离开选项页（含离开 EV 页）清直方图
    const bool animateEntry = (s==SSettings || s==SGallery) && m_surf!=s;
    stopUiSlide();
    m_panelDownUntil=0;
    m_panelTapTimer->stop(); m_panelContact=PanelContact();
    m_listTapTimer->stop();
    m_surf = s;
    if (animateEntry) startUiSlide();
    m_gridGesture=GridGesture(); m_gridPointer=GridPointer();
    m_clickPageReady = false; m_pressId = 0;
    m_pickNeedMousePress = m_pickNeedTouchBegin = true;   // 旧页的触摸尾部、合成鼠标移动和松手不跨页
    if (wasLut && s != SLut) { m_lutWorker->clearPickBaseCache(); }   // 2026-12-23：离开LUT页释放择图全尺寸源图缓存（~48MB）
    if (wasLut && s != SLut && s != SGallery && m_lutPrevValid && !m_lutPickSaving && !m_lutPickSnapValid) {
        if (m_lutNativeChosen && !m_lutOn) {
            // 原生按钮主动选择：退出保持原生（setLut(-1,true)已记住为上次选择）；清掉循环记忆即可
            m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear(); m_lutNativeChosen = false;
            GLOG("LUT native chosen -> keep native on leave (remembered last choice)");
        } else {   // 双击原片临时对比：退出恢复之前LUT
            m_lut = m_lutPrev; m_lutOn = true; m_lutSel = m_lutPrevSel; m_lutPath = m_lutPrevPath; m_lutGraded = m_lutPrevGraded;
            saveSettings();
            GLOG("LUT temporary original compare -> restored previous LUT before leaving LUT page");
        }
    }
    if (wasLut && s != SLut && s != SGallery) { m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear(); m_lutNativeChosen = false; m_lutFromGallery = false; }   // beta：离开LUT页清临时记忆/素材库返回标记
    if (wasLut && s != SLut && s != SGallery) { m_lutPickNote.clear(); if (m_lutPickNoteT) m_lutPickNoteT->stop(); }   // beta：离开LUT页清5秒提示/计时，避免下次进页面看到旧“已保存”
    if (wasLut && s != SLut) cancelLutPickHiRes();   // U27：离开LUT页（含去素材库择图）都停止高清预览底图解码
    if (wasLut && s != SLut) m_lutPickHiBgPaused = false;
    if (m_lutWorker && wasLut && s != SLut) m_lutWorker->setPriority(QThread::LowPriority);   // 审计修复：含 fromGallery 取消转 SGallery；否则优先级永久 Idle   // 审计修复：这里原先误用已赋值的 m_surf（恒 false）→ 离 LUT 后 priority 永留 Idle
    if (s == SMain && m_fg && m_lutWarmT && !m_lutWarmT->isActive() && m_lutPickPath.isEmpty() && !m_lutPickSaving) m_lutWarmT->start();   // beta：从无预热的锁定流程回来/离开LUT页后恢复主界面LUT预热
    // beta：离开LUT页（去拍照/设置等，非去素材库择图）→ 清自选预览，回默认示例图；保存成功在回调中单独清。
    if (wasLut && s != SLut && s != SGallery && !m_lutPickPath.isEmpty()) {
        m_lutPickPath.clear(); m_lutPickBase = QImage(); m_lutPickNote.clear(); if (m_lutPickNoteT) m_lutPickNoteT->stop();
        if (m_lutOn && m_lut.isValid() && !m_carBase.isNull()) { m_lutGraded = lutGradedCard(m_carBase, m_lut); } else m_lutGraded = QImage();
        if (m_fg && m_surf == SMain && m_lutWarmT && !m_lutWarmT->isActive()) m_lutWarmT->start();
        GLOG("LUTPICK cleared on leaving LUT page");
    }
    // v83：从任何曾暂停取景器的页面回主界面，立即清旧取景帧/缩放缓存，等相机线程送新帧；否则暂停前最后一帧会继续显示到首帧到来
    if (s == SMain && wasVfPausedPage) { m_scaledFrame = -1; m_vfDisp = QImage(); m_frameSnap = QImage(); m_framesSnap = 0; m_lutLiveKey.clear(); }
    if (s == SMain && (wasLut || wasGal) && (m_bright || m_contrast || m_sat)) {
        const bool sw = lutSoftwareAdjust();
        camSend(m_cam, CamEngine::CmdSetImageAdjust, sw ? 0 : m_bright * 2,
                sw ? 0 : m_contrast * 2, sw ? 0 : m_sat * 2);
    }
    if (s != SMain && s != SDev) { m_halfDown = false; m_afterShotHalf = false; }   // v83：越页不保留半按状态，防释放事件丢失后粘滞
    m_touchTapHandled = false;   // v1.22 r120 修订：切页清去重标记
    if (s != SMain) m_adjOpen = false;              // 离开主界面：收起画面调节面板
    if (s != SMain && m_count > 0) { m_countT->stop(); m_count = 0; }   // 离开主界面：取消延时倒计时（防在别的页面突然拍）
    m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0;                       // 切页：停止惯性滚动
    m_optSnap = false;
    if (s == SLut) {
        m_lutLastTapT = 0;                  // 进入LUT库：清预览区双击首击，防跨页误判
        scanLuts();                         // 重新扫描 LUT 文件
        camSend(m_cam, CamEngine::CmdSetVfPaused, true);           // r14：LUT 库是静态页 → 暂停取景器，CPU 全让给列表滑动
        if (m_lutPickPath.isEmpty() && !m_lutPickSaving && m_lutWarmT && !m_lutWarmT->isActive()) m_lutWarmT->start();   // beta：取消择图回LUT恢复常规预热
        if (wasGal && !m_lutPickPath.isEmpty() && !m_lutPickSaving && !m_lutPickHiDec && m_lutPickHiPendingPath.isEmpty() && !m_lutPickBase.isNull()) startLutPickHiRes(m_lutPickPath, -1);   // U27：从素材库取消择图回LUT后恢复被取消的高清预览底图
    }
    if (s == SSettings) { m_setSel = -1; m_setNote.clear(); camSend(m_cam, CamEngine::CmdSetVfPaused, true); }   // r97：进入设置页不默认选中第 0 项（模式）→ 左侧无高亮，右侧留空等用户点选；静态页同样暂停取景器
    if (s == SSettings) m_setScroll = 0;   // v18：每次进设置从顶项开始
    if (s == SGallery) {
        if (!wasLut) { m_lutPickGallery = false; m_lutFromGallery = false; m_galReopenPath.clear(); }   // beta：正常进入素材库清择图/来源/待重开标记；从LUT返回保存时保留
        if (m_galleryIndex) m_galleryIndex->requestStop();
        m_galScanPending = true;            // 延后扫描：先把图库页画出来（保留上次列表时立即显示骨架）
        m_galScroll = 0;
        repaint();                           // 立即显示页面，不等 QDir 扫描/停取景器
        QTimer::singleShot(0, this, SLOT(finishGalleryOpen()));
    }
    if (wasGal && s != SGallery) {
        if (m_msgT) m_msgT->stop(); m_msg.clear();   // beta：素材库内的已保存/失败提示离页即清，不在主界面补弹旧提示
        closeGallery();                     // 返回拍摄界面：彻底关闭素材库，释放内存/回收已完成解码线程
        if (s == SLut) { m_galThumbs.clear(); m_galThumbStamps.clear(); GLOG("LUTPICK released gallery in-memory thumbnail caches before full-size pick"); }   // U12：降低 pick 峰值
    }
    // 离开冲洗界面：延迟恢复取景器（防撕裂）；静态页（素材库/LUT 库/设置）保持暂停
    if (s != SDev && s != SGallery && s != SLut && s != SSettings && s != SOpt) m_resumeT->start();
    if (wasDev && s != SDev) {                       // r88：离开冲洗页 → 中止在途 job，清掉 .nr0 与所有临时文件（最终成片按选项已保留/已删）
        if (m_msgT) m_msgT->stop(); m_msg.clear();   // 2026-12-25：冲洗页的“正在删除/保存失败”等提示离页即清，不带到主取景界面
        // 性能：返回主界面前记住本次保留的最新 jpg，rail 刷新不用再全目录 Time 排序扫描（旧路径在慢卡上阻塞 UI 2–3 秒）
        if (s == SMain) {
            QString h;
            const bool outExists = !m_devOut.isEmpty() && m_devOut != m_devPath && QFileInfo(m_devOut).exists();
            if (m_devChoice == 1) { if (outExists) h = m_devOut; }
            else if (m_devChoice == 2) { if (QFileInfo(m_devPath).exists()) h = m_devPath; }
            else { if (outExists) h = m_devOut; else if (QFileInfo(m_devPath).exists()) h = m_devPath; }
            if (h.isEmpty() && !m_railLatestPrevHint.isEmpty() && QFileInfo(m_railLatestPrevHint).exists()) h = m_railLatestPrevHint;
            if (!h.isEmpty()) { m_railLatestPrevHint = m_railLatestHint; m_railLatestHint = h; }
            else m_railLatestHint.clear();
        }
        m_devLastTapT = 0; m_devNrZeroActive = false; m_devBaseCached = false; m_devConfirmAfterBg = false;   // r102：离开冲洗页 → 清双击首击/上次档恢复缓存；P1后台确认意图作废
        m_lutWorker->abortJob();                     // r88：在途定稿/预览一律作废（置 g_jobAbort + 撤销提交闸门）
        m_lutWorker->setSkipNr0(false);              // 2026-12-23：离开冲洗页复位确认跳过标记，下一张/下次调整正常允许nr0
        m_devJobId++;                                // r88：迟到回调一律作废（以前只清状态 → 成片状态可能在离开后被写回）
        m_waitFrame.image=QImage();
        m_devFinalizing = false;                     // r88：中止即不再算「定稿中」
        if (m_devFinalWatchT) m_devFinalWatchT->stop();
        m_lutWorker->clearDevBaseCache();             // 离开冲洗页：释放worker里的全尺寸LUT底图缓存
        const bool devCleanupOkOnLeave = devCleanupFiles(m_devPath, false);           // r88：*.nr0 + *.tmp<jobId>（含 worker 生成但窗口没登记的 .nr0）
        if (!devCleanupOkOnLeave) GLOG(QString("DEV leave aux cleanup FAILED -> keep last output path for later retry: %1").arg(m_devOutPath));
        m_devGraded0 = QImage();
        m_devBase = QImage(); m_devNeg = QImage(); m_devGraded = QImage(); m_devFadeBuf = QImage(); m_devVFBase = QImage(); m_devSnap = QImage();   // r125-n8：离开冲洗页释放 ~2.6MB 常驻图（m_devVFBase 从未被读）
        m_restore0Pending = false;
        m_devConfirmWait = false;                    // r28
        m_devPending = false; m_devFileReady = false; m_devPreviewStarted = false;   // 离开冲洗页 → 清当前拍摄会话标志，迟到回调不可再拉起冲洗页
        if (m_devFinalT) m_devFinalT->stop();
        m_devFinalBgPending = false;   // 离开冲洗页：后台延后的定稿待办作废（新会话不继承）
        // r67：离开冲洗页 → 读秒作废 + 清忙标志（否则边缘划走 / 读秒中离开会永久卡住快门）
        if (m_cancelT->isActive()) m_cancelT->stop();
        m_devCancel = false; m_cancelSec = 0;
        m_devBusy = false; m_anim->stop();
        m_nrReprocessAfter = false;
        m_restore0AfterFinal = false;
        m_devFinalWantsNr0 = false;
        m_devDelOutAfterSave = false;
        if (devCleanupOkOnLeave) m_devOutPath.clear();   // 审计修复：清理失败保留实际名，后续 captureOne/析构/启动 sweep 才能继续清 _LUT2+ 的 aux
        m_devOutNr = -1; m_devNrZeroAtPress = false;   // U15：会话结束后清有效档位
        // r77 + v80：回主界面 → 立即清掉拍照前/冲洗页的旧取景帧及缩放缓存，等相机线程真正送来新帧再显示；
        // 否则 SURF 3→0 到 VF 恢复的首帧之间，取景框会继续显示刚冲洗/拍照前的静态画面1秒左右。
        m_scaledFrame = -1; m_vfDisp = QImage(); m_frameSnap = QImage(); m_framesSnap = 0; m_lutLiveKey.clear();
        if (s == SMain) update(vfRect());
    }
    // 2026-12-23视觉优先：从素材库取消择图回到LUT页，先视觉就绪；静置1600ms后才Low后台预执行
    if (s == SLut && m_surf == SLut && !m_lutPickPath.isEmpty() && m_lutOn && m_lut.isValid() && !m_lutPickSaving && m_lutPickPrepId == 0) scheduleLutPickPrep();
    update();   // r55：切页只重绘，不让 buildBar/buildRail 白重建（状态变化处已 dirtyAll）
    if (m_optTransPrepared) startPreparedOptCloseTransition();
}

// 释放素材库：列表/缓存清空、停止解码定时器、回收已完成的解码线程（运行中的留给下次进入或析构收尾，绝不覆盖指针）
static void clearGalleryCards();
void PCamWindow::closeGallery()
{
    if (m_galleryIndex) m_galleryIndex->requestStop();
    m_galScanPending=false;
    m_galPendingDel.clear();
    if (m_tnmWaiting && m_tnm && m_tnmReqId >= 0) m_tnm->cancelRequest(m_tnmReqId); m_tnmWaiting = false; m_tnmReqId = -1; m_tnmReqView = -1; m_tnmReqPath.clear(); if (m_galZoomAnimT) m_galZoomAnimT->stop();   // P1：离页也清TNM与缩放动画
    m_galProbe=GalleryProbe();
    m_galLastScrollMs = 0; clearGalleryCards();
    if (m_galPhys) m_galPhys->StopPhysics();
    // 2026-12-23：缩略图内存/磁盘缓存保留（下次进入直接命中，不重解）；只清全图索引缓存和临时状态
    m_galBad.clear(); m_galFullBad.clear();
    m_galFullCache.clear(); m_galFullStamps.clear();
    m_galPaintedStamp.clear(); m_galPressStamp.clear(); m_galHiStamp.clear(); m_galFailedStamp.clear();
    m_galFull = QImage(); m_galFullIdx = -1;
    m_galView = -1;
    m_galFling = false; m_galFlingVX = 0; m_galFlingVY = 0;   // 审计修复：离库清自管惯性，重进不续跑
    if (m_galT && m_galT->interval() != 50) m_galT->setInterval(50);
    m_lutPickGallery = false;          // beta：离开素材库清择图模式
    m_galZoom = 1.0; m_galPan = QPointF(); m_galPinching = false; m_galZoomIdx = -1; m_galFitPreview.clear(); m_galHi = QImage(); m_galHiIdx = -1; m_galHiFinal = false; m_galHiRefinePending = false; m_galHiRefining = false; m_galHiMult = 0; m_galHiRetryMs = 0;
    if (m_galHiDec) { m_galHiDec->requestStop(); if (m_galHiDec->isFinished()) { delete m_galHiDec; m_galHiDec = 0; } }
    if (m_galDec) { m_galDec->requestStop(); if (m_galDec->isFinished()) { delete m_galDec; m_galDec = 0; m_galFullBusy = false; } }   // v84：离页也取消基准全图解码
    if (m_thumbDec) {
        if (m_thumbDec->isFinished()) {   // 2026-12-23：离页瞬间已解完的有效缩略图先入缓存，不因退出白渲染一次
            const bool tstop = m_thumbDec->wasStopped(); const QImage im = m_thumbDec->result(); const QString tp = m_thumbDec->path();
            const QString stamp = m_thumbDec->thumbStamp();
            delete m_thumbDec; m_thumbDec = 0;
            if (!tstop && !im.isNull() && m_galFiles.contains(tp)) {
                m_galThumbs.insert(tp, im); m_galThumbStamps.insert(tp, stamp);
                while (m_galThumbs.size() > 12) {   // 审计修复：按张数上限降到12（约9–24MB），防止40张640×480/原生大图常驻30–80MB
                    const GalleryLayout gridLayout(portrait()); const int cur = gridLayout.row(m_galScroll); QString far; int farD = -1;
                    for (QHash<QString, QImage>::const_iterator it = m_galThumbs.constBegin(); it != m_galThumbs.constEnd(); ++it) {
                        const int ix = m_galFiles.indexOf(it.key());
                        if (ix < 0) { far = it.key(); break; }
                        const int d = gridLayout.rank(ix, cur); if (d > farD) { farD = d; far = it.key(); }
                    }
                    if (far.isEmpty()) break;
                    m_galThumbs.remove(far); m_galThumbStamps.remove(far);
                }
            }
        } else m_thumbDec->requestStop();
    }   // v84：离页也取消缩略图解码；正在读的那一张读完丢弃
    // v43：若仍有在跑线程，暂留 m_galT 作“回收器”；onGalTick 的离页分支在它们结束后 delete/置0 再停定时器。
    if (!m_galHiDec && !m_galDec && !m_thumbDec) m_galT->stop();
}

QString PCamWindow::barValue(int slot) const
{
    if (slot == 0) return m_lutOn ? m_lut.name() : U("关");
    if (slot == 1) return m_flash == 0 ? U("关") : (m_flash == 1 ? U("自动") : U("开"));
    if (slot == 2) {
        return m_timer ? QString(U("%1 s")).arg(m_timer) : U("关");
    }
    if (slot == 3) {
        QSize s = m_capSizeSnap;
        QString mp = s.isValid() ? QString(U("%1M")).arg((s.width() * (qint64)s.height() + 500000) / 1000000) : QString("…");
        return QString("%1 %2").arg(mp).arg(m_aspect == 1 ? "16:9" : "4:3");
    }
    return QString();
}

void PCamWindow::barTap(int slot)
{
    if (slot == 3) {
        openOpt(6);                     // 尺寸 → 二级选择页
    }
    saveSettings(); dirtyAll();
}

// ================================================================ LUT（软件 3D LUT 套色，参考 sony-lut-camera）
// LUT 所属文件夹（相对 luts 根；根目录文件返回空串）
static QString lutFolderOf(const QString &path)
{
    const int i = path.indexOf("luts/", 0, Qt::CaseInsensitive);
    const QString s = (i >= 0) ? path.mid(i + 5) : QFileInfo(path).fileName();
    const int slash = s.lastIndexOf('/');
    return slash > 0 ? s.left(slash) : QString();
}

// 名称递增排序（localeAware：中文按拼音、英文不区分大小写，符合直觉）
static bool nameLessThan(const QString &a, const QString &b)
{
    return QString::localeAwareCompare(a, b) < 0;
}

void PCamWindow::rebuildLutVis()
{
    QVector<int> nv;
    QVector<int> cand;
    if (m_lutFolderSel == 0) {
        for (int i = 0; i < m_lutFiles.size(); i++) cand << i;     // 全部
    } else {
        const QString dir = m_lutDirs.value(m_lutFolderSel - 1);       // 越界安全返回空串
        for (int i = 0; i < m_lutFiles.size(); i++)
            if (lutFolderOf(m_lutFiles[i]) == dir) cand << i;
    }
    // r47：置顶（收藏）项排最前（按 m_lutPins 顺序：最新置顶在最上），其余保持原名称排序
    QVector<bool> used(cand.size(), false);
    for (int pi = 0; pi < m_lutPins.size(); pi++) {
        for (int c = 0; c < cand.size(); c++) {
            if (!used[c] && m_lutFiles[cand[c]] == m_lutPins[pi]) { nv << cand[c]; used[c] = true; }
        }
    }
    for (int c = 0; c < cand.size(); c++) if (!used[c]) nv << cand[c];
    const bool same = (nv == m_lutVis) && (m_lutRows.size() == nv.size());
    m_lutVis = nv;
    m_lutScroll = 0;
    if (!same) { m_lutRows.clear(); m_lutRowsSel = -9999; }   // r58：列表没变（重进 LUT 页）→ 保留行位图缓存，不再重建 71 行
}

void PCamWindow::scanLuts()
{
    const QStringList previousFiles = m_lutFiles;
    m_lutFiles.clear();
    // 递归扫描：自动识别 luts 根目录及其所有子文件夹中的 .cube 文件
    const QString root = HP("E:/Pcam/luts");
    QDirIterator it(root, QStringList() << "*.cube" << "*.CUBE", QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) m_lutFiles << it.next();
    qSort(m_lutFiles.begin(), m_lutFiles.end(), nameLessThan);      // 文件按名称递增
    if (previousFiles != m_lutFiles) {
        m_lutRows.clear(); m_lutRowsSel = -9999;
        GLOG("LUT rows invalidated: paths changed");
    }
    // 文件夹列表（根目录 + 各子文件夹，按名称递增排序），目录结构变化才重置选择（进出页面不丢失）
    QStringList dirs;
    for (int i = 0; i < m_lutFiles.size(); i++) {
        const QString fd = lutFolderOf(m_lutFiles[i]);
        if (!dirs.contains(fd)) dirs << fd;
    }
    qSort(dirs.begin(), dirs.end(), nameLessThan);                  // 文件夹按名称递增
    if (dirs != m_lutDirs) { m_lutDirs = dirs; m_lutFolderSel = 0; m_lutFoldRowsSel = -9999; }   // 目录变化：重置选择并失效左栏行缓存
    m_lutFoldScroll = 0;
    // r87：选中按完整路径保持（文件增删/重排后不错位到别的 LUT；找不到宁可关闭）
    const QString keep = !m_lutPath.isEmpty() ? m_lutPath : (m_lutSel >= 0 && m_lutSel < m_lutFiles.size() ? m_lutFiles[m_lutSel] : QString());
    if (keep.isEmpty()) { m_lutSel = -1; }
    else {
        const int at = m_lutFiles.indexOf(keep);
        if (at >= 0) { m_lutSel = at; m_lutPath = keep; }
        else if (m_lutFiles.isEmpty()) { m_lutSel = -1; if (m_lutOn) { GLOG("LUT path unavailable at scan -> turn OFF until volume is back"); m_lutOn = false; m_lutGraded = QImage(); } }   // E: 暂时离线不能伪装“已启用但无效”；路径保留
        else { m_lutSel = -1; m_lutPath.clear(); m_lutOn = false; m_lut = Lut(); m_lutGraded = QImage(); }
    }
    rebuildLutVis();
    GLOG(QString("LUTS %1 found, %2 dirs").arg(m_lutFiles.size()).arg(m_lutDirs.size()));
}

bool PCamWindow::lutApplies() const
{
    if (!m_lutOn || !m_lut.isValid()) return false;
    const QSize s = m_capSizeSnap;
    if (!s.isValid()) return false;
#ifdef PCAM_TARGET_N8
    return (qint64)s.width() * s.height() <= kLutMaxPixels;    // r122-N8：256MB RAM —— 仅 ≤9MP 套 LUT
#else
    return (qint64)s.width() * s.height() <= Q_INT64_C(12000000);   // 5/9/12MP 均套用；38MP 不套用（处理过慢）
#endif
}

bool PCamWindow::adjAvailable() const { return m_cam && ((unsigned)m_adjMaskSnap & 7) == 7; }   // r122-N8：亮度/对比/饱和三项均被设备支持才显示「调整」

// 2026-12-25：把 LUT 预览底图一次性按预览区 340×222 cover 裁切并平滑缩放。
// 初次载入、换色、高清补图和原生对比共用同一张原片卡，避免先后次序改变颜色。
static QImage lutPreviewCardFrom(const QImage &src)
{
    if (src.isNull()) return QImage();
    const QSize size=lutPreviewSize(src.size());
    if (src.size()==size) return src;
    if (src.height()>src.width())
        return src.scaled(size,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
    const int pw=size.width(), ph=size.height();
    const int iw = src.width(), ihh = src.height();
    int sx = 0, sy = 0, sw = iw, sh = ihh;
    if (iw * ph > ihh * pw) { sw = qMax(1, ihh * pw / ph); sx = (iw - sw) / 2; }
    else { sh = qMax(1, iw * ph / pw); sy = (ihh - sh) / 2; }
    QImage card(pw, ph, QImage::Format_RGB32);
    if (card.isNull()) return QImage();
    QPainter ip(&card);
    ip.setRenderHint(QPainter::SmoothPixmapTransform, true);
    ip.drawImage(QRect(0, 0, pw, ph), src, QRect(sx, sy, sw, sh));
    return card;
}


// 非线性 LUT 和平滑缩放不可交换。先按绘制区域裁切缩放，再从只读原片卡写入独立效果图。
// 只用于 340×222 预览，原生对比仍保留自己的效果图，定稿继续从原文件解码。
QImage PCamWindow::lutGradedCard(const QImage &base, const Lut &lut)
{
    if (base.isNull() || !lut.isValid()) return QImage();
    const QSize size=lutPreviewSize(base.size());
    const qint64 key = base.cacheKey();
    if (m_lutCardBase.size() != size || m_lutBaseCardKey != key) {
        m_lutCardBase = (base.size() == size) ? base : lutPreviewCardFrom(base);
        m_lutBaseCardKey = key;
    }
    if (m_lutCardBase.isNull()) return QImage();
    QImage graded;
    lut.applyInto(m_lutCardBase, graded);
    return graded;
}

// 快选只保存一个待处理目标。UI 不等待读盘，旧任务即使迟到也不能改选择、存图或切页。
void PCamWindow::cancelLutQuick(bool pause)
{
    ++m_lq.serial;
    if (m_lq.job) m_lq.job->requestStop();
    m_lq.after = LutQuick::Show;
    if (!pause) {
        m_lq.index = -1; m_lq.path.clear(); m_lq.source.clear();
        m_lq.view = LutQuick::Effect;
    }
    if (m_lq.watch && !m_lq.job) m_lq.watch->stop();
}

bool PCamWindow::leaveLutQuick(Surface target)
{
    if (!m_lq.pending() || m_surf != SLut || target == SLut) return true;
    if (m_lq.after == LutQuick::Save) return false;
    if (target == SMain && m_lq.source.isEmpty() && !m_lutPickSnapValid && m_fg) {
        m_lq.after = LutQuick::Back; update(); return false;
    }
    cancelLutQuick();   // 择图流程的返回是取消，直接由原有快照恢复。
    return true;
}

void PCamWindow::launchLutQuick()
{
    if (!m_lq.pending() || !m_fg || m_surf != SLut || m_lutPickSaving) return;
    if (!m_lq.watch->isActive()) m_lq.watch->start();
    if (m_lq.job) return;
    const QImage &base = m_lutPickBase.isNull() ? m_carBase : m_lutPickBase;
    LutQuickJob *j = 0;
    try {
        j = new LutQuickJob(m_lq.serial, m_lq.path, base);
        if (j) {
            m_lq.job = j;
            if (m_lutBaseCardKey == j->baseKey && m_lutCardBase.size() == lutPreviewSize(base.size())) j->card = m_lutCardBase;
            QHash<QString, LutMemEntry>::const_iterator hit = m_lutMem.constFind(j->path);
            if (hit != m_lutMem.constEnd()) {
                j->lut = hit.value().lut; j->size = hit.value().size; j->mtime = hit.value().mtime;
                if (hit.value().baseKey == j->baseKey) j->graded = hit.value().graded;
            }
            connect(j, SIGNAL(finished()), this, SLOT(onLutQuickTick()), Qt::QueuedConnection);
            j->start(QThread::NormalPriority);
            if (j->isRunning() || j->isFinished()) return;
        }
    } catch (...) {}
    if (j && !j->isRunning()) { m_lq.job = 0; delete j; }
    m_lutMem.clear(); m_lq.recent.clear();
    finishLutQuick(false, false);
}

void PCamWindow::rememberLutQuick(const LutQuickJob &job)
{
    LutMemEntry e;
    e.lut = job.lut; e.size = job.size; e.mtime = job.mtime;
    e.baseKey = job.baseKey; e.graded = job.graded;
    m_lutMem.insert(job.path, e);
    m_lq.recent.removeAll(job.path); m_lq.recent.prepend(job.path);
#ifdef PCAM_TARGET_N8
    const int budget = 6 * 1024 * 1024, cards = 3;
#else
    const int budget = 8 * 1024 * 1024, cards = 4;
#endif
    // 65³ 比 33³ 表大得多，按实际字节逐出旧项，不再到 32 个整批清空。
    int used = 0;
    for (int i = 0; i < m_lq.recent.size(); ++i) {
        LutMemEntry &item = m_lutMem[m_lq.recent.at(i)];
        if (i >= cards) item.graded = QImage();
        const int n = item.lut.size();
        used += n*n*n*6 + item.graded.byteCount();
        if (used > budget || i >= 32) {
            while (m_lq.recent.size() > i) m_lutMem.remove(m_lq.recent.takeLast());
            break;
        }
    }
}

void PCamWindow::onLutQuickTick()
{
    if (m_lq.pending() && m_fg && m_surf == SLut && m_lq.age.elapsed() >= 15000)
        finishLutQuick(false, true);   // 即使 finished 与看护事件同时到达，也不能提交逾期结果
    LutQuickJob *j = m_lq.job;
    // Qt 4 可能先投递 finished 再撤销 isRunning；下轮重试，取消/离页也收回旧任务。
    if (j && sender() == j && j->isRunning()) {
        QTimer::singleShot(1, this, SLOT(onLutQuickTick()));
        return;
    }
    if (j && !j->isRunning()) {
        m_lq.job = 0;
        if (m_lq.pending() && j->serial == m_lq.serial && m_fg && m_surf == SLut && !m_lutPickSaving) {
            if (m_lq.index >= m_lutFiles.size() || m_lutFiles.at(m_lq.index) != j->path ||
                m_lq.path != j->path || m_lq.source != m_lutPickPath) {
                cancelLutQuick(); update();
            } else if (!j->isFinished() || !j->ok) {
                finishLutQuick(false, false);
            } else {
                try { rememberLutQuick(*j); }
                catch (...) { m_lutMem.clear(); m_lq.recent.clear(); }   // 缓存分配失败不影响本次有效结果
                const QImage &base = m_lutPickBase.isNull() ? m_carBase : m_lutPickBase;
                if (base.cacheKey() == j->baseKey) {
                    if (!j->card.isNull()) { m_lutCardBase = j->card; m_lutBaseCardKey = j->baseKey; }
                    if (!m_lutPickPath.isEmpty() && m_lut.dataKey() != j->lut.dataKey() &&
                        (m_lutPickPrepId || m_lutPickPrepReady || !m_lutPickPrepTmp.isEmpty())) cancelLutPickPrep();
                    m_lut = j->lut; m_lutGraded = j->graded;
                    GLOG(QString("LUT quick idx=%1 cached=%2 ms=%3").arg(m_lq.index).arg(j->cached ? 1 : 0).arg(m_lq.age.elapsed()));
                    finishLutQuick(true, false);
                }   // 高清底图刚换入：复用已解析的表，按新底图重新生成效果卡。
            }
        }
        delete j;
    }
    if (!m_lq.pending() || !m_fg || m_surf != SLut || m_lutPickSaving) {
        if (!m_lq.job) m_lq.watch->stop();
        return;
    }
    launchLutQuick();
}

void PCamWindow::syncLutChoice(bool persist)
{
    const bool swA = lutSoftwareAdjust();
    camSend(m_cam, CamEngine::CmdSetImageAdjust, swA ? 0 : m_bright * 2, swA ? 0 : m_contrast * 2, swA ? 0 : m_sat * 2);
    if (persist) scheduleSaveSettings();
    dirtyAll();
}

void PCamWindow::finishLutQuick(bool ok, bool timeout)
{
    const int idx = m_lq.index, after = m_lq.after, view = m_lq.view;
    const QString file = m_lq.path;
    const bool persist = m_lq.persist && !m_lutPickSnapValid;
    cancelLutQuick();
    if (!ok) {
        m_lutMem.remove(file); m_lq.recent.removeAll(file);
        // 择图失败不能让下一次保存误用旧表。普通库单次加载失败保留之前的有效选择。
        if (!m_lutPickPath.isEmpty() || file == m_lutPath) setLut(-1, false);
        m_lutPickNote = timeout ? (m_langEn ? QString::fromLatin1("LUT timeout. Retry") : U("LUT 加载超时，请重试")) : U("LUT 加载失败");
        m_lutPickNoteT->start(5000); dirtyAll(); return;
    }
    // 新表成功提交后才替换对比记忆。失败、取消或切后台时保留原先选择。
    m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear(); m_lutNativeChosen = false;
    m_lutOn = true; m_lutSel = idx; m_lutPath = file;
    m_lutPickNote.clear(); m_lutPickNoteT->stop();
    if (view != LutQuick::Effect) {
        m_lutPrev = m_lut; m_lutPrevSel = idx; m_lutPrevPath = file; m_lutPrevGraded = m_lutGraded; m_lutPrevValid = true;
        m_lutNativeChosen = view == LutQuick::Native;
        m_lut = Lut(); m_lutOn = false; m_lutSel = -1; m_lutPath.clear(); m_lutGraded = QImage();
    }
    syncLutChoice(persist);
    if (after == LutQuick::Back) { openSurface(SMain); return; }
    if (after == LutQuick::Save) { startLutPickSave(); return; }
    if (after == LutQuick::Pick) { lutsTap(QPoint(570, 24)); return; }
    if (!m_lutPickPath.isEmpty() && m_lutOn) scheduleLutPickPrep();
}

void PCamWindow::setLut(int idx, bool persist)
{
    if (m_lutPickSaving) return;
    m_lutPickNote.clear(); m_lutPickNoteT->stop();
    if (idx < 0 || idx >= m_lutFiles.size()) {
        cancelLutQuick();
        if (!m_lutPrevValid) m_lutNativeChosen = false;
        m_lut = Lut(); m_lutOn = false; m_lutSel = -1; m_lutPath.clear(); m_lutGraded = QImage();
        syncLutChoice(persist);
        if (m_surf == SLut && !m_lutPickPath.isEmpty() && !m_lutPrevValid) cancelLutPickPrep();
        return;
    }
    if (m_lq.pending() && m_lq.index == idx && m_lq.path == m_lutFiles.at(idx) && m_lq.source == m_lutPickPath) {
        m_lq.view = LutQuick::Effect; update(); return;
    }
    cancelLutQuick();
    m_lutPickPrepDebounceT->stop();
    if (!m_lutPickPath.isEmpty() && m_lutPickPrepPath != m_lutFiles.at(idx) &&
        (m_lutPickPrepId || m_lutPickPrepReady || !m_lutPickPrepTmp.isEmpty())) cancelLutPickPrep();
    m_lq.index = idx; m_lq.path = m_lutFiles.at(idx); m_lq.source = m_lutPickPath;
    m_lq.persist = persist; m_lq.age.start();
    update(); launchLutQuick();
}

void PCamWindow::applyLutTo(const QString &path)
{
    if (m_surf == SDev && (path != m_devPath || !m_devBusy || !m_devFileReady)) return;
    if (m_surf != SMain && m_surf != SDev) { GLOG(QString("applyLutTo skipped on surf=%1 (protect LUT prep / non-dev page)").arg((int)m_surf)); return; }
    if (m_lutPickPrepId > 0 && !m_lutPickPrepReady) { GLOG("applyLutTo skipped: LUT pick prep active (do not revoke its gate)"); return; }
    if (!m_lut.isValid()) {
        // LUT 在任务提交前被关闭：恢复冲洗界面，避免「正在写入…」永久转圈
        m_devBusy = false; m_devStage = 0; m_anim->stop();
        if (m_surf == SDev) { m_devShowLut = false; dirtyAll(); }
        return;
    }
    const QString gpath = devOutputPath();
    m_devJobId++;
    m_lutWorker->clearQueue();   // r87：队列只保留最新 job（旧 job 回调本就全作废，别再逐个跑）
    m_devJobNr = m_nr;   // r84：记住这个 job 的 nr
    if (!m_lutWorker->submit(m_lut, path, gpath, false, m_jpegQ, m_nr, false, m_devJobId, QByteArray(), false, false, false, m_bright, m_contrast, m_sat, m_grainEnabled)) {
        GLOG(QString("LUT disk preview REJECTED id=%1").arg(m_devJobId));
        if (m_surf == SDev) lutDone(path, gpath, false, m_devJobId, false);
        return;
    }
    GLOG(QString("LUT preview job submitted %1 id=%2").arg(path).arg(m_devJobId));
}

// r15：降噪滑块改动 / 松手 → 用当前 m_nr 重新冲洗当前照片（后台线程：load → 预览 → LUT → 降噪 → 保存）
void PCamWindow::nrReprocess()
{
    if (m_surf == SDev && m_devDiscardPending) {
        if (m_discardRawDone) return;
        m_discardRequested=false; m_devChoice=0;
        m_devDiscardPending=false; m_devDiscardTries=0; m_devDiscardWaitClock=GosClock();
        if (m_devDiscardT) m_devDiscardT->stop();
        GLOG("DEV discard pending cancelled by NR adjust"); }
    if (m_surf != SDev || m_devBusy || m_devConfirmWait || m_devPending || m_devPath.isEmpty() || m_devCancel) return;
    m_devNrZeroActive = false;   // 新的NR参数/重处理开始：按新的实际m_nr执行
    m_lutWorker->setSkipNr0(false);   // 用户又开始调参/需要nr0
    if (!(m_lutOn && m_lut.isValid() && lutApplies())) return;
    if (m_nr == 0) { m_nrReprocessAfter = false; return; }   // r84：m_nr==0 绝不重冲洗（归零走 nrRestore0 的备份恢复）
    m_restore0AfterFinal = false;                   // r84：改滑非 0 → 不再等归零那份备份
    m_restore0Pending = false;                      // r38：改滑到非 0 → 作废掛起的歸零恢復
#ifdef PCAM_TARGET_N8
    // 2026-12-26 N8性能：旧的全尺寸 NR 还在跑时先中止，把 CPU 让给主线程即时预览；0档定稿正在产.nr0 的情况除外（沿用下方保护）
    if (m_devBaseCached) {
        const bool zeroFinalNeeded = m_devFinalizing && !m_devFinalT->isActive() && m_devFinalNr == 0 && m_devFinalWantsNr0;
        if (!zeroFinalNeeded && (m_devFinalizing || m_devFinalT->isActive())) {
            m_lutWorker->abortJob();
            m_devJobId++;
            m_devFinalizing = false;
            m_devFinalT->stop();
            m_devOut.clear(); m_devOutNr = -1;
            GLOG("N8: abort old full-size NR before instant preview (free CPU for UI)");
        }
    }
#endif
    // r86：每一次非 0 档 NR 改动都先「用缓存的 0 档 480 预览就地套 NR」立刻换图（统一即时反馈）。
    //      必须在下面的 g_jobAbort=true 之前做 —— nrApply 也看 g_jobAbort（否则会中途 return 只剩旧图）。
    if (!m_devGraded0.isNull()) {
        QImage pv0 = m_devGraded0;
        const int fw0 = previewDisplayWidth(m_devPath);
        const bool pvOk = nrApplyNoAbort(pv0, m_nr, fw0, m_jpegQ, nrSeedFor(m_devPath, m_nr), m_grainEnabled);   // r93：主线程即时预览不受 g_jobAbort 影响；质量参数与当前画质一致
        if (pvOk) { m_devGraded = pv0; GLOG(QString("NR %1: instant preview from cached 0-level ok=1").arg(m_nr)); }   // 2026-12-23：以前忽略返回值，失败也会把0档图当调整预览
        else GLOG(QString("NR %1: instant preview FAILED (kept previous preview; final still uses latest NR)").arg(m_nr));
    }
    if (!m_devBaseCached && (m_devFinalizing || m_devFinalT->isActive())) {
        // 2026-12-23：全尺寸LUT底图构建中——不中止它（否则又要重解原图+LUT）；视觉已用上面480即时预览更新，
        // 不锁UI、不排800预览；若首轮定稿timer还没开跑，则让它立刻用最新m_nr开跑（LUT底图只建一次，NR在其上）。
        m_devOut.clear(); m_devOutNr = -1;
        if (m_devFinalT->isActive() && !m_devFinalizing) { m_devFinalT->stop(); m_devFinalT->start(0); }
        dirtyAll();
        GLOG(QString("NR %1: full-size LUT base pending/in progress; instant 480 preview only; latest NR queued (no abort)").arg(m_nr));
        return;
    }
    if (m_devBaseCached) {
        // 2026-12-23（10:32日志修复）：全尺寸LUT底图已缓存，但正在跑的定稿若还是 nr==0 且要产 .nr0，千万不要abort！
        // 它正在保存的0档成片/预NR备份正是后续NR≠0定稿需要的nr0。中止后JPEG保存仍会跑完但gate丢弃→下一个NR任务又花整次Q100
        // 保存做pre-NR .nr0（日志：id11多花7.6秒pre-NR保存、确认被拖到24秒）。放它完成，lutDone的mismatch块会立刻用底图续跑最新NR。
        if (m_devFinalizing && !m_devFinalT->isActive() && m_devFinalNr == 0 && m_devFinalWantsNr0) {
            m_devOut.clear(); m_devOutNr = -1;
            GLOG(QString("NR %1: zero-level final in flight will produce nr0 -> let it finish, latest NR follows via lutDone mismatch (skip redundant pre-NR JPEG save)").arg(m_nr));
            dirtyAll();
            return;
        }
        // 2026-12-23：底图已缓存且没有上述0档备份在产出时——每次新NR立即中止旧NR任务（worker会删自己的temp；底图m_devBase保留），
        // 立即从底图复制一份做最新NR；不再提交800预览job（视觉已由上面缓存0档480即时预览更新），无重复解码/LUT。
        if (m_devFinalizing || m_devFinalT->isActive()) {
            m_lutWorker->abortJob();                   // 中止旧NR并撤销其提交闸门
            m_devJobId++;                               // 旧回调作废
            m_devFinalizing = false;
            m_devFinalT->stop();
        }
        m_devOut.clear(); m_devOutNr = -1;
        GLOG(QString("NR %1 -> abort old NR; start latest full-size NR immediately on cached LUT base (no preview job)").arg(m_nr));
        submitDevFinal();                               // 立即入队；worker复用全尺寸底图，只做NR+编码
        dirtyAll();
        if (!m_devFinalizing) GLOG("NR cached-base final not started immediately (deferred by guard/timer)");
        return;
    }
    // 保底旧路径（仅异常/初始状态走到）：完整预览→定稿
    if (m_devFinalizing || m_devFinalT->isActive()) {   // r28：打断还在跑的全尺寸定稿（按旧 nr）→ 走新的一轮
        m_lutWorker->abortJob();                       // r87：锁内：只在 worker 真在跑时置中止位 + 丢排队旧 job
        m_devJobId++;                                   // 旧 job 的迟到回调一并作废
        m_devFinalizing = false;
        m_devFinalT->stop();
    }
    m_devOut.clear(); m_devOutNr = -1;                  // 旧定稿作废
    m_devBusy = true; m_devStage = 0; m_devFade = false; m_devRefine = true;
    m_anim->start();
    dirtyAll();
    GLOG(QString("NR %1 -> re-develop %2").arg(m_nr).arg(m_devPath));
    applyLutTo(m_devPath);                             // 预览 job（800 宽小图）
}

// r17/r38：降噪滑块回到 0 —— 不重新运算：直接恢复 0 档备份的成片文件与预览（0 档结果在首次冲洗后已保存）
void PCamWindow::nrRestore0()
{
    if (m_surf == SDev && m_devDiscardPending) {
        if (m_discardRawDone) return;
        m_discardRequested=false; m_devChoice=0;
        m_devDiscardPending=false; m_devDiscardTries=0; m_devDiscardWaitClock=GosClock();
        if (m_devDiscardT) m_devDiscardT->stop();
        GLOG("DEV discard pending cancelled by NR back to 0"); }
    if (m_surf != SDev || m_nr != 0) return;                // 又滑走了 → 作废
    m_lutWorker->setSkipNr0(false);                        // 归零/后续可能继续调参：nr0仍需正常产出
    m_devNrZeroActive = false;   // 滑块实际归零：当前档就是0
    m_nrReprocessAfter = false;                              // r84：归零 → 不能再让 lutDone 的 flag 触发重冲洗
    m_restore0AfterFinal = false;
    if (m_devOutPath.isEmpty()) {
        m_nr0Path.clear();
        if (!m_devGraded0.isNull()) m_devGraded = m_devGraded0;
        setMsg(U("保存失败：没有可用文件名")); dirtyAll(); return;
    }
    if (!m_devFinalizing && !m_devBusy && m_devOutNr == 0 && devOutputFileValid(m_devOut)) {
        // 第二轮：NR 被跳过时盘上已是有效 0 档成片（无 .nr0 备份）；滑回 0 直接采用，不再重冲洗
        m_devFinalNr = 0;
        if (!m_devGraded0.isNull()) m_devGraded = m_devGraded0;
        dirtyAll();
        GLOG("NR back to 0 -> reuse existing 0-level final (NR fallback)");
        return;
    }
    if (m_nr0Path.isEmpty() || !QFile::exists(m_nr0Path)) {
        // r78：窗口没登记时也找一下 worker 由 NR 前中间结果存下来的 .nr0
        const QString guess = devOutputPath() + ".nr0";
        if (QFile::exists(guess)) m_nr0Path = guess;
        else {
            if (m_devFinalizing && (m_devFinalNr == 0 || m_devFinalWantsNr0)) {
                // r84：在跑的定稿会交付 0 档结果（nr==0 成片，或 nr!=0 定稿在 NR 之前存的 .nr0）→ 等它，不要中止、不要重冲洗
                m_restore0AfterFinal = true;
                m_devBusy = true;
                if (!m_devGraded0.isNull()) m_devGraded = m_devGraded0;
                m_anim->start();   // r92：这个等待分支以前没 start 动画 → 「照片冲洗中…」转圈不转（而且 graded0 为空时完全不刷新）
                dirtyAll();
                GLOG("NR back to 0 -> waiting in-flight final to deliver nr0 backup");
                return;
            }
            // r86：真没备份 → 中止手上的活，按 0 档重新冲洗一遍（r84 起 nrReprocess() 在 m_nr==0 时直接 return，不能再用它）
            m_devOut.clear(); m_devOutNr = -1;
            if (!m_devGraded0.isNull()) m_devGraded = m_devGraded0;
            if (m_lutOn && m_lut.isValid() && lutApplies()) {
                m_lutWorker->abortJob();
                m_devJobId++;
                m_devFinalizing = false;
                m_devFinalT->stop();
                m_restore0Pending = false;
                m_devBusy = true; m_devStage = 0; m_devFade = false; m_devRefine = true;
                m_anim->start();
                dirtyAll();
                GLOG("NR back to 0 -> no nr0 backup, re-develop 0");
                applyLutTo(m_devPath);
            } else {
                m_devBusy = false; m_devFinalizing = false; m_devFinalT->stop();
                m_devStage = 3; dirtyAll();
            }
            return;
        }
    }
    if (m_devBusy || m_devFinalizing || m_devFinalT->isActive() || m_lutWorker->busy()) {
        // r91：r88 之后 worker 中止只会删自己的 tmp（不再删 dst），而且 abortJob 已撤销提交闸门（不能再把 tmp rename 回 dst）→
        //      不用再等 worker 收尾！中止后立刻走下面的 .nr0 原子恢复 → 双击归零瞬间完成，
        //      不再出现「点击 看原图/看成片」按钮置灰 1~2 秒、无法点击的问题（r82 的 80ms 轮询等待已去掉）。
        m_lutWorker->abortJob();
        m_devJobId++;
        m_devFinalizing = false;
        m_devFinalT->stop();
        if (!m_devGraded0.isNull()) m_devGraded = m_devGraded0;
        GLOG("NR back to 0 -> abort in-flight work, restoring now (no wait)");
    }
    m_restore0Pending = false;
    const QString dst = devOutputPath();
    // r88：恢复也走 temp + rename（同卷原子替换）：先完整写 <dst>.tmp<jobId>，成功才删旧 dst 并改名。
    //      复制失败时旧 dst 不会再被提前删掉。
    if (!devAtomicCopy(m_nr0Path, dst, m_devJobId)) {
        GLOG("NR back to 0 -> restore copy FAILED -> re-develop 0");
        m_devOut.clear(); m_devOutNr = -1;                  // r89：不能保留「成片就绪」假象（confirm 会以为 dst 还在）
        m_devBusy = false;
        if (m_lutOn && m_lut.isValid() && lutApplies()) {
            m_lutWorker->abortJob();
            m_devJobId++;
            m_devFinalizing = false; m_devFinalT->stop();
            m_restore0Pending = false;
            m_devBusy = true; m_devStage = 0; m_devFade = false; m_devRefine = true;
            m_anim->start(); dirtyAll();
            applyLutTo(m_devPath);
        } else { m_devStage = 3; dirtyAll(); }
        return;
    }
    m_devOut = dst; m_devOutNr = 0; m_devFinalNr = 0;
    m_devGraded = m_devGraded0;
    m_devStage = 3; m_devBusy = false; m_devFinalizing = false; m_devFade = false;
    m_anim->stop();
    // r100：不再在主线程无锁清 g_jobAbort（worker 可能还在跑；由 LutWorker::run 在锁内 idle 时清）。
    //       r93 后主线程的实时预览/nr 即时预览已不读该标志（applyInto(...,0) / nrApplyNoAbort），无需在此复位。
    GLOG("NR back to 0 -> restore saved 0-level result (no recompute)");
    dirtyAll();
}

void PCamWindow::lutStage(const QString &src, int st, int jobId)
{
    if (jobId != m_devJobId || src != m_devPath) return;      // r28：jobId 校验，陈旧回调丢弃
    if (st == 99) {                                            // worker 提前回调：pre-NR .nr0 已提交（不是真实stage，不改m_devStage）
        const QString bkn = devOutputPath() + ".nr0";
        if (QFile::exists(bkn)) m_nr0Path = bkn;
        GLOG("NR0 pre-NR backup ready (main)");
        if (m_devNrZeroActive && m_devConfirmWait && !m_devCancel && m_devFinalizing && m_devFinalNr != 0) {
            // 当前生效0档且在等定稿：nr0已就绪，立即中止剩余NR/调整档保存，复制nr0→最终名并按已选保留项离开（不重跑参数）
            m_lutWorker->abortJob();
            m_devJobId++;
            m_devFinalizing = false; m_devFinalT->stop(); m_devOut.clear(); m_devOutNr = -1;
            if (m_devFinalWatchT) m_devFinalWatchT->stop();
            const QString dst99 = devOutputPath();
            if (!m_nr0Path.isEmpty() && devAtomicMoveOrCopy(m_nr0Path, dst99, m_devJobId)) {
                m_devOut = dst99; m_devOutNr = 0; m_devFinalNr = 0; m_devConfirmWait = false; m_anim->stop();
                if (!QFile::exists(m_nr0Path)) m_nr0Path.clear();
                GLOG("DEV confirm zero -> early materialized 0 output from pre-NR nr0 (abort remaining NR)");
                finishDevConfirmed();
                return;
            }
            m_devConfirmWait = false; m_anim->stop();
            GLOG("DEV confirm zero -> early nr0 materialize FAILED; stay dev for retry");
            dirtyAll();
            return;
        }
        return;
    }
    if (st == 98) {                                            // worker通知：全尺寸LUT底图已缓存（不是真实stage）
        m_devBaseCached = true;
        GLOG("DEV full-size LUT base ready -> cached for latest NR final (no decode/LUT redo)");
        return;
    }
    m_devStage = st;
    if (st == 2) {
        // 预览成片到达 → 立即解锁 UI；首轮全尺寸定稿立即后台启动
        const qint64 tnow = QDateTime::currentMSecsSinceEpoch();
        // 3秒仪式感：优先沿用相机实拍快照启动的负片→正片渐显；若尚未启动，则用真实原片负片→真实成片兜底启动
        if (m_devRefine) m_devFade = false;
        else if (devFadeEnabled() && m_devFadeS == 0 && !m_devGraded.isNull()) {
            m_devFade = true; m_devFadeS = tnow; m_devFadeStart.start(); m_devFadeDur = 3000; m_devFadeFrom = QImage();
            if (m_anim && !m_anim->isActive()) m_anim->start();
            GLOG("DEV PREVIEW ready -> start 3s fade from actual negative");
        }
        int delay = m_devBaseCached ? 650 : 0;
        m_devBusy = false;
        m_anim->start();
        GLOG(QString("PREVIEW ready -> unlock, fade=%1 fadeS_in=%2ms").arg(m_devFade ? 1 : 0).arg(m_devFadeS - tnow));
        m_devFinalT->start(delay);
    }
    if (m_surf == SDev) update(vfRect());
}

// 后台线程回传的缩放预览图（主线程只绘制，不解码不套色，动画不再卡顿）
void PCamWindow::onDevPreviews(const QString &src, const QImage &base, const QImage &neg, const QImage &graded, int jobId)
{
    if (jobId != m_devJobId || !m_devBusy || src != m_devPath) return; // r28：jobId 校验，陈旧回传丢弃
    if (m_devStage == 0) {                      // r30：第一波（负片波）只更新 base/neg
        m_devBase = base; m_devNeg = neg;
        if (devFadeEnabled() && !m_devRefine && !m_devFade && m_devFadeS == 0 && !neg.isNull()) {
            // 无相机快照可用时的兜底：同样用真实原片的负片→真实成片做3秒仪式感（起点是实际JPEG像素）
            m_devFade = true; m_devFadeS = QDateTime::currentMSecsSinceEpoch(); m_devFadeStart.start(); m_devFadeDur = 3000; m_devFadeFrom = QImage();
            if (m_anim && !m_anim->isActive()) m_anim->start();
            GLOG("DEV actual preview base ready -> start 3s fade from actual negative");
        }
        if (m_surf == SDev) update(vfRect());
        return;
    }
    m_devBase = base; m_devNeg = neg; m_devGraded = graded;
    if (!graded.isNull()) m_devVFBase = QImage();
    if (m_devJobNr == 0) m_devGraded0 = graded;   // r78/r84：按 job 提交时的 nr 判 0 档（不能看当前 m_nr，拖动中已变）
    if (devFadeEnabled() && !m_devRefine && !m_devFade && m_devFadeS == 0 && !graded.isNull()) {
        // 兜底：真正成片预览到达才开始3秒负片→成片渐显（起点用真实原片负片，不用取景帧）
        m_devFade = true; m_devFadeS = QDateTime::currentMSecsSinceEpoch(); m_devFadeStart.start(); m_devFadeDur = 3000; m_devFadeFrom = QImage();
        if (m_anim && !m_anim->isActive()) m_anim->start();
        GLOG("DEV real graded preview ready -> start 3s fade from actual negative");
    }
    // The matching graded image and its stage are one UI delivery.
    lutStage(src, 2, jobId);
}

// 延迟恢复取景器：冲洗完成/离开冲洗界面后稍等再重启取景器，避开引擎捕获回调窗口，防止界面撕裂闪烁
void PCamWindow::resumeVf()
{
    if (!m_fg) return;   // v83：已切后台不恢复取景器
    if (m_surf == SDev || m_surf == SGallery || m_surf == SLut || m_surf == SSettings || m_surf == SOpt) return;   // r123-N8：SOpt 也暂停
    camSend(m_cam, CamEngine::CmdSetVfPaused, false);
    m_scaledFrame = -1;                      // r77：恢复取景器 → 丢弃旧的缩放帧缓存，下一帧一定重新取景
    m_vfDisp = QImage();
    update(vfRect());
    m_relockT->start();                                  // 取景器恢复后静默锁焦：按快门时不再现对焦（单飞定时器合并重复调度）
}

// 静默自动锁焦：回到拍摄界面/取景器恢复后提前对好焦，按快门直接拍摄（消除快门时二次对焦与拉风箱感）
void PCamWindow::afRelock()
{
    if (!m_fg) return;   // v83：后台不发起静默对焦
    if ((m_surf != SMain && m_surf != SOpt) || m_count > 0) return;   // 普通选项页内换对焦档也要真的跑 AF
    if (m_camState != CamEngine::Ready) return;
    if (!m_hasAfSnap != 0) return;             // r122-N8：无 AF → 不做静态锁焦
    if (m_af != 0) return;                              // v4：只有 Idle 才允许自动预对焦。成功(2)/失败(3)/进行(1)都不自动重开，锁就保持住
    const qint64 zoomAge=QDateTime::currentMSecsSinceEpoch()-m_zoomSendMS;
    if (m_zoomSwApp || m_zoomT->isActive() || (m_zoomInFlight && zoomAge>=0 && zoomAge<500)) {
        m_relockT->start(); return;
    }
    if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }   // 静默自动对焦：触摸临时亮灯结束（夜景常开则保持）
    m_shootAfterAf = false;
    startAf(m_afPt.isNull() ? vfRect().center() : m_afPt);   // v4：回到/拍后/恢复后沿用用户已选点；从未选点才用中心
}

// 「全部不保留」读秒：5 秒内点 X 中断，倒计时结束删除原片+成片
// r98：彻底放弃当前照片 —— 原片 + 成片 + .nr0/.tmp 全删，立即退出冲洗页。
//      「全部不保留」读秒到点 与 读秒面板里的「全部删除」按钮 共用（U23：文案已与彻底删除行为一致）。
void PCamWindow::devDiscardAll()
{
    clearDevZoom();
    m_discardRequested = true;   // 第二轮：用户已明确“全部不保留”；清理未完成前不得被当作普通“原片不可用”放行
    if (m_devDiscardT) m_devDiscardT->stop();
    m_devDiscardPending = false;
    m_cancelT->stop();
    m_devCancel = false;
    m_devFinalT->stop();
    if (m_devFinalWatchT) m_devFinalWatchT->stop();
    // r88：不管在跑的是定稿还是预览，一律中止并作废旧 jobId（g_jobAbort + 撤销提交闸门）；
    //      之后 worker 既不能把 temp rename 回来，也不会再回调 lutDone。
    m_lutWorker->abortJob();
    m_devJobId++;
    m_devFinalizing = false;
    m_devConfirmWait = false;
    m_anim->stop();
    // 审计修复(真机21:38)：取消保存时worker正img.load读原片，立即remove必失败；等worker结束再自动重试
    if (devZoomReading() || (m_lutWorker && m_lutWorker->busy())) {
        m_devBusy = false; m_devStage = 3;
        setMsg(U("正在删除…"));
        GLOG("DEV discard deferred: LUT worker still decoding source -> retry after idle");
        if (!m_devDiscardWaitClock.isValid()) m_devDiscardWaitClock.start();
        m_devDiscardPending = true;
        if (m_devDiscardT) m_devDiscardT->start(50);
        dirtyAll();
        return;
    }
    // U25：原片删除必须真正成功；失败则保留会话与状态，提示后允许重试。
    if (!m_discardRawDone && m_devOut != m_devPath && !m_devPath.isEmpty()) {
        const bool absent=confirmedMissing(m_devPath);
        const bool owned=!absent && devOwns(m_devPath);
        if (!absent && !owned && (!lutInputStamp(m_devPath).isEmpty() || m_devDiscardTries>=3)) {
            // No deletion has been committed. Leave both copies in place and
            // disarm the request, including the destructor's pending cleanup.
            m_discardRequested=false;
            m_devDiscardTries=0; m_devDiscardWaitClock=GosClock();
            m_devBusy=false; m_devPending=false; m_devFileReady=false; m_devPreviewStarted=false;
            openSurface(SMain);
            setMsg(U("原片不可用，未删除成片"));
            return;
        }
        if (!absent && (!owned || !removeFileChecked(m_devPath, "DEV discard original"))) {
            // 2026-12-25：取消全尺寸保存后马上删原片，偶尔仍被刚结束的保存/解码线程短暂占用（日志 12-24 13:09、12-25 13:49/13:50）。
            // 不立即弹“删除失败”：保持“正在删除…”并在 200ms 后自动重试最多 3 次；成功后继续；失败才报。
            if (m_devDiscardTries < 3) {
                ++m_devDiscardTries;
                m_devBusy = false; m_devStage = 3;
                setMsg(U("正在删除…"));
                if (!m_devDiscardWaitClock.isValid()) m_devDiscardWaitClock.start();
                m_devDiscardPending = true;
                if (m_devDiscardT) m_devDiscardT->start(200);
                GLOG(QString("DEV discard original busy -> retry %1/3 in 200ms path=%2").arg(m_devDiscardTries).arg(m_devPath));
                dirtyAll();
                return;
            }
            m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock();
            m_discardRequested=false; m_devChoice=0;
            m_devBusy = false; m_devStage = 3;
            setMsg(U("原片删除失败，请重试"));
            GLOG(QString("DEV discard original delete FAILED -> stay dev path=%1").arg(m_devPath));
            dirtyAll();
            return;
        }
        m_discardRawDone = true;
        m_devDiscardTries = 0;   // 只在原片阶段完成时切换预算，保留总起点
    }
    // r88：成片按「派生名」删（m_devOut 可能因重冲洗已清空，但磁盘上还留着上一版 *_LUT.jpg），
    //      并一并清掉 .nr0 与所有 *.tmp<jobId>（含 worker 刚写完还没登记的）
    const bool cleaned = devCleanupFiles(m_devPath, true);
    m_devOut.clear(); m_devOutNr = -1;
    if (!cleaned) {   // U25 审计修复：清理失败不离页（否则 wasDev 的 removeFinal=false 会把幸存的 .old 还原→已删文件复活）；留在本页可重试
        if (m_devDiscardTries < 3) {   // 2026-12-25：派生清理失败同样保留“正在删除…”短暂重试；原片已真删，不会复活
            ++m_devDiscardTries;
            m_devBusy = false; m_devStage = 3;
            setMsg(U("正在删除…"));
            if (!m_devDiscardWaitClock.isValid()) m_devDiscardWaitClock.start();
            m_devDiscardPending = true;
            if (m_devDiscardT) m_devDiscardT->start(200);
            GLOG(QString("DEV discard aux cleanup busy -> retry %1/3 in 200ms path=%2").arg(m_devDiscardTries).arg(m_devPath));
            dirtyAll();
            return;
        }
        m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock();
        m_devBusy = false; m_devStage = 3;
        setMsg(U("清理文件失败，请重试"));
        GLOG(QString("DEV discard aux cleanup FAILED -> stay dev (no wasDev restore) path=%1").arg(m_devPath));
        dirtyAll();
        return;
    }
    m_devPending = false; m_devFileReady = false; m_devPreviewStarted = false;   // 原片已确实删除且派生清理成功后才作废当前拍摄会话
    m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock();
    m_discardRequested = false;
    openSurface(SMain);
}

void PCamWindow::retryDevDiscard()
{
    if (m_surf != SDev || m_devPath.isEmpty() || !m_devDiscardPending) { if (m_devDiscardT) m_devDiscardT->stop(); m_devDiscardPending = false; m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock(); return; }
    const qint64 waited = m_devDiscardWaitClock.elapsed();
    const bool workerDead = (m_lutWorker && m_lutWorker->isFinished());
    if (!m_devDiscardWaitClock.isValid() || waited >= 12000 || workerDead) {
        // 2026-12-25：等待 worker/删除重试的独立总超时（12s，或 worker 线程已死）→ 必须解锁并提示重试，不能永久停在“正在删除…”。
        if (m_devDiscardT) m_devDiscardT->stop();
        m_devDiscardPending = false; m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock();
        if (!m_discardRawDone) { m_discardRequested=false; m_devChoice=0; }
        m_devBusy = false; m_devStage = 3;
        setMsg(U("删除失败，请稍后重试"));
        GLOG(QString("DEV discard wait TIMEOUT after %1ms workerDead=%2 workerBusy=%3 -> unlock (no late delete; user may retry) path=%4").arg(waited).arg(workerDead ? 1 : 0).arg(m_lutWorker && m_lutWorker->busy() ? 1 : 0).arg(m_devPath));
        if (m_surf == SDev) dirtyAll();
        return;
    }
    if (devZoomReading() || (m_lutWorker && m_lutWorker->busy())) return;
    if (m_devDiscardT) m_devDiscardT->stop();
    m_devDiscardPending = false;
    GLOG(QString("DEV discard retry -> worker idle, continue delete wait=%1ms").arg(waited));
    devDiscardAll();
}

void PCamWindow::onCancelTick()
{
    if (m_surf != SDev || !m_devCancel) { m_cancelT->stop(); m_devCancel = false; return; }   // r67：已离开冲洗页 → 停表，绝不删片
    if (!m_fg || m_cancelSec<=0) { m_cancelT->stop(); return; }
    if (--m_cancelSec <= 0) { devDiscardAll(); return; }
    if (m_surf == SDev) dirtyAll();
}

// beta：择图套色后台保存完成。校验发起时的src/dst/jobId；成功后清自选图回默认示例图并恢复「择图套色」，当前LUT选择保留。
// 竖图在 GalDec 按 EXIF 转正后保持竖向，补解沿用首张卡片的几何；保存仍独立使用全尺寸源图。
void PCamWindow::startLutPickHiRes(const QString &path, int idx)
{
    if (path.isEmpty()) return;
    if (m_lutPickHiDec) {   // 旧线程仍在收尾：先请求停止并记住新目标，待旧线程结束后再接续，避免线程泄漏/错图
        m_lutPickHiDec->requestStop();
        m_lutPickHiPendingPath = path; m_lutPickHiPendingIdx = idx;
        if (!m_lutPickHiT->isActive()) m_lutPickHiT->start();
        GLOG(QString("LUTPICK base-hi queued path=%1 (old decode stopping)").arg(path));
        return;
    }
    // 补图目标以源图 EXIF 的显示方向为准，独立于手机方向和预览卡尺寸；N8 沿用自身 720×480/320×2000 目标。
    QSize disp;
    { QImageReader rr(path); const QSize raw = rr.size(); const int eo = jpegExifOrientationFile(path);
      const bool swap = (eo == 5 || eo == 6 || eo == 7 || eo == 8);
      if (raw.isValid()) disp = QSize(swap ? raw.height() : raw.width(), swap ? raw.width() : raw.height()); }
    const bool portraitDisp = disp.isValid() && disp.height() > disp.width();
    const QSize hiTarget = portraitDisp ? QSize(320, 2000) : QSize(720, 480);
    m_lutPickHiDec=GalDec::launch(path,idx,hiTarget,false,QThread::LowPriority);
    if (!m_lutPickHiDec) return; // keep the existing display card
    m_lutPickHiT->start();
    GLOG(QString("LUTPICK base-hi decode start path=%1 idx=%2 disp=%3x%4 target=%5x%6").arg(path).arg(idx).arg(disp.width()).arg(disp.height()).arg(hiTarget.width()).arg(hiTarget.height()));
}

void PCamWindow::cancelLutPickHiRes()
{
    m_lutPickHiPendingPath.clear(); m_lutPickHiPendingIdx = -1;
    if (m_lutPickHiDec) {
        m_lutPickHiDec->requestStop();
        if (m_lutPickHiT && !m_lutPickHiT->isActive()) m_lutPickHiT->start();   // 仍需轮询回收运行中的线程
    } else if (m_lutPickHiT && m_lutPickHiT->isActive()) m_lutPickHiT->stop();
}

void PCamWindow::onLutPickHiTick()
{
    if (!m_lutPickHiDec) {   // 无在途线程：清掉被取消的pending并停表
        m_lutPickHiPendingPath.clear(); m_lutPickHiPendingIdx = -1;
        if (m_lutPickHiT->isActive()) m_lutPickHiT->stop();
        return;
    }
    if (!m_lutPickHiDec->isFinished()) return;
    const QImage im = m_lutPickHiDec->result();
    const QString p = m_lutPickHiDec->path();
    const bool stopped = m_lutPickHiDec->wasStopped();
    delete m_lutPickHiDec; m_lutPickHiDec = 0;
    if (!stopped && !im.isNull() && p == m_lutPickPath && !m_lutPickSaving && !m_lutPickBase.isNull()) {
        // Keep the first card's geometry. Independent decoder rounding can
        // otherwise cause a 1-2 px jump or a false rejection of a sharper card.
        const bool keepPortrait=m_lutPickBase.height()>m_lutPickBase.width();
        const QImage nb = keepPortrait
            ? (im.height()>=im.width() ? im.scaled(m_lutPickBase.size(),Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32) : QImage())
            : lutPickPreviewBase(im);
        if (!nb.isNull() && (qint64)nb.width() * nb.height() >= (qint64)m_lutPickBase.width() * m_lutPickBase.height()) {   // 2026-12-24：同尺寸也替换（高质量ISLOW优于q49快解）   // 只升不降
            m_lutPickBase = nb;
            if (m_lutOn && m_lut.isValid()) { m_lutGraded = lutGradedCard(nb, m_lut); }
            else if (m_lutPrevValid && m_lutPrev.isValid()) { m_lutPrevGraded = lutGradedCard(nb, m_lutPrev); }   // 正在原生对比时同步更新回选LUT的缓存
            dirtyAll();
            GLOG(QString("LUTPICK base-hi ready path=%1 previewBase=%2x%3 lutOn=%4").arg(p).arg(nb.width()).arg(nb.height()).arg(m_lutOn ? 1 : 0));
        }
    }
    if (!m_lutPickHiPendingPath.isEmpty()) {
        const QString np = m_lutPickHiPendingPath; const int ni = m_lutPickHiPendingIdx;
        m_lutPickHiPendingPath.clear(); m_lutPickHiPendingIdx = -1;
        if (np == m_lutPickPath && !m_lutPickSaving && !m_lutPickBase.isNull()) startLutPickHiRes(np, ni);
    }
    if (!m_lutPickHiDec && m_lutPickHiPendingPath.isEmpty() && m_lutPickHiT->isActive()) m_lutPickHiT->stop();
}

// beta：LUT库提示（已保存/保存失败等）5秒自动清除；清后drawLuts自动恢复显示当前LUT名称/原生。
void PCamWindow::onLutPickNoteTimeout()
{
    if (m_lutPickNote.isEmpty()) return;
    m_lutPickNote.clear();
    if (m_surf == SLut) dirtyAll();
}

void PCamWindow::onLutPickSaveDone(const QString &src, const QString &dst, bool ok, int jobId)
{
    GLOG(QString("LUTPICK save done id=%1 ok=%2 dst=%3").arg(jobId).arg(ok ? 1 : 0).arg(dst));
    m_lutWorker->setPriority(QThread::LowPriority);   // beta：恢复原Low优先级（冲洗动画时让UI先跑）
    if (!m_lutPickSaving || jobId != m_lutPickSaveId) { GLOG(QString("LUTPICK save STALE id=%1 cur=%2").arg(jobId).arg(m_lutPickSaveId)); return; }
    if (m_lutPickSaveWatchT) m_lutPickSaveWatchT->stop();
    if (!ok) { failLutPickSaveState(U("保存失败，请重试"), "worker reported failure"); return; }
    if (src != m_lutPickPath || dst != m_lutPickDst || !devOutputFileValid(dst)) {
        failLutPickSaveState(U("保存状态失效，请重试"), QString("return mismatch src=%1 expectedDst=%2").arg(src).arg(m_lutPickDst));
        return;
    }
    const bool backToGallery = m_lutFromGallery;
    m_lutPickSaving = false; m_lutPickSaveId = 0;
    m_lutPickReservedDst.clear();   // 占位已被成片原子替换，不再删除/释放
    commitLutForPick();             // U9：保存成功才把当前 LUT 选择持久化
    if (m_lutWorker) m_lutWorker->clearPickBaseCache();   // U12：保存成功后释放全尺寸源图缓存
    const QString fname = QFileInfo(dst).fileName();
    // 成功：更新rail最新成片、清自选底图/原生切换记忆，当前LUT保留；恢复默认示例预览（下次进LUT库时正确）
    m_lutPickNote.clear(); if (m_lutPickNoteT) m_lutPickNoteT->stop();
    m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear();
    m_lutPickPath.clear(); m_lutPickBase = QImage(); m_lutPickDst.clear();
    if (m_lutOn && m_lut.isValid() && !m_carBase.isNull()) { m_lutGraded = lutGradedCard(m_carBase, m_lut); } else m_lutGraded = QImage();
    if (!m_railLatestHint.isEmpty() && m_railLatestHint != dst) m_railLatestPrevHint = m_railLatestHint;
    m_railLatestHint = dst; m_railLatestNeedScan = true; m_railDirty = true;   // 回主界面rail可直接用最新成片
    if (m_fg && m_surf == SMain && m_lutWarmT && !m_lutWarmT->isActive()) m_lutWarmT->start();              // beta：结束恢复常规预热
    if (backToGallery) {   // beta：素材库「择色套图」返回模式——成功后立即刷新素材库并显示新成片，不再需退出取景界面再进
        m_lutFromGallery = false;
        setMsg(U("已保存：") + fname);
        GLOG(QString("LUTPICK save OK (gallery mode) -> %1 (current LUT kept=%2); refresh gallery now").arg(dst).arg(m_lutOn ? 1 : 0));
        // beta修复：当前素材库列表/缓存还是保存前的旧列表（新成片不在 m_galFiles，也不在原缩略图/全图缓存中）→
        // 先释放旧缓存并请求旧解码线程停止（运行中的由 m_galT/onGalTick 回收），再按新成片路径重扫并定位显示。
        // 注意：必须在保存成功且 m_lutPickSaving 已清、文件已 commit 之后调用；失败分支不走这里（不刷新/不清来源）。
        closeGallery();
        m_galReopenPath = dst;
        m_galScanPending = true;
        finishGalleryOpen();   // fg=false 时它早退，pending/reopen 留到回前台由 setForeground(true) 补跑
        GLOG(QString("GAL refresh after LUT save -> target=%1 view=%2 files=%3").arg(dst).arg(m_galView).arg(m_galFiles.size()));
        dirtyAll();
        return;
    }
    m_lutPickNote = U("已保存：") + fname; if (m_lutPickNoteT) m_lutPickNoteT->start(5000);   // 5秒后自动消失，恢复LUT名称
    GLOG(QString("LUTPICK save OK -> %1 (current LUT kept=%2)").arg(dst).arg(m_lutOn ? 1 : 0));
    dirtyAll();
}

// U10：选 LUT 后真正静置 1600ms 才启动后台预执行；期间再改选/离页/保存都会重置或取消。
void PCamWindow::onLutPickPrepDebounce()
{
    if (m_lq.pending()) return;
    if (!m_fg || m_lutPickSaving || m_surf != SLut || m_lutPickPath.isEmpty() || !m_lutOn || !m_lut.isValid()) return;
    scheduleLutPickPrepNow();
}

void PCamWindow::scheduleLutPickPrepNow()
{
    if (!m_fg || m_lutPickSaving || m_surf != SLut || m_lutPickPath.isEmpty() || !m_lutOn || !m_lut.isValid()) return;
    startLutPickPrep();
}

// U4：择图保存看门狗。worker 线程异常退出或 90s 仍未完成 → 撤销任务、解锁、释放占位、恢复原LUT并提示。
void PCamWindow::onLutPickSaveWatch()
{
    if (!m_lutPickSaving) { if (m_lutPickSaveWatchT) m_lutPickSaveWatchT->stop(); return; }
    const qint64 el = m_lutPickSaveClock.elapsed();
    const bool workerDead = (m_lutWorker && m_lutWorker->isFinished());
    if (!workerDead && el < 90000) return;
    GLOG(QString("LUTPICK save WATCHDOG fired elapsed=%1ms workerDead=%2 saveId=%3 prepId=%4").arg(el).arg(workerDead ? 1 : 0).arg(m_lutPickSaveId).arg(m_lutPickPrepId));
    if (m_lutWorker) m_lutWorker->abortJob();   // 审计修复：即使 worker 已死也清队列/撤 gate，后续 submit 会因 isFinished 拒绝
    ++m_devJobId;
    failLutPickSaveState(workerDead ? U("保存线程异常，请重启应用") : U("保存超时，请重试"), QString("watchdog elapsed=%1ms workerDead=%2").arg(el).arg(workerDead ? 1 : 0));
}

// U7：全尺寸定稿看门狗。正常完成由 lutDone 停表；这里兜底 worker 线程死亡/90s 无终态，避免永久“保存高清成片…”。
// 绘制和触摸路径只查会话内状态，绝不在此读文件。任务号和有效档位都要匹配。
QString PCamWindow::devZoomSource() const
{
    if (!m_fg || m_surf != SDev || !devUiReady() || m_devFade || m_devCancel || m_discardRequested) return QString();
    if (!m_devShowLut) return m_devPath;
    const int effective = m_devNrZeroActive ? 0 : m_nr;
    if (!m_devOut.isEmpty() && m_devOutNr == effective) return m_devOut;
    if (effective == 0 && !m_nr0Path.isEmpty()) return m_nr0Path;
    return QString();
}

QImage PCamWindow::devZoomPixels(int &orientation) const
{
    orientation = 1;
    if (!m_lutWorker || m_dz.zoom <= 1.01 || !m_fg || m_surf != SDev || !m_devShowLut ||
        m_devCancel || m_devFade || !devUiReady() || m_discardRequested) return QImage();
    return m_lutWorker->detailFrame(m_devPath, m_devJobId, m_devNrZeroActive ? 0 : m_nr, orientation);
}

// 成片已有当前档的共享像素，切换对比时让原片继续读或继续留在唯一的读图槽中。
// devZoomImage 仍要求所选的路径一致，原片绝不用于成片。退回 1 倍、换照片和换任务都清理。
bool PCamWindow::keepDevOriginal() const
{
    if (!m_devShowLut || m_dh.job != m_devJobId || m_dh.path.isEmpty() || m_dh.path != m_devPath) return false;
    int orientation = 1;
    return !devZoomPixels(orientation).isNull();
}

const QImage &PCamWindow::devZoomImage() const
{
    static const QImage empty;
    if (m_dh.image.isNull() || m_dh.job != m_devJobId || m_dh.path.isEmpty()
        || m_dh.path != devZoomSource()) return empty;
    return m_dh.image;
}

void PCamWindow::onDevCapsTick()
{
    if (!m_fg || m_surf != SDev) { m_devCaps.reset(); return; }
    if (m_devCaps.clock.elapsed() >= 128) {
        m_devCaps.from = m_devCaps.to; m_devCaps.timer->stop();
    }
    // 补清结果可能刚抵达，不能只把图像上沿换成新一帧。
    update(QRect(0, 0, 480, m_dz.zoom > 1.01 ? 360 : 40));
}

void PCamWindow::clearDevZoom()
{
    m_devCaps.reset();
    if (m_dh.reader) m_dh.reader->requestStop();
    m_dh.image = QImage(); m_dh.path.clear(); m_dh.job = -1;
    m_dh.mult = m_dh.requested = m_dh.failed = 0; m_dh.deferRead = false;
    if (m_dh.confirm) { m_dh.confirm = false; m_devConfirmWait = false; }
    m_dh.timer->stop();
    if (m_dh.reader) m_dh.timer->start(60);
    resetDevZoomGesture();
}

void PCamWindow::devZoomChanged()
{
    if (m_surf != SDev || m_dh.confirm) return;
    if (m_fg) m_devCaps.slide(m_dz.active || m_dz.zoom != qreal(1));
    update(QRect(0, 0, 480, 360));
    const bool zoomed = m_dz.zoom > 1.01;
    const QString path = zoomed ? devZoomSource() : QString();
    if (!zoomed || m_devJobId != m_dh.job || (m_dh.path != path && !keepDevOriginal())) {
        if (m_dh.reader) m_dh.reader->requestStop();
        m_dh.image = QImage(); m_dh.mult = m_dh.failed = 0;
        m_dh.path = path; m_dh.job = m_devJobId; m_dh.deferRead = false;
    }
    // 移动中的连续事件不能把已完成的读图回收和上屏无限推迟。
    if (m_dh.reader && m_dh.timer->isActive()) return;
    m_dh.timer->stop();
    if (!m_dz.active && zoomed) m_dh.timer->start(!m_devShowLut && m_dz.zoom > 4.01 ? 20 : 80);
    else if (m_dh.reader) m_dh.timer->start(80);
}

// 需要移动或删除照片时，仅等正在读的文件关闭；压缩数据进入内存后不必等解码完成。
bool PCamWindow::devZoomReading() const
{
    return m_dh.reader && m_dh.reader->reading();
}

bool PCamWindow::deferDevZoomConfirm()
{
    if (!m_dh.reader && !m_dz.active && m_dz.zoom == 1.0 && m_dh.image.isNull()) return false;
    clearDevZoom();
    if (!m_dh.reader || !m_dh.reader->reading()) return false;
    m_dh.confirm = true; m_devConfirmWait = true;
    m_dh.job = m_devJobId; m_dh.hold.start();
    m_dh.timer->start(16); dirtyAll();
    return true;
}

void PCamWindow::onDevZoomHiTick()
{
    if (m_dh.reader && !m_dh.reader->isRunning()) {
        DevZoomDec *r = m_dh.reader;
        m_dh.reader = 0;
        if (!r->stopped() && m_surf == SDev && m_dz.zoom > 1.01 && m_dh.job == m_devJobId
            && !m_dh.path.isEmpty() && (m_dh.path == devZoomSource() || keepDevOriginal())) {
            const QImage frame = r->image();
            if (frame.isNull()) m_dh.failed = r->writing() ? 0 : m_dh.requested;
            else {
                if (r->nativeSize() || (qint64)frame.width() * frame.height() > (qint64)m_dh.image.width() * m_dh.image.height()) {
                    m_dh.image = frame; m_dh.orientation = r->orientation();
                    update(QRect(0, 0, 480, 360));
                }
                m_dh.mult = m_dh.requested;
            }
            GLOG(QString("DEV zoom job=%1 mult=%2 ready=%3x%4 original=%5 jpeg=%6x%7 full=%8 exif=%9")
                 .arg(m_dh.job).arg(m_dh.requested).arg(frame.width()).arg(frame.height()).arg(m_dh.path == m_devPath ? 1 : 0)
                 .arg(r->sourceSize().width()).arg(r->sourceSize().height()).arg(r->nativeSize() ? 1 : 0).arg(r->orientation()));
        }
        delete r;
    }
    if (m_dh.confirm) {
        const bool valid = m_surf == SDev && m_fg && !m_devCancel && m_devConfirmWait && m_devJobId == m_dh.job;
        if (valid && m_dh.reader && m_dh.reader->reading() && m_dh.hold.elapsed() < 5000) { m_dh.timer->start(25); return; }
        m_dh.confirm = false; m_devConfirmWait = false;
        if (m_dh.reader) m_dh.timer->start(80);
        if (valid && (!m_dh.reader || !m_dh.reader->reading())) confirmDev();
        else if (valid) { setMsg(U("保存失败，请重试")); dirtyAll(); }
        return;
    }
    if (m_dh.reader) { m_dh.timer->start(80); return; }
    if (!m_fg || m_surf != SDev || m_dz.active || m_dz.zoom <= 1.01 || m_devCancel || m_devConfirmWait || m_devDiscardPending) return;
    // 可在写 JPEG 之前看到当前档原生像素，避免再等一次编码、写盘、解码。
    int orientation = 1;
    const QImage pixels = devZoomPixels(orientation);
    if (!pixels.isNull()) {
        if (m_devPath != m_dh.path || m_dh.job != m_devJobId) {
            m_dh.image = QImage(); m_dh.mult = m_dh.failed = 0;
        }
        update(QRect(0, 0, 480, 360));
        GLOG(QString("DEV zoom pixels job=%1 nr=%2 ready=%3x%4 exif=%5").arg(m_devJobId)
             .arg(m_devNrZeroActive ? 0 : m_nr).arg(pixels.width()).arg(pixels.height()).arg(orientation));
        return;
    }
    if (!m_devShowLut && m_dh.job == m_devJobId && m_dh.path == m_devPath &&
        m_dh.mult >= 10 && !m_dh.image.isNull()) return;
    // 原片只在成片的最后一档像素已发布时才可与编码重叠，绝不与 NR 或 LUT 抢大块内存。
    const bool writing = m_devFinalizing && !m_devShowLut && m_dz.zoom > 4.01 && !m_dh.deferRead &&
        m_lutWorker && !m_lutWorker->detailFrame(m_devPath, m_devJobId, m_devFinalNr, orientation).isNull();
    if (m_devBusy || m_devFade || m_devFinalT->isActive() ||
        (!writing && (m_devFinalizing || (m_lutWorker && m_lutWorker->busy())))) {
        m_dh.timer->start(180); return;
    }
    const QString path = devZoomSource();
    if (path.isEmpty()) return;
    if (m_dh.job != m_devJobId || m_dh.path != path) {
        m_dh.image = QImage(); m_dh.mult = m_dh.failed = 0;
        m_dh.job = m_devJobId; m_dh.path = path; m_dh.deferRead = false;
    }
    const int want = m_dz.zoom > 4.01 ? 10 : (m_dz.zoom > 2.01 ? 4 : 2);
    if (m_dh.mult >= want || m_dh.failed >= want) return;
    m_dh.requested = want;  // 跳到高倍率就直接读取当前所需档位，不从低档重读同一文件
    GLOG(QString("DEV zoom read job=%1 mult=%2 original=%3 writing=%4").arg(m_devJobId).arg(want).arg(m_devShowLut ? 0 : 1).arg(writing ? 1 : 0));
    m_dh.deferRead = writing;   // 写片期间只尝试一次，失败后留到写完再重试。
    try { m_dh.reader = new DevZoomDec(path, m_dh.requested, !m_devShowLut, writing); }
    catch (...) { m_dh.reader = 0; }
    if (!m_dh.reader) {
        if (writing) m_dh.timer->start(180);
        else m_dh.failed = m_dh.requested;
        return;
    }
    m_dh.reader->start(QThread::LowPriority);
    m_dh.timer->start(75);
}

void PCamWindow::onDevFinalWatch()
{
    if (m_dh.confirm) return;   // 等待读句柄期间由高清定时器接管，勿消费上轮延迟的仅原片回调
    if (!m_devFinalizing && m_devConfirmWait && m_devChoice == 2) {
        // An aborted worker may still own temporary files. Never delete under it.
        const qint64 waited = m_devFinalSubmitClock.elapsed();
        const bool valid = m_surf == SDev && m_fg && m_devFileReady && !m_devCancel &&
                           !m_devDiscardPending && !m_discardRequested && !m_devBusy;
        const bool expired = waited < 0 || waited >= 12000;
        if (valid && !expired && m_lutWorker->busy()) {
            QTimer::singleShot(60, this, SLOT(onDevFinalWatch()));
            return;
        }
        m_devConfirmWait = false;
        m_anim->stop();
        if (valid && !expired) finishDevConfirmed();
        else if (valid) { setMsg(U("清理成片超时，请重试")); dirtyAll(); }
        return;
    }
    if (!m_devFinalizing) { if (m_devFinalWatchT) m_devFinalWatchT->stop(); return; }
    const qint64 el = m_devFinalSubmitClock.elapsed();
    const bool workerDead = (m_lutWorker && m_lutWorker->isFinished());
    if (!workerDead && el < 90000) return;
    GLOG(QString("DEV FINAL WATCHDOG elapsed=%1ms workerDead=%2 id=%3 confirmWait=%4").arg(el).arg(workerDead ? 1 : 0).arg(m_devJobId).arg(m_devConfirmWait ? 1 : 0));
    if (m_lutWorker) m_lutWorker->abortJob();   // 审计修复：worker 死亡也清队列/撤 gate；submit 拒绝已死亡线程的重复重试
    ++m_devJobId;
    m_devFinalizing = false; m_devConfirmWait = false; m_devFinalWantsNr0 = false;
    m_devConfirmAfterBg = false; m_devFinalBgPending = false; m_devDelOutAfterSave = false; m_restore0Pending = false;
    m_restore0AfterFinal = false; m_nrReprocessAfter = false;   // 超时后旧“等 nr0 再恢复/重冲洗”意图失效，防重试确认被旧恢复分支截走
    if (m_lutWorker) m_lutWorker->setSkipNr0(false);
    m_devFinalSubmitClock = GosClock();
    if (m_devFinalT) m_devFinalT->stop();
    if (m_devFinalWatchT) m_devFinalWatchT->stop();
    m_devOut.clear(); m_devOutNr = -1;
    m_anim->stop(); m_devBusy = false; if (m_devStage < 3) m_devStage = 3;
    setMsg(workerDead ? U("保存线程异常，请重启应用") : U("保存超时，请重试"));
    if (m_surf == SDev) dirtyAll();
}

void PCamWindow::lutDone(const QString &src, const QString &dst, bool ok, int jobId, bool nrSkipped)
{
    if (jobId != m_devJobId || src != m_devPath) { GLOG(QString("lutDone STALE id=%1 cur=%2").arg(jobId).arg(m_devJobId)); return; }   // r28：jobId 校验，陈旧任务回调丢弃
    GLOG(QString("lutDone enter id=%1 ok=%2").arg(jobId).arg(ok ? 1 : 0));   // r103：看主线程有没有收到
    if (m_devFinalWatchT) m_devFinalWatchT->stop();
    if (m_devFade) { m_devFade = false; if (m_surf == SDev) update(vfRect()); }   // r99：渐显途中定稿回来 → 先结束渐显（否则 m_anim 被停、画面定格在半混合帧）
    m_anim->stop();                                     // 冲洗完成，停动画
    m_resumeT->start();                                 // 延迟恢复取景器（防撕裂）
    if (!ok) {
        GLOG(U("LUT 冲洗失败 ") + dst); setMsg(U("LUT 套用失败"));
        m_devBusy = false; m_devDelOutAfterSave = false;
        m_devOutNr = -1;
        m_devFinalizing = false; m_devConfirmWait = false; m_devStage = 2;
        // r86：失败也要清挂起标志，否则带到下一次成功 lutDone（多一轮 nrReprocess；甚至提前 return 跳过 confirm 分支→永久"保存高清成片…"）
        const bool wasRestore0 = m_restore0AfterFinal;
        m_nrReprocessAfter = false; m_restore0AfterFinal = false; m_restore0Pending = false;
        m_anim->stop();
        dirtyAll();
        if (wasRestore0 && m_nr == 0) nrRestore0();
        return;
    }
    m_devOut = dst; m_devOutNr = nrSkipped ? 0 : m_devFinalNr; m_devBusy = false; m_devFinalizing = false; m_devStage = 3;
    if (m_surf == SDev && m_dz.zoom > 1.01 && !m_devConfirmWait && !m_devCancel) devZoomChanged();  // 全尺寸成片就绪
    if (nrSkipped) {
        const bool zero = m_devNrZeroActive || m_nr == 0;
        const bool finish = m_devConfirmWait && !m_devCancel && (zero || m_devChoice == 2 || m_devChoice == 0);
        m_devConfirmWait = false; m_devConfirmAfterBg = false;
        m_devDelOutAfterSave = false; m_devFinalWantsNr0 = false;
        m_nrReprocessAfter = false; m_restore0AfterFinal = false; m_restore0Pending = false;
        m_lutWorker->setSkipNr0(false);
        if (!m_devGraded0.isNull()) m_devGraded = m_devGraded0;   // 第二轮：落盘是 LUT-only；预览同步回 0 档，不能继续显示已应用 NR 的小图
        GLOG(QString("DEV NR fallback id=%1 requested=%2 actual=0 finish=%3")
             .arg(jobId).arg(m_devFinalNr).arg(finish ? 1 : 0));
        if (finish) { finishDevConfirmed(); return; }
        dirtyAll();
        return;
    }
    if (m_devDelOutAfterSave) {                        // r19：先点确定「仅存原片」→ 现在落盘完成，删掉成片（当前无置 true 路径，防御性保留）
        m_devDelOutAfterSave = false;
        if (!devCleanupFiles(m_devPath, true)) GLOG("NR: late delete cleanup FAILED (仅存原片 chosen while saving)");
        m_devOut.clear(); m_devOutNr = -1;
        GLOG("NR: late delete of _LUT.jpg (仅存原片 chosen while saving)");
    }
    // r38：0 档（无降噪）成片 → 备份一份（dst + ".nr0"），滑块回 0 直接恢复文件+预览，不再重算
    // r76：看「这份定稿提交时的 nr」(m_devFinalNr) 而不是当前 m_nr —— 用户先滑了滑块，0 档定稿完成后照样存备份
    if (m_devFinalNr == 0 && m_surf == SDev && !m_devConfirmWait && !m_devOut.isEmpty()) {
        const QString bk = dst + ".nr0";
        if (m_nr0Path != bk || !QFile::exists(bk)) {
            if (devOwns(bk)) { m_nr0Path = bk; GLOG("NR0 backup already produced by worker (no GUI copy)"); }
            else {
                m_nr0Path.clear(); // never delete an old session by name alone
                // 兜底：worker 没留下 nr0（旧任务/失败）才在主线程复制。正常路径由 worker 完成，UI 不阻塞。
                if (devAtomicCopy(dst, bk, jobId)) m_nr0Path = bk;
                else { m_nr0Path.clear(); GLOG("NR0 backup FAILED " + bk); }   // r88：失败不留陈旧登记（copy 阶段失败时旧 bk 可能还在 → nrRestore0 的 guess 仍找得回）
            }
        }
        if (m_nr0Path == bk) { if (m_devGraded0.isNull()) m_devGraded0 = m_devGraded; GLOG(QString("NR0 backup -> %1").arg(bk)); }   // r81：别用当前(可能已是即时预览 NR 效果)的 m_devGraded 覆盖真正的 0 档预览
    }
    if (m_devFinalNr != 0) {                           // r84：nr!=0 的定稿，worker 可能已存 NR 之前的 .nr0（wantNr0）
        const QString bkn = dst + ".nr0";
        if (m_nr0Path != bkn && devOwns(bkn)) m_nr0Path = bkn;
    }
#ifdef PCAM_TARGET_N8
    if (m_surf == SDev && m_devBaseCached && m_devNrZeroActive && m_nr != 0 && m_nr != m_devFinalNr)
        GLOG(QString("N8 zero-view: skip heavy NR requeue (nr=%1 finalNr=%2); submit on demand").arg(m_nr).arg(m_devFinalNr));
#endif
    if (m_surf == SDev && m_devBaseCached
#ifdef PCAM_TARGET_N8
        && !m_devNrZeroActive   // 2026-12-26 N8：正在看0档时不要自动排调整档全尺寸NR（实测它会饿住UI，确认0档/返回要等1.7s）；确认/调参时再按需提交
#endif
        && !(m_devNrZeroActive && m_devConfirmWait) && m_nr != 0 && m_nr != m_devFinalNr) {
        // 全尺寸LUT底图完成后，构建期间用户的NR改动才落地：本次结果是旧NR；自动在缓存底图上续跑最新NR定稿。
        // 生效0档但未在等待确认时也续跑最新NR成片，保证随后切回调整档/确认调整档拿到最新成片；0档确认等待中则直接用.nr0离开。
        GLOG(QString("DEV full result nr=%1 outdated; queue latest nr=%2 on cached LUT base").arg(m_devFinalNr).arg(m_nr));
        // 这份已完成定稿可能已顺带产出.nr0（如0档成片或pre-NR备份）；先登记，后续最新NR定稿即可跳过重复nr0编码。
        if (m_devFinalNr == 0 && QFile::exists(dst + ".nr0")) {
            m_nr0Path = dst + ".nr0";
            if (m_devGraded0.isNull()) m_devGraded0 = m_devGraded;
        }
        m_devOut.clear(); m_devOutNr = -1;
        const bool keepWait = m_devConfirmWait;
        m_devConfirmWait = false;
        m_devFinalT->stop();
        submitDevFinal();
        if (m_devFinalizing) {
            if (keepWait) m_lutWorker->setSkipNr0(true);   // 用户在等确认离开：本次最终件已启动，nr0辅助可不做
            m_devConfirmWait = keepWait;
            if (keepWait) m_anim->start();
            dirtyAll();
            return;
        }
        // 2026-12-23 审查修复（P1）：重排没启动时绝不能把m_devConfirmWait恢复为true。
        // 若!m_fg，submitDevFinal已置m_devFinalBgPending；保留confirmWait会让回前台canSubmit(false)把pending清掉，
        // 且100ms重试被confirmWait自己拦住 → 永远“保存高清成片…”。FG1后重排最新final，需用户重新点确认。
        m_devConfirmWait = false;
        m_devConfirmAfterBg = (!m_fg && keepWait);   // 2026-12-23：仅后台失败的无job重排记住确认意图；FG1 pending真正启动后自动恢复等待
        if (keepWait) GLOG("DEV outdated-final requeue did not start; confirm wait dropped -> will restore after deferred job starts (unless user input)");
        if (m_fg) {
            GLOG("DEV queue latest NR final could not start (busy); retry shortly");
            m_devFinalT->start(100);
        } else {
            GLOG("DEV outdated-final requeue deferred in background; rely on m_devFinalBgPending after FG1");
        }
        dirtyAll();
        return;
    }
    if (m_devNrZeroActive && m_devConfirmWait && !m_devCancel) {       // U2：读秒取消中不得把调整档成片覆盖成0档；等读秒中断/结束后再按状态处理
        bool zeroReady = false;
        if (m_devFinalNr == 0 && devOutputFileValid(dst)) {
            m_devOut = dst; m_devOutNr = 0; zeroReady = true;   // U26：直接生成的0档成片即最终件，不依赖已缺失的 .nr0
            GLOG("DEV confirm zero -> final itself is 0-level output (no nr0 dependency)");
        } else {
            QString nr0 = m_nr0Path;
            if (nr0.isEmpty() || !QFile::exists(nr0)) { const QString g = dst + ".nr0"; if (QFile::exists(g)) nr0 = g; }
            const bool zeroMoved = !nr0.isEmpty() && (m_devCancel ? devAtomicCopy(nr0, dst, m_devJobId) : devAtomicMoveOrCopy(nr0, dst, m_devJobId));
            if (zeroMoved) {
                m_devOut = dst; m_devOutNr = 0; m_devFinalNr = 0; zeroReady = true;
                if (!QFile::exists(nr0) && m_nr0Path == nr0) m_nr0Path.clear();   // 改名后旧nr0路径不再登记
                GLOG("DEV confirm zero -> materialized 0 output from cached nr0 after final (no reprocess; fast atomic move if leaving)");
            }
        }
        if (!zeroReady) {
            const bool wasZeroFinal = (m_devFinalNr == 0);
            m_devConfirmWait = false; m_anim->stop();
            // 审计修复：在途调整档 final 若未产出 .nr0（pre-NR skip/备份失败），自动补交一次直接 0 档 final，不让用户再点一次确认；
            // 若上一份本身已是 0 档仍失败，则只清等待并停留，避免无限重试。
            if (!wasZeroFinal && m_devNrZeroActive && !m_devCancel && m_devFileReady && m_lut.isValid() && m_lutWorker && m_surf == SDev) {
                GLOG("DEV confirm zero -> nr0 missing after adjusted final; submit direct 0-level final");
                submitDevFinalNr(0);
                if (m_devFinalizing) { m_devConfirmWait = true; m_anim->start(); dirtyAll(); return; }
            }
            GLOG("DEV confirm zero -> zero output/nr0 missing or copy FAILED after final; stay dev for retry");
            if (m_surf == SDev) dirtyAll();
            return;
        }
    }
    if (m_restore0AfterFinal) {                        // r84：刚等的定稿已交出 0 档备份 → 继续归零恢复（不重冲洗）
        m_restore0AfterFinal = false;
        if (m_nr == 0) { nrRestore0(); return; }
    }
    if (m_devConfirmWait) {                             // r28：用户已点确定（定稿还在后台跑）→ 现在按选项删除并离开
        if (m_devCancel) {                              // 读秒取消进行中：不执行确认选项、不删不离开，恢复成可交互的结果页等读秒结果
            m_devConfirmWait = false;
            GLOG("LUT FINAL done(confirm) deferred: cancel countdown active");
            if (m_surf == SDev) dirtyAll();
            return;
        }
        GLOG("lutDone confirm branch enter");   // r103
        m_devConfirmWait = false;
        // U2/U6/U25：统一走 finishDevConfirmed，校验成片并按选择项删除；删除失败留在冲洗页提示并可重试。
        finishDevConfirmed();
        return;
    }
    if (m_nrReprocessAfter) {                           // r76：刚才在等 0 档定稿的 .nr0 备份 → 现在补做非 0 档重冲洗
        m_nrReprocessAfter = false;
        if (m_nr != 0) { nrReprocess(); return; }       // r84：已经归零了 → 绝不能再重冲洗
    }
    if (m_surf == SDev) dirtyAll();
    GLOG(QString("LUT applied -> %1").arg(dst));
}

// ---------------------------------------------------------------- touch routing
static const int kRailX = 480;
// 按压脏区包含原位置和按下位置，热区仍完全由 railHit 决定。
static QRect railButtonRect(int id)
{
    if (id == 1) return QRect(kRailX + 68, 259, 64, 66);
    if (id == 2) return QRect(kRailX + 46, 126, 108, 108);
    return QRect(kRailX + 68, 37, 64, 66);
}

static int railHit(const QPoint &p)
{
    if (p.x() < kRailX) return 0;
    QPoint q(p.x() - kRailX, p.y());
    if (QRect(68, 259, 64, 64).contains(q)) return 1;   // 素材库（下，原设置位置中点）
    if (QRect(46, 126, 108, 108).contains(q)) return 2; // 快门
    if (QRect(68, 37, 64, 64).contains(q)) return 3;    // 设置（上，原素材库位置中点）
    return 0;
}

// r122-N8：左栏可见项随设备能力收缩。kind: 0 闪光灯 1 曝光 2 白平衡 3 ISO 4 ND 5 对焦
static int leftRowCount(bool ndOk, bool afOk)
{
    return 4 + (ndOk ? 1 : 0) + (afOk ? 1 : 0);
}
static int leftKindAt(int row, bool ndOk, bool afOk)
{
    int at = 0;
    for (int k = 0; k < 6; k++) {
        if (k == 4 && !ndOk) continue;
        if (k == 5 && !afOk) continue;
        if (at == row) return k;
        at++;
    }
    return -1;
}

// 左侧面板命中：选项行 = 10+row（row→kind 用 leftKindAt）；无 ND/AF 时行数收缩、整体居中
static int leftHit(const QPoint &p, bool ndOk, bool afOk)
{
    const int n = leftRowCount(ndOk, afOk);
    const int total = n * 40 + (n - 1) * 14;
    const int y0 = (360 - total) / 2;
    if (p.x() >= 6 && p.x() < 62 && p.y() >= y0 && p.y() < y0 + total) {
        const int row = (p.y() - y0) / 54;
        if (row >= 0 && row < n && (p.y() - y0) % 54 < 40) return 10 + row;
    }
    return 0;
}

static qint64 g_rspT0 = 0;   // r55：输入→下一帧绘制的响应时间量测
static int galHeaderOff(qreal z)
{
    return qBound(0, (int)((z - 1.0) * 92.0 + 0.5), 46);
}
static int galFooterOff(qreal z)   // 2026-12-23：底部路径灰栏随zoom下滑收起，0..34px（与顶栏同速，z≈1.5全收起）
{
    return qBound(0, (int)((z - 1.0) * 68.0 + 0.5), 34);
}
static int galArrowSideOff(qreal z)   // 左右箭头随放大向屏幕两侧滑出：0..90px（z≈1.5全部滑出，与上下栏同步）
{
    return qBound(0, (int)((z - 1.0) * 180.0 + 0.5), 90);
}
static QRect galViewArea(qreal z, bool tall)
{
    const int hoff = galHeaderOff(z);
    const int foff = galFooterOff(z);
    int top = qMax(0, 50 - hoff);
    if (hoff >= 46) top = 0;               // 栏完全滑出后，图片用掉上方全部空间，不留黑条
    const int bottom = (tall ? 606 : 326) + foff;         // 2026-12-23：底栏收起→图片区向下扩展给看图让路，最多到360
    return QRect(0, top, tall ? 360 : 640, bottom - top);
}
// 审计修复（用户真机）：放大看图时图片边缘必须能拖到屏幕中心（而非只到视口边缘）；仅当内容超出视口才允许平移，最大位移=内容尺寸/2。
static void galPanMax(qreal dw, qreal dh, const QRect &gva, qreal *mx, qreal *my, qreal zoom)
{
    (void)gva;
    // 原生相册式连续平移边界：1×必须居中；1.0→1.35×平移上限从0平滑放开到“边缘可拖到屏幕中心”。
    // 旧逻辑在 dw跨640 / dh跨视口高 时上限 0→内容一半，双指放大经过阈值会瞬间闪跳到锚点（左上→右下）。
    const qreal ramp = qBound((qreal)0.0, (qreal)((zoom - 1.0) / 0.35), (qreal)1.0);
    *mx = dw * ramp / 2.0;
    *my = dh * ramp / 2.0;
}

// 左缘右滑返回：鼠标/触摸两路共用（触摸列表页不再把边缘手势吞成列表滚动）
void PCamWindow::edgeBackSwipe()
{
    if (m_surf == SDev && (m_devBusy || m_devConfirmWait || m_devDiscardPending)) return;
    if (m_surf == SLut && m_lutPickSaving) return;
    if (m_surf == SGallery && m_lutPickSaving) return;
    if (m_surf == SGallery && m_lutPickGallery) { m_lutPickGallery = false; openSurface(SLut); return; }
    if (m_surf == SDev) {
        if (m_devCancel) { m_devCancel = false; m_cancelT->stop(); }
        m_devChoice = 0; confirmDev(); return;
    }
    if (m_surf != SMain) openSurface(SMain);
#ifdef Q_OS_SYMBIAN
    else { CCoeEnv *env = CCoeEnv::Static(); if (env) env->RootWin().SetOrdinalPosition(-1); }
#endif
}

enum { SetMode = 0, SetAfLight, SetComp, SetDelay, SetBoost, SetOrientation, SetHistogram, SetGrain, SetGallery, SetSaveLoc, SetAfSound, SetShutterSound, SetLang, SetLog, SetDiag, SetCount };

static bool settingsBackHit(const QPoint &pt)
{
    return QRect(0, 0, 120, 50).contains(pt);
}

// 设置第一列与 LUT 列表共用触摸采样和惯性计时器。返回区、右列不参与滚动。
static bool settingsScrollHit(const QPoint &pt)
{
    return pt.x() >= 0 && pt.x() < 140 && pt.y() >= 50 && !settingsBackHit(pt);
}

static QRect settingsScrollRect(bool tall=false)
{
    return QRect(0, 50, 140, tall ? 590 : 310);
}

static bool isSettingsNavigation(bool mainPage, bool settingsPage, bool adjustOpen, const QPoint &pt)
{
    // 主界面素材库与设置只放行新按下。旧触摸、快门和拍摄中禁止进库仍受各自保护。
    const int rail = mainPage && !adjustOpen ? railHit(pt) : 0;
    return rail == 1 || rail == 3 || (settingsPage && settingsBackHit(pt));
}

#include "upright.inc"

// 0 = outside, 1 = pick a photo, 2 = save. Never extend a write
// action into the gutter. A pending effect on a picked image is a save too.
int PCamWindow::lutHeaderAction(const QPoint &pt) const
{
    if (!QRect(520,0,120,46).contains(pt)) return 0;
    const bool save = m_lq.pending()
        ? ((!m_lq.source.isEmpty() || !m_lutPickPath.isEmpty()) && m_lq.view==LutQuick::Effect)
        : (!m_lutPickPath.isEmpty() && m_lutOn && m_lut.isValid());
    return save ? (QRect(524,6,108,34).contains(pt) ? 2 : 0) : 1;
}

void PCamWindow::mousePressEvent(QMouseEvent *e)
{
    // 2026-12-25：等待 worker/删除重试期间（“正在删除…”）忽略任何按压；以前一触就把删除静默取消，留下原片+成片且无提示。
    // 用 m_pressSwallowed 同时吞掉这次 press 对应的 release，防滑 NR/划返触发 confirmDev 跳过待完成删除。
    if (m_lutPickSaving || m_pickTouchHeld) { m_pickNeedMousePress = true; e->accept(); return; }
    if (m_surf == SDev && m_devDiscardPending) { m_pressSwallowed = true; m_drag = false; e->accept(); return; }
    const QPoint nav = e->pos();
    const qint64 pressTime=QDateTime::currentMSecsSinceEpoch();
    // TouchBegin already armed this very contact. A mirrored press must
    // not overwrite its meaning after a pending preview finishes.
    if (m_panelDownUntil && !m_pickNeedTouchBegin && !m_pickNeedMousePress &&
        ((m_ui.mouse && m_ui.touch) || (pressTime<=m_panelDownUntil && pressTime>=m_panelDownUntil-120)) &&
        (nav-m_press).manhattanLength()<=24 && (m_surf==SSettings || m_surf==SLut)) {
        e->accept(); return;
    }
    m_panelDownUntil=0;
    // A native touch and Qt's mouse stream can both report the same
    // main-page down. Keep the first verified button and press origin.
    if (m_surf==SMain && m_fg && !m_adjOpen && !m_pickNeedMousePress &&
        !m_pressSwallowed && !m_drag && m_ui.mouse && m_ui.touch &&
        !m_optTrans && !m_optTransSwallowTouch &&
        ((m_pressId>=10 && m_pressId<=15) || (m_pressId>=41 && m_pressId<=43)) &&
        (nav-m_press).manhattanLength()<=8) { e->accept(); return; }
    const int headerAction=m_surf==SLut ? lutHeaderAction(nav) : 0;
    const bool cooldown = pressTime < m_inputBlockedUntil;
    // 切页后只提前放行新按下的安全操作。保留拍摄、保存、删除、取消、单图及冲图等原有冷却。
    bool freshNav = isSettingsNavigation(m_surf == SMain, m_surf == SSettings, m_adjOpen, nav);
    if (m_surf == SLut || m_surf == SGallery)
        freshNav = QRect(0, 0, 120, 47).contains(nav);
    if (cooldown && !freshNav && m_clickPageReady && m_fg && !m_pressId &&
        !m_captureCmdPending && m_camState != CamEngine::Capturing && !m_devPending && !m_devFinalizing) {
        if (m_surf == SMain) {
            freshNav = m_adjOpen || leftHit(nav, m_ndAvailSnap != 0, !m_capsKnownSnap || m_hasAfSnap) ||
                       QRect(114, 1, 200, 26).contains(nav) || QRect(326, 1, 200, 26).contains(nav) ||
                       (adjAvailable() && QRect(278, 314, 84, 46).contains(nav));
        } else if (m_surf == SSettings) {
            freshNav = QRect(0, 50, 140, portrait() ? 590 : 310).contains(nav) ||
                       (m_setSel >= 0 && m_setSel <= SetDiag && QRect(148, 52, 200, 308).contains(nav));
        } else if (m_surf == SLut) {
            freshNav = headerAction==1 || QRect(5, 52, 287, portrait()?288:308).contains(nav) ||
                       // Safe, non-saving panel only. lutsTap checks the exact
                       // photo/button rectangles before committing any action.
                       QRect(295,51,345,portrait()?281:303).contains(nav);
        } else if (m_surf == SGallery) {
            freshNav = (m_galView < 0 && nav.y() >= 52);
        } else if (m_surf == SOpt) freshNav = true;
    }
    if (m_optTrans || m_optTransSwallowTouch || (cooldown && !freshNav)) {
        GLOG(QString("INPUT guard surf=%1 transition=%2 tail=%3 cooldown=%4 x=%5 y=%6")
             .arg(int(m_surf)).arg(int(m_optTrans)).arg(int(m_optTransSwallowTouch))
             .arg(int(cooldown)).arg(nav.x()).arg(nav.y()));
        m_pressSwallowed = true; m_drag = false; e->accept(); return;
    }
    if (m_surf == SSettings) {
        if (m_kinSurf == 4) { m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0; }
        m_lastDy = 0;
    }
    m_pickNeedMousePress = false;
    m_pressSwallowed = false;   // 前次手势被系统打断也不丢下一次合法按下
    if (m_devConfirmAfterBg) { m_devConfirmAfterBg = false; GLOG("BG deferred confirm intent cleared by user input"); }
#ifdef PCAM_TARGET_N8
    if (!m_fg) setForeground(true);   // r123-N8：焦点事件丢失后的自愈（收到触摸即视为回前台 → 250ms 后 openEngine）
#endif
    g_rspT0 = QDateTime::currentMSecsSinceEpoch();
    m_listTapCancelled=false;
    if (m_surf==SGallery) m_galPressStamp=deleteCooling() ? QString() : m_galPaintedStamp;
    m_press = m_last = e->pos(); m_drag = false; m_pressId = headerAction ? 50+headerAction : 0; m_touchTapHandled = false;   // 2026-12-24：防御性清触摸去重标记
    if (m_optSnap) { m_optSnap = false; m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0; }
    m_zoomSwPending = false; m_zoomSwApp = false;   // r72：新的一次按下 → 清手势判定
    m_zoomTickLogged = false; m_zoomAfKeptLogged = false;   // 同版修订：新手势的日志首记标志复位
    m_scroll0 = (m_surf == SLut) ? m_lutScroll : (m_surf == SGallery ? m_galScroll : (m_surf == SOpt ? m_optScroll : (m_surf == SSettings ? m_setScroll : m_zoomStep)));
    m_lutFoldScroll0 = m_lutFoldScroll;                         // LUT 左栏按压起始偏移
    if (m_surf == SMain) {
        // 画面调节滑块：按压即跳转（与变焦滑条同款手感）；面板展开时其余区域不产生任何主界面按压
        if (m_adjOpen) {
            const int a = adjHit(e->pos());
            if (a) {
                m_pressId = a;
                m_scroll0 = a == 21 ? m_sat : (a == 22 ? m_contrast : m_bright);  // Before this drag, for FG0 rollback.
                // 审计修复：只有点左侧名称才归零；按旋钮/滑条必须按位置开始拖动，否则整个滑块都失效
                const bool resetTap = (e->pos().x() < 132);  // Keep the full leftmost knob (x=150 +/- 17) draggable.
                m_adjResetTap = resetTap;   // 归零后同手势抖动不拖成极端值；按旋钮时 resetTap=false 正常拖动
                const int v = resetTap ? 0 : adjPosToStep(e->pos().x());   // 横向：按压即跳到对应档位
                if (a == 21) { if (m_sat != v) m_adjTick.start(); m_sat = v; }
                else if (a == 22) { if (m_contrast != v) m_adjTick.start(); m_contrast = v; }
                else { if (m_bright != v) m_adjTick.start(); m_bright = v; }
                update(vfRect());
                return;
            }
            m_pressId = 0;                                          // 面板空白区：只等松手关闭，绝不触发快门等主界面按钮
            return;
        }
        // Keep the same physical 4:3 swipe area in all three layouts. Buttons take precedence.
        // 点击仍是点对焦（见 mouseReleaseEvent 的 startAf）。旧的「点左侧滑条直接跳档」已移除。
        int r = railHit(e->pos());
        if (!r) r = leftHit(e->pos(), m_ndAvailSnap != 0, !m_capsKnownSnap != 0 || m_hasAfSnap != 0);
        m_pressId = r;
        // 只有快门/素材库/模式做按压重建（其余按钮立即响应，避免重绘延迟）
        if (r == 1 || r == 2 || r == 3) { m_railDirty = true; update(railButtonRect(r)); }
        if (r >= 10 && r <= 15) { m_barDirty = true; update(QRect(0, 25, 150, 314)); }   // r55：按下立即画按下态（r71：恢复全量重绘，不再跳过取景层）
        if (!r) {   // r55：顶部两条 / 底部画面调节胶囊 的按下反馈
            if (e->pos().y() < 48) {
                if (QRect(114, 1, 200, 26).contains(e->pos())) { m_pressId = 41; update(QRect(114, 1, 200, 26)); }
                else if (QRect(326, 1, 200, 26).contains(e->pos())) { m_pressId = 42; update(QRect(326, 1, 200, 26)); }
            } else if (adjAvailable() && QRect(278, 314, 84, 46).contains(e->pos())) { m_pressId = 43; update(QRect(278, 314, 84, 46)); }   // 2026-12-19：扩大调整按钮按压区（含边缘）
        }
        // r72：什么都没命中且在 4:3 画面区 → 记成「可能是变焦滑动」，等 mouseMove 判定方向
        m_zoomSwPending = (m_pressId == 0 && QRect(80, 0, 480, 360).contains(portrait() ? m_ui.focus : e->pos()));
    }
}

void PCamWindow::mouseMoveEvent(QMouseEvent *e)
{
    if (m_pickNeedMousePress) { e->accept(); return; }
    if (m_pressSwallowed) { e->accept(); return; }
    if (m_touchScrolledList) return;   // Symbian SDK 0号触点 Touch+Mouse 双发：触摸滚动已接管，合成鼠标移动不能再按 m_scroll0 回拉
    if (m_surf == SDev && m_devDiscardPending) return;   // 2026-12-25：删除等待/重试期间忽略合成 mouse move，防 NR/手势串入
    m_last = e->pos();
    // 列表页（LUT/素材库/二级选项）用更低拖动阈值：滑动即时响应，无"慢半秒"粘滞感
    const bool listSurf = (m_surf == SLut || m_surf == SGallery || m_surf == SOpt || m_surf == SSettings);
#ifdef PCAM_TARGET_N8
    // 2026-12-26 N8：Symbian 同时合成鼠标事件，若这里仍 5px 判拖动，触摸已放宽到24px也会被鼠标路径rolling抢走。
    // 与触摸同一阈值；起手越阈时记一个扣除余量的拖动基准点，避免第一帧跳24px。
    static QPoint s_n8DragRef;
    const bool firstWheelDrag = m_surf == SOpt && !m_drag;
    // 六轮纯纵向起手保留机上常见的 ≤16px 按压漂移容差。其余列表与斜向/横向沿用原门槛。
    const QPoint wheelDelta = m_last - m_press;
    const bool wheelStarts = firstWheelDrag && m_optKind != 6 &&
        qAbs(wheelDelta.y()) > 16 && qAbs(wheelDelta.y()) > qAbs(wheelDelta.x());
    const int listDragSlop = wheelStarts ? 16 : kTouchSlop;
    if (listSurf && (m_last-m_press).manhattanLength()>24) m_listTapCancelled=true;
    const bool verticalList=listSurf && !(m_surf==SGallery && m_galView>=0);
    if (verticalList && !m_drag && m_press.x()<18 && m_last.x()-m_press.x()>8 &&
        m_last.x()-m_press.x()>qAbs(m_last.y()-m_press.y())) return;
    const bool crossed=verticalList ? qAbs(wheelDelta.y())>listDragSlop :
                       wheelDelta.manhattanLength()>(listSurf?listDragSlop:14);
    if (crossed) {
        if (!m_drag && listSurf) {
            const QPoint dd0 = m_last - m_press;
            s_n8DragRef = m_press;
            if (verticalList) {
                // 对角起手可能仅总位移越过阈值，纵向扣除不得超过实际移动距离。
                const int trim = qMin(kTouchSlop, qAbs(dd0.y()));
                if (qAbs(dd0.y()) < qAbs(dd0.x())) s_n8DragRef.setY(m_last.y());
                else s_n8DragRef.ry() += (dd0.y() > 0 ? trim : -trim);
            } else if (qAbs(dd0.x()) >= qAbs(dd0.y())) s_n8DragRef.rx() += (dd0.x() > 0 ? kTouchSlop : -kTouchSlop);
            else s_n8DragRef.ry() += (dd0.y() > 0 ? kTouchSlop : -kTouchSlop);
        }
        m_drag = true;
        if (m_surf == SDev) m_devLastTapT = 0;   // r102：冲洗页一拖动 → 清双击首击
    }
    const QPoint dragRef = (listSurf && m_drag) ? s_n8DragRef : m_press;
#else
    if ((m_last - m_press).manhattanLength() > (listSurf ? 5 : 14)) {
        m_drag = true;
        if (m_surf == SDev) m_devLastTapT = 0;   // r102：冲洗页一拖动 → 清双击首击
    }
    const QPoint &dragRef = m_press;
#endif
    if (m_surf == SLut && m_drag && m_press.y() >= 48 && m_press.x() < 292) {
        if (m_press.x() < 140) {                                    // 左栏：文件夹列独立滑动
            m_lutScrFold = true;
            m_lastDy = m_last.y() - dragRef.y() - m_lutFoldScroll0 + m_lutFoldScroll;
            const int ns = qBound(0, m_lutFoldScroll0 - (m_last.y() - dragRef.y()), qMax(0, (m_lutDirs.size() + 1) * 36 - (portrait()?288:308)));
            if (ns != m_lutFoldScroll) { m_lutFoldScroll = ns; update(); }   // r110：LUT 页一律整屏 update（r95 同款：Symbian raster 局部更新不稳）
        } else {                                                    // 右栏：LUT 列表独立滑动
            m_lutScrFold = false;
            m_lastDy = m_last.y() - dragRef.y() - m_scroll0 + m_lutScroll;
            const int ns = qBound(0, m_scroll0 - (m_last.y() - dragRef.y()), qMax(0, m_lutVis.size() * 36 - (portrait()?288:308)));
            if (ns != m_lutScroll) { m_lutScroll = ns; update(); }   // r110：整屏 update（防局部更新花屏）
        }
    } else if (m_surf == SGallery && m_drag && m_galView < 0 && m_press.y()>=46) {
        m_lastDy = m_last.y() - dragRef.y() - m_scroll0 + m_galScroll;
        const int ns = qBound(0, m_scroll0 - (m_last.y() - dragRef.y()), GalleryLayout(portrait()).limit(m_galFiles.size()));
        if (ns != m_galScroll) { m_galScroll = ns; m_galLastScrollMs = QDateTime::currentMSecsSinceEpoch(); update(GalleryLayout(portrait()).grid()); }
    } else if (m_surf == SOpt && m_drag) {
        int anchorY = dragRef.y();
#ifdef PCAM_TARGET_N8
        // 斜向起手时，横纵总位移已过阈值但纵向可能不足 24px。只扣实际纵向余量，避免首帧反向。
        if (m_optKind != 6 && firstWheelDrag) {
            const QPoint delta = m_last - m_press;
            const int trim = qMin(wheelStarts ? 8 : kTouchSlop, qAbs(delta.y()));
            anchorY = (qAbs(delta.y()) < qAbs(delta.x())) ? m_last.y()
                    : m_press.y() + (delta.y() > 0 ? trim : -trim);
            s_n8DragRef.setY(anchorY);
        }
#endif
        m_lastDy = m_last.y() - anchorY - m_scroll0 + m_optScroll;
        const int lo = (m_optKind == 6) ? 0 : -117;
        const int ns = qBound(lo, m_scroll0 - (m_last.y() - anchorY), optScrollMax());
        if (ns != m_optScroll) { m_optScroll = ns; if (m_optKind != 6 && !m_optVals.isEmpty()) { int ci = (m_optScroll + 142) / 50; if (ci < 0) ci = 0; if (ci >= m_optVals.size()) ci = m_optVals.size() - 1; if (ci != m_optSel) { m_optSel = ci; m_optRowsSel = -9999; } } update((m_optKind == 6) ? QRect(0, 0, 230, 360) : QRect(0, 0, 640, 360)); }
    } else if (m_surf == SSettings && m_drag && settingsScrollHit(m_press)) {
        // 仅有合成鼠标时沿用 LUT 的位移与释放速度；触摸已接管时由上方直接返回。
        const int target = qBound(0, m_scroll0 - (m_last.y() - dragRef.y()), SetCount * 46 - (portrait() ? 578 : 298));
        m_lastDy = m_setScroll - target;
        if (m_lastDy) { m_setMouseMoveClk.start(); listScroll(4, m_lastDy); }
    } else if (m_surf == SMain && m_zoomSwPending && m_pressId == 0) {
        // Run along the physical short edge. A portrait swipe starting in the back strip stays a back gesture.
        const QPoint dd = m_last - m_press;
        if (m_ui.zoomIntent(dd,18)) {
            m_zoomSwPending = false; m_zoomSwApp = true;
            m_scroll0 = m_zoomStep;
            m_pressId = 8;
            m_zoomUi = true;                                   // 一开始滑动 → 整个变焦模块显示出来
            m_zoomSendCount = 0; m_zoomAckMaxMS = 0; m_zoomTickLogged = false; m_zoomAfKeptLogged = false;   // 同版修订：本次手势遥测清零
            const int zs0 = qBound(0, m_scroll0 + m_ui.zoomDelta(m_last-m_press) * 100 / 200, 100);   // r73：滑动变焦更跟手（200px = 满量程，原 282）
            if (zs0 != m_zoomStep) { m_zoomStep = zs0; if (!m_zoomT->isActive()) m_zoomT->start(); }
            GLOG(QString("ZOOM swipe start %1%").arg(m_zoomStep));
            update(vfRect());
        }
    } else if (m_surf == SMain && m_pressId == 8) {
        // After acquisition, returning exactly to the origin must also restore the start value.
        {
            const int zs = qBound(0, m_scroll0 + m_ui.zoomDelta(m_last-m_press) * 100 / 200, 100);   // r73：200px=100%
            if (zs != m_zoomStep) {                                 // r13：档位未变不调 ECam、不重绘（少大量无效硬件调用）
                m_zoomStep = zs;
                if (!m_zoomT->isActive()) m_zoomT->start();          // r65：拖动中合并 ECam 下发（60ms 最多一次，发最新 m_zoomStep）
                update(QRect(62, 24, 96, 314));                     // 只重绘滑条+百分比区域（r59：随整体左移 10px）
            }
        }
    } else if (m_surf == SMain && m_pressId >= 21 && m_pressId <= 23) {
        // Keep tracking when the pointer returns to the exact press location.
        if (m_adjResetTap) return;   // r125-n8：点名称/数值归零的这次手势内一律不拖动（轻滑出也不会把 0 跳成 −50）
        if (m_drag || (m_last - m_press).manhattanLength() > 1) {
            m_drag = true;
            const int v = adjPosToStep(m_last.x());                  // r17：101 档，直接 1:1 跟手
            bool changed = false;
            if (m_pressId == 21) { if (m_sat != v) { m_adjTick.start(); m_sat = v; changed = true; } }
            else if (m_pressId == 22) { if (m_contrast != v) { m_adjTick.start(); m_contrast = v; changed = true; } }
            else { if (m_bright != v) { m_adjTick.start(); m_bright = v; changed = true; } }
            if (changed) {                                          // r13：未变化不重绘；r74：拖动中 16ms 合并刷新一次预览（更顺）
                if (!m_adjPaintT->isActive()) { update(vfRect()); m_adjPaintT->start(); }
            }
        }
    } else if (m_surf == SDev && m_pressId == 0 && devUiReady() && !m_devCancel && devTextureAtRest()
               && m_press.x() >= 18 && m_press.x() < m_dz.view.width() && m_press.y() >= 0 && m_press.y() < m_dz.view.height()) {   // 审计修复：左缘18px留给边缘划返，NR不抢占
        // 2026-12-23 新交互：像取景框变焦一样整块4:3图片左右滑动调NR；起手横向>16px才触发；拖动中才显示滑块。
        const QPoint dd0 = m_last - m_press;
        if (qAbs(dd0.x()) >= 16 && qAbs(dd0.x()) > qAbs(dd0.y())) {
            // 审计修复：双端归零后 m_nr 仍保留调整档用于切回，但滑条必须从0位置起拖（否则滑块仍停在旧值）
            m_nrBeforeZeroSwipe = m_nr;   // 2026-12-25：若从0档视图起手，保存原调整档；滑回原点/FG0 时恢复
            m_pressId = 32; m_nrAtPress = m_devNrZeroActive ? 0 : m_nr; m_devNrZeroAtPress = m_devNrZeroActive; m_devLastTapT = 0;   // U3：记住按下前生效档位
#ifdef Q_OS_SYMBIAN
            User::ResetInactivityTime();
#endif
            const int v0 = qBound(-50, m_nrAtPress + dd0.x() * 100 / 200, 50);
            m_devDragNr = v0; m_nrTick.start();
            if (m_nrPulseT) m_nrPulseT->start();
            GLOG(QString("NR swipe start press=%1,%2 base=%3 v=%4").arg(m_press.x()).arg(m_press.y()).arg(m_nrAtPress).arg(m_devDragNr));
            dirtyAll();
        }
    } else if (m_surf == SDev && m_pressId == 32 && devTextureAtRest()) {
        const int dx = m_last.x() - m_press.x();
        const int v = qBound(-50, m_nrAtPress + dx * 100 / 200, 50);   // 200px=满量程，与取景变焦手感一致
        if (v != m_devDragNr) { m_devDragNr = v; m_nrTick.start(); if (m_nrPulseT) m_nrPulseT->start();
            if (!m_nrPaintT->isActive()) { update(QRect(0, 146, 480, 68)); m_nrPaintT->start(); }
        }
    }
}

void PCamWindow::mouseReleaseEvent(QMouseEvent *e)
{
    const QPoint pt = e->pos();
    if (m_pressSwallowed) { m_pressSwallowed = false; m_pressId = 0; m_drag = false; m_touchTapHandled = true; e->accept(); return; }   // 审计修复：被冷却挡下的 press，其 release 不得用旧 m_press 走边缘/AF
    if (m_pickNeedMousePress) { e->accept(); return; }
    // A coalesced swipe can contain just the two endpoints. Route it through the same acquisition gate.
    if (m_surf==SMain && m_zoomSwPending && !m_pressId && !m_touchTapHandled &&
        !m_touchScrolledList && m_ui.zoomIntent(pt-m_press,18)) mouseMoveEvent(e);
    if (m_surf != SDev) m_pickNeedMousePress = true;   // 一个按下只分派一次，重复 release 不补点
    g_rspT0 = QDateTime::currentMSecsSinceEpoch();
    const bool wasTouchScroll = m_touchScrolledList;
    const bool wasPinchTail = m_galPinchTail; m_galPinchTail = false;
    m_touchScrolledList = false;
    const int pid = m_pressId; m_pressId = 0;
    if (m_touchTapHandled) { m_touchTapHandled = false; return; }   // v1.22 r120 修订：TouchEnd 已处理这次点按 → 合成 mouseRelease 不重复
    m_zoomSwPending = false;
    if (pid >= 41 && pid <= 43) update();   // r55：松手清掉按下态（没命中动作也要恢复）
    if (pid >= 10 && pid <= 15) { m_barDirty = true; update(QRect(0, 25, 150, 314)); }   // r55：六按钮松手 → 重建未按下态（进入选项页后回主界面也是新的）
    GLOG(QString("RELEASE surf=%1 pid=%2 x=%3 y=%4 drag=%5 touchScroll=%6 dx=%7 dy=%8")
         .arg(int(m_surf)).arg(pid).arg(pt.x()).arg(pt.y()).arg(int(m_drag)).arg(int(wasTouchScroll))
         .arg(pt.x()-m_press.x()).arg(pt.y()-m_press.y()));
    if (pid == 1 || pid == 2 || pid == 3) { m_railDirty = true; update(railButtonRect(pid)); }
    if (pid == 8) {                                       // 变焦滑条松开：v38 只保留已锁 m_af==2，在飞 AF 撤销/重排
        if (m_zoomSwApp && m_surf==SMain && m_fg) {
            const int endStep=qBound(0,m_scroll0+m_ui.zoomDelta(pt-m_press)*100/200,100);
            if (endStep!=m_zoomStep) { m_zoomStep=endStep; if (!m_zoomT->isActive()) m_zoomT->start(); }
        }
        if (m_zoomT->isActive()) {                          // r66：只有还有没发出的最终值才补发一次；已发过就不再重复 setZoom（重复下发给相机 → 画面抖一下）
            m_zoomT->stop();
            onZoomSend();   // v71：若上一档在飞，这里不会塞队列；等回执只补发最新值
        }
        if (!m_zoomInFlight && m_zoomCorrection>=0 && m_maxZoomSnap*m_zoomStep/100==m_zoomSentZoom)
            m_zoomStep=m_zoomCorrection;
        m_zoomCorrection=-1;
        GLOG(QString("ZOOM -> %1% sends=%2 maxAck=%3ms").arg(m_zoomStep).arg(m_zoomSendCount).arg(m_zoomAckMaxMS));
        if (m_zoomSwApp) { m_zoomSwApp = false; m_zoomUi = false; update(vfRect()); GLOG("ZOOM swipe end -> hide ui"); }   // r72：停止滑动 → 立刻隐藏变焦模块
        // v38：成功锁跨触摸变焦保留；在飞AF/失败重试必须由 cancelAfForZoomChange 取消。
        return;
    }
    if (pid >= 21 && pid <= 23) {                             // 画面调节滑块：松手保存 + 立即下发硬件
        // ADJ: final sample may arrive without a corresponding move event.
        if (!m_fg || m_surf!=SMain || !m_adjOpen) { m_adjPaintT->stop(); return; }
        if (!m_adjResetTap && (m_drag || qAbs(pt.x()-m_press.x())>1)) {
            const int value=adjPosToStep(pt.x());
            int &channel=pid==21 ? m_sat : (pid==22 ? m_contrast : m_bright);
            if (channel!=value) { channel=value; m_adjTick.start(); }
        }
        GLOG(QString("ADJ sat=%1 contrast=%2 bright=%3").arg(m_sat).arg(m_contrast).arg(m_bright));
        saveSettings();
        { const bool swA = lutSoftwareAdjust(); camSend(m_cam, CamEngine::CmdSetImageAdjust, swA ? 0 : m_bright * 2, swA ? 0 : m_contrast * 2, swA ? 0 : m_sat * 2); }
        m_adjPaintT->stop(); update(vfRect());   // r74：松手补一次最终刷新
        return;
    }
    // Portrait repositions the controls and maps empty finder space to (320,180).
    // Only the displacement survives that mapping. Keep the physical rail and pill hits.
    if (m_surf == SMain && portrait() && !m_adjOpen && !wasTouchScroll &&
        (pid == 0 || (pid >= 10 && pid <= 15)) && m_ui.focus.x() < 526 &&
        m_ui.start.x() >= 0 && m_ui.start.x() < 18 && pt.x() - m_press.x() > 90) {
        const QPoint d = pt - m_press;
        m_drag = false;
        if (d.x() > qAbs(d.y()) && m_fg && !m_captureCmdPending &&
            m_camState != CamEngine::Capturing && !m_devPending && !m_devFinalizing)
            edgeBackSwipe();
        return;
    }
    if (pid == 31 || pid == 32) {                           // 2026-12-23：整图横向滑动NR松手：值变了才处理；回 0 = 恢复备份不运算
        m_nrPaintT->stop(); update(QRect(0, 146, 480, 68));   // r75：松手补最终帧；滑块在水平中心线180
        // 第二指接管、后台取消或旧页尾部释放都不能提交中间值。
        if (pid == 32) {
            if (m_surf != SDev || !m_fg || !devTextureAtRest() || m_devCancel || m_devConfirmWait || m_devDiscardPending) return;
            m_nr = m_devDragNr;
            if (m_nr != m_nrAtPress) { m_devNrZeroActive = false; m_devShowLut = true; }
        }
        GLOG(QString("NR swipe -> %1").arg(m_nr));
#ifdef Q_OS_SYMBIAN
        User::ResetInactivityTime();                            // 2026-12-23：松手启动后台重算前重置活动计时
#endif
        if (m_surf == SDev && !m_devCancel && m_nr != m_nrAtPress) {
            saveSettings();
            if (m_nr == 0) nrRestore0(); else nrReprocess();
        } else if (m_surf == SDev && !m_devCancel) {
            m_devNrZeroActive = m_devNrZeroAtPress;   // U3：数值回到原位（未改档）→ 恢复按下前的0档/调整档视图
            if (m_devNrZeroAtPress) m_nr = m_nrBeforeZeroSwipe;   // 2026-12-25：从0档视图滑回原点，恢复原调整档（修复 m_nr 被永久清0、双击切不回）
            GLOG(QString("NR swipe unchanged -> restore zeroActive=%1 nr=%2").arg(m_devNrZeroActive ? 1 : 0).arg(m_nr));
            dirtyAll();   // 2026-12-23：数值未变（例如0档视图按到原旋钮位置）松手也强制重绘当前实际档位预览
        }
        return;
    }
    if (m_adjOpen) { m_adjOpen = false; startUiSlide(); dirtyAll(); return; }  // 面板空白区松手：只关闭面板，绝不触发主界面任何按钮
    if (wasTouchScroll) { m_drag = false; return; }   // 2026-12-24：触摸滚动已接管，不再走边缘划返（双重手势修复）
    // edge swipe from the left = back（放大看图时左缘起手是平移图片，不退出素材库）
    if (m_press.x() < 18 && pt.x() - m_press.x() > 90 && !(m_surf == SGallery && m_galView >= 0 && m_galZoom > 1.01)) { edgeBackSwipe(); return; }
    if (wasTouchScroll) { m_drag = false; return; }   // 触摸滚动已算过惯性/吸附；同时清m_drag防缓存移动态/Fast采样永久生效
    // r18：用「是否真的滚动了」判断，而不是 m_drag（手指小抖动不再吞掉点按）
    const int tapDist = (pt - m_press).manhattanLength();
    if (m_surf == SLut) {
        // Buttons never depend on a different column coasting. A write
        // requires the same strict action at both ends of the gesture.
        const bool listDown=m_press.y()>=48 && m_press.x()<292;
        const bool scrolled=listDown && ((m_lutScroll!=m_scroll0)||(m_lutFoldScroll!=m_lutFoldScroll0));
        const int armed=(pid==51 || pid==52) ? pid-50 : 0;
        if (armed || lutHeaderAction(m_press) || lutHeaderAction(pt)) {
            if (armed && !m_listTapCancelled && tapDist <= kTapTolMove &&
                lutHeaderAction(m_press)==armed && lutHeaderAction(pt)==armed) lutsTap(m_press);
            else GLOG(QString("LUT header cancel down=%1 up=%2 dist=%3").arg(armed).arg(lutHeaderAction(pt)).arg(tapDist));
            m_drag=false; return;
        }
        if (scrolled && m_press.y() >= 48 && m_press.x() < 292) { m_kinSurf = 2; m_kinSpeed = qBound(-48, m_lastDy * 3 / 2, 48); if (m_kinSpeed >= 3 || m_kinSpeed <= -3) { m_kinAcc = 0; m_kinClk.start(); m_kinT->start(); } }
        else if (!scrolled && !(m_drag && m_press.y()>=48 && m_press.x()<292) && !m_listTapCancelled && tapDist <= kTapTolMove) lutsTap(
#ifdef PCAM_TARGET_N8
            m_press
#else
            pt
#endif
        );
        else if (!scrolled && QRect(0,0,120,56).contains(m_press) && QRect(0,0,120,56).contains(pt) && tapDist <= 60) lutsTap(m_press);   // N8真机：左上返回手指抖动也触发
        m_drag = false;
        return;
    }
    if (m_surf == SDev) { if (!m_drag || tapDist <= kTapTolMove) devTap(
#ifdef PCAM_TARGET_N8
            m_press
#else
            pt
#endif
        ); m_drag = false; return; }
    if (m_surf == SSettings) {
        if (m_drag && settingsScrollHit(m_press)) {
            if (m_setScroll != m_scroll0 && qAbs(m_lastDy) >= 2 &&
                m_setMouseMoveClk.isValid() && m_setMouseMoveClk.elapsed() < 70) {
                m_kinSurf = 4; m_kinSpeed = qBound(-48, m_lastDy * 3 / 2, 48);
                m_kinAcc = 0; m_kinClk.start(); m_kinT->start();
            }
            m_drag = false; return;   // 到边界或拖回原位也不选中设置行
        }
        if (m_setScroll == m_scroll0 && !m_listTapCancelled && tapDist <= kTapTolMove) settingsTap(
#ifdef PCAM_TARGET_N8
            m_press
#else
            pt
#endif
        );
        else if (m_setScroll == m_scroll0 && settingsBackHit(m_press) && settingsBackHit(pt) && tapDist <= 60) settingsTap(m_press);   // N8真机：左上返回抖动/冷却后补触发
        m_drag = false; return;
    }   // v83：滚动后即使手指回到按点附近也不能误触设置行
    if (m_surf == SGallery) {
        // Qt may release the emulated mouse first. Consume the matching native tail.
        if (m_galView>=0 && !m_galPinching && !wasPinchTail &&
            GalleryLayout(portrait()).action(galHeaderOff(m_galZoom)).contains(m_press))
            m_pickNeedTouchBegin=true;
        if (m_galView>=0 && !GalleryLayout(portrait()).actionAligned(m_press,pt,galHeaderOff(m_galZoom))) {
            m_drag=false; return;
        }
        const bool scrolled = (m_galScroll != m_scroll0);
        if (scrolled) { m_kinSurf = 3; m_kinSpeed = qBound(-48, m_lastDy * 3 / 2, 48); if (m_kinSpeed >= 3 || m_kinSpeed <= -3) { m_kinAcc = 0; m_kinClk.start(); m_kinT->start(); } }
        else if (!m_listTapCancelled && tapDist <= kGalGridTapTol && !wasPinchTail && (m_galView>=0 || !m_drag)) galleryTap(
#ifdef PCAM_TARGET_N8
            m_press
#else
            pt
#endif
        );
        else if (!wasPinchTail) {   // N8真机：左上返回单独放宽抖动（拇指在左上角易漂移>8px）
            const int gh = (m_galView >= 0) ? galHeaderOff(m_galZoom) : 0;
            if (gh < 46 && QRect(0, -gh, portrait() ? 80 : 120, portrait() ? 46 : 56).contains(m_press) && QRect(0,-gh,portrait()?80:120,portrait()?46:56).contains(pt) && tapDist <= 60) galleryTap(m_press);
        }
        if (scrolled) update(GalleryLayout(portrait()).grid());
        m_drag = false;
        return;
    }
    if (m_surf == SOpt) {
        const bool scrolled = (m_optScroll != m_scroll0);
        if (scrolled) {
            if (m_optKind == 6) { m_kinSurf = 1; m_kinSpeed = qBound(-48, m_lastDy * 3 / 2, 48); if (m_kinSpeed >= 3 || m_kinSpeed <= -3) { m_kinAcc = 0; m_kinClk.start(); m_kinT->start(); } }
            else startOptWheelSnap();
        }
        else if (!m_drag && !m_listTapCancelled && tapDist <= kTapTolMove) optTap(
#ifdef PCAM_TARGET_N8
            m_press
#else
            pt
#endif
        );
        m_drag = false;
        return;
    }
    if (pid >= 1 && pid <= 3) {
        // 快门/素材库/设置：以「按下点」判定（手指轻微漂移也算命中——高灵敏度）
        if (pid == 1) {
            // 内置库原有保护也覆盖外部图库和最新拍摄，防拍摄/定稿中被外部程序切后台。
            if (m_devPending || m_camState == CamEngine::Capturing || m_captureCmdPending || m_devFinalizing) {
                setMsg(U("正在保存，请稍候")); update(vfRect()); return;
            }
            if (m_galleryTarget == 1) openGlxGallery();
            else if (m_galleryTarget == 2) openLatestShot();
            else openSurface(SGallery);
    }
        else if (pid == 2) shutter();
        else openSurface(SSettings);            // 设置（下，齿轮按钮）
        return;
    }
    // 左侧六个按钮：以「按下点」判定（手指释放时轻微漂移不算失手——此前按释放点判定导致点很多下无反应）
    if (pid >= 10 && pid <= 15 && (!m_drag || tapDist <= kTapTolMove)) {
        const int lk = leftKindAt(pid - 10, m_ndAvailSnap != 0,
                                  !m_capsKnownSnap != 0 || m_hasAfSnap != 0);
        if (lk >= 0) openOpt(lk);
        return;
    }
    // 底部画面调节胶囊：点击展开/收起（2026-12-19：以按下点判定 + 0..24px 抖动容差；不能用 release pt，否则 1–2px 偏移就掉出 67x34 小框）
    if (pid == 43 && adjAvailable() && QRect(278, 314, 84, 46).contains(m_press) && (!m_drag || tapDist <= 24)) {
        m_adjOpen = !m_adjOpen;
        startUiSlide();
        GLOG(QString("ADJ panel %1 (press %2,%3 rel %4,%5 tap=%6)").arg(m_adjOpen ? "open" : "close").arg(m_press.x()).arg(m_press.y()).arg(pt.x()).arg(pt.y()).arg(tapDist));
        dirtyAll();
        return;
    }
    if (pid == 43) { m_drag = false; return; }   // 按在调整按钮上但未命中：吞掉，绝不落入对焦
    // 顶部两项按按下目标判定，轻微漂移不脱靶，大幅拖出也不落到对焦。
    if (pid == 41 || pid == 42) {
        if (tapDist <= kTapTolMove) {
            if (pid == 41) openSurface(SLut);
            else openOpt(6);
        }
        return;
    }
    if (pt.y() < 48 || m_press.y() < 48) return;
    if (tapDist <= 16 && pt.x() < 640 && camLive()) {         // 仅点按触发对焦；小抖动仍算点按（r18）
        startAf(portrait() ? m_ui.focus : pt, false, true);            // 点按对焦（唯一带 1x1 ROI 的路径）：所有焦段模式均支持（在所选焦段内合焦）
    }
}

// ================================================================ 触摸滚动（比鼠标合成事件更连续，列表滑动顺滑）
// 统一列表滚动（供触摸 / 鼠标 / 惯性三路使用）
bool PCamWindow::listScroll(int surf, int dy)
{
    if (surf == 4) {
        if (m_surf != SSettings) return false;
        const int ns = qBound(0, m_setScroll - dy, SetCount * 46 - (portrait() ? 578 : 298));   // 根据设置项数量保留末行下方 16px
        if (ns == m_setScroll) return false;
        m_setScroll = ns;
        update(settingsScrollRect(portrait()));
        return true;
    }
    if (surf == 1) {
        const int lo = (m_optKind == 6) ? 0 : -117;
        const int ns = qBound(lo, m_optScroll - dy, optScrollMax());
        if (ns == m_optScroll) return false;                                  // r13：到边界 → 不重绘（不空转）
        m_optScroll = ns;
        if (m_optKind != 6 && !m_optVals.isEmpty()) { int ci = (m_optScroll + 142) / 50; if (ci < 0) ci = 0; if (ci >= m_optVals.size()) ci = m_optVals.size() - 1; if (ci != m_optSel) { m_optSel = ci; m_optRowsSel = -9999; } }
        // 整条窄列全高重绘（0..360）：行会滚进标题区下方与窗口底部之外，区域必须覆盖上下边界，否则出现撕裂
        update((m_optKind == 6) ? QRect(0, 0, 230, 360) : QRect(0, 0, 640, 360));
        return true;
    } else if (surf == 2) {
        if (m_lutScrFold) {                                             // 左栏：文件夹列
            const int ns = qBound(0, m_lutFoldScroll - dy, qMax(0, (m_lutDirs.size() + 1) * 36 - (portrait()?288:308)));
            if (ns == m_lutFoldScroll) return false;
            m_lutFoldScroll = ns;
            update();   // r110：整屏 update（原 QRect(0,50,140,310) 局部）
            return true;
        } else {                                                        // 右栏：LUT 列表
            const int ns = qBound(0, m_lutScroll - dy, qMax(0, m_lutVis.size() * 36 - (portrait()?288:308)));
            if (ns == m_lutScroll) return false;
            m_lutScroll = ns;
            update();   // r110：整屏 update（原 QRect(140,50,152,310) 局部）
            return true;
        }
    } else if (surf == 3) {
        const int ns = qBound(0, m_galScroll - dy, GalleryLayout(portrait()).limit(m_galFiles.size()));
        if (ns == m_galScroll) return false;
        m_galScroll = ns;
        // A bounded continuation is protected from its release. Re-arming
        // the brake on every timer tick would swallow the next real tap.
        m_galLastScrollMs = m_gridGesture.coasting ? m_gridGesture.tailAt : QDateTime::currentMSecsSinceEpoch();
        update(GalleryLayout(portrait()).grid());
        return true;
    }
    return false;
}

// 惯性滚动（r14：时间基——按真实流逝 ms 计算位移与衰减，不再假设每次 tick 恰好 16ms）
void PCamWindow::onKin()
{
    if (m_optSnap) {
        if (!m_fg || m_surf != SOpt) { m_optSnap = false; m_kinT->stop(); return; }
        // 松手即应用，吸附只负责余下最多半档。按经过时间减速，不让延迟回调拖长动画。
        const int offset = m_optSnapFrom - m_optSnapTo;
        const int distance = qAbs(offset);
        const int duration = 48 + qMin(48, distance * 2);
        const int elapsed = (int)qBound<qint64>(0, m_kinClk.elapsed(), duration);
        const int left = duration - elapsed, div = duration * duration;
        const int rem = (distance * left * left + div / 2) / div;
        if (!rem) {
            m_optScroll = m_optSnapTo; m_optSnap = false; m_kinT->stop();
            const int ti = (m_optSnapTo + 117) / 50;
            if (ti != optAppliedIndex()) { m_optTapFromWheel = true; optTap(QPoint(320, 180)); m_optTapFromWheel = false; }   // 只有值真的变了才下发（ISO/AF 不白重启）；程序化应用不算居中单击
            else { m_optSel = ti; GLOG(QString("OPT snap finalize sel=%1 applied=%2 scroll=%3 (unchanged -> refresh only)").arg(ti).arg(optAppliedIndex()).arg(m_optScroll)); update(); }
            return;
        }
        const int next = m_optSnapTo + (offset < 0 ? -rem : rem);
        if (next == m_optScroll) return;
        m_optScroll = next;
        if (!m_optVals.isEmpty()) { int ci = (m_optScroll + 142) / 50; if (ci < 0) ci = 0; if (ci >= m_optVals.size()) ci = m_optVals.size() - 1; if (ci != m_optSel) { m_optSel = ci; m_optRowsSel = -9999; } }
        update(QRect(0, 0, 640, 360));
        return;
    }
    if (!m_fg) { m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0; return; }   // r101
    if (m_kinSurf <= 0 || m_kinSpeed == 0) { m_kinT->stop(); m_kinSurf = 0; return; }
    qint64 dt = m_kinClk.isValid() ? m_kinClk.restart() : 16;
#ifdef Q_OS_SYMBIAN
    if (m_kinSurf==3 && dt>m_gridDelivery.tickMax && glogEnabled())
        m_gridDelivery.tickMax=int(qMin<qint64>(60000,dt));
#endif
    if (dt < 1) dt = 1;
    if (dt > 48) dt = 48;                                           // 卡顿时封顶，防跳屏
    const int step = (int)((qint64)m_kinSpeed * dt / 16);
    if (step != 0 && !listScroll(m_kinSurf, step)) {                // 到边界：立刻停
        m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0; update(); return;
    }
    m_kinAcc += dt;
    while (m_kinAcc >= 16) { m_kinSpeed = m_kinSpeed * 92 / 100; m_kinAcc -= 16; }   // ×0.92 / 16ms：滑行 ≈ 初速像素/16ms × 12.5
    if (m_kinSpeed > -3 && m_kinSpeed < 3) { m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0; update(); }
}

// 冲图手势始终在 480×360 图框里计算。拖动与捏合均从按下时的坐标算起，高清图换入不改变锚点。
static QPointF devBoundPan(const QSize &fit, const QSize &view, qreal zoom, QPointF p)
{
    const qreal mx = qMax(qreal(0), qreal((fit.width() * zoom - view.width()) * 0.5));
    const qreal my = qMax(qreal(0), qreal((fit.height() * zoom - view.height()) * 0.5));
    return QPointF(mx > 0 ? qBound(-mx, p.x(), mx) : 0, my > 0 ? qBound(-my, p.y(), my) : 0);
}

#include "devgesture_p.inc"

#include "gridinput_p.inc"

bool PCamWindow::event(QEvent *e)
{
    // Touch and its mouse mirror must see the same page deadline after a clock
    // correction (e.g. network time on wake). Keep the existing per-action rules.
    if (m_inputBlockedUntil && m_pageGuardAge.isValid() &&
        (e->type()==QEvent::MouseButtonPress || e->type()==QEvent::MouseButtonDblClick ||
         e->type()==QEvent::MouseButtonRelease || e->type()==QEvent::TouchBegin ||
         e->type()==QEvent::TouchUpdate || e->type()==QEvent::TouchEnd)) {
        const qint64 remaining=m_pageGuardSpan-m_pageGuardAge.elapsed();
        if (remaining<=0) m_inputBlockedUntil=0;
        else {
            const qint64 until=QDateTime::currentMSecsSinceEpoch()+remaining;
            if (qAbs(until-m_inputBlockedUntil)>16) m_inputBlockedUntil=until;
        }
    }
    // A new interaction on the viewfinder supersedes an automatic retake,
    // including the AF wait. Let the original event reach its normal handler.
    if ((e->type()==QEvent::TouchBegin || e->type()==QEvent::MouseButtonPress ||
         e->type()==QEvent::MouseButtonDblClick) && m_surf==SMain && m_captureRetry)
        cancelPendingRetry();
    if ((m_panelDownUntil || ((m_surf==SLut || m_surf==SSettings) && !m_pickNeedMousePress)) &&
        (e->type()==QEvent::WindowDeactivate || e->type()==QEvent::ApplicationDeactivate ||
                             e->type()==QEvent::Leave)) {
        m_panelTapTimer->stop(); m_panelContact=PanelContact();
        m_panelDownUntil=0; m_pressId=0; m_pickNeedTouchBegin=m_pickNeedMousePress=true;
        m_touchScrolledList=m_touchScr=m_drag=false;
    }
    if (mapUiEvent(e)) return true;
    // On S60 the last native touch may precede all the mouse samples in
    // the same group. Only pair confirmed dual reports in the category list.
    // Never delay the option controls or turn an end into a second press.
    if (m_surf==SSettings) {
        PanelContact &g=m_panelContact;
        const QEvent::Type t=e->type();
        const bool native=t==QEvent::TouchEnd;
        if (t==QEvent::MouseButtonPress || t==QEvent::MouseButtonDblClick || t==QEvent::TouchBegin) {
            if (g.panelEnd) m_panelTapTimer->stop();
            g=PanelContact();
            g.panelPair=m_ui.touch && m_ui.mouse;
        } else if (g.panelPair && (native || t==QEvent::MouseButtonRelease)) {
            if (g.panelEnd) {
                if (g.panelEnd==(native?1:2)) { e->accept(); return true; }
                m_panelTapTimer->stop();
                g=PanelContact();
                if (!native) m_panelDownUntil=0;
            } else if (m_panelDownUntil && !m_pickNeedMousePress && !m_pickNeedTouchBegin &&
                       !m_pressSwallowed && !m_drag && !m_touchScr && !m_touchScrolledList &&
                       !m_listTapCancelled && settingsScrollHit(m_press) && m_press.x()>=18) {
                QPoint target;
                bool wait=true;
                if (native) {
                    const QList<QTouchEvent::TouchPoint> &pts=static_cast<QTouchEvent*>(e)->touchPoints();
                    wait=pts.size()==1 && pts.first().state()==Qt::TouchPointReleased &&
                        pts.first().id()==m_ui.panelFinger &&
                        (pts.first().lastScreenPos()-pts.first().startScreenPos()).manhattanLength()<=4;
                    if (wait) target=pts.first().pos().toPoint();
                } else target=static_cast<QMouseEvent*>(e)->pos();
                if (wait && (!native || (target-m_press).manhattanLength()<=4)) {
                    g.panelEnd=native?1:2; g.down=m_press; g.last=target; g.pose=m_ui.pose;
                    g.stopMs=int(m_touchClk.elapsed()); g.stopScroll=m_setScroll;
                    m_panelTapTimer->start(24); // only a missing twin waits for this timer
                    e->accept(); return true;
                }
                g.panelPair=false;
            }
        }
    }
    if ((m_surf==SLut || (m_surf==SGallery && m_galView<0)) && galleryGridEvent(e)) return true;
    if (m_surf == SDev && devZoomEvent(e)) { e->accept(); return true; }
    // 2026-12-24：Qt4.8无TouchCancel；用Leave/失激活做等价的手势取消清理，避免残留pinch/惯性
    if (m_surf == SGallery && m_galView >= 0 && (e->type() == QEvent::Leave || e->type() == QEvent::WindowDeactivate || e->type() == QEvent::ApplicationDeactivate)) {
        if (m_galPinching || m_touchScr || m_galReanchor || m_galPinchTail) { m_galPinching = false; m_touchScr = false; m_galReanchor = false; m_galPinchTail = false; m_touchTapHandled = true; m_galPinchVel = 0; m_galPinchPrevT = 0; if (m_galZoomAnimT) m_galZoomAnimT->stop(); update(); }
    }
    if (e->type() == QEvent::TouchBegin || e->type() == QEvent::TouchUpdate || e->type() == QEvent::TouchEnd) {
        // 原生触摸可直接触发 galleryTap，独立于 Qt 合成鼠标手势配对。
        if (e->type() == QEvent::TouchBegin) {
            m_pickNeedTouchBegin = m_lutPickSaving;
            m_pickTouchHeld = m_lutPickSaving;
            // A press during the page guard must not become a delete when the guard expires.
            if (m_surf==SGallery && m_galView>=0 &&
                QDateTime::currentMSecsSinceEpoch()<m_inputBlockedUntil) {
                const QList<QTouchEvent::TouchPoint> &down=static_cast<QTouchEvent*>(e)->touchPoints();
                if (down.size()==1 && GalleryLayout(portrait()).action(galHeaderOff(m_galZoom)).contains(down.first().pos().toPoint())) {
                    m_pickNeedTouchBegin=m_pickTouchHeld=m_pickNeedMousePress=true;
                    GLOG("INPUT gallery action blocked at press");
                }
            }
        }
        if (m_pickNeedTouchBegin) {
            if (e->type() == QEvent::TouchEnd) m_pickTouchHeld = false;
            e->accept(); return true;
        }
        if (!m_optTrans && e->type() == QEvent::TouchBegin) m_optTransSwallowTouch = false;
        if (m_optTrans || m_optTransSwallowTouch) {   // 2026-12-25/26：转场中开始的触摸要整段吞到抬指，防动画结束后用旧 m_touchStart 触发选项
            if (e->type() == QEvent::TouchBegin) m_optTransSwallowTouch = true;
            if (e->type() == QEvent::TouchEnd) {
                QTouchEvent *te0 = static_cast<QTouchEvent *>(e);
                const QList<QTouchEvent::TouchPoint> &p0 = te0->touchPoints();
                bool anyActive = false;
                for (int k = 0; k < p0.size(); ++k) if (p0[k].state() != Qt::TouchPointReleased) { anyActive = true; break; }
                if (!anyActive) m_optTransSwallowTouch = false;
            }
            e->accept(); return true;
        }
        QTouchEvent *te = static_cast<QTouchEvent *>(e);
        const QList<QTouchEvent::TouchPoint> &pts = te->touchPoints();
        // 素材库全屏看图：双指缩放 / 单指移动；不再走列表滚动路径
        if (m_surf == SGallery && m_galView >= 0) {
            // Qt4.8 Symbian：touchPoints 含 state==Released 的已抬指。必须只看活动点，否则抬一指后仍按双指中心/距离算，
            // 余指无法平移；主指先抬时也可能把余指当点击。
            QList<QTouchEvent::TouchPoint> act;
            for (int k = 0; k < pts.size(); k++) if (pts[k].state() != Qt::TouchPointReleased) act.append(pts[k]);
            if (act.size() >= 2) {
                if (act[0].id() > act[1].id()) qSwap(act[0], act[1]);
                const QPointF c = (act[0].pos() + act[1].pos()) / 2.0;
                const QPointF dd = act[0].pos() - act[1].pos();
                const qreal d = sqrt(dd.x() * dd.x() + dd.y() * dd.y());
                const bool samePair = m_galPinching && act[0].id() == m_galPinchId0 && act[1].id() == m_galPinchId1;
                if (!samePair) {
                    m_galPinching = true; if (m_galZoomAnimT) m_galZoomAnimT->stop(); s_galTapT = 0; if (m_galPhys) m_galPhys->StopPhysics(); m_touchScr = false; m_galReanchor = false; m_galFling = false; m_galFlingVX = 0; m_galFlingVY = 0; m_galPinchId0 = act[0].id(); m_galPinchId1 = act[1].id();
                    m_galZoom0 = m_galZoom; m_galPinchDist0 = qMax((qreal)0.01, d);
                    m_galPinchCenter0 = c; m_galPan0 = m_galPan;
                    m_galPinchPrevZoom = m_galZoom; m_galPinchPrevT = QDateTime::currentMSecsSinceEpoch(); m_galPinchVel = 0;
                    if (m_galHiDec) m_galHiDec->requestStop();   // 审计修复：缩放过程中停后台全尺寸解码，避免抢单核CPU造成捏合卡顿；松手后 onGalTick 自动重启
                    GLOG(QString("GAL pinch start zoom=%1 dist=%2").arg(m_galZoom, 0, 'f', 2).arg(d, 0, 'f', 1));
                } else if (e->type() == QEvent::TouchUpdate) {
                    const qreal nz = qBound((qreal)0.90, m_galZoom0 * d / m_galPinchDist0, (qreal)10.5);   // 捏合允许轻微越界，松手回弹   // 2026-12-25：官方glxzoomview常量10.0→最大10×
                    const QRect v0 = galViewArea(m_galZoom0, portrait()), v1 = galViewArea(nz, portrait());
                    const qreal cy0 = v0.top() + v0.height() / 2.0, cy1 = v1.top() + v1.height() / 2.0;
                    if (m_galFitW > 0 && m_galFitH > 0) {
                        const qreal ix = (m_galPinchCenter0.x() - v0.width() / 2.0 - m_galPan0.x()) / (m_galFitW * m_galZoom0) + 0.5;
                        const qreal iy = (m_galPinchCenter0.y() - cy0 - m_galPan0.y()) / (m_galFitH * m_galZoom0) + 0.5;
                        m_galPan.setX(c.x() - v1.width() / 2.0 + m_galFitW * nz / 2.0 - ix * m_galFitW * nz);
                        m_galPan.setY(c.y() - cy1 + m_galFitH * nz / 2.0 - iy * m_galFitH * nz);
                    } else m_galPan = m_galPan0 + (c - m_galPinchCenter0);
                    m_galZoom = nz;
                    { const qint64 nt = QDateTime::currentMSecsSinceEpoch(); if (m_galPinchPrevT > 0 && nt > m_galPinchPrevT) { const qreal dt = (nt - m_galPinchPrevT) / 1000.0; if (dt > 0.005) m_galPinchVel = m_galPinchVel * 0.4 + ((nz - m_galPinchPrevZoom) / dt) * 0.6; } m_galPinchPrevZoom = nz; m_galPinchPrevT = nt; }
                    qreal mx = 0, my = 0; galPanMax(m_galFitW * m_galZoom, m_galFitH * m_galZoom, v1, &mx, &my, m_galZoom);
                    m_galPan.setX(qBound(-mx, mx, m_galPan.x())); m_galPan.setY(qBound(-my, my, m_galPan.y()));
                    // update() 本身合并同一轮重绘。15ms 到达的输入也要送达，不丢隔帧和最后一点。
                    update();
                }
                te->accept(); return true;
            }
            if (act.isEmpty()) {   // 0个活动点：可能是捏合全抬，也可能是单指 TouchEnd（只带一个 Released 点）
                if (m_galPinching) { GLOG(QString("GAL pinch end zoom=%1 vel=%2").arg(m_galZoom, 0, 'f', 2).arg(m_galPinchVel, 0, 'f', 2)); if (m_galPinchPrevT > 0 && QDateTime::currentMSecsSinceEpoch() - m_galPinchPrevT > 90) m_galPinchVel = 0; m_galPinching = false; m_galReanchor = true; m_galPinchTail = true; m_touchTapHandled = true; m_touchScr = false; if (qAbs(m_galPinchVel) > 0.12 || m_galZoom < 1.0 || m_galZoom > 10.0) { const qreal tz = qBound((qreal)1.0, (qreal)(m_galZoom + m_galPinchVel * 0.22), (qreal)10.0); if (qAbs(tz - m_galZoom) > 0.02) { m_galZoomAnimFrom = m_galZoom; m_galZoomAnimTo = tz; m_galZoomAnimDur = 260; m_galZoomAnimPanFrom = m_galPan; { const QRect gvT = galViewArea(tz, portrait()); qreal mxT = 0, myT = 0; galPanMax(m_galFitW * tz, m_galFitH * tz, gvT, &mxT, &myT, tz); m_galZoomAnimPanTo = QPointF(qBound(-mxT, mxT, m_galPan.x()), qBound(-myT, myT, m_galPan.y())); } m_galZoomAnimClock.restart(); if (m_galZoomAnimT) m_galZoomAnimT->start(); } } m_galPinchVel = 0; m_galPinchPrevT = 0; update(); te->accept(); return true; }
                const QPoint up = pts.isEmpty() ? m_touchLast : QPoint(pts[pts.size() - 1].pos().x(), pts[pts.size() - 1].pos().y());
                bool isTap = false;
                const QRect actionBox=GalleryLayout(portrait()).action(galHeaderOff(m_galZoom));
                if (actionBox.contains(m_touchStart) && (pts.isEmpty() || !actionBox.contains(up) ||
                    (up-m_touchStart).manhattanLength()>24)) m_listTapCancelled=true;
                if (!m_listTapCancelled && !m_touchTapHandled && !m_galPinchTail && !m_touchScr && e->type() == QEvent::TouchEnd && (up - m_touchStart).manhattanLength() <= kGalTapTol) {
                    m_galPan = m_galPanAtTouch;
                    if (GalleryLayout(portrait()).action(galHeaderOff(m_galZoom)).contains(m_touchStart))
                        m_pickNeedTouchBegin=true;
                    if (GalleryLayout(portrait()).actionAligned(m_touchStart,up,galHeaderOff(m_galZoom)))
                        galleryTap(m_touchStart);
                    isTap = true;
                }
#ifdef Q_OS_SYMBIAN
                if (e->type() == QEvent::TouchEnd && m_touchScr) {   // 审计修复：用自管惯性替代坐标不匹配的AKN物理（原实现pan只能向一个方向，底部看不到还会自动回弹向下）
                    const qint64 ft = QDateTime::currentMSecsSinceEpoch();
                    if (ft - m_galTouchLastT > 120) { m_galFlingVX = 0; m_galFlingVY = 0; }
                    const qreal zf = qBound((qreal)0.45, (qreal)2.5 / qMax((qreal)1.0, m_galZoom), (qreal)1.0);   // 高倍细节平移惯性减弱，便于精确移动
                    m_galFlingVX = qBound((double)-1.2, (double)(m_galFlingVX * 0.75 * zf), (double)1.2); m_galFlingVY = qBound((double)-1.2, (double)(m_galFlingVY * 0.75 * zf), (double)1.2);
                    m_galFling = (qAbs(m_galFlingVX) > 0.02 || qAbs(m_galFlingVY) > 0.02); m_galFlingT = ft;
                    if (m_galFling) { if (m_galT && m_galT->interval() != 16) m_galT->setInterval(16); if (m_galT && !m_galT->isActive()) m_galT->start(); }
                    GLOG(QString("GAL pan release vel=(%1,%2) fling=%3").arg(m_galFlingVX, 0, 'f', 2).arg(m_galFlingVY, 0, 'f', 2).arg(m_galFling ? 1 : 0));
                }
#endif
                m_touchScr = false; m_galReanchor = false;   // m_galPinchTail 留到合成 mouseRelease 消费（防止其再按 tapDist 误触 galleryTap）
                if (isTap) m_touchTapHandled = true;
                te->accept(); update(); return true;
            }
            // 恰好 1 个活动点：从捏合变单指 → 重锚；若捏合已结束，本手指不再算点击。
            if (m_galPinching) { GLOG(QString("GAL pinch end zoom=%1 vel=%2").arg(m_galZoom, 0, 'f', 2).arg(m_galPinchVel, 0, 'f', 2)); if (m_galPinchPrevT > 0 && QDateTime::currentMSecsSinceEpoch() - m_galPinchPrevT > 90) m_galPinchVel = 0; m_galPinching = false; m_galReanchor = true; m_galPinchTail = true; m_touchTapHandled = true; m_touchScr = false; if (qAbs(m_galPinchVel) > 0.12 || m_galZoom < 1.0 || m_galZoom > 10.0) { const qreal tz = qBound((qreal)1.0, (qreal)(m_galZoom + m_galPinchVel * 0.22), (qreal)10.0); if (qAbs(tz - m_galZoom) > 0.02) { m_galZoomAnimFrom = m_galZoom; m_galZoomAnimTo = tz; m_galZoomAnimDur = 260; m_galZoomAnimPanFrom = m_galPan; { const QRect gvT = galViewArea(tz, portrait()); qreal mxT = 0, myT = 0; galPanMax(m_galFitW * tz, m_galFitH * tz, gvT, &mxT, &myT, tz); m_galZoomAnimPanTo = QPointF(qBound(-mxT, mxT, m_galPan.x()), qBound(-myT, myT, m_galPan.y())); } m_galZoomAnimClock.restart(); if (m_galZoomAnimT) m_galZoomAnimT->start(); } } m_galPinchVel = 0; m_galPinchPrevT = 0; }
            const QPoint ip(act[0].pos().x(), act[0].pos().y());
            if (m_galReanchor) {
                m_galReanchor = false; m_touchStart = m_touchLast = ip; m_touchScr = false; m_galPanAtTouch = m_galPan; update();
                if (e->type() == QEvent::TouchEnd) { te->accept(); return true; }
            }
            if (e->type() == QEvent::TouchBegin) {
                m_galPressStamp=deleteCooling() ? QString() : m_galPaintedStamp;
                m_listTapCancelled=false;
                m_touchStart = m_touchLast = ip; m_touchScr = false;
                m_galPanAtTouch = m_galPan; m_touchTapHandled = false; m_galReanchor = false; m_galPinchTail = false; m_touchScrolledList = false; m_galPhysStartT.HomeTime(); if (m_galPhys) m_galPhys->StopPhysics();   // 官方TTime：公元0纪元，不能用1970 epoch
                m_galFling = false; m_galFlingVX = 0; m_galFlingVY = 0; m_galTouchLastT = QDateTime::currentMSecsSinceEpoch();
                if (m_galT && m_galT->interval() != 50) m_galT->setInterval(50);
            } else if (e->type() == QEvent::TouchUpdate) {
                if ((ip-m_touchStart).manhattanLength()>24) m_listTapCancelled=true;
                const QPoint panPrev = m_touchLast;
                m_touchLast = ip;
                if (!m_touchScr && (ip - m_touchStart).manhattanLength() > kGalTouchSlop) {
                    m_touchScr = true; s_galTapT = 0; m_touchTapHandled = false;
#ifdef PCAM_TARGET_N8
                    // 2026-12-26 N8：越过30px才起手平移，扣掉阈值余量，第一帧不跳30px
                    const QPoint gd0 = ip - m_touchStart;
                    if (qAbs(gd0.x()) >= qAbs(gd0.y())) m_galPanAtTouch.rx() -= (gd0.x() > 0 ? kGalTouchSlop : -kGalTouchSlop);
                    else m_galPanAtTouch.ry() -= (gd0.y() > 0 ? kGalTouchSlop : -kGalTouchSlop);
#endif
                }
                if (m_touchScr) {
                    const qint64 flingNow = QDateTime::currentMSecsSinceEpoch(); const qint64 flingDt = flingNow - m_galTouchLastT;
                    if (flingDt > 0) {
                        if (flingDt < 200) {
                            qreal ax = (ip.x() - panPrev.x()) / (qreal)flingDt, ay = (ip.y() - panPrev.y()) / (qreal)flingDt;
                            ax = qBound((double)-1.4, (double)ax, (double)1.4); ay = qBound((double)-1.4, (double)ay, (double)1.4);
                            m_galFlingVX = m_galFlingVX * 0.65 + ax * 0.35; m_galFlingVY = m_galFlingVY * 0.65 + ay * 0.35;
                        } else { m_galFlingVX = 0; m_galFlingVY = 0; }
                        m_galTouchLastT = flingNow;
                    }
                    m_galPan = m_galPanAtTouch + (ip - m_touchStart);
                    const QRect gva = galViewArea(m_galZoom, portrait());
                    qreal mx = 0, my = 0; galPanMax(m_galFitW * m_galZoom, m_galFitH * m_galZoom, gva, &mx, &my, m_galZoom);
                    m_galPan.setX(qBound(-mx, mx, m_galPan.x())); m_galPan.setY(qBound(-my, my, m_galPan.y()));
                    { static qint64 s_lastGalPanUpd = 0; const qint64 panNow = QDateTime::currentMSecsSinceEpoch(); if (panNow < s_lastGalPanUpd || panNow - s_lastGalPanUpd >= 24) { s_lastGalPanUpd = panNow; update(gva); } }   // 平移合并刷新24ms，防触摸高频重绘堆积
#ifdef Q_OS_SYMBIAN
                    if (m_galPhys) m_galPhys->RegisterPanningPosition(TPoint(ip.x() - panPrev.x(), ip.y() - panPrev.y()));
#endif
                }
            } else {
                bool isTap = false;
                const QRect actionBox=GalleryLayout(portrait()).action(galHeaderOff(m_galZoom));
                if (actionBox.contains(m_touchStart) && (!actionBox.contains(ip) ||
                    (ip-m_touchStart).manhattanLength()>24)) m_listTapCancelled=true;
                if (!m_listTapCancelled && !m_touchTapHandled && !m_galPinchTail && (ip - m_touchStart).manhattanLength() <= kGalTapTol) {
                    m_galPan = m_galPanAtTouch;
                    if (GalleryLayout(portrait()).action(galHeaderOff(m_galZoom)).contains(m_touchStart))
                        m_pickNeedTouchBegin=true;
                    if (GalleryLayout(portrait()).actionAligned(m_touchStart,ip,galHeaderOff(m_galZoom)))
                        galleryTap(m_touchStart);
                    isTap = true;
                }   // 以终点判点按：手抖<=容差仍算；捏合余指不算点击
                m_touchScr = false;
                if (isTap) m_touchTapHandled = true;   // 只有真调用galleryTap才吞合成鼠标；纯平移不吞，否则左缘划返会被挡掉（m_galPinchTail 留到 mouseRelease 消费）
                te->accept(); update(); return true;
            }
            te->accept(); return true;
        }
        if (m_surf == SOpt && pts.size() > 1) {   // 选项页单指拖动时来了第二/第三指：结束拖动并提交当前中心值，避免 m_touchScr 永久挂住
            if (m_touchScr) {
                m_touchScr = false; m_touchScrolledList = false; m_touchTapHandled = true;
                m_touchStart = m_touchLast = QPoint(pts[0].pos().x(), pts[0].pos().y());   // 2026-12-24：重锚防余指用旧起点重触发滚动
                if (m_optKind != 6) startOptWheelSnap();
                else { m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0; }
            }
            te->accept(); return true;
        }
        // LUT list gestures already belong to galleryGridEvent. Reuse
        // the same down/up guards for native-only and paired panel input.
        const bool panelInput=(m_surf==SSettings || m_surf==SLut);
        if (panelInput && pts.size()>1) {
            m_panelDownUntil=0; m_pressId=0; m_listTapCancelled=true;
            m_touchScr=m_touchScrolledList=m_drag=false;
            m_pickNeedMousePress=m_pickNeedTouchBegin=true; te->accept(); return true;
        }
        if (panelInput && pts.isEmpty() && m_panelDownUntil) {
            m_panelDownUntil=0; m_pressId=0; m_pickNeedMousePress=m_pickNeedTouchBegin=true;
        }
        if (pts.isEmpty()) {   // 有些平台/取消路径的 TouchEnd 会带空点集：照样收尾，别让 m_touchScr 留到下一次触摸
            // 空点集结束的设置拖动仍须吞掉后续合成 release，即使撞边或回到原位。
            if (m_surf == SSettings && m_touchScrolledList) m_touchTapHandled = true;
            if (m_surf == SOpt && m_touchScr && m_optKind != 6) {
                m_touchTapHandled = true; m_drag = false; startOptWheelSnap();
            }
            m_touchScr = false; m_touchScrolledList = false; m_galPinching = false; m_galReanchor = false; m_galPinchTail = false;
            te->accept(); return true;
        }
        if (pts.size() == 1) {                              // 单指：滚动；多指不做处理（双指缩放已废弃）
            const QPoint ip(pts[0].pos().x(), pts[0].pos().y());
            if (e->type() == QEvent::TouchBegin) {
                m_listTapCancelled=false;
                m_touchStart = m_touchLast = ip;
                if (m_surf == SSettings) m_scroll0 = m_setScroll;
                else if (m_surf == SOpt) m_scroll0 = m_optScroll;
                else if (m_surf == SLut) { m_scroll0=m_lutScroll; m_lutFoldScroll0=m_lutFoldScroll; }
                else if (m_surf == SGallery && m_galView<0) m_scroll0=m_galScroll;
                m_touchScr = false;
                m_touchTapHandled = false;   // v1.22 r120 修订：新手势开始 → 清去重标记
                m_touchScrolledList = false;
                m_lastDy = 0;
                m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0;
                m_optSnap = false;
                m_touchClk.start(); m_tsN = 1; m_tsY[0] = ip.y(); m_tsT[0] = 0;   // r14：开始速度采样
                if (panelInput) {
                    m_ui.panelFinger=pts.first().id();
                    m_panelDownUntil=0;
                    if (!m_ui.mouse || m_pickNeedMousePress || (m_press-ip).manhattanLength()>24) {
                        QMouseEvent down(QEvent::MouseButtonPress,ip,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
                        mousePressEvent(&down);
                    }
                    if (m_pressSwallowed || m_pickNeedMousePress) {
                        m_pickNeedMousePress=m_pickNeedTouchBegin=m_pickTouchHeld=true;
                        m_pressId=0;
                    } else m_panelDownUntil=QDateTime::currentMSecsSinceEpoch()+120;
                    te->accept(); return true;
                }
            } else if (e->type() == QEvent::TouchUpdate) {
                if ((m_surf==SSettings || m_surf==SLut || m_surf==SOpt) &&
                    (ip-m_touchStart).manhattanLength()>24) m_listTapCancelled=true;
                const qint64 tt = m_touchClk.elapsed();
                if (m_tsN < 8) { m_tsY[m_tsN] = ip.y(); m_tsT[m_tsN] = tt; m_tsN++; }
                else { for (int k = 1; k < 8; k++) { m_tsY[k - 1] = m_tsY[k]; m_tsT[k - 1] = m_tsT[k]; } m_tsY[7] = ip.y(); m_tsT[7] = tt; }
                const QPoint ld0 = ip - m_touchStart;
                // 与合成鼠标使用完全相同的起步门槛和首段扣量，不把 24px 整段都吃掉。
                const bool wheelStarts = m_surf == SOpt && m_optKind != 6 && !m_touchScr &&
                    qAbs(ld0.y()) > 16 && qAbs(ld0.y()) > qAbs(ld0.x());
                const bool verticalList=(m_surf==SSettings || m_surf==SLut || m_surf==SOpt ||
                                         (m_surf==SGallery && m_galView<0));
                if (!m_touchScr && (verticalList ? qAbs(ld0.y()) : ld0.manhattanLength()) > (wheelStarts ? 16 : kTouchSlop)) {
                    m_touchScr = true;
#ifdef PCAM_TARGET_N8
                    if (qAbs(ld0.y()) >= qAbs(ld0.x())) {
                        const int trim = ((m_surf == SSettings && settingsScrollHit(m_touchStart))
                                          || (m_surf == SOpt && m_optKind != 6))
                            ? qMin(wheelStarts ? 8 : kTouchSlop, qAbs(ld0.y())) : kTouchSlop;
                        m_touchLast.setY(m_touchStart.y() + (ld0.y() > 0 ? trim : -trim));
                    } else {
                        m_touchLast = ip;   // 横向起手：本帧不产生竖向滚动
                    }
#endif
                }
                // 左缘起手横向右滑=返回：不进入列表滚动，TouchEnd统一执行 edgeBackSwipe（放大看图时左缘是平移）
                const bool edgeListSurf = (m_surf == SOpt || m_surf == SLut || m_surf == SGallery || m_surf == SSettings);
                if (edgeListSurf && m_touchStart.x() < 18 && (ip.x() - m_touchStart.x()) > 8 && qAbs(ip.x() - m_touchStart.x()) > qAbs(ip.y() - m_touchStart.y())
                    && !(m_surf == SGallery && m_galView >= 0 && m_galZoom > 1.01)) { m_touchScr = false; te->accept(); return true; }
                if (m_touchScr) {
                    const int dy = ip.y() - m_touchLast.y();
                    m_touchLast = ip;
                    m_lastDy = dy;
                    const int surf = (m_surf == SOpt) ? 1 : (m_surf == SLut ? 2 : (m_surf == SGallery ? 3 :
                        (m_surf == SSettings && settingsScrollHit(m_touchStart) ? 4 : 0)));
                    if (surf) {
                        // LUT 页：顶栏/预览图区域起手不滚动（与鼠标路径门控一致，保留返回按钮与预览区点击语义）
                        if (surf==3 && m_galView<0 && m_touchStart.y()<46) {
                            // The gallery header never scrolls the grid. Dispatch only on mouse release.
                            m_touchScr=false; te->accept(); return true;
                        } else if (surf == 2 && (m_touchStart.y() < 48 || m_touchStart.x() >= 292)) { /* 不消费，交回合成鼠标路径 */ }
                        else {
                            if (surf == 2) m_lutScrFold = (m_touchStart.x() < 140);
                            // 同一触点先发 mouseMove 时扣掉已移动部分，不叠加第一段。
                            int step=dy;
                            if (!m_touchScrolledList) {
                                if (surf==1) step+=m_optScroll-m_scroll0;
                                else if (surf==2) step+=m_lutScrFold ? m_lutFoldScroll-m_lutFoldScroll0 : m_lutScroll-m_scroll0;
                                else if (surf==3) step+=m_galScroll-m_scroll0;
                                else if (surf==4) step+=m_setScroll-m_scroll0;
                            }
                            listScroll(surf, step); m_touchScrolledList = true;   // 审计修复：进入列表滚动/到边界拖动一律吞合成 tap，避免 5–16px 边界拖动误选
                            te->accept(); return true;
                        }
                    }
                    // 主界面（surf==0）：不消费触摸，交给 Qt 合成鼠标事件（变焦滑条拖动等仍走鼠标路径）
                }
            } else {                                        // TouchEnd
                {   // 左缘右滑返回（列表/选项页/素材库网格）：优先于滚动/惯性处理
                    const int edx = ip.x() - m_touchStart.x(), edy = ip.y() - m_touchStart.y();
                    const bool surfEdge = (m_surf == SOpt || m_surf == SLut || m_surf == SGallery || m_surf == SSettings);
                    if (surfEdge && m_touchStart.x() < 18 && edx > 90 && qAbs(edx) > qAbs(edy)
                        && !(m_surf == SGallery && m_galView >= 0 && m_galZoom > 1.01)) {
                        m_touchScr = false; m_touchScrolledList = false; m_touchTapHandled = true; m_drag = false; te->accept();
                        GLOG(QString("EDGE touch back surf=%1 dx=%2").arg((int)m_surf).arg(edx));
                        edgeBackSwipe(); return true;
                    }
                }
                // Settings category column only. S60 can batch a complete
                // flick into an end point, or expose it only in screen history.
                // Keep option taps, the back strip and real drags independent.
                if (m_surf==SSettings && m_panelDownUntil && !m_pickNeedMousePress &&
                    !m_touchScrolledList && !m_touchScr && !m_listTapCancelled && !m_drag &&
                    settingsScrollHit(m_touchStart) && m_touchStart.x()>=18 &&
                    pts.first().id()==m_ui.panelFinger && pts.first().state()==Qt::TouchPointReleased) {
                    bool quiet=true;
                    for (int sample=1;sample<m_tsN;++sample)
                        if (qAbs(m_tsY[sample]-m_touchStart.y())>4) quiet=false;
                    QPoint travel=ip-m_touchStart;
                    bool history=false;
                    if (travel.manhattanLength()<=4) {
                        const QTouchEvent::TouchPoint &pt=pts.first();
                        const QPoint a=pt.startScreenPos().toPoint(), b=pt.lastScreenPos().toPoint(), c=pt.screenPos().toPoint();
                        const QRect screen(0,0,640,360);
                        if (!a.isNull() && !b.isNull() && !c.isNull() && screen.contains(a) &&
                            screen.contains(b) && screen.contains(c) &&
                            (m_ui.display(a).toPoint()-m_touchStart).manhattanLength()<=2 &&
                            (m_ui.display(c).toPoint()-ip).manhattanLength()<=2) {
                            travel=m_ui.display(b).toPoint()-m_ui.display(a).toPoint();
                            history=true;
                        }
                    }
                    if (quiet && qAbs(travel.y())>24 && qAbs(travel.y())>qAbs(travel.x())) {
                        int dy=travel.y();
#ifdef PCAM_TARGET_N8
                        dy+=dy<0 ? 24 : -24;
#endif
                        listScroll(4,dy+(m_setScroll-m_scroll0));
                        m_touchScr=m_touchScrolledList=m_listTapCancelled=true;
                        m_tsY[1]=m_touchStart.y()+dy; m_tsT[1]=m_touchClk.elapsed(); m_tsN=2;
                        if (m_setScroll==m_scroll0 || m_tsT[1]>=160) m_tsN=1; // no stale launch
                        GLOG(QString("SET final dy=%1 history=%2").arg(dy).arg(int(history)));
                    }
                }
                if (panelInput) {
                    const bool armed=m_panelDownUntil!=0;
                    m_panelDownUntil=0;
                    if (!m_touchScrolledList) {
                        m_touchScr=false;
                        if (armed && !m_pickNeedMousePress) {
                            QMouseEvent up(QEvent::MouseButtonRelease,ip,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
                            mouseReleaseEvent(&up);
                        }
                        te->accept(); return true;
                    }
                    m_listTapCancelled=true;
                }
                // A completed native list drag owns its release only. Keep
                // its inertia samples, reject a mirrored up, and let the next
                // independent mouse press act even if its source changed.
                const bool didScroll=m_touchScrolledList;
                if (didScroll && (m_surf==SSettings || m_surf==SOpt)) {
                    m_touchScrolledList=false;
                    m_pickNeedMousePress=true;
                    m_touchTapHandled=true; m_pressId=0; m_drag=false;
                }
                if (m_touchScr) {
                    m_touchScr = false;
                    const int surf = (m_surf == SOpt) ? 1 : (m_surf == SLut ? 2 : (m_surf == SGallery ? 3 :
                        (m_surf == SSettings && settingsScrollHit(m_touchStart) ? 4 : 0)));
                    if (surf) {
                        // r18：小抖动算点按；2026-12-25：素材库更严格——实际滚动过/滚动位置变了就绝不算点击，阈值16→8px
                        const int tapLim = (surf == 3) ? kGalGridTapTol : kTapTolMove;
                        const bool tapOk = (surf == 3) ? (!didScroll && m_galScroll == m_scroll0 && (ip - m_touchStart).manhattanLength() <= tapLim) : (!didScroll && (ip - m_touchStart).manhattanLength() <= tapLim);
                        if (surf != 4 && tapOk && !m_listTapCancelled) {
#ifdef PCAM_TARGET_N8
                            const QPoint tapPtN8 = m_touchStart;   // 2026-12-26 N8：点按用按下点命中，抬手漂移不再脱靶
#else
                            const QPoint tapPtN8 = ip;
#endif
                            if (surf == 1) { m_optScroll = m_scroll0; optTap(tapPtN8); }
                            else if (surf == 2) { te->accept(); return true; } // handled by the panel or grid owner
                            else { m_galScroll = m_scroll0; galleryTap(tapPtN8); }
                            m_drag = false;
                            m_touchTapHandled = true;   // v1.22 r120 修订：TouchEnd 已处理 → 合成 mouseRelease 不再重复
                            dirtyAll();
                            te->accept();
                            return true;
                        }
                        if (!didScroll) { te->accept(); return true; }   // v1.22 r120 修订：非列表区起手滑动 → 不起惯性
                        if (m_surf == SOpt && m_optKind != 6) { startOptWheelSnap(); te->accept(); return true; }   // 滚动松手 → 吸附中心线并应用
                        // r14：用「t−y 采样」算真实速度（px/ms → px/16ms），不再用最后一段位移 ×1.5 拍脑袋
                        int sp = 0;
                        const qint64 now = m_touchClk.elapsed();
                        if (m_tsN >= 2) {
                            const int ly = m_tsY[m_tsN - 1]; const qint64 lt = m_tsT[m_tsN - 1];
                            int k = m_tsN - 2;
                            while (k > 0 && lt - m_tsT[k] < 90) k--;          // 取 ~90ms 内的最早采样
                            const qint64 dt = lt - m_tsT[k];
                            if (dt >= 8 && now - lt < 70)                     // 松手前指尖已停住 → 不发惯性
                                sp = (ly - m_tsY[k]) * 16 / (int)dt;          // px / 16ms
                        }
                        m_kinSurf = surf; m_kinSpeed = qBound(-48, sp, 48);
                        if (m_kinSpeed >= 3 || m_kinSpeed <= -3) { m_kinAcc = 0; m_kinClk.start(); m_kinT->start(); }
                        else if (surf == 3) update(GalleryLayout(portrait()).grid());   // 2026-12-23：无惯性松手补平滑帧
                        m_drag = false;
                        te->accept();
                        return true;
                    }
                }
                m_touchScr = false;
            }
        }
    }
    return QWidget::event(e);
}

// ================================================================ animation
// 冲洗进度圈和负片渐显分别调度，渐显进度按单调时间计算。
void PCamWindow::onAnim(){
    if (!m_fg || m_surf != SDev) { m_anim->stop(); return; }   // r101：后台不跑动画
    const qint64 fel = m_devFade && m_devFadeStart.isValid() ? m_devFadeStart.elapsed() : m_devFadeDur;
    if (m_devFade && fel < m_devFadeDur) {
        // Stage changes, taps, rotation and the final frame still invalidate the whole page.
        // update(QRect) maps the entire photo and its overlays to the current glass orientation.
        const bool pictureOnly = fel >= 33 && m_devShowLut && devUiReady() &&
            !m_devCancel && !m_restore0AfterFinal && !m_restore0Pending && !m_pressId &&
            !m_dz.active && m_dz.zoom == qreal(1) && !m_ui.travel && m_slide.page < 0 &&
            !m_devGraded.isNull() && m_msg.isEmpty() && m_devOut.isEmpty();
        update(pictureOnly ? QRect(0,0,480,360) : vfRect());
        return;
    }
    if (m_devFade) {                                                      // r92：渐显到点 → 清标志 + 强制最终成片整屏帧
        m_devFade = false;                                                //      （以前直接 stop → 可能定格在最后的半混合帧）
        update(vfRect());
        return;                                                           // 下一 tick 再进转圈分支
    }
    if (m_devBusy || m_devConfirmWait) {
        // r104：r95 起转圈动画 = 33ms 一次整屏 drawDev（808 单核上一次 20–40ms ≈ 吃满主线程）→ 后台 worker 的 img.save 被拖慢 10 倍
        //       （1114 日志：JOB FINAL img.save 36399ms ok=1，commit 132ms；历史上 16–42s 的慢保存全部发生在 busy/confirmWait 动画运行期间）
        //       → 节流到 250ms 一帧（转圈角度按墙钟算，照样在转），把 CPU 让给 worker。
        static qint64 s_lastBusyUpd = 0;
        const qint64 nowB = QDateTime::currentMSecsSinceEpoch();
#ifdef PCAM_TARGET_N8
        const qint64 busyGap = 500;   // 2026-12-26 N8：保存/冲洗转圈降为2fps，少与后台解码/NR/保存抢CPU
#else
        const qint64 busyGap = 250;
#endif
        if (nowB < s_lastBusyUpd || nowB - s_lastBusyUpd >= busyGap) { s_lastBusyUpd = nowB; update(vfRect()); }
        return;
    }
    m_anim->stop();
}


// 2026-12-25：原生 808 EV 页直方图移植（Histogram.qml：128×72 = 128×64 的 1px 竖线 + 底部 6px 黑→白标尺）。
// N8 选项页按此前定稿保持灰底、暂停取景器；直方图取进入页面时最后一帧并按当前 EV/WB 软件增益重算，
// 因此调 EV 时直方图会跟着变，但不是实时取景直方图。808 为实时版（见 paintEvent SOpt）。
static QByteArray lumHistogram128(const QImage &img, const QRect &area, int rows=120)
{
    QByteArray out(128, 0);
    if (img.isNull()) return out;
    const QRect a = area.intersected(img.rect());
    if (a.isEmpty()) return out;
    int h[256] = {0};
    const int step = qMax(1, qMin(a.width(), a.height()) / rows);
    for (int y = a.top() + step / 2; y <= a.bottom(); y += step) {
        const QRgb *line = img.format() == QImage::Format_RGB32 ? (const QRgb *)img.constScanLine(y) : 0;
        for (int x = a.left() + step / 2; x <= a.right(); x += step) {
            const QRgb c = line ? line[x] : img.pixel(x, y);
            const int v = (qRed(c) * 77 + qGreen(c) * 150 + qBlue(c) * 29) >> 8;
            ++h[v & 255];
        }
    }
    int bins[128] = {0};
    int mx = 0;
    for (int i = 0; i < 128; i++) { bins[i] = h[i * 2] + h[i * 2 + 1]; if (bins[i] > mx) mx = bins[i]; }
    if (mx <= 0) return out;
    for (int i = 0; i < 128; i++) {
        int len = bins[i] * 64 / mx;
        if (bins[i] > 0 && len < 1) len = 1;
        out[i] = (char)qBound(0, len, 64);
    }
    return out;
}

static void drawEvHistogram(QPainter &p, const QByteArray &bins)
{
    if (bins.size() != 128) return;
    const int hx=0, hy=0;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(Qt::NoPen);
    p.fillRect(QRect(0,0,128,72), QColor(0,0,0,72));
    const QColor bar(246, 246, 246, 230);
    for (int i = 0; i < 128; i++) {
        const int len = qBound(0, (int)(unsigned char)bins.at(i), 64);
        if (len > 0) p.fillRect(QRect(hx + i, hy + 64 - len, 1, len), bar);
    }
    QLinearGradient g(hx, 0, hx + 128, 0);
    g.setColorAt(0.0, QColor(0, 0, 0));
    g.setColorAt(1.0, QColor(255, 255, 255));
    p.fillRect(QRect(hx, hy + 66, 128, 6), g);
    p.restore();
}

void PCamWindow::sampleViewHistogram(const QImage &img, bool cover)
{
    if (!cover && m_useShownPreview && m_scaledFrame!=m_framesSnap) return; // Never mark the next frame sampled.
    if (img.isNull()) { m_vfHist.clear(); return; }
    if (!m_vfHist.plot.isNull() && m_vfHist.cover==cover) {
#ifdef PCAM_TARGET_N8
        const int interval=125;
#else
        const int interval=80;
#endif
        if (m_vfHist.frame==m_framesSnap || m_vfHist.age.elapsed()<interval) return;
    }
    if (m_vfHist.plot.isNull()) {
        m_vfHist.plot=QImage(128,72,QImage::Format_ARGB32_Premultiplied);
        if (m_vfHist.plot.isNull()) return;
    }
    m_vfHist.frame=m_framesSnap; m_vfHist.cover=cover; m_vfHist.age.start();
    m_vfHist.plot.fill(0);
    QPainter graph(&m_vfHist.plot);
    drawEvHistogram(graph,lumHistogram128(img,img.rect(),60));
}

void PCamWindow::drawViewHistogram(QPainter &p, bool cover)
{
    if (!m_vfHist.enabled || m_vfHist.plot.isNull() || cover!=m_vfHist.cover) return;
    p.save();
    if (portrait()) p.setWorldTransform(m_ui.transform(),true);
    const int x=cover || portrait()?(!cover && m_zoomUi && m_ui.pose==6?70:10):(m_zoomUi?164:80);
    const int y=cover?8:(portrait()?(m_ui.pose==8?120:(m_zoomUi?142:41)):35);
    p.drawImage(QPoint(x,y),m_vfHist.plot);
    p.restore();
}


// ================================================================ drawing
#ifdef PCAM_TARGET_N8
// 2026-12-26 N8：主界面每帧对 m_bar(150×360) / m_rail(160×360) 两张 ARGB 透明层整幅做 SourceOver，
// 但两层大部分像素 alpha=0（按钮外全是透明）。只在 buildBar/buildRail 时扫描一次非透明包围盒，
// 每帧只混合盒子内像素——逐像素结果与整幅混合相同，少约 7 万像素/帧的无意义 alpha 混合。
static QRect g_n8BarAlphaBox, g_n8RailAlphaBox;
static QRect n8AlphaBoundingBox(const QImage &img)
{
    if (img.isNull()) return QRect();
    const int w = img.width(), h = img.height();
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = 0; y < h; ++y) {
        const QRgb *ln = (const QRgb *)img.constScanLine(y);
        for (int x = 0; x < w; ++x) {
            if (qAlpha(ln[x]) != 0) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            }
        }
    }
    return x1 < x0 ? QRect() : QRect(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
}
#endif

// 迟到的旧页局部刷新不能成为新页首帧。整页请求只补一次，窗口受遮挡时仍能继续绘制。
static bool requireWholePage(int layout, int photo, bool whole, int &lastLayout, int &lastPhoto, bool &queued)
{
    if (!whole && lastLayout >= 0 && !queued && (layout != lastLayout || photo != lastPhoto)) {
        queued = true;
        return true;
    }
    lastLayout = layout; lastPhoto = photo; queued = false;
    return false;
}

void PCamWindow::resetUiFonts()
{
    if (g_uiTall==portrait()) return;
    g_uiTall=portrait();
    m_setLeftCache=QImage(); m_setLeftSel=-1;
    // LUT rows are laid out once in unrotated 134x32 / 144x36 bitmaps. Keep them:
    // list, language, pin and selection changes retain their own invalidation paths.
    // Keep independent landscape and portrait glyphs. buildBar and drawOverlays still check all values.
    qSwap(m_otherPills,m_topPills); qSwap(m_otherTopSig,m_topSig);
    qSwap(m_otherBar,m_barIdle); qSwap(m_otherBarKey,m_barIdleKey);
#ifdef PCAM_TARGET_N8
    qSwap(m_otherBarBox,m_idleBarBox);
#endif
    m_optRows.clear(); m_wheelGold=QImage(); m_wheelGoldLabel.clear();
    for (int i=0;i<8;++i) m_wheelSprites[i].white=QImage();
}

// No timed movement over the startup placeholder. It must always show complete controls.
bool PCamWindow::slideCanMove() const
{
    return m_surf!=SMain || (camLive() && !m_openPending && !m_frameSnap.isNull());
}

bool PCamWindow::slideStatic() const
{
    return m_surf==SMain && (m_slide.hold || m_scaledFrame==m_framesSnap) &&
           !m_adjOpen && !m_pressId && !m_zoomUi && !m_count &&
           m_msg.isEmpty() && !m_barDirty && !m_railDirty && m_af==m_slide.focusState &&
           m_afHasPoint==m_slide.hasFocus && (!m_afHasPoint || m_slide.focus==m_afPt);
}

void PCamWindow::startUiSlide()
{
    if (!slideCanMove()) { stopUiSlide(); m_ui.travel=0; m_ui.slideOffset=QPoint(); return; }
    if (!m_fg || !m_firstPaintLogged || m_optTrans) return;
    m_ui.slideOffset=QPoint();
    m_slideTimer.stop(); m_slide.pending=false;
    m_slide.page=int(m_surf);
    m_slide.frames=0;
    m_slide.panel=m_adjOpen;
    m_slide.side=false;
    m_slide.prep=m_slide.backdrop=m_slide.gap=m_slide.last=0;
    m_slide.hold=m_slide.baked=false;
    m_slide.image=QImage();
    m_ui.travel=144;
}

void PCamWindow::stopUiSlide()
{
    if (m_slide.page<0) return;
    m_slideTimer.stop(); m_slide.pending=false;
    m_slide.page=-1; m_ui.travel=0; m_slide.image=QImage();
    QWidget::update();
}

void PCamWindow::onUiSlideTick()
{
    if (m_slide.page<0) { m_slideTimer.stop(); m_slide.pending=false; return; }
    if (m_slide.page!=int(m_surf) || !m_fg || m_optTrans || !slideCanMove()) { stopUiSlide(); return; }
    const qint64 elapsed=m_slide.clock.elapsed();
    // The first frame owns setup. Don't submit two identical frames after a slow prepare.
    if (m_slide.frames==1 && elapsed<8) return;
    if (elapsed>=240) { stopUiSlide(); return; }  // obscured window or delayed paint
    QWidget::update();
}

void PCamWindow::drawUiPage(QPainter &p)
{
    if (portrait()) drawPortrait(p);
    else if (m_surf==SGallery) drawGallery(p);
    else if (m_surf==SLut) drawLuts(p);
    else if (m_surf==SDev) drawDev(p);
    else if (m_surf==SSettings) { drawSettings(p); drawGalleryToast(p,m_msg); }
}

// Use a separate preparation interval: a slow font, JPEG or LUT must not eat the animation.
// Touch down cancels the slide before any hit test or slider movement.
bool PCamWindow::drawUiSlide(QPainter &p)
{
    if (m_slide.page<0) return false;
    if (!m_fg || int(m_surf)!=m_slide.page || m_optTrans || !slideCanMove()) { stopUiSlide(); return false; }
    if (m_surf==SMain && m_slide.panel!=m_adjOpen) { stopUiSlide(); return false; }
    if (!m_slide.frames) m_slide.clock.start();
    const qint64 elapsed=m_slide.frames?m_slide.clock.elapsed():0;
    m_slide.gap=qMax(m_slide.gap,int(elapsed)-m_slide.last);
    m_slide.last=int(elapsed);
    m_ui.travel=m_slide.side ? UprightUi::wheelRemaining(elapsed) : UprightUi::remaining(elapsed);
    if (!m_ui.travel) {
        GLOG(QString("UI slide page=%1 pose=%2 frames=%3 ms=%4 prep=%5 bg=%6 panel=%7 gap=%8 cached=%9 live=%10 hold=%11 tick=16").arg(m_slide.page).arg(m_ui.pose)
             .arg(m_slide.frames).arg(elapsed).arg(m_slide.prep).arg(m_slide.backdrop).arg(int(m_slide.panel)).arg(m_slide.gap).arg(int(m_slide.baked)).arg(m_slide.liveCost).arg(int(m_slide.hold)));
        m_slideTimer.stop(); m_slide.pending=false;
        m_slide.page=-1; m_slide.image=QImage();
        return false;
    }
    ++m_slide.frames;
    if (!m_slide.pending) {
        m_slide.pending=true;
        // Qt coalesces late timeouts. Don't re-arm from the previous paint.
        m_slideTimer.start(16);
    }
    // Only controls slide over the live view. The rail and sensor frame never move.
    if (m_surf==SMain) {
        if (m_adjOpen) {
            m_ui.slideBody=QRect(0,0,640,360);
            const int dx=m_ui.shift(32);
            m_ui.slideOffset=portrait()?QPoint(0,m_ui.pose==6?-dx:dx):QPoint(dx,0);
        }
        // Use the image already on the glass for the first pose, in exactly the same LUT/size.
        // Never attach a new sensor sequence number to the previous displayed image.
        // A stationary focus rectangle need not defeat the entire rotation cache.
        const bool simple=!m_adjOpen && !m_pressId && !m_zoomUi && !m_count && m_msg.isEmpty();
        if (m_slide.baked && !slideStatic()) {
            m_slide.image=QImage(); m_slide.hold=m_slide.baked=false;
        } else if (m_slide.frames==1) {
            QImage bg(640,360,QImage::Format_RGB16);
            if (!bg.isNull()) {
                QPainter cp(&bg);
                if (cp.isActive()) {
                    m_useShownPreview=!m_adjOpen;
                    if (m_adjOpen) drawAdjBackdrop(cp); else drawVf(cp);
                    m_useShownPreview=false;
                    m_slide.backdrop=int(m_slide.clock.elapsed());
                    m_slide.hold=m_slide.backdrop>=16 || (!m_adjOpen && m_slide.liveCost>=16);
                    // No moving element touches the three fixed keys. Composite them once.
                    // With a cheap live preview, reuse only until the next delivered frame.
                    if (simple && (m_slide.hold || (m_scaledFrame>=0 && m_scaledFrame==m_framesSnap))) {
                        if (m_barDirty) buildBar();
                        if (m_railDirty) buildRail();
                        if (!m_barDirty && !m_railDirty && !m_rail.isNull() && !m_bar.isNull()) {
                            const QRect rail(44,34,112,294);
                            m_slide.focus=m_afPt; m_slide.hasFocus=m_afHasPoint; m_slide.focusState=m_af;
                            // The bracket belongs below the fixed rail even if it touches the shutter.
                            m_slide.railOnTop=m_afHasPoint && m_afPt.x()>=470;
                            if (!m_slide.railOnTop) cp.drawImage(rail.translated(480,0),m_rail,rail);
                            m_slide.baked=true;
                        }
                    }
                    cp.end();
                    m_slide.image=bg;
                }
            }
        } else if (!m_slide.hold && !m_slide.baked) m_slide.image=QImage();
        if (m_slide.baked) {
            p.drawImage(0,0,m_slide.image);
            drawOverlays(p);
            const QRect bar(0,16,80,330);
            const QRect dst=bar.translated(-m_ui.shift(48),portrait()?m_ui.barOffset():0);
            if (!portrait()) p.drawImage(dst,m_bar,bar);
            else {
                p.save(); p.setWorldTransform(m_ui.transform(),true); p.drawImage(dst,m_bar,bar); p.restore();
            }
            if (m_slide.railOnTop) {
                const QRect rr(44,34,112,294);
                p.drawImage(rr.translated(480,0),m_rail,rr);
            }
            return true;
        }
        return false;
    }
    if (m_surf==SOpt && m_slide.side && m_optKind!=6) {
        // N8 owns one compact gray wheel surface. No camera snapshot or input lock.
        if (m_slide.image.isNull()) {
            m_slide.image=QImage(640,360,QImage::Format_RGB16);
            if (m_slide.image.isNull()) { stopUiSlide(); return false; }
            QPainter wheel(&m_slide.image);
            if (!wheel.isActive()) { stopUiSlide(); return false; }
            wheel.fillRect(0,0,640,360,QColor(24,24,24));
            const QByteArray bins=m_histBins;
            if (m_optKind==1) m_histBins.clear();
            drawOpt(wheel);
            m_histBins=bins;
            wheel.end();
        }
        const int left=m_ui.shift(96);
        const QPoint delta(-left,0);
        const QTransform tx=m_ui.transform();
        m_ui.slideOffset=tx.map(delta)-tx.map(QPoint());
        const QRect active=portrait()?QRect(18,140,342,360):QRect(18,0,622,360);
        m_ui.slideBody=tx.mapRect(active);
        p.fillRect(rect(),QColor(24,24,24));
        p.save();
        if (portrait()) p.setWorldTransform(tx,true);
        p.drawImage((portrait()?-140:0)-left,portrait()?140:0,m_slide.image);
        if (m_optKind==1) {
            p.save(); p.translate(10,8); drawEvHistogram(p,m_histBins); p.restore();
        }
        if (!m_barIdle.isNull()) {
            p.setOpacity(qreal(m_ui.travel)/144);
            const QRect src(0,16,80,330);
            p.drawImage(src.translated(86-m_ui.shift(86),portrait()?m_ui.barOffset():0),m_barIdle,src);
        }
        p.restore();
        return true;
    }
    if (m_surf==SOpt) return false;
    if (m_surf!=SGallery && m_surf!=SSettings && m_surf!=SLut && m_surf!=SDev) return false;
    // The grid snapshot stays immutable during motion. The last full paint uses live rows.
    if (m_surf==SGallery && m_slide.photo!=m_galView)
        m_slide.image=QImage();
    if (m_slide.image.isNull()) {
        m_slide.image=QImage(640,360,QImage::Format_RGB16);
        if (m_slide.image.isNull()) { stopUiSlide(); return false; }
        m_slide.scan=m_galScanPending; m_slide.photo=m_galView;
        m_slide.image.fill(0);
        QPainter cache(&m_slide.image);
        if (!cache.isActive()) { stopUiSlide(); return false; }
        drawUiPage(cache);
    }
    const int dx=m_ui.shift(36);
    QPoint offset=portrait()?QPoint(0,m_ui.pose==6?-dx:dx):QPoint(dx,0);
    const QRect screen(0,0,640,360);
    QRect body=screen, fixed;
    if (m_surf==SGallery) {
        // Keep back, colour, confirm and delete aligned during both entry and rotation.
        const int w=portrait()?360:640, h=portrait()?640:360;
        fixed=m_ui.transform().mapRect(QRect(0,0,w,46));
        body=m_ui.transform().mapRect(QRect(0,46,w,h-46));
    } else if (m_surf==SDev) {
        fixed=m_ui.transform().mapRect(portrait()?QRect(0,480,360,160):QRect(480,0,160,360));
        body=m_ui.transform().mapRect(portrait()?QRect(0,0,360,480):QRect(0,0,480,360));
    }
    m_ui.slideBody=body; m_ui.slideOffset=offset;
    const QRect part=body.intersected(body.translated(offset));
    if (!portrait()) p.fillRect(0,0,dx,360,kInk);
    else p.fillRect(0,m_ui.pose==6?360-dx:0,640,dx,kInk);
    if (!fixed.isEmpty()) p.drawImage(fixed.topLeft(),m_slide.image,fixed);
    p.drawImage(part.topLeft(),m_slide.image,part.translated(-offset));
    return true;
}

void PCamWindow::paintEvent(QPaintEvent *ev)
{
    const int layout = int(m_surf) | (m_surf == SMain && m_adjOpen ? 16 : 0)
        | (m_surf == SDev && m_devCancel ? 32 : 0) | (m_optTrans ? 64 : 0) | (m_ui.pose << 8);
    const int photo = m_surf == SGallery ? m_galView : -1;
    if (requireWholePage(layout, photo, ev->region() == QRegion(rect()),
                         m_lastPaintLayout, m_lastPaintPhoto, m_repairQueued)) {
        GLOG(QString("PAINT resync layout=%1->%2 photo=%3->%4 rects=%5")
             .arg(m_lastPaintLayout).arg(layout).arg(m_lastPaintPhoto).arg(photo).arg(ev->region().rectCount()));
        update(); return;
    }
    QPainter p(this);
#ifdef PCAM_TARGET_N8
    const qint64 n8PaintT0 = QDateTime::currentMSecsSinceEpoch();   // 2026-12-26 N8：每120次主界面paint打印平均/最大绘制耗时
#endif
    p.setClipRegion(ev->region());
    if (m_optTrans) {   // 2026-12-25：400ms OutCubic 转场；只 blit 预渲染层，不在动画里重建 m_bar
        if (g_rspT0) { GLOG(QString("RSP tran frame %1ms after input (closing=%2)").arg(QDateTime::currentMSecsSinceEpoch() - g_rspT0).arg(m_optTransClosing ? 1 : 0)); g_rspT0 = 0; }
        drawOptTransition(p);
        return;
    }
    if (m_surf==SDev && glogEnabled() && (m_devFade || m_devBusy || m_devConfirmWait ||
        m_dz.active || m_dz.zoom>1.01) && ev->region() != QRegion(rect())) {
        const QRect picture=portrait()?m_ui.transform().mapRect(QRect(0,0,360,480)):QRect(0,0,480,360);
        const QRect dirty=ev->region().boundingRect();
        if (dirty.intersects(picture) && !QRegion(picture).subtracted(ev->region()).isEmpty()) {
            static qint64 lastPartial=0;
            const qint64 now=QDateTime::currentMSecsSinceEpoch();
            if (now<lastPartial || now-lastPartial>=1500) {
                lastPartial=now;
                GLOG(QString("DEV partial pose=%1 rect=%2,%3 %4x%5 fade=%6 busy=%7 zoom=%8")
                     .arg(m_ui.pose).arg(dirty.x()).arg(dirty.y()).arg(dirty.width()).arg(dirty.height())
                     .arg(int(m_devFade)).arg(int(m_devBusy)).arg(int(m_dz.zoom*100)));
            }
        }
    }
    if (m_surf == SLut && ev->region() != QRegion(rect())) {
        const QRect br = ev->region().boundingRect();
        GLOG(QString("PAINTLUT partial rects=%1 bbox=%2,%3 %4x%5").arg(ev->region().rectCount()).arg(br.x()).arg(br.y()).arg(br.width()).arg(br.height()));
    }
    // r95：删除 r41 的「转圈块快刷」通道 —— Symbian Qt4.7.4 raster 对 33ms 高频小块 AA 更新不稳（偶发细碎花屏在转圈框附近）；
    //      Always compose the full page. The stable waiting view can reuse its opaque backing.
    const bool sliding = drawUiSlide(p);
    const bool firstCancel=!sliding && m_surf==SDev && m_devCancel && m_cancelSec==0 && m_fg;
    const qint64 devEnter=m_surf==SDev && g_rspT0 ? QDateTime::currentMSecsSinceEpoch() : 0;
#ifdef Q_OS_SYMBIAN
    // Count both portrait and landscape. Do not count cached transitions.
    const bool measure=!sliding && m_surf==SGallery && m_galView<0 && glogEnabled();
    GosClock gridDraw;
    if (measure) gridDraw.start();
#endif
    if (firstCancel) m_waitFrame.panelAt=0;
    if (sliding) { /* cached static page, already painted */ }
    else if (m_surf==SDev && drawDevWaitFrame(p)) { /* complete frame plus live indicator */ }
    else if (portrait()) drawPortrait(p);
    else if (m_surf == SLut) drawLuts(p);
    else if (m_surf == SDev) drawDev(p);
    else if (m_surf == SGallery) drawGallery(p);
    else if (m_surf == SSettings) drawSettings(p);
    else if (m_surf == SOpt) {
        // 用户明确：N8 选项页继续保持深灰纯色背景（不恢复实时预览）；保留 808 同款滚轮 UI
        p.fillRect(rect(), QColor(0x18, 0x18, 0x18));
        p.save(); p.translate(m_ui.shift(36),0); drawOpt(p); p.restore();
    }
    else {
        if (m_adjOpen) { drawAdjPanel(p); }            // 画面调节面板：只显示实时背景 + 三条横向滑块
        else {
            if (ev->region().intersects(vfRect())) {
                // r71：必须每次都 drawVf 打底——r58 曾跳过它只叠按钮层，半透明边/变焦滑条等在同一位置二次叠加 → 一按就全闪
                drawVf(p);
                drawOverlays(p);
            }
            if (m_barDirty) buildBar();
#ifdef PCAM_TARGET_N8
            if (!m_bar.isNull() && !g_n8BarAlphaBox.isEmpty()) p.drawImage(g_n8BarAlphaBox.translated(-m_ui.shift(48),0), m_bar, g_n8BarAlphaBox);
#else
            p.drawImage(0, 0, m_bar);
#endif
            if (m_railDirty) buildRail();
#ifdef PCAM_TARGET_N8
            if (!m_rail.isNull() && !g_n8RailAlphaBox.isEmpty()) p.drawImage(g_n8RailAlphaBox.translated(480, 0), m_rail, g_n8RailAlphaBox);
            if (!m_bar.isNull() && !m_rail.isNull()) {
                static bool s_n8LayerBoxLogged = false;
                if (!s_n8LayerBoxLogged && !g_n8BarAlphaBox.isEmpty() && !g_n8RailAlphaBox.isEmpty()) {
                    s_n8LayerBoxLogged = true;
                    GLOG(QString("N8 overlay bbox bar=%1,%2 %3x%4 rail=%5,%6 %7x%8")
                         .arg(g_n8BarAlphaBox.x()).arg(g_n8BarAlphaBox.y()).arg(g_n8BarAlphaBox.width()).arg(g_n8BarAlphaBox.height())
                         .arg(g_n8RailAlphaBox.x()).arg(g_n8RailAlphaBox.y()).arg(g_n8RailAlphaBox.width()).arg(g_n8RailAlphaBox.height()));
                }
            }
#else
            p.drawImage(480, 0, m_rail);
#endif
        }
    }
#ifdef Q_OS_SYMBIAN
    if (measure && m_galView<0) {
        ++m_gridDelivery.frames;
        m_gridDelivery.paintMax=qMax(m_gridDelivery.paintMax,int(gridDraw.elapsed()));
    }
#endif
    if (firstCancel) {
        if (ev->region()!=QRegion(rect())) { update(); return; }
        m_cancelSec=5;
        m_cancelT->start();
    }
    if (devEnter) {
        const qint64 done=QDateTime::currentMSecsSinceEpoch();
        if (firstCancel || done-g_rspT0>=120)
            GLOG(QString("DEV feedback modal=%1 first=%2 queue=%3 draw=%4 final=%5 panel=%6 cached=%7")
                 .arg(int(m_devCancel)).arg(int(firstCancel)).arg(devEnter-g_rspT0)
                 .arg(done-devEnter).arg(int(m_devFinalizing))
                 .arg(firstCancel && m_waitFrame.panelAt>0 ? done-m_waitFrame.panelAt : -1)
                 .arg(int(!m_waitFrame.image.isNull())));
    }
    if (m_slide.page>=0 && m_slide.frames==1) {
        m_slide.prep=int(m_slide.clock.elapsed());
        m_slide.clock.start();
    }
    if (!sliding && !portrait() && (m_surf == SSettings || m_surf == SOpt || (m_surf == SMain && m_adjOpen)))
        drawGalleryToast(p, m_msg);
    // A pending grid snapshot is not a safe tap target.
    if (!m_clickPageReady && m_fg && (m_surf != SGallery || (!m_galScanPending && !(sliding && m_slide.scan))) &&
        ev->region() == QRegion(rect())) m_clickPageReady = true;
    if (!m_firstPaintLogged && startClock) {
        m_firstPaintLogged = true;
        GLOG(QString("STARTUP first paint at %1 ms").arg(startClock->elapsed()));
    }
    if (g_rspT0) {   // r55：输入(按下/松手) → 这一帧画完 = 用户看到的响应延迟
        GLOG(QString("RSP paint %1ms after input (surf=%2)").arg(QDateTime::currentMSecsSinceEpoch() - g_rspT0).arg((int)m_surf));
        g_rspT0 = 0;
    }
#ifdef PCAM_TARGET_N8
    if (m_surf == SMain && !m_optTrans) {
        static int s_n8pN = 0; static qint64 s_n8pSum = 0, s_n8pMax = 0;
        const qint64 d = qMax<qint64>(0, QDateTime::currentMSecsSinceEpoch() - n8PaintT0);
        s_n8pN++; s_n8pSum += d; if (d > s_n8pMax) s_n8pMax = d;
        if (s_n8pN >= 120) { GLOG(QString("N8 PAINT main n=%1 avg=%2ms max=%3ms").arg(s_n8pN).arg(s_n8pSum / s_n8pN).arg(s_n8pMax)); s_n8pN = 0; s_n8pSum = 0; s_n8pMax = 0; }
    }
#endif
}

void PCamWindow::drawPortrait(QPainter &p)
{
    if (m_surf == SMain && !m_adjOpen) {
        drawVf(p);
        drawOverlays(p);
        if (m_barDirty) buildBar();
        if (m_railDirty) buildRail();
        p.save(); p.setWorldTransform(m_ui.transform(),true);
        const QRect bar(0,16,80,330);
        p.drawImage(bar.translated(-m_ui.shift(48),m_ui.barOffset()),m_bar,bar); p.restore();
        // The shutter, settings and gallery keep their original physical locations.
        const QRect rail(44,34,112,294);
        p.drawImage(rail.translated(480,0),m_rail,rail);
        return;
    }
    if (m_surf==SOpt) {
#ifdef PCAM_TARGET_N8
        p.fillRect(rect(),QColor(24,24,24));
#else
        ensureOptBgSnapshot();
        if (m_optBg.isNull()) { p.fillRect(rect(),QColor(24,24,24)); drawLiveFrame(p,false,true); }
        else p.drawImage(0,0,m_optBg);
#endif
    } else if (m_surf==SMain && m_adjOpen) drawAdjPanel(p);
    p.save(); p.setWorldTransform(m_ui.transform(),true);
    if (m_surf==SLut) drawLuts(p);
    else if (m_surf==SDev) drawDev(p);
    else if (m_surf==SGallery) drawGallery(p);
    else if (m_surf==SSettings) drawSettings(p);
    else if (m_surf==SOpt) {
        p.save(); p.translate(m_optKind==6 ? 16 : -140,140);
        p.translate(m_ui.shift(36),0); drawOpt(p); p.restore();
    }
    if (m_surf==SSettings || m_surf==SOpt || (m_surf==SMain && m_adjOpen)) {
        p.translate(-140,140); drawGalleryToast(p,m_msg);
    }
    p.restore();
}

void PCamWindow::drawVf(QPainter &p)
{
    if (m_surf==SMain && m_ui.travel && !m_slide.image.isNull()) {
        p.drawImage(0,0,m_slide.image); return;
    }
    const QRect vf = vfRect();
    // A cache hit during rotation is not a measurement of the cost of processing a new frame.
    const bool measure=!m_useShownPreview && !m_ui.travel && m_scaledFrame!=m_framesSnap;
    GosClock liveClock;
    if (measure) liveClock.start();
    const QRect t = drawLiveFrame(p);
    if (measure && !t.isNull()) m_slide.liveCost=int(liveClock.elapsed());

    if (!t.isNull() && t != vf) {
        // 2026-12-26 N8：图片覆盖区不再整屏 fillRect，只补未被取景图覆盖的黑边（16:9满屏时零填充）
        if (t.top() > vf.top()) p.fillRect(QRect(vf.left(), vf.top(), vf.width(), t.top() - vf.top()), kInk);
        if (t.bottom() < vf.bottom()) p.fillRect(QRect(vf.left(), t.bottom() + 1, vf.width(), vf.bottom() - t.bottom()), kInk);
        if (t.left() > vf.left()) p.fillRect(QRect(vf.left(), t.top(), t.left() - vf.left(), t.height()), kInk);
        if (t.right() < vf.right()) p.fillRect(QRect(t.right() + 1, t.top(), vf.right() - t.right(), t.height()), kInk);
    }
    if (t.isNull()) {
        p.fillRect(vf, kInk);
        // r118：用户给的 相机.svg 图标（已栅格化为 :/camera_state.png）+ 状态文字
        //       图标在文字上方隔 2 个字符；整组在界面内上下左右等边居中（四周环绕居中）
        static QImage camIc;
        if (camIc.isNull()) camIc = QImage(QString::fromLatin1(":/camera_state.png"));
        const QFontMetrics fm16(fnt(16, true));
        const int iw = 64, ihh = iw * 118 / 128, gap = fm16.height(), th = fm16.height();   // r119：图标与文字间距从 2 字高减为 1 字高
        const int top = (vf.height() - (ihh + gap + th)) / 2;
        if (!camIc.isNull()) {
            p.save();
            p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            p.drawImage(QRect(vf.left() + (vf.width() - iw) / 2, vf.top() + top, iw, ihh), camIc);
            p.restore();
        }
        QString s = m_camState == CamEngine::Failed ? m_lastErrorSnap : U("正在启动传感器…");
        txt(p, QRect(vf.left(), vf.top() + top + ihh + gap, vf.width(), th), Qt::AlignCenter, s, 16, true, kCream);
        return;
    }
    drawCompOverlay(p, t);
    if (m_vfHist.enabled) drawViewHistogram(p,false);
}

// 实时取景帧绘制链（取景/画面调节面板共用）：预缩放→EV/WB→ISO→画面调节→贴图；返回预览显示区（无帧返回空）
// 注意：取景画面不套 LUT（实时预览成本 8-11ms/帧会拖低帧率、损失操作体验——LUT 只在冲洗成片中生效）
// cover=true：铺满全屏（源帧中央裁出 16:9，如曝光补偿页背景）
// 2026-12-24：取景单遍处理链——把 EV/WB增益 + ISO 增益 + 对比度/亮度/饱和度 合并在一次逐像素循环，保持与原顺序/整数公式一致
static void applyPreviewGains(QImage &img, int ev, int wb, int g16)
{
    if (img.isNull()) return;
    const bool hasGain0 = (ev != 0 || wb != 0);
    const bool hasIso = (g16 != 65536);
    if (!hasGain0 && !hasIso) return;
    const QImage::Format f = img.format();
    if (f != QImage::Format_RGB32 && f != QImage::Format_ARGB32 && f != QImage::Format_ARGB32_Premultiplied)
        img = img.convertToFormat(QImage::Format_RGB32);
    img.detach();
    int gr = 65536, gg = 65536, gb = 65536;
    if (hasGain0) previewGainRGB(ev, wb, gr, gg, gb);
    const int gi = hasIso ? qMax(1024, g16) : 65536;
    for (int y = 0; y < img.height(); y++) {
        QRgb *ln = (QRgb *)img.scanLine(y);
        for (int x = 0; x < img.width(); x++) {
            const QRgb c = ln[x];
            int r = qRed(c), g = qGreen(c), b = qBlue(c);
            if (hasGain0) { r = qMin(255, (r * gr) >> 16); g = qMin(255, (g * gg) >> 16); b = qMin(255, (b * gb) >> 16); }
            if (hasIso) { r = qMin(255, (r * gi) >> 16); g = qMin(255, (g * gi) >> 16); b = qMin(255, (b * gi) >> 16); }
            ln[x] = qRgb(r, g, b);
        }
    }
}

// 2026-12-25：同帧（含同一帧上的对焦框/缩放条等UI重绘）直接复用上次实时LUT结果，避免重复套色；
// 新帧/增益/调节/LUT改变/目标尺寸改变都会换键重算。m_lutLiveKey 在相机重启清帧时一并清空。
QString PCamWindow::lutLiveKeyFor(bool cover, const QSize &target, int g16) const
{
    // contain 以实际参与运算的缩放图为键。转场快照不能借用下一帧的编号污染实时 LUT。
    const bool scaled = !cover && m_scaledFrame >= 0 && m_vfDisp.size() == target && !m_vfDisp.isNull();
    return QString("L%1|%2|%3|%4|%5|%6|%7|%8|%9|%10|%11|%12|%13")
        .arg(cover ? 1 : 0).arg(scaled ? m_scaledFrame : m_framesSnap)
        .arg(scaled ? m_vfDisp.cacheKey() : m_frameSnap.cacheKey())
        .arg(m_ev).arg(m_wb).arg(g16)
        .arg(m_sat).arg(m_contrast).arg(m_bright)
        .arg(m_lutPath).arg(QString::number((qulonglong)(quintptr)m_lut.dataKey()))
        .arg(target.width()).arg(target.height());
}

#ifdef PCAM_TARGET_N8
static QByteArray histBinsFromPreviewFrame(const QImage &frame, int ev, int wb)
{
    if (frame.isNull()) return QByteArray();
    QImage img = frame;
    applyPreviewGains(img, ev, wb, 65536);
    return lumHistogram128(img, img.rect());
}
#endif

QRect PCamWindow::drawLiveFrame(QPainter &p, bool cover, bool skipLut, bool forceLut)
{
    const QRect vf = vfRect();
    const QImage &img = m_frameSnap;
    if (!camLive() || img.isNull()) return QRect();   // r114：撤回 r112 的“Opening 定格上一帧”（用户要原来的显示方式）
    // ISO 模拟增益：选择后 2.5 秒内淡出（硬件取景器重启后接管）；已移除拖影帧平均（移动时产生"拖影感"）
    const int isoEl = m_isoSimActive ? (int)m_isoClock.elapsed() : 999999;
    const int fade = qBound(0, 1000 - isoEl * 2 / 5, 1000);       // 2500ms 内 1000→0
    const int g16 = (m_isoSimActive && m_iso > 0 && isoEl < 2500)
                    ? 65536 + (isoGain16(m_iso) - 65536) * fade / 1000 : 65536;
    const bool adjOn = (m_sat != 0 || m_contrast != 0 || m_bright != 0);   // 画面调节（档位 −50..+50）
    const bool swAdjOn = lutSoftwareAdjust();   // LUT开：画面调节在LUT后软件应用；LUT关：由硬件调节，预览不再二次软件叠加
    if (cover) {
        // 铺满：源帧中央裁出 16:9 后处理（增益/调节链）
        const int ch = qMin(img.height(), img.width() * vf.height() / vf.width());
        const int cy = (img.height() - ch) / 2;
        QString lk;
        const bool useLut = !skipLut && (m_lutPreview || forceLut) && m_lutOn && m_lut.isValid();
        if (useLut) {
            // r125-n8：实时 LUT 预览降到 1/2 分辨率（像素量 1/4）做 LUT，再平滑放大贴回
            const QSize lkTarget(img.width(), ch);
            const QSize lkBuf(qMax(1, lkTarget.width() / 2), qMax(1, lkTarget.height() / 2));
            lk = lutLiveKeyFor(true, lkTarget, g16);
            if (m_lutLiveKey == lk && m_lutPrevBuf.size() == lkBuf) {
                if (m_vfHist.enabled && !skipLut) sampleViewHistogram(m_lutPrevBuf,cover);
                p.save(); p.setRenderHint(QPainter::SmoothPixmapTransform, true); p.drawImage(vf, m_lutPrevBuf); p.restore();
                return vf;
            }
        }
        // 只借用无需裁剪和增益的整幅 RGB32。软件调整必须写到独立的结果图。
        const bool directFrame = ch == img.height() && img.format() == QImage::Format_RGB32
            && !m_ev && !m_wb && g16 == 65536 && (useLut || !swAdjOn || !adjOn);
        QImage disp = directFrame ? img : img.copy(QRect(0, cy, img.width(), ch)).convertToFormat(QImage::Format_RGB32);   // RGB16 帧统一转 RGB32：防 LUT 预览花屏
        // 成片顺序：EV/WB/ISO/画面调节由 ISP 先烘焙进原片 → 再套 LUT。实时预览也必须同序，否则非线性运算不交换，预览≠成片。
        applyPreviewGains(disp, m_ev, m_wb, g16);
        if (useLut) {
            m_lutPrevBuf = disp.scaled(qMax(1, disp.width() / 2), qMax(1, disp.height() / 2), Qt::IgnoreAspectRatio, Qt::FastTransformation);
            if (m_lutPrevBuf.format() != QImage::Format_RGB32 && m_lutPrevBuf.format() != QImage::Format_ARGB32)
                m_lutPrevBuf = m_lutPrevBuf.convertToFormat(QImage::Format_RGB32);
            m_lut.applyInto(m_lutPrevBuf, m_lutPrevBuf);
            m_lutLiveKey = lk;
            if (swAdjOn) applyImageAdjustOnly(m_lutPrevBuf, m_sat, m_contrast, m_bright);
            if (m_vfHist.enabled && !skipLut) sampleViewHistogram(m_lutPrevBuf,cover);
            p.save(); p.setRenderHint(QPainter::SmoothPixmapTransform, true); p.drawImage(vf, m_lutPrevBuf); p.restore();
            return vf;
        }
        if (swAdjOn) applyImageAdjustOnly(disp, m_sat, m_contrast, m_bright);
        if (m_vfHist.enabled && !skipLut) sampleViewHistogram(disp,cover);
        p.drawImage(vf, disp);
        return vf;
    }
    // contain：4:3 上下顶满、左右居中留黑边；16:9 满屏。源帧 640×480 超采样，无马赛克
    const QImage &src0 = img;
    int w = vf.width(), h = w * src0.height() / qMax(1, src0.width());
    if (h > vf.height()) { h = vf.height(); w = h * src0.width() / qMax(1, src0.height()); }
    QRect t(vf.left() + (vf.width() - w) / 2, vf.top() + (vf.height() - h) / 2, w, h);
    // 绘制时用最新帧预缩放（低延迟 + 未绘制帧不浪费 CPU）
    if (!m_useShownPreview || m_scaledFrame < 0 || m_vfDisp.isNull() || m_vfDisp.size() != t.size())
        prescaleVf();
    const QImage &src = (!m_vfDisp.isNull() && m_vfDisp.size() == t.size()) ? m_vfDisp : src0;
    const bool anyAdj = (m_ev != 0 || m_wb != 0 || g16 != 65536 || (swAdjOn && adjOn));
    if (anyAdj) {
        QString lk;
        const bool useLut = !skipLut && (m_lutPreview || forceLut) && m_lutOn && m_lut.isValid();
        if (useLut) {
            const QSize lkBuf(qMax(1, t.width() / 2), qMax(1, t.height() / 2));
            lk = lutLiveKeyFor(false, t.size(), g16);
            if (m_lutLiveKey == lk && m_lutPrevBuf.size() == lkBuf) {
                if (m_vfHist.enabled && !skipLut) sampleViewHistogram(m_lutPrevBuf,cover);
                p.save(); p.setRenderHint(QPainter::SmoothPixmapTransform, true); p.drawImage(t, m_lutPrevBuf); p.restore();
                return t;
            }
        }
        QImage disp = src;   // 增益或软件调节实际改像素时才分离。
        applyPreviewGains(disp, m_ev, m_wb, g16);
        if (useLut) {
            m_lutPrevBuf = disp.scaled(qMax(1, t.width() / 2), qMax(1, t.height() / 2), Qt::IgnoreAspectRatio, Qt::FastTransformation);
            if (m_lutPrevBuf.format() != QImage::Format_RGB32 && m_lutPrevBuf.format() != QImage::Format_ARGB32)
                m_lutPrevBuf = m_lutPrevBuf.convertToFormat(QImage::Format_RGB32);
            m_lut.applyInto(m_lutPrevBuf, m_lutPrevBuf);
            m_lutLiveKey = lk;
            if (swAdjOn) applyImageAdjustOnly(m_lutPrevBuf, m_sat, m_contrast, m_bright);
            if (m_vfHist.enabled && !skipLut) sampleViewHistogram(m_lutPrevBuf,cover);
            p.save(); p.setRenderHint(QPainter::SmoothPixmapTransform, true); p.drawImage(t, m_lutPrevBuf); p.restore();
        } else {
            if (swAdjOn) applyImageAdjustOnly(disp, m_sat, m_contrast, m_bright);
            if (m_vfHist.enabled && !skipLut) sampleViewHistogram(disp,cover);
            if (disp.size() == t.size()) p.drawImage(t.topLeft(), disp); else p.drawImage(t, disp);
        }
    } else if (!skipLut && (m_lutPreview || forceLut) && m_lutOn && m_lut.isValid()) {
        const QSize lkBuf(qMax(1, t.width() / 2), qMax(1, t.height() / 2));
        const QString lk = lutLiveKeyFor(false, t.size(), g16);
        if (m_lutLiveKey == lk && m_lutPrevBuf.size() == lkBuf) {
            if (m_vfHist.enabled && !skipLut) sampleViewHistogram(m_lutPrevBuf,cover);
            p.save(); p.setRenderHint(QPainter::SmoothPixmapTransform, true); p.drawImage(t, m_lutPrevBuf); p.restore();
            return t;
        }
        m_lutPrevBuf = src.scaled(qMax(1, t.width() / 2), qMax(1, t.height() / 2), Qt::IgnoreAspectRatio, Qt::FastTransformation);
        if (m_lutPrevBuf.format() != QImage::Format_RGB32 && m_lutPrevBuf.format() != QImage::Format_ARGB32)
            m_lutPrevBuf = m_lutPrevBuf.convertToFormat(QImage::Format_RGB32);
        m_lut.applyInto(m_lutPrevBuf, m_lutPrevBuf);
        m_lutLiveKey = lk;
        if (swAdjOn) applyImageAdjustOnly(m_lutPrevBuf, m_sat, m_contrast, m_bright);
        if (m_vfHist.enabled && !skipLut) sampleViewHistogram(m_lutPrevBuf,cover);
        p.save(); p.setRenderHint(QPainter::SmoothPixmapTransform, true); p.drawImage(t, m_lutPrevBuf); p.restore();
    } else {
        if (m_vfHist.enabled && !skipLut) sampleViewHistogram(src,cover);
        if (src.size() == t.size()) p.drawImage(t.topLeft(), src); else p.drawImage(t, src);
    }
    return t;
}

// 画面调节面板：全屏只显示实时预览背景（铺满）+ 三条横向滑块（名称在滑块右上角，金色加粗）
void PCamWindow::drawAdjBackdrop(QPainter &p)
{
    p.fillRect(rect(), QColor(0x18, 0x18, 0x18));
    // 用户确认：调整面板必须跟随“取景预览”开关——开=带LUT（与真实成片同序/同效果）；关=不套LUT（最低饱和度预览按软件饱和度为黑白）。
    if (!drawLiveFrame(p, true).isNull() && m_vfHist.enabled) drawViewHistogram(p,true); // 铺满画面；是否套LUT严格遵循 m_lutPreview 开关
}

void PCamWindow::drawAdjPanel(QPainter &p)
{
    if (m_ui.travel && !m_slide.image.isNull()) p.drawImage(0,0,m_slide.image);
    else drawAdjBackdrop(p);
    static const char *nm[3] = { "饱和度", "对比度", "亮度" };
    const int vals[3] = { m_sat, m_contrast, m_bright };
    const bool pulse = (m_adjTick.isValid() && m_adjTick.elapsed() < 120);   // 换档反馈：旋钮短暂增亮
    if (portrait()) {
        p.save(); p.setWorldTransform(m_ui.transform(),true);
        p.translate(m_ui.shift(32),0);
        for (int k=0;k<3;++k) {
            const int y=207+k*122, x=20+(vals[k]+50)*320/100;
            txtInkCentered(p,QRect(20,y-67,320,38),U(nm[k]),18,true,kYellow);
            p.save(); p.setRenderHint(QPainter::Antialiasing,true); p.setPen(Qt::NoPen);
            p.setBrush(QColor(255,255,255,170)); p.drawRoundedRect(QRect(20,y-7,320,14),7,7);
            p.setPen(QPen(QColor(138,109,31),2)); p.setBrush(pulse?QColor(255,232,138):kYellow);
            p.drawEllipse(QPoint(x,y),16,16); p.restore();
            txtInkCentered(p,QRect(x-18,y-18,36,36),(vals[k]>0?QString("+"):QString())+QString::number(vals[k]),16,true,kInk);
        }
        p.restore(); return;
    }
    p.translate(m_ui.shift(32),0);
    for (int k = 0; k < 3; k++) {
        const int y = 118 + k * 82;
        // 名称：滑块左侧，间距约两字符，金色加粗
        txt(p, QRect(10, y - 18, 112, 36), Qt::AlignRight | Qt::AlignVCenter, U(nm[k]), 18, false, kYellow);   // 2026-12-23：滑块左侧字加大不加粗
        // 滑条：不变（14px 高；不透明度提高更清晰）
        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 170));
        p.drawRoundedRect(QRectF(150, y - 7, 340, 14), 7, 7);
        p.restore();
        const int kx = 150 + (vals[k] + 50) * 340 / 100;
        // 圆点：全金色填充（32px）
        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(QColor(0x8A, 0x6D, 0x1F), 2.0));
        p.setBrush(pulse ? QColor(0xFF, 0xE8, 0x8A) : QColor(0xD4, 0xAF, 0x37));
        p.drawEllipse(QRectF(kx - 16, y - 16, 32, 32));
        p.restore();
        // 档位数值：圆点内部，大号加粗深色（16px 粗体）；2026-12-23：按实际字形墨迹包围盒居中（不是行框 AlignCenter），四个滑块统一
        const QString vs = vals[k] == 0 ? U("0") : QString(U("%1%2")).arg(vals[k] > 0 ? "+" : "").arg(vals[k]);
        txtInkCentered(p, QRect(kx - 18, y - 18, 36, 36), vs, 16, true, kInk);
    }
    p.translate(-m_ui.shift(32),0);
}

// 构图辅助线（0 无 / 1 井字 / 2 螺旋 / 3 黄金 / 4 十字）：只在预览画面区内绘制（位图/直通两种取景器共用）
void PCamWindow::drawCompOverlay(QPainter &p, const QRect &t)
{
    const QColor gc(243, 233, 210, 150);
    p.save();
    p.setClipRect(t);
    if (m_comp == 1) {                                          // 井字：预览区三等分
        p.fillRect(QRect(t.left() + t.width() / 3, t.top(), 1, t.height()), gc);
        p.fillRect(QRect(t.left() + t.width() * 2 / 3, t.top(), 1, t.height()), gc);
        p.fillRect(QRect(t.left(), t.top() + t.height() / 3, t.width(), 1), gc);
        p.fillRect(QRect(t.left(), t.top() + t.height() * 2 / 3, t.width(), 1), gc);
    } else if (m_comp == 2) {                                   // 黄金螺旋：大尺寸铺满画面
        if (m_spiral.isEmpty()) {
            const double phi = 1.6180339887, a = 12.0;
            for (int k = 0; k <= 140; k++) {
                const double th = k * 3.4 * 3.14159265358979 / 140.0;
                const double r = a * pow(phi, th * 2.0 / 3.14159265358979);
                if (r > 310.0) break;
                m_spiral << QPoint((int)(t.center().x() + r * cos(th)), (int)(t.center().y() - r * sin(th)));
            }
        }
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(gc, 2, Qt::SolidLine, Qt::RoundCap));
        p.drawPolyline(m_spiral.constData(), m_spiral.size());
    } else if (m_comp == 3) {                                   // 黄金分割：预览区 0.382/0.618
        p.fillRect(QRect(t.left() + t.width() * 382 / 1000, t.top(), 1, t.height()), gc);
        p.fillRect(QRect(t.left() + t.width() * 618 / 1000, t.top(), 1, t.height()), gc);
        p.fillRect(QRect(t.left(), t.top() + t.height() * 382 / 1000, t.width(), 1), gc);
        p.fillRect(QRect(t.left(), t.top() + t.height() * 618 / 1000, t.width(), 1), gc);
    } else if (m_comp == 4) {                                   // 十字：预览区中心横竖全线（贯穿整个画面）
        p.fillRect(QRect(t.center().x(), t.top(), 1, t.height()), gc);
        p.fillRect(QRect(t.left(), t.center().y(), t.width(), 1), gc);
    }
    p.restore();
}

void PCamWindow::drawOverlays(QPainter &p)
{
    const QRect vf = vfRect();
    const bool live = camLive();
    // 顶部中央：LUT 圆角条 + 尺寸/画质条——预渲染缓存（每帧只 blit，不重复 AA+文字，帧率更稳）
    {
        const QString s1 = QString(U("LUT · %1")).arg(m_lutOn ? m_lut.name() : U("关"));
        static const char *qn[3] = { "标准", "高等", "超精细" };
        const bool prepared = live && !m_openPending && m_capSizeSnap.isValid();
        const QSize cs = prepared ? m_capSizeSnap : (m_resChoice.isValid() ? m_resChoice : m_capSizeSnap);
        const bool wide = prepared ? cs.width() > cs.height() * 1.6 : m_aspect == 1;
        const QString aspect = (prepared || m_resChoice.isValid()) ? (wide ? U("16:9") : U("4:3")) : U("自动");
        QString mp = U("--");
        if (cs.isValid()) mp = QString(U("%1MP")).arg((cs.width() * (qint64)cs.height() + 500000) / 1000000);
        const QString s2 = portrait()
            ? QString::fromLatin1("%1  %2  %3").arg(aspect).arg(mp).arg(U(qn[m_jpegQ == 80 ? 0 : (m_jpegQ == 90 ? 1 : 2)]))
            : QString(U("尺寸画质:%1 %2 %3")).arg(aspect).arg(mp).arg(U(qn[m_jpegQ == 80 ? 0 : (m_jpegQ == 90 ? 1 : 2)]));
        const QString sig = s1 + "|" + s2 + "|" + (m_lutOn ? "1" : "0") + (portrait() ? "|P" : "|L") + (g_uiEn ? "|E" : "|Z");
        if (m_topSig != sig || m_topPills.isNull()) {
            m_topSig = sig;
            m_topPills = QImage(412, 34, QImage::Format_ARGB32_Premultiplied);
            m_topPills.fill(0);
            QPainter tp(&m_topPills);
            const int pillWidth=portrait()?166:200;
            QRect r(0, 1, pillWidth, 26);
            tp.save();
            tp.setRenderHint(QPainter::Antialiasing, true);
            tp.setPen(QPen(QColor(212, 175, 55, 120), 1.2));
            tp.setBrush(QColor(0x2A, 0x2A, 0x2A));
            tp.drawRoundedRect(r, 13, 13);
            tp.restore();
            const QFont topFont = fnt(13, true);   // 2026-12-23：LUT按钮与尺寸画质按钮同一字体/字号（13px粗体，不再按拉丁/中文选不同字体）
            txtInkLeftVCenteredFont(tp, r.adjusted(14, 0, -20, 0), QFontMetrics(topFont).elidedText(s1, Qt::ElideRight, pillWidth - 34), topFont, m_lutOn ? kYellow : kCream);
            mark(tp, r.right() - 14, r.top() + r.height() / 2, MkArrow, m_lutOn ? kYellow : kCream);
            QRect r2(212, 1, pillWidth, 26);                 // 200宽 + 12间格（2026-12-23：两顶部按钮同字号13并加宽）
            tp.save();
            tp.setRenderHint(QPainter::Antialiasing, true);
            tp.setPen(QPen(QColor(212, 175, 55, 120), 1.2));
            tp.setBrush(QColor(0x2A, 0x2A, 0x2A));
            tp.drawRoundedRect(r2, 13, 13);
            tp.restore();
            txtInkLeftVCenteredFont(tp, r2.translated(0, -1).adjusted(10, 0, -18, 0), QFontMetrics(topFont).elidedText(s2, Qt::ElideRight, pillWidth - 28), topFont, kYellow);   // 2026-12-25：保持左对齐；真机反馈纵向偏低，文字墨迹上移1px对准按钮横中线
            mark(tp, r2.right() - 14, r2.top() + r2.height() / 2, MkArrow, kYellow);
        }
        if (portrait()) {
            p.save(); p.setWorldTransform(m_ui.transform(),true);
            for (int i=0; i<2; ++i) {
                const QRect to=m_ui.pill(i).translated(0,m_ui.shift(28)*(m_ui.pose==8?1:-1));
                p.drawImage(to,m_topPills,QRect(i*212,1,to.width(),26));
                if (m_pressId==41+i) {
                    p.setRenderHint(QPainter::Antialiasing,true);
                    p.setPen(Qt::NoPen); p.setBrush(QColor(255,255,255,26));
                    p.drawRoundedRect(to,13,13);
                }
            }
            p.restore();
        } else p.drawImage(114, -m_ui.shift(26), m_topPills);
        if (!portrait() && (m_pressId == 41 || m_pressId == 42)) {   // r55：按下反馈（圆角白 26）
            p.save(); p.setRenderHint(QPainter::Antialiasing, true); p.setPen(Qt::NoPen); p.setBrush(QColor(255, 255, 255, 26));
            p.drawRoundedRect(m_pressId == 41 ? QRectF(114, 1, 200, 26) : QRectF(326, 1, 200, 26), 15, 15);
            p.restore();
        }
    }
    if (live && m_shutFrame == 0) {
        // focus bracket: 官方 QML 是两套：640宽取景(width640)=103×59；480宽取景(4:3)=81×59，都高59。
        const QColor c = (m_af == 2) ? (m_afFallbackOk ? kYellow : kLime) : (m_af == 3 ? kRed : kCream);   // 2026-12-19：N8 兜底成功=琥珀（不是点对焦）；普通成功绿，失败红
        const bool hasPoint = m_afHasPoint;
        const QPoint c0 = hasPoint ? m_afPt : vf.center();
        const QRect fv = focusViewRect();
        const int boxW = (fv.width() >= 640) ? 103 : 81;   // 16:9:103×59 / 4:3:81×59（官方 focusBracket）
        const int boxH = 59, k = 12, t = (m_af == 2 || m_af == 3) ? 3 : 2;
        if (m_af != 0 || hasPoint) {
            const int x0 = qBound(fv.x(), c0.x() - boxW / 2, fv.x() + fv.width() - boxW);
            const int y0 = qBound(fv.y(), c0.y() - boxH / 2, fv.y() + fv.height() - boxH);
            int xs[2] = { x0, x0 + boxW - k }, ys[2] = { y0, y0 + boxH - t };
            for (int i = 0; i < 2; i++) for (int j = 0; j < 2; j++) {
                p.fillRect(xs[i], ys[j], k, t, c);
                p.fillRect(i ? x0 + boxW - t : x0, j ? y0 + boxH - k : y0, t, k, c);
            }
        }
    }

    // Δ 快门动画已移除（老机型性能优化）
    if (portrait()) {
        p.save(); p.setWorldTransform(m_ui.transform(),true);
        if (m_count>0) {
            const QRect r(130,270,100,100); plate(p,r,false,20);
            txt(p,r,Qt::AlignCenter,QString::number(m_count),64,true,kYellow);
        }
        if (m_zoomUi) {
            // Mirror precisely the same physical track (x=94, y=321..39). Keep digits upright.
            const int ky=321-282*m_zoomStep/100;
            const QPoint knob=m_ui.display(QPoint(94,ky)).toPoint();
            const int y=knob.y();
            p.save(); p.setRenderHint(QPainter::Antialiasing,true); p.setPen(Qt::NoPen);
            p.setBrush(QColor(255,255,255,170)); p.drawRoundedRect(QRectF(m_ui.pose==6?38:39,y-4,282,8),4,4);
            p.setBrush(QColor(0xD4,0xAF,0x37)); p.drawEllipse(knob,12,12); p.restore();
            const int labelY=y+14;
            txt(p,QRect(knob.x()-25,labelY,50,26),Qt::AlignCenter,QString::number(m_zoomStep)+"%",16,true,kYellow);
        }
#ifdef PCAM_TARGET_N8
        if (adjAvailable())
#endif
        {
            const bool on=m_sat || m_contrast || m_bright;
            const QRect box=m_ui.adj().translated(m_ui.shift(32)+(m_pressId==43?-2:0),0);
            drawAdjustStamp(p,box.topLeft(),on,true);
        }
        p.translate(-140,140); drawGalleryToast(p,m_msg); p.restore();
        return;
    }
    if (m_count > 0) {                      // self-timer: big pixel number
        QRect r(270, 130, 100, 100);
        plate(p, r, false, 20);
        txt(p, r, Qt::AlignCenter, QString::number(m_count), 64, true, kYellow);
    }
    // r72：变焦模块（滑条+滑块+百分比）默认隐藏 → 只在滑动变焦时显示（m_zoomUi）；停止滑动立刻隐藏
    if (m_zoomUi) { const int y0 = 39, y1 = 321;                    // 282 高，上下各留 39，垂直居中
      p.save();
      p.setRenderHint(QPainter::Antialiasing, true);
      p.setPen(Qt::NoPen);
      p.setBrush(QColor(255, 255, 255, 170));
      p.drawRoundedRect(QRectF(90, y0, 8, y1 - y0), 4, 4);   // r59：整体左移 10px
      const int ky = y1 - (y1 - y0) * m_zoomStep / 100;
      p.setBrush(QColor(0xD4, 0xAF, 0x37));
      p.drawRoundedRect(QRectF(82, ky - 12, 24, 24), 12, 12);
      p.restore();
      txt(p, QRect(110, ky - 13, 44, 26), Qt::AlignLeft | Qt::AlignVCenter, QString(U("%1%")).arg(m_zoomStep), 16, true, kYellow);
    }
    if (!m_msg.isEmpty() && m_surf != SLut) drawGalleryToast(p, m_msg);   // 删除/保存/错误提示统一屏幕正中央金色toast（与素材库/冲图一致）
    // v1.22 r120（同版修订）：下方「调整」按钮改成与左侧六按钮同款——圆角矩形2 位图（btn6_off / btn6_on）
    //       宽 56、按原比例 1693:1024 → 高 33.87；中心不变 (320,339)；按下仍下沉 2px；文字 14px 粗体（墨迹包围盒居中）。
    if (adjAvailable()) {   // r122-N8：不支持调整的设备不显示「调整」按钮
      const bool adjOn = (m_sat != 0 || m_contrast != 0 || m_bright != 0);
      drawAdjustStamp(p,QPoint(292,322+m_ui.shift(32)+(m_pressId==43?2:0)),adjOn,false);
    }
}

void PCamWindow::buildBar()
{
    const bool known = m_capsKnownSnap != 0;
    const bool ndOk = m_ndAvailSnap != 0, afOk = !known || m_hasAfSnap != 0;
    const QString key=QString("%1|%2|%3|%4|%5|%6|%7|%8|%9")
        .arg(int(g_uiEn)).arg(m_flash).arg(m_ev).arg(m_wb).arg(m_iso).arg(m_nd).arg(m_focus).arg(int(ndOk)).arg(int(afOk));
    const bool idle=m_pressId<10 || m_pressId>15;
    m_barDirty=false;
    if (idle && !m_barIdle.isNull() && m_barIdleKey==key) {
        m_bar=m_barIdle; g_n8BarAlphaBox=m_idleBarBox; return;
    }
    QImage next(150,360,QImage::Format_ARGB32_Premultiplied);
    if (next.isNull()) { m_barDirty=true; return; }
    next.fill(0);
    QPainter p(&next);
    if (!p.isActive()) { m_barDirty=true; return; }
    const int nbtn = leftRowCount(ndOk, afOk);
    const int h = 40, gap = 14, total = nbtn * h + (nbtn - 1) * gap;
    const int y0 = (360 - total) / 2;
    for (int i = 0; i < nbtn; i++) {
        const int y = y0 + i * (h + gap);
        QRect r(6, y, 56, h);                                       // 宽 56：84 缩短三分之一，左缘 6 不变
        const bool pressed = (m_pressId == 10 + i);
        QString label; QString val; bool on = false;
        switch (leftKindAt(i, ndOk, afOk)) {
        case 0: {
            static const char *fn[4] = { "关", "自动", "开", "去红眼" };
            int fi = m_flash == 1 ? 1 : (m_flash == 2 ? 2 : (m_flash == 8 ? 3 : 0));
            label = U("闪光灯"); val = U(fn[fi]); on = m_flash != 0;
            break;
        }
        case 1: {
            label = U("曝光");
            val = m_ev == 0 ? U("0") : QString(U("%1%2")).arg(m_ev > 0 ? "+" : "").arg(m_ev / 100.0, 0, 'f', 1);
            on = m_ev != 0;
            break;
        }
        case 2: {
            static const char *wn[5] = { "自动", "日光", "阴天", "白炽灯", "荧光灯" };
            static const int wv[5] = { 0, 1, 2, 4, 8 };
            int wi = 0;
            for (int k = 0; k < 5; k++) if (wv[k] == m_wb) { wi = k; break; }
            label = U("白平衡"); val = U(wn[wi]); on = m_wb != 0;
            break;
        }
        case 3: { label = U("ISO"); val = m_iso ? QString::number(m_iso) : U("自动"); on = m_iso != 0; break; }
        case 4: { static const char *nn[3] = { "自动", "关闭", "打开" }; label = U("ND"); val = U(nn[m_nd]); on = m_nd != 0; break; }
        case 5: { static const char *fn[4] = { "自动", "特写", "超焦", "无穷远" };
                  static const int fv[4] = { 0x00, 0x01, 0x20, 0x40 };
                  int fi = 0;
                  for (int k = 0; k < 4; k++) if (fv[k] == m_focus) { fi = k; break; }
                  label = U("对焦"); val = U(fn[fi]); on = m_focus != 0; break; }
        }
        // r50：六按钮换成 按钮.svg 形状（2:1 胶囊 + 右侧圆孔位图）——原槽位居中；默认灰 / 已更改金（配色不变）
        {
            static const QImage biOff(QString::fromLatin1(":/btn6_off.png"));
            static const QImage biOn(QString::fromLatin1(":/btn6_on.png"));
            const QImage &bi = on ? biOn : biOff;
            // r120：六按钮形状换 圆角矩形2.svg（1693:1024）——原位原大小：宽仍 56、中心 y+20 不变，按原比例高 33.87
            const qreal bh = 56.0 * 1024.0 / 1693.0;
            QRectF br(6, y + 20 - bh / 2.0, 56, bh);
            if (pressed) br.translate(0, 2);
            if (!bi.isNull()) { p.save(); p.setRenderHint(QPainter::SmoothPixmapTransform, true); p.drawImage(br, bi); p.restore(); }
        }
        const int textY=y+(pressed?2:0);  // Keep label and value attached to the button during press.
        // r56：再下移 1px（用户目视下方留白仍比上方多）→ 整块文字视觉居中于 56×36 按钮
        const int labelPx = (i == 3 || i == 4) ? 14 : 12;   // ISO / ND 两个英文标签再大2px；使用 Vision
        txtInkCentered(p, QRect(6, textY + 5, 56, 20),
            QFontMetrics(fntForText(labelPx, true, label)).elidedText(label, Qt::ElideRight, 50), labelPx, true, on ? kInk : kCream);
        const bool valBold = false;
        txtInkCentered(p, QRect(6, textY + 21, 56, 15),      // r50 间距 −4px 保留（两行中心差 13.5px）
            QFontMetrics(fntForText(10, valBold, val)).elidedText(val, Qt::ElideRight, 50), 10, valBold, on ? QColor(0x48, 0x36, 0x0D) : kLav);
    }
    p.end();
#ifdef PCAM_TARGET_N8
    m_bar=next;
    g_n8BarAlphaBox = n8AlphaBoundingBox(m_bar);
    if (idle) { m_barIdle=m_bar; m_barIdleKey=key; m_idleBarBox=g_n8BarAlphaBox; }
#endif
}

static QImage railLatestSquareThumb(const QString &path, int size)
{
    QImageReader rd(path);
    if (!rd.canRead()) return QImage();
    const QSize full = rd.size();
    if (full.isValid()) {
        QSize t = full; t.scale(QSize(size * 2, size * 2), Qt::KeepAspectRatio);   // 小解码：先按128框缩放
        if (t.isValid()) rd.setScaledSize(t);
    }
    QImage im = rd.read();
    if (im.isNull()) return QImage();
    const int eo = jpegExifOrientationFile(path);
    if (eo != 1) im = jpegOrientImage(im, eo);
    QImage sq = im.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);   // 1:1居中裁切
    if (sq.width() < size || sq.height() < size) return QImage();
    return sq.copy((sq.width() - size) / 2, (sq.height() - size) / 2, size, size);
}

void PCamWindow::buildRail()
{
    m_railDirty = false;
    // 即使图层命中，也必须先安排新照片刷新。回调替换缩略图后 cacheKey 随之改变。
    if (m_railLatestNeedScan && !m_railLatestRefreshPending) {
        m_railLatestRefreshPending = true;
        QTimer::singleShot(0, this, SLOT(refreshRailLatest()));
    }
    if (m_railLatestPath.isEmpty()) m_railLatestThumb = QImage();
    const qint64 thumb = m_railLatestThumb.cacheKey();
    const int press = (m_pressId >= 1 && m_pressId <= 3) ? m_pressId : 0;
    const int old = m_railPaintedPress;
    const bool all = m_rail.isNull() || old < 0;
    const bool gallery = all || m_railPaintedThumb != thumb || ((press == 1) != (old == 1));
    const bool shutter = all || ((press == 2) != (old == 2));
    const bool settings = all || ((press == 3) != (old == 3));
    if (!gallery && !shutter && !settings) return;
    if (m_rail.isNull()) m_rail = QImage(160, 360, QImage::Format_ARGB32_Premultiplied);
    if (m_rail.isNull()) { m_railDirty = true; return; }
    if (all) m_rail.fill(0);
    QPainter p(&m_rail);
    if (!p.isActive()) { m_railDirty = true; m_railPaintedPress = -1; return; }
    // 仅清除变化按钮的旧像素，避免重复混合半透明边缘。三处互不相交。
    if (!all) {
        p.setCompositionMode(QPainter::CompositionMode_Source);
        if (gallery) p.fillRect(railButtonRect(1).translated(-kRailX, 0), Qt::transparent);
        if (shutter) p.fillRect(railButtonRect(2).translated(-kRailX, 0), Qt::transparent);
        if (settings) p.fillRect(railButtonRect(3).translated(-kRailX, 0), Qt::transparent);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    }
    // 三个正圆按钮：一大两小，整体垂直居中，快门右缘距边框 6px，两个小按钮与快门水平中心对齐
    const int DBig = 108, DSmall = 64;
    const int xBig = 160 - 6 - DBig, xSmall = xBig + (DBig - DSmall) / 2;
    // 右栏两个小按钮：用户提供的 SVG 图标（离线栅格化为金色 PNG）。灰底圆角方块承载（镂空处透出灰底），
    // 不再使用旧的正圆按钮/圆块。
    // 素材库（下，与设置原位置对调 → y=259）；入口始终显示最新一张照片的缩略图（不再用旧gallery_icon）
    if (gallery) {
      const QRectF r(xSmall, 259, DSmall, DSmall);
      static const QImage frameRing(QString::fromLatin1(":/gallery_latest_frame.png"));   // 预生成：SVG形状3px金环 64×64 PNG
      static const QImage frameMask(QString::fromLatin1(":/gallery_latest_mask.png"));   // 预生成：SVG形状白alpha蒙版 64×64 PNG
      bool drew = false;
      const QRectF rr = (m_pressId == 1) ? r.translated(0, 2) : r;
      if (!m_railLatestThumb.isNull()) {
              p.save(); p.setRenderHint(QPainter::SmoothPixmapTransform, true);
              if (portrait()) {
                  p.translate(rr.center()); p.rotate(m_ui.pose==6 ? -90 : 90); p.translate(-rr.center());
              }
              if (!frameMask.isNull()) {
                  // 不解析SVG、不临时生成金环：直接用预烘的64×64位图，仅对新缩略图做一次alpha裁切
                  QImage masked(m_railLatestThumb.size(), QImage::Format_ARGB32_Premultiplied);
                  if (masked.isNull()) { m_railDirty = true; m_railPaintedPress = -1; p.restore(); return; }
                  masked.fill(QRgb(0));
                  QPainter mp(&masked);
                  mp.drawImage(0, 0, m_railLatestThumb);
                  mp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
                  mp.drawImage(0, 0, frameMask);
                  mp.end();
                  p.drawImage(rr, masked);
                  if (!frameRing.isNull()) p.drawImage(rr, frameRing);
              } else {
                  p.drawImage(rr, m_railLatestThumb);
              }
              p.restore(); drew = true;
      }
      if (!drew) {   // 无照片：预生成灰底+金框图（不带旧入口图标）；按压仍下沉2px
          static const QImage emptyArt(QString::fromLatin1(":/gallery_latest_empty.png"));
          if (!emptyArt.isNull()) p.drawImage(rr, emptyArt);
          else if (!frameRing.isNull()) p.drawImage(rr, frameRing);
      }
    }
    // 快门（中）：用户提供的金属快门位图；常态 100px，按下以中心缩3px（97px），松开回100px，不位移
    if (shutter) {
      const bool pressed = (m_pressId == 2);
      const qreal D = pressed ? 97.0 : 100.0;
      const QPointF c(xBig + DBig / 2.0, 126 + DBig / 2.0);  // 与原快门同中心 (100,180)
      const QRectF so(c.x() - D / 2, c.y() - D / 2, D, D);   // 始终以同中心缩放
      // r10：去掉灰色圆盘底（背景透明，镂空处直接透出取景画面），只保留图标与热区
      static QImage sh;
      if (sh.isNull()) sh = QImage(QString::fromLatin1(":/shutter_icon.png"));
      if (sh.isNull()) m_railDirty = true;
      if (!sh.isNull()) {
          p.save();
          // 用户要求：启动时不要变灰，快门始终按原图正常亮度显示
          p.setRenderHint(QPainter::SmoothPixmapTransform, true);
          p.drawImage(so, sh);
          p.restore();
      }
    }
    // 设置（上，与素材库原位置对调 → y=37）；按钮热区仍64×64，图标居中并向中心缩到48×48（原64的3/4）
    if (settings) {
      const QRectF r(xSmall, 37, DSmall, DSmall);
      static QImage gear;
      if (gear.isNull()) gear = QImage(QString::fromLatin1(":/set_icon.png"));
      if (gear.isNull()) m_railDirty = true;
      drawIconButton(p, r, m_pressId == 3, gear, DSmall * 3 / 4);
    }
    m_railPaintedPress = m_railDirty ? -1 : press;
    m_railPaintedThumb = thumb;
    p.end();
#ifdef PCAM_TARGET_N8
    g_n8RailAlphaBox = n8AlphaBoundingBox(m_rail);
#endif
}

static void header(QPainter &p, const QString &title, bool backEnabled = true, bool drawGoldLine = true, int pageWidth = 640)
{
    p.fillRect(QRect(0, 0, 640, 46), QColor(0x1C, 0x1C, 0x1C));
    if (drawGoldLine) p.fillRect(QRect(0, 46, 640, 1), QColor(212, 175, 55));   // 2026-12-23：实色不透明，不再半透明
    // 返回按钮（v1.2-beta r9）：用户提供的 返回-copy.svg 金色位图；去掉描边/底块（按钮底=页面背景同色）
    static QImage bi;
    if (bi.isNull()) bi = QImage(QString::fromLatin1(":/back_icon.png"));
    if (!bi.isNull()) {
        p.save();
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        if (!backEnabled) p.setOpacity(0.22);   // beta：保存中返回键变灰（点击也由lutsTap禁止）
        const qreal h = 26, w = h * bi.width() / bi.height();   // 等比（约 33.6×26）
        p.drawImage(QRectF(14, (46 - h) / 2, w, h), bi);
        p.restore();
    }
    // 2026-12-23：顶栏所有标题（含素材库单张“当前张/总张数”）在46px栏内按真实墨迹包围盒横纵居中
    txtInkCentered(p, QRect(0, 0, pageWidth, 46), title, 17, true, kCream);
}

// ================================================================ LUT 界面
// LUT 右栏行预渲染（长条胶囊色块：无描边；不透明 RGB32，滚动纯贴图最流畅；只显示文件名）
static QImage lutRowImage(int i, const QStringList &files, bool lutOn, int lutSel, bool pinned)
{
    QImage row(144, 36, QImage::Format_RGB32);
    row.fill(qRgb(0x12, 0x12, 0x12));                   // 页面纯色背景：整行不透明，无 Alpha 混合开销
    QPainter rp(&row);
    const QRect ri(0, 2, 144, 32);                      // 上下各留 2px 空隙
    const bool on = (lutOn && lutSel == i);
    const QString name = QFileInfo(files[i]).completeBaseName();   // 只显示文件名（不显示文件夹）
    rp.save();
    rp.setRenderHint(QPainter::Antialiasing, true);
    rp.setPen(Qt::NoPen);                               // 去描边：只留色块
    rp.setBrush(on ? kYellow : QColor(0x2A, 0x2A, 0x2A));
    rp.drawRoundedRect(QRectF(0, 2, 144, 32), 16, 16);  // 长条胶囊
    rp.restore();
    // r47：最右边的小星标（置顶 = 金；未置顶 = 浅灰）
    {
        static const QImage pinG(QString::fromLatin1(":/pin_gray.png"));
        static const QImage pinY(QString::fromLatin1(":/pin_gold.png"));
        static const QImage pinD(QString::fromLatin1(":/pin_dark.png"));
        const QImage &si = on ? pinD : (pinned ? pinY : pinG);
        if (!si.isNull()) {
            const int st = 18;
            const QRect sr(144 - 6 - st, (36 - st) / 2, st, st);
            rp.save();
            rp.setRenderHint(QPainter::SmoothPixmapTransform, true);
            if (on && !pinned) rp.setOpacity(0.45);       // 金底上的未置顶星：暗色半透明
            rp.drawImage(sr, si);
            rp.restore();
        }
    }
    // r49：只有“选中的长名行”留给 drawLuts 画跑马灯；其它长名行仍画静态省略号文字
    {
        const int tw = ri.width() - 44;
        const bool fits = QFontMetrics(fntForText(13, on, name)).width(name) <= tw;
        if (fits)
            txtInkLeftVCentered(rp, QRect(ri.left() + 14, ri.top(), tw, ri.height()),
                name, 13, on, on ? kInk : kCream);
        else if (!on)
            txtInkLeftVCentered(rp, QRect(ri.left() + 14, ri.top(), tw, ri.height()),
                QFontMetrics(fntForText(13, on, name)).elidedText(name, Qt::ElideRight, tw), 13, on, on ? kInk : kCream);
    }
    return row;
}

// LUT 文件夹列行预渲染（不透明：滚动纯贴图）
static QImage lutFoldRowImage(const QString &name, bool on)
{
    QImage row(134, 32, QImage::Format_RGB32);
    row.fill(qRgb(0x12, 0x12, 0x12));
    QPainter rp(&row);
    rp.save();
    rp.setRenderHint(QPainter::Antialiasing, true);
    rp.setPen(Qt::NoPen);
    rp.setBrush(on ? kYellow : QColor(0x2A, 0x2A, 0x2A));
    rp.drawRoundedRect(QRectF(0, 0, 134, 32), 16, 16);
    rp.restore();
    const bool totalRow = name.startsWith(U("全部:")) && QFontMetrics(fntForText(13,on,name)).width(name)>106;
    const int tx = totalRow ? 9 : 14, tw = totalRow ? 118 : 106;   // “全部:共N个”适当增宽，避免3位数被截断
    txtInkLeftVCentered(rp, QRect(tx, 0, tw, 32),
        QFontMetrics(fntForText(13, on, name)).elidedText(name, Qt::ElideRight, tw), 13, on, on ? kInk : kCream);
    return row;
}

// 普通选项页行预渲染（透明底 + 胶囊：滚动只做 Alpha blit，不重复 AA+文字，滑动更顺）
static QImage optRowImage(const QString &label, bool cur)
{
    QImage row(96, 38, QImage::Format_ARGB32_Premultiplied);
    row.fill(0);
    QPainter rp(&row);
    const QRect r(0, 0, 96, 38);
    if (cur) plateAmber(rp, r, false, 19); else plate(rp, r, false, 19);
    txtInkCentered(rp, r, label, 15, true, cur ? kInk : kCream);
    return row;
}

// r48：LUT 名称太长时横向循环滚动（名字 + 30px 间隔，循环）
static void drawLutMarquee(QPainter &p, const QRect &r, const QString &name, bool on, int offset)
{
    p.save();
    p.setClipRect(r, Qt::IntersectClip);   // 长名称滚过列表上沿时保留外层裁剪
    const QFont marqF = fntForText(13, on, name);
    p.setFont(marqF);
    p.setPen(on ? kInk : kCream);
    const QFontMetrics fm(marqF);
    const int tw = fm.width(name);
    const int period = tw + 30;
    QRect br = fm.tightBoundingRect(name); if (br.isEmpty()) br = fm.boundingRect(name);
    const int by = r.y() + (r.height() - br.height() + 1) / 2 - br.y();
    if (period > 4) {
        int x = r.left() - (offset % period);
        for (; x < r.right(); x += period)
            uiInk(p,QPoint(x, by), name);
    }
    p.restore();
}

void PCamWindow::onLutMarq()
{
    if (!m_fg || (m_surf != SLut && m_surf != SDev) || m_lutPickSaving) { m_lutMarqT->stop(); return; }   // 2026-12-23：SDev新增LUT名胶囊跑马灯
    if (m_surf == SDev && (m_dz.active || m_dz.zoom != qreal(1) || m_devBusy || m_devConfirmWait || m_devFade)) { m_lutMarqT->stop(); return; }
    if (m_ui.travel) return; // The moving page already has its own snapshot.
    if (m_surf==SLut && (m_touchScr || m_drag || (m_kinSurf==2 && m_kinT->isActive()))) return;
    m_lutMarq += 2;                      // r49：50px/s → 25px/s（80ms 间隔）
    if (m_lutMarq > 100000) m_lutMarq = 0;
    if (m_surf == SDev) update(QRect(0, 0, 480, 40)); else update();   // 冲洗页只刷新左上胶囊，不整屏重绘
}

// r64：LUT 行补建 —— 可见区还有空行就触发重绘（drawLuts 每帧最多现建 2 行）；可见区齐了就在后台每 tick 建 2 行（不重绘）
// r65：变焦合并下发 —— 拖动中 60ms 最多调一次 ECam，总是用最新 m_zoomStep（不排队旧值 → 不「拉过头」）
void PCamWindow::onZoomSend()
{
    if (!m_fg || m_camState!=CamEngine::Ready || m_openPending) return; // Ready replays the desired step.
    if (m_zoomInFlight) return;   // v71：上一档还没处理完，等 zoomApplied 回执再发最新档，避免旧命令排队造成画面一顿一顿
    const int raw = m_maxZoomSnap * m_zoomStep / 100;
    if (m_zoomCorrection>=0 && raw==m_zoomSentZoom) return;
    m_zoomInFlight = true; m_zoomSentZoom = raw;
    m_zoomSendMS = QDateTime::currentMSecsSinceEpoch(); ++m_zoomSendCount;
    m_zoomTicket = m_zoomTicket >= 0x7fffffff ? 1 : m_zoomTicket + 1;
    m_zoomCorrection = -1;
    bool posted=false;
    camSend(m_cam, CamEngine::CmdSetZoom, raw, m_zoomTicket, 0, 0, QString(), &posted);
    if (!posted) { m_zoomInFlight=false; return; }
    // 同版修订（变焦卡顿）：GLOG每条flush且持全局锁；不能每个25ms节拍都写三条日志。
    // 本手势首次发送记一次，其余节拍不打日志；松手时汇总发送次数/最大回执耗时（见mouseReleaseEvent）。
    if (!m_zoomTickLogged) { m_zoomTickLogged = true; GLOG(QString("ZOOM send first %1% raw=%2").arg(m_zoomStep).arg(raw)); }
    cancelAfForZoomChange();   // v38：成功锁保留；在飞AF撤销/重排（官方只在实体变焦键 cancelFocus）
}

// v71：相机线程处理完一档变焦后回来；若拖动期间目标又变了，立刻补发最新值（不是补发所有中间值）。
void PCamWindow::onZoomApplied(int requested, int applied, int status, int ticket)
{
    // 参数重放使用 0。同一倍率的迟到回执也不能解锁下一笔手势。
    if (!ticket || ticket!=m_zoomTicket || !m_zoomInFlight || requested!=m_zoomSentZoom) return;
    m_zoomInFlight=false;
    const qint64 dt=QDateTime::currentMSecsSinceEpoch()-m_zoomSendMS;
    if (dt>m_zoomAckMaxMS) m_zoomAckMaxMS=dt;
    if (m_camState!=CamEngine::Ready) return;
    const int want=m_maxZoomSnap*m_zoomStep/100;
    if (want!=requested) {
        if (!m_fg) return;
        if (!m_zoomT->isActive()) m_zoomT->start();
        return;
    }
    // 相邻百分比可能指向同一硬件档，移除在回执前排队的相同目标。
    if (m_zoomT->isActive()) m_zoomT->stop();
    if ((status || applied!=requested) && applied>=0 && applied<=m_maxZoomSnap && m_maxZoomSnap>0) {
        // 只采用可信读回值。拖动中保留手指位置，松开后再校正，失败不循环重试。
        const int step=(applied*100+m_maxZoomSnap-1)/m_maxZoomSnap;
        if (m_fg && m_zoomSwApp) m_zoomCorrection=step;
        else m_zoomStep=step;
    }
}

// v38 稳定性修正：v34 的“完全 no-op”太宽。
// - m_af==2 的成功锁继续跨触摸变焦保留（用户实测：变焦后按快门不应重新对焦）；
// - 但 m_af==1 的在飞 AF 在变焦后必须作废：cancelAf() 令 attemptId 递增，旧 ROI 的结果
//   不能在变焦后写成 m_af=2/3（否则旧结果被认成新构图已锁，按快门会拍失焦图）。
// - N8 无 ROI 的失败重试等待同样撤销；无拍摄承诺的 pending 抢占目标直接丢弃，有承诺的等变焦停后重对。
void PCamWindow::cancelAfForZoomChange()
{
    if (m_afRetargetPending) {
        if (!m_zoomSwApp) return; // Last queued step of a released gesture must not erase a newer tap.
        if (m_shootAfterAf) return;   // 待拍：afRetargetStart 会等 zoom 停后按最后意图重新AF
        m_afRetargetPending = false;
        m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_mfOn = false;
        m_afPt = QPoint(); m_afHasPoint = false;
        if (m_relockT) m_relockT->start();
        GLOG("AF retarget wait cancelled: zoom changed");
        update(vfRect());
        return;
    }
    if (m_af == 2) {
        if (!m_zoomAfKeptLogged) { m_zoomAfKeptLogged = true; GLOG("AF locked kept across zoom"); }
        return;
    }
    if (m_af == 3) {
        // A failed point (including a pending range retry on N8) is not a lock.
        // Its red frame must not survive the next composition or bypass shutter AF.
        camSend(m_cam, CamEngine::CmdCancelAf);
        if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
        if (m_afLightTmp) { m_afLightTmp=false; camSend(m_cam,CamEngine::CmdSetAfLight,afLightDesired()); }
        m_af=0; m_afRetry=0; m_afFallback=m_afFallbackOk=false;
        m_afHasPoint=false; m_afPt=QPoint(); m_afTapMs=0;
        if (!m_afShotPending && !m_shootAfterAf && m_relockT) m_relockT->start();
        GLOG("AF failed cleared on zoom; re-meter after settle");
        update(vfRect()); return;
    }
    if (m_af != 1) return;
    const bool keepShot = m_shootAfterAf;
    GLOG(QString("AF cancelled: zoom changed during focus; keepShot=%1").arg(keepShot ? 1 : 0));
    camSend(m_cam, CamEngine::CmdCancelAf);
    m_afDrainUntil=QDateTime::currentMSecsSinceEpoch()+300;
    if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
    if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }
    m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_mfOn = false;
    if (keepShot) {
        m_af = 1; m_afAttemptSnap = -1; m_afRetargetPending = true;   // v75
        GLOG("AF zoom retarget scheduled after zoom (shootAfter kept)");
        m_afRetargetT->start(300);
        update(vfRect());
        return;
    }
    m_afRetargetPending = false;
    m_afPt = QPoint(); m_afHasPoint = false;
    if (m_relockT) m_relockT->start();
    update(vfRect());
}

// r74：画面调节滑块拖动中 → 最多 25ms 刷一次预览（同变焦节流；滑块位置本身在 move 里立即跟着变）
void PCamWindow::onAdjPaintTick()
{
    if (m_surf == SMain) update(vfRect());
}

// r75：冲洗页「质感调节」滑块拖动中 → 25ms 合并刷新滑块区（值 m_nr 每次 move 照旧立即改）
void PCamWindow::onNrPaintTick()
{
    if (m_surf == SDev) update(QRect(0, 146, 480, 68));
}

// r69：启动 3 秒后（相机 Ready 且在主界面空闲时）每 200ms 在后台建 1 行 LUT 行位图（不重绘），
// 让首次进入 LUT 页零等待。拍照/冲洗/其它页面/相机未就绪一律跳过 → 不影响取景与操作。
void PCamWindow::onLutWarmTick()
{
    if (m_lq.pending()) return;
    if (!m_lutPickPath.isEmpty() || m_lutPickSaving) { m_lutWarmT->stop(); return; }   // beta：择图套色期间停止预热
    // 2026-12-25：主界面取景期间绝不构建行位图——首次中文字形栅格化每行可达数百毫秒，会让启动后前几秒显著掉帧。
    // 只在 LUT 静态页空闲时继续预热；首进 LUT 页可见行由 drawLuts 懒建 + onLutBuildTick 补建。
    if (!m_fg || m_surf != SLut) { if (m_lutWarmT) m_lutWarmT->stop(); return; }   // 2026-12-25：只在LUT静态页运行，离页/后台即停，不再常驻主界面200ms唤醒
    if (m_ui.travel) return; // The moving page already has its own snapshot.
    if (m_camState != CamEngine::Ready) return;
    if (m_devPending) return;
    if (startClock && startClock->elapsed() < 3000) return;
    if (m_pressId != 0 || m_touchScr || m_drag || (m_kinSurf==2 && m_kinT->isActive()) || m_zoomSwApp || m_zoomSwPending || m_zoomT->isActive() || m_af == 1) return;   // 取景滑动/变焦/对焦时绝不后台建行，免得抢CPU卡画面
    const int n = m_lutVis.size();
    if (n <= 0) return;
    const int cap = qMin(n, 36);
    { static bool warmLogged = false; if (!warmLogged) { warmLogged = true; GLOG(QString("LUT prewarm start (%1 of %2 rows)").arg(cap).arg(n)); } }   // r70：预热只做前 36 行（不足 36 就全建），其余留给页面内懒建
    if (m_lutRows.size() != n) {
        const int k = m_lutVis.indexOf(m_lutSel);
        const int selKey = (m_lutOn && m_lutSel >= 0 && k >= 0) ? k : -1;
        m_lutRows.clear(); m_lutRows.resize(n); m_lutRowsSel = selKey;
    }
    for (int j = 0; j < cap; j++) {
        if (m_lutRows[j].isNull()) {
            m_lutRows[j] = lutRowImage(m_lutVis[j], m_lutFiles, m_lutOn, m_lutSel, m_lutPins.contains(m_lutFiles[m_lutVis[j]]));
            return;
        }
    }
    m_lutWarmT->stop();
    GLOG(QString("LUT prewarm done (%1 of %2 rows)").arg(cap).arg(n));
}

void PCamWindow::onLutBuildTick()
{
    if (!m_fg || m_surf != SLut) { m_lutBuildT->stop(); return; }
    if (m_ui.travel) return; // The moving page already has its own snapshot.
    if (m_touchScr || m_drag || (m_kinSurf == 2 && m_kinT->isActive()) || m_pressId) return;
    const int n = m_lutVis.size();
    if (m_lutRows.size() != n) { m_lutBuildT->stop(); return; }
    const int ih=36, vh=portrait()?288:308;
    const int scroll=qBound(0,m_lutScroll,qMax(0,n*ih-vh));
    const int end=qMin(n,(scroll+vh+ih-1)/ih);
    for (int j=scroll/ih;j<end;++j) {
        if (m_lutRows[j].isNull()) { update(); return; }   // r110：整屏 update
    }
    if (m_lq.pending()) return;   // 等待换表时仍补齐可见行，只暂停屏外预建。
    if (!m_lutPickPath.isEmpty() || m_lutPickSaving) { m_lutBuildT->stop(); GLOG("LUT rows: pick mode -> pause offscreen prebuild"); return; }   // beta：择图/保存中不后台预建不可见行
    int built = 0;
    for (int j = 0; j < n && built < 2; j++) {
        if (m_lutRows[j].isNull()) {
            m_lutRows[j] = lutRowImage(m_lutVis[j], m_lutFiles, m_lutOn, m_lutSel, m_lutPins.contains(m_lutFiles[m_lutVis[j]]));
            built++;
        }
    }
    if (built == 0) { m_lutBuildT->stop(); GLOG("LUT rows: all built (background)"); }
}

void PCamWindow::drawLuts(QPainter &p)
{
    const bool pending = m_lq.pending();
    const bool selected = pending ? m_lq.view == LutQuick::Effect : m_lutOn;
    const int index = pending ? m_lq.index : m_lutSel;
    const bool saving = m_lutPickSaving || m_lq.after == LutQuick::Save;
    const bool lutScrolling = m_touchScr || m_drag || (m_kinSurf == 2 && m_kinT->isActive());   // 2026-12-24：滚动中预览快采，停后平滑
    // 全屏：深灰纯色背景（与按钮色块形成反差）；左侧两栏列表（左=文件夹，右=LUT 选项），右侧效果图预览（布局不动）
    p.fillRect(portrait()?QRect(0,0,360,640):rect(), QColor(0x12, 0x12, 0x12));
    const bool lutPickBusy = (!m_lutPickPath.isEmpty() || m_lutPickSaving);   // beta：择图/保存中暂停非必要后台行预建；跑马灯不随pickPath冻结（仅保存中冻结）
    // 顶栏：左上返回 + 标题居中（与其他二级页面统一）
    header(p, U("LUT · 库"), !saving, true, portrait()?360:640);   // beta：保存中返回键变灰
    // beta：右上角「择图套色 / 保存效果」；有自选图+当前LUT生效时保存，否则去素材库择图
    { const bool saveMode = !m_lutPickPath.isEmpty() && selected && (pending || m_lut.isValid());
      const QRect tb(portrait()?244:524, 6, 108, 34); plate(p, tb, false, 12);
      // 2026-12-23 11:2x 用户反馈：选中LUT后右上角应直接是“保存效果”，不要在未点击保存时显示“应用中…”；
      // 点击保存后未完成为“保存中…”（m_lutPickSaving），就绪/完成后按原逻辑继续：择图套色留LUT库，择色套图回素材库。
      const QString bt = saving ? U("保存中…") : (saveMode ? U("保存效果") : U("择图套色"));
      txtInkCentered(p, tb, bt, 18, true, saving ? kDim : kCream); }   // 2026-12-23：右上按钮统一加大加粗17px，与冲图右侧按钮风格一致
    if (portrait()) { p.save(); p.translate(34,0); }
    const int y0 = 52, ih = 36, vh = portrait()?288:308;
    // 左栏：文件夹列表（行预渲染缓存：滚动纯 blit；选中/目录变化才重建）
    const int nFold = m_lutDirs.size() + 1;                     // +1 = 全部
    m_lutFoldScroll = qBound(0, m_lutFoldScroll, qMax(0, nFold * ih - vh));
    if (m_lutFoldRows.size() != nFold || m_lutFoldRowsSel != m_lutFolderSel || m_lutFoldRowsCount != m_lutFiles.size()) {
        m_lutFoldRows.clear();
        for (int r = 0; r < nFold; r++) {
            QString name;
            if (r == 0) name = QString(U("全部:共%1个")).arg(m_lutFiles.size());   // 2026-12-23：计数从标题下移到“全部”右侧
            else name = m_lutDirs[r - 1].isEmpty() ? U("根目录") : m_lutDirs[r - 1];
            const bool on = (r == 0) ? (m_lutFolderSel == 0) : (m_lutFolderSel == r);
            m_lutFoldRows << lutFoldRowImage(name, on);
        }
        m_lutFoldRowsSel = m_lutFolderSel; m_lutFoldRowsCount = m_lutFiles.size();
    }
    p.save();
    p.setClipRect(QRect(0, y0, 140, vh));
    const int endFold=qMin(nFold,(m_lutFoldScroll+vh+ih-1)/ih);
    for (int r=m_lutFoldScroll/ih;r<endFold;++r) {
        const int yy = y0 + r * ih - m_lutFoldScroll;
        p.drawImage(5, yy + 2, m_lutFoldRows[r]);               // 只 blit 缓存行
    }
    p.restore();
    // 右栏：所选文件夹内的 LUT 列表（行预渲染缓存：滚动只做 blit；选中变化只重建 2 行）
    const int nItems = m_lutVis.size();
    m_lutScroll = qBound(0, m_lutScroll, qMax(0, nItems * ih - vh));
    const int k = m_lutVis.indexOf(index);
    const int selKey = (selected && index >= 0 && k >= 0) ? k : -1;   // 选中项跨文件夹不可见时不高亮
    // r62：行位图懒构建 —— 数量变化时只放 nItems 个空占位，画到哪一行才建哪一行；
    // 首进 LUT 页只建可见的 ~9 行（原来一次建 71 行 → RSP 日志实测首开 1017ms）。
    if (m_lutRowsSel!=selKey || m_lutRows.size()!=nItems) m_lutMarq=0;
    if (m_lutRows.size() != nItems) {
        m_lutRows.clear(); m_lutRows.resize(nItems);            // QImage() 空占位
        m_lutRowsSel = selKey;
    } else if (m_lutRowsSel != selKey) {                        // 选中变化 → 新旧两行置空，画到时重建
        if (m_lutRowsSel >= 0 && m_lutRowsSel < nItems) m_lutRows[m_lutRowsSel] = QImage();
        if (selKey >= 0 && selKey < nItems) m_lutRows[selKey] = QImage();
        m_lutRowsSel = selKey;
    }
    p.save();
    p.setClipRect(QRect(140, y0, 152, vh));
    bool anyMarq = false;
    int builtNow = 0;                                         // r62：本次画出来现建的行走数
    const int firstRow=m_lutScroll/ih, endRow=qMin(nItems,(m_lutScroll+vh+ih-1)/ih);
    bool anyVisibleNull=false;
    for (int j=firstRow;j<endRow;++j) {
        const int yy = y0 + j * ih - m_lutScroll;
        if (m_lutRows[j].isNull()) {                          // r62：懒构建这一行；r64：一帧最多现建 2 行（页面先出来，其它下个 tick 再建）
            if (builtNow >= 2) { anyVisibleNull=true; continue; }
            m_lutRows[j] = lutRowImage(m_lutVis[j], m_lutFiles, selected, index, m_lutPins.contains(m_lutFiles[m_lutVis[j]]));
            ++builtNow;
        }
        p.drawImage(143, yy, m_lutRows[j]);                   // 整体左移 3px 后再单独左移 2px（148→143）
        // r48：名字放不下的行 → 横向循环滚动
        const int fi = m_lutVis[j];
        const bool onj = (selected && index == fi);
        if (!onj) continue;   // Only the selected item can need a marquee.
        const QString nm = QFileInfo(m_lutFiles[fi]).completeBaseName();
        if (QFontMetrics(fntForText(13, onj, nm)).width(nm) > 144 - 44) {   // r49：只滚当前选中的长名行
            anyMarq = true;
            drawLutMarquee(p, QRect(143 + 14, yy + 2, 144 - 44, 32), nm, onj, m_lutMarq);
        }
    }
    p.restore();
    if (builtNow) GLOG(QString("LUT rows built lazily: %1 (visible only)").arg(builtNow));   // r62
    {   // r64：还有空行（本帧预算用完的可见行 / 其余行）→ 启动后台补建 timer
        // An active timer finds the remaining offscreen work on its next idle tick.
        bool anyNull=m_lutBuildT->isActive();
        if (!anyVisibleNull && !anyNull && !lutPickBusy && !lutScrolling) {
            for (int j=0;j<nItems;++j) if (m_lutRows[j].isNull()) { anyNull=true; break; }
        }
        // beta：择图/保存优先性能——只补当前可见空行，不提前构建不可见行；无择图时照旧全量预热。
        if (anyVisibleNull || (anyNull && !lutPickBusy)) { if (!m_lutBuildT->isActive()) m_lutBuildT->start(); }
        else if (m_lutBuildT->isActive()) m_lutBuildT->stop();
    }
    if (anyMarq && !m_lutPickSaving) { if (!m_lutMarqT->isActive()) m_lutMarqT->start(); }   // beta修复：自选图浏览LUT时也滚；只在保存中停
    else if (m_lutMarqT->isActive()) m_lutMarqT->stop();
    // 预览卡和按钮共用逻辑坐标，竖握时整块平移到金线下。
    if (portrait()) {
        p.restore();
        p.fillRect(QRect(8,346,344,1),QColor(168,139,49));
        p.save(); p.translate(-285,302);
    }
    const LutPreviewLayout panel(portrait(),lutPreviewSize(m_lutPickBase.size()));
    const QRect pv=panel.photo;
    p.fillRect(pv, kInk);
    const QImage &basePreview = m_lutPickBase.isNull() ? m_carBase : m_lutPickBase;   // beta：自选图优先作预览底图
    const bool showGraded = selected && m_lutOn && !m_lutGraded.isNull();
    const QImage &disp = showGraded ? m_lutGraded : basePreview;
    if (!disp.isNull()) {
        // 两态共享同一构图与尺寸，切回原图直接贴缓存。
        const qint64 dk = disp.cacheKey();
        QImage *card = showGraded ? &m_lutPreviewCard : &m_lutCardBase;   // 避免全屏重绘时反复缩放
        qint64 *cardKey = showGraded ? &m_lutPreviewKey : &m_lutBaseCardKey;
        if (card->size() != pv.size() || *cardKey != dk) {
            if (disp.size() == pv.size()) { *card = disp; }
            else { *card = lutPreviewCardFrom(disp); }
            *cardKey = dk;
        }
        p.drawImage(pv.topLeft(), *card);
        p.fillRect(QRect(pv.left() - 1, pv.top() - 1, pv.width() + 2, 1), QColor(255, 255, 255, 100));
        p.fillRect(QRect(pv.left() - 1, pv.bottom() + 1, pv.width() + 2, 1), QColor(255, 255, 255, 100));
        p.fillRect(QRect(pv.left() - 1, pv.top(), 1, pv.height()), QColor(255, 255, 255, 100));
        p.fillRect(QRect(pv.right() + 1, pv.top(), 1, pv.height()), QColor(255, 255, 255, 100));
    }
    // Keep the caption legible over both bright and dark photos. Only shade the text area.
    // beta：有操作提示（已保存/保存失败等）时在同一位置用同一字体参数显示提示，暂时替换LUT名称；5秒后提示消失恢复LUT名。
    const QString originalText=panel.vertical ? U("原图") : U("原生");
    { const QString capName = m_lutOn ? m_lut.name() : originalText;
      const QString cap = pending ? (m_langEn ? QString::fromLatin1("Loading LUT...") : U("正在加载 LUT…"))
                                  : (m_lutPickNote.isEmpty() ? capName : m_lutPickNote);
      drawLutCaption(p,pv,cap);
    }
    const QRect bs=panel.original, bl=panel.toggle;
    if (panel.vertical) {
        drawLutVerticalButton(p,bl,true,m_lutPreview);
        drawLutVerticalButton(p,bs,false,!selected);
        drawLutVerticalHint(p,panel.hint);
    } else {
        if (!selected) plateAmber(p,bs,false,12); else plate(p,bs,false,12);
        txtInkCentered(p,bs,originalText,18,true,selected ? kCream : kInk);
        if (m_lutPreview) plateAmber(p,bl,false,12); else plate(p,bl,false,12);
        txtInkCentered(p,bl,m_lutPreview ? U("取景预览：开") : U("取景预览：关"),18,true,m_lutPreview ? kInk : kCream);
        txt(p,panel.hint,Qt::AlignCenter,U("【注：开启将致界面卡顿】"),12,false,kLav);
    }
    if (portrait()) p.restore();
}

void PCamWindow::lutsTap(const QPoint &pt)
{
    GLOG(QString("LUT tap %1,%2").arg(pt.x()).arg(pt.y()));
    if (m_lutPickSaving) { GLOG("LUTPICK save busy -> ignore tap"); return; }   // beta：保存中禁止切页/改LUT，防任务与状态竞态
    if (m_lq.after != LutQuick::Show) {
        if (m_lq.after != LutQuick::Save && QRect(0, 0, 80, 44).contains(pt)) {
            cancelLutQuick(); openSurface(SMain);   // 二次返回取消等待，未提交的结果不得在离页后生效。
        }
        return;
    }
    // 双击照片临时对比，不触发右侧或底部按钮。
    const LutPreviewLayout panel(portrait(),lutPreviewSize(m_lutPickBase.size()));
    if (!m_drag && panel.photo.contains(pt)) {
        const qint64 tnow = QDateTime::currentMSecsSinceEpoch();
        const qint64 dt = tnow - m_lutLastTapT;
        // LUT库预览区双击保持原600ms/56px（用户2026-12-23要求回撤本处之前的900/72放宽；不改变LUT双击语义）
        if (m_lutLastTapT > 0 && dt >= 0 && dt <= 600 && (pt - m_lutLastTapPt).manhattanLength() <= 56) {
            m_lutLastTapT = 0;
            if (m_lq.pending()) {
                if (m_lq.view != LutQuick::Native) m_lq.view = m_lq.view == LutQuick::Effect ? LutQuick::Compare : LutQuick::Effect;
                update(); return;
            }
            if (m_lutOn && m_lut.isValid()) {          // 效果 → 原片：记住当前 LUT，显示原样（双击对比是临时的，离页仍恢复旧LUT）
                m_lutPrev = m_lut; m_lutPrevSel = m_lutSel; m_lutPrevPath = m_lutPath; m_lutPrevGraded = m_lutGraded; m_lutPrevValid = true;
                setLut(-1, false); m_lutNativeChosen = false;   // 双击原片是临时对比，不当作“记住原生”
                GLOG(QString("LUT double-tap -> original (remember LUT idx=%1 path=%2)").arg(m_lutPrevSel).arg(m_lutPrevPath));
                return;
            }
            if (m_lutPrevValid && !m_lutNativeChosen) {   // 原片 → 效果：仅临时对比态恢复；主动选原生时不被双击覆盖
                int ri = m_lutPrevSel;
                if (ri < 0 || ri >= m_lutFiles.size() || m_lutFiles[ri] != m_lutPrevPath) ri = m_lutFiles.indexOf(m_lutPrevPath);
                m_lut = m_lutPrev; m_lutOn = true; m_lutSel = (ri >= 0 ? ri : m_lutPrevSel); m_lutPath = m_lutPrevPath; m_lutGraded = m_lutPrevGraded;
                m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear(); m_lutNativeChosen = false;
                m_lutPickNote.clear(); if (m_lutPickNoteT) m_lutPickNoteT->stop();
                if (!m_lutPickSnapValid) scheduleSaveSettings(); dirtyAll();   // U9：择图临时操作不持久化
                GLOG(QString("LUT double-tap -> restored LUT idx=%1 path=%2").arg(m_lutSel).arg(m_lutPath));
                if (m_surf == SLut && !m_lutPickPath.isEmpty() && !m_lutPickSaving && m_lutPickPrepId == 0) scheduleLutPickPrep();   // 2026-12-23视觉优先：恢复LUT只布置静置后Low重试
                return;
            }
            return;
        }
        m_lutLastTapT = tnow; m_lutLastTapPt = pt;
        return;
    } else m_lutLastTapT = 0;
    if (lutHeaderAction(pt)) {                               // beta：右上角「择图套色 / 保存效果」
        if (m_lq.pending()) {
            m_lq.after = !m_lq.source.isEmpty() && m_lq.view == LutQuick::Effect ? LutQuick::Save : LutQuick::Pick;
            update(); return;
        }
        if (!m_lutPickPath.isEmpty() && m_lutOn && m_lut.isValid()) { startLutPickSave(); return; }
        snapshotLutForPick();   // U9：进入择图前捕获原LUT/原生对比记忆，取消/失败可完整恢复
        m_lutPickGallery = true; m_lutPickNote.clear(); if (m_lutPickNoteT) m_lutPickNoteT->stop();   // beta：保留m_lutFromGallery；从选择器取消/确认新图都保持原来源（素材库发起的择色套图全程回素材库；普通LUT库择图仍回主界面）
        m_lutWarmT->stop(); m_lutBuildT->stop(); m_lutMarqT->stop();   // beta：进入择图流程暂停非必要后台任务，性能优先
        GLOG("LUTPICK perf-priority ON: warm/build/marquee timers stopped, gallery pick mode");
        openSurface(SGallery);
        if (m_surf != SGallery) {
            m_lutPickGallery = false;
            if (m_lutPickSnapValid && m_lutPickPath.isEmpty()) restoreLutForPick();   // 审计修复：没进入素材库→撤销快照，正常 LUT 浏览不再被回滚
            if (!m_lutWarmT->isActive()) m_lutWarmT->start();
        }
        return;
    }
    if (QRect(0, 0, 120, 47).contains(pt)) { openSurface(SMain); return; }    // 返回
    const int y0 = 52, ih = 36;
    if (pt.x() >= 140 && pt.x() < 292 && pt.y() >= y0) {
        // 右栏：选择 LUT（选 LUT 后「原生」按钮自动取消高亮）
        const int j = (pt.y() - y0 + m_lutScroll) / ih;
        if (j >= 0 && j < m_lutVis.size()) {
            if (pt.x() >= 143 + 144 - 26) {                    // r47：行最右边的星标区 → 置顶/取消置顶（不改当前选用的 LUT）
                const int fi = m_lutVis[j];
                const QString &lp = m_lutFiles[fi];
                const int pi = m_lutPins.indexOf(lp);
                if (pi >= 0) { m_lutPins.removeAt(pi); GLOG("LUT unpin " + lp); }
                else { m_lutPins.prepend(lp); GLOG("LUT pin " + lp); }
                scheduleSaveSettings();
                m_lutRows.clear(); m_lutRowsSel = -9999;   // r58：置顶状态变了（列表可能同序）→ 强制行重建
                rebuildLutVis();
                dirtyAll();
                return;
            }
            setLut(m_lutVis[j], !m_lutPickSnapValid); return;   // U9 审计修复：择图流程中列表选 LUT 只临时生效，不写设置
        }
        return;
    }
    if (pt.x() >= 5 && pt.x() < 140 && pt.y() >= y0) {
        // 左栏：选择文件夹（0=全部，r-1=目录下标）
        const int row = (pt.y() - y0 + m_lutFoldScroll) / ih;
        if (row == 0) m_lutFolderSel = 0;
        else if (row >= 1 && row - 1 < m_lutDirs.size()) m_lutFolderSel = row;
        rebuildLutVis(); dirtyAll();
        return;
    }
    if (panel.toggleHit.contains(pt)) {
        // r111：只切显示开关（drawLiveFrame 每帧读它）；LUT 页取景器本就 paused → 不需要重开相机
        //       （旧代码 closeEngines+openEngine 白花 ~1.0s，日志实测 1.01-1.04s）
        m_lutPreview = !m_lutPreview; GLOG(QString("LUT preview toggle -> %1").arg(m_lutPreview ? "ON" : "OFF")); scheduleSaveSettings(); dirtyAll();
        return;
    }
    if (panel.originalHit.contains(pt)) {   // 原生↔原生之前所选LUT 循环切换（正常LUT库/择色套图/择图套色共用）
        if (m_lq.pending()) {
            m_lq.view = m_lq.view == LutQuick::Effect ? LutQuick::Native : LutQuick::Effect;
            update(); return;
        }
        if (m_lutOn && m_lut.isValid()) {          // 当前在LUT效果 → 记住它并显示原生（本次选择=原生，退出也保持原生）
            m_lutPrev = m_lut; m_lutPrevSel = m_lutSel; m_lutPrevPath = m_lutPath; m_lutPrevGraded = m_lutGraded; m_lutPrevValid = true;
            setLut(-1, true);   // 立即记住“原生”为上次选择（择图快照有效时saveSettings只落快照原LUT）
            m_lutNativeChosen = true;
            GLOG(QString("LUT native toggle -> original (remember LUT idx=%1 path=%2; persist last choice)").arg(m_lutPrevSel).arg(m_lutPrevPath));
            return;
        }
        if (m_lutPrevValid) {                      // 再点原生 → 恢复原生之前所选LUT（循环）
            int ri = m_lutPrevSel;
            if (ri < 0 || ri >= m_lutFiles.size() || m_lutFiles[ri] != m_lutPrevPath) ri = m_lutFiles.indexOf(m_lutPrevPath);
            m_lut = m_lutPrev; m_lutOn = true; m_lutSel = (ri >= 0 ? ri : m_lutPrevSel); m_lutPath = m_lutPrevPath; m_lutGraded = m_lutPrevGraded;
            m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear(); m_lutNativeChosen = false;
            m_lutPickNote.clear(); if (m_lutPickNoteT) m_lutPickNoteT->stop();
            if (!m_lutPickSnapValid) scheduleSaveSettings(); dirtyAll();
            GLOG(QString("LUT native toggle -> restored LUT idx=%1 path=%2 (persist last choice)").arg(m_lutSel).arg(m_lutPath));
            if (m_surf == SLut && !m_lutPickPath.isEmpty() && !m_lutPickSaving && m_lutPickPrepId == 0) scheduleLutPickPrep();
            return;
        }
        return;                                   // 已是原生且无记忆：无操作
    }
}

// beta：LUT库「保存效果」——后台全尺寸对自选图套当前LUT，另存新名（不覆盖源图/旧成片）。
void PCamWindow::startLutPickSave()
{
    if (m_lutPickSaving) return;
    if (m_lutPickPath.isEmpty() || !m_lutOn || !m_lut.isValid()) return;
    const QString sourceNow = lutInputStamp(m_lutPickPath);
    if (sourceNow.isEmpty() || sourceNow != m_lutPickInputStamp) {
        cancelLutPickPrep();
        m_lutPickNote = sourceNow.isEmpty() ? U("所选图片不存在") : U("图片已更改，请重新选择");
        if (m_lutPickNoteT) m_lutPickNoteT->start(5000);
        dirtyAll(); return;
    }
    qint64 pixels = 0;
    { QImageReader rr(m_lutPickPath); const QSize fullSz = rr.size();
      if (fullSz.isValid()) { pixels = (qint64)fullSz.width() * fullSz.height();
          if (pixels > kLutMaxPixels) {
              m_lutPickNote = U("图片超过9MP，不支持LUT效果"); if (m_lutPickNoteT) m_lutPickNoteT->start(5000); GLOG(QString("LUTPICK save refused >9MP %1x%2 %3").arg(fullSz.width()).arg(fullSz.height()).arg(m_lutPickPath)); dirtyAll(); return; } } }
    const bool prepReadyNow = m_lutPickPrepReady && !m_lutPickPrepTmp.isEmpty()
        && m_lutPickPrepPath == m_lutPath && QFile::exists(m_lutPickPrepTmp);
    const bool prepInFlight = !m_lutPickPrepReady && m_lutPickPrepId > 0 && m_lutPickPrepPath == m_lutPath;
    if (!prepReadyNow && !prepInFlight && !lutPickMemoryOk(pixels)) {   // 第二轮：已有完整结果/在途 prep 不需要再解码，不能按全量内存门槛假拒绝
        m_lutPickNote = U("可用内存不足，请关闭其他程序或换小图"); if (m_lutPickNoteT) m_lutPickNoteT->start(5000);
        GLOG("LUTPICK save refused: memory precheck failed"); dirtyAll(); return;
    }
    const QString dst = reserveUniqueLutPickPath(m_lutPickPath, m_sdDrive);   // U5：O_EXCL 原子占住最终名
    if (dst.isEmpty()) { m_lutPickNote = U("保存失败：没有可用文件名"); if (m_lutPickNoteT) m_lutPickNoteT->start(5000); dirtyAll(); return; }
    if (m_lutPickPrepDebounceT) m_lutPickPrepDebounceT->stop();
    m_lutPickSaving = true; m_lutPickSaveId = 0; m_lutPickReservedDst = dst; m_lutPickDst = dst;
    // 保存键与单图删除键重叠。废弃旧手势，保存结束后各路径须从新按下开始。
    m_pickNeedMousePress = m_pickNeedTouchBegin = true;
    m_pressId = 0; m_drag = false; m_touchScr = false; m_touchScrolledList = false;
    if (m_kinSurf == 2) { m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0; }
    m_lutPickSaveClock.start();
    if (m_lutPickSaveWatchT) m_lutPickSaveWatchT->start();
    m_lutPickNote.clear(); if (m_lutPickNoteT) m_lutPickNoteT->stop();
    cancelLutPickHiRes();
    GLOG(QString("LUTPICK save requested src=%1 dst=%2 lut=%3 prepReady=%4 prepId=%5").arg(m_lutPickPath).arg(dst).arg(m_lut.name()).arg(m_lutPickPrepReady ? 1 : 0).arg(m_lutPickPrepId));
    if (m_lutPickPrepReady && !m_lutPickPrepTmp.isEmpty() && m_lutPickPrepPath == m_lutPath && QFile::exists(m_lutPickPrepTmp)) {
        finalizeLutPickPrepared();   // 选LUT后已执行完：同卷原子改名到最终名，立即保存/返回
        return;
    }
    if (!m_lutPickPrepReady && m_lutPickPrepId > 0 && m_lutPickPrepPath == m_lutPath) {   // 正按最新LUT执行：只等待，完成回调里自动提交；不重新解码/不二次执行
        m_lutWorker->setPriority(QThread::NormalPriority);   // 用户已明确点保存：提速，spinner等待
        GLOG("LUTPICK save waiting for in-flight prep (latest LUT); priority raised Normal");
        dirtyAll(); return;
    }
    // 尚无预执行（历史状态/预执行失败）→ 立即按当前LUT启动一次；saving状态下仍允许启动等待
    GLOG("LUTPICK save starts latest prep now (no prior warm result)");
    startLutPickPrep();
    if (m_lutPickSaving && !m_lutPickPrepId) failLutPickSaveState(U("LUT 处理未启动，请重试"), "prep not started");
    dirtyAll();
}

// 2026-12-23 视觉/后台剥离（对齐冲图页）：主线程先完成/显示低像素LUT预览；后台全尺寸任务立即启动，但用IdlePriority只吃空闲CPU。
// 不因触摸取消、不等静置；改选LUT才会abort旧任务。用户点保存时若未就绪，startLutPickSave把worker提Normal并转圈等。
void PCamWindow::scheduleLutPickPrep()
{
    if (m_lq.pending()) return;
#ifdef PCAM_TARGET_N8
    // 2026-12-26 N8：浏览LUT时不做自动全尺寸“择图预执行”（Idle后台也会抢CPU，真机选LUT/翻看卡顿）；
    // 用户点“保存效果”时 startLutPickSave 会直接调用 startLutPickPrep 以 Normal 优先级执行一次并转圈等待。
    return;
#endif
    if (m_lutPickSaving) return;   // 2026-12-23存图稳定硬保护：保存等待期间，任何自动调度都绝不能扰动在途prep/其gate
    if (!m_fg || m_surf != SLut || m_lutPickPath.isEmpty() || !m_lutOn || !m_lut.isValid()) return;
    if (m_lutPickPrepReady && !m_lutPickPrepTmp.isEmpty() && m_lutPickPrepPath == m_lutPath && QFile::exists(m_lutPickPrepTmp)) return;
    if (m_lutPickPrepId > 0 && !m_lutPickPrepReady && m_lutPickPrepPath == m_lutPath) return;
    if (!m_lutPickPrepDebounceT) { startLutPickPrep(); return; }
    if (m_lutPickPrepDebounceT->isActive()) m_lutPickPrepDebounceT->stop();
    m_lutPickPrepDebounceT->start(1600);   // U10：真正静置 1600ms 后才启动后台全尺寸预执行
    GLOG(QString("LUTPICK prep debounce armed 1600ms lut=%1 path=%2").arg(m_lutPath).arg(m_lutPickPath));
}

// 2026-12-23：选LUT后立即预执行 — 仅当前LUT/当前自选图；改选前先取消旧任务（gate撤销/删temp）。
void PCamWindow::cancelLutPickPrep()
{
    if (m_lutPickPrepDebounceT) m_lutPickPrepDebounceT->stop();
    const int pid = m_lutPickPrepId;
    QString prep = m_lutPickPrepTmp;
    if (prep.isEmpty() && !m_lutPickPath.isEmpty()) prep = m_lutPickPath + ".pickprep";
    const bool hasState = (m_lutPickPrepId > 0) || m_lutPickPrepReady || !m_lutPickPrepTmp.isEmpty() || !m_lutPickPrepLut.isEmpty() || !m_lutPickPrepPath.isEmpty();
    if (!hasState && prep.isEmpty()) return;
    if (m_lutPickPrepId > 0 && !m_lutPickPrepReady) { m_lutWorker->abortJob(); m_devJobId++; m_lutWorker->setPriority(QThread::IdlePriority); }   // 中止在途LUT预执行；旧回调作废；若正处不可中断保存则降Low，别抢UI（start新预执行会再提Normal）
    QString prepSrc = m_lutPickPath;   // 2026-12-23：路径若已被清，仍从已知tmp反推源图，确保temp彻底清
    if (prepSrc.isEmpty() && !m_lutPickPrepTmp.isEmpty()) { prepSrc = m_lutPickPrepTmp; if (prepSrc.endsWith(".pickprep")) prepSrc.chop(9); }
    // U11：只删本次预执行的确定文件（prep / prep.old / prep.tmp<jobId>），不做目录通配，绝不误删新任务 temp。
    const int removed = removeLutPickPrepExactFiles(prep, pid, true);
    GLOG(QString("LUTPICK prep cancel/cleanup src=%1 lut=%2 ready=%3 removed=%4").arg(prepSrc).arg(m_lutPickPrepLut).arg(m_lutPickPrepReady ? 1 : 0).arg(removed));
    m_lutPickPrepReady = false; m_lutPickPrepId = 0; m_lutPickPrepTmp.clear(); m_lutPickPrepLut.clear(); m_lutPickPrepPath.clear();
    dirtyAll();
}

void PCamWindow::startLutPickPrep()
{
    if (m_lutPickPrepDebounceT) m_lutPickPrepDebounceT->stop();
    if (!m_fg || m_surf != SLut || m_lutPickPath.isEmpty() || !m_lutOn || !m_lut.isValid()) return;
    if (m_lutPickInputStamp.isEmpty() || m_lutPickInputStamp != lutInputStamp(m_lutPickPath)) {
        cancelLutPickPrep();
        if (m_lutPickSaving) failLutPickSaveState(U("图片已更改，请重新选择"), "prep source changed");
        return;
    }
    if (m_lutPickPrepReady && !m_lutPickPrepTmp.isEmpty() && m_lutPickPrepPath == m_lutPath && QFile::exists(m_lutPickPrepTmp)) return;   // 当前LUT已就绪
    if (m_lutPickPrepId > 0 && !m_lutPickPrepReady && m_lutPickPrepPath == m_lutPath) return;   // 当前LUT正在执行：不重启
    qint64 pixels = 0;
    { QImageReader rr(m_lutPickPath); const QSize fs0 = rr.size();
      if (fs0.isValid()) { pixels = (qint64)fs0.width() * fs0.height();
          if (pixels > kLutMaxPixels) {   // 与保存相同的9MP闸门（N8）
              if (m_lutPickSaving) { cancelLutPickPrep(); failLutPickSaveState(U("图片超过9MP，不支持LUT效果"), "prep >9MP while saving"); return; }
              cancelLutPickPrep(); m_lutPickNote = U("图片超过9MP，不支持LUT效果"); if (m_lutPickNoteT) m_lutPickNoteT->start(5000); dirtyAll(); return; } } }
    if (!lutPickMemoryOk(pixels)) {   // U12：预执行前内存预检
        if (m_lutPickSaving) { cancelLutPickPrep(); failLutPickSaveState(U("可用内存不足，请关闭其他程序或换小图"), "prep memory precheck failed while saving"); return; }
        cancelLutPickPrep();
        m_lutPickNote = U("可用内存不足，请关闭其他程序或换小图"); if (m_lutPickNoteT) m_lutPickNoteT->start(5000);
        dirtyAll(); return;
    }
    cancelLutPickPrep();   // 改选LUT：旧任务立即作废并彻底删旧temp（同源图的新任务随后复用worker内源图缓存）
    const QString prep = m_lutPickPath + ".pickprep";
    const int id = ++m_devJobId;
    m_lutPickPrepId = id; m_lutPickPrepTmp = prep; m_lutPickPrepLut = m_lut.name(); m_lutPickPrepPath = m_lutPath; m_lutPickPrepReady = false;
    m_lutWorker->setPriority(m_lutPickSaving ? QThread::NormalPriority : QThread::IdlePriority);   // 2026-12-23视觉/后台剥离：自动预执行Idle只吃空闲CPU；保存等待时才Normal
    // pickSave=true 避免占用冲洗页的m_devBase，pickPrep=true 用onLutPickPrepDone回调；写同目录隐藏temp，确认后才改最终名。
    const bool queued = m_lutWorker->submit(m_lut, m_lutPickPath, prep, false, m_jpegQ, 0, true, id, QByteArray(), false, true, true);
    if (!queued) {   // U5/U7：submit 被拒绝（如析构 drain/停止）时不得留下“永远保存中”
        m_lutPickPrepReady = false; m_lutPickPrepId = 0; m_lutPickPrepTmp.clear(); m_lutPickPrepLut.clear(); m_lutPickPrepPath.clear();
        if (m_lutPickSaving) { failLutPickSaveState(U("LUT 处理未启动，请重试"), "prep submit rejected"); return; }
        GLOG("LUTPICK prep submit REJECTED id=" + QString::number(id));
        dirtyAll(); return;
    }
    GLOG(QString("LUTPICK prep submit src=%1 tmp=%2 lut=%3 id=%4 jpegQ=%5 workerPriority=%6").arg(m_lutPickPath).arg(prep).arg(m_lut.name()).arg(id).arg(m_jpegQ).arg(m_lutPickSaving ? "Normal" : "Idle"));
    dirtyAll();
}

void PCamWindow::finalizeLutPickPrepared()
{
    if (!m_lutPickSaving) return;
    if (!m_lutPickPrepReady || m_lutPickPrepTmp.isEmpty() || m_lutPickDst.isEmpty() || !devOutputFileValid(m_lutPickPrepTmp)) {
        failLutPickSaveState(U("保存失败，请重试"), "finalize invalid prepared state/temp");
        return;
    }
    if (!m_lutOn || !m_lut.isValid() || m_lutPickPrepPath != m_lutPath) {
        failLutPickSaveState(U("保存状态失效，请重试"), "finalize state mismatch (lut changed)");
        return;
    }
    if (!ensureLutPickReservation()) {   // U5：提交前复核 O_EXCL 占位仍归本次零字节
        failLutPickSaveState(U("保存失败：没有可用文件名"), "reservation lost and no new free name");
        return;
    }
    if (m_lutPickInputStamp.isEmpty() || m_lutPickInputStamp != lutInputStamp(m_lutPickPath)) {
        failLutPickSaveState(U("图片已更改，请重新选择"), "finalize source changed");
        return;
    }
    const QString src = m_lutPickPath, dst = m_lutPickDst, tmp = m_lutPickPrepTmp;
    const int doneId = m_lutPickPrepId;
    const bool moved = safeReplaceFile(tmp, dst, true);   // 完整预执行文件同卷原子改名（不整份复制、不再次计算LUT）；旧目标仍由safeReplaceFile备份/回滚
    if (!moved) {
        GLOG(QString("LUTPICK save materialize FAILED tmp=%1 dst=%2").arg(tmp).arg(dst));
        failLutPickSaveState(U("保存失败，请重试"), "safeReplaceFile materialize failed");
        return;
    }
    m_lutPickPrepReady = false; m_lutPickPrepTmp.clear(); m_lutPickPrepLut.clear(); m_lutPickPrepPath.clear(); m_lutPickPrepId = 0;
    m_lutPickSaveId = doneId;
    GLOG(QString("LUTPICK prep materialized fast atomic move src=%1 dst=%2 id=%3").arg(src).arg(dst).arg(doneId));
    if (m_lutFromGallery) openSurface(SGallery);   // 既有保存完成逻辑要求已在素材库；从此返回单图并显示新成片
    onLutPickSaveDone(src, dst, true, doneId);
}

void PCamWindow::onLutPickPrepDone(const QString &src, const QString &dst, bool ok, int jobId)
{
    GLOG(QString("LUTPICK prep done id=%1 ok=%2 tmp=%3").arg(jobId).arg(ok ? 1 : 0).arg(dst));
    if (jobId != m_lutPickPrepId || src != m_lutPickPath || dst != m_lutPickPrepTmp) {
        GLOG(QString("LUTPICK prep STALE id=%1 cur=%2 (ignore; cancel/new prep owns temp path)").arg(jobId).arg(m_lutPickPrepId));
        // 2026-12-23 竞态：temp用固定<src>.pickprep；取消后新LUT已复用同一路径。取消已清旧temp，stale回调绝不能再remove(dst)，否则会误删新job的预执行结果。
        return;
    }
    if (!ok) {
        const QString failedLutPath = m_lutPickPrepPath;   // 2026-12-23 审查修复：清状态前记住失败的LUT路径，否则下方比较永远false、非保存态失败提示成死代码
        if (m_lutPickSaving) {
            failLutPickSaveState(U("LUT 处理失败，请重试"), "prep job failed while saving");   // U4/U5：停表/释放占位/解锁/恢复原LUT
            return;
        }
        m_lutPickPrepReady = false; m_lutPickPrepId = 0; m_lutPickPrepLut.clear(); m_lutPickPrepPath.clear(); m_lutPickPrepTmp.clear();
        removeLutPickPrepExactFiles(dst, jobId, true);   // U11：只清本次 job 的确定temp，不误伤新任务
        if (m_lutOn && m_lut.isValid() && m_lutPath == failedLutPath) { m_lutPickNote = U("LUT 处理失败，请重试"); if (m_lutPickNoteT) m_lutPickNoteT->start(5000); }
        m_lutWorker->setPriority(QThread::IdlePriority);
        GLOG("LUTPICK prep FAILED -> latest LUT not applied; save can retry");
        dirtyAll(); return;
    }
    m_lutPickPrepReady = true;
    if (!m_lutPickSaving) {
        if (m_lutOn && m_lut.isValid() && m_lutPath == m_lutPickPrepPath) { m_lutPickNote = U("LUT 已应用，可保存效果"); if (m_lutPickNoteT) m_lutPickNoteT->start(5000); }
        m_lutWorker->setPriority(QThread::IdlePriority);
        GLOG("LUTPICK prep ready (background full-size result; confirm will be fast)");
        dirtyAll();
    } else {
        m_lutWorker->setPriority(QThread::IdlePriority);   // job完成，降回Idle再做主线程改名/收尾
        finalizeLutPickPrepared();   // 已点保存且在等：结果就绪后立即落盘/离开
    }
}

// ================================================================ 右栏设置循环
void PCamWindow::flashCycle()
{
    static const int seq[4] = { 2, 1, 0, 8 };                       // 官方顺序：开/自动/关/去红眼
    int i = 0;
    for (int k = 0; k < 4; k++) if (seq[k] == m_flash) { i = k; break; }
    m_flash = seq[(i + 1) % 4];
    camSend(m_cam, CamEngine::CmdSetFlash, m_flash);
    saveSettings();
}

void PCamWindow::evCycle()
{
    QList<int> v = m_evStepsSnap;
    qSort(v.begin(), v.end(), qGreater<int>());      // 与官方 Tumbler 模型一样，用 Cxe 支持步降序
    if (v.isEmpty()) return;
    int i = v.indexOf(m_ev);
    m_ev = v[(qMax(0, i) + 1) % v.size()];
    camSend(m_cam, CamEngine::CmdSetEv, m_ev);
    saveSettings();
}

void PCamWindow::wbCycle()
{
    static const int seq[5] = { 1, 0, 2, 4, 8 };                    // 官方顺序：日光/自动/阴天/白炽灯/荧光灯
    int i = 0;
    for (int k = 0; k < 5; k++) if (seq[k] == m_wb) { i = k; break; }
    m_wb = seq[(i + 1) % 5];
    camSend(m_cam, CamEngine::CmdSetWb, m_wb);
    saveSettings();
}

void PCamWindow::isoCycle()
{
    QList<int> v = m_isoRatesSnap;
    { QList<int> r; for (int k = v.size() - 1; k >= 0; k--) r << v[k]; r << 0; v = r; }   // 官方顺序：ISO 倒序，自动在末尾
    if (v.size() < 2) return;
    int i = v.indexOf(m_iso);
    m_iso = v[(qMax(0, i) + 1) % v.size()];
    camSend(m_cam, CamEngine::CmdSetIso, m_iso);
    saveSettings();
}

void PCamWindow::ndCycle()
{
    static const int seq[3] = { 1, 0, 2 };                         // 官方顺序：关闭/自动/打开（808 物理 ND）
    static const int modes[3] = { 0x01, 0x02, 0x20 };
    int i = 0; for (int k = 0; k < 3; k++) if (seq[k] == m_nd) { i = k; break; }
    m_nd = seq[(i + 1) % 3];
    if (m_ndAvailSnap != 0 && m_camState == CamEngine::Ready) camSend(m_cam, CamEngine::CmdNdSet, modes[m_nd]);   // r122-N8：无 ND 不下发私有接口
    saveSettings();
}

// ================================================================ 素材库（E:/DCIM/Pcam 缩略图网格）
void PCamWindow::scanGallery()
{
    GalleryIndex *job=0;
    try {
        QStringList roots;
        roots << HP("E:/DCIM/Pcam");
        const QString cardRoot=m_sdDrive+QString(":/DCIM/Pcam");
        // The drive check uses the GUI's Symbian file server session.
        if (sdFreeBytes()>=0) roots << cardRoot;
        job=new GalleryIndex(roots,cardRoot,m_galReopenPath,m_galThumbs.keys());
        if (job && connect(job,SIGNAL(finished()),this,SLOT(onGalleryIndexDone()),Qt::QueuedConnection)) {
            m_galleryIndex=job;
            job->start(QThread::LowPriority);
            if (job->isRunning() || job->isFinished()) return;
        }
    } catch (...) {
        if (job && (job->isRunning() || job->isFinished())) return;
    }
    m_galleryIndex=0;
    delete job;
    onGalleryIndexDone();  // Failed to launch. No finished() will follow.
}

void PCamWindow::onGalleryIndexDone()
{
    GalleryIndex *job=m_galleryIndex;
    if (job && (job->isRunning() || !job->wait(0))) {
        QTimer::singleShot(10,this,SLOT(onGalleryIndexDone()));
        return;
    }
    m_galleryIndex=0;
    const bool current=m_fg && m_surf==SGallery && m_galScanPending;
    if (!current || (job && (job->cancelled() || job->reopen!=m_galReopenPath))) {
        delete job;
        if (current) finishGalleryOpen();
        return;
    }
    m_galScanPending=false;
    m_galPendingDel.clear();
    m_galBad.clear(); m_galFullBad.clear();
    // Never turn an old grid tap into a selection on a new row. Keep drags and back.
    if (m_gridGesture.sources && !m_gridGesture.drag && m_gridGesture.down.y()>=46)
        m_gridGesture.cancelled=true;
    if (m_gridGesture.pending) {
        m_gridGesture.pending=false;
        m_listTapTimer->stop();
    }
    if (job && job->ok) {
        m_galFiles=job->files;
        for (QHash<QString,QImage>::iterator it=m_galThumbs.begin(); it!=m_galThumbs.end(); ) {
            const QString st=job->stamps.value(it.key());
            if (st.isEmpty() || m_galThumbStamps.value(it.key())!=st) {
                m_galThumbStamps.remove(it.key());
                it=m_galThumbs.erase(it);
            } else ++it;
        }
        // N8: no persistent thumbnail sweep.
        GLOG(QString("GAL scan files=%1 unique=%2 pendingDel=%3 async=1")
             .arg(job->count).arg(m_galFiles.size()).arg(m_galPendingDel.size()));
    } else {
        m_galFiles.clear();
        GLOG("GAL scan failed to launch or complete");
        setMsg(U("可用内存不足，请关闭其他程序或换小图"));
    }
    delete job;
    m_galScroll=qBound(0,m_galScroll,GalleryLayout(portrait()).limit(m_galFiles.size()));
    m_galView=-1;
    m_galFull=QImage(); m_galFullIdx=-1;
    if (!m_galReopenPath.isEmpty()) {
        m_galView=m_galFiles.indexOf(m_galReopenPath);
        GLOG(QString("GAL reopen single target=%1 -> idx=%2").arg(m_galReopenPath).arg(m_galView));
        m_galReopenPath.clear();
    }
    m_galDecIdx=0;
    m_galT->start();
    if (m_galView>=0) onGalTick();
    dirtyAll();
}

// 退页首帧已画出来后再刷新最新照片缩略图；扫描/解码都不再阻塞换页。
void PCamWindow::refreshRailLatest()
{
    m_railLatestRefreshPending = false;
    if (!m_fg || m_surf != SMain) return;   // 还在别的页：保留 needScan，下次主界面构建再试
    QString lp;
    if (!m_railLatestHint.isEmpty() && QFileInfo(m_railLatestHint).isFile()) lp = m_railLatestHint;   // 正常/冲洗返回：O(1) 已知最新，不做目录扫描
    else { lp = latestShotPath(); m_railLatestHint = lp; }   // 启动首次/删除/异常回退才扫描两盘
    if (lp.isEmpty()) {
        m_railLatestPath.clear(); m_railLatestMtime = -1; m_railLatestThumb = QImage();
        m_railLatestNeedScan = false; m_railDirty = true; if (!m_optTrans && !m_adjOpen) update(QRect(480, 0, 160, 360));
        return;
    }
    const QFileInfo lfi(lp); const qint64 lmt = lfi.lastModified().toMSecsSinceEpoch();
    if (lp == m_railLatestPath && lmt == m_railLatestMtime && !m_railLatestThumb.isNull()) {
        m_railLatestNeedScan = false; m_railDirty = true; if (!m_optTrans && !m_adjOpen) update(QRect(480, 0, 160, 360));
        return;
    }
    if (m_railDec) {   // 已有后台解码：同目标就等；不同目标协作停止旧解码，完成回调里再重新排
        if (m_railDec->path() == lp && m_railLatestWantMtime == lmt) return;
        m_railDec->requestStop(); m_railLatestNeedScan = false; return; // completion rechecks latest hint
    }
    // 2026-12-23：返回取景器时，主线程同步 decode最新成片做64x64 rail 曾卡2.65–3.32s（BOOST gap=2822/2649/3327，RAIL log后才回帧）。
    // 改为GalDec后台低优先级缩放解码；返回时先保持旧rail缩略图，完成后只小范围update，不再拖累VF/AF。
    m_railLatestWantPath = lp; m_railLatestWantMtime = lmt;
    m_railLatestNeedScan=false;
    const QString key=railThumbCachePathFor(lp);
    if (!key.isEmpty())
        m_railDec=GalDec::launch(lp,-1,QSize(128,128),true,QThread::NormalPriority,
                                GalDec::Rail,key,this,SLOT(onRailDecDone()));
    if (!m_railDec) {
        // Try once through the regular redraw path after resources return.
        m_railLatestNeedScan=true; m_railLatestRefreshPending=true;
        QTimer::singleShot(800,this,SLOT(refreshRailLatest()));
        return;
    }
    GLOG(QString("RAIL latest thumb decode start (async) %1").arg(lp));
}

void PCamWindow::onRailDecDone()
{
    if (!m_railDec) return;
    if (m_railDec->isRunning()) { QTimer::singleShot(10,this,SLOT(onRailDecDone())); return; }
    const QImage im = m_railDec->result();
    const QString p = m_railDec->path();
    const bool stopped = m_railDec->wasStopped();
    const QString wantP = m_railLatestWantPath; const qint64 wantMt = m_railLatestWantMtime;
    delete m_railDec; m_railDec = 0;
    const QFileInfo fi(p);
    // 解码中若新成片或缓存命中已更换入口目标，旧结果走下方重新解析。
    if (!stopped && p == wantP && p == m_railLatestHint && fi.isFile() && fi.lastModified().toMSecsSinceEpoch() == wantMt) {
        const QImage sq=im;
        m_railLatestPath = p; m_railLatestMtime = wantMt; m_railLatestThumb = sq;
        m_railLatestNeedScan = false; m_railDirty = true;
        // 缓存仍照常更新。其他页面或转场中不插入右侧条带刷新，回到取景页由 m_railDirty 重建。
        if (m_fg && m_surf == SMain && !m_optTrans && !m_adjOpen) update(QRect(480, 0, 160, 360));
        GLOG(QString("RAIL latest thumb async done %1 -> %2x%3").arg(p).arg(sq.width()).arg(sq.height()));
        return;
    }
    m_railLatestNeedScan = true;   // 取消/目标变化/文件消失：由refresh重新解析最新或回退
    if (m_fg && m_surf == SMain) QTimer::singleShot(0, this, SLOT(refreshRailLatest()));
}

// 图库页已先上屏（openSurface）→ 这时才做真正的目录扫描/暂停取景器/启动缩略图解码。
void PCamWindow::finishGalleryOpen()
{
    if (!m_fg || m_surf!=SGallery || !m_galScanPending || m_galleryIndex) return;
    camSend(m_cam, CamEngine::CmdSetVfPaused, true);
    scanGallery();
}

// 素材库缩略图后台解码 + 全屏大图异步解码轮询（页面无取景器重绘，不能用每帧解码驱动）
void PCamWindow::onTnmPixmapReady(QPixmap pm, void *clientData, int requestId, int error)
{
    onTnmImageReady(pm.toImage(), clientData, requestId, error);
}
void PCamWindow::onTnmImageReady(QImage im, void *clientData, int requestId, int error)
{
    if (!m_tnmWaiting || requestId != m_tnmReqId) return;
    m_tnmWaiting = false; m_tnmReqId = -1;
    bool ok = (error == 0 && !im.isNull() && m_galView >= 0 && m_galView == m_tnmReqView && m_galView < m_galFiles.size() && m_galFiles[m_galView] == m_tnmReqPath);   // 2026-12-24 P1
    if (ok) { const QSize ts = galleryHiTargetFor(m_galFiles[m_galView], 2, GalleryLayout(portrait()).fit()); if (!ts.isValid() || im.width() < ts.width() * 4 / 5 || im.height() < ts.height() * 4 / 5) ok = false; }   // TNM低清不当final
    if (ok) {
        const QString stamp=m_galFullStamps.value(m_galView);
        ok=!stamp.isEmpty() && stamp==galThumbCachePathFor(m_tnmReqPath);
        if (ok) m_galHiStamp=stamp;
    }
    m_tnmReqPath.clear();
    if (ok) {
        m_galHi = im; m_galHiIdx = m_galView; m_galHiFinal = true; m_galHiRefinePending = true; m_galHiMult = 2;
        GLOG(QString("GAL TNM hit idx=%1 %2x%3 (system thumbnail; zoom -> refine)").arg(m_galView).arg(im.width()).arg(im.height()));
        dirtyAll();
    } else {
        GLOG(QString("GAL TNM miss idx=%1 err=%2 null=%3").arg(m_tnmReqView).arg(error).arg(im.isNull() ? 1 : 0));
        onGalTick();   // 立即回退自建缓存/原生解码
    }
}
// 方向切换不重扫、不改文件顺序。沿用同一照片和通用底图，撤销原方向的在途高清并重新适配视口。
void PCamWindow::resetGalleryOrientation(bool wasPortrait)
{
    m_gridGesture=GridGesture(); m_gridPointer=GridPointer();
    if (m_surf != SGallery || wasPortrait == portrait()) return;
    const GalleryLayout oldLayout(wasPortrait), next(portrait());
    const int first = oldLayout.row(m_galScroll) * oldLayout.cols;
    const int anchor = (m_galView >= 0) ? m_galView : first;
    m_galScroll = qBound(0, (anchor / next.cols) * next.stepY, next.limit(m_galFiles.size()));
    m_galProbe=GalleryProbe();
    m_galLastScrollMs = 0; m_scroll0 = m_galScroll; s_galTapT = 0;
#ifdef Q_OS_SYMBIAN
    m_gridDelivery=GridDelivery();
#endif
    if (m_kinSurf == 3) {
        if (m_kinT) m_kinT->stop();
        m_kinSurf = 0; m_kinSpeed = 0; m_kinAcc = 0;
    }
    if (m_galZoomAnimT) m_galZoomAnimT->stop();
    if (m_galHiDec) m_galHiDec->requestStop();
    if (m_tnmWaiting && m_tnm && m_tnmReqId >= 0) m_tnm->cancelRequest(m_tnmReqId);
    m_tnmWaiting = false; m_tnmReqId = -1; m_tnmReqView = -1; m_tnmReqPath.clear();
    m_galZoom = m_galZoom0 = 1; m_galZoomIdx = -1; m_galFitW = m_galFitH = 0;
    m_galPan = m_galPanAtTouch = QPointF(); m_galPinching = m_galFling = false;
    m_galPinchVel = 0; m_galPinchPrevT = 0; m_galFlingVX = m_galFlingVY = 0;
    m_galReanchor = m_galPinchTail = false; m_galPinchId0 = m_galPinchId1 = -1;
    m_galFitPreview.clear(); m_galHi = QImage(); m_galHiIdx = -1; m_galHiFinal = false;
    m_galHiRefinePending = m_galHiRefining = false; m_galHiMult = 0; m_galHiRetryMs = 0;
    if (m_galT) m_galT->setInterval(50);
    update();
}

void PCamWindow::onGalZoomAnim()
{
    if (!m_galZoomAnimT || !m_galZoomAnimT->isActive()) return;
    if (!m_fg || m_surf != SGallery || m_galView < 0 || m_galPinching || m_touchScr) { m_galZoomAnimT->stop(); return; }
    qreal t = m_galZoomAnimDur > 0 ? (qreal)m_galZoomAnimClock.elapsed() / (qreal)m_galZoomAnimDur : 1.0;
    if (t >= 1.0) { t = 1.0; m_galZoom = m_galZoomAnimTo; m_galPan = m_galZoomAnimPanTo; m_galZoomAnimT->stop(); if (m_galZoom <= 1.01) { m_galPan = QPointF(); if (m_galHiDec && m_galHiRefining) m_galHiDec->requestStop(); m_galHiRefinePending = false; } }
    else {
        const qreal e = zoomAnimProgress(t, m_galZoomAnimFrom, m_galZoomAnimTo, m_galZoomAnimDur);
        m_galZoom = m_galZoomAnimFrom + (m_galZoomAnimTo - m_galZoomAnimFrom) * e;
        m_galPan = m_galZoomAnimPanFrom + (m_galZoomAnimPanTo - m_galZoomAnimPanFrom) * e;
        const QRect gva = galViewArea(m_galZoom, portrait());
        qreal mx = 0, my = 0;
        galPanMax(m_galFitW * m_galZoom, m_galFitH * m_galZoom, gva, &mx, &my, m_galZoom);
        m_galPan.setX(qBound(-mx, mx, m_galPan.x())); m_galPan.setY(qBound(-my, my, m_galPan.y()));
    }
    m_galZoomIdx = m_galView;
    update();   // 动画帧只重绘看图页；不做dirtyAll（避免无谓缓存失效/额外整屏负载）
}

#ifdef Q_OS_SYMBIAN
class GalAknPhysObs : public MAknPhysicsObserver {
public:
    GalAknPhysObs(PCamWindow *o) : m_o(o) {}
    void ViewPositionChanged(const TPoint& aNewPosition, TBool aDrawNow, TUint aFlags) { m_o->galPhysPosChanged(aNewPosition, aDrawNow, aFlags); }
    void PhysicEmulationEnded() { m_o->galPhysEnded(); }
    TPoint ViewPosition() const { return m_o->galPhysPos(); }
private:
    PCamWindow *m_o;
};
void PCamWindow::galPhysPosChanged(const TPoint& aNewPosition, TBool aDrawNow, TUint /*aFlags*/)
{
    if (m_galPinching || m_touchScr) return;   // 手势/拖动中由手指接管，物理不覆盖
    m_galPan = QPointF(aNewPosition.iX, aNewPosition.iY);
    const QRect gva = galViewArea(m_galZoom, portrait());
    qreal mx = 0, my = 0; galPanMax(m_galFitW * m_galZoom, m_galFitH * m_galZoom, gva, &mx, &my, m_galZoom);
    m_galPan.setX(qBound(-mx, mx, m_galPan.x())); m_galPan.setY(qBound(-my, my, m_galPan.y()));
    if (aDrawNow) update(gva);
}
void PCamWindow::galPhysEnded() { GLOG("GAL aknphysics ended"); }
TPoint PCamWindow::galPhysPos() const { return TPoint((TInt)m_galPan.x(), (TInt)m_galPan.y()); }
#endif

bool PCamWindow::galFitPreviewReady() const
{
    return !m_galFitPreview.image.isNull() && m_galFitPreview.index == m_galView &&
        m_galView >= 0 && m_galView < m_galFiles.size() && m_galZoomIdx == m_galView &&
        m_galHiIdx == m_galView && m_galFitPreview.path == m_galFiles.at(m_galView);
}

void PCamWindow::keepGalFitPreview()
{
    if (m_galHiPrevMult != 2) return;   // 4×→10× 仍保留最初的 2×
    m_galFitPreview.clear();
    if (m_galView < 0 || m_galView >= m_galFiles.size() || m_galZoomIdx != m_galView ||
        m_galHiIdx != m_galView || !m_galHiFinal || m_galHi.isNull() || m_galHi.byteCount() > 4 * 1024 * 1024) return;
    m_galFitPreview.index = m_galView;
    m_galFitPreview.path = m_galFiles.at(m_galView);
    m_galFitPreview.image = m_galHi;   // Qt 隐式共享，只留一张
}

void PCamWindow::releaseGalZoomHi()
{
    if (galFitPreviewReady()) {
        m_galHi = m_galFitPreview.image; m_galHiIdx = m_galView;
        m_galHiFinal = true; m_galHiMult = 2;
    } else {
        m_galHi = QImage(); m_galHiIdx = -1; m_galHiFinal = false; m_galHiMult = 0;
    }
    m_galFitPreview.clear();
    m_galHiRefinePending = false; m_galHiRetryMs = 0;
}

bool PCamWindow::deleteGalleryCurrent(const QString &dpath, const QString &stamp, bool deferred)
{
    if (!m_fg || m_surf!=SGallery || m_lutPickGallery || m_lutPickSaving ||
        dpath.isEmpty() || m_galView<0 || m_galView>=m_galFiles.size() || m_galFiles.at(m_galView)!=dpath)
        return false;
    // A missing entry is already gone. Never remove a replacement at the same path.
    if (stamp.isEmpty() || (deferred && (!m_galDeleteClock.isValid() || m_galDeleteClock.elapsed()>=5000))) return false;
    const QString current=galThumbCachePathFor(dpath);
    if (current.isEmpty()) {
        if (!confirmedMissing(dpath)) return false;
    } else if (current!=stamp || !removeFileChecked(dpath,"GAL delete")) return false;

    if (m_tnmWaiting && m_tnm && m_tnmReqId>=0) m_tnm->cancelRequest(m_tnmReqId);
    m_tnmWaiting=false; m_tnmReqId=m_tnmReqView=-1; m_tnmReqPath.clear();
    if (m_galZoomAnimT) m_galZoomAnimT->stop();
    if (m_galHiDec) m_galHiDec->requestStop();
    m_galThumbs.remove(dpath); m_galThumbStamps.remove(dpath);
    galThumbCacheRemove(stamp);
    // N8 sweeps obsolete cache versions on the next scanGallery().
    clearGalleryCards();
    m_railLatestNeedScan=true;
    if (m_railLatestHint==dpath) {
        m_railLatestHint=QFileInfo(m_railLatestPrevHint).isFile() ? m_railLatestPrevHint : QString();
        m_railLatestPrevHint.clear();
    }
    if (m_railLatestPrevHint==dpath) m_railLatestPrevHint.clear();
    m_galBad.clear(); m_galFullBad.clear();
    m_galFullCache.clear(); m_galFullStamps.clear();
    m_galPaintedStamp.clear(); m_galPressStamp.clear(); m_galHiStamp.clear(); m_galFailedStamp.clear();
    m_galFull=QImage(); m_galFullIdx=-1; m_galFullPath.clear();
    m_galDecIdx=0; m_galFullBusy=(m_galDec!=0 && !m_galDec->isFinished());
    m_galFiles.removeAt(m_galView);
    m_galRemoved.start();
    if (m_galFiles.isEmpty()) m_galView=-1;
    else if (m_galView>=m_galFiles.size()) m_galView=m_galFiles.size()-1;
    m_galScroll=qBound(0,m_galScroll,GalleryLayout(portrait()).limit(m_galFiles.size()));
    m_galZoomIdx=-1; m_galZoom=1.0; m_galPan=QPointF(); m_galPinching=m_galFling=false;
    m_galFitW=m_galFitH=0; m_galFitPreview.clear(); m_galHi=QImage(); m_galHiIdx=-1;
    m_galHiFinal=m_galHiRefinePending=m_galHiRefining=false; m_galHiMult=m_galHiRetryMs=0;
    if (deferred) { m_msg.clear(); if (m_msgT) m_msgT->stop(); }
    GLOG(QString("GAL delete OK deferred=%1 ms=%2 left=%3").arg(int(deferred))
         .arg(m_galDeleteClock.elapsed()).arg(m_galFiles.size()));
    dirtyAll();
    return true;
}

void PCamWindow::onGalTick()
{
    if (m_galScanPending && m_surf==SGallery) return; // never dispatch old rows while indexing
    if (m_fg && m_surf==SGallery && m_galView<0) expireGridStroke();
    if (!m_galFling && m_galT && m_galT->interval() != 50) m_galT->setInterval(50);
    // 审计修复：自管惯性平移（触屏抬手后按速度衰减，始终按当前 zoom 的对称 pan 范围钳制，底部/顶部都能滚到）
    if (m_galFling && m_fg && m_surf == SGallery && m_galView >= 0 && !m_touchScr && !m_galPinching && !(m_galZoomAnimT && m_galZoomAnimT->isActive())) {
        const qint64 fnow = QDateTime::currentMSecsSinceEpoch(); qint64 fdt = fnow - m_galFlingT; m_galFlingT = fnow; if (fdt < 0) fdt = 0; if (fdt > 60) fdt = 60;
        if (fdt > 0) {
            m_galPan += QPointF(m_galFlingVX * fdt, m_galFlingVY * fdt);
            const QRect gva = galViewArea(m_galZoom, portrait());
            qreal mx = 0, my = 0; galPanMax(m_galFitW * m_galZoom, m_galFitH * m_galZoom, gva, &mx, &my, m_galZoom);
            if (m_galPan.x() < -mx) { m_galPan.setX(-mx); m_galFlingVX = 0; } else if (m_galPan.x() > mx) { m_galPan.setX(mx); m_galFlingVX = 0; }
            if (m_galPan.y() < -my) { m_galPan.setY(-my); m_galFlingVY = 0; } else if (m_galPan.y() > my) { m_galPan.setY(my); m_galFlingVY = 0; }
            const qreal decay = fdt >= 32 ? 0.82 : (fdt >= 16 ? 0.88 : 0.94);
            m_galFlingVX *= decay; m_galFlingVY *= decay;
            if (qAbs(m_galFlingVX) < 0.02) m_galFlingVX = 0;
            if (qAbs(m_galFlingVY) < 0.02) m_galFlingVY = 0;
            if (m_galFlingVX == 0 && m_galFlingVY == 0) { m_galFling = false; if (m_galT && m_galT->interval() != 50) m_galT->setInterval(50); }
            update(gva);
        }
    }
    // 审计修复：从 >4× refine 回到 1× 后释放 fit×8/10 高清大图（最高约 24–40MB），下次再放大按需重解；quick fit×2 保留
    const bool galMoving = m_galView >= 0 && (m_galPinching || m_touchScr || m_galFling ||
        (m_galZoomAnimT && m_galZoomAnimT->isActive()));
    if (m_galView >= 0 && m_galZoom <= 1.01 && !galMoving && m_galHiMult >= 8 && !m_galHiRefining) {
        releaseGalZoomHi();
        GLOG("GAL hi refine image released at 1x zoom");
    }
    // 2026-12-24 P1：TNM pending统一清理：切图/失效视图/失前台一律取消并重置，不能被缓存条件或后台早退绕过
    { const bool keep = m_fg && m_surf == SGallery && m_galView >= 0 && m_galView < m_galFiles.size() && m_galView == m_tnmReqView && m_galFiles[m_galView] == m_tnmReqPath;
      if (!m_fg && m_galZoomAnimT) m_galZoomAnimT->stop();   // 2026-12-24 P2：后台不跑缩放动画
      if (m_tnmWaiting && !keep) { if (m_tnm && m_tnmReqId >= 0) m_tnm->cancelRequest(m_tnmReqId); m_tnmWaiting = false; m_tnmReqId = -1; m_tnmReqView = -1; m_tnmReqPath.clear(); }
      if (m_tnmWaiting && m_tnmReqId >= 0 && m_tnmReqMs > 0 && QDateTime::currentMSecsSinceEpoch() - m_tnmReqMs > 300) { if (m_tnm) m_tnm->cancelRequest(m_tnmReqId); m_tnmWaiting = false; m_tnmReqId = -1; GLOG("GAL TNM timeout(global) -> fallback decode/cache"); } }
    // 仅等本次解码协作停止。超时、换图、文件改变、删除失败均不再排队。
    QString galKeepPath;
    if (m_fg && m_surf == SGallery && m_galView >= 0 && m_galView < m_galFiles.size()) galKeepPath = m_galFiles[m_galView];
    for (int i = m_galPendingDel.size() - 1; i >= 0; i--) {
        const QString dp = m_galPendingDel[i];
        const bool active = galKeepPath == dp && !m_lutPickGallery && !m_lutPickSaving
                         && m_galDeleteClock.isValid() && m_galDeleteClock.elapsed() < 5000;
        if (active && ((m_galDec && m_galDec->path() == dp && !m_galDec->isFinished())
            || (m_galHiDec && m_galHiDec->path() == dp && !m_galHiDec->isFinished())
            || (m_thumbDec && m_thumbDec->path() == dp && !m_thumbDec->isFinished())
            || (m_railDec && m_railDec->path() == dp && !m_railDec->isFinished())
            || (m_lutPickHiDec && m_lutPickHiDec->path() == dp && !m_lutPickHiDec->isFinished())))
            return;   // 不启动新的同图解码，下一次 tick 再看
        m_galPendingDel.removeAt(i);
        if (!active || !deleteGalleryCurrent(dp,m_galDeleteStamp,true)) {
            GLOG(QString("GAL pending delete aborted, no retry %1").arg(dp));
            if (m_fg && m_surf==SGallery) { setMsg(U("删除失败，请稍后重试")); dirtyAll(); }
        }
        m_galDeleteStamp.clear();
    }
    if (!m_fg || m_surf != SGallery) {
        if (!m_fg) { m_galT->stop(); return; }   // 后台不轮询
        if (m_tnmWaiting && m_tnm && m_tnmReqId >= 0) m_tnm->cancelRequest(m_tnmReqId);
        m_tnmWaiting = false; m_tnmReqId = -1; m_tnmReqView = -1; if (m_galZoomAnimT) m_galZoomAnimT->stop();
        // v43：已离开素材库但还有在跑的解码线程 → 只做结束回收，结束后删对象并释放 m_img，再停 timer。
        bool pending = false;
        if (m_galHiDec) { if (m_galHiDec->isFinished()) { delete m_galHiDec; m_galHiDec = 0; } else pending = true; }
        if (m_galDec) { if (m_galDec->isFinished()) { delete m_galDec; m_galDec = 0; m_galFullBusy = false; } else pending = true; }
        if (m_thumbDec) { if (m_thumbDec->isFinished()) { delete m_thumbDec; m_thumbDec = 0; } else pending = true; }
        if (!pending) m_galT->stop();
        return;
    }
    if (m_galRemoved.isValid() && !deleteCooling()) {
        m_galRemoved.invalidate();
        dirtyAll();
    }
    if (m_galView >= 0 && m_galZoom > 1.01 && m_galDec && m_galDec->index() != m_galView) m_galDec->requestStop();   // 2026-12-25：放大查看时取消任何邻图解码，当前图优先
    if (m_galZoomAnimT && m_galZoomAnimT->isActive() && m_galZoomIdx != m_galView) m_galZoomAnimT->stop();   // 2026-12-25：切图停旧缩放动画
    const bool galBusy = galMoving || m_touchScr || m_drag || (m_kinSurf == 3 && m_kinT->isActive());   // 2026-12-25：滚动活跃期不做同步磁盘缩略缓存IO
    // Like Gallery, stop stale work cooperatively. Keep one row behind so small reversals stay warm.
    const GalleryLayout gridLayout(portrait());
    const int cur=gridLayout.row(m_galScroll);
    const int first=qMax(0,cur-1)*gridLayout.cols;
    const int end = qMin(m_galFiles.size(), (cur + gridLayout.ahead()) * gridLayout.cols);
    if (m_galView<0 && !m_galBad.isEmpty()) {
        QMutableSetIterator<int> bad(m_galBad);
        while (bad.hasNext()) {
            const int index=bad.next();
            if (index<first || index>=end) bad.remove();
        }
    }
    if (m_galView<0 && m_thumbDec && !m_thumbDec->isFinished() && m_thumbDec->index()>=0) {
        const int i=m_thumbDec->index();
        if (i<first || i>=end || m_thumbDec->path()!=m_galFiles[i]) m_thumbDec->requestStop();
    }
    // 1) 缩略图：后台线程一次解一张（GUI 永不阻塞，点击即时响应）
    if (m_galView >= 0 && m_thumbDec && !m_thumbDec->isFinished()) m_thumbDec->requestStop();   // 2026-12-23：单图查看期间不再继续缩略图渲染
    if (m_thumbDec && m_thumbDec->isFinished()) {
        const QImage im = m_thumbDec->result();
        const QString p = m_thumbDec->path();
        const int idx = m_thumbDec->index();
        const bool tstop = m_thumbDec->wasStopped();
        const QString stamp = m_thumbDec->thumbStamp();
        delete m_thumbDec;
        m_thumbDec = 0;
        if (!tstop && idx >= 0 && idx < m_galFiles.size() && p == m_galFiles[idx]) {
            if (!im.isNull()) { m_galThumbs.insert(p, im); m_galThumbStamps.insert(p, stamp); }
            else m_galBad.insert(idx);
            // 缓存上限 12 张（640×480≈1.2MB/张，约15MB；原生异常大图由 GalDec 限额）：超出淘汰距当前视口最远的；2026-12-23 路径key
            while (m_galThumbs.size() > 12) {
                QString far; int farD = -1;
                for (QHash<QString, QImage>::const_iterator it = m_galThumbs.constBegin(); it != m_galThumbs.constEnd(); ++it) {
                    const int ix = m_galFiles.indexOf(it.key());
                    if (ix < 0) { far = it.key(); break; }
                    const int d = gridLayout.rank(ix, cur);
                    if (d > farD) { farD = d; far = it.key(); }
                }
                if (far.isEmpty()) break;
                m_galThumbs.remove(far); m_galThumbStamps.remove(far);
            }
            // 仅网格沿用列表脏区。单图只在本张缩略图用作首张占位时重绘整页，取消或邻图回执不切开当前画面。
            if (m_galView < 0) {
                const QRect changed=gridLayout.cell(idx,m_galScroll).intersected(gridLayout.grid());
                if (!changed.isEmpty()) update(galBusy ? gridLayout.grid() : changed);
            }
            else if (idx == m_galView && !im.isNull() && !m_galFullBad.contains(idx) &&
                     !m_galFullCache.contains(idx) && !(m_galFullIdx == idx && !m_galFull.isNull()) &&
                     !(m_galHiIdx == idx && !m_galHi.isNull())) update();
        }
    }
    // Do not spin up more JPEG workers for rows that a fast fling will immediately leave.
    // Keep completed results; slow drags, stationary fingers and settled views can still fill.
#ifdef PCAM_TARGET_N8
    const int thumbFastSpeed=14;
#else
    const int thumbFastSpeed=20;
#endif
    const bool rising=m_gridGesture.sources && m_touchClk.elapsed()<96;
    // Reserve the gap between quick flicks for input. Once the viewport
    // stops changing, repeated short contacts must not starve visible tiles.
    const qint64 gridNow=QDateTime::currentMSecsSinceEpoch();
    const qint64 sinceMove=m_galLastScrollMs ? gridNow-m_galLastScrollMs : -1;
    const qint64 afterBurst=m_gridGesture.burstRelease ? gridNow-m_gridGesture.burstRelease : -1;
    const bool yieldThumb=m_galView<0 && (rising || m_gridGesture.pending ||
        (afterBurst>=0 && afterBurst<240 && sinceMove<500) ||
        (m_drag && sinceMove>=0 && sinceMove<54) ||
        (m_kinSurf==3 && m_kinT->isActive() && qAbs(m_kinSpeed)>=thumbFastSpeed));
    if (!m_thumbDec && m_galView < 0 && !yieldThumb) {
        // 可见图优先。横屏每行 3 张、竖屏每行 2 张，窗口至多 12 张。
        int target=-1, bestD=0x7fffffff;
        for (int i=first;i<end;++i) {
            if (m_galThumbs.contains(m_galFiles[i]) || m_galBad.contains(i)) continue;
            const bool visible=gridLayout.cell(i,m_galScroll).intersects(gridLayout.grid());
            if (galBusy && !visible) continue;
            const int d=gridLayout.rank(i,cur)+(visible?0:16);
            if (d<bestD) { bestD=d; target=i; }
        }
        if (target >= 0) {
            const QString tp = m_galFiles[target];
            if (!m_thumbRetry.isValid() || m_thumbRetry.elapsed()>=500) {
                m_thumbDec=GalDec::launch(tp,target,QSize(640,480),true,QThread::LowPriority,GalDec::Grid);
                if (!m_thumbDec) m_thumbRetry.start();
            }
        }
    }
    // 2) 全屏大图：解码完成上屏 + 空闲时预解码相邻图（左右箭头瞬时切换，不出现「加载中」）
    if (m_galDec && m_galDec->isFinished()) {
        const QImage im = m_galDec->result();
        const QString p = m_galDec->path();
        const int idx = m_galDec->index();
        const bool gstop = m_galDec->wasStopped();   // v46：取消后的空结果不能当坏图
        const QString stamp=m_galDec->thumbStamp();
        delete m_galDec;
        m_galDec = 0;
        m_galFullBusy = false;
        if (!gstop && !im.isNull() && idx >= 0 && idx < m_galFiles.size() && p == m_galFiles[idx]) {
            m_galFullStamps.insert(idx,stamp);
            m_galFullCache.insert(idx,im);
            if (m_galFullCache.size() > 4) {                    // 最多 4 张，淘汰离当前最远的
                int far = -1, farD = -1;
                foreach (int k, m_galFullCache.keys()) {
                    const int d = qAbs(k - m_galView);
                    if (d > farD) { farD = d; far = k; }
                }
                if (far >= 0) { m_galFullCache.remove(far); m_galFullStamps.remove(far); }
            }
            if (m_galView >= 0 && idx == m_galView) { m_galFull = im; m_galFullIdx = m_galView; }
            GLOG(QString("GAL full ready idx=%1 %2x%3").arg(idx).arg(im.width()).arg(im.height()));
        }
        if (!gstop && im.isNull() && idx >= 0 && idx < m_galFiles.size() && p == m_galFiles[idx]) {
            if (idx==m_galView) m_galFailedStamp=stamp;
            m_galFullBad.insert(idx);   // v38：坏图/临时读失败不再每50ms无限重试、饿死邻图预取
            GLOG(QString("GAL full bad idx=%1").arg(idx));
        }
        dirtyAll();
    }
    if (!m_galFullBusy && !m_galDec && m_galView >= 0 && (!m_fullRetry.isValid() || m_fullRetry.elapsed()>=500)) {   // v36：完成后同一次 tick 立即接着预取，不再空等下一拍
        int target = -1;
        if (m_galFullIdx != m_galView && !m_galFullCache.contains(m_galView) && !m_galFullBad.contains(m_galView)) target = m_galView;   // 当前图优先
        // 2026-12-25：单张查看=当前图优先，彻底不做邻图预取；当前Hi预载/放大refine不被邻图Normal解码抢CPU
        if (target >= 0) {
            m_galFullPath = m_galFiles[target];
            // 2026-12-25：点开单图直接用内存已有缩略图放大到fit尺寸当基础图（0解码、立即显示），不再跑耗时1.8-3s的GalDec 600×260；
            // 随后同tick由Hi预载块启动已缩到fit×4的Hi（约1-1.9MP）后台替换清晰图。
            m_galFullBusy = true; m_galFullDecIdx = target;   // 2026-12-24：恢复快速解码底座（600×260 q49），不用缩略图放大顶糊图
            GLOG(QString("GAL full decode start idx=%1 cache=%2 (fast 640x640 base)").arg(target).arg(m_galFullCache.size()));
            m_galDec=GalDec::launch(m_galFullPath,m_galFullDecIdx,QSize(640,640),true,QThread::InheritPriority);
            if (!m_galDec) { m_galFullBusy=false; m_fullRetry.start(); }
        }
    }
    // Cache misses are not work for every 50 ms timer tick. Keep the first lookup
    // while quick full is still running, then probe again on its completion.
    GalleryProbe &probe=m_galProbe;
    const bool currentView=m_galView>=0 && m_galView<m_galFiles.size() && m_galZoomIdx==m_galView;
    const QSize viewport=GalleryLayout(portrait()).fit();
    if (!currentView || probe.index!=m_galView || probe.viewport!=viewport ||
        probe.path!=m_galFiles.at(m_galView)) {
        if (probe.index!=-1) probe=GalleryProbe();
        if (currentView) {
            probe.index=m_galView;
            probe.path=m_galFiles.at(m_galView);
            probe.viewport=viewport;
        }
    }
    const bool needPreview=currentView && !galMoving && !m_galHiDec && m_galHiIdx!=m_galView;
    const bool baseReady=currentView && (m_galFullIdx==m_galView || m_galFullCache.contains(m_galView));
    const int pass=baseReady ? 2 : 1;
    if (needPreview && m_tnmWaiting && m_galZoom>1.01) {
        if (m_tnm && m_tnmReqId>=0) m_tnm->cancelRequest(m_tnmReqId);
        m_tnmWaiting=false; m_tnmReqId=-1;
    }
    if (needPreview && !m_tnmWaiting && probe.pass<pass) {
        probe.pass=pass;
        const QString pc=galPreviewCachePathFor(probe.path,QSize(1,1));
        const bool cached=!pc.isEmpty() && QFile::exists(pc);
        if (cached || baseReady) probe.target=galleryHiTargetFor(probe.path,2,viewport);
        const QSize qs=probe.target;
        // Only the completed original-file decoder writes both full entries. Check
        // actual oriented pixels: the native DCT reduction may undershoot 640.
        const bool reuse=baseReady && !qs.isEmpty() && !m_galFullBusy &&
            m_galFullIdx==m_galView && m_galFullPath==probe.path && !m_galFull.isNull() &&
            m_galFullCache.value(m_galView).cacheKey()==m_galFull.cacheKey() &&
            m_galFull.width()>=qs.width() && m_galFull.height()>=qs.height() &&
            qAbs(qreal(m_galFull.width())/qs.width()-qreal(m_galFull.height())/qs.height())<=0.03;
        if (reuse) {
            m_galHi=m_galFull; m_galHiStamp=m_galFullStamps.value(m_galView); m_galHiIdx=m_galView; m_galHiFinal=true;
            m_galHiRefinePending=true; m_galHiMult=2;
            dirtyAll();
        } else if (cached && !qs.isEmpty() && !m_lutPickSaving && !m_galPinching &&
                   (!m_detailRetry.isValid() || m_detailRetry.elapsed()>=500)) {
            // Borrow the existing detail slot. A miss is never a failed source photo.
            m_galHiDec=GalDec::launch(probe.path,probe.index,qs,true,QThread::LowPriority,GalDec::Preview,pc);
            if (!m_galHiDec) m_detailRetry.start();
        }
        if (!cached && !reuse && baseReady && !qs.isEmpty() && qs.width()<=512 &&
            qs.height()<=512 && m_tnmReqView!=m_galView) {
            if (!m_tnm) {
                m_tnm = new ThumbnailManager(this);
                bool c1 = connect(m_tnm, SIGNAL(thumbnailReady(QImage,void*,int,int)), this, SLOT(onTnmImageReady(QImage,void*,int,int)));
                bool c2 = connect(m_tnm, SIGNAL(thumbnailReady(QPixmap,void*,int,int)), this, SLOT(onTnmPixmapReady(QPixmap,void*,int,int)));
                GLOG(QString("GAL TNM init connImage=%1 connPixmap=%2").arg(c1 ? 1 : 0).arg(c2 ? 1 : 0));
            }
            m_tnm->setThumbnailSize(qs);
            m_tnm->setQualityPreference(ThumbnailManager::OptimizeForQuality);
            m_tnm->setMode(ThumbnailManager::DoNotCreate);   // 原生Gallery同款：只取已有，不在打开时生成
            m_tnmReqView = m_galView; m_tnmReqMs = QDateTime::currentMSecsSinceEpoch(); m_tnmReqPath = (m_galView >= 0 && m_galView < m_galFiles.size()) ? m_galFiles[m_galView] : QString();
            m_tnmWaiting = true; m_tnmReqId = m_tnm->getThumbnail(m_galFiles[m_galView], 0, -100);
            GLOG(QString("GAL TNM request idx=%1 size=%2x%3 id=%4").arg(m_galView).arg(qs.width()).arg(qs.height()).arg(m_tnmReqId));
            if (m_tnmReqId < 0) { m_tnmWaiting = false; GLOG("GAL TNM request failed immediately -> fallback"); }
        }
    }
    const bool tnmPending=m_tnmWaiting;
    // v40：双指放大时直接解最高清晰度 2400×1800（不再先出1600×1200快速过渡图）
    if (m_galHiDec && m_galHiDec->isFinished()) {
        const QImage him = m_galHiDec->result();
        const int hidx = m_galHiDec->index();
        const QString hp = m_galHiDec->path();
        const bool cacheOnly=m_galHiDec->cacheOnly();
        const QString hiStamp=m_galHiDec->thumbStamp();
        const bool hstop=m_galHiDec->wasStopped() || (cacheOnly && him.isNull());
        const bool wasRefine = m_galHiRefining;   // v72
        delete m_galHiDec; m_galHiDec = 0;
        m_galHiRefining = false;
        if (wasRefine) {
            // v72：第二遍 = 同尺寸最高质量；成功则无缝替换快速全尺寸图，失败/取消保留快速图。
            if (!hstop && hidx >= 0 && hidx < m_galFiles.size() && hp == m_galFiles[hidx] && hidx == m_galView && !him.isNull()) {   // v84：refine同样校验路径，防索引复用错图
                if (hiStamp==m_galHiStamp) keepGalFitPreview(); else m_galFitPreview.clear();
                m_galHi = him; m_galHiStamp=hiStamp; m_galHiIdx = hidx; m_galHiFinal = true;   // refine成功：保留启动时写好的m_galHiMult（4/10），不能覆盖为2，否则无限refine
                GLOG(QString("GAL hi-res refine ready idx=%1 %2x%3").arg(hidx).arg(him.width()).arg(him.height()));
                dirtyAll();
            } else { GLOG(QString("GAL hi-res refine skipped idx=%1 (keep quick full)").arg(hidx)); if (hstop) { m_galHiMult = m_galHiPrevMult; } else { m_galHiMult = m_galHiPrevMult; m_galHiRetryMs = QDateTime::currentMSecsSinceEpoch() + 8000; GLOG("GAL hi-res refine failed -> rollback mult, backoff 8s"); } }
            m_galHiRefinePending = false;   // 2026-12-25：打断/失败后由下面 7300 的通用重臂按时钟与目标倍率重新排队（不再只认 >4.01×）
        } else if (!hstop && hidx >= 0 && hidx < m_galFiles.size() && hp == m_galFiles[hidx]) {
            if (hidx == m_galView) {
                if (!him.isNull()) {
                    m_galHiFinal = true;   // 2026-12-24 P2：只有Hi非空才final，失败可重试
                    m_galHiIdx = hidx; m_galHi = him; m_galHiStamp=hiStamp;
                    m_galHiRefinePending = true; m_galHiMult = 2;   // v72：快速全尺寸已上屏；下一拍启动最高质量refine
                    GLOG(QString("GAL hi-res quick full ready idx=%1 %2x%3 (fast DCT pass)").arg(hidx).arg(him.width()).arg(him.height()));
                    dirtyAll();
                } else { m_galHiRefinePending = false; m_galFullBad.insert(hidx); GLOG(QString("GAL hi-res final failed idx=%1 keep 600 base (no retry)").arg(hidx)); }
            } else m_galHiRefinePending = false;
        } else m_galHiRefinePending = false;
    }
    const bool allowDetail=!m_detailRetry.isValid() || m_detailRetry.elapsed()>=500;
    if (allowDetail && !m_galHiDec && !m_lutPickSaving && m_galView >= 0 && m_galView < m_galFiles.size()
        && m_galZoomIdx == m_galView && m_galHiIdx != m_galView && !m_galHiFinal
        && m_galFullBad.contains(m_galView) == false
        && (m_galFullIdx == m_galView || m_galFullCache.contains(m_galView))   // 2026-12-25：仅quick full就绪(或已缓存)才启动Hi；放大也不与quick full并发抢单核（第一张卡顿根因）
        && !galMoving && !tnmPending && !m_galPinching && !m_touchScr && !(m_galZoomAnimT && m_galZoomAnimT->isActive())) {   // 放大手势/缩放动画结束后再启动Hi，避免抢CPU卡动画
        // v42：不再封顶——直接按该图源尺寸/EXIF取原始显示尺寸，解码全分辨率最清晰图。
        const QSize hiTarget = probe.target.isEmpty() ? galleryHiTargetFor(m_galFiles[m_galView], 2, GalleryLayout(portrait()).fit()) : probe.target;   // 2026-12-25：快速Hi=fit×2(约0.36MP输出；Qt用1/4 DCT解码)先让1×/2×清晰
        m_galHiDec=GalDec::launch(m_galFiles.at(m_galView),m_galView,hiTarget,true,QThread::LowPriority);
        if (!m_galHiDec) m_detailRetry.start();
    }
    if (!galMoving && !m_galHiDec && m_galHiFinal && m_galHiIdx == m_galView && m_galView >= 0 && m_galView < m_galFiles.size()
        && m_galZoom > 1.01 && !m_galHiRefinePending && QDateTime::currentMSecsSinceEpoch() >= m_galHiRetryMs) {
        // 2026-12-25：按“当前缩放目标档(≤4×→fit4，>4×→fit10)”重臂。
        // 修复：捏合/缩回1× 打断 refine（mult回滚2）后，2–4× 永远不再 refine；失败退避8s 在 2–4× 也永不重试。
        const int wantMult = (m_galZoom > 4.01) ? 10 : 4;
        if (m_galHiMult < wantMult) m_galHiRefinePending = true;
    }
    if (allowDetail && !m_galHiDec && !m_lutPickSaving && m_galView >= 0 && m_galView < m_galFiles.size()
        && m_galZoomIdx == m_galView && m_galHiFinal && m_galHiIdx == m_galView
        && !galMoving && m_galHiRefinePending && m_galZoom > 1.01 && !m_galFullBad.contains(m_galView)
        && (m_galFullIdx == m_galView || m_galFullCache.contains(m_galView))   // 2026-12-25：refine也必须等quick full就绪；否则预览缓存命中后一放大就与quick full并发
        && !m_galPinching && !m_touchScr && !(m_galZoomAnimT && m_galZoomAnimT->isActive())   // 缩放动画期间不启动refine，避免抢CPU卡动画
        && QDateTime::currentMSecsSinceEpoch() >= m_galHiRetryMs) {   // 失败退避到点后才重试
        const int refineMult = (m_galZoom > 4.01) ? 10 : 4;   // 2026-12-25：≤4×只refine fit×4；>4×才fit×10，避免2×就解约9MP
        const QSize hiTarget = galleryHiTargetFor(m_galFiles[m_galView], refineMult, GalleryLayout(portrait()).fit());
        m_galHiDec=GalDec::launch(m_galFiles.at(m_galView),m_galView,hiTarget,false,QThread::LowPriority);
        if (!m_galHiDec) { m_detailRetry.start(); return; }

        m_galHiRefining = true; m_galHiRefinePending = false; m_galHiPrevMult = m_galHiMult; m_galHiMult = refineMult;
        GLOG(QString("GAL hi-res refine start idx=%1 target=%2x%3").arg(m_galView).arg(hiTarget.width()).arg(hiTarget.height()));

    }


}

// beta：素材库内的操作结果提示（保存成功/失败等）；原 m_msg 只由主界面 drawOverlays 绘制，素材库单图/网格也要可见。
static void drawGalleryToast(QPainter &p, const QString &msg)
{
    if (msg.isEmpty()) return;
    // 用户要求：“正在删除…”等状态提示显示在屏幕正中间，金色字
    const int maxW=g_uiTall?340:470;
    int px=18;
    while (px>14 && QFontMetrics(fntForText(px,false,msg)).width(msg)>maxW-24) --px;
    const QFont face=fntForText(px,false,msg);
    const QFontMetrics fm(face);
    const int w=qMin(maxW,fm.width(msg)+44);
    const bool split=fm.width(msg)>w-24;
    const int h=split?60:44;
    const QRect r((640-w)/2,180-h/2,w,h);
    plate(p,r,false,14);
    if (!split) { txtInkCenteredFont(p,r,msg,face,kYellow); return; }
    // Avoid rotated, synthetic bold wrapping. Measure both lines with the actual font.
    int mid=msg.size()/2;
    while (mid>1 && fm.width(msg.left(mid))>w-24) --mid;
    while (mid+1<msg.size() && fm.width(msg.mid(mid))>w-24 &&
           fm.width(msg.left(mid+1))<=w-24) ++mid;
    const QRect line(r.x(),r.y()+8,w,22);
    txtInkCenteredFont(p,line,msg.left(mid).trimmed(),face,kYellow);
    txtInkCenteredFont(p,line.translated(0,22),fm.elidedText(msg.mid(mid).trimmed(),Qt::ElideRight,w-24),face,kYellow);
}

// 2026-12-23：相框内图等比cover源裁切（填满灰区，无下方空隙；不拉伸）
static QRect galleryCoverSourceRect(const QSize &sz, const QSize &dst)
{
    if (sz.width() <= 0 || sz.height() <= 0 || dst.width() <= 0 || dst.height() <= 0) return QRect();
    const qreal da = (qreal)dst.width() / (qreal)dst.height();
    QRect sr(0, 0, sz.width(), sz.height());
    if ((qreal)sz.width() / (qreal)sz.height() > da) { const int sw = qMax(1, (int)qRound(sz.height() * da)); sr = QRect((sz.width() - sw) / 2, 0, sw, sz.height()); }
    else { const int sh = qMax(1, (int)qRound(sz.width() / da)); sr = QRect(0, (sz.height() - sh) / 2, sz.width(), sh); }
    return sr;
}

// 2026-12-23：素材库胶片相框：资源只解码/缩放一次，静态QImage复用（196×185，约145KB），所有卡片共享，减少内存与逐帧缩放。
static const QImage &galleryFrameCard()
{
    static QImage img;
    static bool tried = false;
    if (!tried) {
        tried = true;
        QImage src(QString::fromLatin1(":/gallery_frame.png"));
        if (!src.isNull()) {
            if (src.width() == 196 && src.height() == 185) img = src.convertToFormat(QImage::Format_ARGB32_Premultiplied);   // 2026-12-26 N8：资源已预缩到显示尺寸，首开素材库不再现解1000×943
            else img = src.scaled(196, 185, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32_Premultiplied);
        }
    }
    return img;
}

// 竖屏单图标题避开右侧两个操作。返回、关闭和保存仍使用原有状态。
// Cache the final opaque raster at native orientation. No font lookup / scaling / rotation on a hit.
struct GalleryCard {
    QString path;
    qint64 imageKey;
    bool bad;
    int turn;
    QImage layer;
    GalleryCard() : imageKey(0), bad(false), turn(0) {}
};
static GalleryCard *galleryCards()
{
    static GalleryCard cache[12];
    return cache;
}
static void clearGalleryCards()
{
    GalleryCard *cache = galleryCards();
    for (int i=0;i<12;++i) cache[i]=GalleryCard();
}
#ifdef PCAM_TARGET_N8
static QImage galleryGridDisp(const QImage &th, const QSize &dst)
{
    const QRect sr=galleryCoverSourceRect(th.size(),dst);
    if (!sr.isValid()) return QImage();
    return th.copy(sr).scaled(dst,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
}
#endif
static void galleryGridName(QPainter &p, const QRect &card, const QString &path, bool tall)
{
    // Keep embedded dots and the distinguishing end of long camera filenames.
    const QString nm=QFileInfo(path).completeBaseName();
    const int px=tall ? 13 : 12;
    const QFont font=fntForText(px,!tall,nm);
    const QRect area=card.adjusted(4,card.height()-(tall?15:18),-4,0);
    const QString shown=QFontMetrics(font).elidedText(nm,Qt::ElideMiddle,area.width()-6);
    p.save(); p.setClipRect(area,Qt::IntersectClip);
    txtInkCenteredFont(p,area,shown,font,QColor(0xe8,0xbd,0x53,173));  // filenames only, 68% opacity
    p.restore();
}
static void galleryCardPaint(QPainter &p, const GalleryLayout &g, const QRect &card, const QImage &frame,
                             const QImage &th, const QString &path, bool bad)
{
    if (!frame.isNull()) p.drawImage(card.topLeft(),frame);
    const QRect inner = g.photo(card);
    if (!th.isNull()) {
#ifdef PCAM_TARGET_N8
        const QImage thd = galleryGridDisp(th, inner.size());
        if (!thd.isNull()) p.drawImage(inner.topLeft(),thd);
        else
#endif
        {
            p.save(); p.setRenderHint(QPainter::SmoothPixmapTransform,true);
            p.drawImage(inner, th, galleryCoverSourceRect(th.size(),inner.size())); p.restore();
        }
    } else if (bad) txtInkCentered(p,inner,U("无法预览"),11,true,kDim);
    galleryGridName(p,card,path,g.tall);
}

static void galleryHeader(QPainter &p, const GalleryLayout &g, const QString &title, bool back, bool single, bool picking)
{
    if (!g.tall) { header(p, title, back, false); return; }
    header(p, QString(), back, false);
    const QRect label = !single ? QRect(0, 0, g.w, 46) : QRect(60, 0, (picking ? g.action().x() : g.color().x()) - 64, 46);
    QString shown = title;
    int px = 17;
    if (single && QFontMetrics(fntForText(px, true, shown)).width(shown) > label.width()) shown.remove(' ');
    while (px > 11 && QFontMetrics(fntForText(px, true, shown)).width(shown) > label.width()) --px;
    p.save(); p.setClipRect(label, Qt::IntersectClip);
    txtInkCentered(p, label, QFontMetrics(fntForText(px, true, shown)).elidedText(shown, Qt::ElideMiddle, label.width()), px, true, kCream);
    p.restore();
}

static void galleryMessage(QPainter &p, const GalleryLayout &g, const QString &msg, bool arrows=false)
{
    if (!g.tall) { drawGalleryToast(p, msg); return; }
    if (msg.isEmpty()) return;
    const QFontMetrics fm(fntForText(16, true, msg));
    const int w = qMin(arrows ? g.w - 116 : g.w - 20, fm.width(msg) + 32);
    const QRect r((g.w - w) / 2, (g.h - 44) / 2, w, 44);
    plate(p, r, false, 14);
    txt(p, r, Qt::AlignCenter, fm.elidedText(msg, Qt::ElideMiddle, w - 16), 16, true, kYellow);
}

void PCamWindow::drawGallery(QPainter &p)
{
    m_galPaintedStamp.clear();
    const GalleryLayout g(portrait());
    const bool deferGalFill = m_galView >= 0 && m_galView < m_galFiles.size() &&
        m_galZoomIdx == m_galView && m_galZoom >= 1.50 &&
        (m_galFullCache.contains(m_galView) || (m_galFullIdx == m_galView && !m_galFull.isNull()));
    // beta：从LUT保存返回的首帧先用旧列表定位同一张单图，避免先闪一帧素材库网格；随后scanGallery仍会正式重扫校正。
    if (m_galView < 0 && !m_galReopenPath.isEmpty() && !m_galFiles.isEmpty()) {
        const int ri = m_galFiles.indexOf(m_galReopenPath);
        if (ri >= 0) m_galView = ri;
    }
    // Keep the grid gutters and the film perforations on the same near-black
    // matte. The single-image surround stays at its original brightness.
    if (!deferGalFill) p.fillRect(g.screen(), m_galView<0 || m_galView>=m_galFiles.size()
        ? QColor(0x18,0x18,0x18) : QColor(0x2A,0x2A,0x2A));
    if (m_galView >= 0 && m_galView < m_galFiles.size()) {
        if (m_galZoomIdx != m_galView) { clearGalleryCards(); m_galZoomIdx = m_galView; m_galZoom = 1.0; m_galPan = QPointF(); m_galFling = false; m_galFlingVX = 0; m_galFlingVY = 0; m_galPinching = false; m_galFitPreview.clear(); m_galHi = QImage(); m_galHiIdx = -1; m_galHiFinal = false; m_galHiRefinePending = false; m_galHiRefining = false; m_galHiMult = 0; m_galHiRetryMs = 0; m_galFitW = 0; m_galFitH = 0;
            if (m_galView >= 0 && m_galView < m_galFiles.size()) { QSize rs = galleryHiTargetFor(m_galFiles[m_galView], 1, g.fit()); if (rs.isValid()) { m_galFitW = rs.width(); m_galFitH = rs.height(); } }   // EXIF显示方向fit
#ifdef Q_OS_SYMBIAN
            if (m_galPhys) m_galPhys->StopPhysics();
            if (!m_galPhysObs) m_galPhysObs = new GalAknPhysObs(this);
            // 审计修复：不用 CAknPhysics（其世界坐标/pan范围与当前缩放不一致导致单向平移和回弹）；下方 onGalTick 自管带边界钳制的惯性
            if (false && !m_galPhys && effectiveWinId() != 0) { TRAPD(pe0, m_galPhys = CAknPhysics::NewL(*m_galPhysObs, reinterpret_cast<CCoeControl*>(effectiveWinId()))); if (pe0 != KErrNone || !m_galPhys) m_galPhys = 0; }
            if (false && m_galPhys) { int pe1 = KErrNone; TRAP(pe1, m_galPhys->InitPhysicsL(TSize(m_galFitW * 10, m_galFitH * 10), TSize(g.w, g.h), EFalse)); if (pe1 != KErrNone) { delete m_galPhys; m_galPhys = 0; } else { m_galPhys->SetFriction(2.0); GLOG(QString("GAL aknphysics init world=%1x%2 friction=2.0").arg(m_galFitW * 10).arg(m_galFitH * 10)); } }
#endif
        }
        // 放大时顶栏随 zoom 自动向上滑出隐藏；缩回 1.0× 才重新出现。
        const int hoff = galHeaderOff(m_galZoom);
        if (hoff < 46) {
            p.save();
            if (hoff > 0) { p.setClipRect(QRect(0, 0, g.w, 46)); p.translate(0, -hoff); }
            galleryHeader(p, g, QString("%1 / %2").arg(m_galView + 1).arg(m_galFiles.size()), !m_lutPickSaving, true, m_lutPickGallery);   // 素材库旧黄线删除，只在内容后重画顶栏同层实色线   // beta：顶栏正中（原“素材库”标题位）恢复显示【当前张/总张数】；路径/名称在图片下方；保存中返回键变灰
            p.restore();
        }
    } else if (!p.hasClipping() || p.clipRegion().boundingRect().intersects(QRect(0,0,g.w,46))) {
        galleryHeader(p, g, U("素材库"), !m_lutPickSaving, false, false);   // 素材库旧黄线删除，只在内容后重画顶栏同层实色线   // beta：目标单图异常缺失时网格兜底显示保存中锁态（返回键变灰）
    }
    if (m_galView >= 0 && m_galView < m_galFiles.size()) {
        // 全屏查看 + 删除（图片后台线程解码；相邻图预解码缓存，左右切换瞬时显示）
        const QImage *view = 0;
        if (m_galFullCache.contains(m_galView)) view = &m_galFullCache[m_galView];
        else if (m_galFullIdx == m_galView && !m_galFull.isNull()) view = &m_galFull;
        // 2026-12-25：quick full 未完成时，先用持久预览缓存(m_galHi)或已有缩略图进入缩放绘制；
        // 否则 pinch 只改了 m_galZoom，却落进占位分支无缩放变换 → 缩放不生效。
        if (!view && m_galHiIdx == m_galView && !m_galHi.isNull()) view = &m_galHi;
        QImage galThumbFallback;
        if (!view && m_galThumbs.contains(m_galFiles.value(m_galView))) {
            galThumbFallback = m_galThumbs.value(m_galFiles.value(m_galView));
            if (!galThumbFallback.isNull()) view = &galThumbFallback;
        }
        if (view) {
            // 2026-12-25：Hi就绪时fit框必须取Hi自身宽高；原生解码可能修正了缩略图错误方向，继续用旧缩略图比例会把横图压成竖图
            if (m_galHiIdx == m_galView && !m_galHi.isNull() && !m_galPinching) { QSize fit = (m_galZoom <= 1.01 && galFitPreviewReady()) ? m_galFitPreview.image.size() : m_galHi.size(); fit.scale(g.fit(), Qt::KeepAspectRatio); m_galFitW = fit.width(); m_galFitH = fit.height(); }   // 手势中冻结fit，Hi到达不跳锚点   // 2026-12-25修正：Hi只用来定宽高比，fit显示框必须缩到600×260；直接用Hi像素会让1×顶格/10×放大10倍变糊
            else if (m_galFitW <= 0 || m_galFitH <= 0) { QSize fs = view->size(); fs.scale(g.fit(), Qt::KeepAspectRatio); m_galFitW = fs.width(); m_galFitH = fs.height(); }
            const bool zoomFree = m_galPinching || (m_galZoomAnimT && m_galZoomAnimT->isActive());
            if (m_galZoom < (zoomFree ? 0.90 : 1.0)) m_galZoom = zoomFree ? 0.90 : 1.0;
            if (m_galZoom > (zoomFree ? 10.5 : 10.0)) m_galZoom = zoomFree ? 10.5 : 10.0;   // 捏合/回弹动画允许轻微越界，结束后夹回1..10
            const qreal dw = m_galFitW * m_galZoom, dh = m_galFitH * m_galZoom;
            const QRect gv = galViewArea(m_galZoom, portrait());
            const qreal gvy = gv.top() + gv.height() / 2.0;
            qreal mx = 0, my = 0; galPanMax(dw, dh, gv, &mx, &my, m_galZoom);
            m_galPan.setX(qBound(-mx, mx, m_galPan.x())); m_galPan.setY(qBound(-my, my, m_galPan.y()));
            const QRectF dr(gv.width() / 2.0 - dw / 2.0 + m_galPan.x(), gvy - dh / 2.0 + m_galPan.y(), dw, dh);
            const bool galAnimating = m_galZoomAnimT && m_galZoomAnimT->isActive();
            const bool galGesture = m_galPinching || m_touchScr || m_galFling || galAnimating;
            // 仅双击复位保留原快速动画。平移、惯性及捏合沿用同张高清图的可见块，避免一动就退回缩略图。
            const bool fastReset = galAnimating && m_galZoomAnimDur == 220 && m_galZoomAnimTo == qreal(1);
            const bool useHi = m_galHiIdx == m_galView && !m_galHi.isNull();
            const QImage *paint = (useHi && !fastReset) ? &m_galHi : view;
            // 低倍率手势时，只有同源 2× 预览已覆盖全部显示像素才替代大图。静止及 1× 复位沿用原画质。
            if ((m_galZoom <= 1.01 || (galGesture && !fastReset && useHi &&
                 m_galHi.width() > 2 * dw && m_galHi.height() > 2 * dh &&
                 m_galFitPreview.image.width() >= dw && m_galFitPreview.image.height() >= dh)) &&
                galFitPreviewReady()) paint = &m_galFitPreview.image;
            if (deferGalFill && (gv != g.screen() || !dr.contains(QRectF(g.screen())) || paint->hasAlphaChannel() || paint->isNull()))
                p.fillRect(g.screen(), QColor(0x2A, 0x2A, 0x2A));
            p.save(); p.setClipRect(gv);
            p.setRenderHint(QPainter::SmoothPixmapTransform, !galGesture);   // 手势中仍用已加载的高清图，但关闭高成本双线性；松手后再做平滑采样
            { QRectF vis = dr.intersected(QRectF(gv)); if (vis.width() > 0 && vis.height() > 0 && paint->width() > 0 && paint->height() > 0) { const qreal sx = (vis.left() - dr.left()) * paint->width() / dw; const qreal sy = (vis.top() - dr.top()) * paint->height() / dh; const qreal sw = vis.width() * paint->width() / dw; const qreal sh = vis.height() * paint->height() / dh; p.save(); p.setClipRect(gv); p.drawImage(vis, *paint, QRectF(sx, sy, sw, sh)); p.restore();
                if (paint==&galThumbFallback) m_galPaintedStamp=m_galThumbStamps.value(m_galFiles.at(m_galView));
                else if (paint==&m_galHi || paint==&m_galFitPreview.image) m_galPaintedStamp=m_galHiStamp;
                else m_galPaintedStamp=m_galFullStamps.value(m_galView); } }   // 2026-12-25：只画屏幕可见源块，避免10×整张9MP每帧缩放
            p.restore();
            if (m_galZoom <= 1.01) {
                const QRect idr = dr.toRect();
                p.fillRect(QRect(idr.left() - 1, idr.top() - 1, idr.width() + 2, 1), QColor(255, 255, 255, 110));
                p.fillRect(QRect(idr.left() - 1, idr.bottom() + 1, idr.width() + 2, 1), QColor(255, 255, 255, 110));
                p.fillRect(QRect(idr.left() - 1, idr.top(), 1, idr.height()), QColor(255, 255, 255, 110));
                p.fillRect(QRect(idr.right() + 1, idr.top(), 1, idr.height()), QColor(255, 255, 255, 110));
            }
        } else if (m_galFullBad.contains(m_galView)) {
            if (m_msg.isEmpty()) {
                txt(p, QRect(0, g.h / 2 - 40, g.w, 40), Qt::AlignCenter, U("无法查看此图"), 14, true, kRed);
                m_galPaintedStamp=m_galFailedStamp;
            }
        } else if (m_galView >= 0 && m_galView < m_galFiles.size() && m_galThumbs.contains(m_galFiles[m_galView])) {
            // 全图未解码好：缩略图放大占位——与成图完全同尺寸同位置（模糊→清晰的渐进加载感）
            const QImage &th = m_galThumbs.value(m_galFiles.value(m_galView));
            if (!th.isNull()) {   // 2026-12-24：640级缩略图占位已清晰，切换直接显示缩略图，不显示加载中
                QSize sz = th.size();
                sz.scale(g.fit(), Qt::KeepAspectRatio);   // 与后台解码线程同规则：位置大小一致
                QRect dr((g.w - sz.width()) / 2, 50 + (g.h - 84 - sz.height()) / 2, sz.width(), sz.height());
                p.drawImage(dr, th);
                m_galPaintedStamp=m_galThumbStamps.value(m_galFiles.at(m_galView));
            } else if (m_msg.isEmpty()) txtInkCentered(p, g.grid(), U("加载中…"), 14, true, kCream);
        } else if (m_msg.isEmpty()) {
            txtInkCentered(p, g.grid(), U("加载中…"), 14, true, kCream);
        }
        { const int foff = galFooterOff(m_galZoom);   // 2026-12-23：底部路径灰栏同顶栏，放大时自动下滑收起；双击回1.0×自动恢复
          if (foff < 34) {
              QString loc = m_galFiles[m_galView]; loc.replace('/', '\\');
              p.save(); if (foff > 0) { p.setClipRect(QRect(0, g.h - 34, g.w, 34)); p.translate(0, foff); }
              txt(p, QRect(0, g.h - 38, g.w, 30), Qt::AlignCenter,
                  QFontMetrics(fntForText(13, !g.tall, loc)).elidedText(loc, Qt::ElideMiddle, g.w - 40), 13, !g.tall, kCream);
              p.restore();
          } }
        { const int hoff2 = galHeaderOff(m_galZoom);
        const bool galFullReady = !m_galPaintedStamp.isEmpty() && (m_galPaintedStamp!=m_galFailedStamp || m_galThumbs.contains(m_galFiles.value(m_galView)));
          if (hoff2 < 46) {   // 与顶栏同一组：同样向上平移，而不是留在原处
              p.save(); if (hoff2 > 0) { p.setClipRect(QRect(0, 0, g.w, 46)); p.translate(0, -hoff2); }
              if (m_lutPickGallery) {   // LUT库择图模式：只有「确认」，两字按钮缩短1/3（72宽）
                  const QRect conf = g.action();
                  plate(p, conf, false, 12);
                  txtInkCentered(p, conf, U("确认"), 18, true, galFullReady ? kYellow : kDim);
              } else {   // beta：正常单图：左「择色套图/保存中...」（108宽）+ 右「删除」（两字缩短1/3→72宽），墨迹包围盒居中
                  const QRect color = g.color();   // beta：与右侧删除(560起)间隙4→6px，左按钮左移2px
                  plate(p, color, false, 12);
                  txtInkCentered(p, color, m_lutPickSaving ? U("保存中...") : U("择色套图"), 18, true, m_lutPickSaving ? kDim : (galFullReady ? kCream : kDim));
                  const QRect del = g.action();
                  plate(p, del, false, 12);
                const bool blocked=m_lutPickSaving || deleteCooling() || m_galPaintedStamp.isEmpty() || !m_galPendingDel.isEmpty();
                txtInkCentered(p, del, U("删除"), 18, true, blocked ? kDim : kRed);
              }
              p.restore();
          }
        }
        if (m_galFiles.size() > 1) {
        const int arrowOff = galArrowSideOff(m_galZoom);   // 放大时左右箭头像上下栏一样向两侧滑出；1×滑回；放大后切换命中仍禁用
        if (arrowOff < 90) {
        // 左右切换箭头：圆形按钮 + 大箭头（16:9 图时距图片边缘约 8px）
        p.save(); p.translate(g.arrow(false).x() - arrowOff, g.arrow(false).y());
        { QRectF lb(0, 0, 44, 44);
          p.save(); p.setRenderHint(QPainter::Antialiasing, true); if (m_lutPickSaving) p.setOpacity(0.25);   // beta：保存中箭头变灰
          p.setPen(QPen(QColor(255, 255, 255, 120), 1.2)); p.setBrush(QColor(0x2A, 0x2A, 0x2A));   // 2026-12-24：恢复白色描边
          p.drawEllipse(lb); p.restore();
          p.save(); p.setRenderHint(QPainter::Antialiasing, true); if (m_lutPickSaving) p.setOpacity(0.25);   // beta：保存中箭头变灰
          p.setPen(QPen(kCream, 3, Qt::SolidLine, Qt::RoundCap));
          p.drawLine(QPointF(26, 13), QPointF(18, 22));
          p.drawLine(QPointF(18, 22), QPointF(26, 31));
          p.restore(); }
        p.restore();
        p.save(); p.translate(g.arrow(true).x() + arrowOff, g.arrow(true).y());
        { QRectF rb(0, 0, 44, 44);
          p.save(); p.setRenderHint(QPainter::Antialiasing, true); if (m_lutPickSaving) p.setOpacity(0.25);   // beta：保存中箭头变灰
          p.setPen(QPen(QColor(255, 255, 255, 120), 1.2)); p.setBrush(QColor(0x2A, 0x2A, 0x2A));   // 2026-12-24：恢复白色描边
          p.drawEllipse(rb); p.restore();
          p.save(); p.setRenderHint(QPainter::Antialiasing, true); if (m_lutPickSaving) p.setOpacity(0.25);   // beta：保存中箭头变灰
          p.setPen(QPen(kCream, 3, Qt::SolidLine, Qt::RoundCap));
          p.drawLine(QPointF(18, 13), QPointF(26, 22));
          p.drawLine(QPointF(26, 22), QPointF(18, 31));
          p.restore(); }
        p.restore();
        }
        }   // end m_galFiles.size()>1 arrows
        galleryMessage(p, g, m_msg, m_galFiles.size()>1);   // beta：素材库保存成功/失败提示（4秒）
        { const int hoffRedraw = galHeaderOff(m_galZoom);   // 2026-12-23：黄线与顶栏同层，内容绘制后最后重绘，避免被图片/按钮盖住
          if (hoffRedraw < 46) {
              p.save(); if (hoffRedraw > 0) { p.setClipRect(QRect(0, 0, g.w, 46)); p.translate(0, -hoffRedraw); }
              p.fillRect(QRect(0, 46, g.w, 1), QColor(212, 175, 55));
              p.restore();
          } }
        return;
    }
    // 缩略图网格（3列；更大的胶片相框196×185；行步长193）。只裁掉header(0..45)，图区画到屏幕底边，不再留顶部细条/底部灰条。
    const int cw = g.cw, ch = g.ch;
    m_galScroll = qBound(0, m_galScroll, g.limit(m_galFiles.size()));
    p.save();
    p.setClipRect(g.grid(),Qt::IntersectClip);
    static QImage tallFrame;
    const QImage emptyFrame;
    const QImage &normalFrame=m_galFiles.isEmpty()?emptyFrame:galleryFrameCard();
    if (g.tall && tallFrame.isNull() && !normalFrame.isNull())
        tallFrame = normalFrame.scaled(cw, ch, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const QImage &galFrame = g.tall ? tallFrame : normalFrame;
    const QTransform map=p.worldTransform();
    int turn=0;
    if (g.tall && map.m11()==0 && map.m22()==0 && map.m12()==-map.m21() && qAbs(map.m12())==1 &&
        map.isAffine() && map.dx()==qRound(map.dx()) && map.dy()==qRound(map.dy())) turn=map.m12()<0?-90:90;
    const QSize layerSize=turn?QSize(ch,cw):QSize(cw,ch);
    if (turn) p.setWorldTransform(QTransform()); // clip retained in device coordinates
    const int start = g.row(m_galScroll) * g.cols;
    const int end = qMin(m_galFiles.size(), start + g.ahead() * g.cols);
    for (int i = start; i < end; ++i) {
        const QRect card = g.cell(i, m_galScroll);
        if (!card.intersects(g.grid())) continue;
        const QString &path=m_galFiles.at(i);
        const QImage th=m_galThumbs.value(path);
        const bool bad=m_galBad.contains(i);
        GalleryCard &slot=galleryCards()[i%12];
        if (slot.layer.size()!=layerSize || slot.turn!=turn || slot.path!=path ||
            slot.bad!=bad || slot.imageKey!=th.cacheKey()) {
            slot.layer=QImage();
            QImage im(cw,ch,QImage::Format_RGB32);
            if (!im.isNull()) {
                im.fill(qRgb(0x18,0x18,0x18));
                QPainter bp(&im);
                galleryCardPaint(bp,g,im.rect(),galFrame,th,path,bad);
                bp.end();
                slot.layer=turn?im.transformed(QTransform().rotate(turn)):im;
                slot.path=path; slot.imageKey=th.cacheKey(); slot.turn=turn; slot.bad=bad;
            }
        }
        if (slot.layer.isNull()) {
            p.save(); p.setWorldTransform(map);
            galleryCardPaint(p,g,card,galFrame,th,path,bad); p.restore();
        } else p.drawImage(turn?map.mapRect(card).topLeft():card.topLeft(),slot.layer);
    }
    p.restore();
    if (m_msg.isEmpty() && m_galFiles.isEmpty()) {
        if (m_galScanPending) txtInkCentered(p, g.grid(), U("加载中…"), 13, false, kDim);   // 2026-12-25：灰底加载中用墨迹bbox居中，不用字体行框
        else txt(p, QRect(0, g.h / 2 - 40, g.w, 40), Qt::AlignCenter, U("暂无照片\n拍照后会显示在这里"), 13, false, kDim);
    }
    // N8 retains its grey panel palette. The handle uses the 808 hit geometry.
    const QRect handle=g.thumb(g.limit(m_galFiles.size()),m_galScroll);
    if (!handle.isEmpty()) {
        p.fillRect(handle,QColor(78,79,82));
        p.fillRect(handle.adjusted(1,1,-1,-1),QColor(164,164,166));
    }
    if (m_lutPickSaving && m_galView < 0) { const QRect sr((g.w - 160) / 2, g.h - 60, 160, 32); plate(p, sr, false, 12); txtInkCentered(p, sr, U("保存中..."), 15, true, kDim); }   // beta：目标单图异常缺失时网格兜底保存中提示
    galleryMessage(p, g, m_msg);   // beta：素材库保存成功/失败提示（4秒）
    p.fillRect(QRect(0, 46, g.w, 1), QColor(212, 175, 55));   // 2026-12-23：黄线与顶栏同层，最后重绘，不被滚动缩略图覆盖
}

QImage PCamWindow::galleryPickSource(int idx,QString &token) const
{
    if (idx<0 || idx>=m_galFiles.size() || idx!=m_galView || m_galPaintedStamp.isEmpty()) return QImage();
    const QString path=m_galFiles.at(idx);
    token=lutInputStamp(path);
    if (token.isEmpty() || m_galPaintedStamp!=galThumbCacheDir()+"/"+galThumbSrcPrefix(path)+"_t640_"+token+".jpg")
        return QImage();
    if (m_galHiIdx==idx && m_galHiStamp==m_galPaintedStamp && !m_galHi.isNull()) return m_galHi;
    if (m_galFullStamps.value(idx)==m_galPaintedStamp) return m_galFullCache.value(idx);
    if (m_galThumbStamps.value(path)==m_galPaintedStamp) return m_galThumbs.value(path);
    return QImage();
}

void PCamWindow::galleryTap(const QPoint &pt)
{
    // 用户真机：切页冷却期内左上返回也应生效（mousePress已放行该热区，这里不能再被二次拦截）
    const int galHoffPre = (m_galView >= 0) ? galHeaderOff(m_galZoom) : 0;
    const bool backInCooldown = (galHoffPre < 46 && QRect(0, -galHoffPre, portrait() ? 80 : 120, portrait() ? 46 : 56).contains(pt));
    if (m_galScanPending) {
        if (!backInCooldown) return;
        if (!m_galReopenPath.isEmpty()) {
            m_galReopenPath.clear(); m_galView=-1;
            if (m_galleryIndex) m_galleryIndex->requestStop();
            dirtyAll();
            return;
        }
    }
    const bool freshGrid = m_clickPageReady && m_galView < 0 && (pt.y() >= 52 || (pt.y() >= 0 && pt.y() < (portrait()?46:56)));
    if (QDateTime::currentMSecsSinceEpoch() < m_inputBlockedUntil && !backInCooldown && !freshGrid) return;
    if (m_captureCmdPending) { GLOG("GAL tap ignored: capture command pending"); return; }   // 审计修复：拍摄指令在飞不先改 pick/状态后被 openSurface 拒绝
    if (!m_fg) return;
    if (!m_galPendingDel.isEmpty()) {
        if (!backInCooldown) return;
        m_galPendingDel.clear();
        setMsg(U("删除失败，请稍后重试"));
    }
    if (m_lutPickSaving) { GLOG("GAL LUT save busy -> ignore tap (back/delete/left/right/color)"); return; }   // beta：素材库保存中禁止返回、左右切换、删除等所有点击
    const int galHoff = (m_galView >= 0) ? galHeaderOff(m_galZoom) : 0;
    if (galHoff < 46 && QRect(0, -galHoff, portrait() ? 80 : 120, portrait() ? 46 : 56).contains(pt)) {   // 热点随顶栏同量上移
        if (m_galView >= 0) { if (m_galHiDec) m_galHiDec->requestStop(); if (m_galDec) m_galDec->requestStop(); m_galView = -1; m_galZoomIdx = -1; m_galZoom = 1.0; m_galPan = QPointF(); m_galPinching = false; s_galTapT = 0; m_galFitPreview.clear(); m_galHi = QImage(); m_galHiIdx = -1; m_galHiFinal = false; m_galHiRefinePending = false; m_galHiRefining = false; m_galHiMult = 0; m_galHiRetryMs = 0; m_galFitW = 0; m_galFitH = 0; dirtyAll(); }   // v43：全屏 → 列表，立即释放全尺寸 m_galHi（原泄漏出46MB）
        else if (m_lutPickGallery) { m_lutPickGallery = false; openSurface(SLut); }   // beta：择图取消→回LUT库（保留已有选择/旧自选图）
        else openSurface(SMain);                              // 列表 → 拍摄界面
        return;
    }
    const GalleryLayout g(portrait());
    if (m_galView >= 0) {
        if (galHoff < 46 && g.action(galHoff).contains(pt)) {   // beta：两字按钮缩短1/3（72宽）；删除/确认热点随顶栏同量上移
            s_galTapT = 0;
            if (m_lutPickGallery) {   // beta：择图模式右上角=确认；用当前已解码的低像素图作预览底图，回LUT库并自动原生
                const int idx = m_galView;
                if (idx >= 0 && idx < m_galFiles.size()) {
                    QString token;
                    const QImage src=galleryPickSource(idx,token);
                    if (src.isNull()) { setMsg(m_galPaintedStamp.isEmpty() ? U("高清预览准备中，请稍候") : U("无法查看此图")); dirtyAll(); return; }
                    QImage base = lutPickPreviewBase(src);
                    if (base.isNull()) { setMsg(U("高清预览准备中，请稍候")); dirtyAll(); return; }
                    const QString pick = m_galFiles[idx];
                    snapshotLutForPick();   // U9：从素材库进入择图前保存原LUT
                    const bool keepGalleryOrigin = m_lutFromGallery;   // 2026-12-25：保留原来源；素材库「择色套图」中途再「择图套色」后返回仍回素材库单图
                    m_lutPickPath = pick; m_lutPickInputStamp = token; m_lutPickBase = base; m_lutPickGallery = false; m_lutFromGallery = keepGalleryOrigin; m_lutPickNote.clear(); if (m_lutPickNoteT) m_lutPickNoteT->stop();
                    m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear();   // beta：新自选图从原生开始，不带旧切换记忆
                    setLut(-1, false);          // 自动选「原生」（择图临时态，不写设置）
                    startLutPickHiRes(pick, idx);   // 2026-12-24：横竖都补高质量底图，替换q49快解底图的糊
                    openSurface(SLut);          // 回LUT库；wasGal→closeGallery释放素材库缓存
                    GLOG(QString("LUTPICK confirm path=%1 preview=%2x%3").arg(pick).arg(base.width()).arg(base.height()));
                }
                return;
            }
            const QString dpath = m_galFiles[m_galView];
            const QString pressed=m_galPressStamp;
            m_galPressStamp.clear();
            if (pressed.isEmpty() || pressed!=m_galPaintedStamp) return;
            // 审计修复（真机删除失败日志）：解码线程仍占用当前图时，直接 remove 必失败弹窗；先请求停止，等线程结束由 onGalTick 重试，
            // 期间只显示“正在删除…”，不误报删除失败。
            const bool decBusy = (m_galDec && m_galDec->path() == dpath && !m_galDec->isFinished())
                              || (m_galHiDec && m_galHiDec->path() == dpath && !m_galHiDec->isFinished())
                              || (m_thumbDec && m_thumbDec->path() == dpath && !m_thumbDec->isFinished())
                              || (m_railDec && m_railDec->path() == dpath && !m_railDec->isFinished())
                              || (m_lutPickHiDec && m_lutPickHiDec->path() == dpath && !m_lutPickHiDec->isFinished());
            if (m_galDec && m_galDec->path() == dpath) m_galDec->requestStop();
            if (m_galHiDec && m_galHiDec->path() == dpath) m_galHiDec->requestStop();
            if (m_thumbDec && m_thumbDec->path() == dpath) m_thumbDec->requestStop();
            if (m_railDec && m_railDec->path() == dpath) m_railDec->requestStop();   // 第二轮：刚拍完 rail 正在解码最新成片时也要等它释放文件
            if (m_lutPickHiDec && m_lutPickHiDec->path() == dpath) m_lutPickHiDec->requestStop();
            if (decBusy) {
                m_galDeleteStamp = pressed;
                m_galDeleteClock.start();
                m_galPendingDel << dpath;
                setMsg(U("正在删除…"));
                GLOG(QString("GAL delete deferred until decoder stops path=%1").arg(dpath));
                dirtyAll(); return;
            }
            m_galDeleteClock.start();
            if (!deleteGalleryCurrent(dpath,pressed,false)) {
                setMsg(U("删除失败，请稍后重试"));
                GLOG("GAL delete FAILED -> keep item, no retry");
                dirtyAll(); return;
            }
            m_galT->start();
            onGalTick();
            return;
        }
        if (!m_lutPickGallery && galHoff < 46 && g.color(galHoff).contains(pt)) {   // beta：素材库单图「择色套图」→ 进入LUT库套LUT流程；与删除间隙6px
            s_galTapT = 0;
            const int idx = m_galView;
            if (idx >= 0 && idx < m_galFiles.size()) {
                QString token;
                const QImage src=galleryPickSource(idx,token);
                if (src.isNull()) { setMsg(m_galPaintedStamp.isEmpty() ? U("高清预览准备中，请稍候") : U("无法查看此图")); dirtyAll(); return; }
                const QString pick = m_galFiles[idx];
                QImage base = lutPickPreviewBase(src);
                if (base.isNull()) { setMsg(U("高清预览准备中，请稍候")); dirtyAll(); return; }
                snapshotLutForPick();   // U9：进入素材库套图前保存原LUT
                m_lutPickPath = pick; m_lutPickInputStamp = token; m_lutPickBase = base; m_lutPickGallery = false; m_lutFromGallery = true;
                m_lutPickNote.clear(); if (m_lutPickNoteT) m_lutPickNoteT->stop();
                m_lutPrevValid = false; m_lutPrev = Lut(); m_lutPrevGraded = QImage(); m_lutPrevSel = -1; m_lutPrevPath.clear();
                setLut(-1, false);          // 自动选「原生」（择图临时态，不写设置）
                startLutPickHiRes(pick, idx);   // 与择图套色一致，旧解码尚未结束时横图也排队补高清
                openSurface(SLut);          // 进入现有LUT库套LUT流程；wasGal→closeGallery释放素材库缓存
                GLOG(QString("LUTCOLOR enter from gallery path=%1 preview=%2x%3").arg(pick).arg(base.width()).arg(base.height()));
            }
            return;
        }
        const int n = m_galFiles.size();
        // 审计修复(N8真机)：只有1张时不能提前return——会连放大后的双击恢复1.0x一起吞掉；仅左右箭头本身需要在n>1时生效
        if (n <= 1 && (g.arrow(false).contains(pt) || g.arrow(true).contains(pt))) return;   // 单张图箭头不画，其区域不参与双击缩放
        if (n > 1 && m_galZoom <= 1.01 && g.arrow(false).contains(pt)) {                 // 上一张（仅1×；放大后箭头隐藏且不响应，防平移误触）
            m_galView = (m_galView + n - 1) % n; s_galTapT = 0;
            m_galFullBad.remove(m_galView); m_galFailedStamp.clear();
            if (m_galHiDec) m_galHiDec->requestStop();
            if (m_galDec && m_galDec->index() != m_galView) m_galDec->requestStop();
            onGalTick();                                              // v36：马上换目标解码，不等 120ms tick
            dirtyAll();
            return;
        }
        if (n > 1 && m_galZoom <= 1.01 && g.arrow(true).contains(pt)) {                // 下一张（仅1×；放大后箭头隐藏且不响应，防平移误触）
            m_galView = (m_galView + 1) % n; s_galTapT = 0;
            m_galFullBad.remove(m_galView); m_galFailedStamp.clear();
            if (m_galHiDec) m_galHiDec->requestStop();
            if (m_galDec && m_galDec->index() != m_galView) m_galDec->requestStop();
            onGalTick();
            dirtyAll();
            return;
        }
        // 双击图片 = 回到正常大小（1.0×）；单击仍是普通点击，不触发。
        if (m_galZoom > 1.01) {
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            // 2026-12-23：三处双击统一容错窗口。原来这里只有360ms/60px，比冲洗页/NR的600ms还严，正常二击更容易漏；
            // 放大视图图片区单击无其它动作，放宽到900ms/72px只提高容错；未命中写dt/dist供日志复核。
            const qint64 galDoubleMs = 900; const int galDoublePx = 72;
            const qint64 gdt = now - s_galTapT; const int gdist = (pt - s_galTapPt).manhattanLength();
            if (s_galTapT && gdt >= 0 && gdt <= galDoubleMs && gdist <= galDoublePx) {
                m_galPinching = false; m_galZoom0 = 1.0; m_galZoomIdx = m_galView; s_galTapT = 0;
                if (m_galHiDec && m_galHiRefining) m_galHiDec->requestStop();
                m_galHiRefinePending = false;
                m_galFling = false; m_galFlingVX = 0; m_galFlingVY = 0;
                if (m_galPhys) m_galPhys->StopPhysics();
                m_galZoomAnimPanFrom = m_galPan; m_galZoomAnimPanTo = QPointF();
                m_galZoomAnimFrom = m_galZoom; m_galZoomAnimTo = 1.0; m_galZoomAnimDur = 220; m_galZoomAnimClock.restart(); if (m_galZoomAnimT) m_galZoomAnimT->start();
                GLOG("GAL double-tap -> fit 1.0x (220ms ease-out, pan synced)");
                return;
            } else if (s_galTapT && gdt >= 0)
                GLOG(QString("GAL double-tap rejected dt=%1ms dist=%2px (limits %3/%4)").arg(gdt).arg(gdist).arg(galDoubleMs).arg(galDoublePx));
            s_galTapT = now; s_galTapPt = pt;
        } else {
            // 2026-12-25：1×双击图片→放大到2.0×（官方缩放常量float2.0）；放大状态双击已在上方回1×
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            const qint64 dt = now - s_galTapT; const int dist = (pt - s_galTapPt).manhattanLength();
            if (s_galTapT && dt >= 0 && dt <= 900 && dist <= 72) {
                m_galZoom0 = 2.0; m_galPan = QPointF(); m_galZoomIdx = m_galView; m_galPinching = false; s_galTapT = 0;
                if (m_galPhys) m_galPhys->StopPhysics();
                m_galZoomAnimPanFrom = m_galPan; m_galZoomAnimPanTo = QPointF();
                m_galZoomAnimFrom = m_galZoom; m_galZoomAnimTo = 2.0; m_galZoomAnimDur = 220; m_galZoomAnimClock.restart(); if (m_galZoomAnimT) m_galZoomAnimT->start();
                GLOG("GAL double-tap -> zoom 2.0x (220ms constant speed)"); return;
            }
            s_galTapT = now; s_galTapPt = pt;
        }
        return;                                                              // 其余区域点击不返回（仅返回键/删除/箭头可操作）
    }
    // 2026-12-25：素材库网格上栏双击返回顶部；仅排除左上返回热点(0,0,80,44)，其余上栏区域均可
    if (pt.y() < (g.tall ? 46 : 56) && pt.x() >= (g.tall ? 80 : 120)) {
        const qint64 hnow = QDateTime::currentMSecsSinceEpoch();
        const qint64 hdt = hnow - s_galTapT;
        const int hdist = (pt - s_galTapPt).manhattanLength();
        if (s_galTapT && hdt >= 0 && hdt <= 600 && hdist <= 72) {
            s_galTapT = 0;
            if (m_galScroll != 0) { m_galScroll = 0; m_galLastScrollMs=0; GLOG("GAL header double-tap -> scroll top"); dirtyAll(); }
            else GLOG("GAL header double-tap (already top)");
            return;
        }
        s_galTapT = hnow; s_galTapPt = pt;
        return;
    }
    // 2026-12-25：防“点停惯性/刚滑完就松手”误开图——惯性仍在跑或350ms内滚动过，网格点击不开图（顶栏双击/返回已在上面处理）
    if ((m_kinSurf == 3 && m_kinT->isActive()) || (m_galLastScrollMs > 0 && QDateTime::currentMSecsSinceEpoch()>=m_galLastScrollMs && QDateTime::currentMSecsSinceEpoch() - m_galLastScrollMs < 350)) {
        GLOG("GAL tap suppressed during/recent scroll");
        return;
    }
    if (!g.grid().contains(pt)) return;
    const int start = g.row(m_galScroll) * g.cols;
    const int end = qMin(m_galFiles.size(), start + g.ahead() * g.cols);
    for (int i = start; i < end; ++i) {
        if (g.cell(i, m_galScroll).contains(pt)) {
            m_galView = i;
            m_galFullBad.remove(m_galView); m_galFailedStamp.clear();
            m_galBad.remove(i);
            if (m_thumbDec && m_thumbDec->index()!=i && !m_thumbDec->isFinished()) m_thumbDec->requestStop();
            if (m_galHiDec) m_galHiDec->requestStop();
            onGalTick();                                              // v36：点缩略图立即开始大图解码，不等下一拍
            dirtyAll(); return;
        }
    }
}

// ================================================================ 二级选项页（Belle 列表：平铺数值，滑动选择）
void PCamWindow::openOpt(int kind)
{
    if (m_devPending) return;   // 与 openSurface 同门：等进冲洗页期间禁止从六项/尺寸条绕过改参数或尺寸
    if (kind != 6) m_openSizeAfterReady = false;
    // v90fix：尺寸页绝不在相机重开/Opening/选尺寸后仍处于Ready快照的过渡窗口里建页（此时m_sizesSnap/画面可能是过渡态，实测必现空页）。
    // 记下用户意图，等这次重开走到稳定Ready后由onCamState自动打开。
    if (kind == 6 && m_camState == CamEngine::Failed && !m_openPending) {   // 审计修复：Failed 终态点尺寸条=重试重开相机（原只会置flag永远等不到Ready）
        m_openSizeAfterReady = true;
        GLOG("OPTOPEN(6) on Failed -> retry openEngine");
        QTimer::singleShot(10, this, SLOT(openEngine()));
        return;
    }
    if (kind == 6 && (m_camState != CamEngine::Ready || m_openPending || m_reopenAfterSizeChange)) {
        m_openSizeAfterReady = true;
        GLOG(QString("OPTOPEN(6) deferred until Ready state=%1 openPending=%2").arg((int)m_camState).arg(m_openPending ? 1 : 0));
        return;
    }
    if (kind == 6 && m_sizesSnap.isEmpty()) { GLOG("OPTOPEN(6) ignored: empty sizes"); return; }   // 防御：绝不建空尺寸页
    m_openSizeAfterReady = false;
    if (m_optTrans) finishOptTransition();   // 防御：不留旧转场
    QImage transFromBg, transFromBar;
#ifdef PCAM_TARGET_N8
    const bool transAnimate = false;   // 2026-12-26 N8性能：去掉400ms快照转场（实测仅3–8帧、首帧可达979ms）；直接进页面
#else
    const bool transAnimate = (kind != 6 && m_surf == SMain);   // 2026-12-25：仅左栏五按钮进选项页加 400ms OutCubic 转场；尺寸页/现有交互不变
#endif
    if (transAnimate) captureMainTransitionLayers(transFromBg, transFromBar);
    if (m_surf == SMain) {   // v3.2：选项页也走统一 AF 清理；旧版绕过 openSurface，surf=5 的迟到结果会留下旧绿/旧锁
        if (m_af == 1) camSend(m_cam, CamEngine::CmdCancelAf);
        if (m_afFallback) camSend(m_cam, CamEngine::CmdSetFocusRange, m_focus);
        if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }
        m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false; m_shootAfterAf = false; m_mfOn = false; m_afShotPending = false; m_afRetargetPending = false;   // v47
    }
    m_afShotPending = false; m_afRetargetPending = false;   // v47：离开主界面清掉AF完成后100ms抓拍令牌/抢占pending
    cancelPendingRetry();
    m_countT->stop(); m_count = 0;                  // r85：选项页不经 openSurface → 也要取消延时倒计时（否则到点会在选项页里偷拍）
    m_zoomUi = false; m_zoomSwPending = false; m_zoomSwApp = false; m_zoomT->stop();   // r85：变焦手势状态复位
    m_adjOpen = false;                              // 打开二级页：收起画面调节面板
    m_histBins.clear();                             // 2026-12-25：EV 直方图仅属于本次 EV 页
    m_optKind = kind;
    m_optLabels.clear();
    m_optVals.clear();
    m_optSizes.clear();
    m_optSel = 0;
    m_optScroll = 0;
    m_optRows.clear(); m_optRowsSel = -9999;            // 选项行缓存失效（进入页面重建）
    switch (kind) {
    case 0: m_optTitle = U("闪光灯");
        m_optLabels << U("开") << U("自动") << U("关") << U("去红眼");
        m_optVals << 2 << 1 << 0 << 8;
        m_optSel = m_optVals.indexOf(m_flash);
        break;
    case 1: {
        m_optTitle = U("曝光补偿");
        QList<int> v = m_evStepsSnap;
        if (v.isEmpty()) v << 0;                       // 不从 UI 伪造相机不支持的档位
        qSort(v.begin(), v.end(), qGreater<int>());     // 官方 EV Tumbler：Cxe 支持步、降序（正数在上，0 居中，负数在下）
        for (int i = 0; i < v.size(); i++) {
            m_optVals << v[i];
            m_optLabels << (v[i] == 0 ? U("0") : QString(U("%1%2")).arg(v[i] > 0 ? "+" : "").arg(v[i] / 100.0, 0, 'f', 1));
        }
        m_optSel = qMax(0, m_optVals.indexOf(m_ev));
        break;
    }
    case 2: m_optTitle = U("白平衡");
        m_optLabels << U("日光") << U("自动") << U("阴天") << U("白炽灯") << U("荧光灯");
        m_optVals << 1 << 0 << 2 << 4 << 8;
        m_optSel = m_optVals.indexOf(m_wb);
        break;
    case 3: {
        m_optTitle = U("ISO");
        QList<int> v = m_isoRatesSnap;
        for (int i = v.size() - 1; i >= 0; i--) { m_optLabels << QString::number(v[i]); m_optVals << v[i]; }   // 官方 ISO：倒序
        m_optLabels << U("自动"); m_optVals << 0;                                                              // 自动在末尾
        m_optSel = qMax(0, m_optVals.indexOf(m_iso));
        break;
    }
    case 4: m_optTitle = U("ND");
        m_optLabels << U("关闭") << U("自动") << U("打开");
        m_optVals << 1 << 0 << 2;
        m_optSel = qMax(0, m_optVals.indexOf(m_nd));   // 顺序已按官方改，不能再把 m_nd 当索引
        break;
    case 5: m_optTitle = U("对焦");
        {   // 无穷远 / 超焦 / 特写 / 自动（默认自动）；只显示相机支持的范围
            const unsigned fr = m_focusRangesSnap;
            static const int fv[4] = { 0x40, 0x20, 0x01, 0x00 };
            static const char *fn[4] = { "无穷远", "超焦", "特写", "自动" };
            for (int k = 0; k < 4; k++) {
                if (fv[k] != 0x00 && !(fr & (unsigned)fv[k])) continue;
                m_optVals << fv[k];
                m_optLabels << U(fn[k]);
            }
            m_optSel = qMax(0, m_optVals.indexOf(m_focus));
        }
        break;
    case 6: {
        m_optTitle = U("尺寸 · 画质");
        m_optLabels << U("自动");
        m_optSizes << QSize();
        m_optSel = 0;
        QList<QSize> s = m_sizesSnap;
        for (int i = 0; i < s.size(); i++) {
            if ((qint64)s[i].width() * s[i].height() > 12000000) continue;   // 全分辨率已移除
            if ((qint64)s[i].width() * s[i].height() < 5000000) continue;    // 删除 5MP 以下（保证真实有效像素）
#ifdef PCAM_TARGET_N8
            if (!n8SizeOk(s[i])) continue;   // r125-n8：5–9MP（12MP 不再出现）
#endif
            const int mp = (s[i].width() * (qint64)s[i].height() + 500000) / 1000000;
            m_optLabels << QString(U("%1MP")).arg(mp);                  // 只显示像素数
            m_optSizes << s[i];
            if (s[i] == m_resChoice) m_optSel = m_optSizes.size() - 1;
        }
        if (m_resAuto) m_optSel = 0;   // 自动档：高亮“自动”（即使m_resChoice缓存了上次5/8MP的实际值）
        break;
    }
    }
    if (m_optSel < 0) m_optSel = 0;
    m_kinT->stop(); m_kinSurf = 0; m_kinSpeed = 0;                     // 进入页面：停止惯性滚动
    // 初始滚动：让当前选中项停在屏幕水平中轴线（垂直居中 y=180；如曝光 0 档打开即居中）
    m_optSnap = false; m_optSnapTo = 0;
    if (m_optKind != 6) m_optScroll = qBound(-117, m_optSel * 50 - 117, optScrollMax());   // 选项初始就在中心线
    m_surf = SOpt;
    m_clickPageReady = false; m_pressId = 0;
    m_pickNeedMousePress = m_pickNeedTouchBegin = true;   // 旧页的触摸尾部、合成鼠标移动和松手不跨页
#ifdef PCAM_TARGET_N8
    m_resumeT->stop();                   // r123-N8：取消可能残留的 50ms resumeVf
    camSend(m_cam, CamEngine::CmdSetVfPaused, true);            // 用户明确：N8 选项页保持灰色，不恢复实时预览
    if (kind == 1) m_histBins = histBinsFromPreviewFrame(m_frameSnap, m_ev, m_wb);   // 2026-12-25：EV 直方图（灰底静态页，用最后一帧+当前EV/WB增益）
#endif
    update();   // r55：同上，进选项页不再重建 bar/rail
    if (transAnimate) startOptOpenTransition(transFromBg, transFromBar);
#ifdef PCAM_TARGET_N8
    if (kind!=6 && m_fg && m_firstPaintLogged) {
        startUiSlide();
        m_slide.side=(m_slide.page==SOpt);
    }
#endif
    if (kind != 6) { m_wheelWarm.next = 0; queueWheelWarm(); }
}

// r87：选项页滚动上限统一：尺寸页两列按 max(列行数)*44+44-258；普通页按行数*46-302（与 drawOpt 完全一致）
int PCamWindow::optScrollMax() const
{
    if (m_optKind == 6) {
        int n43 = 0, n169 = 0;
        for (int i = 0; i < m_optSizes.size(); i++) {
            if (i == 0) continue;                                   // 自动
            if (m_optSizes[i].width() > m_optSizes[i].height() * 1.6) n169++; else n43++;
        }
        return qMax(0, qMax(n43 + 1, n169) * (36 + 8) + 44 - 258);
    }
    return qMax(-117, (m_optVals.size() - 1) * 50 - 117);   // 滚轮：每个选项都能滚到中心线；小表不能人为截到0
}

int PCamWindow::optAppliedIndex() const
{
    switch (m_optKind) {
    case 0: return m_optVals.indexOf(m_flash);
    case 1: return m_optVals.indexOf(m_ev);
    case 2: return m_optVals.indexOf(m_wb);
    case 3: return m_optVals.indexOf(m_iso);
    case 4: return m_optVals.indexOf(m_nd);
    case 5: return m_optVals.indexOf(m_focus);
    }
    return -1;
}

void PCamWindow::startOptWheelSnap()
{
    if (m_optKind == 6 || m_optVals.isEmpty()) return;
    int i = (m_optScroll + 142) / 50;            // 中心线 y=180 对应 row 中心 (y0=44+19)
    if (i < 0) i = 0;
    if (i >= m_optVals.size()) i = m_optVals.size() - 1;
    m_optSnapTo = i * 50 - 117;
    const int oldScroll = m_optScroll;
    if (i != optAppliedIndex()) {
        // 松手这一瞬间就应用目标值（中心线那个）——不再等吸附动画跑完，取值/对焦立即开始。
        m_optScroll = m_optSnapTo;
        m_optTapFromWheel = true;
        optTap(QPoint(320, 180));
        m_optTapFromWheel = false;
        if (m_surf != SOpt) return;               // optTap 打中空白把页面关了的话，不要再起动画
        m_optScroll = oldScroll;                  // 动画仍从原位置滑到中心线（纯视觉）
        { int oi = (oldScroll + 142) / 50; if (oi < 0) oi = 0; if (oi >= m_optVals.size()) oi = m_optVals.size() - 1; m_optSel = oi; }   // 首帧高亮仍跟随当前滚轮位置
    }
    m_kinSurf = 0; m_kinSpeed = 0;
    if (m_optScroll == m_optSnapTo) {
        m_optSnap = false; m_kinT->stop();
        m_optSel = i;   // 刚才的拖动或 optTap 已请求重绘，完全对齐时不用启动空动画。
        return;
    }
    m_optSnapFrom = m_optScroll;
    m_kinClk.start(); m_optSnap = true;
    m_kinT->start();                              // 16ms 动画到中心线
    GLOG(QString("OPT wheel snap -> %1 (%2)").arg(i).arg(m_optLabels.value(i)));
}

static bool optLabelIsNumeric(const QString &s)
{
    if (s.isEmpty()) return false;
    for (int i = 0; i < s.size(); ++i) {
        const QChar c = s.at(i);
        if (!(c.isDigit() || c == QLatin1Char('+') || c == QLatin1Char('-') || c == QLatin1Char('.') || c == QLatin1Char('%'))) return false;
    }
    return true;
}
// 2026-12-23：非等距滚轮映射——t为距中心的行槽距离(选中=0，相邻=1,2,3)。中心附近最宽、靠边渐紧并贴近上下边缘，同时视觉空隙更均匀：
// 用户忌讳数字4：选中→±1行68px、±1→±2行56px、±2→±3行38px => 累积偏移0/68/124/162（y=180、112/248、56/304、18/342）。
static int optWheelOffsetY(qreal t)
{
    if (t <= 0) return 0;
    if (t <= 1) return qRound(68.0 * t);
    if (t <= 2) return qRound(68.0 + 56.0 * (t - 1));
    return qRound(124.0 + 38.0 * (t - 2));
}
static int optWheelFontPx(qreal t, bool bigNumbers = false)
{
    // 汉字选项46/32/24/18；所有纯数字选项(EV/ISO等)58/38/28/20；槽中心精确取到，拖动中按t平滑过渡
    if (t < 0) t = 0;
    if (bigNumbers) {
        if (t <= 1) return qRound(58.0 - 20.0 * t);
        if (t <= 2) return qRound(38.0 - 10.0 * (t - 1));
        const qreal v = 28.0 - 8.0 * (t - 2);
        return v < 20 ? 20 : qRound(v);
    }
    if (t <= 1) return qRound(46.0 - 14.0 * t);
    if (t <= 2) return qRound(32.0 - 8.0 * (t - 1));
    const qreal v = 24.0 - 6.0 * (t - 2);
    return v < 18 ? 18 : qRound(v);
}

// 只在 GUI 线程准备当前滚轮的字图。低于常规 update 和输入的优先级，每次只处理一行。
// 转场首帧不做额外测字。切页、退后台或已经拖动时终止，事件本身不持有窗口外资源。
void PCamWindow::queueWheelWarm()
{
    if (m_wheelWarm.queued || m_wheelWarm.next >= 7) return;
    if (!m_wheelWarm.type) m_wheelWarm.type = QEvent::registerEventType();
    if (m_wheelWarm.type < QEvent::User) return;
    m_wheelWarm.queued = true;
    QCoreApplication::postEvent(this, new QEvent((QEvent::Type)m_wheelWarm.type), Qt::LowEventPriority - 1);
}

void PCamWindow::customEvent(QEvent *e)
{
    if (e->type() != m_wheelWarm.type) { QWidget::customEvent(e); return; }
    m_wheelWarm.queued = false;
    if (m_surf != SOpt || !m_fg || m_optKind == 6 || m_optTransClosing || m_optSnap ||
        m_touchScrolledList || m_drag || m_optSel < 0) return;
    const int order[] = {0, -1, 1, -2, 2, -3, 3};
    while (m_wheelWarm.next < 7) {
        const int i = m_optSel + order[m_wheelWarm.next++];
        if (i < 0 || i >= m_optLabels.size()) continue;
        wheelImage(i);
        queueWheelWarm();
        break;
    }
}

// 只保留 8 行最大字号白字和一行选中金字。符号单列，EV 数字始终以自身中心对齐。
const QImage &PCamWindow::wheelImage(int i)
{
    WheelSprite &s = m_wheelSprites[i & 7];
    const QString &val = m_optLabels.at(i);
    if (s.label != val || s.white.isNull()) {
        const bool sign = m_optKind == 1 && (val.startsWith(QLatin1Char('+')) || val.startsWith(QLatin1Char('-')));
        s.refPx = optWheelFontPx(0, optLabelIsNumeric(val));
        const QFont font = fntForText(s.refPx, true, val);
        const QFontMetrics fm(font);
        const QString number = sign ? val.mid(1) : val;
        const QRect ink = fm.tightBoundingRect(number);
        const QRect si = sign ? fm.tightBoundingRect(val.left(1)) : QRect();
        s.label = val;
        s.width = ink.width(); s.height = ink.height();
        s.signWidth = sign ? si.width() + 2 : 0;
        s.topPad = sign ? 2 + qMax(0, ink.top() - si.top()) : 2;
        const int bottom = sign ? 2 + qMax(0, si.bottom() - ink.bottom()) : 2;
        const int w = s.width + s.signWidth + 4, h = s.height + s.topPad + bottom;
        s.white = (w <= 360 && h <= 72 && !ink.isEmpty())
            ? QImage(w, h, QImage::Format_ARGB32_Premultiplied) : QImage();
        if (!s.white.isNull()) {
            s.white.fill(0);
            QPainter wp(&s.white); wp.setPen(Qt::white); wp.setFont(font);
            const int y = s.topPad - ink.top();
            wp.drawText(QPoint(2 + s.signWidth - ink.left(), y), number);
            if (sign) wp.drawText(QPoint(2 - si.left(), y), val.left(1));
        }
    }
    if (i != m_optSel || s.white.isNull()) return s.white;
    if (m_wheelGoldLabel != val || m_wheelGold.isNull()) {
        m_wheelGoldLabel = val;
        m_wheelGold = s.white.copy();
        if (!m_wheelGold.isNull()) {
            QPainter tint(&m_wheelGold); tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
            tint.fillRect(m_wheelGold.rect(), kYellow);
        }
    }
    return m_wheelGold;
}

static const char kSizeLabels[] = "尺寸 · 画质|Size & Quality|4:3|16:9|画质|Quality|自动|Auto|标准|Std|高等|High|超精细|Fine|5MP|6MP|7MP|8MP|9MP|10MP|11MP|12MP";
static void sizeCaption(QPainter &p, const QRect &box, const QString &label, int px, const QColor &color)
{
    static const QStringList labels=QString::fromUtf8(kSizeLabels).split(QLatin1Char('|'));
    static const QImage sheet(QString::fromLatin1(":/size_labels.png"));
    const int row=labels.indexOf(label);
    if (row<0 || sheet.size()!=QSize(320,24*labels.size())) {
        txtInkCentered(p,box,label,px,true,color);
        return;
    }
    const int w=qMin(box.width(),160);
    const QRect source((color==kInk?160:0)+(160-w)/2,row*24,w,24);
    p.drawImage(box.topLeft()+QPoint((box.width()-w)/2,(box.height()-24)/2),sheet,source);
}

void PCamWindow::drawOpt(QPainter &p)
{
    // 透明悬浮选项（拍照预览可见）：左上角大标题汉字 + 靠左短胶囊列表 + 上下渐隐
    if (m_optKind == 6) {
        // 尺寸页：4:3 / 16:9 两列，短胶囊（刚好框住文字），只显示 MP
        const int y0 = 92, ih = 36, gap = 8;
        m_optScroll = qBound(0, m_optScroll, optScrollMax());   // r87：统一滚动上限（与 drawOpt 尺寸页原公式一致）
        int i43 = 0, i169 = 0;
        for (int i = 0; i < m_optSizes.size(); i++) {
            int col, row;
            if (i == 0) { col = 0; row = 0; }                       // 自动 → 左列顶
            else if (m_optSizes[i].width() > m_optSizes[i].height() * 1.6) { col = 1; row = i169++; }
            else { col = 0; row = i43++ + 1; }
            const int yy = y0 + row * (ih + gap) - m_optScroll;
            if (yy + ih < 78 || yy > 362) continue;                 // 平滑滚出（与底部一致）
            const QRect r(col == 0 ? 18 : 120, yy, 88, ih);
            const bool cur = i == m_optSel;
            if (cur) plateAmber(p, r, false, 18, kYellow); else plate(p, r, false, 18, kYellow);
            sizeCaption(p, r, m_optLabels[i], 16, cur ? kInk : kCream);
        }
        // 标题与列标题：纯汉字（无胶囊无背景条）；列标题金色
        sizeCaption(p, QRect(0, 8, portrait()?328:640, 34), m_optTitle, 20, kCream);
        sizeCaption(p, QRect(18, 48, 88, 30), U("4:3"), 16, kYellow);
        sizeCaption(p, QRect(120, 48, 88, 30), U("16:9"), 16, kYellow);
        sizeCaption(p, QRect(222, 48, 88, 30), U("画质"), 16, kYellow);
        // 画质列：三个选项（当前项金色高亮）
        { static const char *qn[3] = { "标准", "高等", "超精细" };
          static const int qv[3] = { 80, 90, 100 };
          for (int i = 0; i < 3; i++) {
              const QRect qr(222, 92 + i * 44, 88, 36);
              const bool cur = m_jpegQ == qv[i];
              if (cur) plateAmber(p, qr, false, 18, kYellow); else plate(p, qr, false, 18, kYellow);
              sizeCaption(p, qr, U(qn[i]), 16, cur ? kInk : kCream);
          }
        }
        // （构图选项已移入「设置」页）
        return;
    }
    // 普通选项页：顶部功能名和顶栏全部删掉，只留中心线大字滚轮（2026-12-23：7行，行距50，全屏高度铺开；所有纯数字选项(EV/ISO等)字号58/38/28/20、其它汉字字号46/32/24/18；EV数字部分统一x=320、正负号挂左；其它列整串墨迹中心x=320；y=180选中中心，越靠外越小并渐隐）；空白处点击退出。
    const int n = m_optVals.size();
    m_optScroll = qBound(-117, m_optScroll, optScrollMax());
    static QImage galArrowL(QString::fromLatin1(":/arrow_left_gray.png"));
    static QImage galArrowR(QString::fromLatin1(":/arrow_right_gray.png"));
    p.save();
    p.setClipRect(QRect(0, 0, 640, 360));   // 2026-12-23：7行铺开，使用全屏高度，最外行也能显示
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const int centerY = 180;   // 屏幕几何中心(320,180)：y=180横中线；x=320竖中线
    const qreal optU = (m_optScroll + 117) / 50.0;   // 当前中心索引（可带小数，拖动中连续）
    // 最多七个可见标签。长 EV 列表只遍历中心附近的槽，实际显隐仍由原来的 3.45 判断。
    const int row = (m_optScroll + 117) / 50;
    const int end = qMin(n, row + 5);
    // 刚进页尚未完成预热时，第一帧只使用现成的字图。跳过多档时每帧最多补一行。
    bool allowNewSprite = !m_wheelWarm.queued;
    for (int i = qMax(0, row - 3); i < end; i++) {
        const qreal optDelta = (qreal)i - optU, optT = qAbs(optDelta);
        if (optT > 3.45) continue;   // 选中±0..±3行可见；再外的行滚入/滚出
        const int cy = centerY + (optDelta < 0 ? -optWheelOffsetY(optT) : optWheelOffsetY(optT));
        const int d = qAbs(cy - centerY);
        const QString &val = m_optLabels.at(i);
        const int fs = optWheelFontPx(optT, optLabelIsNumeric(val));   // EV/ISO数字58/38/28/20；汉字46/32/24/18
        int alpha = 255;
        alpha = qBound(0, 255 * (200 - d) / 200, 255);   // 越靠边越淡：偏移68≈168,124≈97,162≈48
        QColor col = (i == m_optSel) ? kYellow : QColor(255, 255, 255);
        col.setAlpha(alpha);
        // 只按 (行槽,字号) 缓存测量结果。重开页清空，标签变化或滚动跨槽自动重测。
        const bool evSigned = (m_optKind == 1 && (val.startsWith(QLatin1Char('+')) || val.startsWith(QLatin1Char('-'))));
        // 拖动、吸附的中间帧沿用原字号曲线，最大字号字图只做平滑缩小。
        // 停稳和内存不足时走下方原生绘制，不把取景、直方图或箭头烘进字图。
        const WheelSprite &s = m_wheelSprites[i & 7];
        const bool cached = s.label == val && !s.white.isNull();
        if ((m_touchScrolledList || m_drag || m_optSnap) && (m_optScroll + 117) % 50 && (cached || allowNewSprite)) {
            if (!cached) allowNewSprite = false;
            const QImage &glyph = wheelImage(i);
            if (!glyph.isNull()) {
                const qreal scale = qreal(fs) / s.refPx;
                const qreal x = 320 - (s.width * 0.5 + s.signWidth) * scale;
                const qreal y = cy - s.height * 0.5 * scale;
                const qreal opacity = p.opacity();
                p.setOpacity(opacity * alpha / 255.0);
                p.drawImage(QRectF(x - 2 * scale, y - s.topPad * scale, glyph.width() * scale, glyph.height() * scale), glyph);
                p.setOpacity(opacity);
                if (i == m_optSel) {
                    const int right = qRound(320 + s.width * scale * 0.5);
                    const int ah = 20, gap = 26, ay = centerY - ah / 2;
                    const int awL = galArrowL.isNull() ? 14 : ah * galArrowL.width() / galArrowL.height();
                    const int awR = galArrowR.isNull() ? 14 : ah * galArrowR.width() / galArrowR.height();
                    if (!galArrowR.isNull()) p.drawImage(QRect(qRound(x) - gap - awR, ay, awR, ah), galArrowR);
                    if (!galArrowL.isNull()) p.drawImage(QRect(right + gap, ay, awL, ah), galArrowL);
                }
                continue;
            }
        }
        WheelText &text = m_optRows[((i & 7) << 6) | fs];
        if (text.label != val) {
            text.font = fntForText(fs, true, val);
            const QFontMetrics fm(text.font);
            text.number = evSigned ? val.mid(1) : val;
            text.sign = evSigned ? val.left(1) : QString();
            text.ink = fm.tightBoundingRect(text.number);
            if (evSigned) text.signInk = fm.tightBoundingRect(text.sign);
            text.label = val;
        }
        p.setFont(text.font); p.setPen(col);
        // EV 数字共用中轴，符号单独挂左。颜色、渐隐和箭头位置随当前触点逐帧更新。
        if (evSigned) {
            const QString &sign = text.sign, &num = text.number;
            const QRect &nb = text.ink, &sb = text.signInk;
            const int dy = qRound(cy - nb.top() - nb.height() / 2.0);
            const int dx = qRound(320 - nb.left() - nb.width() / 2.0);
            const int gapSign = 2;
            const int sx = qRound(320 - nb.width() / 2.0 - gapSign - sb.left() - sb.width());
            uiInk(p,QPoint(dx, dy), num);   // 所有EV数字部分共同轴x=320
            uiInk(p,QPoint(sx, dy), sign);  // 符号固定挂数字左侧
            if (i == m_optSel) {
                const int leftInk = qRound(320 - nb.width() / 2.0 - gapSign - sb.width());
                const int rightInk = qRound(320 + nb.width() / 2.0);
                const int ah = 20, gap = 26;
                const int awL = galArrowL.isNull() ? 14 : ah * galArrowL.width() / galArrowL.height();
                const int awR = galArrowR.isNull() ? 14 : ah * galArrowR.width() / galArrowR.height();
                const int ay = centerY - ah / 2;
                // 2026-12-23：箭头按实际墨迹左右边界各留26px，左右距离严格一致（符号挂左后不再用居中对称的假边界）
                if (!galArrowR.isNull()) p.drawImage(QRect(leftInk - gap - awR, ay, awR, ah), galArrowR);
                if (!galArrowL.isNull()) p.drawImage(QRect(rightInk + gap, ay, awL, ah), galArrowL);
            }
            continue;
        }
        const QRect &bb = text.ink;
        uiInk(p,QPoint(qRound(320 - bb.left() - bb.width() / 2.0), qRound(cy - bb.top() - bb.height() / 2.0)), val);   // 其它列整串墨迹bbox中心x=320、垂直居中
        if (i == m_optSel) {
            const int leftInk = qRound(320 - bb.width() / 2.0), rightInk = qRound(320 + bb.width() / 2.0);
            const int ah = 20, gap = 26;
            const int awL = galArrowL.isNull() ? 14 : ah * galArrowL.width() / galArrowL.height();
            const int awR = galArrowR.isNull() ? 14 : ah * galArrowR.width() / galArrowR.height();
            const int ay = centerY - ah / 2;
            if (!galArrowR.isNull()) p.drawImage(QRect(leftInk - gap - awR, ay, awR, ah), galArrowR);
            if (!galArrowL.isNull()) p.drawImage(QRect(rightInk + gap, ay, awL, ah), galArrowL);
        }
    }
    p.restore();
    if (m_optKind == 1) {
        // Undo the upright wheel's offset before anchoring the graph to the screen.
        p.save();
        if (portrait()) p.translate(140,-140);
        p.translate(10,8); drawEvHistogram(p, m_histBins);
        p.restore();
    }
    // （辅助对焦开关已移入「设置」页）
}

// ================================================================ 2026-12-25 option-page 400ms OutCubic transition
// 保留现有界面/交互与页面最终状态，只在现有 SMain ↔ SOpt 切换外叠一层预渲染快照补间。
// 打开：左栏右移96px并淡出 + 滚轮层从左120px滑入；背景由主界面控制层淡到 N8 灰底。关闭反向。
static QRect cropImageToOpaque(QImage &img)
{
    if (img.isNull()) return QRect();
    const int w = img.width(), h = img.height();
    const QImage::Format f = img.format();
    if (f != QImage::Format_ARGB32_Premultiplied && f != QImage::Format_ARGB32) return QRect(0, 0, w, h);
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = 0; y < h; ++y) {
        const QRgb *ln = (const QRgb *)img.constScanLine(y);
        for (int x = 0; x < w; ++x) {
            if (qAlpha(ln[x]) != 0) { if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
        }
    }
    if (x1 < x0) { img = QImage(); return QRect(); }
    const QRect r(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
    if (r != QRect(0, 0, w, h)) img = img.copy(r);
    return r;
}

QImage PCamWindow::renderOptionWheelOverlay()
{
    m_vfHist.transition=(portrait() && m_optKind==1)?m_histBins:QByteArray();
    QImage w(640, 360, QImage::Format_ARGB32_Premultiplied);
    w.fill(0);
    QPainter p(&w);
    drawOpt(p);
    p.end();
    m_optTransWheelRect = cropImageToOpaque(w);   // 2026-12-26：只保留实际字/箭头/直方图包围盒，减少 per-frame 透明混合面积
    return w;
}

void PCamWindow::captureOptionTransitionLayers(QImage &bg, QImage &wheel)
{
    bg = QImage(640, 360, QImage::Format_RGB32);   // N8 选项页保持既定灰底
    bg.fill((uint)qRgb(0x18, 0x18, 0x18));
    wheel = renderOptionWheelOverlay();
}

void PCamWindow::captureMainTransitionLayers(QImage &bg, QImage &bar)
{
    if (m_barDirty) buildBar();
    if (m_railDirty) buildRail();
    bar = m_bar;
    m_optTransBarRect = cropImageToOpaque(bar);   // 2026-12-26：裁掉透明边（实际仅 x6..62）
    bg = QImage(640, 360, QImage::Format_ARGB32_Premultiplied);
    bg.fill(kInk.rgb());
    QPainter p(&bg);
    drawVf(p);
    drawOverlays(p);
    p.drawImage(480, 0, m_rail);
}

void PCamWindow::startOptOpenTransition(const QImage &fromBg, const QImage &fromBar)
{
    if (fromBg.isNull() || fromBar.isNull()) return;
    if (m_optTrans) finishOptTransition();
    m_optTransFromBg = fromBg;
    m_optTransBar = fromBar;
    captureOptionTransitionLayers(m_optTransToBg, m_optTransWheel);
    m_optTransClosing = false;
    m_optTransPrepared = false;
    m_optTransClock.start();
    m_optTransFrames = 0; m_optTransLastMs = 0; m_optTransMaxGap = 0;
    m_optTrans = true;
    m_inputBlockedUntil = qMax(m_inputBlockedUntil, QDateTime::currentMSecsSinceEpoch() + 430);
    m_optTransT->start();
    update();
    GLOG(QString("OPTRAN open start kind=%1 dur=400").arg(m_optKind));
}

void PCamWindow::prepareOptCloseTransition()
{
    if (m_optTrans) finishOptTransition();
    captureOptionTransitionLayers(m_optTransFromBg, m_optTransWheel);
    captureMainTransitionLayers(m_optTransToBg, m_optTransBar);
    m_optTransClosing = true;
    m_optTransPrepared = true;
    GLOG(QString("OPTRAN close prepared kind=%1").arg(m_optKind));
}

void PCamWindow::startPreparedOptCloseTransition()
{
    if (!m_optTransPrepared) return;
    m_optTransPrepared = false;
    m_optTransClosing = true;
    m_optTransClock.start();
    m_optTransFrames = 0; m_optTransLastMs = 0; m_optTransMaxGap = 0;
    m_optTrans = true;
    m_inputBlockedUntil = qMax(m_inputBlockedUntil, QDateTime::currentMSecsSinceEpoch() + 430);
    m_optTransT->start();
    update();
    GLOG("OPTRAN close start dur=400");
}

void PCamWindow::finishOptTransition()
{
    if (m_optTransT) m_optTransT->stop();
    const bool wasClosing = m_optTransClosing;
    m_optTrans = false;
    m_optTransPrepared = false;
    m_optTransFromBg = QImage(); m_optTransToBg = QImage(); m_optTransWheel = QImage(); m_optTransBar = QImage();
    update();
    GLOG(QString("OPTRAN abort closing=%1").arg(wasClosing ? 1 : 0));
}

void PCamWindow::onOptTransTick()
{
    if (!m_optTrans) { m_optTransT->stop(); return; }
    const qint64 el = m_optTransClock.elapsed();
    if (el >= 400) {
        const bool wasClosing = m_optTransClosing;
        m_optTransT->stop();
        m_optTrans = false;
        m_optTransPrepared = false;
        m_optTransFromBg = QImage(); m_optTransToBg = QImage(); m_optTransWheel = QImage(); m_optTransBar = QImage();
        const int fr = m_optTransFrames;
        GLOG(QString("OPTRAN end closing=%1 elapsed=%2 frames=%3 avgGap=%4ms maxGap=%5ms").arg(wasClosing ? 1 : 0).arg(el).arg(fr).arg(fr > 1 ? (el / (fr - 1)) : 0).arg((int)m_optTransMaxGap));
        update();
        return;
    }
    update();
}

void PCamWindow::drawOptTransition(QPainter &p)
{
    const qint64 nowMs = m_optTransClock.elapsed();
    if (m_optTransFrames > 0) {
        const qint64 gap = nowMs - m_optTransLastMs;
        if (gap > m_optTransMaxGap) m_optTransMaxGap = gap;
    }
    m_optTransLastMs = nowMs;
    ++m_optTransFrames;
    const qreal raw = qBound((qreal)0.0, (qreal)nowMs / (qreal)400.0, (qreal)1.0);
    const qreal u = 1.0 - raw;
    const qreal t = 1.0 - u * u * u;   // Easing.OutCubic
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setRenderHint(QPainter::SmoothPixmapTransform, false);
    // 2026-12-26：只在最后 28% 交叉淡背景（前进→目标），前段直接画源背景（省一整屏 alpha blend，808 显著减负）
    const qreal bgMix = qBound((qreal)0.0, (t - (qreal)0.72) / (qreal)0.28, (qreal)1.0);
    if (bgMix <= 0.0) {
        if (!m_optTransFromBg.isNull()) p.drawImage(0, 0, m_optTransFromBg);
    } else if (bgMix >= 1.0) {
        if (!m_optTransToBg.isNull()) p.drawImage(0, 0, m_optTransToBg);
    } else {
        if (!m_optTransToBg.isNull()) p.drawImage(0, 0, m_optTransToBg);
        if (!m_optTransFromBg.isNull()) { p.setOpacity(1.0 - bgMix); p.drawImage(0, 0, m_optTransFromBg); }
    }
    p.setOpacity(1.0);
    if (portrait()) { p.setWorldTransform(m_ui.transform(),true); p.translate(0,m_ui.barOffset()); }
    const qreal barOp = m_optTransClosing ? t : (1.0 - t);
    if (barOp > 0.0 && !m_optTransBar.isNull() && !m_optTransBarRect.isEmpty()) {
        const int bdx = m_optTransClosing ? qRound(96.0 * (1.0 - t)) : qRound(96.0 * t);
        p.setOpacity(barOp);
        p.drawImage(bdx + m_optTransBarRect.x(), m_optTransBarRect.y(), m_optTransBar);
    }
    if (portrait()) p.translate(m_optKind==6?16:-140,140-m_ui.barOffset());
    const qreal wheelOp = m_optTransClosing ? (1.0 - t) : t;
    if (wheelOp > 0.0 && !m_optTransWheel.isNull() && !m_optTransWheelRect.isEmpty()) {
        const int wdx = m_optTransClosing ? qRound(-120.0 * t) : qRound(-120.0 * (1.0 - t));
        p.setOpacity(wheelOp);
        p.drawImage(wdx + m_optTransWheelRect.x(), m_optTransWheelRect.y(), m_optTransWheel);
    }
    p.restore();
}

void PCamWindow::optTap(const QPoint &pt)
{
    GLOG(QString("OPT tap kind=%1 %2,%3").arg(m_optKind).arg(pt.x()).arg(pt.y()));
    if (m_optKind == 6) {
        // 画质列（第三列）：点击即选，不退出页面
        { static const int qv[3] = { 80, 90, 100 };
          for (int i = 0; i < 3; i++) {
              if (QRect(222, 92 + i * 44, 88, 36).contains(pt)) {
                  m_jpegQ = qv[i];
                  camSend(m_cam, CamEngine::CmdSetJpegQuality, qv[i]);              // 画质立即作用于相机直出 JPEG（此前仅 LUT 冲洗生效）
                  saveSettings();
                  dirtyAll();
                  return;
              }
          }
        }
        // （构图选项已移入「设置」页）
        const int y0 = 92, ih = 36, gap = 8;
        int i43 = 0, i169 = 0;
        for (int i = 0; i < m_optSizes.size(); i++) {
            int col, row;
            if (i == 0) { col = 0; row = 0; }
            else if (m_optSizes[i].width() > m_optSizes[i].height() * 1.6) { col = 1; row = i169++; }
            else { col = 0; row = i43++ + 1; }
            const int yy = y0 + row * (ih + gap) - m_optScroll;
            if (yy + ih < 78 || yy > 362) continue;   // v83：与drawOpt一致，滚出视口的尺寸行不可点中
            if (QRect(col == 0 ? 18 : 120, yy, 88, ih).contains(pt)) {
                GLOG(QString("SIZE CHOICE %1x%2 -> %3x%4 (aspect %5)")
                     .arg(m_resChoice.width()).arg(m_resChoice.height())
                     .arg(m_optSizes[i].width()).arg(m_optSizes[i].height()).arg(m_aspect));
                m_resChoice = m_optSizes[i];
                m_resAuto = (i == 0);   // 选“自动”恢复自动尺寸：夜景自动5MP；其余显式档立即固定
                if (m_resChoice.isValid()) m_aspect = (m_resChoice.width() > m_resChoice.height() * 1.6) ? 1 : 0;
                saveSettings();
                // r20：不再先 closeEngines() 再等 10ms 二次 open（两次状态跳变 + 中间窗口易出岔子）；
                // 直接 openEngine() → m_cam->open(want) 内部自带 teardown，一步完成切换。
                // 换尺寸后 AF 要回到同一套干净状态：取消/清理残留，ROI 与焦点区间都由引擎重开后的同一流程重建。
                camSend(m_cam, CamEngine::CmdCancelAf);
                m_afRetargetPending = false; m_af = 0; m_afRetry = 0; m_afFallback = false; m_afFallbackOk = false;
                m_afPt = QPoint(); m_afHasPoint = false; m_shootAfterAf = false; m_mfOn = false; m_resizeTries = 0; m_resizeGaveUp = false;
                if (m_afLightTmp) { m_afLightTmp = false; camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired()); }
                camSend(m_cam, CamEngine::CmdResetFocusPoint);
#ifdef PCAM_TARGET_N8
                if (m_camState == CamEngine::Ready || m_camState == CamEngine::Failed) { m_openPending = true; QTimer::singleShot(10, this, SLOT(openEngineDeferred())); }   // r123-N8 + v83：Failed也尝试重开；10ms窗口同样锁m_openPending
#else
                if (m_camState == CamEngine::Ready) { m_openPending = true; QTimer::singleShot(10, this, SLOT(openEngineDeferred())); }   // v82
#endif
                openSurface(SMain);
                QTimer::singleShot(400, this, SLOT(afRelock()));   // 同尺寸重选不会触发 Ready，也要重新 AF
                return;
            }
        }
        openSurface(SMain);                                     // 点击空白处关闭
        return;
    }
    const QPoint hitPt = pt;
    // 2026-12-25：默认重置热区从两侧小三角改为“两个三角箭头中间”的选中项中心行。单击当前选中项 → 回默认0档。
    // 注意：滚轮吸附/惯性收尾会程序化调用 optTap(QPoint(320,180)) 应用中心项，必须用 m_optTapFromWheel 放过，
    //       否则滑动一下就会把刚选中的值又重置成默认。
    bool centerReset = false;
    // 2026-12-25：滚轮吸附/惯性动画进行时不算“单击选中项”，避免动画中途触摸被误判回默认。
    if (!m_optTapFromWheel && !m_optSnap && !(m_kinSurf == 1 && m_kinT && m_kinT->isActive()) && m_optSel >= 0 && m_optSel < m_optVals.size()) {
        const qreal au = (m_optScroll + 117) / 50.0;
        const qreal at = qAbs((qreal)m_optSel - au);
        if (at <= 0.05) {   // 选中项已停在中心线（静止/吸附完成）；滑动拖动中不触发
            const QString av = m_optLabels.value(m_optSel);
            const int afs = optWheelFontPx(0, optLabelIsNumeric(av));
            const QFontMetrics afm(fntForText(afs, true, av));
            int lx = 320, rx = 320;
            const bool evSignedA = (m_optKind == 1 && (av.startsWith(QLatin1Char('+')) || av.startsWith(QLatin1Char('-'))));
            if (evSignedA) {
                const QRect nb = afm.tightBoundingRect(av.mid(1)), sb = afm.tightBoundingRect(av.left(1));
                lx = qRound(320 - nb.width() / 2.0 - 2 - sb.width()); rx = qRound(320 + nb.width() / 2.0);
            } else {
                const int aw = afm.tightBoundingRect(av).width(); lx = 320 - aw / 2; rx = 320 + aw / 2;
            }
            const int gap = 26;   // 与绘制箭头时距文字墨迹的间距一致
            const QRect middle(lx - gap, 146, (rx + gap) - (lx - gap), 68);   // 两箭头之间整块中心行（y=146..214）
            if (middle.contains(hitPt)) centerReset = true;
        }
    }
    // 2026-12-25：两侧小三角的“回默认”保留，且热区比原来(±7/±8)再向外扩4px → ±11/±12。
    bool arrowReset = false;
    if (!m_optTapFromWheel && m_optSel >= 0 && m_optSel < m_optVals.size()) {
        const qreal au = (m_optScroll + 117) / 50.0;
        const qreal at = qAbs((qreal)m_optSel - au);
        if (at <= 3.45) {
            const QString av = m_optLabels.value(m_optSel);
            const int afs = optWheelFontPx(at, optLabelIsNumeric(av));
            const QFontMetrics afm(fntForText(afs, true, av));
            int lx = 320, rx = 320;
            const bool evSignedA = (m_optKind == 1 && (av.startsWith(QLatin1Char('+')) || av.startsWith(QLatin1Char('-'))));
            if (evSignedA) {
                const QRect nb = afm.tightBoundingRect(av.mid(1)), sb = afm.tightBoundingRect(av.left(1));
                lx = qRound(320 - nb.width() / 2.0 - 2 - sb.width()); rx = qRound(320 + nb.width() / 2.0);
            } else {
                const int aw = afm.tightBoundingRect(av).width(); lx = 320 - aw / 2; rx = 320 + aw / 2;
            }
            const int ah = 20, gap = 26;
            const int awL = 35 * ah / 60, awR = 35 * ah / 60;
            const int ay = 180 - ah / 2;
            QRect arR(rx + gap, ay, awL, ah), arL(lx - gap - awR, ay, awR, ah);   // 与绘制同样按实际墨迹边界等距
            arR.adjust(-11, -12, 11, 12); arL.adjust(-11, -12, 11, 12);   // 2026-12-25：原±7/±8 基础上每边再扩4px
            if (arR.contains(hitPt) || arL.contains(hitPt)) arrowReset = true;
        }
    }
    int bestI = -1; qreal bestD = 1000000.0;
    {
        const qreal ou = (m_optScroll + 117) / 50.0;
        for (int i = 0; i < m_optVals.size(); i++) {
            const qreal od = (qreal)i - ou, ot = qAbs(od);
            if (ot > 3.45) continue;
            const int cy = 180 + (od < 0 ? -optWheelOffsetY(ot) : optWheelOffsetY(ot));
            const QString val = m_optLabels.value(i);
            const int fs = optWheelFontPx(ot, optLabelIsNumeric(val));
            const QRect bb = QFontMetrics(fntForText(fs, true, val)).tightBoundingRect(val);
            const QRect hr(320 - bb.width() / 2 - 28, cy - bb.height() / 2 - 3, bb.width() + 56, bb.height() + 6);   // 与绘制同映射/同字号，EV符号挂左/大字号均易点中
            if (hr.contains(hitPt) && ot < bestD) { bestD = ot; bestI = i; }   // 墨迹框重叠时取离中线最近
        }
    }
    if (arrowReset) {
        bestI = m_optVals.indexOf(0);         // 点击任意一侧小三角 → 回到默认0档（两侧功能保留）
        if (bestI >= 0) { m_optScroll = bestI * 50 - 117; GLOG(QString("OPT arrow reset -> %1 (%2)").arg(bestI).arg(m_optLabels.value(bestI))); }
    } else if (centerReset) {
        bestI = m_optVals.indexOf(0);         // 单击选中项中心位置 → 回到默认0档（仍走下面统一的应用/保存流程）
        if (bestI >= 0) { m_optScroll = bestI * 50 - 117; GLOG(QString("OPT center reset -> %1 (%2)").arg(bestI).arg(m_optLabels.value(bestI))); }
    }
    if (bestI >= 0) {
        const int i = bestI;
        {
            const int v = m_optVals[i];
            if (i == optAppliedIndex()) {       // 已经是当前值：不重复下发，只确保它居中
                m_optSel = i; m_optScroll = i * 50 - 117; update(); return;
            }
            bool kickVf = false, kickFocus = false;                     // ISO restart / AF after focus-mode change
            switch (m_optKind) {
            case 0: m_flash = v; camSend(m_cam, CamEngine::CmdSetFlash, v); break;
            case 1: m_ev = v; camSend(m_cam, CamEngine::CmdSetEv, v);
#ifdef PCAM_TARGET_N8
                    if (m_optKind == 1) m_histBins = histBinsFromPreviewFrame(m_frameSnap, m_ev, m_wb);   // 灰底 EV 页：按新 EV 增益重算静态直方图
#endif
                    break;                   // 曝光：软件增益实时预览
            case 2: m_wb = v; camSend(m_cam, CamEngine::CmdSetWb, v); break;                   // 白平衡：软件增益实时预览
            case 3: m_iso = v; camSend(m_cam, CamEngine::CmdSetIso, v); m_isoSimActive = true; m_isoClock.start(); break;  // ISO：软件瞬时预览；不再每次换档 pause VF 600ms
            case 4: m_nd = v; if (m_ndAvailSnap != 0 && m_camState == CamEngine::Ready) { static const int nm[3] = { 0x01, 0x02, 0x20 }; camSend(m_cam, CamEngine::CmdNdSet, nm[v]); } break;
            case 5: {
                m_focus = v;
                if (m_focus == 0x20 || m_focus == 0x40) { m_afHasPoint = false; camSend(m_cam, CamEngine::CmdResetFocusPoint); }
                camSend(m_cam, CamEngine::CmdSetFocusRange, v);                                    // 焦段偏置：特写=近距优先，超焦/无穷远=远距优先
                camSend(m_cam, CamEngine::CmdCancelAf);
                m_af = 0;
                kickFocus = true;                                           // 不等待：本次选择内立即发起 Single AF
                break;
            }
            }
            // 选择后【不退出】页面：参数已实时下发引擎，背景实时预览立即显示效果
            m_optSel = i; m_optScroll = i * 50 - 117;
            // The camera command has already been sent. Coalesce only persistence.
            scheduleSaveSettings();
            if (kickVf && m_camState == CamEngine::Ready) {
                camSend(m_cam, CamEngine::CmdSetVfPaused, true);                                   // 停取景器
                QTimer::singleShot(600, this, SLOT(resumeVf()));             // 600ms 后重启：AE 重新测光，ISO 效果立即呈现
            }
            dirtyAll();
            if (kickFocus) { GLOG("OPT focus range -> AF immediately (no 400ms wait)"); afRelock(); }
            return;
        }
    }
    openSurface(SMain);                                         // 点击非文字空白处退出（恢复旧行为）
}

// ================================================================ 设置页（v1.2-beta：两栏式，逻辑参考 LUT 库）
// 左列：设置项（第一列拉长）；第二列：当前项的选项/开关；最右：当前项说明
static const char *kSetNames[SetCount] = { "拍照模式", "辅助对焦", "构图", "延时拍照", "屏幕常亮", "屏幕方向", "取景区直方图", "噪点开关", "图库入口", "存图位置", "对焦提示音", "快门声", "语言", "运行日志", "导出诊断日志" };
static const char *kSetDesc[SetCount] = {
#ifdef PCAM_TARGET_N8
    "切换拍摄模式。\n拍照：标准自动曝光。\n夜景：夜景曝光程序，暗处更亮，自动联动辅助对焦灯。",
#else
    "切换拍摄模式。\n拍照：标准自动曝光。\n夜景：夜景曝光程序，暗处更亮，自动联动辅助对焦灯与 5MP 超采样。",
#endif
    "辅助对焦灯开关。\n打开：夜景模式下每次对焦都亮灯辅助合焦；拍照模式下仅触摸对焦瞬间亮灯。\n关闭：对焦灯始终不亮。",
    "取景画面上的构图参考线：\n无 / 井字 / 螺旋 / 黄金 / 十字。",
    "延时拍照：按下快门后倒计时 3 / 5 / 9 秒再拍。\n等待期间自动对好焦；再按一次快门可取消。",
    "屏幕常亮：打开后每秒重置一次活动计时，防止自动熄屏变暗。\n屏幕亮度由系统管控（本应用没有权限调高，保持原亮度）；只在应用前台生效，关闭/切后台即停止。",
    "自动方向随手机转动。锁定后界面保持所选方向，拍摄方向仍由传感器判断。",
    "打开后在取景区左上方显示亮度分布。关闭后仅在曝光补偿页显示。",
    "打开后，正档锐化并加颗粒。\n关闭后，正档只锐化。\n零档和负档不变。",
    "素材库按钮的入口：\n内置素材库 / 系统多媒体资料 / 最新拍摄（用系统多媒体资料打开最新一张照片）。",
    "照片的保存位置：自动判断 → 优先储存卡；也可固定手机内存或储存卡。",
    "对焦成功后的提示音：关闭 / 低 / 中 / 高。",
    "拍照时的官方快门声开关。\n打开：每次按下快门后播放系统 capture.wav。\n关闭：拍照不播放快门声；对焦提示音不受影响。",
    "界面语言：中文 / English。\n切换后立即生效，设置会记住。",
    "运行日志开关。\n启用：照旧记录运行日志，便于排查问题。\n关闭：全局停止日志记录（所有线程都不再写，导出也不可用）；已有日志文件保留，下次启动仍保持关闭。",
    "导出诊断日志：把运行日志与当前状态快照保存到 E:/Pcam/diag/ 目录。\n需先打开「运行日志」。"
};
static const int kSetY0 = 54, kSetIH = 38, kSetGap = 8;   // 末行下方预留 16px

// 2026-12-23：设置说明文字改为14px并手动换行+额外2px行距，解决过小过挤（中文按字宽逐字换行，保留显式换行）
// Only the final CJK glyph in this 18 px label needs subpixel fitting.
// Keep the full title's ink bounds, normal baseline, original advances and hit box.
static bool drawAfSoundTitle(QPainter &p, const QRect &r, const QString &title, bool selected)
{
    if (g_uiEn || !title.endsWith(QChar(0x97F3))) return false;
    const QFont face=fntForText(18,true,title);
    const QFontMetrics fm(face,p.device());
    const QRect br=fm.tightBoundingRect(title);
    if (br.isEmpty()) return false;
    const QColor color=selected ? kInk : kCream;
    struct Slot { QFont face; QImage glyph; };
    static Slot slotsAf[2];
    Slot &item=slotsAf[selected ? 1 : 0];
    if (item.glyph.isNull() || item.face!=face) {
        QFont large=face;
        large.setPixelSize(72);
        large.setStyleStrategy(QFont::PreferAntialias);
        QImage high(88,96,QImage::Format_ARGB32_Premultiplied);
        if (high.isNull()) return false;
        high.fill(0);
        QPainter hp(&high);
        if (!hp.isActive()) return false;
        hp.setFont(large); hp.setPen(color);
        hp.setRenderHint(QPainter::TextAntialiasing,true);
        // At 18 px the first horizontal falls between rows. Move the
        // supersampled baseline up 2/4 px to keep that stroke on one row.
        hp.drawText(QPoint(8,72-2),title.right(1)); hp.end();
        QImage glyph=high.scaled(22,24,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
        if (glyph.isNull()) return false;
        item.glyph=glyph; item.face=face;
    }
    const QPoint base(r.x()+(r.width()-br.width()+1)/2-br.x(),
                      r.y()+(r.height()-br.height()+1)/2-br.y());
    const QString prefix=title.left(title.size()-1);
    p.save(); p.setFont(face); p.setPen(color);
    p.drawText(base,prefix);
    p.drawImage(base+QPoint(fm.width(prefix)-2,-18),item.glyph);
    p.restore();
    return true;
}

static void drawSettingsDescWrap(QPainter &p, const QRect &rect, const QString &text, int px, int extraLeading, bool notice = false)
{
    QFont f = fntForText(px, false, text);
    QFontMetrics fm(f, p.device());
    // Keep the description and the status separate so a visible status never evicts the wrapped description.
    struct Wrap { QString text; int width, size, extra; QFont font; QStringList lines;
        Wrap() : width(-1), size(-1), extra(-1) {} };
    static Wrap cache[2];
    Wrap &part=cache[notice ? 1 : 0];
    QStringList &cLines=part.lines;
    if (part.text!=text || part.width!=rect.width() || part.size!=px || part.extra!=extraLeading || part.font!=f) {
        part.text=text; part.width=rect.width(); part.size=px; part.extra=extraLeading;
        part.font=f; cLines.clear();
        const QStringList paras = text.split(QLatin1Char('\n'));
        for (int pi = 0; pi < paras.size(); ++pi) {
            QString para = paras.at(pi);
            if (notice && fm.width(para)>rect.width()-3) {
                const int file=para.lastIndexOf(QLatin1String("pcam_diag_"));
                if (file>=0 && fm.width(para.left(file+10))<=rect.width()-3) {
                    cLines<<para.left(file+10); para=para.mid(file+10);
                }
            } QString line;
            for (int i = 0; i < para.size(); ++i) {
                const QString cand = line + para.at(i);
                if (!line.isEmpty() && fm.width(cand) > rect.width()) {
                    int cut=g_uiEn ? cand.lastIndexOf(QLatin1Char(' ')) : -1;
                    if (cut>0) { cLines<<cand.left(cut); line=cand.mid(cut+1); }
                    else { cLines<<line; line=QString(para.at(i)); }
                }
                else line = cand;
            }
            if (!line.isEmpty()) cLines << line;
            if (para.isEmpty()) cLines << QString();
        }
    }
    p.save(); p.setFont(f); p.setPen(notice ? kYellow : kCream); p.setClipRect(rect, Qt::IntersectClip);
    int y = rect.top(); const int lh = fm.height() + extraLeading;
    for (int i = 0; i < cLines.size(); ++i) {
        if (!cLines.at(i).isEmpty()) uiInk(p,QPoint(rect.left(), y + fm.ascent()), cLines.at(i));
        y += lh; if (y > rect.bottom()) break;
    }
    p.restore();
}

void PCamWindow::drawSettings(QPainter &p)
{
    // 左列滚动只重画一个连续矩形；其它区域有脏区时仍走完整路径。
    const bool leftOnly = p.hasClipping() && settingsScrollRect(portrait()).contains(p.clipRegion().boundingRect());
    p.fillRect(portrait()?QRect(0,0,360,640):rect(), QColor(0x12, 0x12, 0x12));
    if (!leftOnly) header(p, U("设置"),true,true,portrait()?360:640);
    const int step = kSetIH + kSetGap;
    const int yy0 = kSetY0 - m_setScroll;   // v18：滚动偏移
    p.save(); p.setClipRect(QRect(0, 50, 360, portrait() ? 590 : 310), Qt::IntersectClip);
    // 左列：设置项（r2：列宽缩短 2/5 = 126，与右列拉开层级）——2026-12-24：11行预渲染到缓存图，滚动仅贴图
    const int leftH = SetCount * step;
    const bool rebuild=m_setLeftCache.size()!=QSize(140,leftH);
    if (rebuild || m_setLeftSel!=m_setSel) {
        if (rebuild) {
            m_setLeftCache = QImage(140, leftH, QImage::Format_ARGB32_Premultiplied);
            m_setLeftCache.fill(0);
        }
        QPainter sp(&m_setLeftCache);
        for (int i = 0; i < SetCount; i++) {
            if (!rebuild) {
                if (i!=m_setLeftSel && i!=m_setSel) continue;
                // Clear antialiased edges before recolouring either of the two changed rows.
                sp.setCompositionMode(QPainter::CompositionMode_Source);
                sp.fillRect(QRect(0,i*step,140,step),Qt::transparent);
                sp.setCompositionMode(QPainter::CompositionMode_SourceOver);
            }
            const QRect r(12, i * step, 126, kSetIH);   // 2026-12-24：离屏幕边缘留12px空隙
            const bool cur = (i == m_setSel);
            if (cur) plateAmber(sp, r, false, 16, kYellow); else plate(sp, r, false, 16, kYellow);
            const QString label=U(kSetNames[i]);
            if (i!=SetAfSound || !drawAfSoundTitle(sp,r,label,cur))
                txtInkCentered(sp,r,label,18,true,cur?kInk:kCream);
        }
        m_setLeftSel = m_setSel;
    }
    p.drawImage(QPoint(0, yy0), m_setLeftCache);
    if (leftOnly) { p.restore(); return; }
    // 第二列：当前设置项的选项 / 开关 / 操作按钮（r3：选项统一灰底无描边；文字左对齐，选中文字金色 +
    // 按钮右侧纯扁平圆点（选中金 / 未选灰））
    const int x2 = 148, w2 = 200;
    int optionRows = 1;
    if (m_setSel < 0) { /* r97：未选择设置项 → 右列留空 */ }
    else if (m_setSel == SetDiag) {
        const QRect r(x2, kSetY0, w2, kSetIH);
        plateFlat(p, r, false);
        txtInkCentered(p, r, U("导出日志"), 15, false, kCream);
    } else {
        QStringList lab; int sel = -1;
        switch (m_setSel) {
        case SetMode: lab << U("拍照") << U("夜景"); sel = m_mode; break;
        case SetAfLight: lab << U("打开") << U("关闭"); sel = m_afLight ? 0 : 1; break;
        case SetComp: lab << U("无") << U("井字") << U("螺旋") << U("黄金") << U("十字"); sel = m_comp; break;
        case SetDelay: {
            static const int tv[4] = { 0, 3, 5, 9 };
            lab << U("关闭") << U("3 秒") << U("5 秒") << U("9 秒");
            sel = 0;
            for (int k = 0; k < 4; k++) if (m_timer == tv[k]) sel = k;
            break;
        }
        case SetBoost: lab << U("打开") << U("关闭"); sel = m_screenBoost ? 0 : 1; break;
        case SetOrientation: lab << U("自动方向") << U("横屏锁定") << U("竖屏锁定"); sel = m_ui.mode; break;
        case SetHistogram: lab << U("打开") << U("关闭"); sel = m_vfHist.enabled ? 0 : 1; break;
        case SetGrain: lab << U("打开") << U("关闭"); sel = m_grainEnabled ? 0 : 1; break;
        case SetGallery: lab << U("内置素材库") << U("系统多媒体资料") << U("最新拍摄"); sel = m_galleryTarget; break;
        case SetSaveLoc: lab << U("自动判断") << U("手机内存") << U("储存卡"); sel = m_saveLoc; break;
        case SetAfSound: lab << U("关闭") << U("低") << U("中") << U("高"); sel = m_afSound; break;
        case SetShutterSound: lab << U("打开") << U("关闭"); sel = m_sound ? 0 : 1; break;
        case SetLang: lab << U("中文") << U("English"); sel = m_langEn ? 1 : 0; break;
        case SetLog: lab << U("启用") << U("关闭"); sel = m_logEnabled ? 0 : 1; break;
        }
        optionRows=lab.size();
        for (int i = 0; i < lab.size(); i++) {
            const QRect r(x2, kSetY0 + i * step, w2, kSetIH);
            plateFlat(p, r, false);                       // 统一深灰底块（无描边）
            const bool cur = (i == sel);
            txtInkLeftVCentered(p, QRect(r.left() + 16, r.top(), r.width() - 60, r.height()),
                lab[i], 16, true, cur ? kYellow : kCream);
            p.save();
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setPen(Qt::NoPen);
            p.setBrush(cur ? QColor(0xD4, 0xAF, 0x37) : QColor(0x66, 0x66, 0x66));
            p.drawEllipse(QPointF(r.right() - 22, r.center().y()), 7.0, 7.0);
            p.restore();
        }
    }
    p.restore();

    // 最右：当前设置项的说明文字（r97：m_setSel==-1（尚未选择）时不画，也别越界读 kSetDesc[-1]）
    const bool saveError = m_settingsWriter && m_settingsWriter->failed();
    const QString note = saveError && m_setSel != SetDiag
        ? (m_langEn ? QString::fromLatin1("Settings not saved. Check E:") : U("设置未保存，请检查 E 盘"))
        : m_setNote;
    if (m_setSel >= 0) {
        const int infoY=kSetY0+optionRows*step+8;
        txt(p, (portrait()?QRect(x2+4,infoY,w2-4,24):QRect(366, 54, 266, 24)), Qt::AlignLeft | Qt::AlignVCenter, U("说明"), 15, true, kYellow);
        const QRect descR=portrait()?QRect(x2+4,infoY+29,w2-4,(note.isEmpty()?632:498)-infoY-29):QRect(366, 82, 266, note.isEmpty() ? 256 : 170);
        drawSettingsDescWrap(p, descR, U(kSetDesc[m_setSel]), 14, 2);   // 13px cramped -> 14px +2px行距
    }
    if (!note.isEmpty()) {
        const QRect box=portrait()?QRect(x2+4,502,w2-4,130):QRect(366,252,266,96);
        drawSettingsDescWrap(p,box,note,13,2,true);
    }
}

void PCamWindow::settingsTap(const QPoint &pt)
{
    GLOG(QString("SET tap %1,%2 sel=%3").arg(pt.x()).arg(pt.y()).arg(m_setSel));
    if (settingsBackHit(pt)) { openSurface(SMain); return; }
    const int step = kSetIH + kSetGap;
    const int yy = pt.y() + m_setScroll;   // v23：左列用滚动后的内容坐标；右列选项固定用屏幕坐标
    if (pt.y() >= 50 && pt.x() >= 0 && pt.x() < 140 && yy >= kSetY0-kSetGap/2) {
        const int row=(yy-kSetY0+kSetGap/2)/step;
        const int top=kSetY0+row*step-m_setScroll;
        if (row>=0 && row<SetCount && top+kSetIH>50 && top<(portrait()?640:360)) {
            if (row!=m_setSel) { m_setSel=row; m_setNote.clear(); dirtyAll(); }
        }
        return;
    }
    if (pt.x() >= 148 && pt.x() < 348 && pt.y() >= kSetY0-2) {
        // Keep a neutral strip between options. Logging, storage and
        // export retain the exact painted row, including both edges.
        const int pad=(m_setSel==SetLog || m_setSel==SetSaveLoc || m_setSel==SetDiag)?0:2;
        const int y=pt.y()-kSetY0+pad;
        if (y<0 || y%step>=kSetIH+2*pad) {
            GLOG(QString("SET gap sel=%1 y=%2").arg(m_setSel).arg(pt.y())); return;
        }
        const int row=y/step;
        switch (m_setSel) {
        case SetMode:
            if (row >= 0 && row < 2 && row != m_mode) setMode(row);   // 切模式后留在设置页
            return;
        case SetAfLight:
            if (row == 0 || row == 1) {
                const bool on = (row == 0);
                if (on != m_afLight) {
                    m_afLight = on;
                    camSend(m_cam, CamEngine::CmdSetAfLight, afLightDesired());
                    saveSettings();
                    dirtyAll();
                }
            }
            return;
        case SetComp:
            if (row >= 0 && row < 5 && row != m_comp) { m_comp = row; saveSettings(); dirtyAll(); }
            return;
        case SetDelay: {
            static const int tv[4] = { 0, 3, 5, 9 };
            if (row >= 0 && row < 4) { m_timer = tv[row]; saveSettings(); dirtyAll(); }
            return;
        }
        case SetBoost:
            if (row == 0 || row == 1) {
                const bool on = (row == 0);
                if (on != m_screenBoost) { m_screenBoost = on; saveSettings(); applyScreenBoost(); dirtyAll(); }
            }
            return;
        case SetOrientation:
            if (row>=0 && row<3 && row!=m_ui.mode) {
                m_ui.readMode(row); requestUiPose(m_ui.sensor);
                saveSettings(); m_setNote.clear(); dirtyAll();
                GLOG(QString("SET screenOrientation=%1 sensor=%2").arg(row).arg(m_ui.sensor));
            }
            return;
        case SetHistogram:
            if ((row==0 || row==1) && m_vfHist.enabled!=(row==0)) {
                m_vfHist.enabled=(row==0); m_vfHist.clear();
                m_setNote.clear(); saveSettings(); dirtyAll();
                GLOG(QString("SET viewHistogram=%1").arg(int(m_vfHist.enabled)));
            }
            return;
        case SetGrain:
            if ((row==0 || row==1) && m_grainEnabled!=(row==0)) {
                m_grainEnabled=(row==0);
                m_setNote.clear(); saveSettings(); dirtyAll();
                GLOG(QString("SET grainEnabled=%1").arg(int(m_grainEnabled)));
            }
            return;
        case SetGallery:
            if (row >= 0 && row <= 2) { m_galleryTarget = row; saveSettings(); GLOG(QString("SET galleryTarget=%1").arg(m_galleryTarget)); dirtyAll(); }
            return;
        case SetSaveLoc:
            if (row >= 0 && row <= 2) { m_saveLoc = row; saveSettings(); GLOG(QString("SET saveLoc=%1").arg(m_saveLoc)); dirtyAll(); }
            return;
        case SetAfSound:
            if (row >= 0 && row <= 3) {
                m_afSound = row; saveSettings();
                if (g_focusTone) g_focusTone->setVolumePercent(afSoundPercent(m_afSound));
                GLOG(QString("SET afSoundLevel=%1 (0 off 1low 2mid 3high)").arg(m_afSound)); dirtyAll();
            }
            return;
        case SetShutterSound:
            if (row == 0 || row == 1) {
                const bool on = (row == 0);
                if (on != (m_sound != 0)) { m_sound = on ? 1 : 0; saveSettings(); GLOG(QString("SET shutterSound=%1").arg(m_sound)); dirtyAll(); }
            }
            return;
        case SetLang:
            if (row == 0 || row == 1) {
                const bool en = (row == 1);
                if (en != m_langEn) {
                    m_langEn = en; g_uiEn = en;
                    saveSettings();
                    m_setLeftCache = QImage(); m_setLeftSel = -1; m_setNote.clear();
                    m_lutFoldRows.clear(); m_lutFoldRowsSel = -9999; m_lutFoldRowsCount = -1;   // 2026-12-25：切语言后LUT左栏预渲染行(“全部:共N个/根目录”)必须重建
                    m_barDirty = true; m_railDirty = true;
                    dirtyAll();
                    GLOG(QString("SET lang=%1").arg(en ? "en" : "zh"));
                }
            }
            return;
        case SetLog:
            if (row == 0 || row == 1) {
                const bool on = (row == 0);
                if (on != m_logEnabled) {
                    if (!on) GLOG("SET logEnabled=0 -> logging stopped");   // 关闭前留下最后一行（原开关仍开时）
                    const bool ok = glogSetEnabled(on);                     // 开启时以文件真正打开为成功；失败会回到 disabled
                    m_logEnabled = on && ok;
                    saveSettings();                                         // logEnabled与其它设置同一QSettings实例持久化
                    if (on && !ok) m_setNote = U("运行日志：开启失败\n无法写入 E:/Pcam/diag/pcam.log");
                    else if (on) { GLOG("SET logEnabled=1 -> logging resumed"); m_setNote = U("运行日志：已开启"); }
                    else m_setNote = U("运行日志：已关闭\n已有日志保留；下次启动也不写日志");
                    dirtyAll();
                }
            }
            return;
        case SetDiag:
            if (row == 0) exportDiagLog();
            return;
        }
        return;
    }
}

// r20：屏幕高亮开关
//  · 尽量把显示亮度设到设备最大（HAL EDisplayBrightness，需系统许可；失败则只做防熄屏）；
//  · 每秒 User::ResetInactivityTime() 重置活动计时 → 系统不会因空闲把屏幕调暗/熄灭；
//  · 只在「开关打开 && 应用前台」时生效；关闭或切后台立即恢复原亮度并停计时 → 不改系统亮度设置。
void PCamWindow::applyScreenBoost()
{
#ifdef Q_OS_SYMBIAN
    if (m_screenBoost && m_fg) {
        if (m_boostBright < 0) {
            TInt cur = 0, mx = 0;
            if (HAL::Get(HALData::EDisplayBrightness, cur) == KErrNone) {
                if (HAL::Get(HALData::EDisplayBrightnessMax, mx) != KErrNone || mx <= 0) mx = cur;
                if (mx > cur) {
                    TInt e = HAL::Set(HALData::EDisplayBrightness, mx);
                    if (e == KErrNone) { m_boostBright = cur; GLOG(QString("BOOST brightness %1 -> %2").arg(cur).arg(mx)); }
                    else GLOG(QString("BOOST brightness set failed %1").arg(errName(e)));
                }
            }
        }
        User::ResetInactivityTime();
        if (!m_boostT->isActive()) m_boostT->start();
    } else {
        if (m_boostBright >= 0) {
            HAL::Set(HALData::EDisplayBrightness, m_boostBright);
            m_boostBright = -1;
            GLOG("BOOST brightness restored");
        }
        if (m_boostT->isActive()) m_boostT->stop();
    }
#endif
}

void PCamWindow::onBoostTick()
{
#ifdef Q_OS_SYMBIAN
    if (m_screenBoost && m_fg) {
        static int s_boostTicks = 0; static qint64 s_boostLast = 0;
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        const qint64 gapMs = s_boostLast ? (nowMs - s_boostLast) : -1;
        s_boostLast = nowMs; ++s_boostTicks;
        const TInt inactBefore = (TInt)User::InactivityTime().Int();   // 重置前本应用看到的 inactivity（秒）
        User::ResetInactivityTime();
        const TInt inactAfter = (TInt)User::InactivityTime().Int();
        if (s_boostTicks <= 3 || (s_boostTicks % 5) == 0 || gapMs > 2500) GLOG(QString("BOOST tick n=%1 gapMs=%2 inactBefore=%3 inactAfter=%4 fg=%5 surf=%6").arg(s_boostTicks).arg(gapMs).arg(inactBefore).arg(inactAfter).arg(m_fg ? 1 : 0).arg((int)m_surf));   // 2026-12-23：证明每秒Reset确实被执行及是否卡顿
    } else m_boostT->stop();
#endif
}

// v27：官方 method —— 调 glxmediamodel.dll 的 ordinal 53 工厂拿 QAbstractItemModel，用 QListView 内嵌显示
// （官方 cameraapp 只 import 这一个函数并用 contextProperty("capturedMediaModel") 给 QML；我们直接用 QWidget 列表）
static QAbstractItemModel *g_glxModel = 0;
static int g_glxPollCount = 0;
static QListView *g_glxList = 0;
static QStandardItemModel *g_glxStdModel = 0;
static QSet<int> g_glxRequested;
static int g_glxLastBuilt = -1;

// v33: QAbstractItemModel::setRoleNames is protected; official uses a derived model wrapper.
class PCamGlxModelRoles : public QAbstractItemModel {
public:
    using QAbstractItemModel::setRoleNames;
};

void PCamWindow::glxPollRows()
{
    ++g_glxPollCount;
    if (g_glxModel) {
        const int rr = g_glxModel->rowCount();
        QModelIndex ix0 = g_glxModel->index(0,0);
        QVariant v25 = g_glxModel->data(ix0, 0x25);
        QVariant dec = g_glxModel->data(ix0, Qt::DecorationRole);
        GLOG(QString("GLXMODEL poll #%1 rows=%2 item25=%3 decoNull=%4")
             .arg(g_glxPollCount).arg(rr).arg(v25.toString()).arg(dec.isNull()?1:0));
        if (rr > 0 && g_glxPollCount == 1) {
            TRAPD(le124, g_glxModel->setData(ix0, QVariant(3), 0x301); g_glxModel->setData(ix0, QVariant(0), 0x105); g_glxModel->setData(ix0, QVariant(false), 0x309));
            GLOG(QString("GLXMODEL post-populate setData leave=%1").arg(errName(le124)));
        }
        if (rr > 0) {
            // glxUri is populated only after loadFullScreenImage(row). Request at most 4 pending at a time; keep polling until all loaded.
            int pending = 0;
            for (int i = 0; i < rr; i++) {
                if (g_glxRequested.contains(i) && g_glxModel->data(g_glxModel->index(i,0), 0x203).toString().isEmpty()) pending++;
            }
            if (pending < 4) {
                for (int i = 0; i < rr && pending < 4; i++) {
                    if (g_glxRequested.contains(i)) continue;
                    if (!g_glxModel->data(g_glxModel->index(i,0), 0x203).toString().isEmpty()) continue;
                    g_glxRequested.insert(i);
                    bool inv = QMetaObject::invokeMethod(g_glxModel, "loadFullScreenImage", Qt::QueuedConnection, Q_ARG(int, i));
                    GLOG(QString("GLXMODEL loadFullScreenImage row=%1 invoked=%2").arg(i).arg(inv?1:0));
                    pending++;
                }
            }
            int uris = 0;
            for (int i = 0; i < rr; i++) if (!g_glxModel->data(g_glxModel->index(i,0), 0x203).toString().isEmpty()) uris++;
            GLOG(QString("GLXMODEL uri count=%1 / %2 requested=%3").arg(uris).arg(rr).arg(g_glxRequested.size()));
            if (uris != g_glxLastBuilt && g_glxList) {
                QStandardItemModel *sm = new QStandardItemModel(g_glxList);
                int shown = 0;
                for (int i = 0; i < rr; i++) {
                    QString uri = g_glxModel->data(g_glxModel->index(i,0), 0x203).toString();
                    QString local = uri; if (local.startsWith("file:")) local = QUrl(local).toLocalFile();
                    QStandardItem *it = new QStandardItem;
                    if (!local.isEmpty()) { QPixmap pm(local); if (!pm.isNull()) { it->setIcon(QIcon(pm.scaled(QSize(128,128), Qt::KeepAspectRatio, Qt::SmoothTransformation))); shown++; } }
                    it->setText(QFileInfo(local).fileName());
                    it->setData(uri, Qt::UserRole);
                    sm->appendRow(it);
                }
                g_glxList->setModel(sm);
                if (g_glxStdModel) delete g_glxStdModel;
                g_glxStdModel = sm; g_glxLastBuilt = uris;
                GLOG(QString("GLXMODEL stdmodel rebuilt loadedIcon=%1 (uriCount=%2)").arg(shown).arg(uris));
            }
        }
    }
    if (g_glxPollCount < 120) QTimer::singleShot(1500, this, SLOT(glxPollRows()));
}

QString PCamWindow::latestShotPath() const
{
    QString newest; qint64 nt = -1; QStringList roots;
    roots << HP("E:/DCIM/Pcam") << (m_sdDrive + QString(":/DCIM/Pcam"));
    for (int ri = 0; ri < roots.size(); ri++) {
        QDir d(roots.at(ri));
        const QFileInfoList fs = d.entryInfoList(QStringList() << "*.jpg" << "*.JPG", QDir::Files, QDir::Time);
        if (!fs.isEmpty()) {
            const qint64 t = fs.first().lastModified().toMSecsSinceEpoch();
            if (t > nt) { nt = t; newest = fs.first().absoluteFilePath(); }
        }
    }
    return newest;
}

void PCamWindow::openLatestShot()
{
    // 图库入口按钮已为“最新拍摄”在 m_railLatestPath 缓存了最新jpg；直接复用，省掉点击时再次目录扫描（约40ms）。
    // 审计修复：rail 缩略图仍在后台解码时 m_railLatestPath 还是旧图，但 m_railLatestHint 已更新为最新路径 → 优先用 hint，避免打开上一张。
    QString newest = m_railLatestHint;
    if (newest.isEmpty() || !QFileInfo(newest).isFile()) {
        newest = m_railLatestPath;
        if (m_railLatestNeedScan || newest.isEmpty() || !QFileInfo(newest).exists()) newest = latestShotPath();
    }
    if (newest.isEmpty()) { setMsg(U("还没有照片")); update(); GLOG("GALLERY latest: no jpg"); return; }
    GLOG(QString("GALLERY -> latest shot via system gallery: %1").arg(newest));
    QDesktopServices::openUrl(QUrl::fromLocalFile(newest));
}

void PCamWindow::openGlxGallery()
{
    GLOG("GALLERY -> external system multimedia via glx.exe (embedded UI disabled)");
    bool launched = false;
#ifdef Q_OS_SYMBIAN
    RApaLsSession apa;
    TInt ae = apa.Connect();
    if (ae == KErrNone) {
        TUid glxUid = TUid::Uid(0);
        if (apa.GetAllApps() == KErrNone) { TApaAppInfo ai; while (apa.GetNextApp(ai) == KErrNone) { if (ai.iFullName.Find(_L("glx.exe")) != KErrNotFound) { glxUid = ai.iUid; break; } } }
        CCoeEnv *ce = CCoeEnv::Static();
        if (glxUid.iUid && ce) { TApaTaskList tl(ce->WsSession()); TApaTask tk = tl.FindApp(glxUid); if (tk.Exists()) { tk.BringToForeground(); launched = true; GLOG("GALLERY glx task BringToForeground"); } }
        if (!launched) {
            CApaCommandLine *cmd = CApaCommandLine::NewLC(); cmd->SetCommandL(EApaCommandOpen); cmd->SetExecutableNameL(_L("glx.exe")); TThreadId tid;
            ae = apa.StartApp(*cmd, tid); CleanupStack::PopAndDestroy(cmd); launched = (ae == KErrNone);
            GLOG(QString("GALLERY glx start err=%1").arg(errName(ae)));
        }
        apa.Close();
    }
#endif
    if (!launched) {
        QString newest; qint64 nt = -1; QStringList roots; roots << HP("E:/DCIM/Pcam") << (m_sdDrive + QString(":/DCIM/Pcam"));
        for (int ri = 0; ri < roots.size(); ri++) { const QFileInfoList fs = QDir(roots.at(ri)).entryInfoList(QStringList() << "*.jpg", QDir::Files, QDir::Time); if (!fs.isEmpty()) { const qint64 t = fs.first().lastModified().toMSecsSinceEpoch(); if (t > nt) { nt = t; newest = fs.first().absoluteFilePath(); } } }
        if (!newest.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(newest));
        else setMsg(U("还没有照片"));
        update(vfRect());
    }
}

static bool copyDiagPart(QFile &src, QFile &out, qint64 left)
{
    if (left < 0) return false;
    while (left > 0) {
        const QByteArray block = src.read(qMin(left, (qint64)16384));
        if (block.isEmpty() || src.error() != QFile::NoError ||
            out.write(block) != block.size()) return false;
        left -= block.size();
    }
    return src.error() == QFile::NoError;
}

class DiagExportWriter : public QThread
{
public:
    const QString path, stamp;
    QString snap;
    bool ok;
    DiagExportWriter(const QString &file, const QString &time, const QString &state)
        : path(file), stamp(time), snap(state), ok(false), owned(false) {}
protected:
    void run()
    {
        try {
            writeSnapshot();
        } catch (...) {
            ok=false;
            if (owned) removeFileChecked(path,"DIAG export exception");
        }
        if (ok) GLOG("DIAG export OK -> " + path);
        else GLOG("DIAG export FAILED");
    }
private:
    bool owned;
    void writeSnapshot()
    {
        owned=false;
        QDir().mkpath(QFileInfo(path).path());
        const bool logReady = glogFlush();
        QFile in(HP("E:/Pcam/diag/pcam.log"));
        QFile oldf(HP("E:/Pcam/diag/pcam.log.old"));
        const bool hasOld = logReady && oldf.exists();
        if (logReady && in.open(QIODevice::ReadOnly) && (!hasOld || oldf.open(QIODevice::ReadOnly))) {
            // 复制前固定两段的大小。后台追加的记录留到下次导出。
            const qint64 currentSize = in.size();
            const qint64 oldSize = hasOld ? oldf.size() : 0;
            if (currentSize > 0 && oldSize >= 0 && reserveNewPickFile(path)) {
                owned=true;
                QFile out(path);
                snap += QString("logSize=%1 hasOld=%2 oldSize=%3\n")
                        .arg(currentSize).arg(hasOld ? 1 : 0).arg(oldSize);
                snap += "==========================================\n";
                const QByteArray header = snap.toUtf8();
                const QByteArray history("===== HISTORY pcam.log.old =====\n");
                const QByteArray current("\n===== CURRENT pcam.log =====\n");
                const QByteArray footer = QString("\n========== PCAM DIAG END %1 ==========\n").arg(stamp).toUtf8();
                if (out.open(QIODevice::WriteOnly)) {
                    ok = out.write(header) == header.size();
                    if (ok && hasOld)
                        ok = out.write(history) == history.size() && copyDiagPart(oldf, out, oldSize);
                    ok = ok && out.write(current) == current.size() && copyDiagPart(in, out, currentSize)
                        && out.write(footer) == footer.size() && flushAndSyncFile(out);
                    out.close();
                    ok = ok && out.error() == QFile::NoError;
                }
                if (!ok) removeFileChecked(path, "DIAG incomplete export");
            }
        }
    }
};

void PCamWindow::onDiagExportFinished()
{
    DiagExportWriter *job=static_cast<DiagExportWriter*>(m_diagWriter);
    if (!job) return;
    job->wait();  // queued finished(), before reading data from another thread
    const bool ok=job->ok;
    const QString path=job->path;
    m_diagWriter=0;
    delete job;
    if (!m_exiting && m_surf==SSettings && m_setSel==SetDiag) {
        m_setNote=ok ? QString(U("已导出：\n%1")).arg(path) : U("导出失败：无法写入\nE:/Pcam/diag/");
        dirtyAll();
    }
}

void PCamWindow::exportDiagLog()
{
    if (!m_logEnabled) {
        m_setNote = U("运行日志已关闭，无法导出。\n请先在设置中打开「运行日志」。");
        dirtyAll();
        return;
    }
    if (!glogEnabled() && !glogSetEnabled(true)) {
        m_setNote = U("运行日志：开启失败\n无法写入 E:/Pcam/diag/pcam.log");
        dirtyAll();
        return;
    }
    // Keep one active writer. The UI only takes a snapshot and enqueues the export.
    // 加4s防抖并拒绝重入：一次导出只产一个文件；间隔≥4s才能再次导出。
    static GosClock s_lastExport;
    const qint64 dt = s_lastExport.isValid() ? s_lastExport.elapsed() : -1;
    if (m_diagWriter || (dt >= 0 && dt < 4000)) {
        GLOG(QString("DIAG export ignored (debounce/exporting) dt=%1ms").arg(dt));
        return;
    }
    s_lastExport.start();   // 避免手机时钟回调后一直无法再次导出
    m_setNote = U("正在导出诊断日志…"); dirtyAll();
    // 导出诊断日志：当前日志 + 状态快照 → E:/Pcam/diag/pcam_diag_YYYYMMDD_HHmmss.log
    const QDateTime now = QDateTime::currentDateTime();
    const QString dir = HP("E:/Pcam/diag");
    const QString path = dir + QString("/pcam_diag_%1.log").arg(now.toString("yyyyMMdd_HHmmss"));

    const QString stamp = now.toString("yyyy-MM-dd hh:mm:ss.zzz");
    QString snap = QString("========== PCAM DIAG SNAPSHOT %1 ==========\n").arg(stamp);
    snap += QString("version=%1 surf=%2 mode=%3 camState=%4 af=%5\n").arg(DCAM_VERSION).arg((int)m_surf).arg(m_mode).arg((int)m_camState).arg(m_af);
    snap += QString("devBusy=%1 devPending=%2 devStage=%3 count=%4 timer=%5 fileNo=%6 shots=%7 lastBytes=%8\n")
                .arg(m_devBusy ? 1 : 0).arg(m_devPending ? 1 : 0).arg(m_devStage).arg(m_count).arg(m_timer).arg(m_fileNo).arg(m_shots).arg(m_lastBytes);
    snap += QString("flash=%1 iso=%2 ev=%3 wb=%4 focus=%5 comp=%6 afLight=%7 jpegQ=%8 sound=%9\n")
                .arg(m_flash).arg(m_iso).arg(m_ev).arg(m_wb).arg(m_focus).arg(m_comp).arg(m_afLight ? 1 : 0).arg(m_jpegQ).arg(m_sound);
    snap += QString("lutOn=%1 lut=%2 lutPreview=%3 lutSel=%4 lutFiles=%5 lutDirs=%6\n")
                .arg(m_lutOn ? 1 : 0).arg(m_lutOn ? m_lut.name() : QString("-")).arg(m_lutPreview ? 1 : 0).arg(m_lutSel).arg(m_lutFiles.size()).arg(m_lutDirs.size());
    // 仅在导出时采样一次。自动模式按容量估算，实际目录可写性仍在快门前检查。
    const qint64 cardFree = sdFreeBytes(), phoneFree = camFreeBytes('E');
    const qint64 selectedFree = (m_saveLoc==1 || (m_saveLoc==0 && cardFree < 20LL*1024*1024)) ? phoneFree : cardFree;
    snap += QString("sdDrive=%1 sdFree=%2 eFree=%3 m_free=%4 galleryFiles=%5\n").arg(m_sdDrive).arg(cardFree).arg(phoneFree).arg(selectedFree).arg(m_galFiles.size());
    snap += QString("devPath=%1 devOut=%2\n").arg(m_devPath.isEmpty() ? QString("-") : m_devPath).arg(m_devOut.isEmpty() ? QString("-") : m_devOut);
    snap += QString("grainEnabled=%1\n").arg(int(m_grainEnabled));
    snap += QString("uptime=%1ms nr=%2 bright=%3 contrast=%4 sat=%5 boost=%6\n")
                .arg(startClock ? startClock->elapsed() : -1).arg(m_nr).arg(m_bright).arg(m_contrast).arg(m_sat).arg(m_screenBoost ? 1 : 0);
    // 当前快照只写入导出文件。运行日志保留时间标记，不再反复夹带整段快照。
    GLOG(QString("DIAG capture %1").arg(stamp));
    m_diagWriter=new DiagExportWriter(path,stamp,snap);
    if (!connect(m_diagWriter,SIGNAL(finished()),this,SLOT(onDiagExportFinished()),Qt::QueuedConnection)) {
        delete m_diagWriter; m_diagWriter=0;
        m_setNote=U("导出失败：无法写入\nE:/Pcam/diag/");
        dirtyAll(); return;
    }
    m_diagWriter->start(QThread::LowPriority);
    if (!m_diagWriter->isRunning() && !m_diagWriter->isFinished()) onDiagExportFinished();
}

// v17：系统文件导出 —— 从手机 Z: 只读区把 cameraapp/cxengine/ecam 等拷到 E:\Pcam\sysdump\，并写目录清单
// 用途：手机端权限补丁打开后可读系统区；PC 端 MTP 看不到 Z:。手动触发，不后台驻留、不联网。
// ================================================================ LUT 冲洗界面（拍摄后套色 + 前后对比）
// 负片→成片 渐显：手动整数混合（单遍 32 位运算，比 Qt 每帧 setOpacity+alpha 转换更快更稳，渐显不掉帧）
static bool blendInto(QImage &dst, const QImage &a, const QImage &b, int k256)
{
    // r93：尺寸/格式保护放进函数内（以前只靠唯一调用处的 guard）
    if (a.isNull() || b.isNull() || a.size() != b.size()) return false;
    if (a.format() != QImage::Format_RGB32 || b.format() != QImage::Format_RGB32) return false;
    if (dst.size() != a.size() || dst.format() != QImage::Format_RGB32 || !dst.isDetached())
        dst = QImage(a.size(), QImage::Format_RGB32);
    if (dst.isNull()) return false;   // Let the painter combine the two complete images.
    // k256 is 0..256. Red and blue each have a full 16-bit lane:
    // 255 * 256 = 65280. Unsigned difference arithmetic preserves the
    // exact weighted sum modulo 2^32, then the same truncation as qRgb.
    const quint32 weight = quint32(k256);
    const int width = a.width(), height = a.height();
    for (int y = 0; y < height; ++y) {
        const QRgb *la = (const QRgb *)a.constScanLine(y);
        const QRgb *lb = (const QRgb *)b.constScanLine(y);
        QRgb *o = (QRgb *)dst.scanLine(y);
        for (int x = 0; x < width; ++x) {
            const quint32 ca = la[x], cb = lb[x];
            const quint32 rb = ca & 0x00ff00ffu, g = ca & 0x0000ff00u;
            const quint32 mixedRB = (rb << 8) + ((cb & 0x00ff00ffu) - rb) * weight;
            const quint32 mixedG  = (g  << 8) + ((cb & 0x0000ff00u) - g)  * weight;
            o[x] = 0xff000000u | ((mixedRB >> 8) & 0x00ff00ffu) | ((mixedG >> 8) & 0x0000ff00u);
        }
    }
    return true;
}

// 2026-12-23：不裁切完整等比contain；竖图调用前先逆时针90°转正。能上下顶格就上下顶格（4:3），否则左右顶格（16:9）。
static QRect devContainRect(const QSize &sz, const QRect &area)
{
    if (sz.width() <= 0 || sz.height() <= 0 || area.width() <= 0 || area.height() <= 0) return QRect();
    QSize fit = sz; fit.scale(area.size(), Qt::KeepAspectRatio);
    return QRect(area.left() + (area.width() - fit.width()) / 2, area.top() + (area.height() - fit.height()) / 2, fit.width(), fit.height());
}

// 2026-12-23：复用拍摄参数调节界面的方向图标，只染成比按钮灰#2A2A2A略浅的#5A5A5A（保留alpha形状）。
static QImage lightGrayArrow(const QImage &src)
{
    if (src.isNull()) return QImage();
    QImage im = src.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < im.height(); ++y) for (int x = 0; x < im.width(); ++x) {
        const QRgb p = im.pixel(x, y); const int a = qAlpha(p);
        if (a > 0) im.setPixel(x, y, qRgba(0x70, 0x70, 0x70, a));
    }
    return im;
}

// 放大时只提交图区可见的源块。竖图由画笔逆时针旋转，不额外复制或旋转整幅高清图。
static void drawDevZoomFrame(QPainter &p, const QImage &frame, const QRect &area, const QSize &fit,
                             const QPointF &pan, qreal zoom, bool active, int orientation = 1)
{
    if (frame.isNull() || fit.isEmpty() || zoom <= 0) return;
    const qreal dw = fit.width() * zoom, dh = fit.height() * zoom;
    const QRectF view(area);
    const QPointF center = view.center() + pan;
    const QRectF dst(center.x() - dw * 0.5, center.y() - dh * 0.5, dw, dh);
    const QRectF vis = dst.intersected(view);
    if (vis.isEmpty()) return;
    p.save();
    p.setClipRect(area, Qt::IntersectClip);
    p.setRenderHint(QPainter::SmoothPixmapTransform, !active);
    if (orientation >= 2 && orientation <= 8) {
        // 与 jpegOrientImage 后再按冲图规则转横向一致，只绘制当前视口覆盖的源像素。
        QTransform raw;
        switch (orientation) {
        case 2: raw.scale(-1, 1); break;
        case 3: raw.rotate(180); break;
        case 4: raw.scale(1, -1); break;
        case 5: raw.scale(-1, 1); raw.rotate(90); break;
        case 6: raw.rotate(90); break;
        case 7: raw.scale(-1, 1); raw.rotate(270); break;
        case 8: raw.rotate(270); break;
        }
        if (area.width()>=area.height() && (orientation >= 5 ? frame.width() > frame.height() : frame.height() > frame.width()))
            raw *= QTransform().rotate(-90);
        const QRectF bounds = raw.mapRect(QRectF(frame.rect()));
        const QTransform xform = raw * QTransform::fromTranslate(-bounds.x(), -bounds.y())
            * QTransform::fromScale(dw / bounds.width(), dh / bounds.height())
            * QTransform::fromTranslate(dst.x(), dst.y());
        const QRectF src = xform.inverted().mapRect(vis).intersected(QRectF(frame.rect()));
        p.setWorldTransform(xform, true);
        if (!src.isEmpty()) p.drawImage(src, frame, src);
    } else if (area.width()>=area.height() && frame.height() > frame.width()) {
        const qreal sx = frame.width() / dh, sy = frame.height() / dw;
        const QRectF src((dst.bottom() - vis.bottom()) * sx, (vis.left() - dst.left()) * sy,
                         vis.height() * sx, vis.width() * sy);
        p.translate(vis.left(), vis.bottom());
        p.rotate(-90);
        p.drawImage(QRectF(0, 0, vis.height(), vis.width()), frame, src);
    } else {
        const qreal sx = frame.width() / dw, sy = frame.height() / dh;
        const QRectF src((vis.left() - dst.left()) * sx, (vis.top() - dst.top()) * sy,
                         vis.width() * sx, vis.height() * sy);
        p.drawImage(vis, frame, src);
    }
    p.restore();
}

// Keep the same arc geometry and clock on both paths.
static void drawDevWaitArc(QPainter &p,qint64 started)
{
        p.setPen(QPen(QColor(0xD4, 0xAF, 0x37), 4, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(171, 167, 26, 26), (int)((QDateTime::currentMSecsSinceEpoch() - started) * 3) % 5760, 110 * 16);   // r26：角度按 QDateTime ms（原 QElapsedTimer 在 Symbian 上可能停住 → 转圈看着像卡住）
}

// Called in physical coordinates. Only the stable "saving" page is reusable.
// Compose a complete opaque frame, never a partial spinner patch on stale pixels.
bool PCamWindow::drawDevWaitFrame(QPainter &p)
{
    DevWaitFrame &c=m_waitFrame;
    if (!m_devConfirmWait || !m_devFinalizing || !m_fg || m_devCancel || m_devDiscardPending ||
        m_devFade || m_devBusy || m_restore0AfterFinal || m_restore0Pending || m_devNrZeroActive || !m_devOut.isEmpty() ||
        m_dz.active || m_dz.zoom!=qreal(1) || m_ui.travel || m_pressId || !m_msg.isEmpty() ||
        m_devCaps.offset(false)!=0 || m_devGraded.isNull() || !p.worldTransform().isIdentity()) {
        if (!c.image.isNull()) c.image=QImage();
        return false;
    }
    const qint64 base=m_devBase.cacheKey(), graded=m_devGraded.cacheKey();
    if (c.image.isNull() || c.job!=m_devJobId || c.pose!=m_ui.pose ||
        c.choice!=m_devChoice || c.lut!=m_devShowLut || c.base!=base || c.graded!=graded) {
        c.image=QImage();
        QImage back(640,360,p.device()->depth()==16 ? QImage::Format_RGB16 : QImage::Format_RGB32);
        if (back.isNull()) return false;
        QPainter layer(&back);
        if (!layer.isActive()) return false;
        layer.setWorldTransform(m_ui.transform());
        drawDev(layer,true);
        if (!layer.end()) return false;
        c.image=back; c.job=m_devJobId; c.pose=m_ui.pose; c.choice=m_devChoice;
        c.lut=m_devShowLut; c.base=base; c.graded=graded;
    }
    p.save();
    p.drawImage(0,0,c.image);
    if (portrait()) { p.setWorldTransform(m_ui.transform(),true); p.translate(-60,60); }
    p.setRenderHint(QPainter::Antialiasing,true);
    drawDevWaitArc(p,m_devAnimT0);
    p.restore();
    return true;
}

void PCamWindow::drawDev(QPainter &p, bool omitArc)
{
    // 纯色背景（不用渐变：动画期间每帧重绘，渐变光栅化会拖慢 UI）
    const bool tall=portrait();
    const QRect screen=tall?QRect(0,0,360,640):rect();
    p.fillRect(screen, QColor(0x18, 0x18, 0x18));
    // 2026-12-23：移除顶部LUT标题/顶部分隔白线/底部细条；4:3图区0..360铺满，图片自身1px白描边保留；LUT名/操作提示浮在左上角胶囊。
    const QRect img=tall?QRect(0,0,360,480):QRect(0,0,480,360);
    m_dz.view=img.size();
    p.fillRect(img, kInk);
    QImage cur;
    QImage overlay;
    qreal ovAlpha = 1.0;
    // Wait for graded pixels before fading from the negative.
    const qint64 fel = m_devFade && m_devFadeStart.isValid() ? m_devFadeStart.elapsed() : m_devFadeDur;
    if (m_devShowLut && m_devFade) {
        const QImage &fromf = m_devFadeFrom.isNull() ? (m_devNeg.isNull() ? m_devBase : m_devNeg) : m_devFadeFrom;
        if (fel < 0) cur = fromf;                                       // 1s 等待窗内 → 保持负片
        else if (!m_devGraded.isNull() && fel < m_devFadeDur) {          // r51：m_devFadeDur=3600ms 渐显
            const int k256 = qBound(0, (int)(fel * 256 / qMax(1, m_devFadeDur)), 255);
            if (!fromf.isNull() && blendInto(m_devFadeBuf, fromf, m_devGraded, k256)) {   // r93：blendInto 自己校尺寸/格式
                cur = m_devFadeBuf;                                       // 手动混合：单遍整数，渐显平滑不掉帧
            } else {
                cur = fromf;
                overlay = m_devGraded;                                  // 尺寸不一致的兜底路径
                ovAlpha = qBound(0.0, (double)fel / (double)qMax(1, m_devFadeDur), 1.0);
            }
        } else cur = m_devGraded.isNull() ? fromf : m_devGraded;
    } else if (m_devBusy && m_devStage < 2) {
        if (m_devRefine) cur = (m_devShowLut && !m_devGraded.isNull()) ? m_devGraded : m_devBase;   // r21：重冲洗保持上一版
        else cur = !m_devGraded.isNull() ? m_devGraded : (!m_devSnap.isNull() ? m_devSnap : m_devVFBase);   // 真实成片预览/相机实拍小图/虚化占位
    } else if (m_devShowLut) {
        const bool nrZeroView = m_devNrZeroActive && !m_devGraded0.isNull() && !m_devGraded.isNull();   // 当前生效0档：显示缓存的0档预览；m_nr保留调整档用于切回/一次定稿
        cur = nrZeroView ? m_devGraded0 : (m_devGraded.isNull() ? m_devBase : m_devGraded);
    } else cur = m_devBase;                                          // 看原图
    const bool zoomView = m_dz.active || m_dz.zoom != qreal(1);
    if (zoomView && !cur.isNull()) {
        // 锚点以 1× 时的低清预览确定，切换原片和成片或高清图就绪都不重算倍率和取景中心。
        if (m_dz.fit.isEmpty()) {
            QSize size = cur.size();
            if (img.width()>=img.height() && size.height() > size.width()) size.transpose();
            m_dz.fit = devContainRect(size, img).size();
        }
        int orientation = 1;
        const QImage pixels = devZoomPixels(orientation);
        const QImage &hi = pixels.isNull() ? devZoomImage() : pixels;
        const bool useDetail = !m_devFade && overlay.isNull() && !hi.isNull();
        const QImage &frame = useDetail ? hi : cur;
        drawDevZoomFrame(p, frame, img, m_dz.fit, m_dz.pan, m_dz.zoom, m_dz.active,
                         useDetail ? (pixels.isNull() ? m_dh.orientation : orientation) : 1);
        if (!overlay.isNull()) {
            p.save(); p.setOpacity(ovAlpha);
            drawDevZoomFrame(p, overlay, img, m_dz.fit, m_dz.pan, m_dz.zoom, m_dz.active);
            p.restore();
        }
    } else if (!cur.isNull()) {
        // 2026-12-23：不许裁；竖图先逆时针90°转正；完整等比contain。4:3→480×360上下顶格；16:9→480×270左右顶格、上下居中(黑边45px)。
        QImage curDisp = cur; if (img.width()>=img.height() && curDisp.height() > curDisp.width()) curDisp = curDisp.transformed(QTransform().rotate(-90));
        QRect dr = devContainRect(curDisp.size(), img);
        if (!m_devVFBase.isNull() && cur.cacheKey() == m_devVFBase.cacheKey() && !m_devPlaceholderSize.isEmpty()) {
            QSize fit = m_devPlaceholderSize;
            if (img.width() >= img.height() && fit.height() > fit.width()) fit.transpose();
            dr = devContainRect(fit, img);
        }
        m_dz.fit = dr.size();
        p.save(); p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.drawImage(dr, curDisp);
        if (!overlay.isNull()) {
            QImage ovDisp = overlay; if (img.width()>=img.height() && ovDisp.height() > ovDisp.width()) ovDisp = ovDisp.transformed(QTransform().rotate(-90));
            const QRect odr = devContainRect(ovDisp.size(), img);
            p.save(); p.setOpacity(ovAlpha); p.drawImage(odr, ovDisp); p.restore();
        }
        p.restore();
        // 2026-12-23：图片四周1px半透明白描边，沿实际图片矩形dr内缘（16:9上下黑边不套框）。
        const QColor ibc(255, 255, 255, 110);
        p.fillRect(QRect(dr.left(), dr.top(), dr.width(), 1), ibc);
        p.fillRect(QRect(dr.left(), dr.bottom(), dr.width(), 1), ibc);
        p.fillRect(QRect(dr.left(), dr.top(), 1, dr.height()), ibc);
        p.fillRect(QRect(dr.right(), dr.top(), 1, dr.height()), ibc);
    }
    // 2026-12-23 新交互：左上角 LUT 名称胶囊 + 6px + “左右滑动调节质感”胶囊（同LUT库胶囊色/圆角，长名跑马灯）
    const int capsOff = m_devCaps.offset(zoomView);
    if (capsOff < 36) {
        p.save();
        p.setClipRect(QRect(0, 0, 480, 40), Qt::IntersectClip);
        p.translate(0, -capsOff);
        p.save(); p.setOpacity(0.6);   // 2026-12-23：左上两个胶囊底色/箭头60%，文字恢复100%
        const bool lutOnV = m_lutOn && m_lut.isValid();
        const QString lutCap = lutOnV ? m_lut.name() : U("原生");
        const QString guide = U("滑动调节质感");
        const int capY = 6, capH = 26, pad = 24, gap = 6, capMaxW = 200, arrowH = 10, arrowGap = 4;   // 2026-12-23：方向箭头高20→10px（缩小一半，至少小四分之二）
        static const QImage gArrowL0(QString::fromLatin1(":/arrow_left_gray.png"));    // 复用拍摄参数调节界面同款方向图标
        static const QImage gArrowR0(QString::fromLatin1(":/arrow_right_gray.png"));
        static const QImage gArrowL = lightGrayArrow(gArrowL0);                         // 2026-12-23：以浅灰色显示
        static const QImage gArrowR = lightGrayArrow(gArrowR0);
        const int awL = gArrowL.isNull() ? 8 : arrowH * gArrowL.width() / gArrowL.height();
        const int awR = gArrowR.isNull() ? 8 : arrowH * gArrowR.width() / gArrowR.height();
        const QFontMetrics fmCap(fntForText(13, true, lutCap), p.device());
        const QRect capInk = fmCap.tightBoundingRect(lutCap);
        const int lutInkW = capInk.isEmpty() ? fmCap.width(lutCap) : capInk.width();   // 2026-12-23：胶囊宽按真实墨迹bbox宽，非advance
        int w1 = qMin(capMaxW, lutInkW + pad); if (w1 < 48) w1 = 48;
        const QFontMetrics fmGuide(fntForText(13, true, guide), p.device());
        const QRect guideInk = fmGuide.tightBoundingRect(guide);
        const int giw = guideInk.isEmpty() ? fmGuide.width(guide) : guideInk.width();   // 墨迹bbox宽；箭头/文字/胶囊都围绕它对称分配
        const int w2 = giw + awL + awR + arrowGap * 2 + 20;   // 提示胶囊：左右各10px+箭头+4px+墨迹文字+4px+箭头+10px
        if (portrait()) w1=qBound(48,w1,qMax(48,344-gap-w2));
        const int x1 = 8, x2 = x1 + w1 + gap;
        p.save(); p.setRenderHint(QPainter::Antialiasing, true); p.setPen(Qt::NoPen);   // 无白边
        p.setBrush(QColor(0x2A, 0x2A, 0x2A));   // 2026-12-23：深灰胶囊按钮 + 金色文字
        p.drawRoundedRect(QRectF(x1, capY, w1, capH), capH / 2.0, capH / 2.0);
        p.drawRoundedRect(QRectF(x2, capY, w2, capH), capH / 2.0, capH / 2.0);
        p.restore();
        // 箭头图标属于按钮图形：在50%透明度下绘制；文字在恢复100%后再绘制。
        const int ay = capY + (capH - arrowH) / 2;
        p.save(); p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        if (!gArrowL.isNull()) p.drawImage(QRect(x2 + 10, ay, awL, arrowH), gArrowL);
        if (!gArrowR.isNull()) p.drawImage(QRect(x2 + w2 - 10 - awR, ay, awR, arrowH), gArrowR);
        p.restore();
        p.restore();   // 底色/箭头60%结束；下面所有文字100%
        p.save(); p.setOpacity(1.0);   // 2026-12-23：文字显式强制100%不透明（LUT名/跑马灯/滑动调节质感），杜绝任何继承透明度
        const bool longName = lutInkW > w1 - pad;
        if (longName) {
            const QRect mr(x1 + 12, capY, w1 - 24, capH);
            p.save(); p.setClipRect(mr, Qt::IntersectClip);
            const QFont mf = fntForText(13, true, lutCap); p.setFont(mf); p.setPen(kYellow);
            const QFontMetrics mfm(mf, p.device());
            const int tw = mfm.width(lutCap); const int period = tw + 30;
            QRect mbr = mfm.tightBoundingRect(lutCap); if (mbr.isEmpty()) mbr = mfm.boundingRect(lutCap);
            const int by = mr.top() + (mr.height() - mbr.height() + 1) / 2 - mbr.top();
            if (period > 4) for (int xx = mr.left() - (m_lutMarq % period); xx < mr.right(); xx += period) uiInk(p,QPoint(xx, by), lutCap);
            p.restore();
        } else txtInkCentered(p, QRect(x1 + 12, capY, w1 - 24, capH), lutCap, 13, true, kYellow);
        // 2026-12-23：取消三连叠加假描粗；恢复字体自身的 bold（txtInkCentered→fntForText(13,true,guide)），仍13px金色100%
        txtInkCentered(p, QRect(x2 + 10 + awL + arrowGap, capY, giw, capH), guide, 13, true, kYellow);   // 文字矩形=墨迹bbox宽；左右箭头距墨迹各4px、外缘各10px完全对称
        if (m_fg) {
            if (!zoomView && longName && !(m_devBusy && !m_restore0Pending) && !m_devConfirmWait && !m_devFade) { if (!m_lutMarqT->isActive()) m_lutMarqT->start(); }
            else if (m_lutMarqT->isActive()) m_lutMarqT->stop();
        }
        p.restore();   // 文字100%绘制状态结束
        p.restore();
    } else if (m_lutMarqT->isActive()) m_lutMarqT->stop();
    // 用户要求：转圈与3秒渐显同步，最多允许超半秒；仅首轮“照片冲洗中”转圈受限（NR重冲洗/确认保存仍正常显示）
    const qint64 spinNow = QDateTime::currentMSecsSinceEpoch();
    const bool spinCapped = (!m_devRefine && !m_restore0AfterFinal && m_devFadeS > 0 && (spinNow - m_devFadeS > m_devFadeDur + 500));
    if (m_devConfirmWait || (m_devBusy && !m_restore0Pending && !spinCapped)) {
        // r28：m_devBusy=预览管线中（stage<2）；m_devConfirmWait=已点确定、等后台定稿完就离开
        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        // 用户要求：转圈框显示在图片（480x360）正中央；框中心(240,180) → x=240-85, y=180-27
        if (tall) p.translate(-60,60);
        const QRectF box(155, 153, 170, 54);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(20, 20, 20, 200));
        p.drawRoundedRect(box, 14, 14);
        if (!omitArc) drawDevWaitArc(p,m_devAnimT0);
        txt(p, QRect(211, 153, 108, 54), Qt::AlignLeft | Qt::AlignVCenter, m_devConfirmWait ? U("保存高清成片…") : U("照片冲洗中…"), 13, true, kCream);
        p.restore();
    }
    // 2026-12-23 新交互：平时隐藏滑块；整个4:3图片横向滑动触发NR时才显示，位置在图片水平中心线sy=180，松手即隐藏。
    if (!zoomView && m_pressId == 32) {
        const int sx0=tall?26:40, sx1=tall?334:440, sy=tall?240:180;
        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 150));
        p.drawRoundedRect(QRectF(sx0, sy - 6, sx1 - sx0, 12), 6, 6);
        const int dispNr = m_devDragNr;
        const int kx = sx0 + (dispNr + 50) * (sx1 - sx0) / 100;    // 当前生效档：−50→40, 0→240, +50→440
        const bool npulse = (m_nrTick.isValid() && m_nrTick.elapsed() < 120);
        p.setPen(QPen(QColor(0x8A, 0x6D, 0x1F), 2.0));
        p.setBrush(npulse ? QColor(0xFF, 0xE8, 0x8A) : QColor(0xD4, 0xAF, 0x37));
        p.drawEllipse(QRectF(kx - 16, sy - 16, 32, 32));
        p.restore();
        // r40：两端都从 0 开始计数（显示绝对值 0..50，不再带负号）
        const QString nvs = QString::number(qAbs(dispNr));
        // r94：和画面调节滑块的数字对齐 —— 16px 粗体 + 36×36；2026-12-23：与三个画面调节滑块统一按真实墨迹包围盒居中（紧致包围盒，不是行框）
        txtInkCentered(p, QRect(kx - 18, sy - 18, 36, 36), nvs, 16, true, kInk);
    }
    // Qt may union this tick with a button or full-page update. Skip off-screen
    // controls only when the actual painter clip is exactly the complete photo.
    if (m_devFade && m_devShowLut && !m_devCancel && !m_devDiscardPending &&
        m_msg.isEmpty() && m_devOut.isEmpty() && p.hasClipping() && p.clipRegion()==QRegion(img))
        return;
    // 右侧按钮列（整体左移 3px、间距收紧、视觉均匀）：对比 / 三个保留选项（单选高亮）+ 底部确定/取消圆钮
    {
        const QRect tb=tall?UprightUi::compare():QRect(489,12,140,50);
        if (devUiReady() || m_restore0AfterFinal) { plateAmber(p, tb, false, 12, QColor(0, 0, 0, 0));   // r91：无白边，正常不透明度
            // r114：主文字「当前成片/当前原片」在按钮内居中（和原来单行一样，不和小字捆绑居中）；
            //       小字「点击看原片/点击看成片」在四个字下方水平居中即可
            {
                const QString mainT = m_devShowLut ? U("当前成片") : U("当前原片");
                const QString subT  = m_devShowLut ? U("点 击 看 原 片") : U("点 击 看 成 片");   // r115：字与字之间空一个字符
                // 2026-12-23：大字(18)+小字(11)视为一个整体：两行真实墨迹包围盒合成总墨迹盒，在按钮tb内横纵居中（行间墨迹空隙2px）。
                const QFont cmF1 = fntForText(18, false, mainT), cmF2 = fntForText(10, false, subT);
                const QFontMetrics cmM1(cmF1, p.device()), cmM2(cmF2, p.device());
                QRect cmB1 = cmM1.tightBoundingRect(mainT); if (cmB1.isEmpty()) cmB1 = cmM1.boundingRect(mainT);
                QRect cmB2 = cmM2.tightBoundingRect(subT); if (cmB2.isEmpty()) cmB2 = cmM2.boundingRect(subT);
                const int cmGap = 2, cmTotalH = cmB1.height() + cmGap + cmB2.height();
                const int cmTop = tb.top() + (tb.height() - cmTotalH) / 2;
                p.save();
                p.setFont(cmF1); p.setPen(kInk);
                uiInk(p,QPoint(tb.left() + (tb.width() - cmB1.width()) / 2 - cmB1.left(), cmTop - cmB1.top()), mainT);
                p.setFont(cmF2); p.setPen(QColor(0x46, 0x3C, 0x18));
                uiInk(p,QPoint(tb.left() + (tb.width() - cmB2.width()) / 2 - cmB2.left(), cmTop + cmB1.height() + cmGap - cmB2.top()), subT);
                p.restore();
            } }
        else { plate(p, tb, false, 12, QColor(0, 0, 0, 0)); txtInkCentered(p, tb, U("点击切换"), 18, true, kDim); }   // 2026-12-23：与其它三按钮一致17px粗体   // 冲洗中：按原逻辑变暗
        static const char *choiceName[3] = { "全部保留", "仅存成片", "仅存原片" };
        for (int i = 0; i < 3; i++) {
            const QRect cb=tall?UprightUi::choice(i):QRect(489,80+i*68,140,50);
            if (devUiReady()) { if (m_devChoice == i) plateAmber(p, cb, false, 12, QColor(0, 0, 0, 0)); else plate(p, cb, false, 12, QColor(0, 0, 0, 0));
                txtInkCentered(p, cb, U(choiceName[i]), 18, true, m_devChoice == i ? kInk : kCream); }
            else { plate(p, cb, false, 12, QColor(0, 0, 0, 0)); txtInkCentered(p, cb, U(choiceName[i]), 18, true, kDim); }   // 冲洗中：按原逻辑置灰
        }
        // 底部两个图标按钮（r11）：用户提供的 确定.svg / 取消.svg —— 已去背景灰块（只留图标本体：圆环+勾/叉），
        // 统一金色（主色调）；以原按钮中心居中、大小 60→56（缩小 4px）。
        { const QRectF ob=tall?QRectF(UprightUi::accept().adjusted(2,2,-2,-2)):QRectF(493,286,56,56);               // 原确定钮 (491,284,60,60) 中心 (521,314) 不变
          static const QImage ic(QString::fromLatin1(":/ok_icon.png"));   // r43：静态缓存（原来每帧解码 PNG）
          if (!ic.isNull()) {
              p.save();
              if (!devUiReady()) p.setOpacity(0.35);      // 冲洗中：置暗（r19：预览就绪即正常亮起）
              p.setRenderHint(QPainter::SmoothPixmapTransform, true);
              p.drawImage(ob, ic);
              p.restore();
          } }
        { const QRectF cb2=tall?QRectF(UprightUi::cancel().adjusted(2,2,-2,-2)):QRectF(571,286,56,56);              // 原取消钮 (569,284,60,60) 中心 (599,314) 不变
          static const QImage ic(QString::fromLatin1(":/cancel_icon.png"));   // r43：静态缓存
          if (!ic.isNull()) {
              p.save();
              if (!devUiReady() && !devCancelAllowed()) p.setOpacity(0.35);   // 原片落盘后的忙碌/等定稿期允许点取消，图标保持正常亮度
              p.setRenderHint(QPainter::SmoothPixmapTransform, true);
              p.drawImage(cb2, ic);
              p.restore();
          } }
    }
    // 「全部不保留」读秒确认覆盖层（紧凑圆角面板；除按钮外的三段内容垂直均匀分布）
    if (m_devCancel) {
        if (!m_cancelSec) m_waitFrame.panelAt=QDateTime::currentMSecsSinceEpoch();
        p.fillRect(screen, QColor(10, 10, 10, 215));
        p.save(); if (tall) p.translate(-140,140);
        const QRect box(200, 116, 240, 150);
        p.save(); p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(QColor(212, 175, 55, 150), 1.5)); p.setBrush(QColor(0x20, 0x20, 0x20));
        p.drawRoundedRect(box, 16, 16); p.restore();
        // 三段内容（标题 / 数字+S / 说明）在按钮上方区域垂直均匀分布，各自居中；标题为醒目红色
        txt(p, QRect(box.left(), box.top(), box.width(), 36), Qt::AlignCenter, U("全部不保留"), 18, true, kRed);
        txt(p, QRect(box.left(), box.top() + 44, box.width(), 36), Qt::AlignCenter,
            QString(U("%1S")).arg(m_cancelSec>0 ? m_cancelSec : 5), 30, true, kYellow);   // 2026-12-23：读秒数字*S下移2px
        txt(p, QRect(box.left(), box.top() + 63, box.width(), 36), Qt::AlignCenter, U("后执行"), 12, false, kCream);   // 2026-12-23：“后执行”上移3px
        // 第三段：两个按钮水平对齐（全部删除 / 中断），中间空两个字符，中断无 ✕ 标记
        { QRect zb(212, box.bottom() - 47, 96, 38);
          plate(p, zb, false, 12, QColor(0, 0, 0, 0));
          txtInkCentered(p, zb, U("全部删除"), 15, true, kRed); }   // U23：文案与真实行为一致（删原片+成片+辅助文件）
        { QRect xb(332, box.bottom() - 47, 96, 38);
          plate(p, xb, false, 12, QColor(0, 0, 0, 0));
          txtInkCentered(p, xb, U("中断"), 15, true, kCream); }
        p.restore();
    }
    if (tall) { p.save(); p.translate(-140,140); }
    if (m_devDiscardPending) drawGalleryToast(p, U("正在删除…"));   // 2026-12-25：等 worker/重试期间持续显示，不受 m_msg 4秒计时影响
    else if (m_msg.isEmpty() && !m_devCancel && !m_devOut.isEmpty()
             && m_devOutNr == 0 && m_devFinalNr != 0 && m_nr != 0 && !m_devNrZeroActive)
        drawGalleryToast(p, U("质感未应用，请重试或选0档"));
    else if (!m_devCancel) drawGalleryToast(p, m_msg);
    if (tall) p.restore();   // U25：冲洗页删除/保存失败提示（m_msg 4秒计时）
}

// r27：点「确定」→ 提交全尺寸定稿 job（load → LUT → NR → save）。lutDone 回来后再按 m_devChoice 删文件并 openSurface(SMain)。
// 预览阶段的操作（对比/选项/降噪滑块）全是 800 宽小图 — 快；只在确认后才付全尺寸那笔时间。
// r28：650ms 渐显跑完后，自动提交全尺寸定稿（后台）。有保护：预览还在弄/正在等确定/已有一个定稿在跑 → 不重复提交。
void PCamWindow::submitDevFinal()
{
    if (!m_fg) { m_devFinalBgPending = true; if (m_devFinalT->isActive()) m_devFinalT->stop(); GLOG("BG final deferred (submit ignored in background)"); return; }   // 后台不提交、不自续timer；由setForeground(true)补排一次
    if (m_surf != SDev || m_devBusy || m_devConfirmWait || m_devFinalizing) return;
    if (m_pressId == 31 || m_pressId == 32) { m_devFinalT->start(150); return; }   // r84：正在拖 NR 滑块 → 推迟定稿（别把拖动中间值固化成全尺寸成片）
    if (!m_lut.isValid() || m_devPath.isEmpty()) return;
    if (!m_devFileReady) { GLOG("submitDevFinal: file not ready yet -> deferred"); return; }   // r33：缓冲预览先跑时，原片还没写盘 → 等 onCaptured 再叫
    m_devFinalT->stop();
    submitDevFinalNr(m_nr);   // U16：所有定稿入口统一经 submitDevFinalNr（唯一提交/看门狗/状态更新点）
}

// r28：点「确定」/划返回 → 若全尺寸定稿已完 → 立即执行选项并离开；还在后台跑 → 等它完成（确认等待态）再删文件并离开。
// U2/U3/U6/U16/U26：带有效档位（m_devOutNr）校验；零档确认不依赖缺失的 .nr0；保存定时器不能把待提交状态吞掉。
void PCamWindow::confirmDev()
{
    if (m_surf == SDev && m_devDiscardPending) { GLOG("DEV confirm ignored while discard pending"); return; }   // 2026-12-25：正在删除/重试时不接受确认
    if (m_surf != SDev || m_devBusy || m_devConfirmWait || m_devCancel) return;
    if (!m_devFileReady) return;   // v1.22 r120 修订：原片未落盘（内存缓冲预览先到）→ 确定先吞掉，等 onCaptured 后用户再点，不丢操作
    if (deferDevZoomConfirm()) return;
    if (m_discardRequested) {   // 第二轮（D1 回归）：全删只完成原片阶段→确定/划返必须继续清理，不能走“原片不可用→保留成片”
        GLOG("DEV confirm -> resume unfinished discard-all");
        devDiscardAll();
        return;
    }
    if (!devOwns(m_devPath)) {
        GLOG("DEV confirm: source unavailable, no discard");
        if (m_devFinalizing) {
            setMsg(U("原片不可用，请等待成片写完"));
            dirtyAll();
            return;
        }
        m_devChoice = 0;
        openSurface(SMain);
        setMsg(U("原片不可用，未删除成片"));
        return;
    }
    if (!m_lut.isValid() || m_devPath.isEmpty()) { openSurface(SMain); return; }
    if (m_devChoice == 2) {
        if (m_lastBytes <= 0 || QFileInfo(m_devPath).size() != m_lastBytes ||
            m_devPath.compare(m_devOutPath, Qt::CaseInsensitive) == 0) {
            setMsg(U("原片校验失败，未删除成片")); dirtyAll(); return;
        }
        // Keep the original. Revoke all pending commits, even when 0-level is selected.
        m_devFinalT->stop();
        m_lutWorker->abortJob();
        ++m_devJobId;
        m_devFinalizing = false; m_devFinalWantsNr0 = false;
        m_devConfirmAfterBg = false; m_devFinalBgPending = false;
        if (m_devFinalWatchT) m_devFinalWatchT->stop();
        if (m_lutWorker->busy()) {
            m_devConfirmWait = true; m_devFinalSubmitClock.start();
            m_anim->start(); dirtyAll();
            QTimer::singleShot(60, this, SLOT(onDevFinalWatch()));
            GLOG("DEV keep original -> wait for aborted worker to release temp files");
        } else finishDevConfirmed();
        return;
    }
    m_devFinalT->stop();   // U16：先保留“曾排定定稿”的语义再停表；零档分支由下面主动选择正确动作，不让 650ms 定时器丢确认
    if (m_devNrZeroActive) {   // 当前有效档=0：不重跑参数；用已有nr0缓存/等这一次在途定稿产出nr0，再把0档成片落到最终名再按选项离开
        m_lutWorker->setSkipNr0(false);   // 0档目标可能仍需worker产出.nr0，绝不能skip
        const QString zDst = devOutputPath();
        if (zDst.isEmpty()) {
            submitDevFinalNr(0);
            if (m_devFinalizing) { m_devConfirmWait = true; m_anim->start(); dirtyAll(); }
            return;
        }
        if (m_devOutNr == 0 && devOutputFileValid(m_devOut)) { GLOG("DEV confirm zero -> current output already 0-level; finish"); finishDevConfirmed(); return; }
        QString nr0 = m_nr0Path;
        if (nr0.isEmpty() || !QFile::exists(nr0)) { const QString g = zDst + ".nr0"; if (QFile::exists(g)) nr0 = g; }
        if (m_devFinalizing) {
            if (m_devFinalNr == 0) {
                // 在途就是0档成片本身：等它落地，不依赖 .nr0（U26）
                m_devConfirmWait = true; m_anim->start(); dirtyAll(); GLOG("DEV confirm zero -> wait in-flight 0-level final"); return;
            }
            if (!nr0.isEmpty()) {
                // pre-NR .nr0 已在盘上：不再等调整档剩余NR+保存，立即中止并直接用0档备份落最终名
                m_lutWorker->abortJob(); m_devJobId++; m_devFinalizing = false; m_devFinalT->stop(); m_devOut.clear(); m_devOutNr = -1;
                if (m_devFinalWatchT) m_devFinalWatchT->stop();
                GLOG("DEV confirm zero -> nr0 ready; abort remaining adjusted final");
            } else {
                m_devConfirmWait = true; m_anim->start(); dirtyAll(); GLOG("DEV confirm zero -> wait in-flight final for nr0"); return;
            }
        }
        if (m_devOutNr == 0 && devOutputFileValid(m_devOut)) { finishDevConfirmed(); return; }
        if (!nr0.isEmpty() && devAtomicMoveOrCopy(nr0, zDst, m_devJobId)) {   // 2026-12-23：完整文件同卷改名，避免主线程整份复制被写卡拖住（日志RSP paint6991ms）
            m_devOut = zDst; m_devOutNr = 0; m_devFinalNr = 0;
            if (!QFile::exists(nr0) && m_nr0Path == nr0) m_nr0Path.clear();
            GLOG("DEV confirm zero -> materialized 0 output from cached nr0 (no reprocess; fast atomic move)");
            finishDevConfirmed();
            return;
        }
        // U26：没有可用 .nr0 且无在途任务时，直接提交一次 0 档定稿生成成片；绝不空等永不出现的 nr0。
        GLOG(QString("DEV confirm zero -> no usable nr0 (%1); submit direct 0-level final").arg(nr0.isEmpty() ? "missing" : "copy failed"));
        submitDevFinalNr(0);
        if (m_devFinalizing) { m_devConfirmWait = true; m_anim->start(); dirtyAll(); GLOG("DEV confirm zero -> start direct 0-level final; wait"); return; }
        setMsg(U("保存未启动，请重试")); dirtyAll();
        return;
    }
    if (m_devFinalizing) { m_lutWorker->setSkipNr0(true); m_devConfirmWait = true; m_anim->start(); dirtyAll(); GLOG("DEV confirm -> wait final (nr0 backup skipped: leaving)"); return; }
    const bool outUsable = devOutputFileValid(m_devOut) && m_devOut != m_devPath;
    if (outUsable && m_devOutNr == m_nr) { finishDevConfirmed(); return; }
    const bool nrFallbackOut = outUsable && m_devOutNr == 0 && m_devFinalNr != 0 && m_devFinalNr == m_nr && m_nr != 0;
    if (nrFallbackOut) {   // 第二轮：NR 被内存闸跳过，当前盘上就是有效的 LUT-only/0 档成片
        if (m_devChoice == 0) {   // 全部保留：直接接受这份 0 档成片，不再每按一次确定就重跑全尺寸 NR
            GLOG("DEV confirm -> accept NR-skipped 0-level output (keep original+output)");
            finishDevConfirmed();
            return;
        }
        setMsg(U("质感未应用，请重试或选0档")); dirtyAll();   // 仅存成片：不能偷偷删原片；要求先明确切到 0 档
        GLOG("DEV confirm blocked: NR-skipped output; switch to 0-level for final-only");
        return;
    }
    GLOG(QString("DEV confirm -> no matching final (outValid=%1 outNr=%2 needNr=%3); submit current NR").arg(outUsable ? 1 : 0).arg(m_devOutNr).arg(m_nr));
    m_devOut.clear(); m_devOutNr = -1;
    m_lutWorker->setSkipNr0(true);
    submitDevFinalNr(m_nr);
    if (m_devFinalizing) { m_devConfirmWait = true; m_anim->start(); dirtyAll(); }
    else { setMsg(U("保存未启动，请重试")); dirtyAll(); }
}

void PCamWindow::devTap(const QPoint &pt0)
{
    if (m_devDiscardPending) return;   // 2026-12-25：删除等待/重试期间所有 tap 忽略，直到成功删除或重试用尽才恢复交互
    // r23：回到用「抬起点」判定（pt0）；r20 改成 m_press 可能用到过期的按下点 → 第一下点空
    const QPoint pt = portrait() && (m_devCancel || pt0.y()>=480) ? UprightUi::devControl(pt0,m_devCancel) : pt0;
    GLOG(QString("DEV tap %1,%2 busy=%3 st=%4 nr=%5 choice=%6 showLut=%7").arg(pt.x()).arg(pt.y()).arg(m_devBusy ? 1 : 0).arg(m_devStage).arg(m_nr).arg(m_devChoice).arg(m_devShowLut ? 1 : 0));
    // r41：双击图片（左侧画面区）→ 质感调节归零（取代原来“点名称归零”的位置）
    if (!m_devCancel && devUiReady() && devTextureAtRest() && pt.x() < m_dz.view.width() && pt.y() >= 0 && pt.y() < m_dz.view.height()) {   // r67：读秒覆盖层时不触发双击归零
        const qint64 tnow = QDateTime::currentMSecsSinceEpoch();
        const qint64 dt = tnow - m_devLastTapT;
        // 2026-12-23：07:25日志显示大量二击间隔落在600–1000ms被600ms拒（位移都≤30px）→ 放宽900ms/72px；dt>=0防时钟回拨。
        // 图片区单击没有其它动作，放宽只提高二击容错；未命中写 dt/dist 供日志复核。
        const qint64 tapDoubleMs = 900; const int tapDoublePx = 72;
        const int tapDist = (pt - m_devLastTapPt).manhattanLength();
        if (m_devLastTapT > 0 && dt >= 0 && dt <= tapDoubleMs && tapDist <= tapDoublePx) {
            m_devLastTapT = 0;
            // 双击=实际生效档位切换（用户确认）：生效0档时确定保存0档；再双击恢复调整档并按调整参数保存，可循环。
            // 本操作只切换选择/显示源，不启动预览/定稿重处理（参数只执行一次）；m_nr始终保留调整档用于切回与这一次正常定稿。
            if (!m_devFade && m_nr != 0 && !m_devGraded.isNull() && !m_devGraded0.isNull()) {
                m_devShowLut = true;   // 若此前在看原片：双击对比必须先切回成片视图，否则只改档位/滑块但画面仍是原片，看不到对比
                m_devNrZeroActive = !m_devNrZeroActive;
                GLOG(QString("DEV double-tap -> active NR %1 (m_nr=%2 kept, view=final, cached previews only; no reprocess)").arg(m_devNrZeroActive ? "zero" : "adjusted").arg(m_nr));
                dirtyAll();
            } else if (m_nr == 0) GLOG("DEV double-tap ignored (NR=0, nothing to toggle)");
            else GLOG("DEV double-tap ignored (no cached previews or fade busy)");
            return;
        } else if (m_devLastTapT > 0 && !m_drag && dt >= 0)
            GLOG(QString("DEV double-tap rejected dt=%1ms dist=%2px (limits %3/%4)").arg(dt).arg(tapDist).arg(tapDoubleMs).arg(tapDoublePx));
        if (!m_drag) { m_devLastTapT = tnow; m_devLastTapPt = pt; }
        else m_devLastTapT = 0;                 // r102：拖动的 release（tapDist<=16）不算首击
    } else m_devLastTapT = 0;
    if (m_devCancel) {
        // 读秒确认：全部删除=立即删原片+成片并退出；中断=停止读秒回冲洗界面重选
        if (m_cancelSec<=0) return;
        if (QRect(212, 218, 96, 38).contains(pt)) {
            m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock();
            devDiscardAll();   // U23：「全部删除」= 立即彻底放弃当前照片（原片+成片+.nr0/.tmp 全删，马上退出）
        } else if (QRect(332, 218, 96, 38).contains(pt)) {
            m_devCancel = false; m_devConfirmWait = false;   // 2026-12-24：中断读秒也清确认意图
            m_cancelT->stop();
            dirtyAll();
        }
        return;
    }
    if ((devCancelAllowed() || devUiReady()) && QRect(569, 284, 60, 60).contains(pt)) {
        m_devDiscardTries = 0; m_devDiscardWaitClock = GosClock();
        clearDevZoom(); m_devCancel = true; m_cancelSec = 0;
        // Prioritize a single complete, opaque-backed frame over pending previews.
        // No nested event loop and no file operation on the input path.
        m_cancelT->stop();
        repaint();
        if (m_devCancel && !m_cancelSec) dirtyAll(); // occluded or deferred by Qt
        return;
    }
    if (!devUiReady() && m_restore0AfterFinal && QRect(489, 12, 140, 50).contains(pt)) {
        m_devShowLut = !m_devShowLut; if (m_dz.zoom > 1.01) devZoomChanged();   // r91：等 0 档定稿交备份窗口里，仍可切换「看原图/看成片」（只改显示，不动处理）
        dirtyAll();   // r92：整屏重绘（原局部 rect 盖不全画面边框线 x=480/y=33/356）
        return;
    }
    if (devUiReady()) {
        if (QRect(489, 12, 140, 50).contains(pt)) { if (devUiReady()) { m_devShowLut = !m_devShowLut; if (m_dz.zoom > 1.01) devZoomChanged(); dirtyAll(); } return; }   // r92：整屏重绘（局部 rect 漏边框线）
        for (int i = 0; i < 3; i++) {                                   // 三个保留选项：单选，仅高亮不执行
            if (QRect(489, 80 + i * 68, 140, 50).contains(pt)) { m_devChoice = i; dirtyAll(); return; }
        }
        if (QRect(491, 284, 60, 60).contains(pt)) { confirmDev(); return; }   // r27：确定 → 跑全尺寸定稿；完成后再删/离开

    }
}
