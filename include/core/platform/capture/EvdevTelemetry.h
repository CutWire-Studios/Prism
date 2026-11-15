#pragma once

#include "core/platform/capture/InputTelemetry.h"

#include <QHash>
#include <memory>

class QSocketNotifier;

/// Linux mouse buttons, wheel and keys read straight from /dev/input/event* so they work under
/// Wayland and X11 alike. That needs read access to the devices (the `input` group). Key text
/// assumes a US layout.
class EvdevTelemetry : public InputTelemetry {
    Q_OBJECT

public:
    explicit EvdevTelemetry(QObject *parent = nullptr);
    ~EvdevTelemetry() override;

    Probe probe() override;
    bool start() override;
    void stop() override;
    bool isRunning() const override { return m_running; }

private:
    struct Device;

    void scan();
    void openDevice(const QString &path);
    void closeDevice(const QString &path);
    void drain(Device &device);
    void onInotify();
    void handleEvent(Device &device, int type, int code, int value, qint64 tNs);

    bool m_running = false;
    int  m_inotifyFd = -1;
    std::unique_ptr<QSocketNotifier> m_inotifyNotifier;
    QHash<QString, std::shared_ptr<Device>> m_devices;
    int m_modifiers = 0;
};
