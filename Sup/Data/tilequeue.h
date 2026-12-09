#pragma once

// Which of the map's tiles to fetch next (Services/TileLoader, LocationPage).
// The phone's own HTTPS cannot reach OSM (its Schannel lacks the suites OSM's
// servers take), so tiles come one by one through the core's client on two
// threads; on a slow network a screenful takes a while, and the map moves
// meanwhile. So: the page says on every layout which tiles it still lacks,
// nearest the centre first, and that list replaces what waited - a tile that
// left the screen is not fetched. One in flight is not asked for twice; one
// that failed rests kRetryMs before another try (offline, every move of the
// map would ask again at once).
//
// Plain C++11, no WinRT. Not synchronised: the loader holds its lock around it.

#include <map>
#include <set>
#include <stdint.h>
#include <vector>

namespace sup { namespace data {

struct TileKey
{
    int z, x, y;  // OSM's /z/x/y, x wrapped
    TileKey() : z(0), x(0), y(0) {}
    TileKey(int zoom, int tx, int ty) : z(zoom), x(tx), y(ty) {}
    bool operator==(const TileKey &o) const { return z == o.z && x == o.x && y == o.y; }
    bool operator<(const TileKey &o) const
    {
        return z != o.z ? z < o.z : x != o.x ? x < o.x : y < o.y;
    }
};

class TileQueue
{
public:
    static const int kRetryMs = 10000;

    // The tiles the screen lacks now, nearest first: they replace what waited.
    void want(const std::vector<TileKey> &keys, int64_t nowMs);
    // The next one to fetch, marked in flight; false: none.
    bool next(TileKey *key);
    // Its fetch ended.
    void done(const TileKey &key, bool ok, int64_t nowMs);

private:
    std::vector<TileKey> _waiting;  // nearest first
    std::set<TileKey> _flying;
    std::map<TileKey, int64_t> _failed;  // when
};

}} // namespace sup::data
