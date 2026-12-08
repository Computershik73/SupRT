//
// RecipientPickerPage.xaml.cpp
//

#include "pch.h"
#include "Pages\RecipientPickerPage.xaml.h"
#include "Services\AppHost.h"
#include "ViewModels\ChatItem.h"
#include "ViewModels\ContactGroups.h"
#include "ViewModels\ContactItem.h"
#include "Data\phonematch.h"
#include "Data\utf.h"
#include "Controls\Overlay.h"

#include <algorithm>

using namespace Sup::Pages;
using namespace Sup::Services;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::Foundation;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::ViewManagement;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	// Start's wish until OnNavigatedTo takes it. UI thread only.
	struct Request
	{
		String^ titleKey;
		bool chats;
		RecipientPickerPage::ChosenFn chosen;
	};
	Request *g_request = nullptr;

	// Case-insensitive search, as the phone's own lists: lower case without
	// a language's special rules (LOCALE_NAME_INVARIANT).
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

	String^ TitleOf(Object^ item)
	{
		if (auto chat = dynamic_cast<ChatItem^>(item))
		{
			return chat->Title;
		}
		auto person = dynamic_cast<ContactItem^>(item);
		return person != nullptr ? person->Name : nullptr;
	}

	String^ JidOf(Object^ item)
	{
		if (auto chat = dynamic_cast<ChatItem^>(item))
		{
			return chat->Jid;
		}
		auto person = dynamic_cast<ContactItem^>(item);
		return person != nullptr ? person->Jid : nullptr;
	}

	std::vector<Object^> Snapshot(Windows::Foundation::Collections::IObservableVector<Object^>^ items)
	{
		std::vector<Object^> out;
		out.reserve(items->Size);
		for (unsigned i = 0; i < items->Size; ++i)
		{
			out.push_back(items->GetAt(i));
		}
		return out;
	}
}

RecipientPickerPage::RecipientPickerPage()
	: _attached(false)
{
	InitializeComponent();
	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (RecipientPickerPage^ self = weak.Resolve<RecipientPickerPage>())
		{
			self->Attach();
		}
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (RecipientPickerPage^ self = weak.Resolve<RecipientPickerPage>())
		{
			self->Detach();
		}
	});
}

void RecipientPickerPage::Start(String^ titleKey, bool chats, ChosenFn chosen)
{
	auto frame = dynamic_cast<Windows::UI::Xaml::Controls::Frame^>(Window::Current->Content);
	if (frame == nullptr)
	{
		return;
	}
	delete g_request;
	g_request = new Request();
	g_request->titleKey = titleKey;
	g_request->chats = chats;
	g_request->chosen = chosen;
	frame->Navigate(RecipientPickerPage::typeid, titleKey);
}

void RecipientPickerPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	if (e->NavigationMode != NavigationMode::New || g_request == nullptr)
	{
		// Restored after the app was closed: the caller's wish died with it.
		WeakReference weak(this);
		Dispatcher->RunAsync(Windows::UI::Core::CoreDispatcherPriority::Normal,
			ref new Windows::UI::Core::DispatchedHandler([weak]()
		{
			RecipientPickerPage^ self = weak.Resolve<RecipientPickerPage>();
			if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
			{
				self->Frame->GoBack();
			}
		}));
		return;
	}
	Request request = *g_request;
	delete g_request;
	g_request = nullptr;
	_chosen = request.chosen;

	AppHost &host = AppHost::Current();
	PageTitle->LargeTitle = host.Localizer().GetLower(request.titleKey);  // the main page's pivot header, no "SUP"
	if (request.chats)
	{
		// ChatsListTabData, GroupsListTabData: the chat list as it is, groups alone.
		std::vector<Object^> recent, groups;
		std::vector<Object^> chats = host.Chats().Listed();
		for (size_t i = 0; i < chats.size(); ++i)
		{
			auto chat = safe_cast<ChatItem^>(chats[i]);
			if (chat->Row().kind == sup::data::ChatKind::Newsletter)
			{
				continue;
			}
			recent.push_back(chat);
			if (chat->IsGroup)
			{
				groups.push_back(chat);
			}
		}
		AddTab(L"RecentHeader", recent, false);
		AddTab(L"GroupsHeader", groups, false);
	}
	// Our own JID out: one does not pick oneself.
	std::vector<Object^> people = Snapshot(host.Contacts().Items());
	const std::wstring me = sup::data::utf16(sup::data::bareJid(host.Client().CurrentState().me));
	people.erase(std::remove_if(people.begin(), people.end(), [&me](Object^ item)
	{
		String^ jid = JidOf(item);
		return jid != nullptr && std::wstring(jid->Data(), jid->Length()) == me;
	}), people.end());
	AddTab(L"ContactsHeader", people, true);
	if (_tabs.size() == 1)
	{
		Tabs->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		Single->Children->Append(_tabs[0].list);
		return;
	}
	for (size_t i = 0; i < _tabs.size(); ++i)
	{
		auto item = ref new PivotItem();
		item->Header = _tabs[i].header;
		item->Margin = Thickness(0);
		item->Content = _tabs[i].list;
		Tabs->Items->Append(item);
	}
}

