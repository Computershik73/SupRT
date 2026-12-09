//
// StatusGrid.xaml.h
// The main page's statuses tab (modern Metro §6.9; WhatsApp's "Status",
// which 2.16 did not have yet): the last day's statuses of our contacts and
// ours as tiles, ours first, then newest first - the core keeps them as
// messages of the status@broadcast chat (Data/queries readStatuses). A tile:
// the photo over all of it (a video: the chrome with a play sign; a text:
// the accent with the text, four lines at most), at the bottom who and when
// over a darkening; one newer than the newest shown when the tab was last
// left (Settings::StatusesSeenMs, MarkSeen) has the accent's stripe on top.
// A tap on a photo opens the statuses' photos and videos one by one
// (ChatMediaPage over the status chat); one not here yet is fetched
// (DownloadMedia), the tile redraws on Changed; a downloaded video goes to
// the phone's player; a text does nothing until M7's viewer.
//
// The page's bar posts a text status of ours (PostText: PostStatus, to the
// people in our contacts) or a photo from the phone's picker (PostPhoto:
// SendMedia to status@broadcast, Services/PickerContinuation; its return
// opens the main page, App::OnActivated).
//
// Few tiles, so they are elements made in code, not templates. Read again
// on every Changed while on screen (Loaded to Unloaded). UI thread only.
//

#pragma once

#include <vector>

#include "Views\StatusGrid.g.h"
#include "Data\reader.h"
#include "Data\rows.h"

namespace Sup
{
	namespace Views
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class StatusGrid sealed
		{
		public:
			StatusGrid();

		internal:
			void PostText();
			void PostPhoto();
			// The tab was left: what it showed is seen.
			void MarkSeen();

		private:
			void Load();
			void Show();
			Windows::UI::Xaml::UIElement^ MakeTile(size_t index, int64_t seenMs);
			void OnTileClick(Platform::Object^ sender, Windows::UI::Xaml::Controls::ItemClickEventArgs^ e);
			void OnSizeChanged(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);

			sup::data::JobToken _job;
			int _changedSubscription;
			std::vector<sup::data::StatusRow> _rows;  // in the tiles' order
			double _side;  // a tile's side, DIP; 0 before the first layout
			bool _loaded;  // _rows came from sup.db at least once
		};
	}
}
