//
// ChatPage.xaml.cpp
//

#include "pch.h"
#include "Pages\ChatPage.xaml.h"
#include "App.xaml.h"
#include "Controls\BarRoom.h"
#include "Controls\Messages\MessageMedia.h"
#include "Controls\Motion.h"
#include "Pages\ChatInfoPage.xaml.h"
#include "Pages\LocationPage.xaml.h"
#include "Pages\MainPage.xaml.h"
#include "Views\ChatListPanel.xaml.h"
#include "Views\NameFlight.h"
#include "Data\bubblelayout.h"
#include "Data\queries.h"
#include "Data\utf.h"
#include "Pages\RecipientPickerPage.xaml.h"
#include "Services\Forwarding.h"
#include "Platform\Clipboard.h"
#include "Services\PickerContinuation.h"
#include "Services\CardSharing.h"

#include <algorithm>
#include <cwctype>
#include <limits>
#include "Services\AppHost.h"
#include "toasttag.h"

using namespace Sup::Pages;
using namespace Sup::Services;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::ViewManagement;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Media::Animation;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	const int64_t kTypingTicks = 250000000;  // 25 s without news: no longer typing
	const int64_t kFadeTicks = 2000000;      // 200 ms out, 200 ms in
	const int64_t kSearchDelayTicks = 3000000;  // the chat's search: 300 ms after the last key
	const double kMove = 0.25;               // s: "down" and the search field, in and out
	const double kDownWay = 80;              // "down" and its count, from under the input line
	const wchar_t kMoveY[] = L"(UIElement.RenderTransform).(TranslateTransform.Y)";

	String^ Str(const std::string &utf8)
	{
		const std::wstring s = sup::data::utf16(utf8);
		return ref new String(s.c_str(), static_cast<unsigned>(s.size()));
	}

	std::string Utf8(String^ s)
	{
		return sup::data::utf8(s->Data(), s->Length());
	}

	Brush^ Resource(const wchar_t *key)
	{
		return safe_cast<Brush^>(Application::Current->Resources->Lookup(ref new String(key)));
	}

	TimeSpan Ticks(int64_t ticks)
	{
		TimeSpan t;
		t.Duration = ticks;
		return t;
	}

	MenuFlyoutItem^ MenuItem(String^ text, bool enabled)
	{
		auto item = ref new MenuFlyoutItem();
		item->Text = text;
		item->IsEnabled = enabled;
		return item;
	}

	AppBarButton^ BarButton(const wchar_t *icon, String^ label)
	{
		auto bitmap = ref new BitmapIcon();
		bitmap->UriSource = ref new Uri(ref new String(L"ms-appx:///Assets/Wa/") + ref new String(icon));
		auto button = ref new AppBarButton();
		button->Icon = bitmap;
		button->Label = label;
		return button;
	}

	// A chat not in the list yet (a new chat, a group's author): the address
	// book's name, else the number - what sup.db's header will say once it exists.
	String^ ContactTitle(String^ jid)
	{
		auto contacts = AppHost::Current().Contacts().Items();
		for (unsigned i = 0; i < contacts->Size; ++i)
		{
			auto person = dynamic_cast<ContactItem^>(contacts->GetAt(i));
			if (person != nullptr && person->Jid == jid)
			{
				return person->Name;
			}
		}
		return Str(sup::data::phoneTitle(Utf8(jid)));
	}

	bool IsText(MessageItem^ item)
	{
		const sup::data::MessageKind kind = item->KindOf();
		return kind == sup::data::MessageKind::Text || kind == sup::data::MessageKind::LargeEmoji;
	}
}

void ChatPage::OpenFrom(String^ jid, TextBlock^ rowName, Point spot, Image^ rowPicture)
{
	auto frame = dynamic_cast<Windows::UI::Xaml::Controls::Frame^>(Window::Current->Content);
	if (frame == nullptr)
	{
		return;
	}
	if (!Sup::App::FadeTo([frame, jid, rowName, rowPicture]()
		{
			if (rowName != nullptr)
			{
				rowName->Opacity = 1;  // hidden under its flying twin; its page is faded out by now
			}
			if (rowPicture != nullptr)
			{
				Sup::Views::NameFlight::BoxOf(rowPicture)->Opacity = 1;  // as the name
			}
			if (!frame->Navigate(ChatPage::typeid, jid))
			{
				Sup::Views::NameFlight::Cancel();
			}
		}))
	{
		return;  // a fade is already on its way (a second tap)
	}
	if (rowName != nullptr && rowName->ActualWidth > 0)
	{
		Sup::Views::NameFlight::Leave(rowName, spot, jid, rowPicture);
	}
}

ChatPage::ChatPage()
	: _jid(L""), _selecting(false), _searching(false), _foundAt(0), _readOnly(false), _keyboard(0), _keyboardRoom(0), _barClosed(0),
	  _downShown(false), _activity(false), _groupOnline(0),
	  _modelSubscription(0), _presenceSubscription(0),
	  _languageSubscription(0), _emojiShown(false)
{
	InitializeComponent();
	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->Attach();
		}
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->Detach();
		}
	});
	_searchDelay = ref new DispatcherTimer();
	_searchDelay->Interval = Ticks(kSearchDelayTicks);
	_searchDelay->Tick += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->_searchDelay->Stop();
			self->Search();
		}
	});
	_typingTimer = ref new DispatcherTimer();
	_typingTimer->Interval = Ticks(kTypingTicks);
	_typingTimer->Tick += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->_typingTimer->Stop();
			self->_presence = nullptr;
			self->_activity = false;
			self->ShowSubtitle();
		}
	});
	// The list goes up and down with the reply line's edge (ChatInputPanel::SetReply).
	Messages->RenderTransform = ref new TranslateTransform();
	Input->MovesWith = Messages;
	// A bubble swiped right: an answer to it, as the menu's "reply".
	Messages->Swiped = [weak](MessageItem^ item)
	{
		ChatPage^ self = weak.Resolve<ChatPage>();
		if (self != nullptr && !self->_readOnly && !self->_selecting)
		{
			self->Input->SetReply(item, self->AuthorOf(item));
			self->SetAttach(false, false);
			self->Input->FocusText();
		}
	};
	Messages->DownChanged = [weak]()
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->ShowDown();
		}
	};
	Messages->Held = [weak](MessageItem^ item, FrameworkElement^ bubble)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->OnHeld(item, bubble);
		}
	};
	Input->RecordingChanged = [weak]()
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->ShowDown();
		}
	};
	Input->TextChanged = [weak]()
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->UpdateSend();
		}
	};
	Input->VoiceReady = [weak](const std::wstring &ogg)
	{
		ChatPage^ self = weak.Resolve<ChatPage>();
		if (self != nullptr && !self->_readOnly)
		{
			AppHost::Current().Client().SendMedia(Utf8(self->_jid), sup::data::utf8(ogg.data(), ogg.size()),
				static_cast<int>(sup::data::MsgType::Voice), std::string());
			self->Messages->ScrollToBottom();
		}
	};
	Messages->SelectionChanged = [weak]()
	{
		ChatPage^ self = weak.Resolve<ChatPage>();
		if (self != nullptr && self->_selecting)
		{
			const size_t count = self->Messages->Selected().size();
			const bool any = count > 0;
			self->_forwardSelected->IsEnabled = any && count <= 10;  // 2.16's select mode: at most 10
			self->_copySelected->IsEnabled = any;
			self->_deleteSelected->IsEnabled = any;
		}
	};
}

void ChatPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	String^ jid = dynamic_cast<String^>(e->Parameter);
	if (jid == nullptr)
	{
		jid = L"";
	}
	// Hidden while its twin flies in from the chat's row (shown by Arrive, at
	// Loaded); shown again after a Back that took it away (NameFlight::Return).
	ChatTitle->Opacity = Sup::Views::NameFlight::Flying() ? 0 : 1;
	ChatAvatarBox->Opacity = ChatTitle->Opacity;  // the picture goes with the name
	if (e->NavigationMode == NavigationMode::Back && jid == _jid)
	{
		return;  // back from a page on top of it: the chat is still open
	}
	// The box's text stays with the chat it was written in.
	if (!_jid->IsEmpty())
	{
		_drafts[std::wstring(_jid->Data())] = std::wstring(Input->Text()->Data());
	}
	_jid = jid;
	SetSearching(false);
	auto draft = _drafts.find(std::wstring(_jid->Data()));
	Input->SetText(draft != _drafts.end() ? ref new String(draft->second.c_str()) : ref new String(L""));
	Input->SetReply(nullptr, nullptr);
	SetAttach(false, false);
	// The row's title and count at once; the header follows from sup.db.
	ChatItem^ row = AppHost::Current().Chats().Find(_jid);
	ChatTitle->Text = row != nullptr ? row->Title : ContactTitle(_jid);
	_presence = nullptr;
	_activity = false;
	_groupOnline = 0;
	_avatarUri = nullptr;
	ChatAvatar->Source = nullptr;
	_typingTimer->Stop();
	ChatSubtitle->Opacity = 1;
	ReadOnlyPanel->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	AppHost::Current().Messages().Open(Utf8(_jid), row != nullptr ? row->Unread : 0);
	ShowSubtitle();
	// Its toast goes from the action center: supd shows it, only the app may
	// remove it (Shared/toasttag.h). None there is no error.
	try
	{
		Windows::UI::Notifications::ToastNotificationManager::History->Remove(
			ref new String(sup::toast::tagFor(Utf8(_jid)).c_str()), ref new String(sup::toast::kGroup));
	}
	catch (Exception^ ex)
	{
		OutputDebugStringW((L"ChatPage: toast not removed: " + ex->Message + L"\n")->Data());
	}
}

void ChatPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	_drafts[std::wstring(_jid->Data())] = std::wstring(Input->Text()->Data());
	// Back to another chat on this same page: OnNavigatedTo opens it.
	if (e->NavigationMode == NavigationMode::Back && e->SourcePageType.Name != ChatPage::typeid->FullName)
	{
		AppHost::Current().Messages().Close();
		_typingTimer->Stop();
	}
}

void ChatPage::Attach()
{
	if (_modelSubscription != 0)
	{
		return;
	}
	AppHost &host = AppHost::Current();
	host.Voice().SetElement(VoiceElement);
	WeakReference weak(this);
	_modelSubscription = host.Messages().Subscribe([weak]()
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->ShowHeader();
			self->RevealWanted();
		}
	});
	_presenceSubscription = host.Client().SubscribePresence([weak](const sup::wire::Presence &p)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->OnPresence(p);
		}
	});
	_languageSubscription = host.Localizer().Subscribe([weak]()
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->ShowHeader();
			if (self->_attachPanel != nullptr)
			{
				self->_attachPanel->Refresh();
			}
		}
	});
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		ChatPage^ self = weak.Resolve<ChatPage>();
		if (self == nullptr)
		{
			return;
		}
		if (self->_searching)
		{
			args->Handled = true;  // Back ends the chat's search first
			self->SetSearching(false);
		}
		else if (self->_selecting)
		{
			args->Handled = true;  // Back leaves the selection first (2.16's OnBackKeyPress)
			self->SetSelecting(false);
		}
		else if (self->Input->AttachShown())
		{
			args->Handled = true;  // then the attach panel
			self->SetAttach(false);
		}
		else if (self->Frame != nullptr && self->Frame->CanGoBack)
		{
			// Out as it came in: a fade, not the frame's turnstile - and to the
			// main page, the title back into the chat's row (ChatListPanel lands it).
			args->Handled = true;
			auto frame = self->Frame;
			auto stack = frame->BackStack;
			const bool toMain = stack->Size > 0
				&& stack->GetAt(stack->Size - 1)->SourcePageType.Name == MainPage::typeid->FullName;
			if (Sup::App::FadeTo([frame]()
				{
					if (frame->CanGoBack)
					{
						frame->GoBack();
					}
				}) && toMain)
			{
				Sup::Views::NameFlight::Return(self->ChatTitle, self->_jid, self->ChatAvatar);
			}
		}
	});
	// Each screen sets the status bar when it comes (spec §7.5): shown.
	concurrency::create_task(StatusBar::GetForCurrentView()->ShowAsync()).then([](concurrency::task<void> t)
	{
		try
		{
			t.get();
		}
		catch (Exception^)
		{
		}
	});
	auto pane = Windows::UI::ViewManagement::InputPane::GetForCurrentView();
	_showingToken = pane->Showing += ref new TypedEventHandler<InputPane^, InputPaneVisibilityEventArgs^>(
		[weak](InputPane^, InputPaneVisibilityEventArgs^ args)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			args->EnsuredFocusedElementInView = true;  // the page makes its own room
			self->OnKeyboard(true, args->OccludedRect);
		}
	});
	_hidingToken = pane->Hiding += ref new TypedEventHandler<InputPane^, InputPaneVisibilityEventArgs^>(
		[weak](InputPane^, InputPaneVisibilityEventArgs^ args)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			args->EnsuredFocusedElementInView = true;
			self->OnKeyboard(false, Rect());
			// The keyboard's own Back, and nothing looked for: the search goes with it.
			if (self->_searching && self->SearchBox->Text->IsEmpty())
			{
				self->SetSearching(false);
			}
		}
	});
	// The bar opened by its dots grows over the page's bottom: the page ends on it.
	auto bar = safe_cast<CommandBar^>(BottomAppBar);
	auto fit = ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->FitBottom(true);
		}
	});
	_barOpenedToken = bar->Opened += fit;
	_barClosedToken = bar->Closed += fit;
	_barSizedToken = bar->SizeChanged += ref new SizeChangedEventHandler([weak](Object^, SizeChangedEventArgs^)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->FitBottom(true);
		}
	});
	_boundsToken = ApplicationView::GetForCurrentView()->VisibleBoundsChanged +=
		ref new TypedEventHandler<ApplicationView^, Object^>([weak](ApplicationView^, Object^)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->FitBottom(true);
		}
	});
	ShowHeader();
	ShowBar();
	Sup::Views::NameFlight::Arrive(ChatTitle, ChatAvatarBox);
}

