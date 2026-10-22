#pragma once

// What the app reads out of sup.db (spec §7.3): plain rows, UTF-8 and
// integers as SQL gives them, made on the Reader thread and handed to the UI
// by value. The enums mirror SupCore/common/db/types.h: the core is C++20 and
// MSVC 2013 cannot read its header; tst_queries checks the values are equal.
//
// Plain C++11, no WinRT.

#include <stdint.h>

#include <string>
#include <vector>

namespace sup { namespace data {

enum class ChatKind { User = 0, Group = 1, Broadcast = 2, Newsletter = 3 };

enum class MsgType
{
    Text = 0, Image = 1, Video = 2, Audio = 3, Voice = 4, Document = 5, Sticker = 6,
    Location = 7, Contact = 8, Poll = 9, Other = 10
};

enum class MsgStatus { Error = 0, Pending = 1, ServerAck = 2, Delivered = 3, Read = 4, Played = 5 };

// messages.flags bits.
enum MsgFlag { kHidden = 1, kEdited = 2, kRevoked = 4, kGif = 8 };

struct ChatRow
{
    int64_t id = 0;
    std::string jid;
    ChatKind kind = ChatKind::User;
    std::string title;          // never empty: the number or the JID's user part at worst
    int64_t lastTs = 0;         // ms; 0: no activity yet (not listed)
    int unread = 0;             // -1: marked unread (Sup)
    bool pinned = false;
    bool archived = false;
    int64_t mutedUntil = 0;     // ms; -1: for ever
    bool hasLast = false;       // the last message is stored
    MsgType lastType = MsgType::Text;
    std::string lastText;
    bool lastFromMe = false;
    MsgStatus lastStatus = MsgStatus::Error;
    int lastFlags = 0;
    int lastDuration = 0;       // seconds (media.duration)
    std::string lastSender;     // a group's author of the last message; "" for ours and 1:1
    std::string avatarPath;     // the core's 64x64 picture file (UTF-8); "" none (yet)
    bool avatarKnown = false;   // asked already this install (a picture, or none): do not ask again
};

struct ContactRow
{
    int64_t id = 0;
    std::string jid;
    std::string name;
};

struct ChatsResult
{
    int64_t seq = 0;
    int64_t epoch = 0;
    bool full = false;          // every chat, not just those changed since a seq
    std::vector<ChatRow> rows;
    std::vector<int64_t> gone;  // hinted ids no longer in sup.db
};

struct ContactsResult
{
    int64_t epoch = 0;
    int64_t seq = 0;            // the latest contacts.seq
    bool changed = false;       // false: same epoch and seq as asked, rows not read
    std::vector<ContactRow> rows;
};

// "79001234567@s.whatsapp.net" -> "+79001234567"; other JIDs: the part before
// '@' (the core's display::phoneTitle).
std::string phoneTitle(const std::string &jid);

// The core's file (an avatar) under the app's LocalState as XAML reads it:
// "ms-appdata:///local/<path inside it>", percent-encoded; "" for a path
// outside it (the app could not open it) or none. Case-blind, either slash.
std::string localFileUri(const std::string &localFolder, const std::string &path);

}} // namespace sup::data
