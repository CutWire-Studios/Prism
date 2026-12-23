#include "app/common/DiagnosticsInfo.h"

#include "core/platform/Diagnostics.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QFileInfo>
#include <QGuiApplication>
#include <QUrl>

DiagnosticsInfo::DiagnosticsInfo(QObject *parent) : QObject(parent) {}

QString DiagnosticsInfo::logFilePath() const
{
    return prism::diagnostics::logFilePath();
}

bool DiagnosticsInfo::copyReport()
{
    QClipboard *clipboard = QGuiApplication::clipboard();
    if (!clipboard)
        return false;
    clipboard->setText(prism::diagnostics::report());
    return true;
}

void DiagnosticsInfo::revealLogFile()
{
    const QString path = logFilePath();
    if (path.isEmpty())
        return;
    // No portable "reveal in file manager", so open the folder: on every platform Prism ships on
    // that is what a user needs to attach the file to a bug report.
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
}
