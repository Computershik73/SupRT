#include "Data/selfwindow.h"

#include <cmath>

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

namespace {

const double kNear = 0.5;  // px: there

// A speed is kept only toward a place still away; then the spring is stiff
// enough (omega >= v / d) for x(t) = to + (x0 + (v + omega x0) t) e^(-omega t)
// never to cross to.
double kept(double from, double to, double v, double *omega)
{
    const double d = to - from;
    if (d > -kNear && d < kNear)
    {
        return 0;
    }
    if (v * d > 0 && v / d > *omega)
    {
        *omega = v / d;
    }
    return v;
}

double at(double from, double to, double v, double omega, double t)
{
    const double x0 = from - to;
    return to + (x0 + (v + omega * x0) * t) * std::exp(-omega * t);
}

} // namespace

SelfGlide selfGlide(double fromX, double fromY, double toX, double toY, double vx, double vy, double omega)
{
    SelfGlide g = { fromX, fromY, toX, toY, 0, 0, omega };
    g.vx = kept(fromX, toX, vx, &g.omega);
    g.vy = kept(fromY, toY, vy, &g.omega);
    return g;
}

void selfGlideAt(const SelfGlide &g, double t, double *x, double *y)
{
    *x = at(g.fromX, g.toX, g.vx, g.omega, t);
    *y = at(g.fromY, g.toY, g.vy, g.omega, t);
}

double selfGlideEnd(const SelfGlide &g)
{
    double t = 0;
    for (; t < 3000; t += 1)
    {
        double x = 0, y = 0;
        selfGlideAt(g, t, &x, &y);
        if (std::fabs(x - g.toX) < kNear && std::fabs(y - g.toY) < kNear)
        {
            break;
        }
    }
    return t;
}

}} // namespace sup::data
