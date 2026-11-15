#include "core/platform/capture/InputKeymaps.h"

#include <iterator>

namespace {

struct Entry {
    unsigned code;
    int qtKey;
};

const Entry kVirtualKeys[] = {
    {0x08, Qt::Key_Backspace}, {0x09, Qt::Key_Tab}, {0x0C, Qt::Key_Clear}, {0x0D, Qt::Key_Return},
    {0x10, Qt::Key_Shift}, {0x11, Qt::Key_Control}, {0x12, Qt::Key_Alt}, {0x13, Qt::Key_Pause},
    {0x14, Qt::Key_CapsLock}, {0x1B, Qt::Key_Escape}, {0x20, Qt::Key_Space},
    {0x21, Qt::Key_PageUp}, {0x22, Qt::Key_PageDown}, {0x23, Qt::Key_End}, {0x24, Qt::Key_Home},
    {0x25, Qt::Key_Left}, {0x26, Qt::Key_Up}, {0x27, Qt::Key_Right}, {0x28, Qt::Key_Down},
    {0x2C, Qt::Key_Print}, {0x2D, Qt::Key_Insert}, {0x2E, Qt::Key_Delete},
    {0x5B, Qt::Key_Meta}, {0x5C, Qt::Key_Meta}, {0x5D, Qt::Key_Menu},
    {0x6A, Qt::Key_Asterisk}, {0x6B, Qt::Key_Plus}, {0x6C, Qt::Key_Comma}, {0x6D, Qt::Key_Minus},
    {0x6E, Qt::Key_Period}, {0x6F, Qt::Key_Slash},
    {0x90, Qt::Key_NumLock}, {0x91, Qt::Key_ScrollLock},
    {0xA0, Qt::Key_Shift}, {0xA1, Qt::Key_Shift}, {0xA2, Qt::Key_Control}, {0xA3, Qt::Key_Control},
    {0xA4, Qt::Key_Alt}, {0xA5, Qt::Key_Alt},
    {0xAD, Qt::Key_VolumeMute}, {0xAE, Qt::Key_VolumeDown}, {0xAF, Qt::Key_VolumeUp},
    {0xB0, Qt::Key_MediaNext}, {0xB1, Qt::Key_MediaPrevious}, {0xB2, Qt::Key_MediaStop},
    {0xB3, Qt::Key_MediaTogglePlayPause},
    {0xBA, Qt::Key_Semicolon}, {0xBB, Qt::Key_Equal}, {0xBC, Qt::Key_Comma}, {0xBD, Qt::Key_Minus},
    {0xBE, Qt::Key_Period}, {0xBF, Qt::Key_Slash}, {0xC0, Qt::Key_QuoteLeft},
    {0xDB, Qt::Key_BracketLeft}, {0xDC, Qt::Key_Backslash}, {0xDD, Qt::Key_BracketRight},
    {0xDE, Qt::Key_Apostrophe},
};

const Entry kMacKeys[] = {
    {0x00, Qt::Key_A}, {0x01, Qt::Key_S}, {0x02, Qt::Key_D}, {0x03, Qt::Key_F}, {0x04, Qt::Key_H},
    {0x05, Qt::Key_G}, {0x06, Qt::Key_Z}, {0x07, Qt::Key_X}, {0x08, Qt::Key_C}, {0x09, Qt::Key_V},
    {0x0A, Qt::Key_section}, {0x0B, Qt::Key_B}, {0x0C, Qt::Key_Q}, {0x0D, Qt::Key_W},
    {0x0E, Qt::Key_E}, {0x0F, Qt::Key_R}, {0x10, Qt::Key_Y}, {0x11, Qt::Key_T},
    {0x12, Qt::Key_1}, {0x13, Qt::Key_2}, {0x14, Qt::Key_3}, {0x15, Qt::Key_4}, {0x16, Qt::Key_6},
    {0x17, Qt::Key_5}, {0x18, Qt::Key_Equal}, {0x19, Qt::Key_9}, {0x1A, Qt::Key_7},
    {0x1B, Qt::Key_Minus}, {0x1C, Qt::Key_8}, {0x1D, Qt::Key_0}, {0x1E, Qt::Key_BracketRight},
    {0x1F, Qt::Key_O}, {0x20, Qt::Key_U}, {0x21, Qt::Key_BracketLeft}, {0x22, Qt::Key_I},
    {0x23, Qt::Key_P}, {0x24, Qt::Key_Return}, {0x25, Qt::Key_L}, {0x26, Qt::Key_J},
    {0x27, Qt::Key_Apostrophe}, {0x28, Qt::Key_K}, {0x29, Qt::Key_Semicolon},
    {0x2A, Qt::Key_Backslash}, {0x2B, Qt::Key_Comma}, {0x2C, Qt::Key_Slash}, {0x2D, Qt::Key_N},
    {0x2E, Qt::Key_M}, {0x2F, Qt::Key_Period}, {0x30, Qt::Key_Tab}, {0x31, Qt::Key_Space},
    {0x32, Qt::Key_QuoteLeft}, {0x33, Qt::Key_Backspace}, {0x35, Qt::Key_Escape},
    {0x36, Qt::Key_Meta}, {0x37, Qt::Key_Meta}, {0x38, Qt::Key_Shift}, {0x39, Qt::Key_CapsLock},
    {0x3A, Qt::Key_Alt}, {0x3B, Qt::Key_Control}, {0x3C, Qt::Key_Shift}, {0x3D, Qt::Key_Alt},
    {0x3E, Qt::Key_Control},
    {0x40, Qt::Key_F17}, {0x41, Qt::Key_Period}, {0x43, Qt::Key_Asterisk}, {0x45, Qt::Key_Plus},
    {0x47, Qt::Key_Clear}, {0x48, Qt::Key_VolumeUp}, {0x49, Qt::Key_VolumeDown},
    {0x4A, Qt::Key_VolumeMute}, {0x4B, Qt::Key_Slash}, {0x4C, Qt::Key_Enter}, {0x4E, Qt::Key_Minus},
    {0x4F, Qt::Key_F18}, {0x50, Qt::Key_F19}, {0x51, Qt::Key_Equal},
    {0x52, Qt::Key_0}, {0x53, Qt::Key_1}, {0x54, Qt::Key_2}, {0x55, Qt::Key_3}, {0x56, Qt::Key_4},
    {0x57, Qt::Key_5}, {0x58, Qt::Key_6}, {0x59, Qt::Key_7}, {0x5A, Qt::Key_F20},
    {0x5B, Qt::Key_8}, {0x5C, Qt::Key_9},
    {0x60, Qt::Key_F5}, {0x61, Qt::Key_F6}, {0x62, Qt::Key_F7}, {0x63, Qt::Key_F3},
    {0x64, Qt::Key_F8}, {0x65, Qt::Key_F9}, {0x67, Qt::Key_F11}, {0x69, Qt::Key_F13},
    {0x6A, Qt::Key_F16}, {0x6B, Qt::Key_F14}, {0x6D, Qt::Key_F10}, {0x6F, Qt::Key_F12},
    {0x71, Qt::Key_F15}, {0x72, Qt::Key_Help}, {0x73, Qt::Key_Home}, {0x74, Qt::Key_PageUp},
    {0x75, Qt::Key_Delete}, {0x76, Qt::Key_F4}, {0x77, Qt::Key_End}, {0x78, Qt::Key_F2},
    {0x79, Qt::Key_PageDown}, {0x7A, Qt::Key_F1}, {0x7B, Qt::Key_Left}, {0x7C, Qt::Key_Right},
    {0x7D, Qt::Key_Down}, {0x7E, Qt::Key_Up},
};

template <size_t N>
int lookup(const Entry (&table)[N], unsigned code)
{
    for (const Entry &e : table) {
        if (e.code == code)
            return e.qtKey;
    }
    return 0;
}

}

