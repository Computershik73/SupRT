// What the live tile shows (design 2026-11-12 §3), read from sup.db: the
// number of unread messages and up to five chats with them, newest first.
// Plain data, host-tested; tiles.h draws it.
//
// - The chats that count are the ones that would notify (notify/alerts):
//   not muted, not archived, not a status; a chat marked unread by hand
//   (unread -1) has no new message and does not count.
// - A card's "new" messages are the chat's last `unread` incoming ones. Its
//   text is the newest of them with words (a text, or a photo's or video's
//   caption), "Author: text" in a group; the rest are counted by kind.
//   Revoked and hidden messages are neither.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace sup::db {
class Db;
}

namespace sup::tile {

// The kinds the chat list has an icon for, in the order a card lists them.
enum class Media { Photo, Video, Gif, Voice, Audio, Sticker, Document, Location, Contact, Count };

struct Card {
    std::string jid;
    std::string title;
    std::string text;         // "" when only media came
    std::string avatar;       // the core's 64x64 file, "" none (yet)
    bool avatarKnown = false; // asked already (a picture, or none)
    bool group = false;
    std::array<int, size_t(Media::Count)> media{};
    bool operator==(const Card &) const = default;
};

struct State {
    int64_t unread = 0;
    std::vector<Card> cards;
    bool operator==(const State &) const = default;
};

const size_t kMaxCards = 5;  // the tile's notification queue

State collect(db::Db &db, int64_t nowMs);

} // namespace sup::tile
