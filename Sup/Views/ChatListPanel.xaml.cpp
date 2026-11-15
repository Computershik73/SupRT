//
// ChatListPanel.xaml.cpp
//

#include "pch.h"
#include "Views\ChatListPanel.xaml.h"
#include "Services\AppHost.h"
#include "Controls\Motion.h"
#include "Data\tileid.h"
#include "Data\utf.h"
#include "Services\Format.h"
#include "Pages\ChatInfoPage.xaml.h"
#include "Pages\ChatPage.xaml.h"
#include "Pages\RecipientPickerPage.xaml.h"
#include "Views\NameFlight.h"

using namespace Sup::Views;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Foundation::Collections;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media::Animation;

DataTemplate^ ChatRowTemplateSelector::SelectTemplateCore(Object^ item)
{
	return dynamic_cast<PinnedRow^>(item) != nullptr ? Pinned : Row;
}

DataTemplate^ ChatRowTemplateSelector::SelectTemplateCore(Object^ item, DependencyObject^ container)
{
	(void) container;
	return SelectTemplateCore(item);
}

ChatListPanel::ChatListPanel()
	: _subscription(0), _languageSubscription(0), _introPending(false), _syncing(false), _introDelay(0),
	  _grouped(false), _tileSide(0)
{
	InitializeComponent();
	List->ItemsSource = AppHost::Current().Chats().Items();
	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		ChatListPanel^ self = weak.Resolve<ChatListPanel>();
		if (self == nullptr || self->_subscription != 0)
		{
			return;
		}
		self->_subscription = AppHost::Current().Chats().Subscribe([weak]()
		{
			if (ChatListPanel^ panel = weak.Resolve<ChatListPanel>())
			{
				panel->ShowEmpty();
				panel->TryIntro();
			}
		});
		self->_languageSubscription = AppHost::Current().Localizer().Subscribe([weak]()
		{
			if (ChatListPanel^ panel = weak.Resolve<ChatListPanel>())
			{
				panel->ShowEmpty();  // and the headers' words (ShowGroups)
			}
		});
		self->ShowEmpty();
		self->TryIntro();
		self->LandName();
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ChatListPanel^ self = weak.Resolve<ChatListPanel>())
		{
			AppHost::Current().Chats().Unsubscribe(self->_subscription);
			AppHost::Current().Localizer().Unsubscribe(self->_languageSubscription);
			self->_subscription = self->_languageSubscription = 0;
			if (self->_introPending)
			{
				// Gone before its rows came: no feather, and nothing left hidden.
				self->_introPending = false;
				self->List->Opacity = 1;
				self->Empty->Opacity = 1;
			}
		}
	});
}

void ChatListPanel::Intro(double delay)
{
	_introDelay = delay;
	_introPending = true;
	List->Opacity = 0;
	Empty->Opacity = 0;
	TryIntro();
}

void ChatListPanel::TryIntro()
{
	if (_introPending && _introDelay >= 0 && AppHost::Current().Chats().IsLoaded())
	{
		RunIntro();
	}
}

void ChatListPanel::RunIntro()
{
	_introPending = false;
	// The model's rows into containers now, to know which are on screen.
	UpdateLayout();
	const double kStep = 0.04;  // between two rows, as the phone's feather
	auto board = ref new Storyboard();
	std::vector<UIElement^> targets;
	double delay = _introDelay;
	if (Empty->Visibility == Windows::UI::Xaml::Visibility::Visible)
	{
		Sup::Controls::Motion::AddTurnstileIn(board, Empty, delay, this);
		targets.push_back(Empty);
	}
	const double height = List->ActualHeight;
	for (unsigned i = 0; i < List->Items->Size; ++i)
	{
		auto container = dynamic_cast<ListViewItem^>(List->ContainerFromIndex(i));
		if (container == nullptr || container->ContentTemplateRoot == nullptr)
		{
			break;
		}
		const Point at = container->TransformToVisual(List)->TransformPoint(Point(0, 0));
		if (at.Y >= height)
		{
			break;  // the rest is below the screen: no one sees it come
		}
		// The row, not its container: the container's template has its own
		// press animations.
		auto row = safe_cast<FrameworkElement^>(container->ContentTemplateRoot);
		Sup::Controls::Motion::AddTurnstileIn(board, row, delay, this);
		targets.push_back(row);
		delay += kStep;
	}
	List->Opacity = 1;
	Empty->Opacity = 1;
	Sup::Controls::Motion::BeginTurnstile(board, targets);
}

