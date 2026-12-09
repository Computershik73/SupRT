//
// MainPage.xaml.h
// The bounds probe (../README.md): what the phone tells an app about its
// chrome - the status bar, the app bar, the on-screen navigation bar, the
// keyboard - and where a MenuFlyout lands, in either bounds mode. Rulers from
// the window's top and bottom (so a screenshot shows how far each piece of
// chrome reaches), the numbers refreshed four times a second, buttons that
// switch what is being asked. Throwaway: no tests.
//

#pragma once

#include "MainPage.g.h"

namespace BoundsProbe
{
	public ref class MainPage sealed
	{
	public:
		MainPage();

	private:
		bool _core;
		bool _margin;      // the page keeps the chrome's room itself, as Sup's BarRoom would
		int _presenter;    // the MenuFlyoutPresenter's bottom margin
		int _changes;
		std::wstring _keyboard;

		void Room();
		void OnTick(Platform::Object^ sender, Platform::Object^ e);
		void OnSize(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
		void OnMode(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
		void OnBar(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
		void OnOpacity(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
		void OnMini(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
		void OnStatus(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
		void OnRoom(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
		void OnPresenter(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
		void OnFont(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
		void OnFontsTapped(Platform::Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e);
		void OnMenu(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
	};
}
