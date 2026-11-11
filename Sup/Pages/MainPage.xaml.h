//
// MainPage.xaml.h
// The main page (spec §8.3, UI §5.2): the Metro view over the app's chat and
// contact lists, and the app bar. Reached after the setup wizard (parameter
// "setup") or, signed in, straight at launch. Cached
// (NavigationCacheMode::Required): the lists are not built again on the way
// back from another page.
//
// The page has one CommandBar, the XAML's, for good; the view changes only its
// commands. WP8.1 shows no app bar at all once Page.BottomAppBar is given a
// new CommandBar while the page comes on screen (two in a row from
// OnNavigatedTo to Loaded were enough - seen on the emulator): Silverlight's
// way of swapping whole ApplicationBars, which WhatsApp's ContactsPage did,
// cannot be ported as it is.
//
// Whatever the view hears (the core, the status bar) it hears from Loaded to
// Unloaded, not OnNavigatedTo/From: the frame calls OnNavigatedFrom at every
// suspension (GetNavigationState) and no OnNavigatedTo follows on resume.
//

#pragma once

#include "Views\MetroMainView.xaml.h"
#include "Pages\MainPage.g.h"

namespace Sup
{
	namespace Pages
	{
		public ref class MainPage sealed
		{
		public:
			MainPage();

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
		};
	}
}
