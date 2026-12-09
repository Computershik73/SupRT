//
// MessageMedia.h
// What the media views of a bubble share (spec UI §6.2, plan U3 task 11):
//
// - BubbleContentWidth: WhatsApp's MessageViewModel.DefaultContentWidth -
//   (480 - 48) x 0.75 - 24 on its fixed 480 - made from WinRT's own width the
//   same way, in the bubble's columns: (width - 2 x 19.2) x 0.75 - 2 x 9.6.
//   Pictures, audio, documents, contacts and places take it whole, as there.
//   With check boxes shown the row is narrower (SetBubblesSelecting).
// - MediaPath: the core's file as an ms-appdata URI (Data/rows localFileUri),
//   which both BitmapImage and StorageFile take.
// - OpenOrDownload: a tap on a media message - not on the phone yet: the
//   core downloads it (MessageModel::Download); there: a photo or a video
//   opens in Sup's viewer (Pages/ChatMediaPage), anything else in the phone's
//   app for its type (Launcher).
// - PictureLoader: a bubble's picture, decoded at the width it is shown
//   (DecodePixelWidth in raw pixels) off the UI thread by BitmapImage's own
//   SetSourceAsync - from the downloaded file for a photo, else from the
//   core's preview JPEG (ThumbData), asked for once when missing. The file is
//   read into memory first: a BitmapImage given its URI kept it open, and the
//   phone's Photos could not open it then (a sharing violation). A load
//   started for an earlier message of a recycled bubble is dropped by a
//   generation number; the loader's state outlives it in a shared_ptr, so a
//   late continuation never touches a freed view.
//
// UI thread only.
//

#pragma once

#include <memory>

#include "Data\mediabutton.h"
#include "ViewModels\MessageItem.h"

namespace Sup
{
	namespace Controls
	{
		double BubbleContentWidth();
		// A tile's (modern Metro M3: a photo, an album, a document's band): the
		// artifact's 150 px -> 240, or less on a page too narrow for it.
		double TileWidth();
		// A band's square (a document, a place): the accent on someone else's
		// bubble; on ours, already the accent, a shade of black.
		Windows::UI::Xaml::Media::Brush^ SquareFill(ViewModels::MessageItem^ item);
		// The list shows check boxes (MessageListView::SetSelecting): the phone's
		// ListViewItem moves each row's content right by ListViewItemContentTranslateX
		// (40.5, generic.xaml 8.1) without narrowing it, so a bubble drops its side
		// margins and keeps that much free at its right - WhatsApp's "no side
		// columns in a selectable list".
		void SetBubblesSelecting(bool on);
		bool BubblesSelecting();
		// A bubble's text colour (modern Metro M3): white on ours (the accent),
		// the theme's on someone else's (WaIncomingTextBrush).
		Windows::UI::Xaml::Media::Brush^ SideText(ViewModels::MessageItem^ item);
		const double kSelectShift = 40.5;
		// The downloaded file as an ms-appdata URI; nullptr when there is none.
		Platform::String^ MediaPath(const sup::data::MessageRow &row);
		// Any of the core's files (an avatar, a profile photo, a chat's media) as
		// an ms-appdata URI; nullptr for none or one outside LocalFolder.
		Platform::String^ LocalUri(const std::string &corePath);
		// A picture decoded at pixelWidth raw pixels off the UI thread - from a
		// file (read into memory first, the rule above) or from JPEG bytes;
		// done(nullptr) when it could not be read or decoded. done runs on the
		// UI thread; the caller drops late answers itself (U4's info pages,
		// media grid and viewer).
		void DecodePicture(Platform::String^ uri, int pixelWidth,
			std::function<void(Windows::UI::Xaml::Media::ImageSource^)> done);
		void DecodeJpeg(const std::string &jpeg, int pixelWidth,
			std::function<void(Windows::UI::Xaml::Media::ImageSource^)> done);
		// The file is on the phone: downloaded, or ours.
		bool MediaHere(const sup::data::MessageRow &row);
		// A download or an upload runs.
		bool MediaMoving(ViewModels::MessageItem^ item);
		// from: the picture a photo or a video grows out of into the viewer.
		void OpenOrDownload(ViewModels::MessageItem^ item, Windows::UI::Xaml::FrameworkElement^ from = nullptr);
		// A media message's round button (bubble parts design §4, Data/mediabutton):
		// shown or not and its icon (WaMediaButtonStyle in the template); returns
		// which it shows. A press acts by what it shows now (ActMediaButton):
		// download / retry asks the core (OpenOrDownload's offline word
		// included), cancel stops it (MessageModel::CancelDownload), play opens
		// the file (the viewer, from: the picture it grows out of).
		sup::data::MediaButton ShowMediaButton(Windows::UI::Xaml::Controls::Button^ button, ViewModels::MessageItem^ item);
		void ActMediaButton(ViewModels::MessageItem^ item, Windows::UI::Xaml::FrameworkElement^ from);
		// A bubble's button takes the bubble's manipulation mode: a swipe begun
		// on a picture, a document or a quote is the bubble's too (a Button's
		// own mode is the system's alone, and the reply's swipe did not take
		// there). The events bubble up to the bubble, which moves.
		void SwipeWithBubble(Windows::UI::Xaml::UIElement^ button);

		class PictureLoader
		{
		public:
			explicit PictureLoader(Windows::UI::Xaml::Controls::Image^ target);
			// The item's picture at width DIP: its file if fromFile and downloaded,
			// else its preview (asked for when missing). Again for the same item and
			// source: nothing. Returns whether a picture is (or will be) shown.
			bool Load(ViewModels::MessageItem^ item, double width, bool fromFile);
			void Clear();

		private:
			PictureLoader(const PictureLoader &);
			PictureLoader &operator=(const PictureLoader &);

			Windows::UI::Xaml::Controls::Image^ _target;
			std::shared_ptr<unsigned> _generation;
			int64_t _id;      // the message shown or loading
			int _source;      // 0 none, 1 preview, 2 file
		};
	}
}
