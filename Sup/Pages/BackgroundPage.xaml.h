//
// BackgroundPage.xaml.h
// Turning the background on or off from Settings (background setup design
// §3.3): the navigation parameter is a boxed bool, install (true) or remove.
// BackgroundSetupView does the work; Finished, either way, goes back to
// Settings, which reads Settings::Background anew (it is not cached).
//
// Back is always this page's: it asks the view to Leave and waits for its
// Finished - the rollback (removing what an install left) must end before
// the app's own core may open, so the page cannot simply go.
//
// The back key from Loaded to Unloaded (not OnNavigatedTo/From: see MainPage).
//

#pragma once

#include "Pages\BackgroundPage.g.h"
#include "Views\BackgroundSetupView.xaml.h"

namespace Sup
{
	namespace Pages
	{
		public ref class BackgroundPage sealed
		{
		public:
			BackgroundPage();

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			Windows::Foundation::EventRegistrationToken _backToken;
			bool _attached;
		};
	}
}
