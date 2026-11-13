//
// DesignProbeSheetPage.xaml.h
// D2 of the modern Metro probes (Pages/DesignProbePage.xaml.h; spec §6.7,
// §8): the location page's entrance and sheet, a page of its own because the
// entrance is only true in a real navigation. The parameter is "<k> scroll"
// or "<k> hand".
//   In:  through App::Seamless (no frame transition, the page it came from a
//        picture under this one): the map slides up 200 DIP in 350 ms, its
//        opacity switched on at the start (the spec's slide, §5); the sheet
//        comes up from under the bottom edge in 350·k ms, so it arrives after
//        the map. Begun on the second frame after Loaded: begun as the page
//        was laid out (the first try, on the phone 2026-11-13), the first
//        100-200 ms of it went by undrawn and the rest jerked.
//   Drag: the sheet between open (its top at 35 % of the height) and closed
//        (at 65 %); the map moves at half of it, so the pin stays in the
//        map's room.
//        scroll - the sheet is the end of a ScrollViewer's content: the
//        system moves it off the UI thread, the map follows from
//        ViewChanging's next view (D1: as good as ViewChanged, a frame
//        sooner); let go between the ends, ChangeView takes it to the nearer.
//        hand - ManipulationDelta moves both transforms from the UI thread;
//        let go, a storyboard of 350 ms takes them to the nearer end, or the
//        way a flick of over 0.5 DIP/ms goes. On the phone (2026-11-13) the
//        drag jerked at 60 frames/s while the storyboard's move was smooth.
//   Back: both down at once in 250 ms, speeding up, then App::GoBackQuietly.
// A finished storyboard's values are written back as local values before it
// stops, so the next drag starts where the eye sees the sheet.
//
// Debug only. UI thread only.
//

#pragma once

#include "Pages\DesignProbeSheetPage.g.h"

namespace Sup
{
	namespace Pages
	{
		public ref class DesignProbeSheetPage sealed
		{
		public:
			DesignProbeSheetPage();

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			void OnSized(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			void OnFrame();
			void ComeIn();
			void Leave();
			void Settle(double sheetY, double seconds);
			void Place(double sheetY);
			void FollowScroll(double offset);
			void OnSheetDelta(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationDeltaRoutedEventArgs^ e);
			void OnSheetCompleted(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationCompletedRoutedEventArgs^ e);
			Windows::UI::Xaml::Media::TranslateTransform^ SheetMove();
			Windows::UI::Xaml::Media::TranslateTransform^ MapMove();

			double _k;       // the sheet's entrance takes 350·k ms
			bool _scroll;    // the system's scroll moves the sheet, not the finger's deltas
			double _closed;  // how far down the sheet goes when closed (30 % of the height)
			int _frames;     // frames drawn since Loaded, until the entrance begins
			ULONGLONG _begun;      // when the entrance began (GetTickCount64)
			ULONGLONG _firstFrame; // its first frame drawn, 0 until then
			bool _leaving;
			Windows::UI::Xaml::Media::Animation::Storyboard^ _board;  // the move under way, if any
			Windows::Foundation::EventRegistrationToken _backToken;
			Windows::Foundation::EventRegistrationToken _renderToken;
			Windows::Foundation::EventRegistrationToken _changingToken;
			Windows::Foundation::EventRegistrationToken _changedToken;
		};
	}
}
