#pragma once

// WhatsApp's size on any screen (spec §8.2). WhatsApp 2.18 is a Silverlight
// app: it lays every page out on a 480-unit-wide screen, and on a larger
// phone its ZoomBox (ResolutionHelper.ZoomMultiplier) shrinks the page so
// more fits - by 0.93 from a 4.4" diagonal, by 0.78 from 5.4". Pages ported
// from it keep its numbers (row 68, name 32, margins 24) inside WaZoomBox,
// which scales them so one of its units is as large on screen as it was in
// WhatsApp. These are the two numbers that takes.
//
// Plain C++11, no WinRT.

namespace sup { namespace data {

// ResolutionHelper.Plateau -> ZoomMultiplier: the screen's diagonal squared
// in inches > 29.5 -> 0.78, > 19.5 -> 0.93, else 1. No DPI known (dpi <= 0):
// by resolution, WVGA (480 wide) 1, anything larger 0.93.
double waZoomMultiplier(double widthPx, double heightPx, double dpi);

// View pixels per WhatsApp unit on a screen viewWidth view pixels wide: the
// page is 480 / multiplier units wide and fills the width.
double waScale(double viewWidth, double zoomMultiplier);

}} // namespace sup::data