void ChatListPanel::SetSyncing(bool on)
{
	if (on != _syncing)
	{
		_syncing = on;
		ShowEmpty();
	}
}

void ChatListPanel::ShowEmpty()
{
	ViewModels::ChatListModel &chats = AppHost::Current().Chats();
	IObservableVector<Object^>^ pinned = chats.Pinned();
	ShowGroups();
	PlacePinAdd();
	for (unsigned i = 0; i < pinned->Size; ++i)
	{
		// The tiles bind their picture: one not asked for yet is asked here (the rows ask in ChatItemControl).
		auto chat = safe_cast<ViewModels::ChatItem^>(pinned->GetAt(i));
		if (!chat->AvatarKnown)
		{
			chats.RequestAvatar(sup::data::utf8(chat->Jid->Data(), chat->Jid->Length()));
		}
	}
	const bool empty = chats.IsLoaded() && chats.Items()->Size == 0 && pinned->Size == 0 && !_syncing;
	Empty->Visibility = empty ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	if (empty)
	{
		// ContactsPage.UpdateChatListHelpText: string.Format(StartNewChatHelpText, "➕").
		std::wstring text = AppHost::Current().Localizer().Get(L"StartNewChatHelpText")->Data();
		const size_t at = text.find(L"{0}");
		if (at != std::wstring::npos)
		{
			text.replace(at, 3, L"\x2795");
		}
		EmptyText->Text = ref new String(text.c_str());
	}
}

void ChatListPanel::OnRowClick(Object^ sender, ItemClickEventArgs^ e)
{
	(void) sender;
	auto chat = dynamic_cast<ViewModels::ChatItem^>(e->ClickedItem);
	if (chat == nullptr)
	{
		return;
	}
	TextBlock^ name = nullptr;
	Image^ picture = nullptr;
	Point spot(0, 0);
	NameOf(chat->Jid, &name, &spot, &picture);
	Sup::Pages::ChatPage::OpenFrom(chat->Jid, name, spot, picture);
}

bool ChatListPanel::NameOf(String^ jid, TextBlock^ *name, Point *spot, Image^ *picture)
{
	auto chat = AppHost::Current().Chats().Find(jid);
	auto container = chat != nullptr ? dynamic_cast<ListViewItem^>(List->ContainerFromItem(chat)) : nullptr;
	auto row = container != nullptr ? dynamic_cast<Sup::Controls::ChatItemControl^>(container->ContentTemplateRoot) : nullptr;
	if (row == nullptr || row->TitleBlock() == nullptr || row->TitleBlock()->ActualWidth <= 0)
	{
		return false;
	}
	*name = row->TitleBlock();
	*picture = row->PictureImage();
	*spot = NameFlight::RestSpot(*name, container);
	return true;
}

// Back from a chat that was opened from its row: its title, waiting where it
// stood (NameFlight::Return), flies into the row's name - measured now, the
// page back in the tree: the row may have moved while the chat was open. No
// such row on screen (scrolled away, another tab): the name just goes.
void ChatListPanel::LandName()
{
	String^ jid = NameFlight::Returning();
	if (jid == nullptr)
	{
		return;
	}
	UpdateLayout();  // the rows where they will stand
	auto frame = dynamic_cast<FrameworkElement^>(Window::Current->Content);
	TextBlock^ name = nullptr;
	Image^ picture = nullptr;
	Point spot(0, 0);
	if (frame != nullptr && NameOf(jid, &name, &spot, &picture) && spot.X >= 0 && spot.X < frame->ActualWidth
		&& spot.Y >= 0 && spot.Y < frame->ActualHeight)
	{
		NameFlight::Land(name, spot, picture);
	}
	else
	{
		NameFlight::Cancel();
	}
}

void ChatListPanel::OnRowHolding(Object^ sender, Windows::UI::Xaml::Input::HoldingRoutedEventArgs^ e)
{
	if (e->HoldingState != Windows::UI::Input::HoldingState::Started)
	{
		return;
	}
	// A row or a pinned chat's tile: both stand on their ChatItem.
	auto row = safe_cast<FrameworkElement^>(sender);
	auto chat = dynamic_cast<ViewModels::ChatItem^>(row->DataContext);
	if (chat == nullptr)
	{
		return;
	}
	ShowChatMenu(chat, row);
	e->Handled = true;
}

