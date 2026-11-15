#include "core/platform/capture/EvdevKeymap.h"

#include <QtTest>
#include <linux/input-event-codes.h>

class EvdevKeymapTest : public QObject {
    Q_OBJECT

private slots:
    void lettersAndDigits() {
        QCOMPARE(EvdevKeymap::qtKey(KEY_A), int(Qt::Key_A));
        QCOMPARE(EvdevKeymap::qtKey(KEY_Z), int(Qt::Key_Z));
        QCOMPARE(EvdevKeymap::qtKey(KEY_1), int(Qt::Key_1));
        QCOMPARE(EvdevKeymap::qtKey(KEY_0), int(Qt::Key_0));
        QCOMPARE(EvdevKeymap::qtKey(KEY_KP5), int(Qt::Key_5));
    }

    void functionAndNavigationKeys() {
        QCOMPARE(EvdevKeymap::qtKey(KEY_F1), int(Qt::Key_F1));
        QCOMPARE(EvdevKeymap::qtKey(KEY_F12), int(Qt::Key_F12));
        QCOMPARE(EvdevKeymap::qtKey(KEY_F24), int(Qt::Key_F24));
        QCOMPARE(EvdevKeymap::qtKey(KEY_ENTER), int(Qt::Key_Return));
        QCOMPARE(EvdevKeymap::qtKey(KEY_ESC), int(Qt::Key_Escape));
        QCOMPARE(EvdevKeymap::qtKey(KEY_LEFT), int(Qt::Key_Left));
        QCOMPARE(EvdevKeymap::qtKey(KEY_PAGEDOWN), int(Qt::Key_PageDown));
    }

    void unmappedKeysAreZero() {
        QCOMPARE(EvdevKeymap::qtKey(KEY_POWER), 0);
        QCOMPARE(EvdevKeymap::qtKey(0), 0);
        QCOMPARE(EvdevKeymap::qtKey(-1), 0);
    }

    void modifiers() {
        QCOMPARE(EvdevKeymap::qtKey(KEY_LEFTSHIFT), int(Qt::Key_Shift));
        QCOMPARE(EvdevKeymap::qtKey(KEY_RIGHTCTRL), int(Qt::Key_Control));
        QCOMPARE(EvdevKeymap::modifierFor(KEY_LEFTSHIFT), Qt::ShiftModifier);
        QCOMPARE(EvdevKeymap::modifierFor(KEY_RIGHTSHIFT), Qt::ShiftModifier);
        QCOMPARE(EvdevKeymap::modifierFor(KEY_RIGHTCTRL), Qt::ControlModifier);
        QCOMPARE(EvdevKeymap::modifierFor(KEY_LEFTALT), Qt::AltModifier);
        QCOMPARE(EvdevKeymap::modifierFor(KEY_RIGHTMETA), Qt::MetaModifier);
        QCOMPARE(EvdevKeymap::modifierFor(KEY_A), Qt::NoModifier);
    }

    void usText() {
        QCOMPARE(EvdevKeymap::usText(KEY_A, false), QStringLiteral("a"));
        QCOMPARE(EvdevKeymap::usText(KEY_A, true), QStringLiteral("A"));
        QCOMPARE(EvdevKeymap::usText(KEY_1, true), QStringLiteral("!"));
        QCOMPARE(EvdevKeymap::usText(KEY_SEMICOLON, true), QStringLiteral(":"));
        QCOMPARE(EvdevKeymap::usText(KEY_SPACE, false), QStringLiteral(" "));
        QVERIFY(EvdevKeymap::usText(KEY_ENTER, false).isEmpty());
        QVERIFY(EvdevKeymap::usText(KEY_F5, true).isEmpty());
        QVERIFY(EvdevKeymap::usText(KEY_LEFTSHIFT, false).isEmpty());
    }

    void mouseButtons() {
        QCOMPARE(EvdevKeymap::mouseButton(BTN_LEFT), int(Qt::LeftButton));
        QCOMPARE(EvdevKeymap::mouseButton(BTN_RIGHT), int(Qt::RightButton));
        QCOMPARE(EvdevKeymap::mouseButton(BTN_MIDDLE), int(Qt::MiddleButton));
        QCOMPARE(EvdevKeymap::mouseButton(BTN_SIDE), 0);
        QCOMPARE(EvdevKeymap::mouseButton(KEY_A), 0);
    }
};

QTEST_APPLESS_MAIN(EvdevKeymapTest)
#include "test_evdev_keymap.moc"
