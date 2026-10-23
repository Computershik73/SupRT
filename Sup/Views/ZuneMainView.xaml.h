//
// ZuneMainView.xaml.h
// The Zune main page (spec §8.4): SupTitle over a pivot of chats and
// contacts. Two ways in, as WhatsAppUWP's MainPage::OnTabsLoaded:
// - from a launch, "Sup" flies in, then the pivot's ScrollViewer - the whole
//   scroller, headers and content together: a transform on the parts inside
//   it kept the pivot's own scroll off them, and the header row stood on the
//   wrong tab until it jumped after the fly-in;
// - from the setup wizard, "Sup" is already where the wizard left it: only
//   the headers and the content fade in (Opacity only, for the same reason).
// The intro waits for Loaded (the pivot's template parts exist only then) and
// for the launch's splash screen to go (App::WhenSplashGone).
//
// On screen (Loaded to Unloaded, not OnNavigatedTo/From - see MainPage): the
// status bar is hidden and the core's state is heard for the caption.
// UI thread only.
//

#pragma once

#include "Views\ZuneMainView.g.h"

namespace Sup
{
	namespace Views
	{
		public ref class ZuneMainView sealed
		{
		public:
			ZuneMainView();

		internal:
			// Runs once the view is loaded; fromSetup: arrived from the wizard.
			void Intro(bool fromSetup);

		private:
			void OnLoaded();
			void Detach();
			void RunIntro();
			void ShowStatus();

			int _intro;         // 0 none pending, 1 from a launch, 2 from the wizard
			int _subscription;  // ControlClient's, while on screen
			bool _loaded;       // 8.1 has no FrameworkElement::IsLoaded
		};
	}
}