void ChatPage::Detach()
{
	if (_modelSubscription == 0)
	{
		return;
	}
	AppHost &host = AppHost::Current();
	host.Messages().Unsubscribe(_modelSubscription);
	host.Voice().SetElement(nullptr);
	Input->CancelRecording();
	host.Client().UnsubscribePresence(_presenceSubscription);
	host.Localizer().Unsubscribe(_languageSubscription);
	HardwareButtons::BackPressed -= _backToken;
	auto pane = Windows::UI::ViewManagement::InputPane::GetForCurrentView();
	pane->Showing -= _showingToken;
	pane->Hiding -= _hidingToken;
	auto bar = safe_cast<CommandBar^>(BottomAppBar);
	bar->Opened -= _barOpenedToken;
	bar->Closed -= _barClosedToken;
	bar->SizeChanged -= _barSizedToken;
	ApplicationView::GetForCurrentView()->VisibleBoundsChanged -= _boundsToken;
	OnKeyboard(false, Rect());
	_modelSubscription = _presenceSubscription = _languageSubscription = 0;
	SetSelecting(false);
}

void ChatPage::ShowHeader()
{
	AppHost &host = AppHost::Current();
	const sup::data::ChatHeader &h = host.Messages().Header();
	if (h.chatId != 0)
	{
		ChatTitle->Text = Str(h.title);
	}
	ShowAvatar();
	// Channels take no messages; nor a group we are no longer in.
	const bool channel = h.kind == sup::data::ChatKind::Newsletter;
	const bool readOnly = h.chatId != 0 && (channel || !h.member);
	ReadOnlyPanel->Visibility = readOnly ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	Input->Visibility = readOnly ? Windows::UI::Xaml::Visibility::Collapsed : Windows::UI::Xaml::Visibility::Visible;
	if (readOnly != _readOnly)
	{
		_readOnly = readOnly;
		ShowBar();
	}
	if (readOnly)
	{
		ReadOnlyText->Text = host.Localizer().Get(channel ? L"SupChannelReadOnly" : L"ReadOnlyGroupHelpText");
	}
	ShowSubtitle();
}

void ChatPage::ShowSubtitle()
{
	AppHost &host = AppHost::Current();
	Messages->SetTyping(_activity ? _presence : nullptr);
	const sup::data::ChatHeader &h = host.Messages().Header();
	const bool group = h.kind == sup::data::ChatKind::Group;
	// SupRT: no 2.16 "tap for info" tip - the header shows who is online, as
	// messengers do; a group, its count and how many of it are online.
	if (_presence != nullptr)
	{
		SetSubtitle(_presence, _activity);
		return;
	}
	if (!group || h.memberCount == 0)
	{
		// Not known yet (or hidden by them): no line - the modern Metro title
		// says nothing rather than 2.16's "tap for contact info".
		SetSubtitle(ref new String(L""), false);
		return;
	}
	Localizer &loc = host.Localizer();
	String^ text = loc.GetPlural(L"NumParticipantsPlural", h.memberCount);
	if (_groupOnline > 0)
	{
		text += L", " + loc.Format(L"SupGroupOnline", _groupOnline.ToString());
	}
	SetSubtitle(text, false);
}

void ChatPage::SetSubtitle(String^ text, bool activity)
{
	// Modern Metro: the state is always the accent's text colour (the
	// artifact's ".acc"), typing as anything else.
	(void) activity;
	if (text == ChatSubtitle->Text && _fade == nullptr)
	{
		return;
	}
	if (_fade != nullptr)
	{
		_fade->Stop();
		_fade = nullptr;
	}
	if (ChatSubtitle->Text->IsEmpty() || text->IsEmpty())
	{
		// Nothing to fade from, or to: the line comes or goes at once (the
		// name then stands alone, in the middle of the title).
		ChatSubtitle->Text = text;
		ChatSubtitle->Opacity = 1;
		ChatSubtitle->Visibility = text->IsEmpty() ? Windows::UI::Xaml::Visibility::Collapsed
			: Windows::UI::Xaml::Visibility::Visible;
		return;
	}
	// ChatItemViewModel's subtitle change: out 200 ms, the new text, in 200 ms.
	auto out = ref new DoubleAnimation();
	out->To = 0.0;
	out->Duration = Duration(Ticks(kFadeTicks));
	Storyboard::SetTarget(out, ChatSubtitle);
	Storyboard::SetTargetProperty(out, L"Opacity");
	_fade = ref new Storyboard();
	_fade->Children->Append(out);
	WeakReference weak(this);
	_fade->Completed += ref new EventHandler<Object^>([weak, text](Object^, Object^)
	{
		ChatPage^ self = weak.Resolve<ChatPage>();
		if (self == nullptr)
		{
			return;
		}
		self->ChatSubtitle->Text = text;
		auto in = ref new DoubleAnimation();
		in->To = 1.0;
		in->Duration = Duration(Ticks(kFadeTicks));
		Storyboard::SetTarget(in, self->ChatSubtitle);
		Storyboard::SetTargetProperty(in, L"Opacity");
		auto board = ref new Storyboard();
		board->Children->Append(in);
		self->_fade = nullptr;
		board->Begin();
	});
	_fade->Begin();
}

void ChatPage::OnPresence(const sup::wire::Presence &p)
{
	if (Str(p.jid) != _jid)
	{
		return;
	}
	AppHost &host = AppHost::Current();
	Localizer &loc = host.Localizer();
	const bool group = host.Messages().Header().kind == sup::data::ChatKind::Group;
	const bool composing = p.state == "composing", recording = p.state == "recording";
	if (composing || recording)
	{
		// PresenceState 2.16: "typing..." / "recording audio..."; in a group,
		// "<name> is typing..." with the participant.
		if (group && !p.participant.empty())
		{
			_presence = loc.Format(composing ? L"UserIsTyping" : L"UserIsRecording", Str(sup::data::phoneTitle(p.participant)));
		}
		else
		{
			_presence = loc.Get(composing ? L"Typing" : L"ComposingAudio");
		}
		_activity = true;
		_typingTimer->Stop();
		_typingTimer->Start();
	}
	else
	{
		_typingTimer->Stop();
		_activity = false;
		if (group)
		{
			_presence = nullptr;  // a group's subtitle is its count and who is online
			if (p.online >= 0)
			{
				_groupOnline = p.online;
			}
		}
		else if (p.state == "available")
		{
			_presence = loc.Get(L"Online");
		}
		else
		{
			String^ seen = host.Format().LastSeen(p.lastSeen);
			_presence = seen->IsEmpty() ? nullptr : loc.Format(L"LastSeen", seen);
		}
	}
	ShowSubtitle();
}

