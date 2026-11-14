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
// With pinned chats the list is grouped (ShowGroups): under "pinned" one
// row of their tiles (PinnedRow, its GridView over the model's pinned part)
// with a "+" in the next square while there are fewer than three - it picks
// a chat to pin (OnPinAdd) - and under "chats" the rows; the headers are the
// design's day label and stick to the list's top as the people tab's
// letters do. Without pins the list is the rows alone, no header. The mode
// changes the list's source (the scroll goes back to the top): only at the
// first pin, the last unpin and a language switch.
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
		// The tiles' row: the first group's only item (Tiles: ChatListModel's pinned part).
		[Windows::UI::Xaml::Data::Bindable]
		public ref class PinnedRow sealed
		{
		public:
			property Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ Tiles
			{
				Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ get() { return _tiles; }
			}

		internal:
			PinnedRow(Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ tiles) : _tiles(tiles) {}

		private:
			Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ _tiles;
		};

		// One group of the grouped list: its header's word and its items (the
		// model's own vector for the rows, so they merge in place as ever).
		[Windows::UI::Xaml::Data::Bindable]
		public ref class ChatGroup sealed
		{
		public:
			property Platform::String^ Title { Platform::String^ get() { return _title; } }
			property Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ Items
			{
				Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ get() { return _items; }
			}

		internal:
			ChatGroup(Platform::String^ title, Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ items)
				: _title(title), _items(items) {}

		private:
			Platform::String^ _title;
			Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ _items;
		};

		// A chat's row or the tiles' row, each its template.
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class ChatRowTemplateSelector sealed : Windows::UI::Xaml::Controls::DataTemplateSelector
		{
		public:
			property Windows::UI::Xaml::DataTemplate^ Row;
			property Windows::UI::Xaml::DataTemplate^ Pinned;

		protected:
			virtual Windows::UI::Xaml::DataTemplate^ SelectTemplateCore(Platform::Object^ item) override;
			virtual Windows::UI::Xaml::DataTemplate^ SelectTemplateCore(Platform::Object^ item,
				Windows::UI::Xaml::DependencyObject^ container) override;
		};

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
			// "mute" (2.16's durations at at) and "clear chat" (asked first), for
			// the chat page's menu too.
			static void ShowMuteMenu(Platform::String^ jid, Windows::UI::Xaml::FrameworkElement^ at);
			static void ConfirmClear(Platform::String^ jid, Platform::String^ title);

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
			void OnPinnedLoaded(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnPinnedPressed(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnPinAdd(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			// Grouped ("pinned", "chats") while any chat is pinned, a plain list
			// otherwise; made anew when that flips or the headers' words are not
			// the language's any more - compared, not told: the language is
			// switched in Settings, while this page is unloaded and hears nothing.
			void ShowGroups();
			// The "+" in the cell after the last tile; hidden at three.
			void PlacePinAdd();

			int _subscription;  // ChatListModel's, while on screen
			int _languageSubscription;  // Localizer's, while on screen
			bool _introPending;  // Intro asked, the rows not turned in yet
			bool _syncing;
			double _introDelay;
			bool _grouped;      // the list shows the groups
			Platform::String^ _pinnedTitle;  // "pinned" as the headers have it
			Windows::UI::Xaml::Controls::Grid^ _pinnedRoot;  // the tiles' row on screen, or nullptr
			double _tileSide;   // a tile's side, DIP; 0 before the row's first layout
		};
	}
}
