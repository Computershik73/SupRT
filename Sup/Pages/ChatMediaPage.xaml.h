//
// ChatMediaPage.xaml.h
// A chat's photos and videos one by one, full screen (modern Metro spec §6.5,
// the mock-up's viewer; before it plan U4 task 10): a FlipView from older to
// newer over MediaModel's viewer list, opened at "<jid>|<msgId>"; each page
// zooms (up to 4x, see below). Over it the chrome - who sent it, "today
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
// Zoom is our own (2026-12-20), 1x to 4x: the picture's CompositeTransform
// moved by the frame's manipulation - the pinch about the fingers' centre, the
// pan with the system's inertia - through Data/viewerclose's viewerPinch, which
// holds it inside the picture's edges: no black past an edge, no spring past
// 4x. The platform's ScrollViewer was tried first and given up after four
// rounds on the phone: on 8.1 it centred a picture smaller than the page by
// layout while DirectManipulation zoomed about the fingers, so the picture
// jumped off as it crossed the page's size, a pinch at an edge showed the
// black, and ChangeView (the double tap) jumped without its animation and
// dropped the offsets given with a new zoom. Zoomed in, the fingers are all the
// zoom's: the FlipView turns at 1x only, by our swipe - the fingers at 1x are
// ours too (System cannot go with Scale on 8.1), and the swipe moves the
// FlipView's strip of pages by a transform (Strip says why not its scroller). A double tap zooms to 2.5x about the
// finger and back, a pinch let go under 1.1x goes back to 1x, both a slide of
// the transform; no pinch closes.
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
#include "Data\viewerclose.h"
#include "Data\viewerflow.h"
#include "ViewModels\MediaModel.h"

namespace Sup
{
	namespace Pages
	{
		// One page of the FlipView.
		struct MediaSlot
		{
			Windows::UI::Xaml::Controls::Grid^ frame;  // the page: takes the fingers
			Windows::UI::Xaml::Controls::Image^ image;
			sup::data::ViewerView view;  // its zoom and pan
			Windows::UI::Xaml::Controls::Button^ action;  // its download / play ring
			Windows::UI::Xaml::Controls::SymbolIcon^ actionIcon;
			Windows::UI::Xaml::Controls::ProgressBar^ transfer;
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
			void ShowAction(MediaSlot &slot, ViewModels::MediaItem^ item);  // a page's ring and transfer
			void Linger();                 // the chrome's 3 s again (ViewerFlow's Keep)
			bool Leaving() const { return _viewer && _viewer->leaving(); }
			ViewModels::MediaItem^ Current();
			void Hook(MediaSlot &slot);    // the drag that closes, the pinch that zooms
			MediaSlot *SlotOf(Platform::Object^ frame);
			void ShowView(MediaSlot &slot);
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
			void OnGestureStarted(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationStartedRoutedEventArgs^ e);
			void OnGestureDelta(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationDeltaRoutedEventArgs^ e);
			void OnGestureCompleted(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationCompletedRoutedEventArgs^ e);
			void OnDoubleTapped(Platform::Object^ sender, Windows::UI::Xaml::Input::DoubleTappedRoutedEventArgs^ e);
			bool _pinch;  // the gesture under way is the zoom's (zoomed in, or a second finger)
			int _axis;    // at 1x: 0 not yet told, 1 the swipe, 2 the drag up or down
			Windows::UI::Xaml::Media::TranslateTransform^ Strip();
			void FinishSwipe();
			void DropSwipe();
			Windows::UI::Xaml::Media::Animation::Storyboard^ _swipeBoard;  // the strip sliding home, or nullptr
			int _swipeTo;  // the page it slides to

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
			// A view reached by a slide (the double tap, a pinch let go near 1x);
			// _zoomBoard nullptr when none runs.
			void StartZoom(MediaSlot &slot, sup::data::ViewerView to);
			void StopZoom();
			Windows::UI::Xaml::Media::Animation::Storyboard^ _zoomBoard;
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
