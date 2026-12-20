//
// SettingsPage.xaml.h
// Settings (spec §8.3; modern Metro §6.8): our profile as a card (the core's Profile for our JID,
// asked each visit as ProfilePage asks it; a tap opens Pages/ProfilePage), the connection's state
// in the main title's words ("connected" where it says nothing), the theme and the language as
// rows opening the phone's ListPickerFlyout, the language (switched at once, every Loc.Key with
// it; the main page's own texts follow through Localizer::Subscribe), the
// main page's style (the main page swaps its view when shown again), the
// background (Pages/BackgroundPage installs or removes supd; greyed while
// CMD Injector does not answer, as the wizard's step) and logging out - after a ContentDialog, the Logout frame; the core wipes
// sup.db and its State goes LoggedOut, and AppHost leads back to the wizard.
// Below them the self-test of phase 0 and the core's ABI and connection,
// moved here from the old main page.
//
// Not cached: made anew each visit, its boxes read from Settings. The back
// key and the core are heard from Loaded to Unloaded (not
// OnNavigatedTo/From: see MainPage).
//

#pragma once

#include <string>

#include "Pages\SettingsPage.g.h"
#include "wire\protocol.h"

namespace Sup
{
	namespace Pages
	{
		public ref class SettingsPage sealed
		{
		public:
			SettingsPage();

		private:
			void Attach();
			void Detach();
			void ShowCore();
			void OnLanguageClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void ShowTheme();   // the theme's row: its name in the language of the moment
			void OnThemeClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void ShowProfile(const sup::wire::Profile &profile);
			void ShowThemeNote();
			void OnProfileClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnLogoutClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnSelfTestClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnProbeClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnDesignProbeClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnBackgroundToggled(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnCompressToggled(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void ProbeInjector();
			void ShowBlocked();  // supd keeps itself off since a boot went down (SupDaemon/supd.cpp)
			void ShowSelfTest(const std::string &report);

			void ShowTitle();

			int _subscription;  // ControlClient's, while on screen
			int _languageSubscription;  // Localizer's, while on screen
			int _profileSubscription;   // ControlClient's Profile, while on screen
			std::string _me;            // our JID without the device: whose Profile the card shows
			Windows::Foundation::EventRegistrationToken _backToken;
			bool _filling;      // the boxes are being set from Settings: no saving
		};
	}
}
