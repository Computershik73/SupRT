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

}} // namespace sup::data
