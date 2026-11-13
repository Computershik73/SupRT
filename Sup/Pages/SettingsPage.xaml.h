//
// SettingsPage.xaml.h
// Settings (spec §8.3): our profile (Pages/ProfilePage), the language (switched at once, every Loc.Key with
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

#include "Pages\SettingsPage.g.h"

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
			void OnLanguageChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::SelectionChangedEventArgs^ e);
			void FillThemes();
			void OnThemeChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::SelectionChangedEventArgs^ e);
			void ShowThemeNote();
			void OnProfileClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnLogoutClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnSelfTestClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnProbeClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnDesignProbeClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnBackgroundToggled(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void ProbeInjector();
			void ShowSelfTest(const std::string &report);

			void ShowTitle();

			int _subscription;  // ControlClient's, while on screen
			int _languageSubscription;  // Localizer's, while on screen
			Windows::Foundation::EventRegistrationToken _backToken;
			bool _filling;      // the boxes are being set from Settings: no saving
		};
	}
}
