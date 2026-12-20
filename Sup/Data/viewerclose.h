#pragma once

// The media viewer (Pages/ChatMediaPage) closes by a gesture, as the modern
// Metro spec §6.5 asks: a picture at 100 % dragged up or down follows the
// finger, shrinking, and goes back to its bubble once let go far enough or
// flicked. No pinch closes it (2026-12-20): zoom under 1 made the picture
// slide to a corner and jump back (ChatMediaPage.xaml.h). The numbers (plan M4, decision 8)
// live here so the host tests pin them - the page only feeds it the drag.
//
// Plain C++11, no WinRT.

namespace sup { namespace data {

// dy: the drag so far, DIP (down positive); height: the page's; velocity:
// DIP per ms at the release. True past 18 % of the height, or flicked faster
// than 0.8 DIP/ms the way it was dragged.
bool viewerShouldClose(double dy, double height, double velocity);
// The picture's scale while dragged: 1 at rest, half the drag's share of the
// height less, never under 0.5.
double viewerDragScale(double dy, double height);
// Zoomed past 1.5x the viewer no longer turns to a neighbour at the picture's
// edge: the finger only pans (the author's word, 2026-12-20). Up to it, a pan
// that reaches the edge goes on into the swipe, as in Photos.
bool viewerTurnsPages(double zoom);

}} // namespace sup::data
