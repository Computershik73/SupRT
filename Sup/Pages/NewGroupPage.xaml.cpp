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
	: _busy(false), _naming(false)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	Localizer &loc = AppHost::Current().Localizer();
	PageTitle->LargeTitle = loc.GetLower(L"CreateGroupTitle");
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
			if (self->_naming && !self->_busy)
			{
				self->Step(false);  // back to the people, ticks kept
			}
			else
			{
				self->Frame->GoBack();
			}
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
	ShowStrip();
	UpdateCreate();
}

void NewGroupPage::ShowStrip()
{
	Strip->Children->Clear();
	auto tilt = safe_cast<Windows::UI::Xaml::Style^>(Application::Current->Resources->Lookup(L"WaTiltButtonStyle"));
	WeakReference weak(this);
	for (unsigned i = 0; i < People->SelectedItems->Size; ++i)
	{
		ContactItem^ person = dynamic_cast<ContactItem^>(People->SelectedItems->GetAt(i));
		if (person == nullptr)
		{
			continue;
		}
		auto picture = ref new Image();
		picture->Width = 48;
		picture->Height = 48;
		picture->Stretch = Windows::UI::Xaml::Media::Stretch::UniformToFill;
		auto source = ref new Windows::UI::Xaml::Media::Imaging::BitmapImage();
		source->DecodePixelWidth = 120;
		source->UriSource = ref new Uri(person->AvatarUri->IsEmpty() ? L"ms-appx:///Assets/Wa/default-contact-icon.png" : person->AvatarUri);
		picture->Source = source;
		auto tile = ref new Grid();
		tile->Background = safe_cast<Windows::UI::Xaml::Media::Brush^>(Application::Current->Resources->Lookup(L"WaChromeBrush"));
		tile->Children->Append(picture);
		auto button = ref new Button();
		button->Style = tilt;
		button->Margin = Thickness(0, 0, 9.6, 0);
		button->Content = tile;
		button->Click += ref new RoutedEventHandler([weak, person](Object^, RoutedEventArgs^)
		{
			NewGroupPage^ self = weak.Resolve<NewGroupPage>();
			unsigned at = 0;
			if (self != nullptr && !self->_busy && self->People->SelectedItems->IndexOf(person, &at))
			{
				self->People->SelectedItems->RemoveAt(at);  // SelectionChanged lays the strip out again
			}
		});
		Strip->Children->Append(button);
	}
	StripView->Visibility = !_naming && Strip->Children->Size > 0 ? Windows::UI::Xaml::Visibility::Visible
		: Windows::UI::Xaml::Visibility::Collapsed;
}

void NewGroupPage::Step(bool naming)
{
	_naming = naming;
	const Windows::UI::Xaml::Visibility shown = Windows::UI::Xaml::Visibility::Visible, hidden = Windows::UI::Xaml::Visibility::Collapsed;
	People->Visibility = naming ? hidden : shown;
	Picked->Visibility = naming ? shown : hidden;
	NameStep->Visibility = naming ? shown : hidden;
	NextButton->Visibility = naming ? hidden : shown;
	CreateButton->Visibility = naming ? shown : hidden;
	if (naming)
	{
		auto picked = ref new Platform::Collections::Vector<Object^>();
		for (unsigned i = 0; i < People->SelectedItems->Size; ++i)
		{
			picked->Append(People->SelectedItems->GetAt(i));
		}
		Picked->ItemsSource = picked;
		SubjectBox->Focus(Windows::UI::Xaml::FocusState::Programmatic);
	}
	ShowStrip();
	UpdateCreate();
}

void NewGroupPage::OnNextClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (People->SelectedItems->Size > 0)
	{
		Step(true);
	}
}

void NewGroupPage::UpdateCreate()
{
	NextButton->IsEnabled = !_busy && People->SelectedItems->Size > 0;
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
