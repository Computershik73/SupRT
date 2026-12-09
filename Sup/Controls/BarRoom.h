//
// BarRoom.h
// Keeps every page where it stays as app bars and the status bar come and go.
//
// The phone lays the frame out in the "visible bounds": below the status bar
// and above an opaque app bar. A page with a bar and one without had frames of
// different heights, so a page arriving was laid out in the old room and jumped
// when the bar went or came. Made a hair translucent, a bar did not resize the
// frame - but then the phone laid the frame over the whole window, the status
// bar's strip too (Lumia 930, W10M: frame 0,0 415x738, visible from y 25.8):
// the page moved up and down by that strip between pages with and without a bar.
//
// So the window is laid out whole, always (ApplicationViewBoundsMode::
// UseCoreWindow): the frame never changes. Every page keeps its own room - a
// top margin of the status bar's height, a bottom margin of the navigation
// bar's height plus its app bar's while it shows one - set as it arrives,
// before its first layout. The bars lie over the margins. Not the top for a
// page that sees to it itself (ownTop): one that hides the status bar, and
// one whose top is the phone's Pivot - which in this mode keeps the status
// bar's room by itself (the main page stood a status bar lower with both,
// while the chat page's title stood where it should).
//
// What the phone does in this mode (experiments/bounds-probe, the 8.1
// emulator with on-screen buttons, 2026-11-13): the window is the whole
// screen, under the status bar, the app bar and the navigation bar; the
// visible bounds leave all three out and change with each of them, the
// navigation bar too as the user hides and shows it - not with the keyboard,
// which stands above the app bar (the bar stays at the bottom, on the
// navigation bar). XAML's own idea of the bar (its ActualHeight, its place)
// is not the phone's. Before, only the app bar's room was kept, and whatever
// the bounds' bottom said was taken for its height: the wizard lay under the
// navigation bar, and that bar's height came to be kept as the app bar's.
//
// The status bar's and the app bar's heights are the phone's, learnt from the
// visible bounds whenever they change and kept in the settings; until they
// are known, the visible bounds of the moment. The navigation bar's is
// followed live: the page on screen gets its room as it comes and goes. A bar
// shown or hidden on a page that stays lies over the page, which does not
// move - until the page says so (Refit): ChatInfoPage shows its bar once its
// flight is over and then takes the bar's room at its bottom (before, the
// last rows of its list lay under the bar), and gives it back before the
// flight home. A page that wants its bar over its content (the viewer's
// translucent one) shows it after it has arrived and never says.
// A layer (Controls/Overlay) is no page of the frame's, so the frame's
// Navigated never brings it: the layers say so themselves (Track), and the
// page under keeps its margins as they were while they are up.
// The navigation bar hidden, its strip is the system's (a swipe there brings
// it back) and a button in it is clicked but never pressed: pages with
// buttons at their foot keep them above it themselves (HiddenNav).
//
// UI thread only.
//

#pragma once

#include <functional>

namespace Sup
{
	namespace Controls
	{
		class BarRoom
		{
		public:
			// Every page the frame shows from now on; ownTop: the pages that see to
			// the status bar's room themselves.
			static void Watch(Windows::UI::Xaml::Controls::Frame^ frame,
				std::function<bool(Windows::UI::Xaml::Controls::Page^)> ownTop);
			// The bottom room this page keeps for the bars under it (0: none).
			static double Of(Windows::UI::Xaml::Controls::Page^ page);
			// The navigation bar's room now (0: none): all a page that hides the status
			// bar and comes without its bar keeps (the viewer's flight lands by it).
			static double Nav();
			// The hidden navigation bar's strip (its height as last seen up), 0 while it
			// shows or on a phone without one. There the system holds a touch until it
			// knows it is no swipe bringing the bar back: a button in it is clicked but
			// never pressed - no tilt, no fill while held (the phone, 2026-12-09). A page
			// whose buttons stand at its foot keeps them above it (SetupPage, BackgroundPage),
			// its background still to the screen's edge; read it on the page's SizeChanged,
			// which comes as the bar goes or comes (the page's room changes).
			static double HiddenNav();
			// The page on screen showed or hid its bar: its room follows.
			static void Refit(Windows::UI::Xaml::Controls::Page^ page);
			// page is on top now - a layer pushed, or the page under once the
			// last layer went (Controls/Overlay): its room is kept from here on.
			static void Track(Windows::UI::Xaml::Controls::Page^ page);
		};
	}
}
