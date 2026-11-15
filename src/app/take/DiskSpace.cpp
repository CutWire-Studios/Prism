#include "app/take/DiskSpace.h"

#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QStorageInfo>

#include <algorithm>

namespace {

constexpr double kScreenBitsPerPixel = 0.2;
constexpr double kSourceBitsPerPixel = 0.15;
constexpr double kStemBytesPerSecond = 130'000;
constexpr double kLogBytesPerSecond = 30'000;
constexpr double kMp4BitsPerPixel = 0.12;
constexpr double kGifBitsPerPixel = 1.2;
constexpr double kAudioBytesPerSecond = 24'000;

}

namespace DiskSpace {

double recordBytesPerSecond(const RecordPlan &plan)
{
    const double fps = std::max(1, plan.fps);
    double bytes = double(plan.screen.width()) * plan.screen.height() * fps * kScreenBitsPerPixel / 8.0;
    for (const QSize &s : plan.sources)
        bytes += double(s.width()) * s.height() * fps * kSourceBitsPerPixel / 8.0;
    bytes += plan.audioStems * kStemBytesPerSecond;
    if (plan.logs)
        bytes += kLogBytesPerSecond;
    return bytes;
}

qint64 exportBytes(const QSize &size, int fps, double seconds, const QString &format, bool audio)
{
    const bool gif = format == QLatin1String("gif");
    const double bpp = gif ? kGifBitsPerPixel : kMp4BitsPerPixel;
    double bytes = double(size.width()) * size.height() * std::max(1, fps) * bpp / 8.0 * seconds;
    if (audio && !gif)
        bytes += kAudioBytesPerSecond * seconds;
    return qint64(bytes);
}

double minutesRemaining(qint64 freeBytes, double bytesPerSecond)
{
    if (freeBytes < 0 || bytesPerSecond <= 0)
        return -1;
    return double(freeBytes) / bytesPerSecond / 60.0;
}

qint64 freeBytes(const QString &path)
{
    QFileInfo info(path);
    while (!info.exists() && !info.isRoot()) {
        const QString parent = info.absolutePath();
        if (parent == info.absoluteFilePath())
            break;
        info = QFileInfo(parent);
    }
    const QStorageInfo storage(info.absoluteFilePath());
    return storage.isValid() ? storage.bytesAvailable() : -1;
}

QString formatBytes(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 1);
}

}
