//
// ChatListPanel.xaml.h
// The chats tab, shared by the Zune and Metro views: a ListView over the
// app's ChatListModel. The list is the model's own vector - the panel adds
// nothing to it - so a view swapped (Settings: Zune <-> Metro) shows the same
// items at once. "No chats" shows only once the model has loaded: before its
// first answer an empty list means nothing yet.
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

		private:
			void ShowEmpty();

			int _subscription;  // ChatListModel's, while on screen
		};
	}
}
