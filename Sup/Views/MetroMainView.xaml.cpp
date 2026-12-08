//
// MetroMainView.xaml.cpp
//

#include "pch.h"
#include "Views\MetroMainView.xaml.h"
#include "Controls\Motion.h"
#include "Pages\RecipientPickerPage.xaml.h"
#include "Pages\SearchPage.xaml.h"
#include "Pages\NewGroupPage.xaml.h"
#include "Pages\ProfilePage.xaml.h"
#include "Pages\AboutPage.xaml.h"
#include "Pages\ArchivedChatsPage.xaml.h"
#include "App.xaml.h"
#include "Data\utf.h"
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
	const int kChats = 0, kCalls = 1, kStatuses = 2, kPeople = 3;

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

	// 2.16's ChatSearchPage: chats by name, messages by their words - on every tab that searches.
	AppBarButton^ SearchButton()
	{
		AppBarButton^ search = BarButton(L"search.png", L"Search", true);
		search->Click += ref new RoutedEventHandler([](Object^, RoutedEventArgs^)
		{
			auto frame = dynamic_cast<Frame^>(Window::Current->Content);
			if (frame != nullptr)
			{
				frame->Navigate(Sup::Pages::SearchPage::typeid);
			}
		});
		return search;
	}
}

MetroMainView::MetroMainView()
	: _barTab(-1), _chatsSubscription(0), _callsSubscription(0), _languageSubscription(0), _stateSubscription(0),
	  _changedSubscription(0), _networkSubscription(0), _fromSetup(false), _open(false), _syncFrames(0)
{
	InitializeComponent();
	_syncTimer = ref new DispatcherTimer();
	_syncTimer->Interval = Sup::Controls::Motion::Seconds(1);
	WeakReference timed(this);
	_syncTimer->Tick += ref new EventHandler<Object^>([timed](Object^, Object^)
	{
		if (MetroMainView^ self = timed.Resolve<MetroMainView>())
		{
			self->ShowStatus();
		}
	});
	// The connection's line alone, and the headers moved smoothly by the room
	// it takes or gives back (the author's ruling of 2026-11-14).
	Title->SetNamed(false);
	WeakReference moved(this);
	Title->Reflow = [moved](std::function<void()> change)
	{
		if (MetroMainView^ self = moved.Resolve<MetroMainView>())
		{
			self->MoveHeaders(change);
		}
		else
		{
			change();
		}
	};
	Title->SizeChanged += ref new SizeChangedEventHandler([moved](Object^, SizeChangedEventArgs^ e)
	{
		// Whatever moved the line: the pivot's room is its height.
		if (MetroMainView^ self = moved.Resolve<MetroMainView>())
		{
			self->Tabs->Margin = Thickness(0, e->NewSize.Height, 0, 0);
		}
	});
	_people = ref new PeopleList();
	PeopleHost->Children->Append(_people);
	WeakReference page(this);
	_people->SetOnScreen([page]()
	{
		MetroMainView^ self = page.Resolve<MetroMainView>();
		return self != nullptr && self->Tabs->SelectedIndex == kPeople;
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
	Tabs->SelectionChanged += ref new SelectionChangedEventHandler([weak](Object^, SelectionChangedEventArgs^ e)
	{
		if (MetroMainView^ self = weak.Resolve<MetroMainView>())
		{
			// Statuses left: what they showed is seen (their stripes go).
			for (unsigned i = 0; i < e->RemovedItems->Size; ++i)
			{
				if (e->RemovedItems->GetAt(i) == self->StatusItem)
				{
					self->Statuses->MarkSeen();
				}
			}
			if (self->Tabs->SelectedIndex == kPeople)
			{
				self->_people->EnsureLoaded();
			}
			if (self->Tabs->SelectedIndex == kCalls)
			{
				AppHost::Current().CallLog().MarkSeen();  // ContactsPage: LastSeenMissedCallTimeUtc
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
	Title->Opacity = 0;  // the line turns in with the page
	Chats->Intro(-1);
	WeakReference weak(this);
	Sup::App::WhenSplashGone([weak]()
	{
		MetroMainView^ self = weak.Resolve<MetroMainView>();
		if (self == nullptr)
		{
			return;
		}
		// As the system's feather: the page - title, headers - shows whole at
		// the gate, not turned, and only the rows turn in (Chats->Intro, from
		// the board's start as the system counts). The pivot is no element of
		// the feather: a projection on its header panel also left the headers
		// scrolled wrong ("chats" gone, seen on the emulator).
		auto board = ref new Windows::UI::Xaml::Media::Animation::Storyboard();
		Sup::Controls::Motion::AddFade(board, self->Tabs, 0, 1, Sup::Controls::Motion::TurnstileGate, 0);
		Sup::Controls::Motion::AddFade(board, self->Title, 0, 1, Sup::Controls::Motion::TurnstileGate, 0);
		self->Tabs->Opacity = 1;  // the end values before Begin: Stop leaves them
		self->Title->Opacity = 1;
		Sup::Controls::Motion::BeginTurnstile(board, std::vector<UIElement^>());
		self->Chats->Intro(0);
	});
}

void MetroMainView::IntroFromSetup()
{
	_fromSetup = true;
	Chats->Opacity = 0;  // until Loaded plays it
}

void MetroMainView::OnLoaded()
{
	if (_fromSetup)
	{
		_fromSetup = false;
		auto board = ref new Windows::UI::Xaml::Media::Animation::Storyboard();
		// The headers only fade: the pivot's header panel takes no transform
		// (SetupPage::Enter).
		if (FrameworkElement^ header = Sup::Controls::Motion::TemplatePart(Tabs, L"Header"))
		{
			Sup::Controls::Motion::AddFade(board, header, 0, 1, 0, 0.25);
		}
		Chats->Opacity = 1;
		Sup::Controls::Motion::AddFade(board, Chats, 0, 1, 0, 0.25);
		Sup::Controls::Motion::AddSlide(board, Chats->RenderTransform, L"X", 60, 0, 0, 0.5);
		board->Completed += ref new EventHandler<Object^>([](Object^ sender, Object^)
		{
			safe_cast<Windows::UI::Xaml::Media::Animation::Storyboard^>(sender)->Stop();
		});
		board->Begin();
	}
	if (_chatsSubscription == 0)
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
		_changedSubscription = host.Client().SubscribeChanged([weak](int64_t, const std::vector<int64_t> &)
		{
			if (MetroMainView^ self = weak.Resolve<MetroMainView>())
			{
				self->_sync.onChanged(static_cast<int64_t>(GetTickCount64()));
			}
		});
		_networkSubscription = host.Network().Subscribe([weak](bool)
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
		_callsSubscription = host.CallLog().Subscribe([weak]()
		{
			MetroMainView^ self = weak.Resolve<MetroMainView>();
			if (self == nullptr)
			{
				return;
			}
			if (self->Tabs->SelectedIndex == kCalls)
			{
				AppHost::Current().CallLog().MarkSeen();  // missed while the log is on screen: seen
			}
			self->ShowUnread();
		});
		_languageSubscription = host.Localizer().Subscribe([weak]()
		{
			if (MetroMainView^ self = weak.Resolve<MetroMainView>())
			{
				self->ShowHeaders();
				self->_barTab = -1;  // the labels in the new language
				self->ShowAppBar();
				self->ShowStatus();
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
			if (tab == kPeople && self->_people->HandleBack())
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
	ShowStatus();
}

void MetroMainView::Detach()
{
	if (_chatsSubscription == 0)
	{
		return;
	}
	AppHost &host = AppHost::Current();
	host.Chats().Unsubscribe(_chatsSubscription);
	host.CallLog().Unsubscribe(_callsSubscription);
	host.Localizer().Unsubscribe(_languageSubscription);
	host.Client().Unsubscribe(_stateSubscription);
	host.Client().UnsubscribeChanged(_changedSubscription);
	host.Network().Unsubscribe(_networkSubscription);
	HardwareButtons::BackPressed -= _backToken;
	_syncTimer->Stop();
	_open = false;  // back on screen, the first sync's watch begins anew
	_chatsSubscription = _callsSubscription = _languageSubscription = 0;
	_stateSubscription = _changedSubscription = _networkSubscription = 0;
}

void MetroMainView::MoveHeaders(std::function<void()> change)
{
	// The line's room is the pivot's top margin - the line's own height, 0
	// when it is out of the layout - and the pivot is drawn back by what the
	// margin moved, then brought to its place over 350 ms (ExponentialEase 6
	// out): a transform only, off the UI thread. Not the headers' measured
	// place: the pivot's title row kept its height after its content went.
	if (ActualHeight <= 0)
	{
		change();  // not on screen yet (the first layout): Title's SizeChanged gives the room
		return;
	}
	const double before = Tabs->Margin.Top;
	change();
	Title->UpdateLayout();
	const double after = Title->ActualHeight;
	Tabs->Margin = Thickness(0, after, 0, 0);
	if (before == after)
	{
		return;
	}
	// The end value set before Begin, only Stop at the end (probes D3, D4).
	TabsShift->Y = 0;
	auto board = ref new Windows::UI::Xaml::Media::Animation::Storyboard();
	Sup::Controls::Motion::AddSlide(board, TabsShift, L"Y", before - after, 0, 0, 0.35);
	board->Completed += ref new EventHandler<Object^>([](Object^ sender, Object^)
	{
		safe_cast<Windows::UI::Xaml::Media::Animation::Storyboard^>(sender)->Stop();
	});
	board->Begin();
}

void MetroMainView::ShowHeaders()
{
	// The headers with their counts (modern Metro §6.1: what 2.16's title
	// counted) - chats not read, calls missed since the log was looked at.
	AppHost &host = AppHost::Current();
	Localizer &loc = host.Localizer();
	ChatsItem->Header = ref new ViewModels::TabHeader(loc.GetLower(L"ChatsHeader"), host.Chats().UnreadChats());
	CallsItem->Header = ref new ViewModels::TabHeader(loc.GetLower(L"CallsHeader"), host.CallLog().MissedUnseen());
	StatusItem->Header = ref new ViewModels::TabHeader(loc.GetLower(L"StatusV3Title"), 0);
	PeopleItem->Header = ref new ViewModels::TabHeader(loc.GetLower(L"SupPeopleHeader"), 0);
}

void MetroMainView::ShowUnread()
{
	// A header is remade only when its count moved: a new object relays the pivot's header out.
	AppHost &host = AppHost::Current();
	auto chats = dynamic_cast<ViewModels::TabHeader^>(ChatsItem->Header);
	auto calls = dynamic_cast<ViewModels::TabHeader^>(CallsItem->Header);
	const int unread = host.Chats().UnreadChats(), missed = host.CallLog().MissedUnseen();
	if (chats == nullptr || calls == nullptr || chats->Count != (unread > 0 ? unread.ToString() : L"")
		|| calls->Count != (missed > 0 ? missed.ToString() : L""))
	{
		ShowHeaders();
	}
}

void MetroMainView::ShowStatus()
{
	AppHost &host = AppHost::Current();
	const bool ready = host.Client().IsReady();
	const sup::wire::Conn conn = host.Client().CurrentState().conn;
	const bool open = ready && conn == sup::wire::Conn::Open;
	const int64_t now = static_cast<int64_t>(GetTickCount64());
	// The first sync is watched while the connection is open, from its opening.
	if (open && !_open && host.Settings().FirstSync())
	{
		_sync.begin(now);
	}
	_open = open;
	const sup::wire::SyncState &state = host.Client().Sync();
	if (host.Client().SyncFrames() != _syncFrames)
	{
		_syncFrames = host.Client().SyncFrames();
		_sync.onSync(state.stage == sup::wire::SyncStage::Messages && state.percent < 100, state.done, now);
	}
	bool syncing = false;
	if (open && _sync.active())
	{
		syncing = _sync.syncing(now);
		if (!syncing)
		{
			host.Settings().SetFirstSync(false);
		}
	}
	if (syncing)
	{
		_syncTimer->Start();
	}
	else
	{
		_syncTimer->Stop();
	}
	Chats->SetSyncing(syncing);
	const wchar_t *key = nullptr;
	switch (sup::data::mainStatus(ready, conn, host.Network().IsUp(), syncing))
	{
	case sup::data::MainStatus::NoNetwork: key = L"SupMainWaitingNetwork"; break;
	case sup::data::MainStatus::Connecting: key = L"SupStatusConnecting"; break;
	case sup::data::MainStatus::Syncing:
		// What the phone's last chunk carried (SyncState); chats until it says.
		key = state.stage == sup::wire::SyncStage::Contacts ? L"SupStatusSyncingContacts"
			: state.stage == sup::wire::SyncStage::Statuses ? L"SupStatusSyncingStatuses"
			: state.stage == sup::wire::SyncStage::Messages ? L"SupStatusSyncingMessages"
			: L"SupStatusSyncing";
		break;
	default: break;
	}
	String^ status = key != nullptr ? host.Localizer().GetLower(ref new String(key)) : nullptr;
	if (syncing && state.stage == sup::wire::SyncStage::Messages && state.percent <= 100)
	{
		status += L" " + state.percent.ToString() + L"%";
	}
	Title->Status = status;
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
	if (tab == kCalls)
	{
		// GetCallsAppBar 2.16: a new call (the recipient picker, then the call;
		// 2.18 has no AppBarNewCall, so its "voice call"), settings, and "delete
		// call history" (ClearCalls, protocol 19; no question first, as 2.16).
		AppBarButton^ call = BarButton(L"phone.png", L"InitiateVoiceCall", true);  // asked again on the tap: the bar is not remade when the core comes
		call->Click += ref new RoutedEventHandler([](Object^, RoutedEventArgs^)
		{
			Sup::Pages::RecipientPickerPage::Start(L"InitiateVoiceCall", false, [](String^ jid, String^)
			{
				AppHost &host = AppHost::Current();
				if (host.CallsAvailable())
				{
					host.Calls().Place(sup::data::utf8(jid->Data(), jid->Length()));
				}
			});
		});
		bar->PrimaryCommands->InsertAt(0, SearchButton());
		bar->PrimaryCommands->Append(call);
		AppBarButton^ clear = BarMenuItem(L"CallLogMenuDeleteCallHistory", true);
		clear->Click += ref new RoutedEventHandler([](Object^, RoutedEventArgs^)
		{
			if (AppHost::Current().Client().IsReady())
			{
				AppHost::Current().Client().ClearCalls();
			}
		});
		bar->SecondaryCommands->Append(clear);
	}
	else if (tab == kStatuses)
	{
		// The statuses' bar (once StatusPage's): a text status of ours, a photo.
		AppBarButton^ post = BarButton(L"add.png", L"MyStatusV3Title", true);
		WeakReference weak(this);
		post->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
		{
			if (MetroMainView^ self = weak.Resolve<MetroMainView>())
			{
				self->Statuses->PostText();
			}
		});
		bar->PrimaryCommands->Append(post);
		AppBarButton^ photo = BarButton(L"attach-camera.png", L"PhotoInstruction", true);
		// The phone's own camera glyph: attach-camera is the attach panel's tile
		// picture, a blob in the bar's ring, and WhatsApp has no bar icon of a camera.
		photo->Icon = ref new SymbolIcon(Symbol::Camera);
		photo->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
		{
			if (MetroMainView^ self = weak.Resolve<MetroMainView>())
			{
				self->Statuses->PostPhoto();
			}
		});
		bar->PrimaryCommands->Append(photo);
	}
	else if (tab == kPeople)
	{
		bar->PrimaryCommands->Append(SearchButton());
	}
	else
	{
		bar->PrimaryCommands->Append(SearchButton());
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
		AppBarButton^ group = BarButton(L"newgroup.png", L"CreateGroup", true);
		group->Click += ref new RoutedEventHandler([](Object^, RoutedEventArgs^)
		{
			auto frame = dynamic_cast<Frame^>(Window::Current->Content);
			if (frame != nullptr)
			{
				frame->Navigate(Sup::Pages::NewGroupPage::typeid);
			}
		});
		bar->PrimaryCommands->Append(group);
		// Our own profile (Pages/ProfilePage), as Settings opens it.
		AppBarButton^ profile = BarMenuItem(L"ProfileTitle", true);
		profile->Click += ref new RoutedEventHandler([](Object^, RoutedEventArgs^)
		{
			auto frame = dynamic_cast<Frame^>(Window::Current->Content);
			if (frame != nullptr)
			{
				frame->Navigate(Sup::Pages::ProfilePage::typeid);
			}
		});
		bar->SecondaryCommands->Append(profile);
		AppBarButton^ archive = BarMenuItem(L"ArchivedChats", true);
		archive->Click += ref new RoutedEventHandler([](Object^, RoutedEventArgs^)
		{
			auto frame = dynamic_cast<Frame^>(Window::Current->Content);
			if (frame != nullptr)
			{
				frame->Navigate(Sup::Pages::ArchivedChatsPage::typeid);
			}
		});
		bar->SecondaryCommands->Append(archive);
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
	// About (Pages/AboutPage): it opens its own circle over a picture of this page.
	AppBarButton^ about = BarMenuItem(L"SupAbout", true);
	about->Click += ref new RoutedEventHandler([](Object^, RoutedEventArgs^)
	{
		auto frame = dynamic_cast<Frame^>(Window::Current->Content);
		if (frame != nullptr)
		{
			App::Seamless([frame]() { frame->Navigate(Sup::Pages::AboutPage::typeid); });
		}
	});
	bar->SecondaryCommands->Append(about);
}
