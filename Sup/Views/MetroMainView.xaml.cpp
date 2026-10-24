//
// MetroMainView.xaml.cpp
//

#include "pch.h"
#include "Views\MetroMainView.xaml.h"
#include "Controls\Motion.h"
#include "Pages\RecipientPickerPage.xaml.h"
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
	: _barTab(-1), _chatsSubscription(0), _languageSubscription(0)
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

void MetroMainView::SetPage(CommandBar^ bar, std::function<void()> openSettings)
{
	_bar = bar;
	_barTab = -1;
	_openSettings = openSettings;
	ShowAppBar();
}

void MetroMainView::Intro()
{
	// Hidden until the splash screen is gone, then turned in: begun now, the
	// feather played under the splash (seen on the emulator).
	Tabs->Opacity = 0;
	Chats->Intro(-1);
	WeakReference weak(this);
	Sup::App::WhenSplashGone([weak]()
	{
		MetroMainView^ self = weak.Resolve<MetroMainView>();
		if (self == nullptr)
		{
			return;
		}
		// The page as one block - title, headers and all - then the rows one
		// after another. Not the pivot's header panel on its own: a projection
		// on it left the headers scrolled wrong ("chats" gone, seen on the
		// emulator) - they are laid out past its bounds as they wrap round.
		auto board = ref new Windows::UI::Xaml::Media::Animation::Storyboard();
		std::vector<UIElement^> targets(1, self->Tabs);
		Sup::Controls::Motion::AddTurnstileIn(board, self->Tabs, 0, self);
		self->Tabs->Opacity = 1;
		Sup::Controls::Motion::BeginTurnstile(board, targets);
		self->Chats->Intro(0.04);
	});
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
				self->_barTab = -1;  // the labels in the new language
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
	const int tab = Tabs->SelectedIndex < 0 ? kChats : Tabs->SelectedIndex;
	if (_bar != nullptr && tab != _barTab)
	{
		FillAppBar(tab);
		_barTab = tab;
	}
}

void MetroMainView::FillAppBar(int tab)
{
	// contactspage.xaml 2.16: MainMenu, FavsMenu, AllMenu.
	CommandBar^ bar = _bar;
	bar->PrimaryCommands->Clear();
	bar->SecondaryCommands->Clear();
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
		// NewConvoButton_Click: a contact in the picker, then the chat with them.
		AppBarButton^ add = BarButton(L"add.png", L"NewConvo", true);
		add->Click += ref new RoutedEventHandler([](Object^, RoutedEventArgs^)
		{
			Sup::Pages::RecipientPickerPage::Start(L"NewConvoTitle", false, [](String^ jid, String^)
			{
				Sup::App::ShowChat(jid);
			});
		});
		bar->PrimaryCommands->Append(add);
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
}