void RecipientPickerPage::AddTab(String^ headerKey, std::vector<Object^> items, bool people)
{
	Tab tab;
	tab.list = ref new ListView();
	tab.list->SelectionMode = ListViewSelectionMode::None;
	tab.list->IsItemClickEnabled = true;
	tab.list->ItemClick += ref new ItemClickEventHandler(this, &RecipientPickerPage::OnRowClick);
	tab.list->ItemContainerStyle = safe_cast<Windows::UI::Xaml::Style^>(Resources->Lookup(ref new String(L"RowStyle")));
	tab.list->ItemTemplate = safe_cast<DataTemplate^>(Resources->Lookup(
		ref new String(people ? L"PersonRowTemplate" : L"ChatRowTemplate")));
	tab.list->Margin = Thickness(0, 9.6, 0, 0);
	tab.people = people;
	if (people)
	{
		// Letter groups as the main page's people tab.
		tab.list->Padding = Thickness(19.2, 0, 0, 0);
		auto letters = ref new GroupStyle();
		letters->HidesIfEmpty = true;
		letters->HeaderTemplate = safe_cast<DataTemplate^>(Application::Current->Resources->Lookup(L"WaLetterHeaderTemplate"));
		tab.list->GroupStyle->Append(letters);
	}
	tab.keys.reserve(items.size());
	for (size_t i = 0; i < items.size(); ++i)
	{
		tab.keys.push_back(Fold(TitleOf(items[i])));
	}
	tab.all.swap(items);
	Show(tab, tab.all);
	tab.header = AppHost::Current().Localizer().GetLower(headerKey);
	_tabs.push_back(tab);
}

void RecipientPickerPage::Filter(Tab &tab)
{
	if (tab.shown == _filter)
	{
		return;
	}
	std::vector<Object^> shown;
	for (size_t i = 0; i < tab.all.size(); ++i)
	{
		if (_filter.empty() || tab.keys[i].find(_filter) != std::wstring::npos)
		{
			shown.push_back(tab.all[i]);
		}
	}
	Show(tab, shown);
	tab.shown = _filter;
}

void RecipientPickerPage::Show(Tab &tab, const std::vector<Object^> &items)
{
	auto list = ref new Vector<Object^>(items);
	if (!tab.people)
	{
		tab.list->ItemsSource = list;
		return;
	}
	auto source = ref new Windows::UI::Xaml::Data::CollectionViewSource();
	source->IsSourceGrouped = true;
	source->ItemsPath = ref new PropertyPath(L"Items");
	source->Source = ContactGroups::Group(list, [](Object^ item) { return TitleOf(item); });
	tab.list->ItemsSource = source->View;
}

void RecipientPickerPage::OnSearchChanged(Object^ sender, TextChangedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_filter = Fold(SearchBox->Text);
	const int selected = _tabs.size() == 1 ? 0 : Tabs->SelectedIndex;
	if (selected >= 0 && selected < static_cast<int>(_tabs.size()))
	{
		Filter(_tabs[selected]);
	}
}

void RecipientPickerPage::OnTabChanged(Object^ sender, SelectionChangedEventArgs^ e)
{
	(void) sender;
	(void) e;
	const int selected = Tabs->SelectedIndex;
	if (selected >= 0 && selected < static_cast<int>(_tabs.size()))
	{
		Filter(_tabs[selected]);
	}
}

void RecipientPickerPage::OnRowClick(Object^ sender, ItemClickEventArgs^ e)
{
	(void) sender;
	String^ jid = JidOf(e->ClickedItem);
	if (jid != nullptr && !jid->IsEmpty() && _chosen)
	{
		ChosenFn chosen = _chosen;  // it may navigate away from this page
		chosen(jid, TitleOf(e->ClickedItem));
	}
}

void RecipientPickerPage::Attach()
{
	if (_attached)
	{
		return;
	}
	_attached = true;
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		if (Sup::Controls::Overlay::Any())
		{
			return;  // a layer is up (Controls/Overlay): its Back
		}
		RecipientPickerPage^ self = weak.Resolve<RecipientPickerPage>();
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
}

void RecipientPickerPage::Detach()
{
	if (!_attached)
	{
		return;
	}
	_attached = false;
	HardwareButtons::BackPressed -= _backToken;
}
