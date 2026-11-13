//
// StatusPage.xaml.h
// Statuses (WhatsApp's "Status", which 2.16 did not have yet): the last day's
// statuses of our contacts and ours, newest first - the core keeps them as
// messages of the status@broadcast chat (Data/queries readStatuses). A row:
// who and when, the text, a photo drawn at the page's width once it is here
// (a tap on its "download" fetches it; the row redraws on Changed; a tap on
// the photo opens the statuses' photos and videos one by one - ChatMediaPage
// over the status chat, which also shows those older than a day that sup.db
// still has). The bar posts a text status of ours (PostStatus, to the people
// in our contacts) or a photo or a video from the phone's picker (SendMedia
// to status@broadcast, Services/PickerContinuation).
//
// Few rows, so they are made as elements, not a virtualized list. Read again
// on every Changed of the status chat. Not cached. UI thread only.
//

#pragma once

#include <vector>

#include "Pages\StatusPage.g.h"
#include "Data\reader.h"
#include "Data\rows.h"

namespace Sup
{
	namespace Pages
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class StatusPage sealed
		{
		public:
			StatusPage();

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			void Load();
			void Show(const std::vector<sup::data::StatusRow> &rows);
			void OnPostClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnPhotoClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);

			sup::data::JobToken _job;
			int _changedSubscription;
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
