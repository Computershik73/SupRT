//
// ChatListPanel.xaml.h
// The chats tab, shared by the Zune and Metro views: WhatsApp's chat list
// over the app's ChatListModel, in WhatsApp's units (inside the view's
// WaZoomBox). The list is the model's own vector - the panel adds nothing to
// it - so a view swapped (Settings: Zune <-> Metro) shows the same items at
// once. WhatsApp's "Tap ➕ to start a new chat" shows only once the model has
// loaded: before its first answer an empty list means nothing yet; it is made
// in code ({0} in the string) and again after a language switch.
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
			int _languageSubscription;  // Localizer's, while on screen
		};
	}
}
