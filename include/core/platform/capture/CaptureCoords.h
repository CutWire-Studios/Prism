#pragma once

#include <QPointF>
#include <QRectF>
#include <QSize>

/// Where the captured frame sits on the desktop: `screenRect` in the same space as the OS reports
/// pointer positions (physical pixels on Windows, top-left-origin points on macOS) and `framePx`
/// the size of the frames the backend delivers.
struct CaptureGeometry {
    QRectF screenRect;
    QSize  framePx;

    bool isValid() const { return !screenRect.isEmpty() && !framePx.isEmpty(); }
};

struct FramePoint {
    int    px = 0;
    int    py = 0;
    double x = 0;   // normalized 0..1
    double y = 0;
};

namespace CaptureCoords {

/// Maps a desktop point into the captured frame and clamps it to the frame. A window moved or
/// resized after the frame size was fixed still maps linearly over its current rect.
FramePoint screenToFrame(const QPointF &screen, const CaptureGeometry &geometry);

/// Cocoa global coordinates have the origin at the bottom left of the primary display; CoreGraphics
/// and ScreenCaptureKit use the top left. `primaryHeight` is the primary display's height in points.
QPointF cocoaToTopLeft(const QPointF &cocoa, double primaryHeight);

}
