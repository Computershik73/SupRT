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
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	// A bar's height is a few dozen DIPs; anything else is a keyboard or no bar.
	bool Plausible(double h)
	{
		return h > 20 && h < 120;
	}

	double OpaqueBarHeight()
	{
		const Rect window = Window::Current->Bounds, visible = ApplicationView::GetForCurrentView()->VisibleBounds;
		return (window.Y + window.Height) - (visible.Y + visible.Height);
	}

	// The first page with a bar: its opaque bar measured once the phone has
	// taken its room (at Loaded or a little later: VisibleBoundsChanged).
	void Measure(Page^ page)
	{
		auto token = std::make_shared<EventRegistrationToken>();
		auto view = ApplicationView::GetForCurrentView();
		auto take = [view, token]()
		{
			const double h = OpaqueBarHeight();
			if (!Plausible(h) || Sup::Services::AppHost::Current().Settings().BarHeight() > 0)
			{
				return;
			}
			Sup::Services::AppHost::Current().Settings().SetBarHeight(h);
			view->VisibleBoundsChanged -= *token;
		};
		*token = view->VisibleBoundsChanged += ref new TypedEventHandler<ApplicationView^, Object^>(
			[take](ApplicationView^, Object^) { take(); });
		page->Loaded += ref new RoutedEventHandler([take](Object^, RoutedEventArgs^) { take(); });
	}

	void Arrange(Page^ page)
	{
		auto bar = dynamic_cast<CommandBar^>(page->BottomAppBar);
		const double height = Sup::Services::AppHost::Current().Settings().BarHeight();
		if (bar == nullptr)
		{
			page->Margin = Thickness(0);
			return;
		}
		if (height <= 0)
		{
			Measure(page);  // opaque this once: the phone makes the room
			return;
		}
		Windows::UI::Color chrome = safe_cast<SolidColorBrush^>(Application::Current->Resources->Lookup(L"PhoneChromeBrush"))->Color;
		chrome.A = 254;
		bar->Background = ref new SolidColorBrush(chrome);
		page->Margin = Thickness(0, 0, 0, bar->Visibility == Visibility::Visible ? height : 0);
	}
}

void BarRoom::Watch(Frame^ frame)
{
	frame->Navigated += ref new NavigatedEventHandler([](Object^, NavigationEventArgs^ e)
	{
		if (auto page = dynamic_cast<Page^>(e->Content))
		{
			Arrange(page);
		}
	});
}

double BarRoom::Of(Page^ page)
{
	return page != nullptr ? page->Margin.Bottom : 0;
}
