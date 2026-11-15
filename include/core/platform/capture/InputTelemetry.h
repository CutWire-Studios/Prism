#pragma once

#include "app/take/TakeEvents.h"

#include "core/platform/capture/CaptureCoords.h"

#include <QObject>
#include <QString>

#include <functional>

/// Mouse buttons, wheel and keys at the rate the OS delivers them. Event times are absolute
/// MonoClock nanoseconds (not relative to a take). Every signal is emitted on the thread that owns
/// the object.
class InputTelemetry : public QObject {
    Q_OBJECT

public:
    struct Probe {
        bool    ok = false;
        QString hint;   // what to do when not ok; already translated
    };

    using QObject::QObject;

    virtual Probe probe() = 0;
    virtual bool start() = 0;
    virtual void stop() = 0;
    virtual bool isRunning() const = 0;
    /// True when button and scroll events carry a position in captured-frame pixels and normalized
    /// units. Otherwise the consumer joins them with the capture backend's cursor positions.
    virtual bool reportsPosition() const { return false; }
    /// Where the captured frame sits on the desktop. Telemetry that reports positions asks for it
    /// on the owner's thread each time it delivers an event.
    virtual void setGeometrySource(std::function<CaptureGeometry()>) {}

signals:
    /// Down, Up and Scroll.
    void cursorEvent(const CursorEvent &event);
    void keyEvent(const KeyEvent &event);
};

/// The native telemetry for this platform, owned by `parent`; reports probe().ok == false where there is none.
InputTelemetry *createInputTelemetry(QObject *parent = nullptr);
