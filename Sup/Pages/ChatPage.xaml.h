//
// ChatPage.xaml.h
// A chat (spec UI §5.5): WhatsApp 2.16's ChatPage - its title with the
// subtitle of ChatPageViewModel, the inverted message list, the input. One
// page for every chat, kept (NavigationCacheMode Required, spec §7.4): a new
// navigation opens the app's one MessageModel on the JID it carries; leaving
// it backwards closes it; a page on top of it (info, U4) leaves it open.
//
// The subtitle, as ChatSubtitleText: for 2.5 s "tap here for contact / group
// info", then what presence says - typing (accent, SemiBold), recording,
// online, last seen - or a group's members; each change fades out and in
// (200 ms each). "Typing" lapses after 25 s without news, as WhatsApp's
// composing timeout.
//
// The status bar is shown and see-through (WhatsApp's SystemTray.Opacity 0),
// set on Loaded as every screen does (spec §7.5). Back and the core are heard
// from Loaded to Unloaded. UI thread only.
//

#pragma once

#include "Pages\ChatPage.g.h"
#include "Views\MessageListView.xaml.h"
#include "wire\protocol.h"

namespace Sup
{
	namespace Pages
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class ChatPage sealed
		{
		public:
			ChatPage();

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			void Attach();
			void Detach();
			void ShowHeader();
			void ShowSubtitle();
			void SetSubtitle(Platform::String^ text, bool activity);
			void OnPresence(const sup::wire::Presence &p);
			void OnHeld(ViewModels::MessageItem^ item, Windows::UI::Xaml::FrameworkElement^ bubble);

			Platform::String^ _jid;
			bool _tipOver;                   // the 2.5 s "tap for info" passed
			Platform::String^ _presence;     // what presence says now; nullptr none
			bool _activity;                  // typing or recording
			Windows::UI::Xaml::DispatcherTimer^ _tipTimer;
			Windows::UI::Xaml::DispatcherTimer^ _typingTimer;
			Windows::UI::Xaml::Media::Animation::Storyboard^ _fade;
			int _modelSubscription;
			int _presenceSubscription;
			int _languageSubscription;
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
