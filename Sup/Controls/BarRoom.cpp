//
// BarRoom.cpp
//

#include "pch.h"
#include "Controls\BarRoom.h"
#include "Services\AppHost.h"

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::ViewManagement;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	// The status bar and an app bar are a few dozen DIPs; anything else is none
	// (0) or a keyboard.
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

	// What the visible bounds say now, kept.
	void Learn()
	{
		Sup::Services::Settings &settings = Sup::Services::AppHost::Current().Settings();
		const double top = VisibleTop(), bottom = VisibleBottom();
		if (StatusLike(top) && top != settings.StatusBarHeight())
		{
			settings.SetStatusBarHeight(top);
		}
		if (BarLike(bottom) && bottom != settings.BarHeight())
		{
			settings.SetBarHeight(bottom);
		}
	}

	bool ShowsBar(Page^ page)
	{
		auto bar = dynamic_cast<CommandBar^>(page->BottomAppBar);
		return bar != nullptr && bar->Visibility == Visibility::Visible;
	}

	void Arrange(Page^ page, bool fullScreen)
	{
		Learn();
		Sup::Services::Settings &settings = Sup::Services::AppHost::Current().Settings();
		double top = 0, bottom = 0;
		if (!fullScreen)
		{
			top = settings.StatusBarHeight() > 0 ? settings.StatusBarHeight() : (std::max)(0.0, VisibleTop());
		}
		if (ShowsBar(page))
		{
			bottom = settings.BarHeight();
			if (bottom <= 0)
			{
				// Not known yet (the first page with a bar ever): from the visible
				// bounds once its bar shows.
				WeakReference weak(page);
				page->Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
				{
					Learn();
					Page^ p = weak.Resolve<Page>();
					const double h = Sup::Services::AppHost::Current().Settings().BarHeight();
					if (p != nullptr && h > 0 && p->Margin.Bottom == 0)
					{
						p->Margin = Thickness(0, p->Margin.Top, 0, h);
					}
				});
			}
		}
		page->Margin = Thickness(0, top, 0, bottom);
	}
}

void BarRoom::Watch(Frame^ frame, std::function<bool(Page^)> fullScreen)
{
	ApplicationView^ view = ApplicationView::GetForCurrentView();
	view->SetDesiredBoundsMode(ApplicationViewBoundsMode::UseCoreWindow);
	view->VisibleBoundsChanged += ref new TypedEventHandler<ApplicationView^, Object^>([](ApplicationView^, Object^)
	{
		Learn();
	});
	frame->Navigated += ref new NavigatedEventHandler([fullScreen](Object^, NavigationEventArgs^ e)
	{
		if (auto page = dynamic_cast<Page^>(e->Content))
		{
			Arrange(page, fullScreen && fullScreen(page));
		}
	});
}

double BarRoom::Of(Page^ page)
{
	return page != nullptr ? page->Margin.Bottom : 0;
}
