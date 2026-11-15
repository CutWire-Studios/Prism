#pragma once

#include "app/compose/AutoZoom.h"
#include "app/compose/ComposeGraph.h"
#include "app/compose/CursorTrack.h"
#include "app/compose/KeystrokeOverlay.h"
#include "app/compose/PipPlacement.h"
#include "app/compose/SpringCamera.h"
#include "app/compose/TimeMap.h"
#include "app/take/TakeManifest.h"

#include <QColor>
#include <QSize>
#include <QVector>

#include <optional>

/// A take opened for composing: its manifest and the logs that drive the renderer. Times are
/// nanoseconds on the take's clock.
struct ComposeTake {
    QString dir;
    TakeManifest manifest;
    CursorTrack cursor;
    QVector<KeyEvent> keys;

    static std::optional<ComposeTake> load(const QString &dir, QString *error = nullptr);

    const TakeStream *screen() const;
    QString streamPath(const TakeStream &stream) const;
    /// First to last frame of the screen stream.
    qint64 startNs() const;
    qint64 endNs() const;
};

struct CursorStyle {
    QString shape = QStringLiteral("recorded");     // recorded, arrow or dot
    double  size = 1.0;
    double  smoothingMs = 60;
    bool    idleFade = false;
    double  idleSeconds = 2.0;
    QString rippleStyle = QStringLiteral("ring");   // none, ring or filled
    QColor  rippleColor = Qt::white;
    double  rippleDurationMs = 500;
};

struct FrameStyle {
    QString background = QStringLiteral("gradient");    // color, gradient, image or blur
    QColor  color = QColor(0x1e2540);
    QColor  color2 = QColor(0x6b3fa0);
    double  gradientAngle = 45;
    QString imagePath;
    double  padding = 0.06;         // of the shorter output side
    double  cornerRadius = 16;      // pixels at 1080 output height
    double  shadowSize = 40;
    double  shadowOpacity = 0.45;
    double  borderWidth = 0;
    QColor  borderColor = Qt::white;
};

struct ExportSettings {
    QString format = QStringLiteral("mp4");
    int     width = 1920;
    int     height = 1080;
    int     fps = 30;
    QString codec = QStringLiteral("h264");
    bool    deterministic = false;      // software encode on one thread
    QString gifDither = QStringLiteral("sierra2_4a");
    bool    gifLoop = true;
};

struct AudioMixInput {
    QString streamId;
    double  gainDb = 0;
    bool    mute = false;
};

/// Which stems make the soundtrack and how they are balanced. System audio ducks under the mic.
struct AudioMixPlan {
    QList<AudioMixInput> inputs;
    bool   duck = false;
    double duckAmountDb = 12;
    double duckAttackMs = 40;
    double duckReleaseMs = 350;
};

/// What the renderer needs, resolved from the graph.
struct ComposePlan {
    struct Layer {
        bool    screen = true;
        QString streamId;
        std::optional<PipStyle> pip;    // routed through a PipPlace; otherwise drawn full canvas
    };

    QList<Layer> layers;                    // bottom to top
    std::optional<CursorStyle> cursor;
    std::optional<FrameStyle> frame;
    QList<ZoomRegion> regions;
    SpringParams spring;
    bool hasCamera = false;
    bool springUsesCursor = false;
    std::optional<KeystrokeStyle> keystrokes;
    TimeMap timeMap;
    AudioMixPlan audio;
    ExportSettings exportSettings;

    /// A graph that is not connected to an Export node yields an empty plan.
    static ComposePlan fromGraph(const ComposeGraph &graph, const ComposeTake &take);
};

namespace ComposeParams {

AutoZoomParams autoZoom(const QVariantMap &params);
QVariantList regionsToVariant(const QList<ZoomRegion> &regions);
QList<ZoomRegion> regionsFromVariant(const QVariantList &list);

}

namespace ComposeDefaults {

/// Replaces the graph with ScreenIn, CursorIn, AutoZoom, SpringCamera, CursorRender, Frame,
/// TimeMap and Export, wired up, with the TimeMap covering the whole take and AutoZoom's regions
/// generated. A PipPlace per extra source stream (placed from the take's layout, at most three,
/// joined by a Layer), a disabled KeystrokeOverlay when the take logged keys, and an AudioIn per
/// stem into an AudioMix are added when the take has them. The undo stack is left empty.
void buildGraph(ComposeGraph &graph, const ComposeTake &take);

/// Regions regenerated from the take's cursor log with the node's current settings. Locked and
/// edited regions already on the node are kept.
QList<ZoomRegion> regenerateZoom(const ComposeGraph &graph, const ComposeTake &take, int autoZoomNode);

}
