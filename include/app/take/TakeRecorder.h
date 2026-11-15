#pragma once

#include "app/take/JsonlLog.h"
#include "app/take/TakeEvents.h"
#include "app/take/CaptureExclusion.h"
#include "app/take/DiskSpace.h"
#include "app/take/TakeManifest.h"
#include "core/platform/capture/InputTelemetry.h"
#include "core/platform/capture/ScreenCaptureBackend.h"
#include "core/sources/MediaSource.h"
#include "core/sources/SourceDescriptor.h"

#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVector>
#include <QtQml/qqmlregistration.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <vector>

class AudioInputCapture;
class AudioLoopbackCapture;
class AudioStemWriter;
class EncodeWorker;
class QJSEngine;
class QQmlEngine;

/// Records a take: the raw screen, cursor and key logs, audio stems and any extra Prism sources,
/// each stamped with MonoClock and written to its own file. Video is encoded on one worker thread
/// per stream; a frame that finds its queue full is dropped and reported in the manifest warnings.
/// Nothing is composited. Pausing removes the paused span
/// from every stream, so all of them stay on one continuous timeline.
class TakeRecorder : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(int countdownRemaining READ countdownRemaining NOTIFY countdownChanged)
    Q_PROPERTY(qint64 elapsedMs READ elapsedMs NOTIFY elapsedChanged)
    Q_PROPERTY(QString lastTakePath READ lastTakePath NOTIFY takeFinished)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorOccurred)
    Q_PROPERTY(QVariantList probes READ probes NOTIFY probesChanged)
    Q_PROPERTY(bool clicksAvailable READ clicksAvailable NOTIFY probesChanged)
    Q_PROPERTY(bool captureAvailable READ captureAvailable NOTIFY probesChanged)

    Q_PROPERTY(int targetKind MEMBER m_targetKind NOTIFY configChanged)
    /// Id from `targets` of the display or window to record; unused where the OS shows a picker.
    Q_PROPERTY(QString targetId MEMBER m_targetId NOTIFY configChanged)
    /// [{id, label, kind}] the backend can capture directly; empty where the OS shows a picker.
    Q_PROPERTY(QVariantList targets READ targets NOTIFY targetsChanged)
    Q_PROPERTY(bool hasTargetList READ hasTargetList NOTIFY targetsChanged)
    Q_PROPERTY(bool minimizeWhileRecording MEMBER m_minimizeWhileRecording NOTIFY configChanged)
    /// True when the OS can keep Prism's own windows out of the capture, so minimizing is not needed.
    Q_PROPERTY(bool nativeSelfExclusion READ nativeSelfExclusion CONSTANT)
    Q_PROPERTY(QString takeName MEMBER m_takeName NOTIFY configChanged)
    Q_PROPERTY(bool micEnabled MEMBER m_micEnabled NOTIFY configChanged)
    Q_PROPERTY(QString micDeviceId MEMBER m_micDeviceId NOTIFY configChanged)
    Q_PROPERTY(bool systemAudio MEMBER m_systemAudio NOTIFY configChanged)
    Q_PROPERTY(QString systemDeviceId MEMBER m_systemDeviceId NOTIFY configChanged)
    Q_PROPERTY(bool cursorTelemetry MEMBER m_cursorTelemetry NOTIFY configChanged)
    Q_PROPERTY(bool keystrokes MEMBER m_keystrokes NOTIFY configChanged)
    Q_PROPERTY(int countdownSeconds MEMBER m_countdownSeconds NOTIFY configChanged)
    Q_PROPERTY(int fps MEMBER m_fps NOTIFY configChanged)
    /// [{id, label}] of the extra sources recorded next to the screen.
    Q_PROPERTY(QVariantList sources READ sources NOTIFY sourcesChanged)
    /// [{streamId, x, y, w, h, z, shape}], normalized to the screen. shape: rect, rounded, circle.
    Q_PROPERTY(QVariantList layout READ layout NOTIFY layoutChanged)
    Q_PROPERTY(bool ndiAvailable READ ndiAvailable CONSTANT)

    /// True while a take is arming, recording, paused or finalizing; the tray icon follows it.
    Q_PROPERTY(bool active READ active NOTIFY stateChanged)
    Q_PROPERTY(bool canPause READ canPause NOTIFY stateChanged)
    Q_PROPERTY(QString elapsedText READ elapsedText NOTIFY elapsedChanged)
    /// Minutes of recording the takes folder has room for with the current setup; -1 if unknown.
    Q_PROPERTY(double minutesLeft READ minutesLeft NOTIFY diskChanged)
    Q_PROPERTY(bool lowDiskSpace READ lowDiskSpace NOTIFY diskChanged)
    Q_PROPERTY(QString freeSpaceText READ freeSpaceText NOTIFY diskChanged)
    /// [{label, dropped}] frames each video stream lost because its encoder fell behind.
    Q_PROPERTY(QVariantList dropCounts READ dropCounts NOTIFY dropsChanged)

