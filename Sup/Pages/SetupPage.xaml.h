//
// SetupPage.xaml.h
// The first-run wizard (spec §8.3): language -> style -> sign in -> QR code or
// phone number, until the core reports Open; and again from "sign in" after
// a logout. Its look and timings are the setup design of WhatsAppUWP (its
// code is not reused).
//
// What a step shows and where "back" goes are decided in Data/setupflow
// (LoginFlow, host-tested); this page only renders a LoginView, sequences the
// storyboards and sends what LoginFlow says. "No network" is the pivot's
// last item, reached only from code (steps change only from code: the pivot
// is locked).
//
// UI thread only. Timers, storyboards and replies hold the page weakly; the
// core's state and network subscriptions end in OnNavigatedFrom.
//

#pragma once

#include <functional>
#include <string>

#include "Pages\SetupPage.g.h"
#include "Data\setupflow.h"

namespace Sup
{
	namespace Pages
	{
		public ref class SetupPage sealed
		{
		public:
			SetupPage();

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			void OnLoaded();
			void Check(bool retry);
			void AfterCheck(bool up, bool retry);
			void GoTo(int index);
			int Step() const;
			void EnterLoginStep();
			void OnState();
			void OnNetwork(bool up);
			void Render();
			void DrawQr(const std::string &qr);
			void Finish();
			void After(double seconds, std::function<void()> fn);
			void Fade(Windows::UI::Xaml::UIElement^ target, double from, double to, double delay, double duration);

			void OnNext(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnBack(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnByQr(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnByPhone(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnGetCode(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnRetry(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnQrTapped(Platform::Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e);
			void OnLanguageChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::SelectionChangedEventArgs^ e);
			void OnBackPressed(Windows::Phone::UI::Input::BackPressedEventArgs^ e);

			sup::data::LoginFlow _flow;
			int _subscription;       // ControlClient's
			int _networkListener;    // NetworkMonitor's
			bool _started;           // the intro ran (once per page)
			bool _shown;             // the wizard is on screen
			bool _busy;              // a step change is sliding: taps wait
			bool _finishing;
			int _resumeStep;         // where "no network" returns to
			std::string _qrDrawn;
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
