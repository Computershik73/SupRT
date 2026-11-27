//
// LocationPage.xaml.h
// The place to send, picked on a map - the attach panel's "location" tile
// (2.16 had a map page of its own; the way it works here is Telegram for
// Android's, asked for by the user): the map opens on where the phone is, a
// pin stands still at its centre and the map is moved under it with a
// finger. The bar under the map sends: "send your location" with the fix's
// accuracy while the pin stands on the phone's own position (then the fix
// itself goes, not the map's rounding of it), "send this location" with the
// coordinates once the map was moved away. The round button brings the map
// back to the phone.
//
// The map is OpenStreetMap's tiles laid out by this page (Data/tilemath),
// not the phone's MapControl: that one stayed a black rectangle without a
// map token of the Store's, took seconds to come up, and the app broke with
// RPC_E_WRONG_THREAD after the page was left (Lumia 930, W10M). Tiles are
// Images on a Canvas, dropped when they leave the screen; their pictures come
// from Services/TileLoader (HOT's style from OpenStreetMap France, by the
// core's HTTPS client, a cache of files), which every layout tells the tiles
// still without one, nearest the centre first. A drag moves the centre; a pinch or a double tap changes the
// zoom by whole levels (the tiles of the new level come as they load - no
// stretching of the old ones meanwhile). "(c) OpenStreetMap contributors",
// a link to osm.org/copyright, and "HOT, OpenStreetMap France" stand in the
// map's corner, as the licence and OSM France's terms ask.
//
// Whether the pin is on the phone's position is read from the centre each
// time it changes (within about 5 m), not remembered. No fix (location off,
// or none within 20 s): LocationFailure, and a place can still be found by
// hand - the bar sends once the map is zoomed in enough to mean a place.
// No list of places nearby, no search, no live location.
//
// The parameter is the chat's JID. Not cached. UI thread only.
//

#pragma once

#include <map>
#include <memory>
#include <string>
#include <utility>

#include "Pages\LocationPage.g.h"
#include "Services\TileLoader.h"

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
			void Layout();   // the tiles and the phone's dot for the centre and zoom of the moment
			void Show();     // the bar's words
			void Zoom(int by);
			void GoTo(double lat, double lon, int zoom);
			bool OnMine();   // the pin stands on the phone's position
			Windows::UI::Xaml::Controls::Image^ MakeTile();
			void OnTile(const sup::data::TileKey &key, Platform::String^ uri);  // TileLoader's file for a tile
			void OnMapDelta(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationDeltaRoutedEventArgs^ e);
			void OnMapCompleted(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationCompletedRoutedEventArgs^ e);
			void OnMapDoubleTapped(Platform::Object^ sender, Windows::UI::Xaml::Input::DoubleTappedRoutedEventArgs^ e);
			void OnMapSizeChanged(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			void OnMineClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnSendClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);

			std::string _jid;
			bool _has;        // a fix
			bool _locating;
			double _lat, _lon, _accuracy;  // the fix; metres
			int _zoom;
			double _cx, _cy;  // the centre, in tiles of _zoom (Data/tilemath)
			double _tile;     // a tile's side on screen, DIP
			double _pinch;    // the pinch so far, since the last change of zoom
			// Shown tiles by (x not wrapped, y): the world repeats sideways when zoomed out.
			std::map<std::pair<int, int>, Windows::UI::Xaml::Controls::Image^> _tiles;
			std::unique_ptr<Services::TileLoader> _loader;  // gone with the page: OnNavigatedFrom
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
