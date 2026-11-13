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
// top margin of the status bar's height, a bottom margin of its app bar's
// height while it shows one - set as it arrives, before its first layout. The
// bars lie over the margins. Not the top for a page that sees to it itself
// (ownTop): one that hides the status bar, and one whose top is the phone's
// Pivot - which in this mode keeps the status bar's room by itself (the main
// page stood a status bar lower with both, while the chat page's title stood
// where it should).
//
// The heights are the phone's, learnt from the visible bounds whenever they
// change (the status bar or an app bar shows) and kept in the settings; until
// they are known, the visible bounds of the moment. A bar shown or hidden on a
// page that stays (ChatInfoPage's) lies over the page: the page does not move.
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
			// The bottom room this page keeps for its bar (0: none).
			static double Of(Windows::UI::Xaml::Controls::Page^ page);
		};
	}
}
