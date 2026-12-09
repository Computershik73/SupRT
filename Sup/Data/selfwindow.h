#pragma once

// Where our own camera's window stands over a video call (M5 spec §5). The
// user moves it anywhere, but it never rests in the middle: let go, it is
// pulled to the nearest side of its room and stays where it was along it;
// near two sides it goes into their corner. The room is the page less the
// margins, and less the row of tiles while that shows: the window never
// covers the controls, and one held to the bottom moves with them. Pure
// arithmetic, so the rules are host-tested (tst_data) apart from XAML.
//
// Plain C++11, no WinRT.

namespace sup { namespace data {

// The places the window's top-left corner may take.
struct SelfRoom { double left, top, right, bottom; };

// controlsTop < 0: the controls are hidden.
SelfRoom selfRoom(double pageW, double pageH, double winW, double winH,
                  double margin, double top, double controlsTop, double gap);

// Per axis: 0 held to the near side (left / top), 1 to the far one (right /
// bottom), -1 free.
struct SelfStick { int x; int y; };

// Where a window let go at (x, y) is pulled.
SelfStick selfStick(double x, double y, const SelfRoom &r, double magnet);

// Where a window held by s stands in r; a free axis keeps its place, inside r.
void selfPlace(const SelfStick &s, double x, double y, const SelfRoom &r, double *outX, double *outY);

// The first place: the bottom right corner.
SelfStick selfStart();

// How the window gets to its place: it goes on at the speed it was let go
// with (px per ms) and slows to a stop there, never past it - no bounce (the
// user, 2026-11-23: the eased drop from a standstill felt like a jump; like
// Telegram's). A critically damped spring per axis with one stiffness, made
// stiffer for a hard throw so neither axis passes its place; a speed into a
// side it already holds is dropped. speed 0: it eases out of rest.
struct SelfGlide { double fromX, fromY, toX, toY, vx, vy, omega; };

// omega: the spring's stiffness per ms for a throw of no speed.
SelfGlide selfGlide(double fromX, double fromY, double toX, double toY, double vx, double vy, double omega);

// Where the window is t ms after it was let go.
void selfGlideAt(const SelfGlide &g, double t, double *x, double *y);

// When it is within half a pixel of its place on both axes, in ms.
double selfGlideEnd(const SelfGlide &g);

}} // namespace sup::data
