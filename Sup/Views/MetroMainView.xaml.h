//
// MetroMainView.xaml.h
// The Metro main page (spec UI §5.2): WhatsApp 2.16's ContactsPage - the
// system pivot with "WHATSAPP" and the unread chats' badge over chats,
// favorites and all. 2.18's own row of tabs over a headless pivot is gone:
// 2.16 used the pivot as the system draws it. The headers are WhatsApp's
// strings in lower case (Localizer::GetLower), set from code and again
// after a language switch.
//
// Each tab has its app bar, as ContactsPage's (MainMenu, FavsMenu, AllMenu
// of contactspage.xaml): WhatsApp's PNGs as BitmapIcon, the labels in lower
// case; what has no feature yet is disabled - settings works. The page shows
// them (ShowAppBar); they are made anew after a language switch.
//
// On screen (Loaded to Unloaded): the status bar shown, with no progress -
// WhatsApp's main page says nothing about the connection; the title's badge
// counts the chats not read (ChatListModel::UnreadChats); the hardware back
// key closes the favorites' and all's jump lists before it leaves the app;
// the address book is read the first time all is shown.
// UI thread only.
//

#pragma once

#include <functional>

#include "Views\AllContactsList.xaml.h"
#include "Views\FavoriteList.xaml.h"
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
			void ShowHeaders();
			void ShowUnread();
			void ShowAppBar();
			Windows::UI::Xaml::Controls::CommandBar^ MakeAppBar(int tab);

			std::function<void(Windows::UI::Xaml::Controls::AppBar^)> _showAppBar;
			std::function<void()> _openSettings;
			FavoriteList^ _favorites;
			AllContactsList^ _all;
			Windows::Foundation::EventRegistrationToken _backToken;
			int _chatsSubscription;     // ChatListModel's, while on screen
			int _languageSubscription;  // Localizer's, while on screen
		};
	}
}
