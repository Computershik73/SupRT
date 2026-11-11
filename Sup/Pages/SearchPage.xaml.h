//
// SearchPage.xaml.h
// Search (UI spec §5.8, WhatsApp 2.16's ChatSearchPage): what is typed finds
// the chats whose names have it (the chat list's items, folded as the
// recipient picker folds them) and then the messages that have every word of
// it - sup.db's full-text index (Data/queries searchMessages) on the Reader
// thread, 0.3 s after the typing stops, the newest 100. A tap opens the chat.
//
// 2.16 lit the words found in the accent colour; here the rows are plain
// text (a later step, with inline runs). Not cached. UI thread only.
//

#pragma once

#include "Pages\SearchPage.g.h"
#include "Data\reader.h"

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

			sup::data::JobToken _job;
			Windows::UI::Xaml::DispatcherTimer^ _delay;
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
