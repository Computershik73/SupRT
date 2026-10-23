//
// MetroMainView.xaml.h
// The Metro main page (spec §8.4): WhatsApp 2.18's ContactsPage - TabHeader
// over a pivot of Chats, Calls and Status that shows only its items - in its
// numbers x 0.8 (no zoom box: spec UI 3.1). WhatsApp replaced the pivot's template to give its
// title and header rows no height; WinRT 8.1's Pivot keeps its header panel
// inside the ScrollViewer that swipes the items, so instead of a template of
// our own (whose parts the control looks up by name) the title and the
// header panel of the system's template are collapsed once it is applied.
// WhatsApp also collapsed the tabs not selected; here they stay - WinRT's
// pivot lays its items out for the swipe, and hidden ones it would swipe
// past empty.
//
// Each tab has its app bar, as ContactsPage's (MainAppBar, GetCallsAppBar,
// GetStatusAppBar): WhatsApp's PNGs as BitmapIcon, the labels in lower case
// (Localizer::GetLower); what has no feature yet is disabled - settings
// works. The page shows them (ShowAppBar); they are made anew after a
// language switch.
//
// On screen (Loaded to Unloaded): the status bar shown, with no progress -
// WhatsApp's main page says nothing about the connection; the chats tab's
// badge counts the chats not read (GetUnreadConversationsCount).
// UI thread only.
//

#pragma once

#include <functional>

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
			// showAppBar: puts a bar on the page; openSettings: the settings page.
			void SetPage(std::function<void(Windows::UI::Xaml::Controls::AppBar^)> showAppBar,
				std::function<void()> openSettings);

		private:
			void OnLoaded();
			void Detach();
			void ShowUnread();
			void ShowAppBar();
			Windows::UI::Xaml::Controls::CommandBar^ MakeAppBar(int tab);

			std::function<void(Windows::UI::Xaml::Controls::AppBar^)> _showAppBar;
			std::function<void()> _openSettings;
			int _chatsSubscription;     // ChatListModel's, while on screen
			int _languageSubscription;  // Localizer's, while on screen
		};
	}
}
