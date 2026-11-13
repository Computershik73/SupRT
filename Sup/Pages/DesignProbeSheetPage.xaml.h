//
// DesignProbeSheetPage.xaml.h
// D2 of the modern Metro probes (Pages/DesignProbePage.xaml.h; spec §6.7,
// §8): the location page's entrance and sheet, a page of its own because the
// entrance is only true in a real navigation. The parameter is k (a string).
//   In:  through App::Seamless (no frame transition, the page it came from a
//        picture under this one): the map slides up 200 DIP in 350 ms, its
//        opacity switched on at the start (the spec's slide, §5); the sheet
//        comes up from under the bottom edge in 350·k ms (k = 1.4, the
//        author's pick), so it arrives after the map. Begun on the second
//        frame after Loaded: begun as the page was laid out (the first run on
//        the phone), its first 100-200 ms went by undrawn and the rest jerked.
//   Drag: by hand - ManipulationDelta moves the sheet between open (its top
//        at 35 % of the height) and closed (at 65 %) and the map at half of
//        it, so the pin stays in the map's room; let go, a storyboard of
//        350 ms takes both to the nearer end, or the way a flick of over
//        0.5 DIP/ms goes. A drag that gets over 1 DIP/ms is let go of at
//        once: the same storyboard takes the sheet the way it goes, off the
//        UI thread, where a fast drag by hand stumbled. The second run tried a ScrollViewer for it (off the
//        UI thread): it scrolled better but had no end to a fling, squeezed
//        the sheet at its end (W10M's overscroll) and shifted on a tap (the
//        focused button brought into view); the author kept the hand. That
//        one sometimes stumbled in a fast drag: the page reports the
//        largest gap between deltas and between frames over all its drags
//        (a stumble is rare: its numbers must outlive the next drag), to
//        tell input from drawing.
//   Back: both down at once in 250 ms, speeding up, then App::GoBackQuietly.
// A finished storyboard is stopped first and its values then written as
// local ones (written before Stop they were lost on the phone), so the next
// drag starts where the eye sees the sheet.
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
			void ShowInfo();
			void OnSheetStarted(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationStartedRoutedEventArgs^ e);
			void OnSheetDelta(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationDeltaRoutedEventArgs^ e);
			void OnSheetCompleted(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationCompletedRoutedEventArgs^ e);
			Windows::UI::Xaml::Media::TranslateTransform^ SheetMove();
			Windows::UI::Xaml::Media::TranslateTransform^ MapMove();

			double _k;       // the sheet's entrance takes 350·k ms
			double _closed;  // how far down the sheet goes when closed (30 % of the height)
			int _frames;     // frames drawn since Loaded, until the entrance begins
			ULONGLONG _begun;      // when the entrance began (GetTickCount64)
			ULONGLONG _firstFrame; // its first frame drawn, 0 until then
			Platform::String^ _inText;    // the entrance's numbers
			Platform::String^ _dragText;  // all the drags' numbers
			// The drags since the page opened: their deltas, the last delta's and frame's time,
			// the largest gaps, and the gaps over two frames (33 ms).
			bool _dragging;
			int _deltas;
			ULONGLONG _lastDelta;
			ULONGLONG _lastFrame;
			ULONGLONG _deltaGap;
			ULONGLONG _frameGap;
			int _deltaStalls;
			int _frameStalls;
			bool _leaving;
			Windows::UI::Xaml::Media::Animation::Storyboard^ _board;  // the move under way, if any
			Windows::Foundation::EventRegistrationToken _backToken;
			Windows::Foundation::EventRegistrationToken _renderToken;
		};
	}
}
