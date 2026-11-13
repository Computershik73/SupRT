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
			void OnD2Open(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void ShowD6();

			// D1: 0 off, 1 from ViewChanged, 2 from ViewChanging's next view.
			int _d1Mode;
			int _d1Events;  // this second's events of the chosen mode
			Windows::UI::Xaml::DispatcherTimer^ _d1Load;  // busies the UI thread 8 ms of 16
			Windows::Foundation::EventRegistrationToken _d1ChangedToken;
			Windows::Foundation::EventRegistrationToken _d1ChangingToken;
			int _d2K;     // D2: which k, round 1.0 / 1.4 / 1.8
			int _d6Back;  // D6: which background, round the three

			Windows::Foundation::EventRegistrationToken _backToken;
			Windows::Foundation::EventRegistrationToken _renderToken;
			Windows::UI::Xaml::DispatcherTimer^ _fpsTimer;
			int _frames;
			bool _attached;
		};
	}
}
