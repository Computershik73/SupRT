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

// The viewer's zoom is its own (2026-12-20): the platform's ScrollViewer on 8.1
// centred a picture smaller than the page by layout while DirectManipulation
// zoomed about the fingers, and the picture jumped off when it crossed the
// page's size. A view: the zoom (1 to 4) and where the picture's centre stands
// from the page's centre, DIP.
struct ViewerView
{
    double zoom, x, y;
};
const double kViewerMaxZoom = 4;
// The view after a pinch step: scaled by scale (clamped to 1..4) about the
// fingers' centre, which went from (fromX, fromY) to (toX, toY) - both from the
// page's centre - so the picture's point under the fingers stays under them;
// then held inside the picture's edges (w x h at 1x on a pageW x pageH page): no
// black past an edge, a picture smaller than the page centred. A double tap is
// the same with from == to.
ViewerView viewerPinch(ViewerView v, double scale, double fromX, double fromY, double toX, double toY,
    double w, double h, double pageW, double pageH);

}} // namespace sup::data
