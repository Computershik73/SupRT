//
// MediaStrip.xaml.h
// The info page's media (modern Metro M4, the mock-up's .strip): the three
// newest photos and videos of a chat as squares across the page, newest at
// the left, each a Controls/MediaCell; with fewer, as many at the left. The
// fourth place is always a ring, "more" (More), the pinned chats' "+" ring
// with three dots (WaTileRingButtonStyle), as that "+" stands in the next
// tile's place - the user's, 2026-11-15, instead of a
// fourth picture and a ring by the head. All of
// the media is a page of its own (Pages/MediaListPage) - the page opens it
// from the ring by the strip's head; a square opens the viewer at its picture
// (Opened, with the cell the picture grows from).
//
// Its own MediaModel in the viewer's order (oldest first, as ChatMediaPage
// reads it), opened and closed with the page. Changed fires after each read,
// for the count over the strip. UI thread only.
//

#pragma once

#include <functional>
#include <memory>

#include "Views\MediaStrip.g.h"
#include "ViewModels\MediaModel.h"

namespace Sup
{
	namespace Views
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class MediaStrip sealed
		{
		public:
			MediaStrip();

		internal:
			void Open(Platform::String^ jid);
			void Close();
			// Photos and videos the model holds (up to MediaModel::kLimit).
			int Count() const;

			std::function<void()> Changed;
			// The ring in the fourth place: all of the chat's media.
			std::function<void()> More;
			std::function<void(ViewModels::MediaItem^, Windows::UI::Xaml::FrameworkElement^)> Opened;

		private:
			void Show();
			void OnSizeChanged(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			void Lay();  // the squares at the strip's width

			std::unique_ptr<ViewModels::MediaModel> _model;
			int _subscription;
		};
	}
}
