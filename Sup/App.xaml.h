//
// App.xaml.h
// The application: launch, the frame, suspension, and the one AppHost that
// owns the app's services (spec §7.1).
//

#pragma once

#include "App.g.h"

namespace Sup
{
	ref class App sealed
	{
	public:
		App();

		virtual void OnLaunched(Windows::ApplicationModel::Activation::LaunchActivatedEventArgs^ e) override;

	internal:
		// The two ways in (spec §7.4), each with the back stack cleared: the
		// setup wizard (first run, after a logout) and the main page (fromSetup:
		// the wizard just signed in, "Sup" is already in place).
		static void ShowSetup();
		static void ShowMain(bool fromSetup);
		// fn once the launch's splash screen is gone (at once if it is): an
		// intro begun before plays under it - the splash stays a few hundred
		// milliseconds after the first page is drawn. UI thread.
		static void WhenSplashGone(std::function<void()> fn);

	private:
		Windows::UI::Xaml::Media::Animation::TransitionCollection^ _transitions;
		Windows::Foundation::EventRegistrationToken _firstNavigatedToken;

		void OnSuspending(Platform::Object^ sender, Windows::ApplicationModel::SuspendingEventArgs^ e);
		void OnResuming(Platform::Object^ sender, Platform::Object^ e);
		void RootFrame_FirstNavigated(Platform::Object^ sender, Windows::UI::Xaml::Navigation::NavigationEventArgs^ e);
	};
}
