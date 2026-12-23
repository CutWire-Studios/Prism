#pragma once

#include <QString>
#include <functional>

/// Lets core code surface a user-visible error without knowing about any UI. The app installs
/// the handler (AppController turns it into errorOccurred); without one the message is only logged.
namespace ErrorReporter {

void setHandler(std::function<void(const QString &)> handler);
/// Callable from any thread; the handler runs on the application's main thread.
void report(const QString &message);

/// The same for something the operator should see but must not be stopped by: a device that
/// dropped out, or came back. The app shows these as a toast, so they are safe mid-show, where
/// report()'s dialog would sit over the mixer until someone dismissed it.
void setNoticeHandler(std::function<void(const QString &)> handler);
/// Callable from any thread; the handler runs on the application's main thread.
void notice(const QString &message);

} // namespace ErrorReporter
