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
using namespace Windows::Foundation;
using namespace Windows::UI::ViewManagement;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

namespace
{
	const int kChats = 0, kCalls = 1, kStatus = 2;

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

	// An app bar button as ApplicationBarIconButton: WhatsApp's icon (white on
	// clear, painted in the bar's colour), its label in lower case.
	AppBarButton^ BarButton(const wchar_t *icon, const wchar_t *key, bool enabled)
	{
		auto bitmap = ref new BitmapIcon();
		bitmap->UriSource = ref new Uri(ref new String(L"ms-appx:///Assets/Images/") + ref new String(icon));
		auto button = ref new AppBarButton();
		button->Icon = bitmap;
		button->Label = AppHost::Current().Localizer().GetLower(ref new String(key));
		button->IsEnabled = enabled;
		return button;
	}

	AppBarButton^ BarMenuItem(const wchar_t *key, bool enabled)
	{
		auto item = ref new AppBarButton();
		item->Label = AppHost::Current().Localizer().GetLower(ref new String(key));
		item->IsEnabled = enabled;
		return item;
	}
}

MetroMainView::MetroMainView()
	: _chatsSubscription(0), _languageSubscription(0)
{
	InitializeComponent();
	std::vector<String^> keys;
	keys.push_back(L"ChatsHeader");
	keys.push_back(L"CallsHeader");
	keys.push_back(L"StatusV3Title");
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
	Tabs->SelectionChanged += ref new SelectionChangedEventHandler([weak](Object^, SelectionChangedEventArgs^)
	{
		if (MetroMainView^ self = weak.Resolve<MetroMainView>())
		{
			self->ShowAppBar();
		}
	});
}

void MetroMainView::SetPage(std::function<void(AppBar^)> showAppBar, std::function<void()> openSettings)
{
	_showAppBar = showAppBar;
	_openSettings = openSettings;
	ShowAppBar();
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
	if (_chatsSubscription == 0)
	{
		AppHost &host = AppHost::Current();
		WeakReference weak(this);
		_chatsSubscription = host.Chats().Subscribe([weak]()
		{
			if (MetroMainView^ self = weak.Resolve<MetroMainView>())
			{
				self->ShowUnread();
			}
		});
		_languageSubscription = host.Localizer().Subscribe([weak]()
		{
			if (MetroMainView^ self = weak.Resolve<MetroMainView>())
			{
				self->ShowAppBar();
			}
		});
	}
	// Each screen sets the status bar when it comes (spec §7.5): shown, quiet.
	StatusBar^ bar = StatusBar::GetForCurrentView();
	concurrency::create_task(bar->ShowAsync()).then(&Ignore);
	concurrency::create_task(bar->ProgressIndicator->HideAsync()).then(&Ignore);
	ShowUnread();
	ShowAppBar();
}

void MetroMainView::Detach()
{
	if (_chatsSubscription == 0)
	{
		return;
	}
	AppHost &host = AppHost::Current();
	host.Chats().Unsubscribe(_chatsSubscription);
	host.Localizer().Unsubscribe(_languageSubscription);
	_chatsSubscription = _languageSubscription = 0;
}

void MetroMainView::ShowUnread()
{
	Header->SetCount(kChats, AppHost::Current().Chats().UnreadChats());
}

void MetroMainView::ShowAppBar()
{
	if (_showAppBar)
	{
		_showAppBar(MakeAppBar(Tabs->SelectedIndex < 0 ? kChats : Tabs->SelectedIndex));
	}
}

CommandBar^ MetroMainView::MakeAppBar(int tab)
{
	auto bar = ref new CommandBar();
	if (tab == kCalls)
	{
		// GetCallsAppBar.
		bar->PrimaryCommands->Append(BarButton(L"assets/dark/phone-solid.png", L"InitiateVoiceCall", false));
		bar->PrimaryCommands->Append(BarButton(L"assets/dark/video-solid.png", L"InitiateVideoCall", false));
	}
	else if (tab == kStatus)
	{
		// GetStatusAppBar.
		bar->PrimaryCommands->Append(BarButton(L"camera-icon.png", L"AddNewStatus", false));
		bar->PrimaryCommands->Append(BarButton(L"edit.png", L"AddNewTextStatus", false));
		bar->SecondaryCommands->Append(BarMenuItem(L"PrivacySettings", false));
		return bar;
	}
	else
	{
		// MainMenu, with Init's camera button first.
		bar->PrimaryCommands->Append(BarButton(L"camera-icon.png", L"AttachButtonCamera", false));
		bar->PrimaryCommands->Append(BarButton(L"search.png", L"Search", false));
		bar->PrimaryCommands->Append(BarButton(L"assets/notheme/add.png", L"NewConvo", false));
		bar->PrimaryCommands->Append(BarButton(L"newgroup.png", L"CreateGroup", false));
		bar->SecondaryCommands->Append(BarMenuItem(L"BroadcastLists", false));
		bar->SecondaryCommands->Append(BarMenuItem(L"ArchivedChats", false));
		bar->SecondaryCommands->Append(BarMenuItem(L"StarredMessagesLower", false));
	}
	AppBarButton^ settings = BarMenuItem(L"SettingsTitle", true);
	WeakReference weak(this);
	settings->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		MetroMainView^ self = weak.Resolve<MetroMainView>();
		if (self != nullptr && self->_openSettings)
		{
			self->_openSettings();
		}
	});
	bar->SecondaryCommands->Append(settings);
	if (tab == kCalls)
	{
		bar->SecondaryCommands->Append(BarMenuItem(L"CallLogMenuDeleteCallHistory", false));
	}
	else
	{
		bar->SecondaryCommands->Append(BarMenuItem(L"WhatsAppWebLower", false));
	}
	return bar;
}