namespace InputKeymaps {

int qtKeyFromVirtualKey(unsigned vk, bool extended)
{
    if (vk >= 0x30 && vk <= 0x39)
        return Qt::Key_0 + int(vk - 0x30);
    if (vk >= 0x41 && vk <= 0x5A)
        return Qt::Key_A + int(vk - 0x41);
    if (vk >= 0x60 && vk <= 0x69)
        return Qt::Key_0 + int(vk - 0x60);
    if (vk >= 0x70 && vk <= 0x87)
        return Qt::Key_F1 + int(vk - 0x70);
    if (vk == 0x0D && extended)
        return Qt::Key_Enter;
    return lookup(kVirtualKeys, vk);
}

Qt::KeyboardModifier modifierForVirtualKey(unsigned vk)
{
    switch (vk) {
    case 0x10: case 0xA0: case 0xA1:
        return Qt::ShiftModifier;
    case 0x11: case 0xA2: case 0xA3:
        return Qt::ControlModifier;
    case 0x12: case 0xA4: case 0xA5:
        return Qt::AltModifier;
    case 0x5B: case 0x5C:
        return Qt::MetaModifier;
    default:
        return Qt::NoModifier;
    }
}

int qtKeyFromMacKeyCode(unsigned keyCode)
{
    return lookup(kMacKeys, keyCode);
}

Qt::KeyboardModifier modifierForMacKeyCode(unsigned keyCode)
{
    switch (keyCode) {
    case 0x38: case 0x3C:
        return Qt::ShiftModifier;
    case 0x3B: case 0x3E:
        return Qt::ControlModifier;
    case 0x3A: case 0x3D:
        return Qt::AltModifier;
    case 0x36: case 0x37:
        return Qt::MetaModifier;
    default:
        return Qt::NoModifier;
    }
}

}
