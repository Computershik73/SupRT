#include "Data/tilemath.h"

#include <cmath>

namespace sup { namespace data {

namespace {
const double kPi = 3.14159265358979323846;
const double kMaxLat = 85.05112878;  // where the square map ends
}

double tileX(double lon, int zoom)
{
    return (lon + 180.0) / 360.0 * (1 << zoom);
}

double tileY(double lat, int zoom)
{
    if (lat > kMaxLat) lat = kMaxLat;
    if (lat < -kMaxLat) lat = -kMaxLat;
    const double rad = lat * kPi / 180.0;
    return (1.0 - std::log(std::tan(rad) + 1.0 / std::cos(rad)) / kPi) / 2.0 * (1 << zoom);
}

double tileLon(double x, int zoom)
{
    return x / (1 << zoom) * 360.0 - 180.0;
}

double tileLat(double y, int zoom)
{
    const double n = kPi - 2.0 * kPi * y / (1 << zoom);
    return 180.0 / kPi * std::atan(0.5 * (std::exp(n) - std::exp(-n)));
}

int wrapTile(int x, int zoom)
{
    const int n = 1 << zoom;
    return ((x % n) + n) % n;
}

}} // namespace sup::data
