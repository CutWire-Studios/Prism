#include "core/platform/capture/CaptureCoords.h"

#include <algorithm>

namespace CaptureCoords {

FramePoint screenToFrame(const QPointF &screen, const CaptureGeometry &geometry)
{
    FramePoint out;
    if (!geometry.isValid())
        return out;
    const QRectF &r = geometry.screenRect;
    out.x = std::clamp((screen.x() - r.left()) / r.width(), 0.0, 1.0);
    out.y = std::clamp((screen.y() - r.top()) / r.height(), 0.0, 1.0);
    out.px = std::clamp(int(out.x * geometry.framePx.width()), 0, geometry.framePx.width() - 1);
    out.py = std::clamp(int(out.y * geometry.framePx.height()), 0, geometry.framePx.height() - 1);
    return out;
}

QPointF cocoaToTopLeft(const QPointF &cocoa, double primaryHeight)
{
    return {cocoa.x(), primaryHeight - cocoa.y()};
}

}
