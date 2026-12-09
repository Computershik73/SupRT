//
// PlaceFinder.h
// Where the location page's sheet gets its words (modern Metro spec §6.7):
// the address under the pin, the places near it, the places a search names.
// The page asks, a finder answers on the UI thread once per question - at
// once or later; the page drops an answer to a question it no longer asks
// (Pages/LocationPage counts them). No provider is chosen yet: the phone's
// MapLocationFinder probably wants a Store token as MapControl did (not
// checked), Nominatim allows one request a second and no search as one types.
// Until one is, NoPlaceFinder knows nothing and the sheet shows what the page
// showed before: the pin's coordinates and the fix's accuracy.
//
// UI thread only.
//

#pragma once

#include <functional>
#include <string>
#include <vector>

namespace Sup
{
	namespace Services
	{
		// A place; texts in UTF-8 as the wire's SendLocation takes them, "" unknown.
		struct Place
		{
			std::string name;      // "Kiasma"; "" for an address alone
			std::string kind;      // "museum"
			std::string address;   // "Mannerheimintie 12"
			std::string locality;  // "Helsinki"
			double lat, lon;

			Place() : lat(0), lon(0) {}
		};

		class PlaceFinder
		{
		public:
			// here: the point's address (no name); nearby: the places around it, nearest first.
			typedef std::function<void(const Place &here, const std::vector<Place> &nearby)> AroundDone;
			typedef std::function<void(const std::vector<Place> &found)> SearchDone;

			virtual ~PlaceFinder() {}
			virtual void Around(double lat, double lon, AroundDone done) = 0;
			// The places a text names, those near the point first.
			virtual void Search(const std::string &text, double lat, double lon, SearchDone done) = 0;
		};

		// No provider: every answer is empty, and given at once.
		class NoPlaceFinder : public PlaceFinder
		{
		public:
			virtual void Around(double lat, double lon, AroundDone done) override
			{
				(void) lat;
				(void) lon;
				done(Place(), std::vector<Place>());
			}

			virtual void Search(const std::string &text, double lat, double lon, SearchDone done) override
			{
				(void) text;
				(void) lat;
				(void) lon;
				done(std::vector<Place>());
			}
		};
	}
}
