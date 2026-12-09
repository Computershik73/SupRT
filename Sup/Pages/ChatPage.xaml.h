//
// ChatPage.xaml.h
// A chat (spec UI §5.5): WhatsApp 2.16's ChatPage - its title with the
// subtitle of ChatPageViewModel, the inverted message list, the input. One
// page for every chat, kept (NavigationCacheMode Required, spec §7.4): a new
// navigation opens the app's one MessageModel on the JID it carries; leaving
// it backwards closes it; a page on top of it (info, U4) leaves it open.
//
// The title (modern Metro, spec M §6.3): the picture, the name and under it
// what presence says - typing, recording, online, last seen - or a group's
// members, always in the accent's text colour; nothing while not known (no
// 2.16 "tap for info": the tilt shows it is tappable). A change fades out and
// in (200 ms each). "Typing" lapses after 25 s without news, as WhatsApp's
// composing timeout. The call and the video call stand at its right, a
// person's chat only. Under the newest message "typing..." too (modern
// Metro), and over the input a "down" button with what came, while the list
// is a screen or more from its bottom.
//
// A held bubble opens WhatsApp's message menu (MessageMenu.GetMessageMenuItems
// 2.16, with 2.18's "delete for everyone"): star / unstar (protocol 21, online only),
// copy (texts; the phone's clipboard through Platform/), delete (asks; ours on
// the server and younger than 60 h may go for everyone), forward (texts and
// files: the recipient picker, "forward to ...?", then that chat over the main
// page; one not downloaded stops all with BadForward), "message <author>"
// (someone else's in a group), info (ours; U5: off). "Select messages" in the
// app bar's menu turns the list's check boxes on, and the bar into forward
// (1 to 10, as 2.16) / copy / delete for the selection, as 2.16's select-mode
// bar; Back leaves it. "Reply" - or a bubble swiped right (modern Metro §6.3)
// - puts the quote over the input box.
//
// The input (2.16's ChatPage.InputMode): the box with the phone's keyboard,
// or the attach panel in the keyboard's place (the app bar's attach button,
// which turns into the keyboard button meanwhile; Back closes the panel).
// A tile closes the panel and opens the phone's picker (PickerContinuation:
// the app leaves, and the file is sent when it comes back to App::OnActivated).
// The page shrinks above the keyboard itself (InputPane.Showing,
// EnsuredFocusedElementInView) and remembers its height for the panel - 0.4
// of the page before the keyboard was ever seen. The panels come up from
// under the page's bottom and Back sends them back there
// (ChatInputPanel::ShowAttach); where the keyboard takes or leaves their room
// they change places with it at once; the keyboard itself carries the input
// line and the list to their place in sight (FitBottom). Send: SendText with the
// reply's message, the box emptied, the list to its newest. The box's text
// is kept per chat in memory while the app lives (no drafts in sup.db).
// The chat's own search (the bar's fourth button, modern Metro §6.3): a field
// in the title's place (dropping over it), the bar older / newer through what
// it found; Back ends it, and so does the keyboard going while the field is
// empty (its own Back took the keyboard only, and a second one was needed). A found message, a quote's tap and ShowMessage bring the message into
// the list in one read (MessageModel::RevealOlder) and light it.
// A day's title tapped opens the day picker (Views/DayPicker, the user's,
// 2026-11-23): the chat's days read on the Reader's thread, the app bar
// hidden while it shows, Back closes it; a day picked is read in the same way
// and its first message put at the top, under its title.
// Opening another chat on this page (a group author's) and coming back
// reopens the first: the page is one for all chats.
//
// The page comes by the platform's continuum (modern Metro §5): the tapped
// row's or pinned tile's name flies into the title (the entrance element),
// and Back flies it home. The name is handed to the frame for that one
// navigation (Open, ContinuumNavigationTransitionInfo::ExitElement): marked
// in the template with the list as exit container, a tile's tap flew the
// first row's name - the tiles are a GridView inside the list's first item. A hand-made flight of the name with its picture (NameFlight) stood
// here before; the spec takes the system's, so the page needs no fade, no
// quiet navigation and no measuring of rows. From anywhere else the same
// transition plays with no element flying.
//
// The status bar is shown and see-through (WhatsApp's SystemTray.Opacity 0),
// set on Loaded as every screen does (spec §7.5). Back and the core are heard
// from Loaded to Unloaded. UI thread only.
//

#pragma once

#include <map>
#include <string>
#include <vector>

