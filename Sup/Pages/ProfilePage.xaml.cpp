//
// ProfilePage.xaml.cpp
//

#include "pch.h"
#include "Pages\ProfilePage.xaml.h"
#include "Data\phonematch.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "Services\PickerContinuation.h"
#include "Controls\Overlay.h"

#include <cmath>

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
	ShowLabels();
	_jid = sup::data::bareJid(AppHost::Current().Client().CurrentState().me);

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
			self->ShowLabels();
		}
	});
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		if (Sup::Controls::Overlay::Any())
		{
			return;  // a layer is up (Controls/Overlay): its Back
		}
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

void ProfilePage::ShowLabels()
{
	Localizer &loc = AppHost::Current().Localizer();
	NameLabel->Text = loc.GetLower(L"PushNameSetting");
	AboutLabel->Text = loc.GetLower(L"StatusClassicTitle");
}

void ProfilePage::OnSized(Object^ sender, SizeChangedEventArgs^ e)
{
	(void) sender;
	Hero->Height = std::floor(e->NewSize.Width * 0.704);  // the info page's hero
}

void ProfilePage::Show(const sup::wire::Profile &profile)
{
	if (!profile.photo.empty())
	{
		auto picture = ref new Windows::UI::Xaml::Media::Imaging::BitmapImage();
		picture->UriSource = ref new Uri(Str(profile.photo));
		HeroPhoto->Source = picture;
	}
	RemovePhotoButton->IsEnabled = !profile.photo.empty();
	_name = profile.name;
	_about = profile.about;
	ShowTexts();
}

void ProfilePage::ShowTexts()
{
	HeroName->Text = Str(_name);
	HeroAbout->Text = Str(_about);
	NameText->Text = Str(_name);
	AboutText->Text = Str(_about);
}

void ProfilePage::Edit(Button^ field, TextBox^ box, const std::string &value)
{
	field->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	box->Text = Str(value);
	box->Visibility = Windows::UI::Xaml::Visibility::Visible;
	// After the layout that shows it: a collapsed box takes no focus.
	WeakReference weak(box);
	Dispatcher->RunAsync(Windows::UI::Core::CoreDispatcherPriority::Low, ref new Windows::UI::Core::DispatchedHandler([weak]()
	{
		if (TextBox^ b = weak.Resolve<TextBox>())
		{
			b->Focus(Windows::UI::Xaml::FocusState::Programmatic);
			b->SelectionStart = b->Text->Length();
		}
	}));
}

void ProfilePage::Commit(TextBox^ box)
{
	if (box->Visibility != Windows::UI::Xaml::Visibility::Visible)
	{
		return;  // Enter's focus change: committed already
	}
	ControlClient &client = AppHost::Current().Client();
	const std::string text = Trimmed(box->Text);
	if (box == NameBox)
	{
		if (!text.empty() && text != _name)
		{
			client.UpdateProfile(sup::wire::UpdateProfile::Name, text);
			_name = text;
		}
		NameField->Visibility = Windows::UI::Xaml::Visibility::Visible;
	}
	else
	{
		if (text != _about)
		{
			client.UpdateProfile(sup::wire::UpdateProfile::About, text);
			_about = text;
		}
		AboutField->Visibility = Windows::UI::Xaml::Visibility::Visible;
	}
	box->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	ShowTexts();
}

void ProfilePage::OnNameClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Edit(NameField, NameBox, _name);
}

void ProfilePage::OnAboutClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Edit(AboutField, AboutBox, _about);
}

void ProfilePage::OnBoxKey(Object^ sender, Windows::UI::Xaml::Input::KeyRoutedEventArgs^ e)
{
	if (e->Key == Windows::System::VirtualKey::Enter)
	{
		e->Handled = true;
		Commit(safe_cast<TextBox^>(sender));
	}
}

void ProfilePage::OnBoxLostFocus(Object^ sender, RoutedEventArgs^ e)
{
	(void) e;
	Commit(safe_cast<TextBox^>(sender));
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
