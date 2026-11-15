#include "core/platform/capture/EvdevKeymap.h"

#include <linux/input-event-codes.h>

namespace {

struct Entry {
    int code;
    int qtKey;
    const char *plain;
    const char *shifted;
};

const Entry kEntries[] = {
    {KEY_ESC, Qt::Key_Escape, nullptr, nullptr},
    {KEY_1, Qt::Key_1, "1", "!"},
    {KEY_2, Qt::Key_2, "2", "@"},
    {KEY_3, Qt::Key_3, "3", "#"},
    {KEY_4, Qt::Key_4, "4", "$"},
    {KEY_5, Qt::Key_5, "5", "%"},
    {KEY_6, Qt::Key_6, "6", "^"},
    {KEY_7, Qt::Key_7, "7", "&"},
    {KEY_8, Qt::Key_8, "8", "*"},
    {KEY_9, Qt::Key_9, "9", "("},
    {KEY_0, Qt::Key_0, "0", ")"},
    {KEY_MINUS, Qt::Key_Minus, "-", "_"},
    {KEY_EQUAL, Qt::Key_Equal, "=", "+"},
    {KEY_BACKSPACE, Qt::Key_Backspace, nullptr, nullptr},
    {KEY_TAB, Qt::Key_Tab, nullptr, nullptr},
    {KEY_Q, Qt::Key_Q, "q", "Q"},
    {KEY_W, Qt::Key_W, "w", "W"},
    {KEY_E, Qt::Key_E, "e", "E"},
    {KEY_R, Qt::Key_R, "r", "R"},
    {KEY_T, Qt::Key_T, "t", "T"},
    {KEY_Y, Qt::Key_Y, "y", "Y"},
    {KEY_U, Qt::Key_U, "u", "U"},
    {KEY_I, Qt::Key_I, "i", "I"},
    {KEY_O, Qt::Key_O, "o", "O"},
    {KEY_P, Qt::Key_P, "p", "P"},
    {KEY_LEFTBRACE, Qt::Key_BracketLeft, "[", "{"},
    {KEY_RIGHTBRACE, Qt::Key_BracketRight, "]", "}"},
    {KEY_ENTER, Qt::Key_Return, nullptr, nullptr},
    {KEY_LEFTCTRL, Qt::Key_Control, nullptr, nullptr},
    {KEY_A, Qt::Key_A, "a", "A"},
    {KEY_S, Qt::Key_S, "s", "S"},
    {KEY_D, Qt::Key_D, "d", "D"},
    {KEY_F, Qt::Key_F, "f", "F"},
    {KEY_G, Qt::Key_G, "g", "G"},
    {KEY_H, Qt::Key_H, "h", "H"},
    {KEY_J, Qt::Key_J, "j", "J"},
    {KEY_K, Qt::Key_K, "k", "K"},
    {KEY_L, Qt::Key_L, "l", "L"},
    {KEY_SEMICOLON, Qt::Key_Semicolon, ";", ":"},
    {KEY_APOSTROPHE, Qt::Key_Apostrophe, "'", "\""},
    {KEY_GRAVE, Qt::Key_QuoteLeft, "`", "~"},
    {KEY_LEFTSHIFT, Qt::Key_Shift, nullptr, nullptr},
    {KEY_BACKSLASH, Qt::Key_Backslash, "\\", "|"},
    {KEY_Z, Qt::Key_Z, "z", "Z"},
    {KEY_X, Qt::Key_X, "x", "X"},
    {KEY_C, Qt::Key_C, "c", "C"},
    {KEY_V, Qt::Key_V, "v", "V"},
    {KEY_B, Qt::Key_B, "b", "B"},
    {KEY_N, Qt::Key_N, "n", "N"},
    {KEY_M, Qt::Key_M, "m", "M"},
    {KEY_COMMA, Qt::Key_Comma, ",", "<"},
    {KEY_DOT, Qt::Key_Period, ".", ">"},
    {KEY_SLASH, Qt::Key_Slash, "/", "?"},
    {KEY_RIGHTSHIFT, Qt::Key_Shift, nullptr, nullptr},
    {KEY_KPASTERISK, Qt::Key_Asterisk, "*", "*"},
    {KEY_LEFTALT, Qt::Key_Alt, nullptr, nullptr},
    {KEY_SPACE, Qt::Key_Space, " ", " "},
    {KEY_CAPSLOCK, Qt::Key_CapsLock, nullptr, nullptr},
    {KEY_F1, Qt::Key_F1, nullptr, nullptr},
    {KEY_F2, Qt::Key_F2, nullptr, nullptr},
    {KEY_F3, Qt::Key_F3, nullptr, nullptr},
    {KEY_F4, Qt::Key_F4, nullptr, nullptr},
    {KEY_F5, Qt::Key_F5, nullptr, nullptr},
    {KEY_F6, Qt::Key_F6, nullptr, nullptr},
    {KEY_F7, Qt::Key_F7, nullptr, nullptr},
    {KEY_F8, Qt::Key_F8, nullptr, nullptr},
    {KEY_F9, Qt::Key_F9, nullptr, nullptr},
    {KEY_F10, Qt::Key_F10, nullptr, nullptr},
    {KEY_NUMLOCK, Qt::Key_NumLock, nullptr, nullptr},
    {KEY_SCROLLLOCK, Qt::Key_ScrollLock, nullptr, nullptr},
    {KEY_KP7, Qt::Key_7, "7", "7"},
    {KEY_KP8, Qt::Key_8, "8", "8"},
    {KEY_KP9, Qt::Key_9, "9", "9"},
    {KEY_KPMINUS, Qt::Key_Minus, "-", "-"},
    {KEY_KP4, Qt::Key_4, "4", "4"},
    {KEY_KP5, Qt::Key_5, "5", "5"},
    {KEY_KP6, Qt::Key_6, "6", "6"},
    {KEY_KPPLUS, Qt::Key_Plus, "+", "+"},
    {KEY_KP1, Qt::Key_1, "1", "1"},
    {KEY_KP2, Qt::Key_2, "2", "2"},
    {KEY_KP3, Qt::Key_3, "3", "3"},
    {KEY_KP0, Qt::Key_0, "0", "0"},
    {KEY_KPDOT, Qt::Key_Period, ".", "."},
    {KEY_F11, Qt::Key_F11, nullptr, nullptr},
    {KEY_F12, Qt::Key_F12, nullptr, nullptr},
    {KEY_KPENTER, Qt::Key_Enter, nullptr, nullptr},
    {KEY_RIGHTCTRL, Qt::Key_Control, nullptr, nullptr},
    {KEY_KPSLASH, Qt::Key_Slash, "/", "/"},
    {KEY_SYSRQ, Qt::Key_Print, nullptr, nullptr},
    {KEY_RIGHTALT, Qt::Key_Alt, nullptr, nullptr},
    {KEY_HOME, Qt::Key_Home, nullptr, nullptr},
    {KEY_UP, Qt::Key_Up, nullptr, nullptr},
    {KEY_PAGEUP, Qt::Key_PageUp, nullptr, nullptr},
    {KEY_LEFT, Qt::Key_Left, nullptr, nullptr},
    {KEY_RIGHT, Qt::Key_Right, nullptr, nullptr},
    {KEY_END, Qt::Key_End, nullptr, nullptr},
    {KEY_DOWN, Qt::Key_Down, nullptr, nullptr},
    {KEY_PAGEDOWN, Qt::Key_PageDown, nullptr, nullptr},
    {KEY_INSERT, Qt::Key_Insert, nullptr, nullptr},
    {KEY_DELETE, Qt::Key_Delete, nullptr, nullptr},
    {KEY_PAUSE, Qt::Key_Pause, nullptr, nullptr},
    {KEY_LEFTMETA, Qt::Key_Meta, nullptr, nullptr},
    {KEY_RIGHTMETA, Qt::Key_Meta, nullptr, nullptr},
    {KEY_COMPOSE, Qt::Key_Menu, nullptr, nullptr},
    {KEY_F13, Qt::Key_F13, nullptr, nullptr},
    {KEY_F14, Qt::Key_F14, nullptr, nullptr},
    {KEY_F15, Qt::Key_F15, nullptr, nullptr},
    {KEY_F16, Qt::Key_F16, nullptr, nullptr},
    {KEY_F17, Qt::Key_F17, nullptr, nullptr},
    {KEY_F18, Qt::Key_F18, nullptr, nullptr},
    {KEY_F19, Qt::Key_F19, nullptr, nullptr},
    {KEY_F20, Qt::Key_F20, nullptr, nullptr},
    {KEY_F21, Qt::Key_F21, nullptr, nullptr},
    {KEY_F22, Qt::Key_F22, nullptr, nullptr},
    {KEY_F23, Qt::Key_F23, nullptr, nullptr},
    {KEY_F24, Qt::Key_F24, nullptr, nullptr},
};

const Entry *find(int code)
{
    for (const Entry &e : kEntries) {
        if (e.code == code)
            return &e;
    }
    return nullptr;
}

}

