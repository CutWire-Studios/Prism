#pragma once

#include "app/take/JsonlLog.h"
#include "app/take/TakeEvents.h"
#include "app/take/TakeManifest.h"
#include "core/platform/capture/InputTelemetry.h"
#include "core/platform/capture/ScreenCaptureBackend.h"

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

#include <memory>

class AudioInputCapture;
class AudioLoopbackCapture;
class AudioStemWriter;
class QJSEngine;
class QQmlEngine;
class VideoEncoder;

/// Records a take: the raw screen, cursor and key logs and audio stems, each stamped with
/// MonoClock and written to its own file. Nothing is composited. Pausing removes the paused span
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
    Q_PROPERTY(QString takeName MEMBER m_takeName NOTIFY configChanged)
    Q_PROPERTY(bool micEnabled MEMBER m_micEnabled NOTIFY configChanged)
    Q_PROPERTY(QString micDeviceId MEMBER m_micDeviceId NOTIFY configChanged)
    Q_PROPERTY(bool systemAudio MEMBER m_systemAudio NOTIFY configChanged)
    Q_PROPERTY(QString systemDeviceId MEMBER m_systemDeviceId NOTIFY configChanged)
    Q_PROPERTY(bool cursorTelemetry MEMBER m_cursorTelemetry NOTIFY configChanged)
    Q_PROPERTY(bool keystrokes MEMBER m_keystrokes NOTIFY configChanged)
    Q_PROPERTY(int countdownSeconds MEMBER m_countdownSeconds NOTIFY configChanged)
    Q_PROPERTY(int fps MEMBER m_fps NOTIFY configChanged)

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

    /// Re-runs probe() on the backends. [{id, label, ok, hint}]
    Q_INVOKABLE void refreshProbes();

    /// Opens the capture (the OS picker may appear), counts down, then records.
    Q_INVOKABLE void start();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    /// Finishes the take; while arming it abandons the attempt instead.
    Q_INVOKABLE void stop();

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
    void configChanged();
    void previewFrameChanged();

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
    bool openEncoder(const QSize &size);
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

    int m_countdown = 0;
    QTimer m_countdownTimer;
    QTimer m_elapsedTimer;
    QTimer m_clickTimer;

    QString m_takeDir;
    TakeManifest m_manifest;
    qint64 m_originNs = 0;
    QVector<ClockSpan> m_pauses;
    qint64 m_pauseStartNs = -1;
    qint64 m_endTimeline = 0;

    std::unique_ptr<VideoEncoder> m_encoder;
    qint64 m_firstIndex = -1;
    qint64 m_lastIndex = -1;
    int m_droppedFrames = 0;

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
