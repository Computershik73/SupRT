//
// App.xaml.h
// The application: launch, the return from the phone's file picker (WP8.1's
// AndContinue pickers come back as an activation), the frame, suspension, and
// the one AppHost that owns the app's services (spec §7.1).
//

#pragma once

#include "App.g.h"
#include "Services\Settings.h"

namespace Sup
{
	ref class App sealed
	{
	public:
		App();

		virtual void OnLaunched(Windows::ApplicationModel::Activation::LaunchActivatedEventArgs^ e) override;
		// Back from the phone's file picker (PickFileContinuation): a running app
		// just sends the file; one the system closed meanwhile starts as a launch
		// would and opens the chat the pick was for first.
		virtual void OnActivated(Windows::ApplicationModel::Activation::IActivatedEventArgs^ e) override;

	internal:
		// The two ways in (spec §7.4), each with the back stack cleared: the
		// setup wizard (first run, after a logout) and the main page (fromSetup:
		// the wizard just signed in, the title is already in place).
		static void ShowSetup();
		static void ShowMain(bool fromSetup);
		// A chat right over the main page, whatever was between (2.16's
		// NavUtils.NavigateToChat, clearStackTo ContactsPage): after a forward
		// or a new chat, Back leads to the main page.
		static void ShowChat(Platform::String^ jid);
		// What came over a page by a picture of it and a quiet navigation
		// (App::Seamless) - About, the call, the viewer, the map - are layers
		// over the live page now (Controls/Overlay); a quiet navigation is
		// Controls/QuietTransitionInfo.
		// fn once the launch's splash screen is gone (at once if it is): an
		// intro begun before plays under it - the splash stays a few hundred
		// milliseconds after the first page is drawn. UI thread.
		static void WhenSplashGone(std::function<void()> fn);
		// The theme this run was started with (Settings::Theme at launch): a
		// change in Settings shows from the next launch.
		static Services::UiTheme LaunchTheme();

	private:
		// The window's content for any activation: the services, the frame, the
		// first page; then chat (a JID, "" none) on top of the main page.
		void Open(Windows::ApplicationModel::Activation::IActivatedEventArgs^ e, Platform::String^ arguments, Platform::String^ chat);
		void OnSuspending(Platform::Object^ sender, Windows::ApplicationModel::SuspendingEventArgs^ e);
		void OnResuming(Platform::Object^ sender, Platform::Object^ e);
	};
}
