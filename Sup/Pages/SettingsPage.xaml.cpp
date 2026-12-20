//
// SettingsPage.xaml.cpp
//

#include "pch.h"
#include "Pages\SettingsPage.xaml.h"
#include "Pages\BackgroundPage.xaml.h"
#include "Pages\DesignProbePage.xaml.h"
#include "Pages\ProbePage.xaml.h"
#include "Pages\ProfilePage.xaml.h"
#include "Data\languages.h"
#include "Data\mainstatus.h"
#include "Data\phonematch.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "Services\Injector.h"
#include "Services\SelfTest.h"
#include "Controls\Overlay.h"

using namespace Sup::Pages;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::ViewManagement;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

namespace
{
	String^ Utf16(const std::string &s)
	{
		const std::wstring w = sup::data::utf16(s);
		return ref new String(w.c_str(), static_cast<unsigned>(w.size()));
	}

	std::string Utf8(String^ s)
	{
		return sup::data::utf8(s->Data(), s->Length());
	}

	// A ContentDialog draws a string Content on one line, cut at the screen's edge.
	TextBlock^ Wrapped(String^ text)
	{
		TextBlock^ block = ref new TextBlock();
		block->Text = text;
		block->TextWrapping = TextWrapping::Wrap;
		return block;
	}

	const wchar_t *ConnName(sup::wire::Conn conn)
	{
		switch (conn)
		{
		case sup::wire::Conn::LoggedOut:  return L"logged out";
		case sup::wire::Conn::Connecting: return L"connecting";
		case sup::wire::Conn::Pairing:    return L"pairing";
		case sup::wire::Conn::Open:       return L"open";
		case sup::wire::Conn::Offline:    return L"offline";
		}
		return L"?";
	}
}

SettingsPage::SettingsPage()
	: _subscription(0), _languageSubscription(0), _profileSubscription(0), _filling(true)
{
	InitializeComponent();
	ShowTitle();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;

	AppHost &host = AppHost::Current();
	// Its name in its own language, never translated (as the wizard's).
	const int language = sup::data::languageIndex(Utf8(host.Localizer().Language()));
	LanguageValue->Text = Utf16(sup::data::kLanguages[language >= 0 ? language : 1].nativeName);  // 1: en-US
	BackgroundSwitch->IsOn = host.Settings().Background();  // anew each visit: BackgroundPage may have changed it
	CompressSwitch->IsOn = host.Settings().CompressPhotos();
	ShowTheme();
	_me = sup::data::bareJid(host.Client().CurrentState().me);
	StateHead->Text = host.Localizer().GetLower(L"SupSettingsState");
	_filling = false;
#ifdef NDEBUG
	ProbeButton->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	DesignProbeButton->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
#endif

	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (SettingsPage^ self = weak.Resolve<SettingsPage>())
		{
			self->Attach();
		}
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (SettingsPage^ self = weak.Resolve<SettingsPage>())
		{
			self->Detach();
		}
	});
}

void SettingsPage::Attach()
{
	if (_subscription != 0)
	{
		return;
	}
	WeakReference weak(this);
	_subscription = AppHost::Current().Client().Subscribe([weak]()
	{
		if (SettingsPage^ self = weak.Resolve<SettingsPage>())
		{
			self->ShowCore();
		}
	});
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		if (Sup::Controls::Overlay::Any())
		{
			return;  // a layer is up (Controls/Overlay): its Back
		}
		SettingsPage^ self = weak.Resolve<SettingsPage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			self->Frame->GoBack();
		}
	});
	// Each screen sets the status bar when it comes (Loaded), none restores
	// it when it goes: the next one's Loaded may come first. Shown here.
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
	_languageSubscription = AppHost::Current().Localizer().Subscribe([weak]()
	{
		if (SettingsPage^ self = weak.Resolve<SettingsPage>())
		{
			self->ShowTitle();
			self->ShowTheme();  // its name in the new language
			self->StateHead->Text = AppHost::Current().Localizer().GetLower(L"SupSettingsState");
			self->ShowCore();
		}
	});
	_profileSubscription = AppHost::Current().Client().SubscribeProfile([weak](const sup::wire::Profile &profile)
	{
		SettingsPage^ self = weak.Resolve<SettingsPage>();
		if (self != nullptr && profile.jid == self->_me)
		{
			self->ShowProfile(profile);
		}
	});
	if (!_me.empty())
	{
		AppHost::Current().Client().FetchProfile(_me);  // what the core keeps at once, then the server's
	}
	ShowCore();
	ProbeInjector();
}

