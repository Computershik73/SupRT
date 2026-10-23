//
// MetroMainView.xaml.cpp
//

#include "pch.h"
#include "Views\MetroMainView.xaml.h"
#include "Services\AppHost.h"

using namespace Sup::Views;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::ViewManagement;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

namespace
{
	const int kChats = 0, kFavorites = 1, kAll = 2;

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
		bitmap->UriSource = ref new Uri(ref new String(L"ms-appx:///Assets/Wa/") + ref new String(icon));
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
	_favorites = ref new FavoriteList();
	FavoritesHost->Children->Append(_favorites);
	_all = ref new AllContactsList();
	AllHost->Children->Append(_all);
	WeakReference page(this);
	_all->SetOnScreen([page]()
	{
		MetroMainView^ self = page.Resolve<MetroMainView>();
		return self != nullptr && self->Tabs->SelectedIndex == kAll;
	});
	ShowHeaders();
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
			if (self->Tabs->SelectedIndex == kAll)
			{
				self->_all->EnsureLoaded();
			}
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
				self->ShowHeaders();
				self->ShowAppBar();
			}
		});
		_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
		{
			MetroMainView^ self = weak.Resolve<MetroMainView>();
			if (self == nullptr)
			{
				return;
			}
			const int tab = self->Tabs->SelectedIndex;
			if ((tab == kFavorites && self->_favorites->HandleBack()) || (tab == kAll && self->_all->HandleBack()))
			{
				args->Handled = true;
			}
		});
	}
	// Each screen sets the status bar when it comes (spec §7.5): shown, quiet.
	StatusBar^ bar = StatusBar::GetForCurrentView();
	concurrency::create_task(bar->ShowAsync()).then(&Ignore);
	concurrency::create_task(bar->ProgressIndicator->HideAsync()).then(&Ignore);
	ShowHeaders();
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
	HardwareButtons::BackPressed -= _backToken;
	_chatsSubscription = _languageSubscription = 0;
}

void MetroMainView::ShowHeaders()
{
	// ContactsPage.Init: ChatsHeader, FavoritesHeader, AllHeader.
	Localizer &loc = AppHost::Current().Localizer();
	ChatsItem->Header = loc.GetLower(L"ChatsHeader");
	FavoritesItem->Header = loc.GetLower(L"FavoritesHeader");
	AllItem->Header = loc.GetLower(L"AllHeader");
}

void MetroMainView::ShowUnread()
{
	Title->UnreadChats = AppHost::Current().Chats().UnreadChats();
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
	// contactspage.xaml 2.16: MainMenu, FavsMenu, AllMenu.
	auto bar = ref new CommandBar();
	if (tab == kFavorites)
	{
		bar->PrimaryCommands->Append(BarButton(L"search.png", L"Search", false));
		bar->SecondaryCommands->Append(BarMenuItem(L"RefreshFavorites", false));
	}
	else if (tab == kAll)
	{
		bar->PrimaryCommands->Append(BarButton(L"add.png", L"AddContact", false));
		bar->PrimaryCommands->Append(BarButton(L"search.png", L"Search", false));
	}
	else
	{
		bar->PrimaryCommands->Append(BarButton(L"search.png", L"Search", false));
		bar->PrimaryCommands->Append(BarButton(L"add.png", L"NewConvo", false));
		bar->PrimaryCommands->Append(BarButton(L"newgroup.png", L"CreateGroup", false));
		bar->SecondaryCommands->Append(BarMenuItem(L"BroadcastLists", false));
		bar->SecondaryCommands->Append(BarMenuItem(L"ArchivedChats", false));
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
	return bar;
}
