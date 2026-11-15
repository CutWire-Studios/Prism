#include "core/platform/MacPermissions.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QUrl>

#import <AVFoundation/AVFoundation.h>
#import <ApplicationServices/ApplicationServices.h>
#import <CoreGraphics/CoreGraphics.h>

namespace MacPermissions {

namespace {

bool mediaAuthorized(AVMediaType type)
{
    return [AVCaptureDevice authorizationStatusForMediaType:type] == AVAuthorizationStatusAuthorized;
}

void openPane(const char *pane)
{
    QDesktopServices::openUrl(QUrl(QStringLiteral("x-apple.systempreferences:com.apple.preference.security?%1")
                                       .arg(QLatin1String(pane))));
}

void requestMedia(AVMediaType type, const char *pane)
{
    if ([AVCaptureDevice authorizationStatusForMediaType:type] == AVAuthorizationStatusNotDetermined) {
        [AVCaptureDevice requestAccessForMediaType:type completionHandler:^(BOOL) {}];
        return;
    }
    openPane(pane);
}

bool accessibilityTrusted()
{
    return AXIsProcessTrusted();
}

}

QVector<Permission> recordingPermissions()
{
    QVector<Permission> list;
    const QString settingsHint = QCoreApplication::translate(
        "MacPermissions", "Allow Prism in System Settings > Privacy & Security > %1.");

    Permission screen;
    screen.id = QStringLiteral("screenRecording");
    screen.label = QCoreApplication::translate("MacPermissions", "Screen recording permission");
    screen.granted = CGPreflightScreenCaptureAccess();
    screen.hint = QCoreApplication::translate(
        "MacPermissions", "Allow Prism in System Settings > Privacy & Security > Screen & System "
                          "Audio Recording, then quit and reopen Prism. macOS applies this only after a restart.");
    screen.grantLabel = QCoreApplication::translate("MacPermissions", "Grant");
    list.append(screen);

    Permission mic;
    mic.id = QStringLiteral("microphone");
    mic.label = QCoreApplication::translate("MacPermissions", "Microphone permission");
    mic.granted = mediaAuthorized(AVMediaTypeAudio);
    mic.hint = settingsHint.arg(QCoreApplication::translate("MacPermissions", "Microphone"));
    mic.grantLabel = QCoreApplication::translate("MacPermissions", "Grant");
    list.append(mic);

    Permission camera;
    camera.id = QStringLiteral("camera");
    camera.label = QCoreApplication::translate("MacPermissions", "Camera permission");
    camera.granted = mediaAuthorized(AVMediaTypeVideo);
    camera.hint = settingsHint.arg(QCoreApplication::translate("MacPermissions", "Camera"));
    camera.grantLabel = QCoreApplication::translate("MacPermissions", "Grant");
    list.append(camera);

    Permission input;
    input.id = QStringLiteral("inputMonitoring");
    input.label = QCoreApplication::translate("MacPermissions", "Input monitoring permission");
    input.granted = CGPreflightListenEventAccess();
    input.hint = QCoreApplication::translate(
                     "MacPermissions", "Clicks and keystrokes need Prism in System Settings > Privacy & "
                                       "Security > Input Monitoring. Restart Prism after allowing it.");
    input.grantLabel = QCoreApplication::translate("MacPermissions", "Grant");
    list.append(input);

    Permission ax;
    ax.id = QStringLiteral("accessibility");
    ax.label = QCoreApplication::translate("MacPermissions", "Accessibility permission");
    ax.granted = accessibilityTrusted();
    ax.hint = QCoreApplication::translate(
        "MacPermissions", "Some macOS versions also need Prism in System Settings > Privacy & Security > "
                          "Accessibility before keystrokes can be recorded.");
    ax.grantLabel = QCoreApplication::translate("MacPermissions", "Grant");
    list.append(ax);

    return list;
}

void requestPermission(const QString &id)
{
    if (id == QLatin1String("screenRecording")) {
        if (!CGPreflightScreenCaptureAccess()) {
            CGRequestScreenCaptureAccess();
            openPane("Privacy_ScreenCapture");
        }
    } else if (id == QLatin1String("microphone")) {
        requestMedia(AVMediaTypeAudio, "Privacy_Microphone");
    } else if (id == QLatin1String("camera")) {
        requestMedia(AVMediaTypeVideo, "Privacy_Camera");
    } else if (id == QLatin1String("inputMonitoring")) {
        if (!CGPreflightListenEventAccess()) {
            CGRequestListenEventAccess();
            openPane("Privacy_ListenEvent");
        }
    } else if (id == QLatin1String("accessibility")) {
        if (!AXIsProcessTrusted()) {
            NSDictionary *options = @{(__bridge NSString *)kAXTrustedCheckOptionPrompt: @YES};
            AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)options);
            openPane("Privacy_Accessibility");
        }
    }
}

}