void ChatPage::OnHeld(MessageItem^ item, FrameworkElement^ bubble)
{
	if (_selecting)
	{
		return;
	}
	Localizer &loc = AppHost::Current().Localizer();
	const sup::data::MessageRow &row = item->Row();
	const sup::data::MessageKind kind = item->KindOf();
	const bool real = kind != sup::data::MessageKind::Revoked && kind != sup::data::MessageKind::Unsupported;
	WeakReference weak(this);
	auto menu = ref new MenuFlyout();
	// Star / unstar (protocol 21) goes through WhatsApp: not while offline.
	{
		AppHost &host = AppHost::Current();
		const bool online = host.Client().IsReady() && host.Client().CurrentState().conn == sup::wire::Conn::Open;
		const bool starred = item->Starred;
		MenuFlyoutItem^ star = MenuItem(loc.Get(starred ? L"UnstarLower" : L"StarLower"), real && online);
		const int64_t id = item->Id();
		star->Click += ref new RoutedEventHandler([id, starred](Object^, RoutedEventArgs^)
		{
			AppHost::Current().Client().StarMessage(id, !starred, [](const sup::wire::Reply &reply)
			{
				if (!reply.ok())
				{
					concurrency::create_task((ref new Windows::UI::Popups::MessageDialog(
						AppHost::Current().Localizer().Get(L"SupChatActionFailed")))->ShowAsync())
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
			});
		});
		menu->Items->Append(star);
	}
	if (real && !_readOnly)
	{
		MenuFlyoutItem^ reply = MenuItem(loc.Get(L"ReplyToMessage"), true);
		reply->Click += ref new RoutedEventHandler([weak, item](Object^, RoutedEventArgs^)
		{
			if (ChatPage^ self = weak.Resolve<ChatPage>())
			{
				self->Input->SetReply(item, self->AuthorOf(item));
				self->SetAttach(false, false);
				self->Input->FocusText();
			}
		});
		menu->Items->Append(reply);
	}
	if (IsText(item))
	{
		MenuFlyoutItem^ copy = MenuItem(loc.Get(L"Copy"), true);
		copy->Click += ref new RoutedEventHandler([weak, item](Object^, RoutedEventArgs^)
		{
			if (ChatPage^ self = weak.Resolve<ChatPage>())
			{
				self->Copy(std::vector<MessageItem^>(1, item));
			}
		});
		menu->Items->Append(copy);
	}
	MenuFlyoutItem^ remove = MenuItem(loc.Get(L"Delete"), true);
	remove->Click += ref new RoutedEventHandler([weak, item](Object^, RoutedEventArgs^)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->ConfirmDelete(std::vector<MessageItem^>(1, item));
		}
	});
	menu->Items->Append(remove);
	if (sup::data::canForward(row))
	{
		MenuFlyoutItem^ forward = MenuItem(loc.Get(L"Forward"), true);
		forward->Click += ref new RoutedEventHandler([weak, item](Object^, RoutedEventArgs^)
		{
			if (ChatPage^ self = weak.Resolve<ChatPage>())
			{
				self->Forward(std::vector<MessageItem^>(1, item));
			}
		});
		menu->Items->Append(forward);
	}
	// Someone else's message in a group: a chat with its author.
	if (item->IsGroup() && !row.fromMe && !row.senderJid.empty())
	{
		String^ jid = Str(row.senderJid);
		MenuFlyoutItem^ open = MenuItem(loc.Format(L"OpenSender", item->Author), true);
		open->Click += ref new RoutedEventHandler([weak, jid](Object^, RoutedEventArgs^)
		{
			if (ChatPage^ self = weak.Resolve<ChatPage>())
			{
				self->OpenChat(jid);
			}
		});
		menu->Items->Append(open);
	}
	if (row.fromMe && real)
	{
		menu->Items->Append(MenuItem(loc.Get(L"MessageDetails"), false));  // MessageDetailPage: U5
	}
	// The phone puts a menu above its target, or below it when there is no room
	// above - down to the window's bottom, which is under the app bar and the
	// navigation bar (Controls/BarRoom): a tall bubble's menu went there. So
	// the target is a line inside the page, at the bubble's bottom: the menu
	// stands on it, or hangs from it where it would not fit above.
	const double room = LayoutRoot->ActualHeight;
	const double height = 30 + 56.0 * menu->Items->Size;  // the phone's menu, a little over (4 items: 241.5)
	const Point bottom = bubble->TransformToVisual(LayoutRoot)->TransformPoint(Point(0, static_cast<float>(bubble->ActualHeight)));
	double line = (std::min)(room, static_cast<double>(bottom.Y));
	if (line < height)
	{
		line = (std::min)(line, room - height);  // it will hang: not past the page's bottom
	}
	MenuAnchor->Margin = Thickness(0, (std::max)(0.0, line), 0, 0);
	MenuAnchor->UpdateLayout();
	menu->ShowAt(MenuAnchor);
}

