#pragma once

#include "app/take/TakeManifest.h"

#include <QDateTime>
#include <QList>
#include <QString>
#include <optional>

/// Take folders: `<dir>/<yyyy-MM-dd_HHmm>_<name>.prismtake/` holding take.json and the stream files.
class TakeStore {
public:
    struct Entry {
        QString path;       // the .prismtake folder
        QString name;       // folder name without the date prefix and extension
        QString createdUtc;
    };

    static constexpr const char *kFolderSuffix = ".prismtake";
    static constexpr const char *kManifestFile = "take.json";

    /// "Takes" under ProgramRecorder::defaultOutputDir().
    static QString defaultTakesDir();

    /// Creates the folder (and `dir`) and returns its path, or an empty string on failure. A name
    /// clash within the same minute gets a numeric suffix.
    static QString create(const QString &dir, const QString &name,
                          const QDateTime &when = QDateTime::currentDateTime());

    /// Atomic: take.json is either the old content or the new, never partial.
    static bool writeManifest(const QString &takeDir, const TakeManifest &manifest);
    static std::optional<TakeManifest> load(const QString &takeDir, QString *error = nullptr);

    /// Takes in `dir` with a readable manifest, newest first.
    static QList<Entry> list(const QString &dir);
};
