// Pcam LUT 引擎：解析 .cube 3D LUT 并用「整数定点四面体插值」套色。
// 808 / N8 的像素热循环使用 32 位整数，权重和 255×128，末端统一舍入。
#ifndef LUT_H
#define LUT_H

#include <QImage>
#include <QByteArray>
#include <QString>
#include <QVector>
#include <QAtomicInt>

class Lut
{
public:
    Lut() : m_size(0) { for (int k = 0; k < 3; k++) { m_dmin[k] = 0.0f; m_dmax[k] = 1.0f; } }
    bool load(const QString &path);       // 解析 .cube（整数解析，输出 16 位定点表）
    bool isValid() const { return m_size >= 2 && m_data.size() == m_size * m_size * m_size * 3; }
    bool sourceCurrent() const;
    int size() const { return m_size; }
    const void *dataKey() const { return m_data.isEmpty() ? 0 : (const void *)m_data.constData(); }   // 2026-12-25：实时预览帧缓存身份（LUT重载后地址变化即失效）
    QString name() const { return m_name; }
    QString path() const { return m_path; }   // 2026-12-23：LUT文件路径身份（同名不同内容LUT不得复用旧缓存）
    // 对 RGB32/ARGB32 图像原地套用 LUT（整数四面体插值）
    void apply(QImage &img) const;
    // 读 src 写 dst 的无拷贝变体（取景实时预览用：dst 为复用缓冲，避免每帧整幅拷贝）。abortFlag 传 0 = 永不中止
    // For a full upright gallery original, supply its EXIF orientation
    // and a separate destination. Output uses the JPEG sensor order.
    void applyInto(const QImage &src, QImage &dst, const QAtomicInt *abortFlag = 0, int uprightExif=1) const;
    // 后台 worker 专用：原地套用，且可在 g_jobAbort 时中止（主线程实时预览不要用这个）
    void applyAbortable(QImage &img) const;
private:
    // Pack the axis ID into the unused bits of each key. Equal fractions
    // may sort in either order: the weight between them is always zero.
    // Default domains have 8-bit fractions exactly, custom domains need 15 bits.
    template<bool Packed> static inline void gradeRow(const QRgb *src, QRgb *dst, int width,
                        const int *rx, const int *gy, const int *bz, const quint16 *d,
                        const int *steps, int side, int diagonal)
    {
#if defined(__GNUC__) && defined(__arm__) && defined(__ARM_ARCH_6__) && !defined(__thumb__)
        if (Packed) {
            // Keep the 16-bit LUT intact. A32 conditional swaps sort the
            // axis keys. Each weight is consumed at its vertex so that
            // the 12 halfword samples need no stack spill.
            if (width<=0) return;
            struct Args { const int *r,*g,*b; const quint16 *grid; const int *jump; int diag; const QRgb *end; };
            const Args a={rx,gy,bz,d,steps,diagonal,src+width};
            __asm__ volatile(
                "1:\n\t"
                "ldr r4,[%[in]],#4\n\t"
                "ldmia %[args],{r5-r9}\n\t"
                "uxtb r3,r4,ror #16\n\t"
                "uxtb r10,r4,ror #8\n\t"
                "uxtb r12,r4\n\t"
                "ldr r5,[r5,r3,lsl #2]\n\t"
                "ldr r6,[r6,r10,lsl #2]\n\t"
                "ldr r7,[r7,r12,lsl #2]\n\t"
                "add r3,r5,r6\n\t"
                "add r3,r3,r7\n\t"
                "mov r3,r3,lsl #12\n\t"
                "add r8,r8,r3,lsr #11\n\t"
                "cmp r5,r6\n\t"
                "movlt r4,r5\n\t"
                "movlt r5,r6\n\t"
                "movlt r6,r4\n\t"
                "cmp r6,r7\n\t"
                "movlt r4,r6\n\t"
                "movlt r6,r7\n\t"
                "movlt r7,r4\n\t"
                "cmp r5,r6\n\t"
                "movlt r4,r5\n\t"
                "movlt r5,r6\n\t"
                "movlt r6,r4\n\t"
                // c0. Accumulate R, G, B into r3, r10, r12 respectively.
                "ldrh r3,[r8]\n\t"
                "ldrh r10,[r8,#2]\n\t"
                "ldrh r12,[r8,#4]\n\t"
                "mov r14,r5,lsr #23\n\t"
                "rsb r4,r14,#255\n\t"
                "and r5,r5,#0x300000\n\t"
                "ldr r5,[r9,r5,lsr #18]\n\t"
                "mul r3,r4,r3\n\t"
                "mul r10,r4,r10\n\t"
                "mul r12,r4,r12\n\t"
                // c1 = c0 + steps[high.axis]
                "add r5,r8,r5,lsl #1\n\t"
                "sub r4,r14,r6,lsr #23\n\t"
                "ldrh r14,[r5]\n\t"
                "mov r6,r6,lsr #23\n\t"
                "mla r3,r14,r4,r3\n\t"
                "ldrh r14,[r5,#2]\n\t"
                "sub r6,r6,r7,lsr #23\n\t"
                "mla r10,r14,r4,r10\n\t"
                "ldrh r14,[r5,#4]\n\t"
                "ldr r5,[%[args],#20]\n\t"
                "mla r12,r14,r4,r12\n\t"
                // c2 = c3 - steps[low.axis]
                "and r4,r7,#0x300000\n\t"
                "ldr r9,[r9,r4,lsr #18]\n\t"
                "add r8,r8,r5,lsl #1\n\t"
                "mov r7,r7,lsr #23\n\t"
                "sub r9,r8,r9,lsl #1\n\t"
                "ldrh r4,[r9]\n\t"
                "ldrh r5,[r9,#2]\n\t"
                "ldrh r14,[r9,#4]\n\t"
                "mla r3,r4,r6,r3\n\t"
                "mla r10,r5,r6,r10\n\t"
                "mla r12,r14,r6,r12\n\t"
                // c3 and the same final divide by 65535 as below.
                "ldrh r4,[r8]\n\t"
                "ldrh r5,[r8,#2]\n\t"
                "ldrh r6,[r8,#4]\n\t"
                "mla r3,r4,r7,r3\n\t"
                "mla r10,r5,r7,r10\n\t"
                "mla r12,r6,r7,r12\n\t"
                "add r3,r3,#32768\n\t"
                "add r10,r10,#32768\n\t"
                "add r12,r12,#32768\n\t"
                "add r3,r3,r3,lsr #16\n\t"
                "add r10,r10,r10,lsr #16\n\t"
                "add r12,r12,r12,lsr #16\n\t"
                "ldr r4,[%[args],#24]\n\t"
                "and r3,r3,#0xff0000\n\t"
                "and r10,r10,#0xff0000\n\t"
                "orr r3,r3,#0xff000000\n\t"
                "orr r3,r3,r10,lsr #8\n\t"
                "orr r3,r3,r12,lsr #16\n\t"
                "cmp %[in],r4\n\t"
                "str r3,[%[out]],#4\n\t"
                "bne 1b"
                : [in] "+&r"(src),[out] "+&r"(dst)
                : [args] "r"(&a)
                : "r3","r4","r5","r6","r7","r8","r9","r10","r12","lr","memory","cc");
            return;
        }
#endif
        const int stepShift = Packed ? 20 : 13;
        const int fractionShift = Packed ? 23 : 16;
        const QRgb *end = src + width;
        while (src != end) {
            const QRgb pixel = *src++;
            const int r=rx[qRed(pixel)], g=gy[qGreen(pixel)], b=bz[qBlue(pixel)];
            // The sum wraps only in unused high bits. RGB offsets together
            // fit 20 bits for N<=65. In the extended layout RG fits 13 bits.
            const int base = Packed ? int((unsigned(r)+g+b)&0xfffffu)
                                    : 3*(int((unsigned(r)+g)&8191u)+(b&8191)*side);
            const int delta=r-g, neg=delta & (delta>>31);
            const int rgMax=r-neg, rgMin=g+neg;
            const int high=rgMax-b, low=b-rgMin;
            const int hi=rgMax-(high & (high>>31)), lo=rgMin+(low & (low>>31));
            const int mid=r ^ g ^ b ^ hi ^ lo;
            const quint16 *c0=d+base, *c3=c0+diagonal;
            const quint16 *c1=c0+steps[(hi>>stepShift)&3], *c2=c3-steps[(lo>>stepShift)&3];
            const int top=hi>>fractionShift, middle=mid>>fractionShift, bottom=lo>>fractionShift;
            const int w0=(Packed ? 255 : 32640)-top, w1=top-middle, w2=middle-bottom, w3=bottom;
            // Normal numerators are exact multiples of 128, so cancel that
            // factor before the four products, keeping final rounding identical.
            const int rounding=Packed ? 32768 : 4194368;
            const int shift=Packed ? 0 : 7;
            // Accumulate all three channels at one vertex before loading
            // the next. This keeps fewer table values live on ARM.
            int rr = rounding, gg = rounding, bb = rounding;
            rr += c0[0]*w0; gg += c0[1]*w0; bb += c0[2]*w0;
            rr += c1[0]*w1; gg += c1[1]*w1; bb += c1[2]*w1;
            rr += c2[0]*w2; gg += c2[1]*w2; bb += c2[2]*w2;
            rr += c3[0]*w3; gg += c3[1]*w3; bb += c3[2]*w3;
            rr >>= shift; gg >>= shift; bb >>= shift;
            *dst++ = qRgb((rr+(rr>>16))>>16, (gg+(gg>>16))>>16, (bb+(bb>>16))>>16);
        }
    }
    int m_size;                           // 网格边长（如 33）
    QVector<quint16> m_data;              // size^3 * 3 个 quint16（0..65535）
    QString m_name;
    QByteArray m_sourceKey;
    QString m_path;               // load()来源路径；用于全尺寸LUT底图缓存/择图预执行身份校验
    float m_dmin[3];                      // r101：.cube DOMAIN_MIN / LUT_3D_INPUT_RANGE（默认 0）
    float m_dmax[3];                      // r101：.cube DOMAIN_MAX / LUT_3D_INPUT_RANGE（默认 1）
};

#endif
