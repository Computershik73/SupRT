//
// AboutPage.xaml.h
// About Sup: its version, what it is, who made it. On the setup wizard's
// living background (Controls/NoiseBackground), which opens as the wizard's
// does - a circle growing from the middle of the screen - over the live page
// it came from: a layer (Controls/Overlay), not a page of the frame's. Back
// closes the circle onto the same point and takes the layer off; the page was
// under it all along. The texts fade in at 60 % of the circle's way.
//
// A page of the frame's before, it came over a picture of the main page
// (App::Seamless): the picture lay higher than the page had stood ("connecting"
// under the status bar), and the circle waited for the page to stop moving
// (the phone gave the main page's bar room back after Loaded). A layer gets
// its room before its first layout (Controls/BarRoom Track) and the page under
// does not move: the circle opens at Loaded.
//
// UI thread only.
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

		internal:
			// Over the page on screen.
			static void Show();

		private:
			Windows::Foundation::Point Center();
			void Open();
			void Close();

			bool _opened;
			bool _closing;
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