// The switch only works through CMD Injector, both ways: greyed until it answers.
void SettingsPage::ProbeInjector()
{
	BackgroundSwitch->IsEnabled = false;
	Sup::Controls::Loc::SetKey(BackgroundNote, L"SupBgChecking");
	BackgroundNote->Visibility = Windows::UI::Xaml::Visibility::Visible;
	WeakReference weak(this);
	Injector::Probe([weak](bool reachable)
	{
		SettingsPage^ self = weak.Resolve<SettingsPage>();
		if (self == nullptr)
		{
			return;
		}
		self->BackgroundSwitch->IsEnabled = reachable;
		Sup::Controls::Loc::SetKey(self->BackgroundNote, L"SupBgNeedsInjector");
		self->BackgroundNote->Visibility = reachable ? Windows::UI::Xaml::Visibility::Collapsed
			: Windows::UI::Xaml::Visibility::Visible;
		if (reachable && AppHost::Current().Settings().Background())
		{
			self->ShowBlocked();
		}
	});
}

// supd.blocked: the phone went down while supd's core started at boot (issue
// #2), or the core did not open 3 starts in a row; supd stays off until
// installed again - the switch off and on.
// Said here, not only in the self-test: else background is just silently gone.
void SettingsPage::ShowBlocked()
{
	WeakReference weak(this);
	concurrency::create_task(Windows::Storage::ApplicationData::Current->LocalFolder->GetFileAsync(L"sup\\supd.blocked"))
		.then([weak](concurrency::task<Windows::Storage::StorageFile^> found)
	{
		try
		{
			found.get();
		}
		catch (Exception^)
		{
			return;  // not blocked
		}
		SettingsPage^ self = weak.Resolve<SettingsPage>();
		if (self != nullptr)
		{
			Sup::Controls::Loc::SetKey(self->BackgroundNote, L"SupBgBlocked");
			self->BackgroundNote->Visibility = Windows::UI::Xaml::Visibility::Visible;
		}
	}, concurrency::task_continuation_context::use_current());
}

void SettingsPage::OnCompressToggled(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (!_filling)
	{
		AppHost::Current().Settings().SetCompressPhotos(CompressSwitch->IsOn);
	}
}

void SettingsPage::OnBackgroundToggled(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_filling || BackgroundSwitch->IsOn == AppHost::Current().Settings().Background())
	{
		return;
	}
	if (BackgroundSwitch->IsOn)
	{
		// Not from inside Toggled: this page (not cached) and the switch die
		// with the navigation while XAML still handles the tap on it - an access
		// violation in CInputManager::ProcessPointerMessagesWithInteractionEngine
		// on a Lumia 930. Low priority runs after the input is done.
		WeakReference weak(this);
		Dispatcher->RunAsync(Windows::UI::Core::CoreDispatcherPriority::Low, ref new Windows::UI::Core::DispatchedHandler([weak]()
		{
			SettingsPage^ self = weak.Resolve<SettingsPage>();
			if (self != nullptr && self->Frame != nullptr)
			{
				self->Frame->Navigate(BackgroundPage::typeid, true);
			}
		}));
		return;
	}
	// Off removes supd for good: asked first, as logging out is.
	Localizer &loc = AppHost::Current().Localizer();
	auto dialog = ref new ContentDialog();
	dialog->Title = loc.Get(L"SupBgSetting");
	dialog->Content = Wrapped(loc.Get(L"SupBgRemoveConfirm"));
	dialog->PrimaryButtonText = loc.Get(L"SupBgRemove");
	dialog->SecondaryButtonText = loc.Get(L"Cancel");
	WeakReference weak(this);
	concurrency::create_task(dialog->ShowAsync()).then([weak](concurrency::task<ContentDialogResult> t)
	{
		bool remove = false;
		try
		{
			remove = t.get() == ContentDialogResult::Primary;
		}
		catch (Exception^)
		{
			// The dialog could not be shown (another one is open): nothing done.
		}
		SettingsPage^ self = weak.Resolve<SettingsPage>();
		if (self == nullptr)
		{
			return;
		}
		if (remove)
		{
			self->Frame->Navigate(BackgroundPage::typeid, false);
			return;
		}
		self->_filling = true;
		self->BackgroundSwitch->IsOn = true;  // cancelled: still on
		self->_filling = false;
	}, concurrency::task_continuation_context::use_current());
}

