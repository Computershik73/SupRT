//
// MediaListPage.xaml.h
// All of a chat's media (modern Metro M4): the info page was a pivot
// "profile / media" and is one page now, as the mock-up draws it, with only
// the last four in a strip - "MEDIA · N" over that strip and the chat's
// "media" open this page, the old tab (Views/MediaTabView) under a title.
// A photo or a video opens the viewer (Pages/ChatMediaPage), audio its message
// in the chat. The parameter is "<jid>|<chat name>".
//
// Laid out as the main page (the user, 2026-11-29): the chat's name where the
// main page's connection line stands, the pivot's headers the kinds - "media"
// (photos and videos) and "audio" (audio and voice notes), a MediaTabView
// each. Their groups are months, headed as the chat's days are; a tap on one
// opens the chat's day picker (Views/DayPicker) over that kind's days, and a
// day picked scrolls its grid there. Back closes the picker first.
// Not cached. UI thread only.
//

#pragma once

#include "Pages\MediaListPage.g.h"
#include "Views\DayPicker.xaml.h"
#include "Views\MediaTabView.xaml.h"

namespace Sup
{
	namespace Pages
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class MediaListPage sealed
		{
		public:
			MediaListPage();

		internal:
			static void Show(Platform::String^ jid, Platform::String^ name);

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			void OnNameSized(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			void ShowDays(Views::MediaTabView^ view, int64_t tsMs);
			Views::MediaTabView^ _picking;  // whose days the picker shows
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
