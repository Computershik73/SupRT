//
// BarRoom.h
// Keeps every page where it stays as app bars come and go between pages.
//
// The phone draws a page's CommandBar itself, and while the bar is opaque it
// takes the bar's height off the window: going from a page with a bar to one
// without (or back), the new page was laid out in the old room first and then
// jumped when the bar went or came. A bar that is not quite opaque (alpha 254
// of the chrome colour: no eye sees it) lies over the page instead, and the
// window never changes - so the room for the bar is the page's own: a bottom
// margin of the bar's height, set as the page arrives, before its first layout.
//
// The bar's height is the phone's: measured once (window bottom less the
// visible bounds' while an opaque bar shows, the first time a page with a bar
// comes - that page still gets the phone's way) and kept in the settings.
//
// A bar shown or hidden on a page that stays (ChatInfoPage's) lies over the
// page and leaves its margin as it was: the page does not move.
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
			// The bottom room this page keeps for its bar (0: none).
			static double Of(Windows::UI::Xaml::Controls::Page^ page);
		};
	}
}