void SettingsPage::ShowTitle()
{
	// PageTitlePanel's large title: the page's name in lower case.
	PageTitle->LargeTitle = AppHost::Current().Localizer().GetLower(L"SettingsTitle");
}

void SettingsPage::Detach()
{
	if (_subscription == 0)
	{
		return;
	}
	AppHost::Current().Client().Unsubscribe(_subscription);
	AppHost::Current().Localizer().Unsubscribe(_languageSubscription);
	AppHost::Current().Client().UnsubscribeProfile(_profileSubscription);
	HardwareButtons::BackPressed -= _backToken;
	_subscription = _profileSubscription = 0;
}

void SettingsPage::ShowProfile(const sup::wire::Profile &profile)
{
	if (!profile.photo.empty())
	{
		// The core's file (as ProfilePhoto takes it), decoded at the card's size.
		auto picture = ref new Windows::UI::Xaml::Media::Imaging::BitmapImage();
		picture->DecodePixelWidth = 160;
		picture->UriSource = ref new Uri(Utf16(profile.photo));
		ProfileImage->Source = picture;
	}
	ProfileName->Text = Utf16(profile.name);
	ProfileAbout->Text = Utf16(profile.about);
}

void SettingsPage::ShowCore()
{
	AppHost &host = AppHost::Current();
	ControlClient &client = host.Client();
	// The main title's words for the connection; where it says nothing, "connected". The first
	// sync's line stays the main page's.
	const wchar_t *key = L"SupSettingsConnected";
	switch (sup::data::mainStatus(client.IsReady(), client.CurrentState().conn, host.Network().IsUp(), false))
	{
	case sup::data::MainStatus::NoNetwork: key = L"SupMainWaitingNetwork"; break;
	case sup::data::MainStatus::Connecting: key = L"SupStatusConnecting"; break;
	default: break;
	}
	StateValue->Text = host.Localizer().GetLower(ref new String(key));
	if (!client.Failure().empty())
	{
		CoreText->Text = Utf16(client.Failure());
		return;
	}
	std::wstring text = L"SupCore ABI " + std::to_wstring(sup_core_abi()) +
		L", protocol " + std::to_wstring(sup::wire::kProtocolVersion);
	if (client.IsReady())
	{
		const sup::wire::State &state = client.CurrentState();
		text += std::wstring(L"\nstate: ") + ConnName(state.conn);
		if (!state.error.empty())
		{
			text += L" - " + sup::data::utf16(state.error);
		}
	}
	CoreText->Text = ref new String(text.c_str());
}

void SettingsPage::OnLanguageClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) e;
	AppHost &host = AppHost::Current();
	auto picker = ref new ListPickerFlyout();
	Primitives::PickerFlyoutBase::SetTitle(picker, host.Localizer().GetUpper(L"SupSetupLanguageHeader"));
	auto names = ref new Platform::Collections::Vector<String^>();
	for (int i = 0; i < sup::data::kLanguageCount; ++i)
	{
		names->Append(Utf16(sup::data::kLanguages[i].nativeName));  // in their own language
	}
	picker->ItemsSource = names;
	picker->SelectedIndex = sup::data::languageIndex(Utf8(host.Localizer().Language()));
	WeakReference weak(this);
	picker->ItemsPicked += ref new TypedEventHandler<ListPickerFlyout^, ItemsPickedEventArgs^>([weak](ListPickerFlyout^ p, ItemsPickedEventArgs^)
	{
		SettingsPage^ self = weak.Resolve<SettingsPage>();
		const int index = p->SelectedIndex;
		if (self == nullptr || index < 0 || index >= sup::data::kLanguageCount)
		{
			return;
		}
		AppHost &h = AppHost::Current();
		String^ tag = Utf16(sup::data::kLanguages[index].tag);
		self->LanguageValue->Text = Utf16(sup::data::kLanguages[index].nativeName);
		if (tag != h.Localizer().Language())
		{
			h.Settings().SetLanguage(tag);
			h.Localizer().SetLanguage(tag);  // every Loc.Key, and the lists' texts, at once
		}
	});
	picker->ShowAt(safe_cast<FrameworkElement^>(sender));
}

namespace
{
	// In UiTheme's order: the index is the value.
	const wchar_t *const kThemeKeys[] = { L"SupThemeSystem", L"SupThemeDark", L"SupThemeBlack", L"SupThemeLight" };
}

