#pragma once

#include "app/compose/ComposePlan.h"

#include <QCoreApplication>
#include <QString>

#include <atomic>
#include <functional>
#include <memory>

class QOffscreenSurface;

struct OfflineJob {
    std::shared_ptr<const ComposeTake> take;
    ComposePlan plan;
    QString outputPath;
    QString encoder = QStringLiteral("auto");
};

struct OfflineResult {
    bool ok = false;
    bool cancelled = false;
    QString error;
    qint64 frames = 0;
};

/// Renders a Compose plan frame by frame on the calling thread and writes an MP4 or GIF. Frame
/// `i` is the picture at output time i * 1e9 * fpsDen / fpsNum, so a run depends on nothing but
/// the take and the plan. Runs on any thread; `surface` must have been created on the GUI thread.
class OfflineRenderer {
    Q_DECLARE_TR_FUNCTIONS(OfflineRenderer)

public:
    static constexpr int kGifMaxFps = 30;
    static constexpr int kAudioRate = 48000;

    using Progress = std::function<void(double)>;

    static qint64 frameCount(qint64 durationNs, int fpsNum, int fpsDen = 1);
    static qint64 frameTimeNs(qint64 index, int fpsNum, int fpsDen = 1);

    /// A cancelled or failed run removes the partial output file.
    OfflineResult run(const OfflineJob &job, QOffscreenSurface *surface, const std::atomic_bool &cancel,
                      const Progress &progress);

private:
    OfflineResult runVideo(const OfflineJob &job, QOffscreenSurface *surface, const std::atomic_bool &cancel,
                           const Progress &progress);
    OfflineResult runGif(const OfflineJob &job, QOffscreenSurface *surface, const std::atomic_bool &cancel,
                         const Progress &progress);
};
