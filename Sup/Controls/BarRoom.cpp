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
using namespace Windows::UI::ViewManagement;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	WeakReference g_page;      // the page on screen
	bool g_ownTop = false;     // it sees to the status bar's room itself
	bool g_pageBar = false;    // it showed a bar when it came: the room it keeps
	double g_nav = 0;          // the navigation bar's height now; 0: none, or hidden
	std::function<bool(Page^)> *g_ownTopOf = nullptr;  // Watch's; never freed: lives as the app

	// The status bar and an app bar are a few dozen DIPs; anything else is none
	// (0) or not chrome.
	bool StatusLike(double h)
	{
		return h > 10 && h < 60;
	}

	bool BarLike(double h)
	{
		return h > 20 && h < 120;
	}

	double VisibleTop()
	{
		return ApplicationView::GetForCurrentView()->VisibleBounds.Y - Window::Current->Bounds.Y;
	}

	double VisibleBottom()
	{
		const Rect window = Window::Current->Bounds, visible = ApplicationView::GetForCurrentView()->VisibleBounds;
		return (window.Y + window.Height) - (visible.Y + visible.Height);
	}

	bool ShowsBar(Page^ page)
	{
		auto bar = dynamic_cast<CommandBar^>(page->BottomAppBar);
		return bar != nullptr && bar->Visibility == Visibility::Visible;
	}

	// What the visible bounds say now. Their bottom is the navigation bar plus
	// the app bar, whichever are up - and the bounds lag behind the page: a bar
	// comes and goes after the page that owns it.
	void Learn()
	{
		Sup::Services::Settings &settings = Sup::Services::AppHost::Current().Settings();
		const double top = VisibleTop(), bottom = VisibleBottom();
		if (StatusLike(top) && top != settings.StatusBarHeight())
		{
			settings.SetStatusBarHeight(top);
		}
		if (bottom < 0 || bottom > 200 || InputPane::GetForCurrentView()->OccludedRect.Height > 0)
		{
			return;  // not chrome: no bounds yet, or a keyboard that may count (8.1's does not)
		}
		Page^ page = g_page.Resolve<Page>();
		const double bar = settings.BarHeight();
		if (page != nullptr && ShowsBar(page))
		{
			if (bar > 0)
			{
				g_nav = bottom >= bar - 0.5 ? bottom - bar : bottom;  // less than a bar: the page's is not up yet
			}
			else if (BarLike(bottom - g_nav))
			{
				settings.SetBarHeight(bottom - g_nav);
			}
		}
		else if (!(bar > 0 && std::fabs(bottom - g_nav - bar) < 0.5))  // else the last page's bar, still up
		{
			g_nav = bottom;
		}
		if (BarLike(g_nav) && g_nav != settings.NavBarHeight())
		{
			settings.SetNavBarHeight(g_nav);  // what HiddenNav keeps once the bar is hidden
		}
	}

	void Fit()
	{
		Page^ page = g_page.Resolve<Page>();
		if (page == nullptr)
		{
			return;
		}
		Sup::Services::Settings &settings = Sup::Services::AppHost::Current().Settings();
		double top = 0;
		if (!g_ownTop)
		{
			top = settings.StatusBarHeight() > 0 ? settings.StatusBarHeight() : (std::max)(0.0, VisibleTop());
		}
		const double bottom = g_nav + (g_pageBar ? settings.BarHeight() : 0);
		const Thickness now = page->Margin;
		if (now.Top != top || now.Bottom != bottom)
		{
			page->Margin = Thickness(0, top, 0, bottom);
		}
	}
}

void BarRoom::Watch(Frame^ frame, std::function<bool(Page^)> ownTop)
{
	ApplicationView^ view = ApplicationView::GetForCurrentView();
	view->SetDesiredBoundsMode(ApplicationViewBoundsMode::UseCoreWindow);
	Learn();  // no page, so no app bar yet: the navigation bar alone
	view->VisibleBoundsChanged += ref new TypedEventHandler<ApplicationView^, Object^>([](ApplicationView^, Object^)
	{
		Learn();
		Fit();
	});
	g_ownTopOf = new std::function<bool(Page^)>(ownTop);
	frame->Navigated += ref new NavigatedEventHandler([](Object^, NavigationEventArgs^ e)
	{
		Track(dynamic_cast<Page^>(e->Content));
	});
}

void BarRoom::Track(Page^ page)
{
	if (page == nullptr)
	{
		return;
	}
	g_page = WeakReference(page);
	g_ownTop = g_ownTopOf != nullptr && *g_ownTopOf && (*g_ownTopOf)(page);
	g_pageBar = ShowsBar(page);
	Learn();
	Fit();
}

void BarRoom::Refit(Page^ page)
{
	if (page != nullptr && page == g_page.Resolve<Page>())
	{
		g_pageBar = ShowsBar(page);
		Fit();
	}
}

double BarRoom::Of(Page^ page)
{
	return page != nullptr ? page->Margin.Bottom : 0;
}

double BarRoom::Nav()
{
	return g_nav;
}

double BarRoom::HiddenNav()
{
	return g_nav > 0 ? 0 : Sup::Services::AppHost::Current().Settings().NavBarHeight();
}
