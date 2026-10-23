//
// ZuneMainView.xaml.cpp
//

#include "pch.h"
#include "Views\ZuneMainView.xaml.h"
#include "Controls\Motion.h"
#include "Services\AppHost.h"

using namespace Sup::Views;
using namespace Sup::Controls;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::UI::ViewManagement;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Media::Animation;

namespace
{
	String^ ShiftX()
	{
		return ref new String(L"(UIElement.RenderTransform).(TranslateTransform.X)");
	}

	void Ignore(concurrency::task<void> t)
	{
		try
		{
			t.get();
		}
		catch (Exception^)
		{
		}
	}
}

ZuneMainView::ZuneMainView()
	: _intro(0), _subscription(0), _loaded(false)
{
	InitializeComponent();
	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ZuneMainView^ self = weak.Resolve<ZuneMainView>())
		{
			self->OnLoaded();
		}
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ZuneMainView^ self = weak.Resolve<ZuneMainView>())
		{
			self->Detach();
		}
	});
	Tabs->SizeChanged += ref new SizeChangedEventHandler([weak](Object^, SizeChangedEventArgs^)
	{
		if (ZuneMainView^ self = weak.Resolve<ZuneMainView>())
		{
			self->Title->Fit(self->Tabs);
		}
	});
}

void ZuneMainView::Intro(bool fromSetup)
{
	_intro = fromSetup ? 2 : 1;
	if (_loaded)
	{
		RunIntro();
	}
}

void ZuneMainView::OnLoaded()
{
	_loaded = true;
	Title->Fit(Tabs);
	if (_subscription == 0)
	{
		WeakReference weak(this);
		_subscription = AppHost::Current().Client().Subscribe([weak]()
		{
			if (ZuneMainView^ self = weak.Resolve<ZuneMainView>())
			{
				self->ShowStatus();
			}
		});
		concurrency::create_task(StatusBar::GetForCurrentView()->HideAsync()).then(&Ignore);
	}
	ShowStatus();
	RunIntro();
}

void ZuneMainView::Detach()
{
	_loaded = false;
	if (_subscription == 0)
	{
		return;
	}
	AppHost::Current().Client().Unsubscribe(_subscription);
	_subscription = 0;
	// The status bar stays hidden: the next screen sets it in its Loaded,
	// which may come before this Unloaded.
}

void ZuneMainView::RunIntro()
{
	if (_intro == 0)
	{
		return;
	}
	const bool fromSetup = _intro == 2;
	_intro = 0;
	auto board = ref new Storyboard();
	if (fromSetup)
	{
		if (FrameworkElement^ header = SupTitle::TemplatePart(Tabs, L"Header"))
		{
			Motion::AddFade(board, header, 0, 1, 0, 0.5);
		}
		if (FrameworkElement^ items = SupTitle::TemplatePart(Tabs, L"PivotItemPresenter"))
		{
			Motion::AddFade(board, items, 0, 1, 0, 0.5);
		}
	}
	else
	{
		Motion::AddFlyIn(board, Title, ShiftX(), 0.05);
		if (FrameworkElement^ scroller = SupTitle::TemplatePart(Tabs, L"ScrollViewer"))
		{
			if (dynamic_cast<TranslateTransform^>(scroller->RenderTransform) == nullptr)
			{
				scroller->RenderTransform = ref new TranslateTransform();
			}
			Motion::AddFlyIn(board, scroller, ShiftX(), 0.13);
		}
	}
	// Once the launch's splash screen is gone: begun under it, most of the
	// fly-in played unseen.
	Sup::App::WhenSplashGone([board]() { board->Begin(); });
}

void ZuneMainView::ShowStatus()
{
	// Not connected: why, at the top right (Metro says it in the status bar).
	AppHost &host = AppHost::Current();
	const sup::wire::Conn conn = host.Client().CurrentState().conn;
	String^ key = nullptr;
	if (host.Client().IsReady() && conn == sup::wire::Conn::Offline)
	{
		key = L"SupMainWaitingNetwork";
	}
	else if (!host.Client().IsReady() || conn == sup::wire::Conn::Connecting)
	{
		key = L"SupLoginConnecting";
	}
	if (key == nullptr)
	{
		Status->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		return;
	}
	Status->Text = host.Localizer().Get(key);
	Status->Visibility = Windows::UI::Xaml::Visibility::Visible;
}
