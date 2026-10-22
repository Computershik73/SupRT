//
// MetroMainView.xaml.cpp
//

#include "pch.h"
#include "Views\MetroMainView.xaml.h"
#include "Controls\SupTitle.h"
#include "Services\AppHost.h"

using namespace Sup::Views;
using namespace Sup::Controls;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::UI::ViewManagement;
using namespace Windows::UI::Xaml;

namespace
{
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

MetroMainView::MetroMainView()
	: _stateSubscription(0), _chatsSubscription(0)
{
	InitializeComponent();
	std::vector<String^> keys;
	keys.push_back(L"ChatsHeader");
	keys.push_back(L"ContactsHeader");
	Header->Attach(Tabs, keys);
	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (MetroMainView^ self = weak.Resolve<MetroMainView>())
		{
			self->OnLoaded();
		}
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (MetroMainView^ self = weak.Resolve<MetroMainView>())
		{
			self->Detach();
		}
	});
}

void MetroMainView::OnLoaded()
{
	// The system template's title and header rows: no room (see the header).
	if (FrameworkElement^ title = SupTitle::TemplatePart(Tabs, L"TitleContentControl"))
	{
		title->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	}
	if (FrameworkElement^ headers = SupTitle::TemplatePart(Tabs, L"Header"))
	{
		headers->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	}
	if (_stateSubscription == 0)
	{
		AppHost &host = AppHost::Current();
		WeakReference weak(this);
		_stateSubscription = host.Client().Subscribe([weak]()
		{
			if (MetroMainView^ self = weak.Resolve<MetroMainView>())
			{
				self->ShowStatus();
			}
		});
		_chatsSubscription = host.Chats().Subscribe([weak]()
		{
			if (MetroMainView^ self = weak.Resolve<MetroMainView>())
			{
				self->ShowUnread();
			}
		});
		concurrency::create_task(StatusBar::GetForCurrentView()->ShowAsync()).then(&Ignore);
	}
	ShowStatus();
	ShowUnread();
}

void MetroMainView::Detach()
{
	if (_stateSubscription == 0)
	{
		return;
	}
	AppHost &host = AppHost::Current();
	host.Client().Unsubscribe(_stateSubscription);
	host.Chats().Unsubscribe(_chatsSubscription);
	_stateSubscription = _chatsSubscription = 0;
	concurrency::create_task(StatusBar::GetForCurrentView()->ProgressIndicator->HideAsync()).then(&Ignore);
}

void MetroMainView::ShowStatus()
{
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
	StatusBarProgressIndicator^ progress = StatusBar::GetForCurrentView()->ProgressIndicator;
	if (key == nullptr)
	{
		concurrency::create_task(progress->HideAsync()).then(&Ignore);
		return;
	}
	progress->Text = host.Localizer().Get(key);
	progress->ProgressValue = nullptr;  // indeterminate: the dots run
	concurrency::create_task(progress->ShowAsync()).then(&Ignore);
}

void MetroMainView::ShowUnread()
{
	Header->SetCount(0, AppHost::Current().Chats().UnreadChats());
}
