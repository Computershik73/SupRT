//
// DesignProbePage.xaml.h
// The probes D1-D6 of the modern Metro spec (§8), run by hand on an 8.1 phone
// before the redesigned pages are built on what they show (the author's test
// phone runs Windows 10 Mobile, smoother than an 8.1 one: say which ran it):
//   D1 - the info page's parallax: the photo moved at half the scroll from
//        ViewChanged or from ViewChanging's next view, with the UI thread
//        loaded or not - does the photo's edge tremble against the rows;
//   D2 - the location page (Pages/DesignProbeSheetPage): the sheet coming in
//        slower than the map, then dragged with the map at half;
//   D3 - swipe-to-reply in the inverted list: does the list scroll away
//        under a sideways finger;
//   D4 - the input panel growing a quote over the keyboard: height at once,
//        the move and the clip animated;
//   D5 - a thumbnail growing to the screen as a second Image over the page;
//   D6 - the layers' shadow (Themes/Layers.xaml) over black, grey and a
//        picture, and NineGrid read as the picture's pixels or as DIP.
// Frames per second are counted from CompositionTarget::Rendering. Every
// handler, timer and load is taken off on leaving (Detach): the rest of Sup
// must not stutter after the probes.
//
// Debug only (Settings shows its button without NDEBUG). Removed once the
// results are in the spec. UI thread only.
//

#pragma once

#include "Pages\DesignProbePage.g.h"

namespace Sup
{
	namespace Pages
	{
		public ref class DesignProbePage sealed
		{
		public:
			DesignProbePage();

		private:
			void Attach();
			void Detach();
			void ShowAppBar();
			void FillD1();
			void MoveD1Photo(double offset);
			void ShowD1Info();
			void OnD2K(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void ShowD2();
			void OnD2Open(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnFlip(Windows::UI::Xaml::Controls::ListViewBase^ sender,
				Windows::UI::Xaml::Controls::ContainerContentChangingEventArgs^ args);
			void OnD3Started(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationStartedRoutedEventArgs^ e);
			void OnD3Delta(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationDeltaRoutedEventArgs^ e);
			void OnD3Completed(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationCompletedRoutedEventArgs^ e);
			void OnD3Lost(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnD3Up();
			void TraceD3(wchar_t what);
			void ReturnD3(Windows::UI::Xaml::Controls::Border^ bubble);
			void ShowD3Info();
			void OnD4Quote(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnD4Cancel(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnD4Keyboard(bool shown, Windows::Foundation::Rect occluded);
			void FillD5();
			void OnD5Tapped(Platform::Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e);
			void OnD5Back(Platform::Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e);
			void D5Board(bool grow);
			void ShowD6();

			// D1: 0 off, 1 from ViewChanged, 2 from ViewChanging's next view.
			int _d1Mode;
			int _d1Events;  // this second's events of the chosen mode
			Windows::UI::Xaml::DispatcherTimer^ _d1Load;  // busies the UI thread 8 ms of 16
			Windows::Foundation::EventRegistrationToken _d1ChangedToken;
			Windows::Foundation::EventRegistrationToken _d1ChangingToken;
			int _d2K;     // D2: which k, round 1.0 / 1.4 / 1.8
			// D3: swipes begun, replies, swipes that ended for us or were taken by
			// the list's scroll, and scrolls of the list while a bubble moved. A
			// bubble on its way back keeps that storyboard in its Tag.
			int _d3Started;
			int _d3Replies;
			int _d3Completed;
			int _d3Lost;
			bool _d3Counted;  // this swipe's reply is counted
			Windows::UI::Xaml::Controls::Border^ _d3Active;  // the bubble under the finger
			std::wstring _d3Trace;  // the last events (ShowD3Info's key)
			Windows::Foundation::EventRegistrationToken _d3UpToken;  // the window's PointerReleased
			int _d3Scrolled;
			bool _d3Swiping;
			Windows::UI::Xaml::Controls::ScrollViewer^ _d3Scroller;
			Windows::Foundation::EventRegistrationToken _d3ViewToken;
			// D4: the quote's move under way (one at a time), the keyboard's events.
			Windows::UI::Xaml::Media::Animation::Storyboard^ _d4Board;
			int _d4Shown;      // quotes shown and taken away, to see what made one go
			int _d4Cancelled;
			bool _d4Slow;      // four times slower, to see the move
			void ShowD4Info(Platform::String^ last);
			Windows::Foundation::EventRegistrationToken _d4ShowingToken;
			Windows::Foundation::EventRegistrationToken _d4HidingToken;
			// D5: the thumbnail grown from, the move under way, the tap's time
			// until the next frame is drawn.
			Windows::UI::Xaml::Controls::Image^ _d5Thumb;
			Windows::UI::Xaml::Media::Animation::Storyboard^ _d5Board;
			ULONGLONG _d5Tap;
			bool _d5Waiting;
			int _d6Back;  // D6: which background, round the three

			Windows::Foundation::EventRegistrationToken _backToken;
			Windows::Foundation::EventRegistrationToken _renderToken;
			Windows::UI::Xaml::DispatcherTimer^ _fpsTimer;
			int _frames;
			bool _attached;
		};
	}
}
