#pragma once

#include <QString>
#include <Qt>

/// Maps Linux evdev key codes (KEY_*, BTN_*) to Qt values. Text assumes a US layout: evdev reports
/// physical keys, and resolving the user's real layout would need xkbcommon and the compositor's
/// keymap. Letters and digits are layout-independent in the Qt::Key mapping, but `text` is not.
namespace EvdevKeymap {

/// 0 for keys with no mapping.
int qtKey(int evdevCode);

/// The modifier a key holds down, or Qt::NoModifier.
Qt::KeyboardModifier modifierFor(int evdevCode);

/// The character a printable key types on a US layout; empty for everything else.
QString usText(int evdevCode, bool shift);

/// Qt::LeftButton, RightButton or MiddleButton for BTN_LEFT, BTN_RIGHT and BTN_MIDDLE; 0 otherwise.
int mouseButton(int evdevCode);

}
