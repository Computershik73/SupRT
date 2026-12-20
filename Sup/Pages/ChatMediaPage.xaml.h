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
// unless a video's play or a download is what it offers. When - arriving,
// landing under a flight, the chrome's 3 s, leaving once - is Data/viewerflow's
// state machine (ViewerFlow, host-tested in tst_viewerflow); it was flags and
// a timer stopped and started from seven places. A video is its
// preview and a play button: the phone's app plays it, Sup has no player.
// What is not on the phone yet gets a download button and its progress.
//
// A page of the frame's. It was a layer over the live page for a day
// (Controls/Overlay) and that went wrong in many ways (the author's word,
// 2026-12-08): its bar, the status bar, forward and Back each fought the frame
// over the page under. Before that it came over a picture of the page it left
// (App::Seamless), a little smaller and higher than the page had stood: the
// chat shrank under the viewer. Now neither: opened from a thumbnail (Morph:
// a bubble's picture, a mosaic's tile, the info page's strip, a status tile)
// the picture flies over the live page first - in Overlay's panel over the
// pages (Host), not in this page - from its place to where this page will
// show it, the black coming with it, at ConnectedAnimation's time and curve
// (300 ms out, 200 ms back, research §14.4), clipped from the thumbnail's crop
// to the whole picture, the thumbnail hidden meanwhile. Landed, the frame
// comes here by QuietTransitionInfo (no storyboards, both ways) under the
// opaque black, and the flight fades out over this page's own picture once it
// has one. Back is the same in reverse: the picture as it stands goes into the
// panel, the frame goes back quietly, and once the page back is laid out the
// picture flies into the thumbnail where it stands now (the chat may have
// moved) - if it is the one the viewer opened on and on screen; otherwise it
// fades out with the black. A page's Back while the picture moves is held
// (the frame's Navigating). Opened otherwise (no thumbnail), the frame's own
// transition, both ways. Closed by Back or a drag up or down at 100 % past 18 %
// of the screen or flicked (the picture follows the finger, shrinking; the
// black stays - nothing live is under a page; Data/viewerclose). The status
// bar comes back as it starts going. Forward
// opens the picker over it; Back from there makes the page anew (its cache
// is off: one viewer at a time) at the picture it showed, with its way home.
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
// Zoom is the platform's, as in Photos: each page a ScrollViewer (1x to 4x,
// DirectManipulation - inertia, the springs at the edges and at 1x), its
// content the image sized to the picture's own rect and centred, so a zoomed
// pan stops at the picture's edges. Hand-made zoom from raw pointer events
// (SupRT PR #4) lost all that to the UI thread; what it fixed came from how
// the scroller was set: the image sized to the page (the pan went into the
// black bars), zoom under 1 (the picture slid to a corner and jumped back) and
// the drag's TranslateY kept while zoomed (the vertical pan was not the
// scroller's). No pinch closes: under 1 was the cause of the jump. Its rails
// are off (they held a pan to one axis); past 1.5x the pan no longer chains
// into the swipe (Data/viewerclose); a double tap zooms to 2.5x and back,
// taken at the page with handledEventsToo (the scroller's own never came).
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
#include "Data\viewerflow.h"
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
			// call right before Show. Nothing to grow from - the frame's transition.
			static void Morph(Windows::UI::Xaml::FrameworkElement^ from);
			// The viewer at "jid"'s msgId.
			static void Show(Platform::String^ jid, int64_t msgId);
			// A picture is flying over the page under: its app bar stays hidden
			// and is shown when the flight ends (true) - the page shows it itself
			// otherwise.
			static bool KeepsBar(Windows::UI::Xaml::Controls::Page^ page);

			// ViewerFlow's ports.
			void ShowChrome(bool shown);
			void Landed();     // the page shown has its picture: the flight fades out over it
			void GoAway();     // the page goes: by a flight home, or the frame's way

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			void Sync();
			void Select();
			void Load(size_t at, int level);
			std::function<void(Windows::UI::Xaml::Media::ImageSource^)> Shower(int64_t id, int level);
			void Listen(ViewModels::MediaItem^ item);
			void ShowInfo();               // the chrome's texts and buttons for the page shown
			void Linger();                 // the chrome's 3 s again (ViewerFlow's Keep)
			bool Leaving() const { return _viewer && _viewer->leaving(); }
			ViewModels::MediaItem^ Current();
			void Hook(MediaSlot &slot);    // the drag and the pinch that close
			MediaSlot *SlotOf(Platform::Object^ image);
			void FitImage(MediaSlot &slot);  // the image to its picture's rect on the page
			double AspectOf(int64_t id);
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
			void OnDoubleTapped(Platform::Object^ sender, Windows::UI::Xaml::Input::DoubleTappedRoutedEventArgs^ e);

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
			std::shared_ptr<sup::data::ViewerPorts> _viewerPorts;
			std::shared_ptr<sup::data::ViewerFlow> _viewer;  // after its ports: gone before them
			bool _chrome;    // shown (or on its way in): how it looks; when is ViewerFlow's
			int64_t _fromId; // the picture the thumbnail was
			bool _morphed;   // came by a flight: goes back by one (quietly)
			Platform::WeakReference _source;  // the thumbnail, on the page under
			// Statuses: the slots of the person shown, and the fill of the shown one.
			bool _story;
			// The double tap's zoom, stepped a frame at a time (OnDoubleTapped says why):
			// _zoomScroll nullptr when none runs; the anchor is the picture's tapped
			// point at 1x, kept under the finger.
			void StartZoom(Windows::UI::Xaml::Controls::ScrollViewer^ scroll, Windows::UI::Xaml::Controls::Image^ image,
				double to, Windows::Foundation::Point anchor, Windows::Foundation::Point finger);
			void StepZoom();
			void StopZoom();
			Windows::UI::Xaml::Controls::ScrollViewer^ _zoomScroll;
			Windows::UI::Xaml::Controls::Image^ _zoomImage;
			double _zoomFrom, _zoomTo;
			Windows::Foundation::Point _zoomAnchor, _zoomFinger;
			unsigned long long _zoomBegan;
			Windows::Foundation::EventRegistrationToken _zoomToken;
			std::vector<size_t> _run;
			Windows::UI::Xaml::Media::Animation::Storyboard^ _fill;
			void ShowSegments();
			void StopFill();
			void Turn(int by);  // within the person's statuses; past their last: Leave
			void OnPressed(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnReleased(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			Windows::Foundation::Rect _from;  // that thumbnail, in the window, at the start
		};
	}
}
