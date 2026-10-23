//
// MainPage.xaml.h
// The main page (spec §8.3, §8.4): the Zune or the Metro view, by
// Settings.MainStyle, over the app's chat and contact lists, and the app bar.
// Reached after the setup wizard (parameter "setup") or, signed in, straight
// at launch. Cached (NavigationCacheMode::Required): the lists are not built
// again on the way back from another page; a style changed in Settings swaps
// the view when the page is shown again, without a restart.
//
// The page has one CommandBar, the XAML's, for good; a view changes only its
// commands. WP8.1 shows no app bar at all once Page.BottomAppBar is given a
// new CommandBar while the page comes on screen (two in a row from
// OnNavigatedTo to Loaded were enough - seen on the emulator): Silverlight's
// way of swapping whole ApplicationBars, which WhatsApp's ContactsPage did,
// cannot be ported as it is.
//
// Whatever the views hear (the core, the status bar) they hear from Loaded to
// Unloaded, not OnNavigatedTo/From: the frame calls OnNavigatedFrom at every
// suspension (GetNavigationState) and no OnNavigatedTo follows on resume.
//

#pragma once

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

		private:
			void ShowStyle();
			void OnSettingsClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);

			int _style;  // of the view in Host; -1 none yet
			Windows::UI::Xaml::Controls::CommandBar^ _bar;  // the XAML's, the page's only one
			std::vector<Windows::UI::Xaml::Controls::ICommandBarElement^> _zunePrimary;  // the XAML's commands
		};
	}
}
