//
// TileLoader.h
// The map's tiles (LocationPage): OpenStreetMap's data in HOT's style, from
// OpenStreetMap France. Not tile.openstreetmap.org: an ISP here holds TLS
// handshakes with its Fastly addresses for 8-10 s or drops them, OSM
// France's take 0.2 s (curl past the PC's tunnel, Self-test osm-tls,
// 2026-11-27). Its terms: a free app, moderate traffic, a full User-Agent,
// the attribution in a corner linking to osm.org/copyright (the page's).
//
// By the core's own client (baileys over mbedTLS, sup_http_get - the core
// itself needs not be open), not the system's HTTP: the phone's Schannel
// offers ECDHE-RSA only with CBC, which OSM's own servers refuse (0x80090326,
// howsmyssl), so a server that wants a modern suite would leave the map
// empty again; and it keeps its connections, about 0.1 s a tile on a kept
// one.
//
// Two threads of the pool fetch (baileys keeps two connections a host),
// taking from Data/tilequeue what the page wants now, nearest the centre
// first. A tile is a file in the temporary folder (temp\tiles-hot\z-x-y.png,
// a folder a style), shown by its ms-appdata URI, and is fetched again after
// 7 days. The page hears of each one on the UI thread.
//
// Want and the destructor: UI thread. Arrived: called on the UI thread, never
// after the loader is gone.
//

#pragma once

#include <functional>
#include <memory>
#include <vector>

#include "Data\tilequeue.h"

namespace Sup
{
	namespace Services
	{
		class TileLoader
		{
		public:
			// uri: the tile's file, ms-appdata:///temp/tiles-hot/...
			typedef std::function<void(const sup::data::TileKey &key, Platform::String^ uri)> Arrived;

			explicit TileLoader(Arrived arrived);
			~TileLoader();  // a fetch in flight ends, its tile unheard of

			// The tiles the page lacks, nearest the centre first; what waited
			// and is not among them is dropped.
			void Want(const std::vector<sup::data::TileKey> &keys);

			struct State;

		private:
			TileLoader(const TileLoader &);
			TileLoader &operator=(const TileLoader &);

			std::shared_ptr<State> _state;
		};
	}
}