namespace
{
	String^ Str(const std::string &utf8)
	{
		const std::wstring s = sup::data::utf16(utf8);
		return ref new String(s.c_str(), static_cast<unsigned>(s.size()));
	}

	void Tell(String^ text)
	{
		concurrency::create_task((ref new Windows::UI::Popups::MessageDialog(text))->ShowAsync())
			.then([](concurrency::task<Windows::UI::Popups::IUICommand^> t)
		{
			try
			{
				t.get();
			}
			catch (Exception^)
			{
			}
		});
	}

	// A chat's own state through the core (ChatAction, protocol 20); a refusal is said.
	void Act(String^ jid, int action, int64_t value)
	{
		AppHost::Current().Client().ChatAction(sup::data::utf8(jid->Data(), jid->Length()), action, value,
			[](const sup::wire::Reply &reply)
		{
			if (!reply.ok())
			{
				Tell(AppHost::Current().Localizer().Get(L"SupChatActionFailed"));
			}
		});
	}

	void Ignore(concurrency::task<bool> t)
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

void ChatListPanel::ShowChatMenu(Sup::ViewModels::ChatItem^ chat, FrameworkElement^ at)
{
	using sup::wire::ChatAction;
	AppHost &host = AppHost::Current();
	Localizer &loc = host.Localizer();
	// What changes the chat goes through WhatsApp: not while offline (the core
	// would refuse it, and nothing here changes then).
	const bool online = host.Client().IsReady() && host.Client().CurrentState().conn == sup::wire::Conn::Open;
	String^ jid = chat->Jid;
	auto menu = ref new MenuFlyout();
	auto add = [&menu, &loc](const wchar_t *key, bool enabled) -> MenuFlyoutItem^
	{
		auto item = ref new MenuFlyoutItem();
		item->Text = loc.GetLower(ref new String(key));
		item->IsEnabled = enabled;
		menu->Items->Append(item);
		return item;
	};
	// Read or not: a chat marked unread by hand (no unread count) also drops
	// the mark on the other devices.
	if (chat->HasUnread)
	{
		const bool marked = chat->Unread == 0;
		add(L"MarkAsRead", true)->Click += ref new RoutedEventHandler([jid, marked, online](Object^, RoutedEventArgs^)
		{
			AppHost::Current().Client().MarkRead(sup::data::utf8(jid->Data(), jid->Length()));
			if (marked && online)
			{
				Act(jid, ChatAction::MarkRead, 0);
			}
		});
	}
	else
	{
		add(L"MarkAsUnread", online)->Click += ref new RoutedEventHandler([jid](Object^, RoutedEventArgs^)
		{
			Act(jid, ChatAction::MarkUnread, 0);
		});
	}
	// Pinned to the top: WhatsApp's three at most.
	const bool archived = chat->Row().archived;
	if (!archived)
	{
		const bool pinned = chat->Pinned;
		add(pinned ? L"UnpinTitle" : L"PinTitle", online)->Click += ref new RoutedEventHandler([jid, pinned](Object^, RoutedEventArgs^)
		{
			const unsigned kMaxPinned = 3;
			if (!pinned && AppHost::Current().Chats().Pinned()->Size >= kMaxPinned)
			{
				Tell(AppHost::Current().Localizer().GetPlural(L"PinErrorPlural", kMaxPinned));
				return;
			}
			Act(jid, pinned ? ChatAction::Unpin : ChatAction::Pin, 0);
		});
	}
	add(archived ? L"Unarchive" : L"Archive", online)->Click += ref new RoutedEventHandler([jid, archived](Object^, RoutedEventArgs^)
	{
		Act(jid, archived ? ChatAction::Unarchive : ChatAction::Archive, 0);
	});
	// Muted: off, or a second menu at the same spot with 2.16's durations.
	if (chat->Muted)
	{
		add(L"Unmute", online)->Click += ref new RoutedEventHandler([jid](Object^, RoutedEventArgs^)
		{
			Act(jid, ChatAction::Mute, 0);
		});
	}
	else
	{
		add(L"MuteTitle", online)->Click += ref new RoutedEventHandler([jid, at](Object^, RoutedEventArgs^)
		{
			ShowMuteMenu(jid, at);
		});
	}
	String^ title = chat->Title;
	add(L"DeleteChat", online)->Click += ref new RoutedEventHandler([jid, title](Object^, RoutedEventArgs^)
	{
		Localizer &l = AppHost::Current().Localizer();
		auto dialog = ref new Windows::UI::Popups::MessageDialog(l.Format(L"SupConfirmDeleteChat", title));
		dialog->Commands->Append(ref new Windows::UI::Popups::UICommand(l.GetLower(L"Delete"),
			ref new Windows::UI::Popups::UICommandInvokedHandler([jid](Windows::UI::Popups::IUICommand^)
		{
			Act(jid, ChatAction::Delete, 0);
			String^ tileId = Str(sup::data::chatTileId(sup::data::utf8(jid->Data(), jid->Length())));
			if (Windows::UI::StartScreen::SecondaryTile::Exists(tileId))
			{
				concurrency::create_task((ref new Windows::UI::StartScreen::SecondaryTile(tileId))->RequestDeleteAsync()).then(&Ignore);
			}
		})));
		dialog->Commands->Append(ref new Windows::UI::Popups::UICommand(l.GetLower(L"Cancel")));
		dialog->CancelCommandIndex = 1;
		concurrency::create_task(dialog->ShowAsync()).then([](concurrency::task<Windows::UI::Popups::IUICommand^> t)
		{
			try
			{
				t.get();
			}
			catch (Exception^)
			{
			}
		});
	});
	const bool group = chat->IsGroup;
	add(group ? L"GroupInfo" : L"ViewContactDetails", true)->Click += ref new RoutedEventHandler([jid](Object^, RoutedEventArgs^)
	{
		auto frame = dynamic_cast<Frame^>(Window::Current->Content);
		if (frame != nullptr)
		{
			Sup::Pages::ChatInfoPage::Forget();
			frame->Navigate(Sup::Pages::ChatInfoPage::typeid, jid);
		}
	});
	// On Start: a secondary tile whose launch is the chat (App::Open takes a JID).
	String^ tileId = Str(sup::data::chatTileId(sup::data::utf8(jid->Data(), jid->Length())));
	const bool onStart = Windows::UI::StartScreen::SecondaryTile::Exists(tileId);
	String^ logo = chat->AvatarUri->IsEmpty() ? L"ms-appx:///Assets/Square150x150Logo.png" : chat->AvatarUri;
	add(onStart ? L"SupUnpinFromStart" : L"SupPinToStart", true)->Click += ref new RoutedEventHandler(
		[tileId, onStart, title, jid, logo](Object^, RoutedEventArgs^)
	{
		using namespace Windows::UI::StartScreen;
		SecondaryTile^ tile = onStart ? ref new SecondaryTile(tileId)
			: ref new SecondaryTile(tileId, title, jid, ref new Uri(logo), TileSize::Square150x150);
		concurrency::create_task(onStart ? tile->RequestDeleteAsync() : tile->RequestCreateAsync()).then(&Ignore);
	});
	menu->ShowAt(at);
}

void ChatListPanel::ShowMuteMenu(String^ jid, FrameworkElement^ at)
{
	using sup::wire::ChatAction;
	Localizer &l = AppHost::Current().Localizer();
	auto durations = ref new MenuFlyout();
	const wchar_t *const keys[] = {L"Mute8", L"Mute168", L"Mute8670"};
	const int64_t hours[] = {8, 168, 8670};
	for (int i = 0; i < 3; ++i)
	{
		auto item = ref new MenuFlyoutItem();
		item->Text = l.GetLower(ref new String(keys[i]));
		const int64_t until = hours[i] * 3600000;
		item->Click += ref new RoutedEventHandler([jid, until](Object^, RoutedEventArgs^)
		{
			Act(jid, ChatAction::Mute, Services::Format::NowMs() + until);
		});
		durations->Items->Append(item);
	}
	durations->ShowAt(at);
}

void ChatListPanel::ConfirmClear(String^ jid, String^ title)
{
	Localizer &l = AppHost::Current().Localizer();
	auto dialog = ref new Windows::UI::Popups::MessageDialog(l.Format(L"SupConfirmClearChat", title));
	dialog->Commands->Append(ref new Windows::UI::Popups::UICommand(l.GetLower(L"ClearChatHistory"),
		ref new Windows::UI::Popups::UICommandInvokedHandler([jid](Windows::UI::Popups::IUICommand^)
	{
		Act(jid, sup::wire::ChatAction::Clear, 0);
	})));
	dialog->Commands->Append(ref new Windows::UI::Popups::UICommand(l.GetLower(L"Cancel")));
	dialog->CancelCommandIndex = 1;
	concurrency::create_task(dialog->ShowAsync()).then([](concurrency::task<Windows::UI::Popups::IUICommand^> t)
	{
		try
		{
			t.get();
		}
		catch (Exception^)
		{
		}
	});
}

void ChatListPanel::OnPinnedSizeChanged(Object^ sender, SizeChangedEventArgs^ e)
{
	// Three squares across the width: 19.2 at the sides, 9.6 between (each
	// tile's own right margin, the grid's right padding 9.6 less).
	auto panel = dynamic_cast<ItemsWrapGrid^>(safe_cast<GridView^>(sender)->ItemsPanelRoot);
	if (e->NewSize.Width <= 0)
	{
		return;
	}
	_tileSide = (e->NewSize.Width - 2 * 19.2 - 2 * 9.6) / 3;
	if (panel != nullptr)
	{
		panel->ItemWidth = _tileSide + 9.6;
		panel->ItemHeight = _tileSide + 9.6;
	}
	PlacePinAdd();
}

void ChatListPanel::OnPinnedLoaded(Object^ sender, RoutedEventArgs^ e)
{
	(void) e;
	_pinnedRoot = safe_cast<Grid^>(sender);
	PlacePinAdd();
}

void ChatListPanel::OnPinnedPressed(Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e)
{
	(void) sender;
	e->Handled = true;  // the tiles and the "+" tilt on their own; the row does not
}

void ChatListPanel::ShowGroups()
{
	// Grouped only with pinned chats: the tiles' row under "pinned", the rows
	// under "chats"; the headers stick to the list's top as the people tab's
	// letters do. A new source resets the scroll - so only when the mode flips
	// (the first pin, the last unpin) or the words change.
	ViewModels::ChatListModel &chats = AppHost::Current().Chats();
	Localizer &loc = AppHost::Current().Localizer();
	String^ pinnedTitle = loc.GetLower(L"SupPinnedHeader");
	const bool grouped = chats.Pinned()->Size > 0;
	if (grouped == _grouped && !(grouped && pinnedTitle != _pinnedTitle))
	{
		return;
	}
	_grouped = grouped;
	List->Margin = Thickness(0, grouped ? 0 : 9.6, 0, 0);  // a header brings its own room
	if (!grouped)
	{
		_pinnedRoot = nullptr;
		List->ItemsSource = chats.Items();
		return;
	}
	_pinnedTitle = pinnedTitle;
	auto row = ref new Platform::Collections::Vector<Object^>();
	row->Append(ref new PinnedRow(chats.Pinned()));
	auto groups = ref new Platform::Collections::Vector<Object^>();
	groups->Append(ref new ChatGroup(pinnedTitle, row));
	groups->Append(ref new ChatGroup(loc.GetLower(L"ChatsHeader"), chats.Items()));
	auto source = safe_cast<Windows::UI::Xaml::Data::CollectionViewSource^>(Resources->Lookup(L"Groups"));
	source->Source = groups;
	List->ItemsSource = source->View;
}

void ChatListPanel::PlacePinAdd()
{
	if (_pinnedRoot == nullptr || _tileSide <= 0 || _pinnedRoot->Children->Size < 2)
	{
		return;  // the row not laid out yet: its SizeChanged places it
	}
	// In the square after the last tile; none at WhatsApp's three.
	auto add = safe_cast<Button^>(_pinnedRoot->Children->GetAt(1));
	const unsigned count = AppHost::Current().Chats().Pinned()->Size;
	add->Visibility = count < 3 ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	add->MinWidth = 0;
	add->MinHeight = 0;  // the phone's Button style: 109 wide at least
	add->Width = _tileSide;
	add->Height = _tileSide;
	add->Margin = Thickness(19.2 + count * (_tileSide + 9.6), 0, 0, 0);
}

void ChatListPanel::OnPinAdd(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	// A chat from the picker's chats (or a person), pinned as the menu's "pin to top" does.
	Sup::Pages::RecipientPickerPage::Start(L"PinTitle", true, [](String^ jid, String^)
	{
		const unsigned kMaxPinned = 3;
		if (AppHost::Current().Chats().Pinned()->Size >= kMaxPinned)
		{
			Tell(AppHost::Current().Localizer().GetPlural(L"PinErrorPlural", kMaxPinned));
			return;
		}
		Act(jid, sup::wire::ChatAction::Pin, 0);
	});
}