#include "Pages\ChatPage.g.h"
#include "Views\AttachPanel.xaml.h"
#include "Views\ChatInputPanel.xaml.h"
#include "Views\EmojiPanel.xaml.h"
#include "Views\DayPicker.xaml.h"
#include "Views\MessageListView.xaml.h"
#include "Data\reader.h"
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

		internal:
			// A chat with one of its messages in sight and lit (the info page's
			// media tab: an audio there opens here; the user plays it), read
			// into the window in one go (MessageModel::RevealOlder).
			static void ShowMessage(Platform::String^ jid, int64_t msgId);
			// The next opening of a chat shows its search (the info page's "search").
			static void OpenOnSearch();
			// The chat jid, from wherever the caller is; flying: the name that
			// flies into the title (a row's, a tile's), or null.
			static void Open(Platform::String^ jid, Windows::UI::Xaml::UIElement^ flying);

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
			void ShowBar();
			void SetSelecting(bool on);
			void Copy(const std::vector<ViewModels::MessageItem^> &items);
			void ConfirmDelete(const std::vector<ViewModels::MessageItem^> &items);
			void Forward(const std::vector<ViewModels::MessageItem^> &items);
			void OpenChat(Platform::String^ jid);
			void Send();
			void UpdateSend();
			// slide: the panel comes or goes in sight (ChatInputPanel::ShowAttach);
			// not where the keyboard follows it.
			void SetAttach(bool on, bool slide = true);  // off closes the emoji keyboard too
			void SetEmoji(bool on, bool slide = true);
			// The page ends over the keyboard; slide: the input line and the list
			// go there in sight (not where a panel and the keyboard change places).
			void FitBottom(bool slide);
			void OnSearchSized(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			void ShowInfo();  // Pages/ChatInfoPage for this chat
			void RevealWanted();  // the message ShowMessage asked for, once the latest are in
			void SetSearching(bool on);
			void ShowDays(int64_t tsMs);  // the day picker, the day of tsMs in sight
			void OnSearchChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::TextChangedEventArgs^ e);
			void Search();
			void StepFound(int by);  // +1 older, -1 newer
			void ShowFound();
			void ShowAvatar();  // the header's picture, from the chat's header row
			void OnBannerTapped(Platform::Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e);
			void OnCall(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnDown(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void ShowDown();
			void OnVideoCall(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnKeyboard(bool shown, Windows::Foundation::Rect occluded);
			Platform::String^ AuthorOf(ViewModels::MessageItem^ item);

			Platform::String^ _jid;
			bool _selecting;
			bool _readOnly;
			double _keyboard;                // the keyboard's last height; 0: not seen yet
			double _keyboardRoom;            // the page's bottom room for it now; 0: it is down
			bool _downShown;                 // the "down" button is up (or coming)
			Windows::UI::Xaml::Media::Animation::Storyboard^ _downBoard;
			Windows::UI::Xaml::Media::Animation::Storyboard^ _searchBoard;
			std::map<std::wstring, std::wstring> _drafts;  // jid -> the box's text
			Windows::UI::Xaml::Controls::AppBarButton^ _send;
			Windows::UI::Xaml::Controls::AppBarButton^ _attach;
			Views::AttachPanel^ _attachPanel;  // nullptr until first opened
			Windows::UI::Xaml::Controls::AppBarButton^ _emoji;
			Views::EmojiPanel^ _emojiPanel;    // nullptr until first opened
			bool _emojiShown;                  // it has the attach panel's room
			Windows::Foundation::EventRegistrationToken _showingToken;
			Windows::Foundation::EventRegistrationToken _hidingToken;
			Windows::UI::Xaml::Controls::AppBarButton^ _forwardSelected;  // the select-mode bar's
			Windows::UI::Xaml::Controls::AppBarButton^ _copySelected;
			Windows::UI::Xaml::Controls::AppBarButton^ _deleteSelected;
			int _groupOnline;                // a group's members online, as Presence last said
			bool _searching;                 // the chat's search is open
			std::vector<int64_t> _found;     // what it found, newest first
			int _foundAt;                    // the one shown
			sup::data::JobToken _searchJob;
			sup::data::JobToken _daysJob;    // the day picker's read
			bool _barHidden;                 // the app bar hidden by the day picker
			Windows::UI::Xaml::DispatcherTimer^ _searchDelay;
			Platform::String^ _avatarUri;    // the header's picture as asked for
			Platform::String^ _presence;     // what presence says now; nullptr none
			bool _activity;                  // typing or recording
			Windows::UI::Xaml::DispatcherTimer^ _typingTimer;
			int _modelSubscription;
			int _presenceSubscription;
			int _languageSubscription;
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
