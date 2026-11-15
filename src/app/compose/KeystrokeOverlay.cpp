#include "app/compose/KeystrokeOverlay.h"

#include <QKeyCombination>
#include <QKeySequence>

#include <algorithm>

namespace {

constexpr qint64 kWordGapNs = 800'000'000;
constexpr qint64 kFadeInNs = 80'000'000;

constexpr int kShortcutMods = Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier;

}

namespace KeystrokeOverlay {

KeystrokeStyle fromParams(const QVariantMap &p)
{
    KeystrokeStyle s;
    s.mode = p.value(QStringLiteral("mode"), s.mode).toString();
    s.position = p.value(QStringLiteral("position"), s.position).toString();
    s.fontSize = p.value(QStringLiteral("fontSize"), s.fontSize).toDouble();
    const QColor bg(p.value(QStringLiteral("background")).toString());
    if (bg.isValid())
        s.background = bg;
    s.backgroundOpacity = p.value(QStringLiteral("backgroundOpacity"), s.backgroundOpacity).toDouble();
    s.cornerRadius = p.value(QStringLiteral("cornerRadius"), s.cornerRadius).toDouble();
    s.lingerMs = p.value(QStringLiteral("lingerMs"), s.lingerMs).toDouble();
    return s;
}

bool isModifierKey(int key)
{
    return key == Qt::Key_Control || key == Qt::Key_Alt || key == Qt::Key_Meta || key == Qt::Key_Shift
           || key == Qt::Key_Super_L || key == Qt::Key_Super_R || key == Qt::Key_AltGr
           || key == Qt::Key_CapsLock;
}

bool isShortcut(const KeyEvent &e)
{
    return e.down && (e.modifiers & kShortcutMods) && !isModifierKey(e.key) && e.key != 0;
}

bool isPrintable(const KeyEvent &e)
{
    return e.down && !(e.modifiers & kShortcutMods) && !e.text.isEmpty() && e.text.at(0).isPrint();
}

QString comboText(const KeyEvent &e)
{
    const QKeyCombination combo(Qt::KeyboardModifiers(e.modifiers & ~Qt::KeypadModifier), Qt::Key(e.key));
    return QKeySequence(combo).toString(QKeySequence::PortableText);
}

QList<KeystrokeSpan> buildSpans(QVector<KeyEvent> keys, const KeystrokeStyle &style)
{
    std::stable_sort(keys.begin(), keys.end(), [](const KeyEvent &a, const KeyEvent &b) { return a.tNs < b.tNs; });
    const bool typing = style.mode == QLatin1String("typing");

    QList<KeystrokeSpan> spans;
    KeystrokeSpan word;
    QString text;
    const auto endWord = [&] {
        if (!word.states.isEmpty())
            spans << word;
        word = {};
        text.clear();
    };

    for (const KeyEvent &e : std::as_const(keys)) {
        if (!e.down)
            continue;
        if (isShortcut(e)) {
            endWord();
            KeystrokeSpan s;
            s.startNs = s.lastNs = e.tNs;
            s.stateTimes << e.tNs;
            s.states << comboText(e);
            spans << s;
            continue;
        }
        if (!typing)
            continue;
        const bool separator = e.key == Qt::Key_Space || e.key == Qt::Key_Return || e.key == Qt::Key_Enter
                               || e.key == Qt::Key_Tab;
        if (separator) {
            endWord();
            continue;
        }
        if (e.key == Qt::Key_Backspace) {
            if (word.states.isEmpty())
                continue;
            text.chop(1);
            if (text.isEmpty()) {
                endWord();
                continue;
            }
        } else if (isPrintable(e)) {
            if (!word.states.isEmpty() && e.tNs - word.lastNs > kWordGapNs)
                endWord();
            text += e.text;
            if (word.states.isEmpty())
                word.startNs = e.tNs;
        } else {
            continue;
        }
        word.lastNs = e.tNs;
        word.stateTimes << e.tNs;
        word.states << text;
    }
    endWord();
    return spans;
}

QList<KeystrokeLabel> labelsAt(const QList<KeystrokeSpan> &spans, const KeystrokeStyle &style, qint64 tNs,
                               int maxLabels)
{
    const qint64 linger = qint64(style.lingerMs * 1e6);
    const qint64 fade = std::max<qint64>(1, qint64(style.fadeMs * 1e6));
    QList<KeystrokeLabel> out;
    for (const KeystrokeSpan &s : spans) {
        if (tNs < s.startNs)
            break;
        const qint64 end = s.lastNs + linger;
        if (tNs > end)
            continue;
        const auto it = std::upper_bound(s.stateTimes.begin(), s.stateTimes.end(), tNs);
        const int index = int(it - s.stateTimes.begin()) - 1;
        const double in = std::clamp(double(tNs - s.startNs) / double(kFadeInNs), 0.0, 1.0);
        const double outAlpha = std::clamp(double(end - tNs) / double(fade), 0.0, 1.0);
        out << KeystrokeLabel{s.states.at(index), in * outAlpha};
    }
    while (out.size() > maxLabels)
        out.removeFirst();
    return out;
}

}
