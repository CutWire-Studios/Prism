#pragma once

#include "core/media/VideoDecoder.h"

#include <QImage>
#include <QList>
#include <QString>

#include <memory>

/// Synchronous exact-frame access to one video file. Frame `n` is the frame covering
/// n / fps; asking for the same index always yields the same pixels. Software decode.
class FrameSource {
public:
    FrameSource();
    ~FrameSource();

    /// `fps` <= 0 takes the rate from the file.
    bool open(const QString &path, double fps = 0);
    void close();
    bool isOpen() const { return m_decoder.isOpen(); }

    QSize size() const { return m_decoder.codedSize(); }
    double fps() const { return m_fps; }
    qint64 frameCount() const;

    /// RGBA8888, top row first. `localNs` is time from the file's first frame; times before 0 or
    /// after the last frame give the first and last frames. A null image means decoding failed.
    QImage frameAt(qint64 localNs);

private:
    struct Entry {
        qint64 index;
        QImage image;
    };

    QImage decode(qint64 index);

    static constexpr int kCacheSize = 8;

    VideoDecoder m_decoder;
    double m_fps = 30;
    QList<Entry> m_cache;   // most recently used first
};
