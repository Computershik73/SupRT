#include "Data/selfwindow.h"

namespace sup { namespace data {

namespace {

double clamp(double v, double lo, double hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

double nearer(double a, double b)
{
    return a < b ? a : b;
}

} // namespace

SelfRoom selfRoom(double pageW, double pageH, double winW, double winH,
                  double margin, double top, double controlsTop, double gap)
{
    SelfRoom r;
    r.left = margin;
    r.top = top;
    r.right = pageW - margin - winW;
    r.bottom = (controlsTop < 0 ? pageH - margin : controlsTop - gap) - winH;
    return r;
}

SelfStick selfStick(double x, double y, const SelfRoom &r, double magnet)
{
    // The nearest side always pulls; the other axis only within the magnet.
    const double ex = nearer(x - r.left, r.right - x);
    const double ey = nearer(y - r.top, r.bottom - y);
    const int nearX = x - r.left <= r.right - x ? 0 : 1;
    const int nearY = y - r.top <= r.bottom - y ? 0 : 1;
    SelfStick s;
    s.x = ex <= ey || ex < magnet ? nearX : -1;
    s.y = ey < ex || ey < magnet ? nearY : -1;
    return s;
}

void selfPlace(const SelfStick &s, double x, double y, const SelfRoom &r, double *outX, double *outY)
{
    *outX = s.x == 0 ? r.left : (s.x == 1 ? r.right : clamp(x, r.left, r.right));
    *outY = s.y == 0 ? r.top : (s.y == 1 ? r.bottom : clamp(y, r.top, r.bottom));
}

SelfStick selfStart()
{
    SelfStick s = { 1, 1 };
    return s;
}

}} // namespace sup::data
