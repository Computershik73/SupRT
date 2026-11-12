//
// AboutPage.xaml.h
// About Sup: its version, what it is, who made it. On the setup wizard's
// living background (Controls/NoiseBackground), which opens as the wizard's
// does - a circle growing from the middle of the screen - over a picture of
// the page it came from (App::Seamless, App::TakeBackdrop), so to the eye the
// gradient opens over the main page; Back closes the circle onto the same
// point and goes back with no transition of the frame's (the picture under
// it is that page). The texts fade in at 60 % of the circle's way.
//
// The circle waits for the page to stop moving: it comes from a page with an
// app bar and has none, and the phone gives the bar's room back after Loaded
// - opened at Loaded, the circle and the texts started too high (Lumia, W10M).
// There the page was where it stays by the first tick, 50 ms after Loaded.
//
// Not cached. UI thread only.
//

#pragma once

#include "Pages\AboutPage.g.h"

namespace Sup
{
	namespace Pages
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class AboutPage sealed
		{
		public:
			AboutPage();

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			Windows::Foundation::Point Center();
			Windows::Foundation::Rect Place();
			void OnSettleTick();
			void Open();
			void Close();

			bool _opened;
			bool _closing;
			Windows::UI::Xaml::DispatcherTimer^ _settle;
			Windows::Foundation::Rect _place;  // where the page was at the last tick
			int _ticks;
			Windows::Foundation::EventRegistrationToken _backToken;
			Windows::Foundation::EventRegistrationToken _loadedToken;
		};
	}
}
