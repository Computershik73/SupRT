//
// RecipientPickerPage.xaml.h
// Whom to send to - WhatsApp 2.16's JidItemPickerPage: a small title, a
// search box and a tab per kind of recipient. Two uses, as 2.16's:
// forwarding (SendMessage.ChooseRecipientAndSendImpl: recent / groups /
// contacts - Sup has no broadcast lists) and a new chat from the main page
// (ContactsPage.NewConvoButton_Click: contacts alone). Channels are left
// out of "recent": no one but their owner writes there.
//
// The caller's wish travels in a static, as 2.16's nextInstance* fields: Start
// sets it and navigates, OnNavigatedTo takes it (UI thread only, so no lock).
// A picker restored after the app was closed has none and goes back. A tap
// on a row calls Chosen with its JID and title, on this page: the caller asks
// what it needs (forwarding confirms) and moves on (App::ShowChat) or stays.
//
// People stand in letter groups as on the main page's people tab
// (ViewModels/ContactGroups, WaLetterHeaderTemplate), and never ourselves (the
// user's rule for every list of people: one does not pick oneself).
//
// The lists are taken from the app's models once, at the start, as 2.16's
// tabs loaded once; the search filters them by a case-insensitive part of
// the title, the selected tab first (2.16 searched the tab on screen). A
// single tab stands without the pivot: 2.16's had no header and drew an
// empty band. The search box is the phone's TextBox: 2.16's EmojiTextBox
// without its emoji button looked the same.
//
// UI thread only.
//

#pragma once

#include <functional>
#include <vector>

#include "Pages\RecipientPickerPage.g.h"

namespace Sup
{
	namespace Pages
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class RecipientPickerPage sealed
		{
		public:
			RecipientPickerPage();

		internal:
			typedef std::function<void(Platform::String^ jid, Platform::String^ title)> ChosenFn;
			// title: a string key (Forward, NewConvoTitle); chats: the recent and
			// groups tabs before contacts.
			static void Start(Platform::String^ titleKey, bool chats, ChosenFn chosen);

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			struct Tab
			{
				Platform::String^ header;
				Windows::UI::Xaml::Controls::ListView^ list;
				std::vector<Platform::Object^> all;  // ChatItem^ or ContactItem^
				std::vector<std::wstring> keys;      // their titles, folded
				std::wstring shown;                  // the filter the list shows
				bool people;                         // ContactItem^ in letter groups
				Tab() : people(false) {}
			};

			void Attach();
			void Detach();
			void AddTab(Platform::String^ headerKey, std::vector<Platform::Object^> items, bool people);
			void Filter(Tab &tab);
			void Show(Tab &tab, const std::vector<Platform::Object^> &items);
			void OnSearchChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::TextChangedEventArgs^ e);
			void OnTabChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::SelectionChangedEventArgs^ e);
			void OnRowClick(Platform::Object^ sender, Windows::UI::Xaml::Controls::ItemClickEventArgs^ e);

			ChosenFn _chosen;
			std::vector<Tab> _tabs;
			std::wstring _filter;  // folded; the tabs' lists show what matches it
			Windows::Foundation::EventRegistrationToken _backToken;
			bool _attached;
		};
	}
}
