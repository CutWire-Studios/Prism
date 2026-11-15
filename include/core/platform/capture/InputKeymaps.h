#pragma once

#include <Qt>

/// Maps Windows virtual-key codes and macOS key codes to Qt::Key. Pure tables, compiled on every
/// platform so they can be tested anywhere. Letters and digits map to the unshifted Qt key.
namespace InputKeymaps {

/// 0 for keys with no mapping. `extended` is the keyboard hook's extended-key flag, which tells
/// the numpad Enter from the main one.
int qtKeyFromVirtualKey(unsigned vk, bool extended = false);

/// The modifier a Windows key holds down, or Qt::NoModifier. Only the left/right variants the
/// low-level hook reports are modifiers; the Windows keys count as Meta.
Qt::KeyboardModifier modifierForVirtualKey(unsigned vk);

/// kVK_* codes; 0 for keys with no mapping.
int qtKeyFromMacKeyCode(unsigned keyCode);

/// Shift, Control, Option (Alt) and Command (Meta) keys. Caps Lock and Fn are not modifiers here.
Qt::KeyboardModifier modifierForMacKeyCode(unsigned keyCode);

}
