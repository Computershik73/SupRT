//
// MainPage.xaml.h
// The main page. Skeleton: the core's ABI and connection state and the
// self-test button (Services/SelfTest.h, the core's host/selftest.h); the
// Zune and Metro views of the chat list replace this content in phase 3
// (spec §8.4). Reached after the setup wizard (SetupPage) or, signed in,
// straight at launch.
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
			void OnSelfTestClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void ShowSelfTest(const std::string &report);

			int _subscription;  // ControlClient's, while on screen
		};
	}
}
