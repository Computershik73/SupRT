//
// ChatMediaPage.xaml.h
// A chat's photos and videos one by one, full screen (modern Metro spec §6.5,
// the mock-up's viewer; before it plan U4 task 10): a FlipView from older to
// newer over MediaModel's viewer list, opened at "<jid>|<msgId>"; each page
// zooms (a ScrollViewer, up to 4x). Over it the chrome - who sent it, "today
// 20:31 - 3 of 128", the caption, and the phone's own bar, translucent over
// the picture as Photos' is: save / forward / share and, in its menu, delete
// (Services/MediaActions). The bar is shown only after the page has arrived,
// so Controls/BarRoom keeps no room for it and no band stays when the chrome
// goes (before, for fear of that band, the actions were rings drawn on the
// picture - not the bar every other page has). The chrome is
// shown and hidden by a tap and gone by itself 3 s after it last showed,
// unless a video's play or a download is what it offers. A video is its
// preview and a play button: the phone's app plays it, Sup has no player.
// What is not on the phone yet gets a download button and its progress.
//
// A layer over the live page it was opened from (Controls/Overlay), not a
// page of the frame's: as one it came over a picture of that page
// (App::Seamless), a little smaller and higher than the page had stood - the
// chat shrank under the viewer - and went back to it by a quiet step the
// turnstile got through at times. Opened from a thumbnail (Morph: a bubble's
// picture, a mosaic's tile, the info page's strip) the thumbnail grows from
// its place to the screen (probe D5: a second Image over the page) at
// ConnectedAnimation's time and curve - 300 ms out, 200 ms back (research
// §14.4) - the black coming with it; the thumbnail itself is hidden meanwhile
// (two pictures showed under the thin black), and the flier is clipped from
// the thumbnail's crop (a square cell of a wide photo shows its middle) to the
// whole picture, as Windows 10's ConnectedAnimation does (research §14.4) -
// unclipped it was bigger than its cell and jumped into it at the end. The
// FlipView takes over once the flight is over and its page has a picture,
// not before (it came empty for a moment: the jump), the thumbnail fading
// out over it; the flight ends where the page's picture stands by the file's
// own aspect, not the row's (they can differ). Opened otherwise, the
// black and the picture fade in. The page under is not drawn once the black
// covers it. It goes back the same way: Back, a drag up or down at 100 % past
// 18 % of the screen or flicked (the picture follows the finger, shrinking,
// the black thinning), or a pinch that ends under 0.9 (Data/viewerclose).
// Back into the thumbnail - where it stands now, the chat may have moved - if
// the picture shown is the one it opened on and the thumbnail is on screen;
// otherwise it fades out with the black. The status bar comes back as it
// starts going.
//
// The pages are FlipViewItems made here, not a template over the model's
// list: a FlipView has no ContainerContentChanging to load and drop pictures
// by, and an item that is its own container is never recycled under a load in
// flight. Only the page shown is decoded from its file (at twice the
// screen's width, enough for the zoom); its two neighbours show previews, the
// rest nothing - full pictures of a whole chat would not fit a 512 MB phone.
// When the model's list changes (a photo came or was deleted) the pages are
// made again and the one shown stays by its id.
//
// Statuses (opened on "status@broadcast", modern Metro §6.9): on top a segment
// of 2.5 (the SDK's PhoneStrokeThickness) per status of the person shown,
// those seen full, the shown one filling over 5 s - then the next of theirs,
// after their last the viewer closes. A tap at the left third goes back one of
// theirs, at the right third on, in the middle shows the chrome; a finger held
// down pauses the 5 s. The flip still goes through everyone's by time. The
// fill is a storyboard of its own begun as it is (not Motion::Begin): with the
// phone's animations off it would run out at once.
//
// The status bar is hidden while it shows. UI thread only.
//

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Pages\ChatMediaPage.g.h"
#include "ViewModels\MediaModel.h"

