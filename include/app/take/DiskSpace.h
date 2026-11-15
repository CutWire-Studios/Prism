#pragma once

#include <QList>
#include <QSize>
#include <QString>
#include <QtGlobal>

/// Free-space estimates for recording and export. The byte rates are heuristics: a take's video is
/// a high-bitrate intermediate, so it is sized by pixels per second rather than measured.
namespace DiskSpace {

constexpr qint64 kRecordFloorBytes = 500LL * 1024 * 1024;
constexpr double kWarnMinutes = 10.0;

struct RecordPlan {
    QSize screen;
    int fps = 60;
    QList<QSize> sources;
    int audioStems = 0;
    bool logs = false;
};

double recordBytesPerSecond(const RecordPlan &plan);
/// Estimated size of an export; GIFs are larger per pixel than MP4s.
qint64 exportBytes(const QSize &size, int fps, double seconds, const QString &format, bool audio);
/// -1 when the rate is unknown.
double minutesRemaining(qint64 freeBytes, double bytesPerSecond);
/// Free bytes on the volume holding `path` (or its nearest existing parent); -1 if unknown.
qint64 freeBytes(const QString &path);
QString formatBytes(qint64 bytes);

}
