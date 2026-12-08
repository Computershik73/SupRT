//
// MetroMainView.xaml.h
// The Metro main page (spec UI §5.2, modern Metro §6.1): the system pivot
// with chats, calls (voip plan V4), statuses (Views/StatusGrid)
// and people (Views/PeopleList: 2.16's favorites and all in one). The
// unread chats and the missed calls are counted in their tabs' headers
// (ViewModels/TabHeader, remade when a count moves). Showing the calls tab
// marks the call log seen, as 2.16's LastSeenMissedCallTimeUtc; leaving the
// statuses marks them seen. 2.18's own row of tabs over a headless pivot is
// gone: the pivot as the system draws it. The headers are WhatsApp's
// strings in lower case (Localizer::GetLower), set from code and again
// after a language switch.
//
// Each tab has its commands (modern Metro §6.1): chats - search, new chat,
// new group, and in the menu profile and archived chats (Pages/
// ArchivedChatsPage); calls - search, new call, "delete call history";
// statuses - a text status, a photo; people - search; on every tab settings
// and about. WhatsApp's PNGs as BitmapIcon, the labels in lower case. They go
// into the page's one CommandBar (ShowAppBar), never a bar of their own: on
// WP8.1 a Page.BottomAppBar replaced while the page comes on screen hides the
// app bar for good (MainPage.xaml.h). Made anew on a tab change and after a
// language switch.
//
// Intro (from the page at launch): the phone's turnstile feather at its own
// numbers - the title and the headers show whole at its gate, the chat rows
// turn in one after another (ChatListPanel::Intro).
// The frame's own turnstile with its staggered rows (MainPage.xaml) brings
// the page from the wizard and back from other pages, but not at launch: for
// the first page it runs under the splash screen (seen on the emulator, even
// with the page navigated after Activate).
//
// IntroFromSetup (from the page when the wizard has just signed in): the
// title is already there - the wizard's own stood in the same spot - so only
// the headers fade in and the chats slide in from the right, as one more
// step of the wizard (SetupPage::Enter's move and timings).
//
// On screen (Loaded to Unloaded): the status bar shown, with no progress;
// the title says what the connection does while it is not simply there
// (Data/mainstatus: the core's state, the phone's network, and after the
// wizard the first sync, watched by the Changed frames and checked once a
// second while it lasts) - and only then: connected, there is no title, and
// the pivot slides by the room the line takes or gives back (MoveHeaders);
// the hardware back key closes the people tab's jump list before it leaves
// the app; the address book is read the first time people is shown.
// UI thread only.
//

#pragma once

#include <functional>

#include "Data\mainstatus.h"

#include "Views\CallHistoryList.xaml.h"
#include "Views\ChatListPanel.xaml.h"
#include "Views\PeopleList.xaml.h"
#include "Views\StatusGrid.xaml.h"
#include "ViewModels\TabHeader.h"
#include "Views\MetroMainView.g.h"

namespace Sup
{
	namespace Views
	{
		public ref class MetroMainView sealed
		{
		public:
			MetroMainView();

		internal:
			// The app's launch: the page turns in as the phone's own apps do.
			void Intro();
			// The wizard's end: the title stays, the rest comes as its next step.
			void IntroFromSetup();
			// bar: the page's app bar, whose commands the view sets; openSettings:
			// the settings page.
			void SetPage(Windows::UI::Xaml::Controls::CommandBar^ bar, std::function<void()> openSettings);

		private:
			void OnLoaded();
			void Detach();
			// Runs change (the connection's line taking or giving room) and slides
			// the pivot by the room it took or gave back (the pivot's top margin).
			void MoveHeaders(std::function<void()> change);
			void ShowHeaders();
			void ShowUnread();
			void ShowStatus();
			void ShowAppBar();
			void FillAppBar(int tab);

			Windows::UI::Xaml::Controls::CommandBar^ _bar;  // the page's
			int _barTab;  // whose commands _bar holds; -1 none (or another language)
			std::function<void()> _openSettings;
			PeopleList^ _people;
			Windows::Foundation::EventRegistrationToken _backToken;
			int _chatsSubscription;     // ChatListModel's, while on screen
			int _callsSubscription;     // CallLogModel's, while on screen
			int _languageSubscription;  // Localizer's, while on screen
			int _stateSubscription;     // ControlClient's, while on screen
			int _changedSubscription;   // its Changed frames', for the first sync
			int _networkSubscription;   // NetworkMonitor's, while on screen
			bool _fromSetup;            // IntroFromSetup asked, not played yet
			bool _open;                 // the connection as ShowStatus last saw it
			sup::data::SyncWatch _sync;
			unsigned _syncFrames;  // the client's SyncFrames last seen
			Windows::UI::Xaml::DispatcherTimer^ _syncTimer;  // while _sync is active
		};
	}
}
