#include "core/platform/capture/CaptureCoords.h"
#include "core/platform/capture/InputKeymaps.h"

#include <QtTest>

class InputKeymapsTest : public QObject {
    Q_OBJECT

private slots:
    void windowsLettersDigitsAndFunctionKeys()
    {
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0x41), int(Qt::Key_A));
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0x5A), int(Qt::Key_Z));
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0x30), int(Qt::Key_0));
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0x39), int(Qt::Key_9));
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0x60), int(Qt::Key_0));
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0x69), int(Qt::Key_9));
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0x70), int(Qt::Key_F1));
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0x7B), int(Qt::Key_F12));
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0x87), int(Qt::Key_F24));
    }

    void windowsNavigationAndPunctuation()
    {
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0x0D), int(Qt::Key_Return));
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0x0D, true), int(Qt::Key_Enter));
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0x1B), int(Qt::Key_Escape));
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0x25), int(Qt::Key_Left));
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0x22), int(Qt::Key_PageDown));
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0xBA), int(Qt::Key_Semicolon));
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0xC0), int(Qt::Key_QuoteLeft));
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0xDE), int(Qt::Key_Apostrophe));
    }

    void windowsUnmappedIsZero()
    {
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0), 0);
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0xFF), 0);
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0x07), 0);
    }

    void windowsModifiers()
    {
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0xA0), int(Qt::Key_Shift));
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0xA3), int(Qt::Key_Control));
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0xA4), int(Qt::Key_Alt));
        QCOMPARE(InputKeymaps::qtKeyFromVirtualKey(0x5B), int(Qt::Key_Meta));
        QCOMPARE(InputKeymaps::modifierForVirtualKey(0xA1), Qt::ShiftModifier);
        QCOMPARE(InputKeymaps::modifierForVirtualKey(0xA2), Qt::ControlModifier);
        QCOMPARE(InputKeymaps::modifierForVirtualKey(0xA5), Qt::AltModifier);
        QCOMPARE(InputKeymaps::modifierForVirtualKey(0x5C), Qt::MetaModifier);
        QCOMPARE(InputKeymaps::modifierForVirtualKey(0x41), Qt::NoModifier);
    }

    void macLettersAndDigits()
    {
        QCOMPARE(InputKeymaps::qtKeyFromMacKeyCode(0x00), int(Qt::Key_A));
        QCOMPARE(InputKeymaps::qtKeyFromMacKeyCode(0x06), int(Qt::Key_Z));
        QCOMPARE(InputKeymaps::qtKeyFromMacKeyCode(0x12), int(Qt::Key_1));
        QCOMPARE(InputKeymaps::qtKeyFromMacKeyCode(0x1D), int(Qt::Key_0));
        QCOMPARE(InputKeymaps::qtKeyFromMacKeyCode(0x5C), int(Qt::Key_9));
    }

    void macFunctionAndNavigationKeys()
    {
        QCOMPARE(InputKeymaps::qtKeyFromMacKeyCode(0x7A), int(Qt::Key_F1));
        QCOMPARE(InputKeymaps::qtKeyFromMacKeyCode(0x6F), int(Qt::Key_F12));
        QCOMPARE(InputKeymaps::qtKeyFromMacKeyCode(0x24), int(Qt::Key_Return));
        QCOMPARE(InputKeymaps::qtKeyFromMacKeyCode(0x4C), int(Qt::Key_Enter));
        QCOMPARE(InputKeymaps::qtKeyFromMacKeyCode(0x33), int(Qt::Key_Backspace));
        QCOMPARE(InputKeymaps::qtKeyFromMacKeyCode(0x75), int(Qt::Key_Delete));
        QCOMPARE(InputKeymaps::qtKeyFromMacKeyCode(0x7B), int(Qt::Key_Left));
        QCOMPARE(InputKeymaps::qtKeyFromMacKeyCode(0x7E), int(Qt::Key_Up));
        QCOMPARE(InputKeymaps::qtKeyFromMacKeyCode(0x79), int(Qt::Key_PageDown));
    }

    void macUnmappedIsZero()
    {
        QCOMPARE(InputKeymaps::qtKeyFromMacKeyCode(0x34), 0);
        QCOMPARE(InputKeymaps::qtKeyFromMacKeyCode(0xFF), 0);
    }

    void macModifiers()
    {
        QCOMPARE(InputKeymaps::qtKeyFromMacKeyCode(0x38), int(Qt::Key_Shift));
        QCOMPARE(InputKeymaps::qtKeyFromMacKeyCode(0x37), int(Qt::Key_Meta));
        QCOMPARE(InputKeymaps::modifierForMacKeyCode(0x3C), Qt::ShiftModifier);
        QCOMPARE(InputKeymaps::modifierForMacKeyCode(0x3E), Qt::ControlModifier);
        QCOMPARE(InputKeymaps::modifierForMacKeyCode(0x3D), Qt::AltModifier);
        QCOMPARE(InputKeymaps::modifierForMacKeyCode(0x36), Qt::MetaModifier);
        QCOMPARE(InputKeymaps::modifierForMacKeyCode(0x39), Qt::NoModifier);
        QCOMPARE(InputKeymaps::modifierForMacKeyCode(0x00), Qt::NoModifier);
    }

    void windowsScreenToFrame()
    {
        const CaptureGeometry g{QRectF(1920, 0, 2560, 1440), QSize(2560, 1440)};
        const FramePoint p = CaptureCoords::screenToFrame(QPointF(1920 + 640, 360), g);
        QCOMPARE(p.px, 640);
        QCOMPARE(p.py, 360);
        QCOMPARE(p.x, 0.25);
        QCOMPARE(p.y, 0.25);
    }

    void windowCaptureScalesToFrameSize()
    {
        const CaptureGeometry g{QRectF(100, 200, 800, 600), QSize(1600, 1200)};
        const FramePoint p = CaptureCoords::screenToFrame(QPointF(500, 500), g);
        QCOMPARE(p.px, 800);
        QCOMPARE(p.py, 600);
        QCOMPARE(p.x, 0.5);
        QCOMPARE(p.y, 0.5);
    }

    void pointsOutsideAreClamped()
    {
        const CaptureGeometry g{QRectF(0, 0, 100, 50), QSize(200, 100)};
        const FramePoint a = CaptureCoords::screenToFrame(QPointF(-30, -5), g);
        QCOMPARE(a.px, 0);
        QCOMPARE(a.py, 0);
        const FramePoint b = CaptureCoords::screenToFrame(QPointF(500, 500), g);
        QCOMPARE(b.px, 199);
        QCOMPARE(b.py, 99);
        QCOMPARE(b.x, 1.0);
    }

    void invalidGeometryGivesOrigin()
    {
        const FramePoint p = CaptureCoords::screenToFrame(QPointF(10, 10), CaptureGeometry{});
        QCOMPARE(p.px, 0);
        QCOMPARE(p.x, 0.0);
    }

    void cocoaToFrame()
    {
        // Primary 1440x900 points, frame is the 2x pixel display. A cursor 100 points from the left
        // and 100 points above the bottom edge sits 800 points below the top.
        const CaptureGeometry g{QRectF(0, 0, 1440, 900), QSize(2880, 1800)};
        const QPointF topLeft = CaptureCoords::cocoaToTopLeft(QPointF(100, 100), 900);
        QCOMPARE(topLeft, QPointF(100, 800));
        const FramePoint p = CaptureCoords::screenToFrame(topLeft, g);
        QCOMPARE(p.px, 200);
        QCOMPARE(p.py, 1600);
    }

    void cocoaSecondaryDisplayAbovePrimary()
    {
        // A display above the primary has Cocoa y beyond the primary height, i.e. a negative
        // top-left y. Its rect in CoreGraphics space starts at y = -1080.
        const CaptureGeometry g{QRectF(0, -1080, 1920, 1080), QSize(1920, 1080)};
        const QPointF topLeft = CaptureCoords::cocoaToTopLeft(QPointF(960, 900 + 540), 900);
        QCOMPARE(topLeft, QPointF(960, -540));
        const FramePoint p = CaptureCoords::screenToFrame(topLeft, g);
        QCOMPARE(p.px, 960);
        QCOMPARE(p.py, 540);
    }
};

QTEST_APPLESS_MAIN(InputKeymapsTest)
#include "test_input_keymaps.moc"
