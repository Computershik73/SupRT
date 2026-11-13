//
// BarRoom.cpp
//

#include "pch.h"
#include "Controls\BarRoom.h"
#include "Services\AppHost.h"

#include <cmath>

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	WeakReference g_page;      // the page on screen
	bool g_pageBar = false;    // it showed a bar when it came: the room it is laid out for
	bool g_windowBar = false;  // the window has a bar's height taken off now
	Size g_window;             // the frame's size last seen: the window's room

	// An app bar is a few dozen DIPs; the status bar less, a keyboard more.
	bool BarLike(double h)
	{
		return h > 40 && h < 120;
	}

	bool ShowsBar(Page^ page)
	{
		auto bar = dynamic_cast<CommandBar^>(page->BottomAppBar);
		return bar != nullptr && bar->Visibility == Visibility::Visible;
	}

	void Fit()
	{
		Page^ page = g_page.Resolve<Page>();
		if (page == nullptr)
		{
			return;
		}
		const double bar = Sup::Services::AppHost::Current().Settings().BarHeight();
		const bool portrait = g_window.Height > g_window.Width;
		page->Margin = Thickness(0, 0, 0, portrait ? (g_pageBar ? bar : 0) - (g_windowBar ? bar : 0) : 0);
	}

	void Resized(Size size)
	{
		const double dh = size.Height - g_window.Height;
		const bool turned = size.Width != g_window.Width;
		g_window = size;
		Page^ page = g_page.Resolve<Page>();
		const bool shows = page != nullptr && ShowsBar(page);
		Sup::Services::Settings &settings = Sup::Services::AppHost::Current().Settings();
		const double bar = settings.BarHeight();
		if (turned || size.Height < size.Width)
		{
			// A new layout anyway: the page takes the room as it is.
			g_windowBar = shows;
			g_pageBar = shows;
		}
		else if (bar > 0 && std::fabs(std::fabs(dh) - bar) < 1)
		{
			g_windowBar = dh < 0;
		}
		else if (BarLike(std::fabs(dh)) && g_windowBar != shows && (dh < 0) == shows)
		{
			settings.SetBarHeight(std::fabs(dh));
			g_windowBar = shows;
		}
		Fit();
	}
}

void BarRoom::Watch(Frame^ frame)
{
	// The frame's own size, not the window's: SizeChanged comes in the layout
	// pass, so the margin changes before the frame is drawn at its new size.
	frame->SizeChanged += ref new SizeChangedEventHandler([](Object^, SizeChangedEventArgs^ e)
	{
		Resized(e->NewSize);
	});
	frame->Navigated += ref new NavigatedEventHandler([](Object^, NavigationEventArgs^ e)
	{
		if (auto page = dynamic_cast<Page^>(e->Content))
		{
			g_page = WeakReference(page);
			g_pageBar = ShowsBar(page);
			Fit();
		}
	});
}

double BarRoom::Of(Page^ page)
{
	return page != nullptr ? page->Margin.Bottom : 0;
}
