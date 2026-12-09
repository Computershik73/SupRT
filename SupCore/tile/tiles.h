// The live tile kept up to date (design 2026-11-12 §3.4-3.5): on every
// commit the core reads what the tile shows (tilestate.h), and when that
// differs from what it last sent, draws the pictures (render.h) and sends a
// TileState frame; whoever holds the frames puts them on the tile.
//
// - Its own lane and its own read-only connection: drawing takes tens of ms
//   and must hold up neither the writer nor the dispatcher. Refreshes asked
//   while one waits fold into it.
// - Pictures go to <data>\tiles with a generation in the name (a tile caches a
//   picture by its URI). The generation before stays: the host may still be
//   putting it on the tile; older ones go.
// - A card's picture: the chat's own at 192 (<64 file>.192.jpg) once fetched,
//   until then the list's 64x64; none known yet - the core is asked for it,
//   as the chat list would (with the app closed nobody else asks).
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string>

#include "ops/lane.h"
#include "tile/tilestate.h"
#include "wire/protocol.h"

namespace sup::db {
class Db;
}

namespace sup::tile {

class Renderer;

// "<dir>\a-1.jpg" -> "<dir>\a-1.192.jpg": the picture the card wants.
std::string largeAvatar(const std::string &avatar);

class Tiles {
public:
    struct Hooks {
        std::function<void(wire::TileState)> emit;                // the tile lane
        std::function<void(const std::string &jid)> fetchAvatar;  // the list's picture, not known yet
        // The 192 picture into `path`; `done` when it is there.
        std::function<void(const std::string &jid, const std::string &path, std::function<void()> done)> fetchLarge;
    };
    Tiles(std::string dbPath, std::string dir, Hooks hooks);
    ~Tiles();  // drops what waits, joins
    Tiles(const Tiles &) = delete;
    Tiles &operator=(const Tiles &) = delete;

    void refresh();  // any thread

private:
    void run();  // the lane
    void prune(uint64_t keepFrom);

    std::string dbPath_, dir_;
    Hooks hooks_;
    std::atomic<bool> pending_{false};
    // The lane only.
    std::unique_ptr<db::Db> db_;
    std::unique_ptr<Renderer> renderer_;
    State last_;
    bool sent_ = false;
    uint64_t gen_ = 0;  // the last one sent
    ops::Lane lane_;  // last: its thread starts after everything above exists
};

} // namespace sup::tile
