//
// NewGroupPage.xaml.cpp
//

#include "pch.h"
#include "Pages\NewGroupPage.xaml.h"
#include "App.xaml.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "ViewModels\ContactItem.h"

using namespace Sup::Pages;
using namespace Sup::Services;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	std::string Utf8(String^ s)
	{
		return sup::data::utf8(s->Data(), s->Length());
	}

	std::string Trimmed(String^ s)
	{
		std::wstring w(s->Data(), s->Length());
		const size_t first = w.find_first_not_of(L" \t\r\n");
		if (first == std::wstring::npos)
		{
			return std::string();
		}
		w = w.substr(first, w.find_last_not_of(L" \t\r\n") - first + 1);
		return sup::data::utf8(w.c_str(), w.size());
	}
}

NewGroupPage::NewGroupPage()
	: _busy(false)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	Localizer &loc = AppHost::Current().Localizer();
	PageTitle->LargeTitle = loc.GetLower(L"CreateGroupTitle");
	ParticipantsTitle->Text = loc.GetLower(L"GroupInfoParticipants");
	People->ItemsSource = AppHost::Current().Contacts().Items();
}

void NewGroupPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		NewGroupPage^ self = weak.Resolve<NewGroupPage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			self->Frame->GoBack();
		}
	});
}

void NewGroupPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	HardwareButtons::BackPressed -= _backToken;
}

void NewGroupPage::OnChanged(Object^ sender, TextChangedEventArgs^ e)
{
	(void) sender;
	(void) e;
	UpdateCreate();
}

void NewGroupPage::OnSelectionChanged(Object^ sender, SelectionChangedEventArgs^ e)
{
	(void) sender;
	(void) e;
	UpdateCreate();
}

void NewGroupPage::UpdateCreate()
{
	CreateButton->IsEnabled = !_busy && !Trimmed(SubjectBox->Text).empty() && People->SelectedItems->Size > 0;
}

void NewGroupPage::OnCreateClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	const std::string subject = Trimmed(SubjectBox->Text);
	std::vector<std::string> members;
	for (unsigned i = 0; i < People->SelectedItems->Size; ++i)
	{
		ContactItem^ person = dynamic_cast<ContactItem^>(People->SelectedItems->GetAt(i));
		if (person != nullptr)
		{
			members.push_back(Utf8(person->Jid));
		}
	}
	if (subject.empty() || members.empty() || _busy)
	{
		return;
	}
	_busy = true;
	Busy->Visibility = Windows::UI::Xaml::Visibility::Visible;
	UpdateCreate();
	WeakReference weak(this);
	String^ shown = SubjectBox->Text;
	AppHost::Current().Client().CreateGroup(subject, members, [weak, shown](const sup::wire::Reply &reply)
	{
		NewGroupPage^ self = weak.Resolve<NewGroupPage>();
		if (reply.ok() && !reply.value.empty())
		{
			const std::wstring jid = sup::data::utf16(reply.value);
			App::ShowChat(ref new String(jid.c_str()));
			return;
		}
		if (self != nullptr)
		{
			self->_busy = false;
			self->Busy->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
			self->UpdateCreate();
		}
		auto dialog = ref new Windows::UI::Popups::MessageDialog(AppHost::Current().Localizer().Format(L"GroupCreateFail", shown));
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
}
