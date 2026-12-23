#pragma once

#include <QString>

/// A log file and a one-paste diagnostics report, so a user can tell us what happened after a
/// crash or a fault without starting Prism from a terminal.
namespace prism::diagnostics {

/// Installs the Qt message handler. Messages still reach stderr; they are also appended to a
/// size-capped log file and kept in a small in-memory ring that report() reads. Call once from
/// main() after the organisation and application names are set — the path depends on them.
void installMessageHandler();

/// Where the log is written, or empty when the handler is not installed or the file would not
/// open (a read-only or full home directory is not worth failing a launch over).
QString logFilePath();

/// The most recent log lines, oldest first, with secrets scrubbed. At most @p maxLines.
QString recentLog(int maxLines = 200);

/// Prism's version and package, the OS, Qt, the GPU and the recent log, ready to paste into a
/// bug report. Secrets are scrubbed. Safe to call from the GUI thread.
QString report();

/// Replaces the value of anything that looks like a credential with "…". Exposed for the tests.
QString scrubSecrets(const QString &text);

/// Cap for one log file. Reaching it moves the file aside once, so at most two are kept.
inline constexpr qint64 kMaxLogBytes = 2 * 1024 * 1024;

} // namespace prism::diagnostics
