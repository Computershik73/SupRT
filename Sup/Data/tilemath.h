#pragma once

// The map of LocationPage is OpenStreetMap's tiles laid out by the app (the
// phone's MapControl stayed black without a token of the Store's and took
// seconds to come up): Web Mercator, the world a square of 2^zoom tiles on a
// side, tile (0, 0) at the north-west. A place is a fractional tile
// coordinate; its whole part names the tile (OSM's /zoom/x/y.png), the rest
// where in it. Latitudes beyond the map's edge (about +-85.05) are clamped
// to it; x wraps around the date line.
//
// Plain C++11, no WinRT.

namespace sup { namespace data {

double tileX(double lon, int zoom);
double tileY(double lat, int zoom);
double tileLon(double x, int zoom);
double tileLat(double y, int zoom);
// x into [0, 2^zoom).
int wrapTile(int x, int zoom);
// Metres between two places along the Earth's surface (a sphere of 6371 km):
// the distance a place nearby is shown at.
double distanceMetres(double lat1, double lon1, double lat2, double lon2);

}} // namespace sup::data