void ChatPage::ShowBar()
{
	// The page's one CommandBar, its commands made again (MainPage.xaml.h: a
	// replaced BottomAppBar hides for good on WP8.1).
	auto bar = safe_cast<CommandBar^>(BottomAppBar);
	Localizer &loc = AppHost::Current().Localizer();
	bar->PrimaryCommands->Clear();
	bar->SecondaryCommands->Clear();
	WeakReference weak(this);
	if (_searching)
	{
		// Through what the chat's search found, newest first: older is further on.
		auto older = ref new AppBarButton();
		auto up = ref new SymbolIcon(Symbol::Up);
		older->Icon = up;
		older->Label = loc.GetLower(L"SupSearchOlder");
		older->IsEnabled = _foundAt + 1 < static_cast<int>(_found.size());
		older->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
		{
			if (ChatPage^ self = weak.Resolve<ChatPage>())
			{
				self->StepFound(1);
			}
		});
		auto newer = ref new AppBarButton();
		auto down = ref new SymbolIcon(Symbol::Up);
		auto turn = ref new RotateTransform();
		turn->Angle = 180;
		down->RenderTransform = turn;
		down->RenderTransformOrigin = Point(0.5, 0.5);
		newer->Icon = down;
		newer->Label = loc.GetLower(L"SupSearchNewer");
		newer->IsEnabled = _foundAt > 0;
		newer->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
		{
			if (ChatPage^ self = weak.Resolve<ChatPage>())
			{
				self->StepFound(-1);
			}
		});
		bar->PrimaryCommands->Append(older);
		bar->PrimaryCommands->Append(newer);
		return;
	}
	if (_selecting)
	{
		// InitSelectModeAppBar: forward, copy, delete.
		_forwardSelected = BarButton(L"forward.png", loc.GetLower(L"Forward"));
		_copySelected = BarButton(L"copy.png", loc.GetLower(L"Copy"));
		_deleteSelected = BarButton(L"delete.png", loc.GetLower(L"Delete"));
		_forwardSelected->IsEnabled = false;
		_copySelected->IsEnabled = false;
		_deleteSelected->IsEnabled = false;
		_forwardSelected->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
		{
			if (ChatPage^ self = weak.Resolve<ChatPage>())
			{
				self->Forward(self->Messages->Selected());
			}
		});
		_copySelected->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
		{
			if (ChatPage^ self = weak.Resolve<ChatPage>())
			{
				std::vector<MessageItem^> items = self->Messages->Selected();
				self->SetSelecting(false);
				self->Copy(items);
			}
		});
		_deleteSelected->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
		{
			if (ChatPage^ self = weak.Resolve<ChatPage>())
			{
				self->ConfirmDelete(self->Messages->Selected());
			}
		});
		bar->PrimaryCommands->Append(_forwardSelected);
		bar->PrimaryCommands->Append(_copySelected);
		bar->PrimaryCommands->Append(_deleteSelected);
		return;
	}
	// The default bar: send, attach, emoji (WhatsApp's keyboard, Views/EmojiPanel)
	// - attach and emoji show the keyboard's button while their panel is open.
	_send = BarButton(L"sendmsg.png", loc.GetLower(L"Send"));
	_send->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->Send();
		}
	});
	_attach = BarButton(Input->AttachShown() ? L"keyboard.png" : L"attachment.png", loc.GetLower(L"Attach"));
	_attach->IsEnabled = !_readOnly;
	_attach->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		ChatPage^ self = weak.Resolve<ChatPage>();
		if (self == nullptr)
		{
			return;
		}
		if (self->Input->AttachShown())
		{
			self->SetAttach(false, false);  // the keyboard button: the keyboard back
			self->Input->FocusText();
		}
		else
		{
			self->SetAttach(true);
		}
	});
	_emoji = BarButton(_emojiShown ? L"keyboard.png" : L"emoji.png", loc.GetLower(L"Emoji"));
	_emoji->IsEnabled = !_readOnly;
	_emoji->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		ChatPage^ self = weak.Resolve<ChatPage>();
		if (self == nullptr)
		{
			return;
		}
		if (self->_emojiShown)
		{
			self->SetEmoji(false, false);
			self->Input->FocusText();  // the keyboard button: the keyboard back
		}
		else
		{
			self->SetEmoji(true);
		}
	});
	// The chat's own search (spec M §6.3), fourth.
	AppBarButton^ search = BarButton(L"search.png", loc.GetLower(L"Search"));
	search->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->SetSearching(true);
		}
	});
	bar->PrimaryCommands->Append(_send);
	bar->PrimaryCommands->Append(_attach);
	bar->PrimaryCommands->Append(_emoji);
	bar->PrimaryCommands->Append(search);
	UpdateSend();
	// The call and the video call stand in the title (spec M §6.3), a person's
	// chat only - told by the jid, which is known before the header.
	std::wstring jid(_jid != nullptr ? _jid->Data() : L"");
	const bool person = (jid.size() > 15 && jid.compare(jid.size() - 15, 15, L"@s.whatsapp.net") == 0) ||
		(jid.size() > 4 && jid.compare(jid.size() - 4, 4, L"@lid") == 0);
	CallButtons->Visibility = person ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	const bool calls = AppHost::Current().CallsAvailable() && !_readOnly;
	CallButton->IsEnabled = calls;
	VideoButton->IsEnabled = calls;
	// Its menu (spec M §6.3): info, media, mute or unmute, select messages, clear.
	const bool group = AppHost::Current().Messages().Header().kind == sup::data::ChatKind::Group;
	auto info = ref new AppBarButton();
	info->Label = loc.GetLower(group ? L"GroupInfo" : L"Info");
	info->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->ShowInfo();
		}
	});
	bar->SecondaryCommands->Append(info);
	auto media = ref new AppBarButton();
	media->Label = loc.GetLower(L"Media");
	media->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			ChatInfoPage::OpenOnMedia();
			self->ShowInfo();
		}
	});
	bar->SecondaryCommands->Append(media);
	// Mute and clear go through WhatsApp: not while offline (ChatListPanel's rule).
	AppHost &host = AppHost::Current();
	const bool online = host.Client().IsReady() && host.Client().CurrentState().conn == sup::wire::Conn::Open;
	ChatItem^ row = host.Chats().Find(_jid);
	const bool muted = row != nullptr && row->Muted;
	auto mute = ref new AppBarButton();
	mute->Label = loc.GetLower(muted ? L"Unmute" : L"MuteTitle");
	mute->IsEnabled = online && !_readOnly;
	mute->Click += ref new RoutedEventHandler([weak, muted](Object^, RoutedEventArgs^)
	{
		ChatPage^ self = weak.Resolve<ChatPage>();
		if (self == nullptr)
		{
			return;
		}
		if (muted)
		{
			AppHost::Current().Client().ChatAction(Utf8(self->_jid), sup::wire::ChatAction::Mute, 0,
				[](const sup::wire::Reply &) {});
		}
		else
		{
			Views::ChatListPanel::ShowMuteMenu(self->_jid, self->TopBanner);
		}
	});
	bar->SecondaryCommands->Append(mute);
	auto select = ref new AppBarButton();
	select->Label = loc.GetLower(L"SelectMessages");
	select->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->SetSelecting(true);
		}
	});
	bar->SecondaryCommands->Append(select);
	auto clear = ref new AppBarButton();
	clear->Label = loc.GetLower(L"ClearChatHistory");
	clear->IsEnabled = online;
	clear->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			Views::ChatListPanel::ConfirmClear(self->_jid, self->ChatTitle->Text);
		}
	});
	bar->SecondaryCommands->Append(clear);
}

// The header's picture: the chat's 64x64 one, or WhatsApp's default for its kind.
void ChatPage::ShowAvatar()
{
	const sup::data::ChatHeader &h = AppHost::Current().Messages().Header();
	String^ uri = !h.avatarPath.empty() ? Sup::Controls::LocalUri(h.avatarPath) : nullptr;
	if (uri == _avatarUri && ChatAvatar->Source != nullptr)
	{
		return;
	}
	_avatarUri = uri;
	if (uri == nullptr)
	{
		auto fallback = ref new Windows::UI::Xaml::Media::Imaging::BitmapImage();
		fallback->UriSource = ref new Uri(h.kind == sup::data::ChatKind::Group ? L"ms-appx:///Assets/Wa/default-group-icon.png"
			: L"ms-appx:///Assets/Wa/default-contact-icon.png");
		ChatAvatar->Source = fallback;
		return;
	}
	WeakReference weak(this);
	const double scale = Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel;
	Sup::Controls::DecodePicture(uri, static_cast<int>(35.2 * scale + 0.5), [weak, uri](Windows::UI::Xaml::Media::ImageSource^ image)
	{
		ChatPage^ self = weak.Resolve<ChatPage>();
		if (self != nullptr && image != nullptr && self->_avatarUri == uri)
		{
			self->ChatAvatar->Source = image;
		}
	});
}