namespace Sup
{
	namespace Pages
	{
		// One page of the FlipView.
		struct MediaSlot
		{
			Windows::UI::Xaml::Controls::ScrollViewer^ scroll;
			Windows::UI::Xaml::Controls::Image^ image;
			int64_t id;
			int asked;  // 0 nothing, 1 the preview, 2 the file
			int shown;
		};

		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class ChatMediaPage sealed
		{
		public:
			ChatMediaPage();

		internal:
			// The next Show grows from this thumbnail (an Image, or one inside it):
			// call right before Show. Nothing to grow from - the page fades in.
			static void Morph(Windows::UI::Xaml::FrameworkElement^ from);
			// Over the page on screen, at "jid"'s msgId.
			static void Show(Platform::String^ jid, int64_t msgId);

		private:
			void Attach();     // what OnNavigatedTo did
			void Gone();       // the layer taken off: what OnNavigatedFrom did
			void Appear();     // no thumbnail: the black and the picture fade in
			void Landed();     // the flight is over and the page shown has its picture
			void ShowSource(bool shown);
			void Sync();
			void Select();
			void Load(size_t at, int level);
			std::function<void(Windows::UI::Xaml::Media::ImageSource^)> Shower(int64_t id, int level);
			void Listen(ViewModels::MediaItem^ item);
			void ShowInfo();               // the chrome's texts and buttons for the page shown
			void ShowChrome(bool shown);
			void Linger();                 // the chrome's 3 s again
			ViewModels::MediaItem^ Current();
			void Hook(MediaSlot &slot);    // the drag and the pinch that close
			MediaSlot *SlotOf(Platform::Object^ image);
			Windows::Foundation::Rect FitRect(double aspect);
			double AspectOf(int64_t id);
			// The flier at fit, its transform and its clip's at the thumbnail.
			void PlaceFlier(const Windows::Foundation::Rect &fit, double &scale, double &x, double &y,
				double &clipX, double &clipY);
			void Grow();
			void Leave();
			void OnSelectionChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::SelectionChangedEventArgs^ e);
			void OnTapped(Platform::Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e);
			void OnFlipSizeChanged(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			void OnActionClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnSaveClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnForwardClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnShareClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnDeleteClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnDragDelta(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationDeltaRoutedEventArgs^ e);
			void OnDragCompleted(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationCompletedRoutedEventArgs^ e);
			void OnZoomed(Platform::Object^ sender, Windows::UI::Xaml::Controls::ScrollViewerViewChangedEventArgs^ e);

			std::string _jid;
			int64_t _currentId;
			bool _building;
			std::unique_ptr<ViewModels::MediaModel> _model;
			std::vector<MediaSlot> _slots;
			ViewModels::MediaItem^ _listened;
			Windows::Foundation::EventRegistrationToken _listenToken;
			int _modelSubscription;
			int _thumbSubscription;
			Windows::Foundation::EventRegistrationToken _backToken;
			Windows::UI::Xaml::DispatcherTimer^ _timer;  // the chrome's 3 s
			bool _chrome;    // shown (or on its way in)
			bool _leaving;   // on the way back: once
			bool _flying;    // the thumbnail grows
			int64_t _fromId; // the picture the thumbnail was
			bool _morphed;   // came from a thumbnail
			bool _landing;   // the flight is over, the page shown has no picture yet
			Windows::UI::Xaml::Media::Animation::Storyboard^ _crossfade;  // Landed's, while it runs
			Platform::WeakReference _source;  // the thumbnail, live on the page under
			// Statuses: the slots of the person shown, and the fill of the shown one.
			bool _story;
			std::vector<size_t> _run;
			Windows::UI::Xaml::Media::Animation::Storyboard^ _fill;
			void ShowSegments();
			void StopFill();
			void Turn(int by);  // within the person's statuses; past their last: Leave
			void OnPressed(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnReleased(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			Windows::Foundation::Rect _from;  // that thumbnail, in the window
			double _rootTop; // the page's top in the window
		};
	}
}
