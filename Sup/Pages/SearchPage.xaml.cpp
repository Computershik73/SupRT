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
#include "ViewModels\ContactGroups.h"
#include "ViewModels\ContactItem.h"
#include "Controls\Overlay.h"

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
	const size_t kRecent = 8;  // the recent chats while nothing is typed


	// text into block, the first place where wanted (folded) is lit in the accent.
	void Light(TextBlock^ block, String^ text, const std::wstring &wanted)
	{
		if (block == nullptr)
		{
			return;
		}
		block->Inlines->Clear();
		const std::wstring folded = Fold(text);
		const size_t at = wanted.empty() || folded.size() != text->Length() ? std::wstring::npos : folded.find(wanted);
		const std::wstring all(text->Data(), text->Length());
		auto run = [block](const std::wstring &part, bool lit)
		{
			if (part.empty())
			{
				return;
			}
			auto r = ref new Windows::UI::Xaml::Documents::Run();
			r->Text = ref new String(part.c_str(), static_cast<unsigned>(part.size()));
			if (lit)
			{
				r->Foreground = safe_cast<Windows::UI::Xaml::Media::Brush^>(Application::Current->Resources->Lookup(L"WaAccentTextBrush"));
			}
			block->Inlines->Append(r);
		};
		if (at == std::wstring::npos)
		{
			run(all, false);
			return;
		}
		run(all.substr(0, at), false);
		run(all.substr(at, wanted.size()), true);
		run(all.substr(at + wanted.size()), false);
	}
}

SearchPage::SearchPage()
	: _job(sup::data::newJobToken())
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	PageTitle->LargeTitle = AppHost::Current().Localizer().GetLower(L"Search");
	EmptyText->Text = AppHost::Current().Localizer().Get(L"NoResults");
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
		if (Sup::Controls::Overlay::Any())
		{
			return;  // a layer is up (Controls/Overlay): its Back
		}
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
	Search();  // nothing typed: the recent chats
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
	_groups = ref new Vector<Object^>();
	EmptyText->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	const std::wstring wanted = Fold(SearchBox->Text);
	const std::vector<Object^> chats = host.Chats().Listed();
	if (wanted.find_first_not_of(L" \t\r\n") == std::wstring::npos)
	{
		// Nothing typed: the recent chats, as the list has them.
		_wanted.clear();
		ContactGroup^ recent = Group(L"RecentHeader");
		for (size_t i = 0; i < chats.size() && i < kRecent; ++i)
		{
			if (ChatItem^ chat = dynamic_cast<ChatItem^>(chats[i]))
			{
				recent->Items->Append(ref new SearchHit(chat->Jid, chat->Title, chat->Preview, chat->Time));
			}
		}
		Bind();
		return;
	}
	_wanted = wanted;
	// The chats by name first, as the list has them now.
	ContactGroup^ found = Group(L"ChatsHeader");
	for (size_t i = 0; i < chats.size(); ++i)
	{
		ChatItem^ chat = dynamic_cast<ChatItem^>(chats[i]);
		if (chat != nullptr && Fold(chat->Title).find(wanted) != std::wstring::npos)
		{
			found->Items->Append(ref new SearchHit(chat->Jid, chat->Title, chat->Preview, chat->Time));
		}
	}
	// Then WhatsApp's people by name, those without a chat listed above.
	ContactGroup^ people = Group(L"SupPeopleHeader");
	IObservableVector<Object^>^ contacts = host.Contacts().Items();
	for (unsigned i = 0; i < contacts->Size; ++i)
	{
		ContactItem^ person = dynamic_cast<ContactItem^>(contacts->GetAt(i));
		if (person == nullptr || Fold(person->Name).find(wanted) == std::wstring::npos)
		{
			continue;
		}
		bool listed = false;
		for (unsigned k = 0; k < found->Items->Size && !listed; ++k)
		{
			SearchHit^ hit = dynamic_cast<SearchHit^>(found->Items->GetAt(k));
			listed = hit != nullptr && hit->Jid == person->Jid;
		}
		if (!listed)
		{
			people->Items->Append(ref new SearchHit(person->Jid, person->Name, L"", L""));
		}
	}
	Bind();
	// Then the messages, from sup.db on the Reader thread.
	const std::string words = sup::data::utf8(SearchBox->Text->Data(), SearchBox->Text->Length());
	WeakReference weak(this);
	Vector<Object^>^ asked = _groups;
	host.Reader().run(_job, [weak, words, asked](sqlite3 *db) -> std::function<void()>
	{
		std::vector<sup::data::FoundMessage> found;
		std::string error;
		if (!sup::data::searchMessages(db, words, std::string(), kMessages, &found, &error))
		{
			OutputDebugStringA(("SearchPage: " + error + "\n").c_str());
			found.clear();  // the chats and people alone
		}
		return [weak, found, asked]()
		{
			SearchPage^ self = weak.Resolve<SearchPage>();
			if (self == nullptr || self->_groups != asked)
			{
				return;  // typed on since
			}
			AppHost &host = AppHost::Current();
			String^ you = host.Localizer().Get(L"You");
			if (!found.empty())
			{
				ContactGroup^ messages = self->Group(L"MessagesHeader");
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
					messages->Items->Append(ref new SearchHit(Str(f.jid), host.ChatTitle(f.jid, f.chatTitle), text,
						host.Format().ChatTime(f.ts)));
				}
				self->Bind();
			}
			self->ShowEmpty();
		};
	}, []() {});
}

ContactGroup^ SearchPage::Group(const wchar_t *key)
{
	auto group = ref new ContactGroup(L"", AppHost::Current().Localizer().GetLower(ref new String(key)));
	_groups->Append(group);
	return group;
}

void SearchPage::Bind()
{
	auto source = ref new Windows::UI::Xaml::Data::CollectionViewSource();
	source->IsSourceGrouped = true;
	source->ItemsPath = ref new PropertyPath(L"Items");
	source->Source = _groups;
	Results->ItemsSource = source->View;
}

void SearchPage::ShowEmpty()
{
	unsigned count = 0;
	for (unsigned i = 0; _groups != nullptr && i < _groups->Size; ++i)
	{
		count += safe_cast<ContactGroup^>(_groups->GetAt(i))->Items->Size;
	}
	EmptyText->Visibility = count == 0 && !_wanted.empty()
		? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
}

void SearchPage::OnContainer(ListViewBase^ sender, ContainerContentChangingEventArgs^ args)
{
	(void) sender;
	SearchHit^ hit = dynamic_cast<SearchHit^>(args->Item);
	FrameworkElement^ root = dynamic_cast<FrameworkElement^>(args->ItemContainer->ContentTemplateRoot);
	if (hit == nullptr || root == nullptr || hit->Jid->IsEmpty())
	{
		return;
	}
	Light(dynamic_cast<TextBlock^>(root->FindName(L"TitleText")), hit->Title, _wanted);
	Light(dynamic_cast<TextBlock^>(root->FindName(L"BodyText")), hit->Text, _wanted);
}

void SearchPage::OnResultClick(Object^ sender, ItemClickEventArgs^ e)
{
	(void) sender;
	SearchHit^ hit = dynamic_cast<SearchHit^>(e->ClickedItem);
	if (hit != nullptr && !hit->Jid->IsEmpty())
	{
		App::ShowChat(hit->Jid);
	}
}
