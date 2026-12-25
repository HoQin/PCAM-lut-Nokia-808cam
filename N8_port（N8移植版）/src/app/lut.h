// Pcam LUT 引擎：解析 .cube 3D LUT 并用「整数定点四面体插值」套色。
// 808 为软浮点（-msoft-float），浮点插值极慢，故全程用 15 位定点 32 位整数（单周期乘法，无 64 位乘法）。
#ifndef LUT_H
#define LUT_H

#include <QImage>
#include <QString>
#include <QVector>
#include <QAtomicInt>

class Lut
{
public:
    Lut() : m_size(0) { for (int k = 0; k < 3; k++) { m_dmin[k] = 0.0f; m_dmax[k] = 1.0f; } }
    bool load(const QString &path);       // 解析 .cube（快速 strtod，输出 16 位定点表）
    bool isValid() const { return m_size >= 2 && m_data.size() == m_size * m_size * m_size * 3; }
    int size() const { return m_size; }
    const void *dataKey() const { return m_data.isEmpty() ? 0 : (const void *)m_data.constData(); }   // 2026-12-25：实时预览帧缓存身份（LUT重载后地址变化即失效）
    QString name() const { return m_name; }
    QString path() const { return m_path; }   // 2026-12-23：LUT文件路径身份（同名不同内容LUT不得复用旧缓存）
    // 对 RGB32/ARGB32 图像原地套用 LUT（整数四面体插值）
    void apply(QImage &img) const;
    // 读 src 写 dst 的无拷贝变体（取景实时预览用：dst 为复用缓冲，避免每帧整幅拷贝）。abortFlag 传 0 = 永不中止
    void applyInto(const QImage &src, QImage &dst, const QAtomicInt *abortFlag = 0) const;
    // 后台 worker 专用：原地套用，且可在 g_jobAbort 时中止（主线程实时预览不要用这个）
    void applyAbortable(QImage &img) const;
private:
    int m_size;                           // 网格边长（如 33）
    QVector<quint16> m_data;              // size^3 * 3 个 quint16（0..65535）
    QString m_name;
    QString m_path;               // load()来源路径；用于全尺寸LUT底图缓存/择图预执行身份校验
    float m_dmin[3];                      // r101：.cube DOMAIN_MIN / LUT_3D_INPUT_RANGE（默认 0）
    float m_dmax[3];                      // r101：.cube DOMAIN_MAX / LUT_3D_INPUT_RANGE（默认 1）
};

#endif