void SettingsPage::ShowTheme()
{
	AppHost &host = AppHost::Current();
	ThemeValue->Text = host.Localizer().GetLower(ref new String(kThemeKeys[static_cast<int>(host.Settings().Theme())]));
	ShowThemeNote();
}

void SettingsPage::OnThemeClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) e;
	AppHost &host = AppHost::Current();
	auto picker = ref new ListPickerFlyout();
	Primitives::PickerFlyoutBase::SetTitle(picker, host.Localizer().GetUpper(L"SupSettingsTheme"));
	auto names = ref new Platform::Collections::Vector<String^>();
	for (int i = 0; i <= static_cast<int>(UiTheme::Light); ++i)
	{
		names->Append(host.Localizer().GetLower(ref new String(kThemeKeys[i])));
	}
	picker->ItemsSource = names;
	picker->SelectedIndex = static_cast<int>(host.Settings().Theme());
	WeakReference weak(this);
	picker->ItemsPicked += ref new TypedEventHandler<ListPickerFlyout^, ItemsPickedEventArgs^>([weak](ListPickerFlyout^ p, ItemsPickedEventArgs^)
	{
		SettingsPage^ self = weak.Resolve<SettingsPage>();
		const int index = p->SelectedIndex;
		if (self == nullptr || index < 0 || index > static_cast<int>(UiTheme::Light))
		{
			return;
		}
		AppHost::Current().Settings().SetTheme(static_cast<UiTheme>(index));
		self->ShowTheme();
	});
	picker->ShowAt(safe_cast<FrameworkElement^>(sender));
}

void SettingsPage::ShowThemeNote()
{
	// The theme is taken at launch (App::App): say so while the choice differs.
	const bool later = AppHost::Current().Settings().Theme() != App::LaunchTheme();
	ThemeNote->Text = AppHost::Current().Localizer().Get(L"SupThemeRestart");
	ThemeNote->Visibility = later ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
}

void SettingsPage::OnProfileClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Frame->Navigate(ProfilePage::typeid);
}

void SettingsPage::OnLogoutClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Localizer &loc = AppHost::Current().Localizer();
	auto dialog = ref new ContentDialog();
	dialog->Title = loc.Get(L"SupSettingsLogout");
	dialog->Content = Wrapped(loc.Get(L"SupSettingsLogoutConfirm"));
	dialog->PrimaryButtonText = loc.Get(L"SupSettingsLogout");
	dialog->SecondaryButtonText = loc.Get(L"Cancel");
	concurrency::create_task(dialog->ShowAsync()).then([](concurrency::task<ContentDialogResult> t)
	{
		try
		{
			if (t.get() == ContentDialogResult::Primary)
			{
				// The core wipes sup.db; its LoggedOut State takes the app to
				// the wizard (AppHost), from "sign in".
				AppHost::Current().Client().Logout();
			}
		}
		catch (Exception^)
		{
			// The dialog could not be shown (another one is open): nothing done.
		}
	}, concurrency::task_continuation_context::use_current());
}

void SettingsPage::OnSelfTestClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	SelfTestButton->IsEnabled = false;
	SelfTestText->Text = L"...";
	// Both halves answer on the UI thread, maybe after the page is gone: the
	// callbacks hold it weakly. The app's checks first, then the core's.
	WeakReference weak(this);
	RunAppSelfTest([weak](const std::string &app)
	{
		AppHost::Current().Client().SelfTest([weak, app](const std::string &core)
		{
			std::string report = "app:\n" + app + "core:\n" + core;
			size_t start = 0;
			while (start < report.size())
			{
				size_t end = report.find('\n', start);
				if (end == std::string::npos)
				{
					end = report.size();
				}
				std::wstring line = L"SELFTEST " + sup::data::utf16(report.substr(start, end - start)) + L"\n";
				OutputDebugStringW(line.c_str());
				start = end + 1;
			}
			if (SettingsPage^ page = weak.Resolve<SettingsPage>())
			{
				page->ShowSelfTest(report);
			}
		});
	});
}

void SettingsPage::ShowSelfTest(const std::string &report)
{
	SelfTestText->Text = Utf16(report);
	SelfTestButton->IsEnabled = true;
}

void SettingsPage::OnProbeClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Frame->Navigate(ProbePage::typeid);
}

void SettingsPage::OnDesignProbeClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Frame->Navigate(DesignProbePage::typeid);
}
