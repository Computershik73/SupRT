//
// MediaTabView.xaml.h
// The media tab of a contact's or a group's info page - WhatsApp 2.16's
// MediaTabView (design U4 §4.4): the chat's photos, videos, audio and voice
// notes newest first in groups by time (MediaModel), one cell each
// (Controls/MediaCell). A tap on a photo or a video opens the viewer
// (Opened: the page navigates); on audio, the phone's player when the file is
// here, else the download. A hold - 2.16's GridMultiSelectorItemToContextMenu -
// forward (Services/Forwarding) or delete it (for me, after 2.16's question for
// its kind).
//
// The page opens it with the chat's JID and its kinds (MediaModel::Kinds: the
// media list's pivot has one view a kind) and closes it when it leaves; the
// model is the view's own. The groups are months, their heads as the chat's
// day titles; a tap on one asks the page for the day picker (MonthTapped with
// the head's newest time), whose day comes back to ScrollTo. UI thread only.
//

#pragma once

#include <functional>
#include <memory>

#include "Views\MediaTabView.g.h"
#include "ViewModels\MediaModel.h"

namespace Sup
{
	namespace Views
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class MediaTabView sealed
		{
		public:
			MediaTabView();

		internal:
			void Open(Platform::String^ jid, int kinds = 0);
			// The days with media of this view's kinds, oldest first, for the day picker:
			// each one's newest item as its firstId (the grid is newest first).
			std::vector<sup::data::MessageDay> Days(int64_t utcOffsetMs) const;
			void ScrollTo(int64_t id);
			std::function<void(int64_t tsMs)> MonthTapped;
			void Close();
			// A photo or a video was tapped.
			std::function<void(ViewModels::MediaItem^)> Opened;
			// An audio or a voice note was tapped: the page shows it in its chat.
			std::function<void(ViewModels::MediaItem^)> AudioOpened;

		private:
			void OnItemClick(Platform::Object^ sender, Windows::UI::Xaml::Controls::ItemClickEventArgs^ e);
			void OnHolding(Platform::Object^ sender, Windows::UI::Xaml::Input::HoldingRoutedEventArgs^ e);
			void ShowState();
			void OnHeadTapped(Platform::Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e);
			void ConfirmDelete(ViewModels::MediaItem^ item);

			std::unique_ptr<ViewModels::MediaModel> _model;
			int _subscription;
		};
	}
}
