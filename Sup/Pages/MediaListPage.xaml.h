//
// MediaListPage.xaml.h
// All of a chat's media (modern Metro M4): the info page was a pivot
// "profile / media" and is one page now, as the mock-up draws it, with only
// the last four in a strip - "MEDIA · N" over that strip and the chat's
// "media" open this page, the old tab (Views/MediaTabView) under a title.
// A photo or a video opens the viewer (Pages/ChatMediaPage), audio its message
// in the chat. The parameter is "<jid>|<chat name>"; the name is the small
// title. Not cached. UI thread only.
//

#pragma once

#include "Pages\MediaListPage.g.h"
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
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