namespace
{
	int64_t s_wanted = 0;  // ShowMessage's message, until it is shown; UI thread only
	const int kSearchMost = 200;
}

void ChatPage::ShowMessage(String^ jid, int64_t msgId)
{
	s_wanted = msgId;
	App::ShowChat(jid);
}

void ChatPage::RevealWanted()
{
	ViewModels::MessageModel &model = AppHost::Current().Messages();
	if (s_wanted == 0 || model.IsLoading() || model.Items()->Size == 0)
	{
		return;  // the next change comes when the latest are in
	}
	const int64_t wanted = s_wanted;
	s_wanted = 0;
	WeakReference weak(this);
	model.RevealOlder(wanted, [weak](MessageItem^ item)
	{
		ChatPage^ self = weak.Resolve<ChatPage>();
		if (self != nullptr && item != nullptr)
		{
			self->Messages->Reveal(item);
		}
	});
}

// The chat's own search (spec M §6.3): a field in the title's place; the bar
// goes older / newer through what it finds, each found message brought into
// the list (RevealOlder) and lit. Back, or another chat, ends it.
void ChatPage::SetSearching(bool on)
{
	if (on == _searching)
	{
		return;
	}
	_searching = on;
	// The field drops over the title and goes back up; the end values are the
	// local ones, the board holds the start (spec M §8.3).
	if (_searchBoard != nullptr)
	{
		_searchBoard->Stop();
	}
	const double way = TopBanner->ActualHeight;
	_searchBoard = ref new Storyboard();
	if (on)
	{
		SearchBar->Visibility = Windows::UI::Xaml::Visibility::Visible;
		Controls::Motion::AddSlide(_searchBoard, SearchBody, ref new String(kMoveY), -way, 0, 0, kMove);
	}
	else
	{
		Controls::Motion::AddSlideAway(_searchBoard, SearchBody, ref new String(kMoveY), 0, -way, 0, kMove);
	}
	{
		WeakReference weakPage(this);
		Storyboard^ board = _searchBoard;
		board->Completed += ref new EventHandler<Object^>([weakPage, board, on](Object^, Object^)
		{
			ChatPage^ self = weakPage.Resolve<ChatPage>();
			if (self == nullptr || self->_searchBoard != board)
			{
				return;  // another one took over
			}
			board->Stop();
			self->_searchBoard = nullptr;
			if (!on)
			{
				self->SearchBar->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
			}
		});
		board->Begin();
	}
	_found.clear();
	_foundAt = 0;
	sup::data::cancelJob(_searchJob);
	if (on)
	{
		SetAttach(false, false);
		SearchBox->Text = L"";
		SearchCount->Text = L"";
		SearchBox->Focus(Windows::UI::Xaml::FocusState::Programmatic);
	}
	else
	{
		_searchDelay->Stop();
	}
	ShowBar();
}

void ChatPage::OnSearchSized(Object^ sender, SizeChangedEventArgs^ e)
{
	(void) sender;
	SearchClip->Rect = Rect(0, 0, e->NewSize.Width, e->NewSize.Height);
}

void ChatPage::OnSearchChanged(Object^ sender, TextChangedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_searchDelay->Stop();
	_searchDelay->Start();
}

void ChatPage::Search()
{
	AppHost &host = AppHost::Current();
	sup::data::cancelJob(_searchJob);
	_searchJob = sup::data::newJobToken();
	_found.clear();
	_foundAt = 0;
	const std::string words = Utf8(SearchBox->Text);
	if (words.find_first_not_of(" \t\r\n") == std::string::npos)
	{
		SearchCount->Text = L"";
		ShowBar();
		return;
	}
	const std::string jid = Utf8(_jid);
	WeakReference weak(this);
	host.Reader().run(_searchJob, [weak, words, jid](sqlite3 *db) -> std::function<void()>
	{
		std::vector<sup::data::FoundMessage> found;
		std::string error;
		if (!sup::data::searchMessages(db, words, jid, kSearchMost, &found, &error))
		{
			OutputDebugStringA(("ChatPage: " + error + "\n").c_str());
			return std::function<void()>();
		}
		return [weak, found]()
		{
			ChatPage^ self = weak.Resolve<ChatPage>();
			if (self == nullptr || !self->_searching)
			{
				return;
			}
			for (size_t i = 0; i < found.size(); ++i)
			{
				self->_found.push_back(found[i].msgId);  // newest first
			}
			self->ShowFound();
			self->ShowBar();
		};
	}, []() {});
}

void ChatPage::StepFound(int by)
{
	const int next = _foundAt + by;
	if (next < 0 || next >= static_cast<int>(_found.size()))
	{
		return;
	}
	_foundAt = next;
	ShowFound();
	ShowBar();
}

void ChatPage::ShowFound()
{
	if (_found.empty())
	{
		SearchCount->Text = AppHost::Current().Localizer().Get(L"SupSearchNone");
		return;
	}
	SearchCount->Text = (_foundAt + 1).ToString() + L"/" + static_cast<int>(_found.size()).ToString();
	WeakReference weak(this);
	AppHost::Current().Messages().RevealOlder(_found[_foundAt], [weak](MessageItem^ item)
	{
		ChatPage^ self = weak.Resolve<ChatPage>();
		if (self != nullptr && item != nullptr)
		{
			self->Messages->Reveal(item);
		}
	});
}

// 2.16's TopBanner tap and the menu's "info": the person's or the group's page.
void ChatPage::ShowInfo()
{
	if (Frame != nullptr && !_selecting)
	{
		// The page flies out of this header: no frame turnstile, this page kept as
		// a picture under it (App::Seamless).
		ChatInfoPage::Morph(ChatAvatar, ChatTitle, ChatAvatar->Source, _presence);
		auto frame = Frame;
		String^ jid = _jid;
		App::Seamless([frame, jid]() { frame->Navigate(ChatInfoPage::typeid, jid); });
	}
}

void ChatPage::OnBannerTapped(Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	ShowInfo();
}

void ChatPage::OnCall(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	AppHost::Current().Calls().Place(Utf8(_jid));
}

void ChatPage::OnDown(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Messages->ScrollToBottom();
}

void ChatPage::ShowDown()
{
	const int count = Messages->NewBelow();
	DownCount->Visibility = count > 0 ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	DownCount->Text = count.ToString();
	// Not while a voice note records: the lock's ring comes up in its place.
	const bool shown = (Messages->IsFar() || count > 0) && !Input->Recording();
	if (shown == _downShown)
	{
		return;
	}
	_downShown = shown;
	// Up from under the input line, and back under it (the end values local,
	// the board holding the start: spec M §8.3).
	if (_downBoard != nullptr)
	{
		_downBoard->Stop();
	}
	_downBoard = ref new Storyboard();
	if (shown)
	{
		DownPanel->Visibility = Windows::UI::Xaml::Visibility::Visible;
		Controls::Motion::AddSlide(_downBoard, DownPanel, ref new String(kMoveY), kDownWay, 0, 0, kMove);
	}
	else
	{
		Controls::Motion::AddSlideAway(_downBoard, DownPanel, ref new String(kMoveY), 0, kDownWay, 0, kMove);
	}
	WeakReference weak(this);
	Storyboard^ board = _downBoard;
	board->Completed += ref new EventHandler<Object^>([weak, board, shown](Object^, Object^)
	{
		ChatPage^ self = weak.Resolve<ChatPage>();
		if (self == nullptr || self->_downBoard != board)
		{
			return;  // another one took over
		}
		board->Stop();
		self->_downBoard = nullptr;
		if (!shown)
		{
			self->DownPanel->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		}
	});
	board->Begin();
}

