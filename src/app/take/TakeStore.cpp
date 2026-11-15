#include "app/take/TakeStore.h"

#include "app/recording/ProgramRecorder.h"

#include <QDir>
#include <QJsonDocument>
#include <QSaveFile>

namespace {

QString sanitize(const QString &name)
{
    QString out;
    for (const QChar c : name.trimmed())
        out.append(c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_') ? c
                                                                                          : QLatin1Char('_'));
    return out.isEmpty() ? QStringLiteral("take") : out;
}

}

QString TakeStore::defaultTakesDir()
{
    const QString dir = QDir(ProgramRecorder::defaultOutputDir()).filePath(QStringLiteral("Takes"));
    QDir().mkpath(dir);
    return dir;
}

QString TakeStore::create(const QString &dir, const QString &name, const QDateTime &when)
{
    if (!QDir().mkpath(dir))
        return {};
    const QString base = when.toString(QStringLiteral("yyyy-MM-dd_HHmm")) + QLatin1Char('_')
                         + sanitize(name);
    const QDir parent(dir);
    QString folder = base + QLatin1String(kFolderSuffix);
    for (int n = 2; parent.exists(folder); ++n)
        folder = QStringLiteral("%1-%2%3").arg(base).arg(n).arg(QLatin1String(kFolderSuffix));
    if (!parent.mkdir(folder))
        return {};
    return parent.filePath(folder);
}

bool TakeStore::writeManifest(const QString &takeDir, const TakeManifest &manifest)
{
    QSaveFile file(QDir(takeDir).filePath(QLatin1String(kManifestFile)));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(manifest.toJson()).toJson(QJsonDocument::Indented));
    return file.commit();
}

std::optional<TakeManifest> TakeStore::load(const QString &takeDir, QString *error)
{
    QFile file(QDir(takeDir).filePath(QLatin1String(kManifestFile)));
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = file.errorString();
        return std::nullopt;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (!doc.isObject()) {
        if (error)
            *error = parseError.errorString();
        return std::nullopt;
    }
    return TakeManifest::fromJson(doc.object(), error);
}

QList<TakeStore::Entry> TakeStore::list(const QString &dir)
{
    QList<Entry> out;
    const QDir parent(dir);
    const QStringList folders = parent.entryList({QLatin1String("*") + QLatin1String(kFolderSuffix)},
                                                 QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &folder : folders) {
        const QString path = parent.filePath(folder);
        const auto manifest = load(path);
        if (!manifest)
            continue;
        QString name = folder.chopped(int(qstrlen(kFolderSuffix)));
        const qsizetype sep = name.indexOf(QLatin1Char('_'), name.indexOf(QLatin1Char('_')) + 1);
        if (sep >= 0)
            name = name.mid(sep + 1);
        out.append({path, name, manifest->createdUtc});
    }
    std::reverse(out.begin(), out.end());
    return out;
}
