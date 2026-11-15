#pragma once

#include <QImage>
#include <QObject>
#include <QString>

/// What to capture. `restoreKey` names the remembered OS selection so a repeat capture can skip the
/// picker where the platform supports that.
struct CaptureTarget {
    enum Kind { Monitor = 1, Window = 2, Any = 3 };

    Kind    kind = Monitor;
    QString restoreKey = QStringLiteral("record");
    /// Show the OS picker even when a remembered selection exists.
    bool    forcePick = false;
};

/// One cursor observation from the capture API. Position is in pixels of the captured frame with
/// the top left at 0,0; `shape` is set only when the cursor image changed.
struct CursorSample {
    qint64 ptsNs = 0;       // MonoClock
    bool   visible = true;
    int    px = 0;
    int    py = 0;
    double x = 0;           // normalized over the frame
    double y = 0;
    QImage shape;           // ARGB32; null when unchanged
    int    hotX = 0;
    int    hotY = 0;
};

/// Captures one display or window as raw frames with the system cursor left out, stamped with
/// MonoClock. Every signal is emitted on the thread that owns the backend.
class ScreenCaptureBackend : public QObject {
    Q_OBJECT

public:
    enum class State { Idle, Starting, Running };
    Q_ENUM(State)

    struct Probe {
        bool    ok = false;
        QString hint;                           // why not ok, or what is limited; already translated
        bool    supportsCursorMetadata = false; // cursorMeta() carries positions and shapes
    };

    using QObject::QObject;

    virtual Probe probe() = 0;
    /// Asynchronous: the state moves to Running once frames can flow, or error() is emitted and the
    /// state returns to Idle.
    virtual void start(const CaptureTarget &target) = 0;
    virtual void stop() = 0;

    State state() const { return m_state; }

signals:
    void frameReady(const QImage &frame, qint64 ptsNs);
    void cursorMeta(const CursorSample &sample);
    void error(const QString &message);
    void stateChanged(ScreenCaptureBackend::State state);

protected:
    void setState(State state);

private:
    State m_state = State::Idle;
};

/// The native backend for this platform, owned by `parent`; reports probe().ok == false where there is none.
ScreenCaptureBackend *createScreenCaptureBackend(QObject *parent = nullptr);
