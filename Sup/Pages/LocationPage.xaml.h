//
// LocationPage.xaml.h
// The place to send, picked on a map - the attach panel's "location" tile.
// Modern Metro's place page (spec §6.7, the mock-up's "место"): the map over
// the page, a sheet of level 2 over its lower part, no app bar.
//
// The map: the way it works is Telegram for Android's (the user's ask): it
// opens on where the phone is, a pin stands still and the map is moved under
// it with a finger; a pinch or a double tap changes the zoom by whole levels.
// It is OpenStreetMap's tiles laid out by this page (Data/tilemath), not the
// phone's MapControl: that one stayed a black rectangle without a map token of
// the Store's, took seconds to come up, and the app broke with
// RPC_E_WRONG_THREAD after the page was left (Lumia 930, W10M). Tiles are
// Images on a Canvas, dropped when they leave the screen; their pictures come
// from Services/TileLoader (HOT's style from OpenStreetMap France, by the
// core's HTTPS client, a cache of files), which every layout tells the tiles
// still without one, nearest the pin first. "(c) OpenStreetMap contributors",
// a link to osm.org/copyright, and "HOT, OpenStreetMap France" stand in the
// map's corner just above the sheet, as the licence and OSM France's terms ask.
// While the map is moved the pin is lifted 16 DIP; it stands again in 250 ms
// when the map stops, and the place under it is asked about then, not on
// every move (the provider to come may allow one question a second).
//
// The sheet, as the probe D2 (Pages/DesignProbeSheetPage) settled it: the
// page is a layer over the live chat (Controls/Overlay; as a page of the
// frame's it came over a picture of the chat, a little smaller and higher
// than the chat stood) - the map slides up 200 DIP in 350 ms, the sheet up
// from under the bottom edge in 490 ms (k = 1.4), begun on the second frame
// after Loaded (begun at the first layout its first frames went undrawn), the
// chat not drawn once they are in - and Back takes both down in 250 ms, then
// the layer goes. The
// sheet is 65 % of the height; it rests with its top at 65 % (the map's room
// is the upper 65 %) and is pulled up to 35 % to see its list whole. Dragged
// by hand (ManipulationDelta), the map moving at half its pace so the pin stays
// in the middle of the map's room; a drag faster than 1 DIP/ms is handed to a
// storyboard at once (by hand it stumbled), let go it goes to the nearer end
// or the way a flick goes. A storyboard is stopped before its end values are
// written (written before Stop they were lost on the phone).
//
// On the sheet: the handle; the place - its name or address large, the
// locality and the fix's accuracy in the accent; "find a place" and "send";
// the places nearby (name, kind and distance), a tap puts the pin on one. The
// words come from a PlaceFinder (Services/PlaceFinder.h); with NoPlaceFinder,
// the only one so far, the sheet says "send your location" with the accuracy
// while the pin is on the phone's position (within about 5 m, read from the
// centre each time, not remembered - then the fix itself is sent, not the
// map's rounding of it), "send this location" with the coordinates once the
// map is moved away, and has no list. "Find a place" opens the sheet with a
// search line in place of the head; Enter asks (no search as one types), Back
// closes it. No fix (location off, or none within 20 s): LocationFailure, and
// a place can still be found by hand - sending waits until the map is zoomed
// in enough to mean a place. No live location.
//
// The parameter is the chat's JID. Not cached. UI thread only.
//

#pragma once

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Pages\LocationPage.g.h"
#include "Services\PlaceFinder.h"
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

		internal:
			// Over the chat on screen; jid: the chat to send to.
			static void Open(Platform::String^ jid);

		private:
			void Gone();     // the layer taken off
			void Locate();
			void Layout();   // the tiles and the phone's dot for the centre and zoom of the moment
			void Show();     // the sheet's head and buttons
			void ShowList(); // the places nearby, or the search's
			void Zoom(int by);
			void GoTo(double lat, double lon, int zoom);
			bool OnMine();   // the pin stands on the phone's position
			void PinPoint(double &lat, double &lon);  // the point the pin means: the fix while on it
			void Ask();      // the finder, about the point under the pin
			void Pick(const Services::Place &place);
			void Search(bool on);
			void Lift(bool up);
			Windows::UI::Xaml::Controls::Image^ MakeTile();
			void OnTile(const sup::data::TileKey &key, Platform::String^ uri);  // TileLoader's file for a tile

			// The sheet's moves (D2).
			void OnFrame();
			void ComeIn();
			void Leave();
			void Settle(double sheetY);
			void Put(double sheetY);  // the sheet at sheetY, the map at half of it
			void Halt();     // a move under way stopped where the eye sees it
			Windows::UI::Xaml::Media::TranslateTransform^ SheetMove();
			Windows::UI::Xaml::Media::TranslateTransform^ MapMove();

			void OnSized(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			void OnMapStarted(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationStartedRoutedEventArgs^ e);
			void OnMapDelta(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationDeltaRoutedEventArgs^ e);
			void OnMapCompleted(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationCompletedRoutedEventArgs^ e);
			void OnMapDoubleTapped(Platform::Object^ sender, Windows::UI::Xaml::Input::DoubleTappedRoutedEventArgs^ e);
			void OnMapSizeChanged(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			void OnSheetStarted(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationStartedRoutedEventArgs^ e);
			void OnSheetDelta(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationDeltaRoutedEventArgs^ e);
			void OnSheetCompleted(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationCompletedRoutedEventArgs^ e);
			void OnMineClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnFindClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnSendClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnSearchKey(Platform::Object^ sender, Windows::UI::Xaml::Input::KeyRoutedEventArgs^ e);

			std::string _jid;
			bool _has;        // a fix
			bool _locating;
			double _lat, _lon, _accuracy;  // the fix; metres
			int _zoom;
			double _cx, _cy;  // the pin's point, in tiles of _zoom (Data/tilemath)
			double _tile;     // a tile's side on screen, DIP
			double _pinch;    // the pinch so far, since the last change of zoom
			double _pinY;     // the pin's foot in the map group, DIP (OnSized)
			// Shown tiles by (x not wrapped, y): the world repeats sideways when zoomed out.
			std::map<std::pair<int, int>, Windows::UI::Xaml::Controls::Image^> _tiles;
			std::unique_ptr<Services::TileLoader> _loader;  // gone with the page: Gone

			// The sheet's words. A question to the finder is numbered: an answer
			// to an older one (the map moved since) is dropped.
			std::unique_ptr<Services::PlaceFinder> _finder;
			unsigned _asked;
			Services::Place _here;                // the pin's address, if known
			std::vector<Services::Place> _nearby;
			std::vector<Services::Place> _found;  // the search's answer
			bool _picked;                         // the pin is on _place, from the list
			Services::Place _place;
			bool _searching;                      // the search line is shown
			bool _sought;                         // ... and was asked (its answer, if any, in _found)
			bool _waiting;                        // ... and its answer has not come

			double _closed;  // the sheet's travel: 30 % of the height
			int _frames;     // frames drawn since Loaded, until the entrance begins
			bool _leaving;
			Windows::UI::Xaml::Media::Animation::Storyboard^ _board;  // the sheet's move under way, if any
			Windows::UI::Xaml::Media::Animation::Storyboard^ _lift;   // the pin's, if any
			Windows::Foundation::EventRegistrationToken _backToken;
			Windows::Foundation::EventRegistrationToken _renderToken;
		};
	}
}