namespace EvdevKeymap {

int qtKey(int evdevCode)
{
    const Entry *e = find(evdevCode);
    return e ? e->qtKey : 0;
}

Qt::KeyboardModifier modifierFor(int evdevCode)
{
    switch (evdevCode) {
    case KEY_LEFTSHIFT:
    case KEY_RIGHTSHIFT:
        return Qt::ShiftModifier;
    case KEY_LEFTCTRL:
    case KEY_RIGHTCTRL:
        return Qt::ControlModifier;
    case KEY_LEFTALT:
    case KEY_RIGHTALT:
        return Qt::AltModifier;
    case KEY_LEFTMETA:
    case KEY_RIGHTMETA:
        return Qt::MetaModifier;
    default:
        return Qt::NoModifier;
    }
}

QString usText(int evdevCode, bool shift)
{
    const Entry *e = find(evdevCode);
    const char *text = e ? (shift ? e->shifted : e->plain) : nullptr;
    return text ? QString::fromLatin1(text) : QString();
}

int mouseButton(int evdevCode)
{
    switch (evdevCode) {
    case BTN_LEFT:
        return Qt::LeftButton;
    case BTN_RIGHT:
        return Qt::RightButton;
    case BTN_MIDDLE:
        return Qt::MiddleButton;
    default:
        return 0;
    }
}

}
