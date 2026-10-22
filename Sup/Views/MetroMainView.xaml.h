//
// MetroMainView.xaml.h
// The Metro main page (spec §8.4): WhatsApp 2.18's main page - TabHeader over
// a pivot that shows only its items. WhatsApp replaced the pivot's template
// to give its title and header rows no height; WinRT 8.1's Pivot keeps its
// header panel inside the ScrollViewer that swipes the items, so instead of
// a template of our own (whose parts the control looks up by name) the title
// and the header panel of the system's template are collapsed once it is
// applied (Loaded).
//
// On screen (Loaded to Unloaded): the status bar is shown, and while the core
// is not connected its progress indicator says why (§7.5, as WhatsApp's
// SystemTray ProgressIndicator); the chats tab's badge counts unread chats.
// UI thread only.
//

#pragma once

#include "Views\MetroMainView.g.h"

namespace Sup
{
	namespace Views
	{
		public ref class MetroMainView sealed
		{
		public:
			MetroMainView();

		private:
			void OnLoaded();
			void Detach();
			void ShowStatus();
			void ShowUnread();

			int _stateSubscription;  // ControlClient's, while on screen
			int _chatsSubscription;  // ChatListModel's, while on screen
		};
	}
}
