//
// LocationPage.xaml.h
// The place to send, picked on a map - the attach panel's "location" tile
// (2.16 had a map page of its own; the way it works here is Telegram for
// Android's, asked for by the user): the phone's map (MapControl) opens on
// where the phone is, a pin stands still at its centre and the map is moved
// under it with a finger. The bar under the map sends: "send your location"
// with the fix's accuracy while the pin stands on the phone's own position
// (then the fix itself goes, not the map's rounding of it), "send this
// location" with the coordinates once the map was moved away. The round
// button brings the map back to the phone.
//
// Whether the pin is on the phone's position is read from the map's centre
// each time it changes (within about 5 m), not remembered: the map says
// CenterChanged for our own moves and the user's alike. No fix (location off,
// or none within 20 s): LocationFailure, and a place can still be found by
// hand - the bar sends once the map is zoomed in enough to mean a place.
//
// The map draws "MapServiceToken not specified" without a token of the
// Store's: none is set (a sideloaded app has none). No list of places
// nearby, no search, no live location.
//
// The parameter is the chat's JID. Not cached. UI thread only.
//

#pragma once

#include <string>

#include "Pages\LocationPage.g.h"

namespace Sup
{
	namespace Pages
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class LocationPage sealed
		{
		public:
			LocationPage();

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			void Locate();
			void Show();
			bool OnMine();  // the pin stands on the phone's position
			void OnCenterChanged(Windows::UI::Xaml::Controls::Maps::MapControl^ sender, Platform::Object^ e);
			void OnMineClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnSendClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);

			std::string _jid;
			bool _has;        // a fix
			bool _locating;
			double _lat, _lon, _accuracy;  // the fix; metres
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
