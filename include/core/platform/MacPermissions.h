#pragma once

#include <QString>
#include <QVector>

/// macOS runtime-permission helpers. On macOS 10.14+ the OS only shows the
/// camera/microphone prompt when the app explicitly asks via Qt's permission
/// API (the Info.plist usage strings alone are not enough), and screen capture
/// needs the separate Screen Recording grant. These are no-ops on other
/// platforms so callers need no #ifdefs.
namespace MacPermissions {

/// Request camera and microphone access if not yet determined. Fire-and-forget:
/// the OS prompt appears on first launch; the result is applied to later
/// QCamera / QAudioSource use. Safe to call once at startup.
void requestCameraAndMicrophone();

/// Ensure Screen Recording access before capturing a display. Returns true if
/// already granted. If not, triggers the system prompt (which opens System
/// Settings) and returns false — the grant only takes effect after the app is
/// relaunched, so callers should tell the user to restart.
bool ensureScreenCaptureAccess();

/// One permission the Record workspace depends on.
struct Permission {
    QString id;         // screenRecording, microphone, camera, accessibility, inputMonitoring
    QString label;
    bool    granted = false;
    QString hint;       // what to do when not granted; already translated
    QString grantLabel; // the button text
};

/// The state of every permission screen and input recording needs. Empty off macOS.
QVector<Permission> recordingPermissions();

/// Shows the system prompt when the permission has not been asked for yet, and otherwise opens the
/// matching System Settings pane. No-op off macOS and for unknown ids.
void requestPermission(const QString &id);

} // namespace MacPermissions
