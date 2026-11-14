//
// ChatListPanel.xaml.h
// The chats tab, shared by the Zune and Metro views: WhatsApp's chat list
// over the app's ChatListModel, WhatsApp's numbers x 0.8 (spec UI 3.1).
// The list is the model's own vector - the panel adds nothing to
// it - so a view swapped (Settings: Zune <-> Metro) shows the same items at
// once. WhatsApp's "Tap ➕ to start a new chat" shows only once the model has
// loaded: before its first answer an empty list means nothing yet; it is made
// in code ({0} in the string) and again after a language switch.
//
// Holding a row or a pinned chat's tile opens the chat's menu (modern Metro
// §6.1, ShowChatMenu - the archive page shows the same), made anew each time
// in the language of the moment: read / unread, pin to the top (three at
// most, as WhatsApp), archive, mute (8 hours, a week, a year: 2.16's), delete
// (asked first), the info page, pin to Start (a SecondaryTile per chat,
// Data/tileid). Changing the chat goes through WhatsApp (ChatAction,
// protocol 20), so those items are off while not connected; a refusal is said.
//
// Intro: Metro's launch, the rows on screen (or the empty text) turn in one
// after another as the phone's turnstile feather (Motion::AddTurnstileIn).
// The chats come from sup.db after the page is up, so the feather waits for
// the model's first answer, lays the rows out at once (UpdateLayout, once)
// to know which are on screen; the list is hidden until then, so a row never
// shows before it turns in.
//
// The model is heard from Loaded to Unloaded (not OnNavigatedTo/From: see
// MainPage). UI thread only.
//

#pragma once

#include "Views\ChatListPanel.g.h"

namespace Sup
{
	namespace Views
	{
		public ref class ChatListPanel sealed
		{
		public:
			ChatListPanel();

		internal:
			// Metro's launch: the rows turn in from delay (seconds) on, once they
			// are there; delay < 0: hidden until a later call with the delay.
			void Intro(double delay);
			// The first sync is on: an empty list is not "no chats yet" - the
			// help to start one waits until the chats have come.
			void SetSyncing(bool on);
			// The chat's menu at `at` (a row, a tile, the archive page's row).
			static void ShowChatMenu(ViewModels::ChatItem^ chat, Windows::UI::Xaml::FrameworkElement^ at);

		private:
			void ShowEmpty();
			// jid's row on screen: its name's text block and where it rests in the
			// frame (NameFlight::RestSpot); false: no such row realized.
			bool NameOf(Platform::String^ jid, Windows::UI::Xaml::Controls::TextBlock^ *name,
				Windows::Foundation::Point *spot, Windows::UI::Xaml::Controls::Image^ *picture);
			void LandName();
			void TryIntro();
			void RunIntro();
			void OnRowClick(Platform::Object^ sender, Windows::UI::Xaml::Controls::ItemClickEventArgs^ e);
			void OnRowHolding(Platform::Object^ sender, Windows::UI::Xaml::Input::HoldingRoutedEventArgs^ e);
			void OnPinnedSizeChanged(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);

			int _subscription;  // ChatListModel's, while on screen
			int _languageSubscription;  // Localizer's, while on screen
			bool _introPending;  // Intro asked, the rows not turned in yet
			bool _syncing;
			double _introDelay;
		};
	}
}
