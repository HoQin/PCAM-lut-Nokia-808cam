// U30：FNV-1a(源路径) + 档位 → 固定 seed；同一张图同一档的预览/即时预览/成片颗粒随机序列一致，可重复验收。
static quint32 nrSeedFor(const QString &src, int nr)
{
    quint32 h = 2166136261u;
    for (int i = 0; i < src.length(); i++) { h ^= (quint32)src.at(i).unicode(); h *= 16777619u; }
    h ^= (quint32)nr * 2654435761u;
    h ^= 0x6A09E667u;
    return h ? h : 1u;
}

static const QSize kDevPreviewFit(820, 460);   // 2026-12-23：冲洗预览像素高于屏幕约100（屏高360→460），4:3约613×460、16:9约818×460，保清晰度
// 808 左六项用单调时钟。移动阶段保留原图层，只在尾段交叉淡入背景。
static const int kOptTransMs = 192;
static const int kOptLeadMs = 10;
static const int kDevFadeMs = 1200;   // 2026-12-26 808：负片→正片 1.2 秒渐显（原 3s；慢预览下只剩0.2–0.4s，改为正片就绪才起播）
static qint64 g_devFadeClockS = -1, g_devFadePrevMs = 0, g_devFadeMaxGap = 0; static int g_devFadeFrames = 0;   // 2026-12-26：渐显帧统计日志（不改行为）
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

