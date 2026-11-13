//
// BarRoom.h
// Keeps every page where it stays as app bars come and go.
//
// The phone lays the window out in the visible bounds: below the status bar,
// above the navigation bar and above an opaque app bar. A page with a bar and
// one without had windows of different heights, so a page arriving was laid out
// in the old room and jumped when the bar went or came.
//
// Laying the window out whole (UseCoreWindow) kept the window still but left
// every bit of the phone's chrome to the app, and the app missed some: the wizard
// went under the on-screen navigation bar (bottom, or a side in landscape), the
// chat's box under the keyboard, the message menu (a system MenuFlyout, placed
// in the window) under the app bar. So the phone keeps its own layout, and a
// page only makes up for a bar that has not caught up with it yet: it is laid
// out as if the window had the room it will have with the page's own bar - a
// bottom margin of the bar's height arriving where the old page had none, a
// negative one (it reaches under the leaving bar) the other way - and the
// margin goes as the window takes the bar's height off or gives it back. A bar
// shown or hidden on a page that stays (ChatInfoPage's) gets the same: the
// page does not move, the bar lies over it.
//
// The bar's height is the phone's: learnt from the window's first resize by one
// while a page waits for its bar, and kept in the settings. Portrait only: in
// landscape the bar stands at a side, and the page just takes what it is given.
//
// UI thread only.
//

#pragma once

namespace Sup
{
	namespace Controls
	{
		class BarRoom
		{
		public:
			// Every page the frame shows from now on.
			static void Watch(Windows::UI::Xaml::Controls::Frame^ frame);
			// The bottom room this page keeps beyond the window's (negative: it
			// reaches below the window's bottom).
			static double Of(Windows::UI::Xaml::Controls::Page^ page);
		};
	}
}
