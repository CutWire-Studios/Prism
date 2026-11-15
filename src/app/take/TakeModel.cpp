#include "app/take/TakeModel.h"

#include "app/take/TakeManifest.h"
#include "app/take/TakeRecorder.h"
#include "app/take/TakeRecovery.h"
#include "app/take/TakeStore.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>

#include <algorithm>

TakeModel::TakeModel(QObject *parent)
    : QAbstractListModel(parent)
    , m_directory(TakeStore::defaultTakesDir())
{
    refresh();
    connect(TakeRecorder::instance(), &TakeRecorder::takeFinished, this, &TakeModel::refresh);
}

TakeModel::~TakeModel()
{
    if (m_recovery)
        m_recovery->wait();
}

void TakeModel::setDirectory(const QString &dir)
{
    if (dir == m_directory)
        return;
    m_directory = dir;
    emit directoryChanged();
    refresh();
}

int TakeModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant TakeModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const Row &row = m_rows.at(index.row());
    switch (role) {
    case NameRole: return row.name;
    case PathRole: return row.path;
    case CreatedRole: return row.created;
    case DurationMsRole: return row.durationMs;
    case WarningsRole: return row.warnings;
    case RecoveredRole: return row.recovered;
    case RecoveringRole: return row.recovering;
    default: return {};
    }
}

QHash<int, QByteArray> TakeModel::roleNames() const
{
    return {{NameRole, "name"}, {PathRole, "path"}, {CreatedRole, "created"},
            {DurationMsRole, "durationMs"}, {WarningsRole, "warnings"},
            {RecoveredRole, "recovered"}, {RecoveringRole, "recovering"}};
}

void TakeModel::refresh()
{
    const TakeRecorder *recorder = TakeRecorder::instance();
    const QString active = recorder->active() ? recorder->takeDir() : QString();
    beginResetModel();
    m_rows.clear();
    for (const TakeStore::Entry &entry : TakeStore::list(m_directory)) {
        Row row;
        row.name = entry.name;
        row.path = entry.path;
        row.created = entry.createdUtc;
        if (const auto manifest = TakeStore::load(entry.path)) {
            qint64 longest = 0;
            for (const TakeStream &s : manifest->streams)
                longest = std::max(longest, s.t0Ns + s.durationNs);
            row.durationMs = longest / 1'000'000;
            row.warnings = int(manifest->warnings.size());
            row.recovered = manifest->recovered;
            row.recovering = !manifest->finalized && entry.path != active;
        }
        m_rows.append(row);
    }
    endResetModel();
    recoverUnfinished();
}

void TakeModel::recoverUnfinished()
{
    if (m_recovery)
        return;
    QStringList pending;
    for (const Row &row : std::as_const(m_rows)) {
        if (row.recovering && !m_recoveryTried.contains(row.path))
            pending.append(row.path);
    }
    if (pending.isEmpty())
        return;
    m_recoveryTried.unite(QSet<QString>(pending.begin(), pending.end()));
    m_recovery = QThread::create([pending] {
        for (const QString &path : pending)
            TakeRecovery::recover(path);
    });
    connect(m_recovery, &QThread::finished, this, [this] {
        m_recovery->deleteLater();
        m_recovery = nullptr;
        refresh();
    });
    m_recovery->start();
}

bool TakeModel::rename(int row, const QString &name)
{
    if (row < 0 || row >= m_rows.size() || name.trimmed().isEmpty())
        return false;
    const QFileInfo info(m_rows.at(row).path);
    const QString folder = info.fileName();
    const qsizetype sep = folder.indexOf(QLatin1Char('_'), folder.indexOf(QLatin1Char('_')) + 1);
    if (sep < 0)
        return false;

    QString clean;
    for (const QChar c : name.trimmed())
        clean.append(c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_') ? c : QLatin1Char('_'));
    const QString target = folder.left(sep + 1) + clean + QLatin1String(TakeStore::kFolderSuffix);
    if (target == folder || !QDir(info.absolutePath()).rename(folder, target))
        return false;
    refresh();
    return true;
}

void TakeModel::reveal(int row) const
{
    if (row >= 0 && row < m_rows.size())
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_rows.at(row).path));
}

bool TakeModel::remove(int row)
{
    if (row < 0 || row >= m_rows.size())
        return false;
    if (!QFile::moveToTrash(m_rows.at(row).path))
        return false;
    refresh();
    return true;
}
