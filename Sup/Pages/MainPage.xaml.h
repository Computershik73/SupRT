//
// MainPage.xaml.h
// The main page. Skeleton: the core's ABI and connection state; the Zune and
// Metro views of the chat list replace this content in phase 3 (spec §8.4).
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
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			void ShowState();
		};
	}
}
