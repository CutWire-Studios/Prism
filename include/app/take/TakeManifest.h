#pragma once

#include <QJsonObject>
#include <QList>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <optional>

struct TakeStream {
    enum Role { Screen, Cursor, Keys, Source, Mic, System };

    QString id;
    Role    role = Screen;
    QString label;          // Source role: the name shown for the stream
    QJsonObject source;     // Source role: the SourceDescriptor map that produced it
    QString file;           // relative to the take folder
    QString codec;
    int     w = 0;
    int     h = 0;
    double  fps = 0;
    qint64  t0Ns = 0;       // first sample, relative to the take's clock origin
    qint64  durationNs = 0;
    double  dpr = 1.0;
    QRect   displayGeometry;

    static QString roleName(Role role);
    static std::optional<Role> roleFromName(const QString &name);
};

struct TakeMarker {
    qint64  tNs = 0;
    QString label;
};

/// take.json. Layout entries are maps with streamId, x, y, w, h (normalized), z and shape.
struct TakeManifest {
    static constexpr int kVersion = 1;

    int     version = kVersion;
    QString createdUtc;     // ISO 8601
    qint64  originNs = 0;   // MonoClock time every event time in the take is relative to
    QList<TakeStream> streams;
    QVariantList layout;
    QList<TakeMarker> markers;
    QStringList warnings;
    /// False from the moment a take starts until its recorder finishes it. A manifest without the
    /// field predates it and counts as finished.
    bool finalized = true;
    bool recovered = false;     // finished by crash recovery rather than by the recorder
    QJsonObject unknown;    // top-level fields this build does not know, written back unchanged

    const TakeStream *stream(const QString &id) const;

    QJsonObject toJson() const;
    /// Fails on a missing or newer version, or a malformed stream.
    static std::optional<TakeManifest> fromJson(const QJsonObject &json, QString *error = nullptr);
};
