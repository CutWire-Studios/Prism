#include "app/compose/FrameSource.h"

#include <algorithm>
#include <cmath>

extern "C" {
#include <libavutil/frame.h>
#include <libswscale/swscale.h>
}

FrameSource::FrameSource()
{
    m_decoder.setSoftwareOnly(true);
}

FrameSource::~FrameSource() = default;

bool FrameSource::open(const QString &path, double fps)
{
    close();
    if (!m_decoder.open(path))
        return false;
    const double fileFps = 1.0 / std::max(1e-6, m_decoder.frameDurationSeconds());
    m_fps = fps > 0 ? fps : fileFps;
    return true;
}

void FrameSource::close()
{
    m_decoder.close();
    m_cache.clear();
}

qint64 FrameSource::frameCount() const
{
    return qint64(std::floor(m_decoder.duration() * m_fps + 0.5));
}

QImage FrameSource::frameAt(qint64 localNs)
{
    if (!isOpen())
        return {};
    qint64 index = std::max<qint64>(0, qint64(std::floor(double(localNs) * 1e-9 * m_fps + 1e-6)));
    const qint64 count = frameCount();
    if (count > 0)
        index = std::min(index, count - 1);

    for (int i = 0; i < m_cache.size(); ++i) {
        if (m_cache.at(i).index == index) {
            if (i > 0)
                m_cache.move(i, 0);
            return m_cache.first().image;
        }
    }
    const QImage image = decode(index);
    if (image.isNull())
        return {};
    m_cache.prepend({index, image});
    while (m_cache.size() > kCacheSize)
        m_cache.removeLast();
    return image;
}

QImage FrameSource::decode(qint64 index)
{
    DecodedVideoFrame decoded;
    if (!m_decoder.decodeAt((double(index) + 0.5) / m_fps, decoded) || !decoded.frame)
        return {};
    const AVFrame *f = decoded.frame.get();
    if (f->format != AV_PIX_FMT_NV12 && f->format != AV_PIX_FMT_YUV420P)
        return {};

    QImage out(f->width, f->height, QImage::Format_RGBA8888);
    SwsContext *sws = sws_getContext(f->width, f->height, AVPixelFormat(f->format), f->width, f->height,
                                     AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!sws)
        return {};
    const bool full = f->color_range == AVCOL_RANGE_JPEG;
    const int *coeff = sws_getCoefficients(f->colorspace == AVCOL_SPC_BT709 || f->colorspace == AVCOL_SPC_UNSPECIFIED
                                               ? SWS_CS_ITU709
                                               : SWS_CS_DEFAULT);
    sws_setColorspaceDetails(sws, coeff, full ? 1 : 0, sws_getCoefficients(SWS_CS_DEFAULT), 1, 0, 1 << 16, 1 << 16);
    uint8_t *dst[4] = {out.bits(), nullptr, nullptr, nullptr};
    int dstStride[4] = {int(out.bytesPerLine()), 0, 0, 0};
    sws_scale(sws, f->data, f->linesize, 0, f->height, dst, dstStride);
    sws_freeContext(sws);
    return out;
}
