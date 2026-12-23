#include "core/platform/Diagnostics.h"

#include "core/media/HwAccel.h"
#include "release.h"

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QMutex>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringList>
#include <QSysInfo>
#include <QTextStream>

#include <atomic>

namespace prism::diagnostics {
namespace {

// Lines kept for report(). Enough to cover a launch and the failure after it without holding on
// to a session's worth of per-frame chatter.
constexpr int kRingLines = 400;

QMutex g_mutex;
QFile g_file;
QTextStream g_stream;
QStringList g_ring;
// Written once, immediately after qInstallMessageHandler hands it back; read from every thread.
std::atomic<QtMessageHandler> g_previous = nullptr;
bool g_installed = false;

QString logDirectory()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return base.isEmpty() ? QString() : base + QStringLiteral("/logs");
}

const char *levelName(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg:    return "debug";
    case QtInfoMsg:     return "info";
    case QtWarningMsg:  return "warning";
    case QtCriticalMsg: return "critical";
    case QtFatalMsg:    return "fatal";
    }
    return "debug";
}

// Caller holds g_mutex.
void rotateIfFull()
{
    if (!g_file.isOpen() || g_file.size() < kMaxLogBytes)
        return;
    const QString path = g_file.fileName();
    g_stream.flush();
    g_stream.setDevice(nullptr);
    g_file.close();
    const QString previous = path + QStringLiteral(".1");
    QFile::remove(previous);
    QFile::rename(path, previous);
    if (g_file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        g_stream.setDevice(&g_file);
}

void handler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    // Chain outside the lock: the default handler does its own I/O and must not block another
    // thread's logging. qInstallMessageHandler never hands back nullptr — with nothing installed
    // before us it returns Qt's own default handler — so the only moment this is unset is the
    // instant between installing and storing it. Where it goes is the distribution's choice: a Qt
    // built with journald support logs there and not to the terminal, which is why the log file
    // below exists.
    if (const QtMessageHandler previous = g_previous.load(std::memory_order_acquire))
        previous(type, context, message);

    const QString line = QStringLiteral("%1 %2: %3")
                             .arg(QDateTime::currentDateTime().toString(Qt::ISODate),
                                  QLatin1String(levelName(type)), message);

    QMutexLocker lock(&g_mutex);
    g_ring.append(line);
    if (g_ring.size() > kRingLines)
        g_ring.erase(g_ring.begin(), g_ring.begin() + (g_ring.size() - kRingLines));

    if (!g_file.isOpen())
        return;
    rotateIfFull();
    g_stream << line << '\n';
    // Flushing only from warning up keeps a chatty debug build off the disk on every message,
    // while the lines that matter after a crash are already on it.
    if (type != QtDebugMsg && type != QtInfoMsg)
        g_stream.flush();
}

} // namespace

void installMessageHandler()
{
    {
        QMutexLocker lock(&g_mutex);
        if (g_installed)
            return;
        g_installed = true;

        const QString dir = logDirectory();
        if (!dir.isEmpty() && QDir().mkpath(dir)) {
            g_file.setFileName(QDir(dir).filePath(QStringLiteral("prism.log")));
            if (g_file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
                g_stream.setDevice(&g_file);
                g_stream << QStringLiteral("--- %1 %2 (%3) started %4 ---\n")
                                .arg(QLatin1String(PRISM_APP_NAME),
                                     QLatin1String(PRISM_VERSION_STRING),
                                     QLatin1String(PRISM_DISTRIBUTION),
                                     QDateTime::currentDateTime().toString(Qt::ISODate));
                g_stream.flush();
            }
        }
    }
    // Installed outside the lock: qInstallMessageHandler may log, and g_mutex is not recursive.
    g_previous.store(qInstallMessageHandler(handler), std::memory_order_release);
}

QString logFilePath()
{
    QMutexLocker lock(&g_mutex);
    return g_file.isOpen() ? g_file.fileName() : QString();
}

QString scrubSecrets(const QString &text)
{
    // A credential reaches a log line as a query parameter, a JSON field or a key=value pair. The
    // name is what identifies it; the value is replaced whole rather than truncated, because a
    // prefix of a pairing code is still most of it.
    static const QRegularExpression keyValue(
        QStringLiteral("((?:token|code|password|passwd|secret|api[_-]?key|authorization)"
                       "\"?\\s*[=:]\\s*\"?)[^\\s\"'&,;}]+"),
        QRegularExpression::CaseInsensitiveOption);
    QString out = text;
    out.replace(keyValue, QStringLiteral("\\1[removed]"));
    return out;
}

QString recentLog(int maxLines)
{
    QStringList lines;
    {
        QMutexLocker lock(&g_mutex);
        lines = g_ring;
    }
    if (maxLines > 0 && lines.size() > maxLines)
        lines = lines.mid(lines.size() - maxLines);
    return scrubSecrets(lines.join(QLatin1Char('\n')));
}

QString report()
{
    QStringList out;
    out << QStringLiteral("Prism %1 (%2 channel, %3 package)")
               .arg(QLatin1String(PRISM_VERSION_STRING), QLatin1String(PRISM_CHANNEL),
                    QLatin1String(PRISM_DISTRIBUTION));
    if (QByteArrayView(PRISM_BUILD_ID).size() > 0)
        out << QStringLiteral("Build: %1").arg(QLatin1String(PRISM_BUILD_ID));
    out << QStringLiteral("OS: %1 (kernel %2, %3)")
               .arg(QSysInfo::prettyProductName(), QSysInfo::kernelVersion(),
                    QSysInfo::currentCpuArchitecture());
    out << QStringLiteral("Qt: %1 (built against %2)")
               .arg(QLatin1String(qVersion()), QLatin1String(QT_VERSION_STR));
    if (QGuiApplication::instance())
        out << QStringLiteral("Platform plugin: %1").arg(QGuiApplication::platformName());
    const QString device = prism::hwaccel::renderDevice();
    const QString vendor = prism::hwaccel::renderVendor();
    out << QStringLiteral("GPU: %1").arg(
        !device.isEmpty() ? device
                          : (vendor.isEmpty() ? QStringLiteral("not probed yet") : vendor));
    const QString path = logFilePath();
    if (!path.isEmpty())
        out << QStringLiteral("Log file: %1").arg(path);

    out << QString() << QStringLiteral("Recent log:");
    const QString log = recentLog();
    out << (log.isEmpty() ? QStringLiteral("(nothing logged yet)") : log);
    return out.join(QLatin1Char('\n'));
}

} // namespace prism::diagnostics
