//
// Overlay.h
// Pages that lie over the page they came from instead of replacing it - About,
// the call screen, the media viewer, the map (research 2026-12-08 §11, plan
// 2026-12-08-page-transitions §2.1). Navigated to, such a page used to come
// over a picture of the page it left (App::Seamless), and that broke twice:
// RenderTargetBitmap takes an element's inner bounds, not its layout box, so
// the picture lay a little smaller and higher than the page had stood (the
// chat shrank under the viewer, the main page rose under About); and the quiet
// navigation it needed let the frame's turnstile through - at times on 8.1
// (the transitions are read at the new page's first layout, later than
// Loaded), always on W10M (its core gives any page without transitions one).
// A layer is a Page in the frame's template, over the pages' ContentPresenter
// (App.xaml SupFrameStyle): under it is the live page, where it stands.
//
// A layer is no frame page: its Frame is null, the frame's stack and
// transitions do not know it, and it is not restored after the app was closed
// (the page under is). Its Back is its own: every page's BackPressed handler
// begins "a layer is up: not mine" - the page under stays subscribed, and
// ahead of the layer - and a layer's own handler acts only on top. The page
// under takes no hits while a layer is up, and is not drawn while the layer
// covers it whole (Cover): Opacity 0, not Collapsed, which rebuilds a list's
// containers and loses its scroll. Its app bar is hidden while a layer is up
// (not replaced: a replaced Page.BottomAppBar hides for good on WP8.1,
// MainPage.xaml.h) and shown again after. The frame going to another page puts
// the layers away when every one of them can be (gave `away`: hidden, not taken
// off - the viewer's "forward" opens the picker, and Back from it came to the
// chat with the viewer gone); Back to the page under brings them as they were,
// any other step (the forward done: its chat; a Back past the page) takes them
// off. Any other layer is taken off at once, as before: the call's Gone must
// undo its recede, or the next page shows shrunk.
// Controls/BarRoom gives the top layer its room as it gives a page.
//
// UI thread only.
//

#pragma once

#include <functional>

namespace Sup
{
	namespace Controls
	{
		class Overlay
		{
		public:
			// The frame whose template has the layers (SupFrameStyle).
			static void Watch(Windows::UI::Xaml::Controls::Frame^ frame);
			// layer over everything; gone: once it is taken off (Remove, or the
			// frame going elsewhere for good) - what its OnNavigatedFrom did;
			// away(true / false): put away while the frame shows another page,
			// back over the page under (may be empty).
			static void Push(Windows::UI::Xaml::Controls::Page^ layer, std::function<void()> gone,
				std::function<void(bool)> away = std::function<void(bool)>());
			static void Remove(Windows::UI::Xaml::Controls::Page^ layer);
			// Layers up (not put away).
			static bool Any();
			static Windows::UI::Xaml::Controls::Page^ Top();
			// The pages' ContentPresenter: the page under, as a whole (the call
			// screen recedes it).
			static Windows::UI::Xaml::FrameworkElement^ Pages();
			// The layers cover the page under whole: it is not drawn.
			static void Cover(bool covered);
		};
	}
}
