#include "app/compose/ExportQueue.h"

#include "app/compose/ComposeGraphController.h"
#include "app/take/DiskSpace.h"
#include "app/recording/ProgramRecorder.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QQmlEngine>
#include <QUrl>

namespace {

QString extensionFor(const ComposePlan &plan)
{
    return plan.exportSettings.format == QLatin1String("gif") ? QStringLiteral("gif") : QStringLiteral("mp4");
}

}

ExportQueue::ExportQueue(QObject *parent)
    : QAbstractListModel(parent)
{
    connect(&m_exporter, &Exporter::progress, this, &ExportQueue::onProgress);
    connect(&m_exporter, &Exporter::finished, this, &ExportQueue::onFinished);
}

ExportQueue::~ExportQueue() = default;

ExportQueue *ExportQueue::instance()
{
    static ExportQueue *queue = new ExportQueue(QCoreApplication::instance());
    return queue;
}

ExportQueue *ExportQueue::create(QQmlEngine *, QJSEngine *)
{
    ExportQueue *q = instance();
    QJSEngine::setObjectOwnership(q, QJSEngine::CppOwnership);
    return q;
}

int ExportQueue::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_entries.size());
}

QVariant ExportQueue::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_entries.size())
        return {};
    const Entry &e = m_entries.at(index.row());
    switch (role) {
    case IdRole: return e.id;
    case NameRole: return e.name;
    case PathRole: return e.job.outputPath;
    case StateRole: return e.state;
    case ProgressRole: return e.progress;
    case EtaMsRole: return e.etaMs;
    case ErrorRole: return e.error;
    }
    return {};
}

QHash<int, QByteArray> ExportQueue::roleNames() const
{
    return {{IdRole, "jobId"}, {NameRole, "name"}, {PathRole, "path"}, {StateRole, "state"},
            {ProgressRole, "progress"}, {EtaMsRole, "etaMs"}, {ErrorRole, "error"}};
}

QString ExportQueue::defaultPath(const QString &name) const
{
    ComposeGraphController *c = ComposeGraphController::instance();
    if (!c->isOpen())
        return {};
    const QString base = name.isEmpty() ? QFileInfo(c->takePath()).completeBaseName() : name;
    return QDir(c->takePath()).filePath(QStringLiteral("exports/%1.%2").arg(base, extensionFor(c->plan())));
}

QUrl ExportQueue::defaultUrl(const QString &name) const
{
    return QUrl::fromLocalFile(defaultPath(name));
}

bool ExportQueue::enqueue(const QString &outputPath)
{
    return enqueueFrom(ComposeGraphController::instance(), outputPath);
}

bool ExportQueue::enqueueFrom(ComposeGraphController *controller, const QString &outputPath)
{
    if (!controller || !controller->isOpen() || outputPath.isEmpty()) {
        setError(tr("Open a take first"));
        return false;
    }
    const ComposePlan plan = controller->plan();
    if (plan.layers.isEmpty()) {
        setError(tr("Connect the graph to the Export node first"));
        return false;
    }
    QString path = outputPath;
    const QString ext = extensionFor(plan);
    if (!path.endsWith(QLatin1Char('.') + ext, Qt::CaseInsensitive))
        path += QLatin1Char('.') + ext;
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        setError(tr("Could not create the folder for %1").arg(path));
        return false;
    }

    const ExportSettings &settings = plan.exportSettings;
    const qint64 needed = DiskSpace::exportBytes(QSize(settings.width, settings.height), settings.fps,
                                                 double(controller->durationNs()) / 1e9, settings.format, true);
    const qint64 free = DiskSpace::freeBytes(QFileInfo(path).absolutePath());
    if (free >= 0 && free < needed) {
        setError(tr("Not enough free disk space: the export needs about %1 and %2 is available")
                     .arg(DiskSpace::formatBytes(needed), DiskSpace::formatBytes(free)));
        return false;
    }

    Entry e;
    e.id = m_nextId++;
    e.name = QFileInfo(path).fileName();
    e.job.take = controller->take();
    e.job.plan = plan;
    e.job.outputPath = path;
    e.job.encoder = ProgramRecorder::encoderSetting();
    beginInsertRows({}, int(m_entries.size()), int(m_entries.size()));
    m_entries << e;
    endInsertRows();
    if (!m_lastError.isEmpty())
        setError({});
    startNext();
    return true;
}

int ExportQueue::rowOfId(int id) const
{
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries.at(i).id == id)
            return i;
    }
    return -1;
}

void ExportQueue::startNext()
{
    if (m_running >= 0)
        return;
    for (int i = 0; i < m_entries.size(); ++i) {
        Entry &e = m_entries[i];
        if (e.state != QLatin1String("queued"))
            continue;
        if (!m_exporter.start(e.job)) {
            e.state = QStringLiteral("failed");
            e.error = tr("Could not start the export");
            emit dataChanged(index(i), index(i));
            continue;
        }
        e.state = QStringLiteral("running");
        m_running = e.id;
        m_clock.start();
        emit dataChanged(index(i), index(i));
        emit busyChanged();
        return;
    }
}

void ExportQueue::onProgress(double fraction)
{
    const int row = rowOfId(m_running);
    if (row < 0)
        return;
    Entry &e = m_entries[row];
    e.progress = fraction;
    e.etaMs = fraction > 0.02 ? qint64(double(m_clock.elapsed()) * (1.0 - fraction) / fraction) : -1;
    emit dataChanged(index(row), index(row), {ProgressRole, EtaMsRole});
}

void ExportQueue::onFinished(const OfflineResult &result)
{
    const int row = rowOfId(m_running);
    m_running = -1;
    if (row >= 0) {
        Entry &e = m_entries[row];
        e.state = result.ok ? QStringLiteral("done")
                  : result.cancelled ? QStringLiteral("cancelled") : QStringLiteral("failed");
        e.error = result.error;
        e.etaMs = -1;
        if (result.ok)
            e.progress = 1.0;
        if (!result.ok && !result.cancelled)
            setError(tr("Export failed: %1").arg(result.error));
        emit dataChanged(index(row), index(row));
    }
    emit busyChanged();
    startNext();
}

void ExportQueue::cancel(int id)
{
    const int row = rowOfId(id);
    if (row < 0)
        return;
    Entry &e = m_entries[row];
    if (e.state == QLatin1String("running")) {
        m_exporter.cancel();
    } else if (e.state == QLatin1String("queued")) {
        e.state = QStringLiteral("cancelled");
        emit dataChanged(index(row), index(row));
    }
}

void ExportQueue::remove(int id)
{
    const int row = rowOfId(id);
    if (row < 0 || m_entries.at(row).state == QLatin1String("running"))
        return;
    beginRemoveRows({}, row, row);
    m_entries.removeAt(row);
    endRemoveRows();
}

void ExportQueue::clearFinished()
{
    for (int i = int(m_entries.size()) - 1; i >= 0; --i) {
        const QString &state = m_entries.at(i).state;
        if (state != QLatin1String("queued") && state != QLatin1String("running")) {
            beginRemoveRows({}, i, i);
            m_entries.removeAt(i);
            endRemoveRows();
        }
    }
}

void ExportQueue::reveal(int id)
{
    const int row = rowOfId(id);
    if (row >= 0)
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_entries.at(row).job.outputPath).absolutePath()));
}

void ExportQueue::setError(const QString &message)
{
    m_lastError = message;
    emit errorChanged();
}