void ChatPage::OnVideoCall(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	AppHost::Current().Calls().Place(Utf8(_jid), true);
}

void ChatPage::SetSelecting(bool on)
{
	if (on == _selecting)
	{
		return;
	}
	_selecting = on;
	Messages->SetSelecting(on);
	ShowBar();
}

void ChatPage::Copy(const std::vector<MessageItem^> &items)
{
	// One text as it is; several as 2.16's CopyMessages_Click: "<time>: <who>:
	// <text>" a line each, texts only (the time is the bubble's).
	AppHost &host = AppHost::Current();
	std::wstring text;
	int texts = 0;
	for (size_t i = 0; i < items.size(); ++i)
	{
		if (!IsText(items[i]))
		{
			continue;
		}
		const std::wstring body = sup::data::utf16(items[i]->Row().text);
		if (items.size() == 1)
		{
			text = body;
		}
		else
		{
			String^ who = items[i]->FromMe ? host.Localizer().Get(L"You")
				: !items[i]->Author->IsEmpty() ? items[i]->Author : ChatTitle->Text;
			if (texts > 0)
			{
				text += L"\n";
			}
			text += std::wstring(items[i]->Time->Data()) + L": " + who->Data() + L": " + body;
		}
		++texts;
	}
	if (texts == 0)
	{
		return;
	}
	unsigned long error = 0;
	if (!Sup::Native::SetClipboardText(text.c_str(), error))
	{
		OutputDebugStringW((L"clipboard: error " + std::to_wstring(error) + L"\n").c_str());
	}
}

void ChatPage::ConfirmDelete(const std::vector<MessageItem^> &items)
{
	if (items.empty())
	{
		return;
	}
	// One message: DeleteSingleMessageConfirm; several: the plural's. For
	// everyone only when each of them may go so (2.18's CanRevoke).
	AppHost &host = AppHost::Current();
	Localizer &loc = host.Localizer();
	const int64_t now = Sup::Services::Format::NowMs();
	bool everyone = true;
	for (size_t i = 0; i < items.size(); ++i)
	{
		everyone = everyone && sup::data::canRevoke(items[i]->Row(), now);
	}
	auto dialog = ref new ContentDialog();
	auto text = ref new TextBlock();
	text->Text = items.size() == 1 ? loc.Get(L"DeleteSingleMessageConfirm")
		: loc.GetPlural(L"DeleteMultipleMessagesConfirmPlural", static_cast<int64_t>(items.size()));
	text->TextWrapping = TextWrapping::Wrap;
	text->FontSize = 19.2;
	dialog->Content = text;
	dialog->PrimaryButtonText = loc.Get(L"DeleteForSelfButton");
	dialog->SecondaryButtonText = everyone ? loc.Get(L"DeleteForEveryoneButton") : loc.Get(L"Cancel");
	std::vector<int64_t> ids;
	for (size_t i = 0; i < items.size(); ++i)
	{
		ids.push_back(items[i]->Id());
	}
	WeakReference weak(this);
	concurrency::create_task(dialog->ShowAsync()).then([weak, ids, everyone](concurrency::task<ContentDialogResult> t)
	{
		ContentDialogResult result;
		try
		{
			result = t.get();
		}
		catch (Exception^)
		{
			return;
		}
		if (result == ContentDialogResult::None || (result == ContentDialogResult::Secondary && !everyone))
		{
			return;  // Back or "cancel"
		}
		const bool forEveryone = result == ContentDialogResult::Secondary;
		for (size_t i = 0; i < ids.size(); ++i)
		{
			AppHost::Current().Client().DeleteMessage(ids[i], forEveryone);
		}
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->SetSelecting(false);
		}
	});
}

void ChatPage::Forward(const std::vector<MessageItem^> &items)
{
	// The selection ends (2.16's ForwardMessages_Click); the rest is Services/Forwarding's.
	SetSelecting(false);
	std::vector<sup::data::MessageRow> rows;
	for (size_t i = 0; i < items.size(); ++i)
	{
		rows.push_back(items[i]->Row());
	}
	Forwarding::Start(rows);
}

void ChatPage::OpenChat(String^ jid)
{
	if (Frame != nullptr)
	{
		Frame->Navigate(ChatPage::typeid, jid);
	}
}

String^ ChatPage::AuthorOf(MessageItem^ item)
{
	// A quote's author as the bubble names it: "You", a group's author, else the chat.
	return item->FromMe ? AppHost::Current().Localizer().Get(L"You") : !item->Author->IsEmpty() ? item->Author
		: ChatTitle->Text;
}

void ChatPage::UpdateSend()
{
	if (_send == nullptr || _selecting)
	{
		return;
	}
	String^ text = Input->Text();
	bool empty = true;
	for (unsigned i = 0; i < text->Length() && empty; ++i)
	{
		empty = iswspace(text->Data()[i]) != 0;
	}
	_send->IsEnabled = !empty && !_readOnly;
}

void ChatPage::Send()
{
	String^ text = Input->Text();
	if (text->IsEmpty() || _readOnly)
	{
		return;
	}
	// The phone's keyboard writes "\r" for a new line; WhatsApp's are "\n".
	std::wstring body(text->Data(), text->Length());
	for (size_t i = 0; i < body.size(); ++i)
	{
		if (body[i] == L'\r')
		{
			body[i] = L'\n';
		}
	}
	MessageItem^ reply = Input->Reply();
	AppHost::Current().Client().SendText(Utf8(_jid), sup::data::utf8(body.data(), body.size()), reply != nullptr ? reply->Id() : 0);
	Input->SetText(L"");
	Input->SetReply(nullptr, nullptr);
	_drafts.erase(std::wstring(_jid->Data()));
	Messages->ScrollToBottom();
}

