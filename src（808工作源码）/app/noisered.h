// v1.2-beta r16：降噪引擎（冲洗页「降噪」滑块使用）
// 全整数实现，808（ARM11 / 软浮点）友好；在 LutWorker 后台线程执行，不阻塞 UI。
// level: -50..+50；0 = 不处理；<0 = 质感减弱（亮度 guided filter + 色度平滑，仅暗部/中间调块）；
//        >0 = 质感增强（细节增强：亮度 3×3 USM 锐化 + 平滑胶片颗粒）。
//        （r105 修正注释：r40 已把正负两端对调，原注释写反了；实现见 noisered.cpp）
// r88：12MP 内存安全 —— 负档亮度与色度复用临时平面（最多 5 字节/像素），结果完成后再提交，
//      入口按剩余堆预检，不足则不改动 img 直接返回；分配失败兜底 catch，不闪退。
#ifndef NOISERED_H
#define NOISERED_H
#include <QImage>
#include <QAtomicInt>
extern QAtomicInt g_jobAbort;   // r28：长任务中止标志（滑块重调/取消时由主线程置 true）
// nrApply 的 refWidth>0 表示预览，传原图按显示方向的宽度；0 表示全尺寸成片。
// 正档增强弱细节，强边沿用分段 USM 增益，预览取成片增益的 60%。颗粒 +1=0.9px，+50 按 5/8/12MP 对应 1.6/2.4/3.4px。
// 负档仍按参考宽度缩放滤波半径。JPEG 质量 80/90/100 继续微调颗粒幅度和锐化增益。
// seedOverride!=0：使用调用方的确定性颗粒 seed（U30：预览/成片按源图+档位共享 seed），0=旧行为按当前时间。
// grainEnabled=false 仅关闭正档模拟颗粒，零档、负档和同档锐化保持不变。
bool nrApply(QImage &img, int level, int refWidth = 0, int jpegQuality = 80, quint32 seedOverride = 0, bool grainEnabled = true);
// r93：主线程即时预览专用 —— 不受 g_jobAbort 影响（否则上一次 abort 没清时整段 NR 静默跳过）
bool nrApplyNoAbort(QImage &img, int level, int refWidth = 0, int jpegQuality = 80, quint32 seedOverride = 0, bool grainEnabled = true);
// Independent cancellation for the bounded, screen-size preview.
bool nrApplyPreviewCancelable(QImage &img, int level, int refWidth, int quality,
                              quint32 seed, bool grain, const QAtomicInt *cancel);
#endif
