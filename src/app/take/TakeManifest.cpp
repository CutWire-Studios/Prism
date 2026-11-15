#include "app/take/TakeManifest.h"

#include <QJsonArray>

namespace {

const QStringList kKnownKeys = {
    QStringLiteral("version"), QStringLiteral("createdUtc"), QStringLiteral("originNs"),
    QStringLiteral("streams"), QStringLiteral("layout"), QStringLiteral("markers"),
    QStringLiteral("warnings"), QStringLiteral("finalized"), QStringLiteral("recovered"),
};

constexpr const char *kRoleNames[] = {"screen", "cursor", "keys", "source", "mic", "system"};

// Large nanosecond clock values exceed what a JSON double holds exactly.
QJsonValue nsToJson(qint64 ns)
{
    return QString::number(ns);
}

qint64 nsFromJson(const QJsonValue &v)
{
    return v.isString() ? v.toString().toLongLong() : qint64(v.toDouble());
}

QJsonObject streamToJson(const TakeStream &s)
{
    QJsonObject o;
    o.insert(QStringLiteral("id"), s.id);
    o.insert(QStringLiteral("role"), TakeStream::roleName(s.role));
    o.insert(QStringLiteral("file"), s.file);
    if (!s.label.isEmpty())
        o.insert(QStringLiteral("label"), s.label);
    if (!s.source.isEmpty())
        o.insert(QStringLiteral("source"), s.source);
    o.insert(QStringLiteral("codec"), s.codec);
    o.insert(QStringLiteral("w"), s.w);
    o.insert(QStringLiteral("h"), s.h);
    o.insert(QStringLiteral("fps"), s.fps);
    o.insert(QStringLiteral("t0Ns"), nsToJson(s.t0Ns));
    o.insert(QStringLiteral("durationNs"), nsToJson(s.durationNs));
    o.insert(QStringLiteral("dpr"), s.dpr);
    o.insert(QStringLiteral("displayGeometry"),
             QJsonArray{s.displayGeometry.x(), s.displayGeometry.y(), s.displayGeometry.width(),
                        s.displayGeometry.height()});
    return o;
}

}

QString TakeStream::roleName(Role role)
{
    return QString::fromLatin1(kRoleNames[role]);
}

std::optional<TakeStream::Role> TakeStream::roleFromName(const QString &name)
{
    for (int i = 0; i < int(std::size(kRoleNames)); ++i) {
        if (name == QLatin1String(kRoleNames[i]))
            return Role(i);
    }
    return std::nullopt;
}

const TakeStream *TakeManifest::stream(const QString &id) const
{
    for (const TakeStream &s : streams) {
        if (s.id == id)
            return &s;
    }
    return nullptr;
}

QJsonObject TakeManifest::toJson() const
{
    QJsonObject o = unknown;
    o.insert(QStringLiteral("version"), version);
    o.insert(QStringLiteral("createdUtc"), createdUtc);
    o.insert(QStringLiteral("originNs"), nsToJson(originNs));

    QJsonArray streamArr;
    for (const TakeStream &s : streams)
        streamArr.append(streamToJson(s));
    o.insert(QStringLiteral("streams"), streamArr);

    o.insert(QStringLiteral("layout"), QJsonArray::fromVariantList(layout));

    QJsonArray markerArr;
    for (const TakeMarker &m : markers) {
        QJsonObject mo;
        mo.insert(QStringLiteral("tNs"), nsToJson(m.tNs));
        mo.insert(QStringLiteral("label"), m.label);
        markerArr.append(mo);
    }
    o.insert(QStringLiteral("markers"), markerArr);
    o.insert(QStringLiteral("warnings"), QJsonArray::fromStringList(warnings));
    o.insert(QStringLiteral("finalized"), finalized);
    if (recovered)
        o.insert(QStringLiteral("recovered"), true);
    return o;
}

std::optional<TakeManifest> TakeManifest::fromJson(const QJsonObject &json, QString *error)
{
    auto fail = [error](const QString &message) -> std::optional<TakeManifest> {
        if (error)
            *error = message;
        return std::nullopt;
    };

    const int version = json.value(QStringLiteral("version")).toInt(0);
    if (version < 1)
        return fail(QStringLiteral("missing or invalid take version"));
    if (version > kVersion)
        return fail(QStringLiteral("take version %1 is newer than this build supports (%2)")
                        .arg(version).arg(kVersion));

    TakeManifest m;
    m.version = version;
    m.createdUtc = json.value(QStringLiteral("createdUtc")).toString();
    m.originNs = nsFromJson(json.value(QStringLiteral("originNs")));

    for (const QJsonValue &v : json.value(QStringLiteral("streams")).toArray()) {
        const QJsonObject so = v.toObject();
        const auto role = TakeStream::roleFromName(so.value(QStringLiteral("role")).toString());
        if (!role)
            return fail(QStringLiteral("unknown stream role '%1'")
                            .arg(so.value(QStringLiteral("role")).toString()));
        TakeStream s;
        s.id = so.value(QStringLiteral("id")).toString();
        s.role = *role;
        s.file = so.value(QStringLiteral("file")).toString();
        s.label = so.value(QStringLiteral("label")).toString();
        s.source = so.value(QStringLiteral("source")).toObject();
        s.codec = so.value(QStringLiteral("codec")).toString();
        s.w = so.value(QStringLiteral("w")).toInt();
        s.h = so.value(QStringLiteral("h")).toInt();
        s.fps = so.value(QStringLiteral("fps")).toDouble();
        s.t0Ns = nsFromJson(so.value(QStringLiteral("t0Ns")));
        s.durationNs = nsFromJson(so.value(QStringLiteral("durationNs")));
        s.dpr = so.value(QStringLiteral("dpr")).toDouble(1.0);
        const QJsonArray g = so.value(QStringLiteral("displayGeometry")).toArray();
        if (g.size() == 4)
            s.displayGeometry = QRect(g[0].toInt(), g[1].toInt(), g[2].toInt(), g[3].toInt());
        m.streams.append(s);
    }

    m.layout = json.value(QStringLiteral("layout")).toArray().toVariantList();

    for (const QJsonValue &v : json.value(QStringLiteral("markers")).toArray()) {
        const QJsonObject mo = v.toObject();
        m.markers.append({nsFromJson(mo.value(QStringLiteral("tNs"))),
                          mo.value(QStringLiteral("label")).toString()});
    }
    for (const QJsonValue &v : json.value(QStringLiteral("warnings")).toArray())
        m.warnings.append(v.toString());
    m.finalized = json.value(QStringLiteral("finalized")).toBool(true);
    m.recovered = json.value(QStringLiteral("recovered")).toBool(false);

    for (auto it = json.begin(); it != json.end(); ++it) {
        if (!kKnownKeys.contains(it.key()))
            m.unknown.insert(it.key(), it.value());
    }
    return m;
}
