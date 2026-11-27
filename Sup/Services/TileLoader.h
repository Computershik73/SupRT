//
// TileLoader.h
// The map's tiles from OpenStreetMap (LocationPage). Not by the system's
// HTTP: the phone's Schannel offers ECDHE-RSA only with CBC and OSM's
// servers take it only with AES-GCM or ChaCha20, so every request failed
// (0x80090326, measured by Self-test with howsmyssl, 2026-11-27). The core's
// own client does reach them (baileys over mbedTLS, sup_http_get - the core
// itself needs not be open), keeping its connections: about 0.1 s a tile on
// a kept one.
//
// Two threads of the pool fetch (baileys keeps two connections a host; OSM's
// policy asks for few), taking from Data/tilequeue what the page wants now,
// nearest the centre first. A tile is a file in the temporary folder
// (temp\tiles\z-x-y.png), shown by its ms-appdata URI, and is fetched again
// after 7 days. The page hears of each one on the UI thread.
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
			// uri: the tile's file, ms-appdata:///temp/tiles/...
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
