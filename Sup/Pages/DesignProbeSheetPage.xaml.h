//
// DesignProbeSheetPage.xaml.h
// D2 of the modern Metro probes (Pages/DesignProbePage.xaml.h; spec §6.7,
// §8): the location page's entrance and sheet, a page of its own because the
// entrance is only true in a real navigation.
//   In:  through App::Seamless (no frame transition, the page it came from a
//        picture under this one): the map slides up 200 DIP in 350 ms, its
//        opacity switched on at the start (the spec's slide, §5); the sheet
//        comes up from under the bottom edge in 350·k ms - k the navigation's
//        parameter (1.0 / 1.4 / 1.8) - so it arrives after the map.
//   Drag: the sheet follows the finger between open (65 % of the height) and
//        closed (35 %); the map moves at half of it, so the pin stays in the
//        map's room. Let go: to the nearer end, or the way a flick of over
//        0.5 DIP/ms goes, 350 ms.
//   Back: both down at once in 250 ms, speeding up, then App::GoBackQuietly.
// Every move is a storyboard on RenderTransform/Opacity (off the UI thread)
// or a transform set from ManipulationDelta; a finished board's values are
// written back as local values before it stops, so the next drag starts
// where the eye sees the sheet.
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
			void ComeIn();
			void Leave();
			void Settle(double sheetY, double seconds);
			void Place(double sheetY);
			void OnSheetDelta(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationDeltaRoutedEventArgs^ e);
			void OnSheetCompleted(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationCompletedRoutedEventArgs^ e);
			Windows::UI::Xaml::Media::TranslateTransform^ SheetMove();
			Windows::UI::Xaml::Media::TranslateTransform^ MapMove();

			double _k;       // the sheet's entrance takes 350·k ms
			double _closed;  // the sheet's TranslateY when closed (30 % of the height)
			bool _in;        // the entrance has begun
			bool _leaving;
			Windows::UI::Xaml::Media::Animation::Storyboard^ _board;  // the move under way, if any
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
