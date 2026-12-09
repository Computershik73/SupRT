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

bool viewerPinchCloses(double zoom)
{
    return zoom < 0.9;
}

}} // namespace sup::data
