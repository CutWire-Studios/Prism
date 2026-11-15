#include "app/compose/ComposeNodeRegistry.h"

#include <QCoreApplication>

namespace {

using Port = ComposePortType;
using P = ComposeParamSpec;

QString tr(const QString &text)
{
    return text.isEmpty() ? text : QCoreApplication::translate("ComposeNodeRegistry", text.toUtf8().constData());
}

P boolP(const char *name, const char *label, bool def)
{
    P p;
    p.name = QLatin1String(name);
    p.type = P::Bool;
    p.label = QLatin1String(label);
    p.def = def;
    return p;
}

P numP(P::Type type, const char *name, const char *label, double def, double min, double max, double step)
{
    P p;
    p.name = QLatin1String(name);
    p.type = type;
    p.label = QLatin1String(label);
    p.def = type == P::Int ? QVariant(int(def)) : QVariant(def);
    p.min = min;
    p.max = max;
    p.step = step;
    return p;
}

P intP(const char *name, const char *label, int def, int min, int max)
{
    return numP(P::Int, name, label, def, min, max, 1);
}

P realP(const char *name, const char *label, double def, double min, double max, double step = 0.01)
{
    return numP(P::Real, name, label, def, min, max, step);
}

P textP(P::Type type, const char *name, const char *label, const QString &def)
{
    P p;
    p.name = QLatin1String(name);
    p.type = type;
    p.label = QLatin1String(label);
    p.def = def;
    return p;
}

P enumP(const char *name, const char *label, const char *def,
        std::initializer_list<std::pair<const char *, const char *>> options)
{
    P p = textP(P::Enum, name, label, QLatin1String(def));
    for (const auto &o : options) {
        p.options << QLatin1String(o.first);
        p.optionLabels << QLatin1String(o.second);
    }
    return p;
}

P listP(const char *name)
{
    P p;
    p.name = QLatin1String(name);
    p.type = P::List;
    p.def = QVariantList();
    return p;
}

P actionP(const char *name, const char *label)
{
    P p;
    p.name = QLatin1String(name);
    p.type = P::Action;
    p.label = QLatin1String(label);
    return p;
}

ComposePortSpec port(const char *name, const char *label, Port type)
{
    return {QLatin1String(name), QLatin1String(label), type};
}

ComposeNodeDescriptor node(const char *type, const char *label, const char *category)
{
    ComposeNodeDescriptor d;
    d.type = QLatin1String(type);
    d.label = QLatin1String(label);
    d.category = QLatin1String(category);
    return d;
}

QList<ComposeNodeDescriptor> build()
{
    QList<ComposeNodeDescriptor> out;

    ComposeNodeDescriptor d = node("ScreenIn", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Screen"), QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Input"));
    d.outputs << port("video", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Video"), Port::Video);
    d.params << textP(P::String, "streamId", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Stream"), QStringLiteral("screen"));
    out << d;

    d = node("CursorIn", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Cursor"), QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Input"));
    d.outputs << port("cursor", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Cursor"), Port::Cursor);
    out << d;

    d = node("KeysIn", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Keys"), QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Input"));
    d.outputs << port("keys", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Keys"), Port::Keys);
    out << d;

    d = node("SourceIn", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Source"), QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Input"));
    d.outputs << port("video", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Video"), Port::Video);
    d.params << textP(P::String, "streamId", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Stream"), QString());
    out << d;

    d = node("AudioIn", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Audio"), QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Input"));
    d.outputs << port("audio", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Audio"), Port::Audio);
    d.params << textP(P::String, "streamId", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Stream"), QStringLiteral("mic"));
    out << d;

    d = node("AutoZoom", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Auto Zoom"), QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Camera"));
    d.inputs << port("cursor", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Cursor"), Port::Cursor);
    d.outputs << port("camera", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Camera track"), Port::CameraTrack);
    d.params << realP("clusterRadius", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Cluster radius"), 0.22, 0.02, 1.0)
             << intP("clusterGapMs", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Cluster gap (ms)"), 1600, 100, 10000)
             << intP("leadMs", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Lead (ms)"), 350, 0, 3000)
             << intP("holdMs", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Hold (ms)"), 1200, 0, 10000)
             << realP("minScale", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Minimum zoom"), 1.2, 1.0, 6.0)
             << realP("maxScale", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Maximum zoom"), 3.0, 1.0, 6.0)
             << realP("margin", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Margin"), 0.25, 0.0, 0.5)
             << intP("mergeGapMs", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Merge gap (ms)"), 500, 0, 5000)
             << boolP("includeHovers", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Include hovers"), false)
             << realP("dwellSpeed", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Dwell speed"), 0.05, 0.0, 1.0, 0.005)
             << intP("dwellMinMs", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Dwell time (ms)"), 800, 100, 5000)
             << intP("minClicks", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Minimum clicks"), 1, 1, 10)
             << listP("regions")
             << actionP("regenerate", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Regenerate"));
    out << d;

    d = node("SpringCamera", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Spring Camera"), QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Camera"));
    d.inputs << port("camera", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Camera track"), Port::CameraTrack)
             << port("cursor", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Cursor"), Port::Cursor);
    d.outputs << port("camera", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Camera"), Port::CameraTrack);
    d.params << realP("positionResponseS", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Position response (s)"), 0.6, 0.05, 3.0)
             << realP("scaleResponseS", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Zoom response (s)"), 0.8, 0.05, 3.0)
             << realP("safeZone", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Safe zone"), 0.6, 0.1, 1.0)
             << listP("keyframes");
    out << d;

    d = node("CursorRender", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Cursor Render"), QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Overlay"));
    d.inputs << port("video", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Video"), Port::Video)
             << port("cursor", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Cursor"), Port::Cursor)
             << port("camera", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Camera"), Port::CameraTrack);
    d.outputs << port("video", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Video"), Port::Video);
    d.params << enumP("shape", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Shape"), "recorded",
                      {{"recorded", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Recorded")}, {"arrow", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Arrow")}, {"dot", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Dot")}})
             << realP("size", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Size"), 1.0, 0.25, 4.0)
             << intP("smoothingMs", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Smoothing (ms)"), 60, 0, 400)
             << boolP("idleFade", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Fade when idle"), false)
             << realP("idleSeconds", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Idle after (s)"), 2.0, 0.2, 30.0, 0.1)
             << enumP("rippleStyle", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Click ripple"), "ring",
                      {{"none", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "None")}, {"ring", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Ring")}, {"filled", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Filled")}})
             << textP(P::Color, "rippleColor", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Ripple colour"), QStringLiteral("#ffffff"))
             << intP("rippleDurationMs", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Ripple duration (ms)"), 500, 100, 2000);
    out << d;

    d = node("Frame", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Frame"), QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Style"));
    d.inputs << port("video", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Video"), Port::Video)
             << port("camera", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Camera"), Port::CameraTrack);
    d.outputs << port("video", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Video"), Port::Video);
    d.params << enumP("background", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Background"), "gradient",
                      {{"color", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Colour")}, {"gradient", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Gradient")}, {"image", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Image")},
                       {"blur", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Blurred screen")}})
             << textP(P::Color, "color", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Colour"), QStringLiteral("#1e2540"))
             << textP(P::Color, "color2", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Second colour"), QStringLiteral("#6b3fa0"))
             << realP("gradientAngle", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Gradient angle"), 45.0, 0.0, 360.0, 1.0)
             << textP(P::Path, "imagePath", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Image"), QString())
             << realP("padding", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Padding"), 0.06, 0.0, 0.3)
             << realP("cornerRadius", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Corner radius"), 16.0, 0.0, 120.0, 1.0)
             << realP("shadowSize", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Shadow size"), 40.0, 0.0, 200.0, 1.0)
             << realP("shadowOpacity", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Shadow opacity"), 0.45, 0.0, 1.0)
             << realP("borderWidth", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Border width"), 0.0, 0.0, 20.0, 0.5)
             << textP(P::Color, "borderColor", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Border colour"), QStringLiteral("#ffffff"));
    out << d;

    d = node("TimeMap", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Time Map"), QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Timing"));
    d.inputs << port("video", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Video"), Port::Video);
    d.outputs << port("video", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Video"), Port::Video);
    d.params << listP("segments");
    out << d;

    d = node("PipPlace", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Pip Place"), QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Style"));
    d.inputs << port("video", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Video"), Port::Video)
             << port("camera", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Camera"), Port::CameraTrack);
    d.outputs << port("video", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Video"), Port::Video);
    d.params << realP("x", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "X"), 0.7, -0.5, 1.5)
             << realP("y", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Y"), 0.7, -0.5, 1.5)
             << realP("w", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Width"), 0.25, 0.02, 2.0)
             << realP("h", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Height"), 0.25, 0.02, 2.0)
             << enumP("shape", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Shape"), "rounded",
                      {{"rect", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Rectangle")}, {"rounded", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Rounded")}, {"circle", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Circle")}})
             << realP("cornerRadius", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Corner radius"), 16.0, 0.0, 120.0, 1.0)
             << realP("sizeScale", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Size"), 1.0, 0.25, 3.0)
             << enumP("snap", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Snap to corner"), "none",
                      {{"none", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "None")}, {"tl", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Top left")}, {"tr", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Top right")}, {"bl", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Bottom left")}, {"br", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Bottom right")}})
             << realP("margin", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Margin"), 0.03, 0.0, 0.2)
             << boolP("mirror", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Mirror"), false)
             << textP(P::Color, "borderColor", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Border colour"), QStringLiteral("#ffffff"))
             << realP("borderWidth", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Border width"), 0.0, 0.0, 20.0, 0.5)
             << realP("shadowSize", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Shadow size"), 20.0, 0.0, 200.0, 1.0)
             << boolP("reactToZoom", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Shrink while zoomed"), false)
             << listP("keyframes");
    out << d;

    d = node("KeystrokeOverlay", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Keystroke Overlay"), QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Overlay"));
    d.inputs << port("video", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Video"), Port::Video) << port("keys", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Keys"), Port::Keys);
    d.outputs << port("video", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Video"), Port::Video);
    d.params << boolP("enabled", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Enabled"), true)
             << enumP("mode", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Mode"), "shortcuts",
                      {{"shortcuts", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Shortcuts only")}, {"typing", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "All typing")}})
             << enumP("position", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Position"), "bottom",
                      {{"bottom", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Bottom")}, {"top", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Top")}, {"bottomLeft", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Bottom left")}, {"bottomRight", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Bottom right")}})
             << realP("fontSize", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Font size"), 28.0, 10.0, 120.0, 1.0)
             << textP(P::Color, "background", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Background"), QStringLiteral("#15151a"))
             << realP("backgroundOpacity", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Background opacity"), 0.75, 0.0, 1.0)
             << realP("cornerRadius", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Corner radius"), 14.0, 0.0, 60.0, 1.0)
             << intP("lingerMs", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Linger (ms)"), 1500, 200, 10000);
    out << d;

    d = node("AudioMix", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Audio Mix"), QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Audio"));
    d.inputs << port("in1", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Audio 1"), Port::Audio) << port("in2", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Audio 2"), Port::Audio)
             << port("in3", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Audio 3"), Port::Audio) << port("in4", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Audio 4"), Port::Audio);
    d.outputs << port("audio", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Audio"), Port::Audio);
    for (int i = 1; i <= 4; ++i) {
        const QByteArray gain = "gain" + QByteArray::number(i);
        const QByteArray mute = "mute" + QByteArray::number(i);
        d.params << realP(gain.constData(), QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Gain (dB)"), 0.0, -60.0, 24.0, 0.5)
                 << boolP(mute.constData(), QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Mute"), false);
    }
    d.params << boolP("ducking", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Duck system audio under mic"), false)
             << realP("duckAmountDb", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Duck amount (dB)"), 12.0, 0.0, 40.0, 0.5)
             << intP("duckAttackMs", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Duck attack (ms)"), 40, 1, 2000)
             << intP("duckReleaseMs", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Duck release (ms)"), 350, 1, 5000);
    out << d;

    d = node("Layer", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Layer"), QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Style"));
    d.inputs << port("layer0", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Bottom"), Port::Video) << port("layer1", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Layer 2"), Port::Video)
             << port("layer2", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Layer 3"), Port::Video) << port("layer3", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Top"), Port::Video);
    d.outputs << port("video", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Video"), Port::Video);
    out << d;

    d = node("Export", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Export"), QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Output"));
    d.inputs << port("video", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Video"), Port::Video) << port("audio", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Audio"), Port::Audio);
    d.params << enumP("format", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Format"), "mp4", {{"mp4", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "MP4")}, {"gif", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "GIF")}})
             << intP("width", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Width"), 1920, 16, 7680)
             << intP("height", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Height"), 1080, 16, 4320)
             << intP("fps", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Frame rate"), 30, 1, 120)
             << enumP("codec", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Codec"), "h264",
                      {{"h264", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "H.264")}, {"hevc", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "HEVC")}, {"av1", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "AV1")}})
             << boolP("deterministic", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Reproducible encode"), false)
             << enumP("gifDither", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "GIF dithering"), "sierra2_4a",
                      {{"none", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "None")}, {"bayer", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Bayer")},
                       {"floyd_steinberg", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Floyd-Steinberg")}, {"sierra2_4a", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "Sierra Lite")}})
             << boolP("gifLoop", QT_TRANSLATE_NOOP("ComposeNodeRegistry", "GIF loops"), true);
    out << d;

    return out;
}

QVariantList portsToVariant(const QList<ComposePortSpec> &ports)
{
    QVariantList out;
    for (const ComposePortSpec &p : ports)
        out << QVariantMap{{QStringLiteral("name"), p.name},
                           {QStringLiteral("label"), tr(p.label)},
                           {QStringLiteral("type"), composePortTypeName(p.type)}};
    return out;
}

const char *typeName(ComposeParamSpec::Type t)
{
    switch (t) {
    case ComposeParamSpec::Bool: return "bool";
    case ComposeParamSpec::Int: return "int";
    case ComposeParamSpec::Real: return "real";
    case ComposeParamSpec::String: return "string";
    case ComposeParamSpec::Color: return "color";
    case ComposeParamSpec::Enum: return "enum";
    case ComposeParamSpec::Path: return "path";
    case ComposeParamSpec::Action: return "action";
    case ComposeParamSpec::List: return "list";
    }
    return "";
}

}

QString composePortTypeName(ComposePortType type)
{
    switch (type) {
    case ComposePortType::Video: return QStringLiteral("video");
    case ComposePortType::Cursor: return QStringLiteral("cursor");
    case ComposePortType::Keys: return QStringLiteral("keys");
    case ComposePortType::Audio: return QStringLiteral("audio");
    case ComposePortType::CameraTrack: return QStringLiteral("camera");
    case ComposePortType::Number: return QStringLiteral("number");
    }
    return {};
}

const ComposeParamSpec *ComposeNodeDescriptor::param(const QString &name) const
{
    for (const ComposeParamSpec &p : params) {
        if (p.name == name)
            return &p;
    }
    return nullptr;
}

namespace ComposeNodeRegistry {

const QList<ComposeNodeDescriptor> &all()
{
    static const QList<ComposeNodeDescriptor> descriptors = build();
    return descriptors;
}

const ComposeNodeDescriptor *find(const QString &type)
{
    for (const ComposeNodeDescriptor &d : all()) {
        if (d.type == type)
            return &d;
    }
    return nullptr;
}

QVariantMap defaults(const QString &type)
{
    QVariantMap out;
    if (const ComposeNodeDescriptor *d = find(type)) {
        for (const ComposeParamSpec &p : d->params) {
            if (p.type != ComposeParamSpec::Action)
                out.insert(p.name, p.def);
        }
    }
    return out;
}

QVariantMap describe(const QString &type)
{
    const ComposeNodeDescriptor *d = find(type);
    if (!d)
        return {};
    QVariantList params;
    for (const ComposeParamSpec &p : d->params) {
        QStringList optionLabels;
        for (const QString &l : p.optionLabels)
            optionLabels << tr(l);
        params << QVariantMap{{QStringLiteral("name"), p.name},
                              {QStringLiteral("type"), QLatin1String(typeName(p.type))},
                              {QStringLiteral("label"), tr(p.label)},
                              {QStringLiteral("default"), p.def},
                              {QStringLiteral("min"), p.min},
                              {QStringLiteral("max"), p.max},
                              {QStringLiteral("step"), p.step},
                              {QStringLiteral("options"), p.options},
                              {QStringLiteral("optionLabels"), optionLabels}};
    }
    return {{QStringLiteral("type"), d->type},
            {QStringLiteral("label"), tr(d->label)},
            {QStringLiteral("category"), tr(d->category)},
            {QStringLiteral("inputs"), portsToVariant(d->inputs)},
            {QStringLiteral("outputs"), portsToVariant(d->outputs)},
            {QStringLiteral("params"), params}};
}

QVariantList catalog()
{
    QVariantList out;
    for (const ComposeNodeDescriptor &d : all())
        out << describe(d.type);
    return out;
}

}
