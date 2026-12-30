#ifndef PCAM_CAPTUREDECODE_P_H
#define PCAM_CAPTUREDECODE_P_H
#include "galleryjpeg_p.h"
// Owned and accessed exclusively by the LutWorker thread. No posted signals,
// no references to the capture buffer after decode(), one adjacent consumer.
class DevCaptureDecode
{
    Q_DISABLE_COPY(DevCaptureDecode)
    // Qt 4's JPEG handler special-cases QBuffer and may bypass its readData().
    // Expose a plain seekable QIODevice over the same immutable storage.
    class Input : public QIODevice
    {
    public:
        explicit Input(const QByteArray &bytes) : m_data(bytes.constData()), m_size(bytes.size()), m_at(0), m_stop(false) {}
        qint64 size() const { return m_size; }
        bool seek(qint64 offset)
        {
            if (stopped() || offset < 0 || offset > m_size || !QIODevice::seek(offset)) return false;
            m_at = int(offset);
            return true;
        }
        bool stopped()
        {
            if (!m_stop && g_jobAbort.fetchAndAddOrdered(0)) m_stop = true;
            return m_stop;
        }
    protected:
        qint64 readData(char *dst, qint64 size)
        {
            if (stopped()) return -1;
            const int got = int(qMin<qint64>(size, qMin(65536, m_size - m_at)));
            if (got <= 0) return 0;
            memcpy(dst, m_data + m_at, got);
            m_at += got;
            return stopped() ? -1 : got;
        }
        qint64 writeData(const char *, qint64) { return -1; }
    private:
        const char *m_data;
        int m_size, m_at;
        bool m_stop;
    };
public:
    DevCaptureDecode() : m_id(0), m_bytes(0) {}
    void clear()
    {
        m_pixels = QImage();
        m_id = m_bytes = 0;
        m_src.clear(); m_dst.clear();
    }
    void decode(QByteArray &data, const QString &src, const QString &dst, int id)
    {
        clear();
        try {
            const int n = data.size();
            if (n < 4 || n > 16 * 1024 * 1024 || id <= 0 || src.isEmpty() || dst.isEmpty()
                || src.compare(dst, Qt::CaseInsensitive) == 0 || g_jobAbort.fetchAndAddOrdered(0)) return;
            const uchar *p = reinterpret_cast<const uchar *>(data.constData());
            if (p[0]!=255 || p[1]!=216 || p[2]!=255 || p[n-2]!=255 || p[n-1]!=217) return;
            Input input(data);
            if (!input.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) return;
            QImageReader reader(&input, "jpg");
            const QSize dims = reader.size();
            const qint64 pixels = qint64(dims.width()) * dims.height();
            if (input.stopped() || !dims.isValid() || dims.isEmpty() || pixels > kLutMaxPixels) return;
#ifdef Q_OS_SYMBIAN
            PcamResources::FrameClaim overlap(dims.width(),dims.height());
            TInt ram = 0;
            if (HAL::Get(HALData::EMemoryRAMFree, ram) != KErrNone ||
                qint64(ram) < PcamResources::reserve(56) + pixels * 4 + overlap.competing()) return;
#endif
            QImage result;
#ifdef Q_OS_SYMBIAN
            // Keep the reader that inspected the size untouched for fallback.
            // Both devices reference the same bytes. Only one RGB frame lives.
            GosClock decode; decode.start();
            Input fast(data);
            if (fast.open(QIODevice::ReadOnly | QIODevice::Unbuffered))
                result=GalleryJpeg::capture(fast,dims,&g_jobAbort);
            if (fast.stopped()) return;
            const bool direct=!result.isNull();
#endif
            if (result.isNull() && (!reader.read(&result) || input.stopped() ||
                result.size()!=dims || !GalleryJpeg::complete(input,result,&g_jobAbort))) return;
            if (input.stopped()) return;
#ifdef Q_OS_SYMBIAN
            GLOG(QString("DEV capture full direct=%1 ms=%2 size=%3x%4")
                 .arg(int(direct)).arg(decode.elapsed()).arg(result.width()).arg(result.height()));
#endif
            m_src = src; m_dst = dst; m_id = id; m_bytes = n;
            m_pixels = result;
        } catch (...) {
            clear(); // Optional acceleration: normal file decode stays available.
        }
    }
    QImage take(const QString &src, const QString &dst, int id, bool eligible, const QString &stamp)
    {
        QImage result;
        try {
            if (eligible && id > 0 && m_id == id - 1 && !m_pixels.isNull()
                && src == m_src && dst == m_dst && !stamp.isEmpty() && !g_jobAbort.fetchAndAddOrdered(0)) {
                const QString current = lutInputStamp(src);
                if (!current.isEmpty() && stamp == src + "|" + current && QFileInfo(src).size() == m_bytes
                    && !g_jobAbort.fetchAndAddOrdered(0)) result = m_pixels;
            }
        } catch (...) {
            result = QImage();
        }
        clear();
        return result;
    }
private:
    QImage m_pixels;
    QString m_src, m_dst;
    int m_id, m_bytes;
};
#endif
