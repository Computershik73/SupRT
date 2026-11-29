//
// SearchPage.xaml.h
// Search (UI spec §5.8, WhatsApp 2.16's ChatSearchPage): what is typed finds
// the chats whose names have it (the chat list's items, folded as the
// recipient picker folds them) and then the messages that have every word of
// it - sup.db's full-text index (Data/queries searchMessages) on the Reader
// thread, 0.3 s after the typing stops, the newest 100. A tap opens the chat.
//
// Modern Metro (§6.9, the mock-up's "Поиск"): the field focused at once, the
// keyboard up; the answer in groups under heads as the main page's "pinned" and
// "chats" (the user's rule for every head) - chats (the chat list's), people
// (WhatsApp's contacts by name), messages - each head a row of its own; what was typed lit in the accent where a title or a text has it
// (2.16 did too), set by ContainerContentChanging: Run.Text takes no binding on
// 8.1. Nothing typed: the recent chats. Nothing found: one grey line at the top
// left (the SDK's ListViewEmptyStaticTextBlockStyle). Not cached. UI thread only.
//

#pragma once

#include <string>

#include "Pages\SearchPage.g.h"
#include "Data\reader.h"
#include "ViewModels\ContactGroups.h"

namespace Sup
{
	namespace Pages
	{
		// One row: a chat or a message in it.
		[Windows::UI::Xaml::Data::Bindable]
		public ref class SearchHit sealed
		{
		public:
			property Platform::String^ Title { Platform::String^ get() { return _title; } }
			property Platform::String^ Text { Platform::String^ get() { return _text; } }
			property Platform::String^ Time { Platform::String^ get() { return _time; } }
			property Platform::String^ Jid { Platform::String^ get() { return _jid; } }
			// A group's head (Title alone) or a row.
			property Windows::UI::Xaml::Visibility HeadVisibility { Windows::UI::Xaml::Visibility get() {
				return _jid->IsEmpty() ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed; } }
			property Windows::UI::Xaml::Visibility RowVisibility { Windows::UI::Xaml::Visibility get() {
				return _jid->IsEmpty() ? Windows::UI::Xaml::Visibility::Collapsed : Windows::UI::Xaml::Visibility::Visible; } }

		internal:
			SearchHit(Platform::String^ jid, Platform::String^ title, Platform::String^ text, Platform::String^ time)
				: _jid(jid), _title(title), _text(text), _time(time) {}

		private:
			Platform::String^ _jid;
			Platform::String^ _title;
			Platform::String^ _text;
			Platform::String^ _time;
		};

		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class SearchPage sealed
		{
		public:
			SearchPage();

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			void OnSearchChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::TextChangedEventArgs^ e);
			void OnResultClick(Platform::Object^ sender, Windows::UI::Xaml::Controls::ItemClickEventArgs^ e);
			void Search();
			void OnContainer(Windows::UI::Xaml::Controls::ListViewBase^ sender,
				Windows::UI::Xaml::Controls::ContainerContentChangingEventArgs^ args);
			void ShowEmpty();
			ViewModels::ContactGroup^ Group(const wchar_t *key);  // a new group of the answer, under its head
			void Bind();  // the groups to the list (heads that stick)

			Platform::Collections::Vector<Platform::Object^>^ _groups;  // ViewModels::ContactGroup^

			std::wstring _wanted;  // what is lit, folded

			sup::data::JobToken _job;
			Windows::UI::Xaml::DispatcherTimer^ _delay;
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
