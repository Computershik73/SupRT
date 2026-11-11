//
// ProfilePage.xaml.cpp
//

#include "pch.h"
#include "Pages\ProfilePage.xaml.h"
#include "Data\phonematch.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "Services\PickerContinuation.h"

using namespace Sup::Pages;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

namespace
{
	String^ Str(const std::string &s)
	{
		const std::wstring w = sup::data::utf16(s);
		return ref new String(w.c_str(), static_cast<unsigned>(w.size()));
	}

	std::string Utf8(String^ s)
	{
		return sup::data::utf8(s->Data(), s->Length());
	}

	// What the user means by a name: no blanks around it.
	std::string Trimmed(String^ s)
	{
		std::wstring w(s->Data(), s->Length());
		const size_t first = w.find_first_not_of(L" \t\r\n");
		if (first == std::wstring::npos)
		{
			return std::string();
		}
		const size_t last = w.find_last_not_of(L" \t\r\n");
		w = w.substr(first, last - first + 1);
		return sup::data::utf8(w.c_str(), w.size());
	}
}

ProfilePage::ProfilePage()
	: _profileSubscription(0), _languageSubscription(0)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	ShowTitle();
	_jid = sup::data::bareJid(AppHost::Current().Client().CurrentState().me);
	Photo->SetPhoto(L"", L"", false);

	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ProfilePage^ self = weak.Resolve<ProfilePage>())
		{
			self->Attach();
		}
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ProfilePage^ self = weak.Resolve<ProfilePage>())
		{
			self->Detach();
		}
	});
}

void ProfilePage::Attach()
{
	if (_profileSubscription != 0)
	{
		return;
	}
	AppHost &host = AppHost::Current();
	WeakReference weak(this);
	_profileSubscription = host.Client().SubscribeProfile([weak](const sup::wire::Profile &profile)
	{
		ProfilePage^ self = weak.Resolve<ProfilePage>();
		if (self != nullptr && profile.jid == self->_jid)
		{
			self->Show(profile);
		}
	});
	_languageSubscription = host.Localizer().Subscribe([weak]()
	{
		if (ProfilePage^ self = weak.Resolve<ProfilePage>())
		{
			self->ShowTitle();
		}
	});
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		ProfilePage^ self = weak.Resolve<ProfilePage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			self->Frame->GoBack();
		}
	});
	if (!_jid.empty())
	{
		host.Client().FetchProfile(_jid);
	}
}

void ProfilePage::Detach()
{
	if (_profileSubscription == 0)
	{
		return;
	}
	AppHost &host = AppHost::Current();
	host.Client().UnsubscribeProfile(_profileSubscription);
	host.Localizer().Unsubscribe(_languageSubscription);
	HardwareButtons::BackPressed -= _backToken;
	_profileSubscription = _languageSubscription = 0;
}

void ProfilePage::ShowTitle()
{
	PageTitle->LargeTitle = AppHost::Current().Localizer().GetLower(L"ProfileTitle");
}

void ProfilePage::Show(const sup::wire::Profile &profile)
{
	Photo->SetPhoto(L"", Str(profile.photo), false);
	RemovePhotoButton->IsEnabled = !profile.photo.empty();
	// A box still showing the core's last word takes the new one; one the
	// user typed in keeps the typing.
	if (Utf8(NameBox->Text) == _name)
	{
		NameBox->Text = Str(profile.name);
	}
	if (Utf8(AboutBox->Text) == _about)
	{
		AboutBox->Text = Str(profile.about);
	}
	_name = profile.name;
	_about = profile.about;
}

void ProfilePage::OnSaveClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	ControlClient &client = AppHost::Current().Client();
	const std::string name = Trimmed(NameBox->Text), about = Trimmed(AboutBox->Text);
	// WhatsApp takes no empty name: an emptied box keeps the old one.
	if (!name.empty() && name != _name)
	{
		client.UpdateProfile(sup::wire::UpdateProfile::Name, name);
	}
	if (about != _about)
	{
		client.UpdateProfile(sup::wire::UpdateProfile::About, about);
	}
	if (Frame != nullptr && Frame->CanGoBack)
	{
		Frame->GoBack();
	}
}

void ProfilePage::OnPhotoClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	PickerContinuation::Pick(L"", PickerContinuation::ProfilePhoto);
}

void ProfilePage::OnRemovePhotoClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Localizer &loc = AppHost::Current().Localizer();
	auto dialog = ref new ContentDialog();
	dialog->Title = loc.Get(L"DeletePhotoConfirmTitle");
	auto body = ref new TextBlock();
	body->Text = loc.Get(L"DeletePhotoConfirmBody");
	body->TextWrapping = TextWrapping::Wrap;
	dialog->Content = body;
	dialog->PrimaryButtonText = loc.Get(L"Delete");
	dialog->SecondaryButtonText = loc.Get(L"Cancel");
	concurrency::create_task(dialog->ShowAsync()).then([](concurrency::task<ContentDialogResult> t)
	{
		try
		{
			if (t.get() == ContentDialogResult::Primary)
			{
				AppHost::Current().Client().UpdateProfile(sup::wire::UpdateProfile::RemovePhoto, std::string());
			}
		}
		catch (Exception^)
		{
			// The dialog could not be shown (another one is open): nothing done.
		}
	}, concurrency::task_continuation_context::use_current());
}