public:
    enum State { Idle, Arming, Recording, Paused, Finalizing };
    Q_ENUM(State)

    enum Stem { Mic, System };

    /// No default argument: a default-constructible type makes QML build its own instance instead
    /// of calling create().
    explicit TakeRecorder(QObject *parent);
    ~TakeRecorder() override;

    static TakeRecorder *instance();
    static TakeRecorder *create(QQmlEngine *engine, QJSEngine *jsEngine);

    /// Replaces the platform backends (taking ownership). Only while Idle; used by tests.
    void setBackends(ScreenCaptureBackend *backend, InputTelemetry *telemetry);
    /// When set, audio devices are not opened and stems arrive through feedAudio().
    void setExternalAudio(bool external) { m_externalAudio = external; }
    void setTakesDir(const QString &dir) { m_takesDir = dir; }
    using SourceBuilder = std::function<std::unique_ptr<MediaSource>(const SourceDescriptor &)>;
    /// Replaces SourceFactory::create(); used by tests.
    void setSourceBuilder(SourceBuilder builder) { m_sourceBuilder = std::move(builder); }
    /// Frames each video stream may have waiting for its encoder before new ones are dropped.
    void setEncodeQueueCapacity(int frames) { m_queueCapacity = std::max(1, frames); }
    /// Stops every encoder thread from taking frames off its queue; used by tests.
    void holdEncoding(bool hold);
    /// Replaces the free-space query (bytes available at a path); used by tests.
    void setFreeSpaceProvider(std::function<qint64(const QString &)> provider)
    {
        m_freeSpace = std::move(provider);
    }
    /// Checks free space now, as the recording timer does every few seconds.
    void checkDiskSpace();
    /// Reads the `record/` settings, and writes them back whenever they change.
    void loadSettings();

    State state() const { return m_state; }
    int countdownRemaining() const { return m_countdown; }
    qint64 elapsedMs() const;
    QString lastTakePath() const { return m_lastTakePath; }
    QString lastError() const { return m_lastError; }
    QVariantList probes() const { return m_probes; }
    bool clicksAvailable() const { return m_clicksAvailable; }
    bool captureAvailable() const { return m_captureAvailable; }
    QImage latestFrame() const { return m_latestFrame; }
    QString takeDir() const { return m_takeDir; }
    QImage latestFrame(const QString &streamId) const;
    QVariantList sources() const;
    QVariantList layout() const { return m_layout; }
    bool ndiAvailable() const;
    QVariantList targets() const;
    bool hasTargetList() const;
    bool active() const { return isActiveState(m_state); }
    bool canPause() const { return m_state == Recording; }
    QString elapsedText() const { return formatElapsed(elapsedMs()); }
    double minutesLeft() const { return m_minutesLeft; }
    bool lowDiskSpace() const { return m_minutesLeft >= 0 && m_minutesLeft < DiskSpace::kWarnMinutes; }
    QString freeSpaceText() const;
    QVariantList dropCounts() const { return m_dropCounts; }

    static bool isActiveState(State state) { return state != Idle; }
    /// H:MM:SS, or M:SS under an hour.
    static QString formatElapsed(qint64 ms);
    bool nativeSelfExclusion() const { return CaptureExclusion::nativeExclusionAvailable(); }

    /// Asks the backend for its displays and windows; targets() updates when it answers.
    Q_INVOKABLE void refreshTargets();
    /// Shows the OS prompt or settings page for a permission listed in probes().
    Q_INVOKABLE void grantPermission(const QString &id);
    /// Re-runs probe() on the backends. [{id, label, ok, hint}]
    Q_INVOKABLE void refreshProbes();
    /// Re-estimates how long the takes folder can keep recording.
    Q_INVOKABLE void refreshDiskSpace();

    /// Opens the capture (the OS picker may appear), counts down, then records.
    Q_INVOKABLE void start();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    /// Finishes the take; while arming it abandons the attempt instead.
    Q_INVOKABLE void stop();

    /// Returns the new source's id. It is recorded as `src_<id>.mkv`.
    QString addSource(const SourceDescriptor &desc, const QString &label);
    Q_INVOKABLE QVariantList cameraDevices() const;
    Q_INVOKABLE QString addCameraSource(const QString &deviceId, const QString &label);
    Q_INVOKABLE QString addFileSource(const QString &path);
    Q_INVOKABLE QString addNdiSource(const QString &name);
    Q_INVOKABLE QString addSceneSource(const QString &sceneId, const QString &name);
    Q_INVOKABLE void removeSource(const QString &id);
    /// Scans the network on a thread; the result arrives through ndiDiscovered().
    Q_INVOKABLE void discoverNdi();
    /// Merges `fields` into the layout entry of a source. Allowed while recording: the last value
    /// is what the take keeps.
    Q_INVOKABLE void setLayoutEntry(const QString &streamId, const QVariantMap &fields);

    /// Stamps and records one frame of an extra source. The recorder pulls its own sources on a
    /// timer; tests call this directly.
    void feedSourceFrame(const QString &id, const QImage &frame, qint64 ptsNs);

    /// PCM is interleaved float32 stereo at 44.1 kHz; `endNs` is the MonoClock time of its last
    /// sample.
    void feedAudio(Stem stem, const QByteArray &pcm, qint64 endNs);

