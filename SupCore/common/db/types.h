// Values stored in sup.db that both processes interpret (spec §3).
#pragma once
#include <cstdint>

namespace sup::db {

enum class ChatKind : int { User = 0, Group = 1, Broadcast = 2, Newsletter = 3 };

enum class MsgType : int {
    Text = 0,
    Image = 1,
    Video = 2,
    Audio = 3,
    Voice = 4,
    Document = 5,
    Sticker = 6,
    Location = 7,
    Contact = 8,
    Poll = 9,
    Other = 10,
};

// WhatsApp's WebMessageInfo.Status numbers, as stored. Only ever raised, except
// Error, which the daemon sets explicitly when a send fails.
enum class MsgStatus : int { Error = 0, Pending = 1, ServerAck = 2, Delivered = 3, Read = 4, Played = 5 };

// media.state.
enum class MediaState : int { None = 0, Loading = 1, Done = 2, Failed = 3 };

// messages.flags bits.
enum MsgFlag : int {
    Hidden = 1,   // deleted for me / chat cleared: not shown
    Edited = 2,
    Revoked = 4,  // deleted for everyone: shown as "deleted"
    Gif = 8,      // a video sent as a GIF (VideoMessage.gifPlayback): loops, silent
};

} // namespace sup::db
