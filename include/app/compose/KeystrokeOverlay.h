#pragma once

#include "app/take/TakeEvents.h"

#include <QColor>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

struct KeystrokeStyle {
    QString mode = QStringLiteral("shortcuts");     // shortcuts or typing
    QString position = QStringLiteral("bottom");    // bottom, top, bottomLeft or bottomRight
    double  fontSize = 28;                          // pixels at 1080 output height
    QColor  background = QColor(0x15, 0x15, 0x1a);
    double  backgroundOpacity = 0.75;
    double  cornerRadius = 14;                      // pixels at 1080 output height
    double  lingerMs = 1500;
    double  fadeMs = 250;
};

/// One label's life on the take clock. A typing label grows: `states[i]` is the text from
/// `stateTimes[i]` on.
struct KeystrokeSpan {
    qint64 startNs = 0;
    qint64 lastNs = 0;
    QList<qint64> stateTimes;
    QStringList states;
};

struct KeystrokeLabel {
    QString text;
    double  alpha = 1.0;

    bool operator==(const KeystrokeLabel &) const = default;
};

namespace KeystrokeOverlay {

KeystrokeStyle fromParams(const QVariantMap &params);

bool isModifierKey(int key);
/// A key press holding Ctrl, Alt or Meta, other than a modifier by itself.
bool isShortcut(const KeyEvent &e);
/// A press that types a character: text, and none of Ctrl, Alt or Meta held.
bool isPrintable(const KeyEvent &e);
/// "Ctrl+Shift+S"
QString comboText(const KeyEvent &e);

/// Shortcut mode: one span per shortcut. Typing mode: shortcuts too, and printable keys grouped
/// into words (a gap over 800 ms, a space, Enter, Tab or a shortcut ends a word; Backspace
/// removes the last character). Events are sorted by time first.
QList<KeystrokeSpan> buildSpans(QVector<KeyEvent> keys, const KeystrokeStyle &style);

/// The labels showing at `tNs`, oldest first, at most `maxLabels` of the newest.
QList<KeystrokeLabel> labelsAt(const QList<KeystrokeSpan> &spans, const KeystrokeStyle &style, qint64 tNs,
                               int maxLabels = 3);

}
