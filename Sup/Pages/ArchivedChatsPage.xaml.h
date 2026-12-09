//
// ArchivedChatsPage.xaml.h
// Archived chats (the chats tab's menu, modern Metro §6.1): ChatListModel's
// archive part (Data/chatlistmerge ChatPart::Archived) - a chat archived
// here or on the phone leaves the chats tab for this list, and "unarchive"
// in its menu (ChatListPanel::ShowChatMenu, the same as the tab's) sends it
// back. A tap opens the chat. The list is the model's own vector; the page
// only says when it is empty (SupArchiveEmpty), heard from navigation to
// navigation. Not cached. UI thread only.
//

#pragma once

#include "Pages\ArchivedChatsPage.g.h"

namespace Sup
{
	namespace Pages
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class ArchivedChatsPage sealed
		{
		public:
			ArchivedChatsPage();

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			void ShowEmpty();
			void OnRowClick(Platform::Object^ sender, Windows::UI::Xaml::Controls::ItemClickEventArgs^ e);
			void OnRowHolding(Platform::Object^ sender, Windows::UI::Xaml::Input::HoldingRoutedEventArgs^ e);

			int _subscription;  // ChatListModel's, while shown
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
