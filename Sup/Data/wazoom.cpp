#include "Data/wazoom.h"

namespace sup { namespace data {

double waZoomMultiplier(double widthPx, double heightPx, double dpi)
{
    if (dpi <= 0)
        return widthPx > 480 ? 0.93 : 1.0;
    const double w = widthPx / dpi, h = heightPx / dpi;
    const double diagonal2 = w * w + h * h;
    if (diagonal2 > 29.5)
        return 0.78;
    if (diagonal2 > 19.5)
        return 0.93;
    return 1.0;
}

double waScale(double viewWidth, double zoomMultiplier)
{
    return viewWidth * zoomMultiplier / 480;
}

}} // namespace sup::data
