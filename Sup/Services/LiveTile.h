//
// LiveTile.h
// Puts the core's live tile on Start (design 2026-11-12 §3.5): every TileState
// from the core, whichever core it is (in this process or supd's on the pipe).
//
// - The core draws, this only shows: one notification per chat in the tile's
//   queue (the system cycles them), each with the same medium and small
//   counter, so the count does not jump while the wide tile turns. The queue
//   cannot drop one card (no remove by tag on 8.1): every change clears it
//   and adds them all again, the newest last - the queue shows it first.
// - Nothing unread: the queue and the badge cleared, the tile is its logo.
// - The badge is the lock screen's count (BadgeLogo, the manifest's
//   LockScreen). The phone draws it on the medium and small tiles too, beside
//   their own count; without it the lock screen had none (tried, and the
//   person chose the lock screen's count).
// - The wide cards and the medium tile carry the app's name (branding
//   "name"), as an app's tile does; the small one has no room.
// - With the app gone and no background core the tile keeps its last state
//   (the person's choice, design §3.5); the next start catches up.
// - What happens is said (OutputDebugString, and Report for the self-test):
//   the first try on the phone showed nothing on the tile and nothing in any
//   log - a failure here was swallowed.
//
// UI thread only, but Report (any thread).
//

#pragma once

#include <string>

#include "Services\ControlClient.h"

namespace Sup
{
	namespace Services
	{
		class LiveTile
		{
		public:
			LiveTile(ControlClient &client, const std::string &localFolder);
			void Start();
			// The self-test's "tile" line: the frames seen, the last one, how it went.
			static std::string Report();

		private:
			LiveTile(const LiveTile &);
			LiveTile &operator=(const LiveTile &);

			void Show(const sup::wire::TileState &state);

			ControlClient &_client;
			std::string _localFolder;
		};
	}
}
