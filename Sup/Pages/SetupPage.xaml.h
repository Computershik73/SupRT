//
// SetupPage.xaml.h
// The first-run wizard (spec §8.3): language -> notifications (->
// installing supd) -> sign in -> QR code or phone number, until the core
// reports Open; and again from "sign in" after a logout. Its look and timings are the setup design of WhatsAppUWP (its
// code is not reused).
//
// What a step shows and where "back" goes are decided in Data/setupflow
// (LoginFlow, host-tested); this page only renders a LoginView, sequences the
// storyboards and sends what LoginFlow says. "No network" is the last step,
// reached only from code - but not while supd is being installed: CMD
// Injector is on the phone, the install goes on offline, and its end must not
// move the wizard from under "no network". Back on that step goes through
// BackgroundSetupView::Leave (its rollback), and the step changes when the
// view says Finished.
//
// The pivot has one item, locked for good, and the steps are children of its
// content shown one at a time; the page moves them itself, as a pivot does:
// the old step away, then the new one in. Not one item
// a step: a locked pivot of 8.1 told to select another item showed the new
// header over empty content (the locked panel keeps only the selected item,
// while the scroll still stood at the old one's place), and unlocking it for
// the move showed the neighbours' headers. The step's header and the step
// fade until the reveal; "SUP" in the pivot's title stays visible and flies in.
//
// The title is the main page's (MainPageTitlePanel in the same system pivot)
// and must not move when the main page takes over. The wizard has no status
// bar, the main page has - and the phone's pivot sees to that itself: its
// title stands 38 under the top of the screen with the bar or without (the
// template's PivotPortraitThemePadding, less whatever the bar takes from the
// page). So the pivot gets no room of its own for the bar: given the bar's
// height above it, as it was first, "SUP" stood exactly that much lower than
// the main page's (seen on a phone: 67 px at scale 2.6).
//
// UI thread only. Timers, storyboards and replies hold the page weakly; the
// core's state, network and back key subscriptions live from Loaded to
// Unloaded (Attach / Detach), not OnNavigatedTo/From: the frame calls
// OnNavigatedFrom at every suspension (GetNavigationState) and no
// OnNavigatedTo follows on resume.
//

#pragma once

#include <functional>
#include <string>

#include "Pages\SetupPage.g.h"
#include "Data\phoneformat.h"
#include "Data\setupflow.h"
#include "Views\BackgroundSetupView.xaml.h"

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

		private:
			void OnLoaded();
			void Attach();
			void Detach();
			void Check(bool retry);
			void AfterCheck(bool up, bool retry);
			void GoTo(int index);
			int Step() const;
			Windows::UI::Xaml::FrameworkElement^ StepAt(int index);
			void Show(int index);
			void Leave(Windows::UI::Xaml::FrameworkElement^ step, int direction);
			void Enter(int direction, double delay, double duration);
			void ShowCode(const std::string &code);
			std::string PhoneRegion();
			void ShowPhone();
			void ShowGhost(const sup::data::PhoneEntry &entry);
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
			void OnPhoneChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::TextChangedEventArgs^ e);
			void OnLanguageChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::SelectionChangedEventArgs^ e);
			void OnBgEnable(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnBgSkip(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void ProbeInjector();
			void OnBgFinished(bool ok);
			void GoToWhenFree(int index);
			void OnBackPressed(Windows::Phone::UI::Input::BackPressedEventArgs^ e);

			sup::data::LoginFlow _flow;
			int _subscription;       // ControlClient's
			int _networkListener;    // NetworkMonitor's
			bool _started;           // the intro ran (once per page)
			bool _shown;             // the wizard is on screen
			bool _busy;              // a step change is sliding: taps wait
			bool _finishing;
			int _step;               // the step shown (SetupStep; kOffline)
			int _resumeStep;         // where "no network" returns to
			int _probe;              // Injector::Probe's run: an older answer is dropped
			Windows::UI::Xaml::FrameworkElement^ _header;  // the pivot's template part "Header"
			std::string _qrDrawn;
			std::string _codeShown;
			std::string _phoneText;  // the field as last formatted
			bool _formattingPhone;
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