void ChatPage::SetAttach(bool on, bool slide)
{
	if (_emojiShown)
	{
		SetEmoji(false, on || slide);  // on: the room stays for this panel (ChatInputPanel::ShowAttach)
		if (!on)
		{
			return;
		}
	}
	if (on == Input->AttachShown())
	{
		return;
	}
	if (on)
	{
		// The panel in the keyboard's place: its height, or 0.4 of the page before
		// the keyboard was seen; the keyboard goes as the focus leaves the box.
		if (_attachPanel == nullptr)
		{
			// Made when first wanted: most chats never open it.
			_attachPanel = ref new Views::AttachPanel();
			WeakReference weak(this);
			_attachPanel->Chosen = [weak](int kind)
			{
				if (ChatPage^ self = weak.Resolve<ChatPage>())
				{
					self->SetAttach(false, false);
					if (kind == PickerContinuation::Contact)
					{
						CardSharing::ShareContact(self->_jid);
					}
					else if (kind == PickerContinuation::Location)
					{
						self->Frame->Navigate(LocationPage::typeid, self->_jid);
					}
					else
					{
						PickerContinuation::Pick(self->_jid, static_cast<PickerContinuation::Kind>(kind));
					}
				}
			};
			Input->AttachPanelHost()->Children->Append(_attachPanel);
		}
		_attachPanel->Visibility = Windows::UI::Xaml::Visibility::Visible;
		if (_emojiPanel != nullptr)
		{
			_emojiPanel->Visibility = Windows::UI::Xaml::Visibility::Collapsed;  // it kept the room until now
		}
		// Its two rows of tiles and their margins, no more (the keyboard's height
		// left bare chrome under them).
		_attachPanel->Measure(Size(static_cast<float>(ActualWidth), (std::numeric_limits<float>::infinity)()));
		Input->ShowAttach(_attachPanel->DesiredSize.Height, slide && _keyboardRoom == 0);
		_attachPanel->Open();
		Focus(Windows::UI::Xaml::FocusState::Programmatic);
	}
	else
	{
		Input->ShowAttach(0, slide && _keyboardRoom == 0);
	}
	if (_attach != nullptr)
	{
		auto icon = ref new BitmapIcon();
		icon->UriSource = ref new Uri(on ? L"ms-appx:///Assets/Wa/keyboard.png" : L"ms-appx:///Assets/Wa/attachment.png");
		_attach->Icon = icon;
	}
}

// WhatsApp 2.16's emoji keyboard in the attach panel's room: the same height,
// the phone's keyboard gone; its bar button shows the keyboard meanwhile.
void ChatPage::SetEmoji(bool on, bool slide)
{
	if (on == _emojiShown)
	{
		return;
	}
	if (on)
	{
		if (Input->AttachShown())
		{
			SetAttach(false);  // sliding: the room stays for this panel
		}
		if (_emojiPanel == nullptr)
		{
			_emojiPanel = ref new Views::EmojiPanel();
			WeakReference weak(this);
			_emojiPanel->Picked = [weak](String^ emoji)
			{
				if (ChatPage^ self = weak.Resolve<ChatPage>())
				{
					self->Input->Insert(emoji);
				}
			};
			_emojiPanel->StickerPicked = [weak](const std::string &webp)
			{
				ChatPage^ self = weak.Resolve<ChatPage>();
				if (self != nullptr && !self->_readOnly)
				{
					AppHost::Current().Client().SendMedia(Utf8(self->_jid), webp, static_cast<int>(sup::data::MsgType::Sticker),
						std::string());
					self->Messages->ScrollToBottom();
				}
			};
			_emojiPanel->StickerNew = [weak]()
			{
				ChatPage^ self = weak.Resolve<ChatPage>();
				if (self != nullptr && !self->_readOnly)
				{
					PickerContinuation::Pick(self->_jid, PickerContinuation::Sticker);
				}
			};
			_emojiPanel->Deleted = [weak]()
			{
				if (ChatPage^ self = weak.Resolve<ChatPage>())
				{
					self->Input->Backspace();
				}
			};
			Input->AttachPanelHost()->Children->Append(_emojiPanel);
		}
		if (_attachPanel != nullptr)
		{
			_attachPanel->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		}
		_emojiPanel->Visibility = Windows::UI::Xaml::Visibility::Visible;
		_emojiShown = true;
		Input->ShowAttach(Views::AttachPanel::HeightFor(ActualWidth), slide && _keyboardRoom == 0);
		Focus(Windows::UI::Xaml::FocusState::Programmatic);
	}
	else
	{
		// The panel stays in the room while it slides out (gone at once, it left
		// a bare rectangle to go); the next panel to take the room hides it.
		_emojiShown = false;
		Input->ShowAttach(0, slide && _keyboardRoom == 0);
	}
	if (_emoji != nullptr)
	{
		auto icon = ref new BitmapIcon();
		icon->UriSource = ref new Uri(on ? L"ms-appx:///Assets/Wa/keyboard.png" : L"ms-appx:///Assets/Wa/emoji.png");
		_emoji->Icon = icon;
	}
}

void ChatPage::OnKeyboard(bool shown, Rect occluded)
{
	// The page ends at the keyboard's top: the list shrinks, the box stays in
	// sight. Its top, not its height: the keyboard does not stand on the
	// window's bottom but above the app bar and the navigation bar (taking the
	// height off the bottom left the box under it by a bar), and the page ends
	// above those already (Controls/BarRoom).
	const Rect window = Window::Current->Bounds;
	// A panel gives its room to the keyboard, or takes it: they change places at once.
	const bool swap = Input->AttachShown();
	_keyboardRoom = shown ? (std::max)(0.0, window.Y + window.Height - occluded.Y - Controls::BarRoom::Of(this)) : 0;
	if (shown)
	{
		_keyboard = occluded.Height;
		SetAttach(false);  // no slide: the keyboard has its room (_keyboardRoom)
	}
	FitBottom(!swap);
}

void ChatPage::FitBottom(bool slide)
{
	// The app bar opened by its dots takes more of the window's bottom than the
	// room the page keeps for it closed (Controls/BarRoom); the input line lay
	// under it. How much: the visible bounds, if the phone moves them for it
	// (the author's W10M one did not, 2026-11-14), else what the bar itself
	// grew by since it was lowest - XAML's own height of it, the only other
	// measure there is.
	double bar = 0;
	auto commands = dynamic_cast<CommandBar^>(BottomAppBar);
	if (commands != nullptr)
	{
		const double height = commands->ActualHeight;
		if (height > 0 && (_barClosed == 0 || height < _barClosed))
		{
			_barClosed = height;
		}
		if (_barClosed > 0)
		{
			bar = height - _barClosed;
		}
		if (commands->IsOpen)
		{
			const Rect window = Window::Current->Bounds, visible = ApplicationView::GetForCurrentView()->VisibleBounds;
			bar = (std::max)(bar, (window.Y + window.Height) - (visible.Y + visible.Height) - Controls::BarRoom::Of(this));
		}
		bar = (std::max)(0.0, bar);
	}
	const double room = (std::max)(_keyboardRoom, bar);
	const double was = LayoutRoot->Margin.Bottom;
	if (was == room)
	{
		return;
	}
	LayoutRoot->Margin = Thickness(0, 0, 0, room);
	// The layout jumps; the input line and the list go there in sight, as the
	// keyboard itself comes and goes (the same move as the reply line's).
	if (slide)
	{
		Input->Shift(room - was);
	}
}