signals:
    void stateChanged();
    void countdownChanged();
    void elapsedChanged();
    void takeFinished(const QString &path);
    void errorOccurred(const QString &message);
    void probesChanged();
    void targetsChanged();
    void configChanged();
    void previewFrameChanged(const QString &streamId);
    void sourcesChanged();
    void layoutChanged();
    void ndiDiscovered(const QStringList &names);
    void diskChanged();
    void dropsChanged();

private:
    struct Sample {
        qint64 tNs;     // MonoClock
        double x, y;
        int px, py;
    };
    struct PendingClick {
        CursorEvent event;  // tNs is already on the take timeline
        qint64 absNs;
    };
    struct ClockSpan {
        qint64 start;
        qint64 end;
    };
    struct VideoStream {
        TakeStream meta;
        EncodeWorker *worker = nullptr;
        qint64 firstIndex = -1;
        qint64 lastIndex = -1;
        int duplicates = 0;
    };
    struct ExtraSource {
        QString id;
        QString label;
        SourceDescriptor desc;
        std::unique_ptr<MediaSource> media;
        VideoStream stream;
        QImage latest;
        QElapsedTimer clock;
        double anchor = 0.0;
        bool primed = false;
    };

    void ensureBackends();
    void setState(State state);
    void abort(const QString &message);
    void beginRecording();
    void finalize();
    void teardownCapture();
    void startAudio();
    void stopAudio();

    void onBackendState(ScreenCaptureBackend::State state);
    void onFrame(const QImage &frame, qint64 ptsNs);
    void onCursorMeta(const CursorSample &sample);
    void onCursorEvent(const CursorEvent &event);
    void onKeyEvent(const KeyEvent &event);
    void onCountdownTick();

    bool inPause(qint64 absNs) const;
    qint64 timelineOf(qint64 absNs) const;
    bool accepts(qint64 absNs, qint64 *timeline) const;
    void warn(const QString &warning);
    void submit(VideoStream &stream, const QImage &frame, qint64 ptsNs);
    void startStream(VideoStream &stream, const QSize &size, qint64 index);
    void openSources();
    void pullSources();
    void onScreenEncoderFailed();
    std::vector<VideoStream *> streams();
    void checkFinalized();
    void saveSettings();
    ExtraSource *extra(const QString &id) const;
    QVariantList recordedLayout() const;
    void warnDrops(const VideoStream &stream, const QString &label);
    void updateDrops();
    QString takesDir() const;
    qint64 freeBytes() const;
    void flushClicks(bool force, qint64 latestAbsNs);
    void writeCursorEvent(const CursorEvent &event);
    void writeShape(qint64 tNs);
    void writeManifest();
    void sortLog(const QString &path);

    State m_state = Idle;
    QPointer<ScreenCaptureBackend> m_backend;
    QPointer<InputTelemetry> m_telemetry;
    bool m_externalAudio = false;
    QString m_takesDir;

    int m_targetKind = CaptureTarget::Monitor;
    QString m_targetId;
    bool m_minimizeWhileRecording = true;
    CaptureExclusion m_exclusion;
    QString m_takeName = QStringLiteral("Take");
    bool m_micEnabled = false;
    QString m_micDeviceId;
    bool m_systemAudio = false;
    QString m_systemDeviceId;
    bool m_cursorTelemetry = true;
    bool m_keystrokes = false;
    int m_countdownSeconds = 3;
    int m_fps = 60;

    QVariantList m_probes;
    bool m_clicksAvailable = false;
    bool m_captureAvailable = false;
    bool m_cursorMetadata = false;
    bool m_telemetryRunning = false;
    QString m_lastTakePath;
    QString m_lastError;
    QImage m_latestFrame;
    SourceBuilder m_sourceBuilder;
    int m_queueCapacity = 6;
    bool m_hold = false;
    bool m_discovering = false;
    bool m_persist = false;

    int m_countdown = 0;
    QTimer m_countdownTimer;
    QTimer m_elapsedTimer;
    QTimer m_clickTimer;
    QTimer m_sourceTimer;
    QTimer m_diskTimer;
    std::function<qint64(const QString &)> m_freeSpace;
    double m_minutesLeft = -1;
    qint64 m_freeBytes = -1;
    QVariantList m_dropCounts;

    QString m_takeDir;
    TakeManifest m_manifest;
    qint64 m_originNs = 0;
    QVector<ClockSpan> m_pauses;
    qint64 m_pauseStartNs = -1;
    qint64 m_endTimeline = 0;

    VideoStream m_screen;
    std::vector<std::unique_ptr<ExtraSource>> m_extras;
    QVariantList m_layout;
    QSet<QString> m_recordedIds;

    JsonlWriter m_cursorLog;
    JsonlWriter m_keysLog;
    QVector<Sample> m_samples;
    QVector<PendingClick> m_pendingClicks;
    bool m_hasLastMove = false;
    int m_lastMovePx = 0;
    int m_lastMovePy = 0;
    QString m_shapeHash;
    QImage m_shapeImage;
    int m_shapeHotX = 0;
    int m_shapeHotY = 0;
    bool m_shapePending = false;
    QSet<QString> m_savedShapes;
    bool m_warnedUnjoined = false;

    std::unique_ptr<AudioStemWriter> m_stems[2];
    std::unique_ptr<AudioInputCapture> m_micCapture;
    std::unique_ptr<AudioLoopbackCapture> m_systemCapture;
};
