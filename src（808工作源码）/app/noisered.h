// v1.2-beta r16：降噪引擎（冲洗页「降噪」滑块使用）
// 全整数实现，808（ARM11 / 软浮点）友好；在 LutWorker 后台线程执行，不阻塞 UI。
// level: -50..+50；0 = 不处理；<0 = 质感减弱（亮度 guided filter + 色度平滑，仅暗部/中间调块）；
//        >0 = 质感增强（细节增强：亮度 3×3 USM 锐化 + 高斯噪点胶片颗粒）。
//        （r105 修正注释：r40 已把正负两端对调，原注释写反了；实现见 noisered.cpp）
// r88：12MP 内存安全 —— 盒式窗口/引导滤波改为逐行流式（峰值额外堆 ~5 字节/像素），
//      入口按剩余堆预检，不足则不改动 img 直接返回；分配失败兜底 catch，不闪退。
#ifndef NOISERED_H
#define NOISERED_H
#include <QImage>
#include <QAtomicInt>
extern QAtomicInt g_jobAbort;   // r28：长任务中止标志（滑块重调/取消时由主线程置 true）
// r26：refWidth>0 = 原图宽（预览小图按 w/refWidth 缩半径/块）；0 = 全尺寸原行为。
//      只用于负挡 guided filter，缩放后 r 有下限 1 → 并非严格等价。
// 同版修订（5MP颗粒适配）：正挡合成颗粒不读 refWidth，而是按实际处理宽度 w/4000（12MP基准）缩放颗粒格距，
//      使不同尺寸成片在手机屏幕同一显示比例下颗粒大小一致；jpegQuality=80/90/100 微调颗粒幅度（越高保留越多→略降）。
//      refWidth 仍用于负挡 guided filter；jpegQuality 默认80保持旧默认档幅度。
// seedOverride!=0：使用调用方的确定性颗粒 seed（U30：预览/成片按源图+档位共享 seed），0=旧行为按当前时间。
bool nrApply(QImage &img, int level, int refWidth = 0, int jpegQuality = 80, quint32 seedOverride = 0);
// r93：主线程即时预览专用 —— 不受 g_jobAbort 影响（否则上一次 abort 没清时整段 NR 静默跳过）
bool nrApplyNoAbort(QImage &img, int level, int refWidth = 0, int jpegQuality = 80, quint32 seedOverride = 0);
#endif
