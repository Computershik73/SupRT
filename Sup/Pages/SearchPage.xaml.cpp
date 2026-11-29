//
// SearchPage.xaml.cpp
//

#include "pch.h"
#include "Pages\SearchPage.xaml.h"
#include "App.xaml.h"
#include "Data\queries.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "ViewModels\ChatItem.h"

using namespace Sup::Pages;
using namespace Sup::Services;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::Foundation;
using namespace Windows::Foundation::Collections;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	String^ Str(const std::string &s)
	{
		const std::wstring w = sup::data::utf16(s);
		return ref new String(w.c_str(), static_cast<unsigned>(w.size()));
	}

	// As the recipient picker: lower case without a language's special rules.
	std::wstring Fold(String^ s)
	{
		if (s == nullptr || s->IsEmpty())
		{
			return std::wstring();
		}
		std::wstring out(s->Data(), s->Length());
		LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, s->Data(), static_cast<int>(s->Length()), &out[0],
			static_cast<int>(out.size()), nullptr, nullptr, 0);
		return out;
	}

	const int kMessages = 100;
}

SearchPage::SearchPage()
	: _job(sup::data::newJobToken())
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	PageTitle->LargeTitle = AppHost::Current().Localizer().GetLower(L"Search");
	_delay = ref new DispatcherTimer();
	TimeSpan wait;
	wait.Duration = 3000000;  // 0.3 s after the last key
	_delay->Interval = wait;
	WeakReference weak(this);
	_delay->Tick += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		if (SearchPage^ self = weak.Resolve<SearchPage>())
		{
			self->_delay->Stop();
			self->Search();
		}
	});
}

void SearchPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		SearchPage^ self = weak.Resolve<SearchPage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			self->Frame->GoBack();
		}
	});
	SearchBox->Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (SearchPage^ self = weak.Resolve<SearchPage>())
		{
			self->SearchBox->Focus(Windows::UI::Xaml::FocusState::Programmatic);
		}
	});
}

void SearchPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	HardwareButtons::BackPressed -= _backToken;
	_delay->Stop();
	sup::data::cancelJob(_job);
}

void SearchPage::OnSearchChanged(Object^ sender, TextChangedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_delay->Stop();
	_delay->Start();
}

void SearchPage::Search()
{
	AppHost &host = AppHost::Current();
	sup::data::cancelJob(_job);
	_job = sup::data::newJobToken();
	auto hits = ref new Vector<Object^>();
	Results->ItemsSource = hits;
	const std::wstring wanted = Fold(SearchBox->Text);
	if (wanted.find_first_not_of(L" \t\r\n") == std::wstring::npos)
	{
		return;
	}
	// The chats by name first, as the list has them now.
	const std::vector<Object^> chats = host.Chats().Listed();
	for (size_t i = 0; i < chats.size(); ++i)
	{
		ChatItem^ chat = dynamic_cast<ChatItem^>(chats[i]);
		if (chat != nullptr && Fold(chat->Title).find(wanted) != std::wstring::npos)
		{
			hits->Append(ref new SearchHit(chat->Jid, chat->Title, chat->Preview, chat->Time));
		}
	}
	// Then the messages, from sup.db on the Reader thread.
	const std::string words = sup::data::utf8(SearchBox->Text->Data(), SearchBox->Text->Length());
	WeakReference weak(this);
	host.Reader().run(_job, [weak, words](sqlite3 *db) -> std::function<void()>
	{
		std::vector<sup::data::FoundMessage> found;
		std::string error;
		if (!sup::data::searchMessages(db, words, std::string(), kMessages, &found, &error))
		{
			OutputDebugStringA(("SearchPage: " + error + "\n").c_str());
			return std::function<void()>();
		}
		return [weak, found]()
		{
			SearchPage^ self = weak.Resolve<SearchPage>();
			IVector<Object^>^ hits = self != nullptr ? dynamic_cast<IVector<Object^>^>(self->Results->ItemsSource) : nullptr;
			if (hits == nullptr)
			{
				return;
			}
			AppHost &host = AppHost::Current();
			String^ you = host.Localizer().Get(L"You");
			for (size_t i = 0; i < found.size(); ++i)
			{
				const sup::data::FoundMessage &f = found[i];
				String^ text = Str(f.text);
				if (f.fromMe)
				{
					text = you + L": " + text;
				}
				else if (!f.senderName.empty())
				{
					text = Str(f.senderName + ": ") + text;
				}
				hits->Append(ref new SearchHit(Str(f.jid), host.ChatTitle(f.jid, f.chatTitle), text, host.Format().ChatTime(f.ts)));
			}
		};
	}, []() {});
}

void SearchPage::OnResultClick(Object^ sender, ItemClickEventArgs^ e)
{
	(void) sender;
	SearchHit^ hit = dynamic_cast<SearchHit^>(e->ClickedItem);
	if (hit != nullptr)
	{
		App::ShowChat(hit->Jid);
	}
}
