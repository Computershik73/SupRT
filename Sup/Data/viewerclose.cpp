#include "Data/viewerclose.h"

#include <cmath>

namespace sup { namespace data {

bool viewerShouldClose(double dy, double height, double velocity)
{
    if (height <= 0) return false;
    if (std::fabs(dy) > 0.18 * height) return true;
    return std::fabs(velocity) > 0.8 && (dy == 0 || (dy > 0) == (velocity > 0));
}

double viewerDragScale(double dy, double height)
{
    if (height <= 0) return 1;
    const double s = 1 - std::fabs(dy) / height * 0.5;
    return s < 0.5 ? 0.5 : s;
}

namespace {

double clampTo(double v, double lo, double hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

}

ViewerView viewerPinch(ViewerView v, double scale, double fromX, double fromY, double toX, double toY,
    double w, double h, double pageW, double pageH)
{
    const double from = v.zoom > 0 ? v.zoom : 1;
    ViewerView n;
    n.zoom = clampTo(from * scale, 1, kViewerMaxZoom);
    const double r = n.zoom / from;
    const double mostX = (w * n.zoom - pageW) / 2, mostY = (h * n.zoom - pageH) / 2;
    n.x = mostX > 0 ? clampTo(toX - (fromX - v.x) * r, -mostX, mostX) : 0;
    n.y = mostY > 0 ? clampTo(toY - (fromY - v.y) * r, -mostY, mostY) : 0;
    return n;
}

}} // namespace sup::data
