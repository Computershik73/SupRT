//
// SetupPage.xaml.h
// The first-run wizard (spec §8.3): language -> notifications (->
// installing supd) -> sign in -> QR code or phone number, until the core
// reports Open; and again from "sign in" after a logout. Its look and timings are the setup design of WhatsAppUWP (its
// code is not reused).
//
// What happens when - the intro and the network's check, a step at a time,
// "no network" and back, supd's install, the end - is Data/wizardflow's state
// machine (WizardFlow, host-tested in tst_wizardflow); it was flags (_busy,
// _shown, _finishing, _resumeStep) and the page's timers, and an install
// ending while a step slid was polled for every 0.1 s. What a step shows and
// where "back" goes are Data/setupflow's (LoginFlow, backTarget). This page
// renders a LoginView, plays the storyboards the machine asks for (its ports)
// and sends it what was tapped. "No network" is the last step, reached only
// from code - not while supd is being installed (WizardFlow's header). Back on
// that step goes through BackgroundSetupView::Leave (its rollback), and the
// step changes when the view says Finished.
//
// The pivot has one item, locked for good, and the steps are children of its
// content shown one at a time; the page moves them itself, as a pivot does:
// the old step away, then the new one in. Not one item
// a step: a locked pivot of 8.1 told to select another item showed the new
// header over empty content (the locked panel keeps only the selected item,
// while the scroll still stood at the old one's place), and unlocking it for
// the move showed the neighbours' headers. The step's header and the step
// fade until the reveal.
//
// The header is a strip of the page's own (_strip, the one item's Header, so it
// stands where the pivot puts a header): the step's name and, greyed as the
// pivot's unselected headers (0.4, 16 apart), the steps still ahead
// (Data/setupflow nextSteps) - a locked pivot hides other headers itself. A step
// change slides the strip as a pivot slides its headers, apart from the
// content's leave and enter (the author's word, 2026-12-09): forward, the step
// done goes out to the left fading (done steps never come back, no cycle) and
// the next one whitens into its place; back, the earlier one comes in from the
// left. Grey is opacity, not a colour: a colour animation would be dependent.
//
// The look is the app's modern Metro (modern Metro spec §6.10), "SUP" kept
// over the pivot (the author's word, 2026-12-09) and flying in - as the main
// page's "connecting..." line, placed and spaced by the same means (not the
// pivot's Title: its row stood "SUP" 8 lower, in a face of its own); the step's
// name in the main page's face (WaPivotHeaderTemplate). The wizard has no
// status bar, the main page has - and the phone's pivot sees to that itself:
// its title stands 38 under the top of the screen with the bar or without (the template's
// PivotPortraitThemePadding, less whatever the bar takes from the page). So
// the pivot gets no room of its own for the bar: given the bar's height above
// it, as it was first, the wizard's title stood exactly that much lower than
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
#include <memory>
#include <string>

#include "Pages\SetupPage.g.h"
#include "Data\phoneformat.h"
#include "Data\setupflow.h"
#include "Data\wizardflow.h"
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

		internal:
			// WizardFlow's ports.
			void Intro();
			void Spin(bool on);
			bool Online();
			void Reveal(bool up, int step);
			void Palette(bool up);
			void Slide(int from, int to);
			void EnterLoginStep();
			void ProbeInjector();
			void SaveLanguage();
			void BeginBackground();
			void LeaveBackground();
			void Finish();

		private:
			void OnLoaded();
			void OnTitleSized(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			void FitPivot();
			void ShowHeader(int index);
			void BuildHeader(const std::vector<int> &steps);
			void MoveHeader(int from, int to, int direction);
			void Attach();
			void Detach();
			Windows::UI::Xaml::FrameworkElement^ StepAt(int index);
			void Show(int index);
			void Leave(Windows::UI::Xaml::FrameworkElement^ step, int to, int direction);
			void Enter(int index, int direction, double delay, double duration);
			void ShowCode(const std::string &code);
			std::string PhoneRegion();
			void ShowPhone();
			void ShowGhost(const sup::data::PhoneEntry &entry);
			void OnState();
			void OnNetwork(bool up);
			void Render();
			void DrawQr(const std::string &qr);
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
			void OnBgFinished(bool ok);
			void OnBackPressed(Windows::Phone::UI::Input::BackPressedEventArgs^ e);

			sup::data::LoginFlow _flow;
			std::shared_ptr<sup::data::WizardPorts> _ports;
			std::shared_ptr<sup::data::WizardFlow> _wizard;  // after _ports: gone before them
			int _subscription;       // ControlClient's
			int _networkListener;    // NetworkMonitor's
			bool _started;           // the machine started (once per page)
			int _probe;              // Injector::Probe's run: an older answer is dropped
			Windows::UI::Xaml::FrameworkElement^ _header;  // the pivot's template part "Header"
			std::string _qrDrawn;
			std::string _codeShown;
			std::string _phoneText;  // the field as last formatted
			bool _formattingPhone;
			int _step;               // the step shown (Show): its header is rebuilt on a language switch
			Windows::UI::Xaml::Controls::StackPanel^ _strip;  // the step names, the one item's Header
			Windows::UI::Xaml::Media::Animation::Storyboard^ _headerBoard;  // the strip's slide under way, or null
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
