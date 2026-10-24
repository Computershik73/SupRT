//
// ChatPage.xaml.cpp
//

#include "pch.h"
#include "Pages\ChatPage.xaml.h"
#include "Data\utf.h"
#include "Services\AppHost.h"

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
	const int64_t kTipTicks = 25000000;      // 2.5 s: ChatSubtitleText's tooltip timer
	const int64_t kTypingTicks = 250000000;  // 25 s without news: no longer typing
	const int64_t kFadeTicks = 2000000;      // 200 ms out, 200 ms in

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
}

ChatPage::ChatPage()
	: _jid(L""), _tipOver(false), _activity(false), _modelSubscription(0), _presenceSubscription(0),
	  _languageSubscription(0)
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
	_tipTimer = ref new DispatcherTimer();
	_tipTimer->Interval = Ticks(kTipTicks);
	_tipTimer->Tick += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->_tipTimer->Stop();
			self->_tipOver = true;
			self->ShowSubtitle();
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
	Messages->Held = [weak](MessageItem^ item, FrameworkElement^ bubble)
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->OnHeld(item, bubble);
		}
	};
}

void ChatPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	if (e->NavigationMode == NavigationMode::Back)
	{
		return;  // back from a page on top of it: the chat is still open
	}
	_jid = dynamic_cast<String^>(e->Parameter);
	if (_jid == nullptr)
	{
		_jid = L"";
	}
	// The row's title and count at once; the header follows from sup.db.
	ChatItem^ row = AppHost::Current().Chats().Find(_jid);
	ChatTitle->Text = row != nullptr ? row->Title : Str(sup::data::phoneTitle(Utf8(_jid)));
	_presence = nullptr;
	_activity = false;
	_tipOver = false;
	_typingTimer->Stop();
	_tipTimer->Stop();
	_tipTimer->Start();
	ChatSubtitle->Opacity = 1;
	ReadOnlyPanel->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	AppHost::Current().Messages().Open(Utf8(_jid), row != nullptr ? row->Unread : 0);
	ShowSubtitle();
}

void ChatPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	if (e->NavigationMode == NavigationMode::Back)
	{
		AppHost::Current().Messages().Close();
		_tipTimer->Stop();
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
	WeakReference weak(this);
	_modelSubscription = host.Messages().Subscribe([weak]()
	{
		if (ChatPage^ self = weak.Resolve<ChatPage>())
		{
			self->ShowHeader();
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
		}
	});
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		ChatPage^ self = weak.Resolve<ChatPage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			self->Frame->GoBack();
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
	ShowHeader();
}

void ChatPage::Detach()
{
	if (_modelSubscription == 0)
	{
		return;
	}
	AppHost &host = AppHost::Current();
	host.Messages().Unsubscribe(_modelSubscription);
	host.Client().UnsubscribePresence(_presenceSubscription);
	host.Localizer().Unsubscribe(_languageSubscription);
	HardwareButtons::BackPressed -= _backToken;
	_modelSubscription = _presenceSubscription = _languageSubscription = 0;
}

void ChatPage::ShowHeader()
{
	AppHost &host = AppHost::Current();
	const sup::data::ChatHeader &h = host.Messages().Header();
	if (h.chatId != 0)
	{
		ChatTitle->Text = Str(h.title);
	}
	// Channels take no messages; nor a group we are no longer in.
	const bool channel = h.kind == sup::data::ChatKind::Newsletter;
	const bool readOnly = h.chatId != 0 && (channel || !h.member);
	ReadOnlyPanel->Visibility = readOnly ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	if (readOnly)
	{
		ReadOnlyText->Text = host.Localizer().Get(channel ? L"SupChannelReadOnly" : L"ReadOnlyGroupHelpText");
	}
	ShowSubtitle();
}

void ChatPage::ShowSubtitle()
{
	AppHost &host = AppHost::Current();
	const sup::data::ChatHeader &h = host.Messages().Header();
	const bool group = h.kind == sup::data::ChatKind::Group;
	if (!_tipOver)
	{
		SetSubtitle(host.Localizer().Get(group ? L"TapForGroupInfo" : L"TapForContactInfo"), false);
		return;
	}
	if (_presence != nullptr)
	{
		SetSubtitle(_presence, _activity);
		return;
	}
	std::string members;
	for (size_t i = 0; group && i < h.members.size(); ++i)
	{
		members += (i ? ", " : "") + h.members[i];
	}
	SetSubtitle(Str(members), false);
}

void ChatPage::SetSubtitle(String^ text, bool activity)
{
	if (text == ChatSubtitle->Text && _fade == nullptr)
	{
		return;
	}
	Brush^ brush = activity ? Resource(L"SupAccentBrush") : Resource(L"WaSubtleBrush");
	Windows::UI::Text::FontWeight weight = activity ? Windows::UI::Text::FontWeights::SemiBold
		: Windows::UI::Text::FontWeights::Normal;
	if (_fade != nullptr)
	{
		_fade->Stop();
		_fade = nullptr;
	}
	if (ChatSubtitle->Text->IsEmpty())
	{
		ChatSubtitle->Text = text;
		ChatSubtitle->Foreground = brush;
		ChatSubtitle->FontWeight = weight;
		ChatSubtitle->Opacity = 1;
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
	_fade->Completed += ref new EventHandler<Object^>([weak, text, brush, weight](Object^, Object^)
	{
		ChatPage^ self = weak.Resolve<ChatPage>();
		if (self == nullptr)
		{
			return;
		}
		self->ChatSubtitle->Text = text;
		self->ChatSubtitle->Foreground = brush;
		self->ChatSubtitle->FontWeight = weight;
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
			_presence = nullptr;  // a group's subtitle is its members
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
	// The menu proper is task 12's (the clipboard is the phone's, through
	// Platform/); here an item to see the menu stand at the held bubble the
	// right way up under the flipped list (spec UI §12.1).
	(void) item;
	Localizer &loc = AppHost::Current().Localizer();
	auto menu = ref new MenuFlyout();
	auto copy = ref new MenuFlyoutItem();
	copy->Text = loc.GetLower(L"Copy");
	menu->Items->Append(copy);
	menu->ShowAt(bubble);
}
