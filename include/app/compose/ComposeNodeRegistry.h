#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

enum class ComposePortType { Video, Cursor, Keys, Audio, CameraTrack, Number };

QString composePortTypeName(ComposePortType type);

struct ComposePortSpec {
    QString name;
    QString label;      // untranslated; the registry translates on query
    ComposePortType type = ComposePortType::Video;
};

struct ComposeParamSpec {
    enum Type { Bool, Int, Real, String, Color, Enum, Path, Action, List };

    QString name;
    Type    type = Real;
    QString label;      // untranslated
    QVariant def;
    double  min = 0;
    double  max = 0;
    double  step = 0;
    QStringList options;        // Enum values
    QStringList optionLabels;   // untranslated, parallel to options
};

struct ComposeNodeDescriptor {
    QString type;
    QString label;      // untranslated
    QString category;   // untranslated
    QList<ComposePortSpec> inputs;
    QList<ComposePortSpec> outputs;
    QList<ComposeParamSpec> params;

    const ComposeParamSpec *param(const QString &name) const;
};

namespace ComposeNodeRegistry {

const QList<ComposeNodeDescriptor> &all();
const ComposeNodeDescriptor *find(const QString &type);

/// Every param's default value; List params default to an empty list.
QVariantMap defaults(const QString &type);

/// Translated descriptors as maps for QML: type, label, category, inputs, outputs, params.
QVariantList catalog();
QVariantMap describe(const QString &type);

}
