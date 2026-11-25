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
enum MsgFlag { kHidden = 1, kEdited = 2, kRevoked = 4, kGif = 8, kStarred = 16 };

// calls.result: how a 1:1 call ended (the call log, voip spec §3.5).
enum class CallResult { Missed = 0, Answered = 1, Rejected = 2, Cancelled = 3, Unavailable = 4, Failed = 5 };

// media.state: the core's download (or our upload's file) of a media message.
enum class MediaState { None = 0, Loading = 1, Done = 2, Failed = 3, Cancelled = 4 };  // 4: CancelDownload, kept (never fetched by itself again)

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
    // The chat's newest call when it is later than the last message: then
    // lastTs is the call's and lastFromMe says who called (WhatsApp lists a
    // call as the chat's latest event). A call is no message: chats.last_ts
    // does not follow it.
    bool lastIsCall = false;
    bool callVideo = false;
    CallResult callResult = CallResult::Missed;
};

// A message the search found (ChatSearchPage): its chat as the list names it.
struct FoundMessage
{
    int64_t msgId = 0;
    std::string jid;            // the chat's
    std::string chatTitle;      // as ChatRow.title
    ChatKind kind = ChatKind::User;
    int64_t ts = 0;             // ms
    std::string text;
    bool fromMe = false;
    std::string senderName;     // a group's author ("" ours; phoneTitle when unnamed)
};

// One status (Views/StatusGrid): a message of the status@broadcast chat.
struct StatusRow
{
    int64_t msgId = 0;
    std::string senderJid;      // "" ours
    std::string senderName;     // as the chat list names people
    int64_t ts = 0;             // ms
    MsgType type = MsgType::Text;
    std::string text;           // the text, or a photo's / video's caption
    std::string mediaPath;      // "" not here
    MediaState mediaState = MediaState::None;
};

struct ContactRow
{
    int64_t id = 0;
    std::string jid;
    std::string name;
};

// One message of a chat as sup.db has it (Sup's MsgRow, without the texts made
// for the screen: those are the UI's, in the language of the moment).
struct MessageRow
{
    int64_t id = 0;
    int64_t ts = 0;             // ms
    bool fromMe = false;
    MsgStatus status = MsgStatus::Error;  // a group's "read" only once all others read it (Sup)
    MsgType type = MsgType::Text;
    int flags = 0;              // MsgFlag
    std::string text;           // as stored: the text, a caption, a file's or place's or contact's name
    std::string senderJid;      // someone else's message in a group; "" otherwise
    std::string senderAvatar;   // their 64x64 picture file ("" none or not yet)
    bool senderAvatarKnown = false;  // asked already (a picture, or none)
    std::string senderName;     // their name or push name; "" -> phoneTitle(senderJid)
    bool hasMedia = false;      // a media row exists
    MediaState mediaState = MediaState::None;
    std::string mediaPath;      // the file, as the core wrote it (UTF-8); "" not here
    std::string mime;
    int width = 0;
    int height = 0;
    int duration = 0;           // seconds
    int64_t size = 0;           // bytes
    std::string waveform;       // voice: 0..100 levels, one per byte
    std::string reactions;      // grouped, most used first: "👍 2  ❤"; "" none
    bool hasQuote = false;      // a reply
    int64_t quotedId = 0;       // the quoted message when stored; 0 otherwise
    std::string album;          // a photo / video sent in an album: the album's id; "" none (M3's mosaic)
    bool quotedFromMe = false;
    std::string quotedText;
    std::string quotedSenderJid;
    std::string quotedSenderName;  // "" -> phoneTitle(quotedSenderJid), or ours/unknown
    // SupRT: a call of the chat (the calls table) among its messages, as
    // WhatsApp shows one: id -calls.id (never a message's), fromMe the caller,
    // duration its seconds (answered).
    bool call = false;
    bool callVideo = false;
    CallResult callResult = CallResult::Missed;
};

struct MessagesResult
{
    int64_t seq = 0;
    int64_t epoch = 0;
    int64_t chatId = 0;         // 0: no such chat
    ChatKind kind = ChatKind::User;
    bool reachedStart = false;  // nothing older is stored
    std::vector<MessageRow> rows;  // oldest first
};

// A local day of a chat with shown messages (the chat's day picker): its
// number (Data/chattime localDay), its first message and how many it has.
struct MessageDay
{
    int64_t day = 0;
    int64_t firstId = 0;
    int count = 0;
};

// What a chat page shows above its messages.
struct ChatHeader
{
    int64_t chatId = 0;         // 0: no such chat
    ChatKind kind = ChatKind::User;
    std::string title;          // as ChatRow.title
    std::string avatarPath;
    bool avatarKnown = false;
    std::vector<std::string> members;  // a group's, without us: names (or numbers) by name, at most 8
    bool member = true;         // false: a group whose known members lack us (we cannot write)
    int memberCount = 0;        // a group's, us too (the header's "N participants")
};

// The info pages (plan U4): a person, and a group with its members (Sup's groupInfo).
struct MemberRow
{
    std::string jid;
    std::string name;           // the address book's or the push name; "": not named (UI: phoneTitle)
    std::string bookName;       // the address book's alone
    std::string notify;         // the push name (2.16 showed "~name" for people not in the book)
    int role = 0;               // 0 member, 1 admin, 2 creator
    bool me = false;
    std::string avatarPath;     // their 64x64 picture file ("" none or not yet)
    bool avatarKnown = false;   // asked already (a picture, or none)
};

struct ContactInfo
{
    int64_t chatId = 0;         // 0: no chat with them
    std::string jid, name, notify, avatarPath;
    int64_t mutedUntil = 0;     // ms; -1: for ever
    bool hasMessages = false;
};

struct GroupInfo
{
    int64_t chatId = 0;         // 0: no such chat
    std::string jid, subject, avatarPath;
    int64_t mutedUntil = 0;
    std::vector<MemberRow> members;  // role desc, named first, by name (Sup)
    bool member = true;         // false: the known members lack us
};

// One photo, video, audio or voice note of a chat for its media tab and viewer
// (Sup's MediaRow without the texts made: those are the UI's).
struct MediaRow
{
    int64_t id = 0;
    int64_t ts = 0;             // ms
    MsgType type = MsgType::Image;
    bool fromMe = false;
    std::string senderJid;      // others' in groups; "" otherwise
    std::string senderName;     // COALESCE(name, notify); "" -> phoneTitle(senderJid)
    std::string path;           // the core's file once downloaded
    std::string caption;        // messages.text
    MediaState state = MediaState::None;
    int width = 0, height = 0, duration = 0;
    int64_t size = 0;
};

// One call of the call log, its peer named as the chat list names them.
struct CallRow
{
    int64_t id = 0;
    std::string jid;
    std::string title;          // as ChatRow.title
    std::string avatarPath;
    bool fromMe = false;
    bool video = false;
    int64_t ts = 0;             // ms: the offer
    int duration = 0;           // s, Answered only
    CallResult result = CallResult::Missed;
};

struct CallsResult
{
    int64_t epoch = 0;
    int64_t seq = 0;            // the latest calls.seq or contacts.seq (a name or a picture changed)
    bool changed = false;       // false: same epoch and seq as asked, rows not read
    std::vector<CallRow> rows;  // newest first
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
