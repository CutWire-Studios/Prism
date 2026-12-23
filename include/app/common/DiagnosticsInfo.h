#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

/// Settings → About's view of the log file and the diagnostics report. The report itself is built
/// in core (core/platform/Diagnostics.h); this only puts it on the clipboard and points the file
/// manager at the log, which needs QtGui.
///
/// Exposed to QML as the Diagnostics singleton.
class DiagnosticsInfo : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Diagnostics)
    QML_SINGLETON

    /// Where the log is written; empty when no log file could be opened.
    Q_PROPERTY(QString logFilePath READ logFilePath CONSTANT)
    Q_PROPERTY(bool hasLogFile READ hasLogFile CONSTANT)

public:
    explicit DiagnosticsInfo(QObject *parent = nullptr);

    QString logFilePath() const;
    bool hasLogFile() const { return !logFilePath().isEmpty(); }

    /// Copies the report to the clipboard. Returns false when there is no clipboard (offscreen).
    Q_INVOKABLE bool copyReport();
    /// Shows the log file in the user's file manager.
    Q_INVOKABLE void revealLogFile();
};
