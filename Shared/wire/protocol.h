#pragma once

// Control messages on top of wire.h: one struct per frame type with
// encode()/decode(), Sup's (sup/src/common/wire/protocol.h) in field order and
// meaning: the whole of Sup's protocol 14. Frames the first UI does not send
// (media, reactions, edits, profiles; spec §5.4) are here all the same - the
// core is Sup's, and Sup's tests cover them.
//
// MSVC 2013 forces the same changes as in wire.h: const instead of constexpr,
// std::string instead of std::string_view, nested namespaces long-hand.

#include <stdint.h>

#include <string>
#include <vector>

#include "wire/wire.h"

namespace sup { namespace wire {

// Sup's counter: the frames up to 0xFF are Sup's and mean what they mean there.
const uint32_t kProtocolVersion = 24;  // 15: SupRT's call frames; 16: groups; 17: the live tile; 18: SyncState; 19: ClearCalls; 20: ChatAction; 21: StarMessage; 22: EditContact; 23: CancelDownload; 24: GroupAction::Picture

// The sup.db schema the UI reads (spec §6: Sup's v9 tables as SupRT's v1).
// Hello carries it, so a core and a UI that disagree about the database never
// talk.
const uint32_t kSchemaVersion = 2;

// Connection state of the WhatsApp session, as the UI shows it.
enum class Conn : uint8_t {
    LoggedOut = 0,   // no session: login needed
    Connecting = 1,
    Pairing = 2,     // showing a QR / pairing code
    Open = 3,
    Offline = 4,     // no network, or waiting to reconnect
};

enum class ErrorCode : uint32_t {
    None = 0,
    NotImplemented = 1,
    BadRequest = 2,
    VersionMismatch = 3,
    NotConnected = 4,
    Failed = 5,
};

struct Hello {
    static const Type kType = Type::Hello;
    uint32_t protocol = kProtocolVersion;
    uint32_t schema = kSchemaVersion;  // the database schema version the UI reads
};

struct Reply {
    static const Type kType = Type::Reply;
    ErrorCode code = ErrorCode::None;
    std::string error;
    std::string value;  // protocol 16: what the command made (CreateGroup: the group's JID)
    bool ok() const { return code == ErrorCode::None; }
};

struct State {
    static const Type kType = Type::State;
    Conn conn = Conn::LoggedOut;
    std::string me;           // our JID; empty until paired
    std::string qr;
    std::string pairingCode;
    std::string error;
};

// "Rows up to seq are committed; these chats were touched" - a hint, the UI
// catches up by seq.
struct Changed {
    static const Type kType = Type::Changed;
    int64_t seq = 0;
    std::vector<int64_t> chats;
};

// Commands without fields.
struct Login {
    static const Type kType = Type::Login;
};
struct Logout {
    static const Type kType = Type::Logout;
};

struct RequestPairingCode {
    static const Type kType = Type::RequestPairingCode;
    std::string phone;  // with country code; non-digits are ignored
};

struct SendText {
    static const Type kType = Type::SendText;
    std::string jid;
    std::string text;
    int64_t quotedMsgId = 0;  // a reply to this message (sup.db id); 0: none
};

// A local file to send (shown at once as pending with the file, uploaded on the
// media lane with Progress). type: db::MsgType Image, Video, Audio, Document or
// Sticker (a WebP).
struct SendMedia {
    static const Type kType = Type::SendMedia;
    std::string jid;
    std::string path;
    int32_t type = 0;
    std::string caption;
};

// Our reaction to a message ("" removes it).
struct React {
    static const Type kType = Type::React;
    int64_t msgId = 0;
    std::string emoji;
};

// A new text for one of our messages (WhatsApp takes edits for 15 minutes).
struct EditMessage {
    static const Type kType = Type::EditMessage;
    int64_t msgId = 0;
    std::string text;
};

// A message gone: for everyone (ours: revoked for the chat) or only here (and
// on our other devices, through app state).
struct DeleteMessage {
    static const Type kType = Type::DeleteMessage;
    int64_t msgId = 0;
    bool forEveryone = false;
};

// Everything in the chat is read: clears its unread count, sends read receipts.
struct MarkRead {
    static const Type kType = Type::MarkRead;
    std::string jid;
};

// The chat on screen ("" = none): no notifications for it while the UI is in front.
struct SetActiveChat {
    static const Type kType = Type::SetActiveChat;
    std::string jid;
};

// The UI is (not) in the foreground: presence "available" / "unavailable".
struct SetForeground {
    static const Type kType = Type::SetForeground;
    bool on = false;
};

// Older messages of a chat from the phone (WhatsApp Web's on-demand history).
struct FetchHistory {
    static const Type kType = Type::FetchHistory;
    std::string jid;
};

// Download a media message (sup.db message id) into the media folder; the
// bubble follows media.state.
struct DownloadMedia {
    static const Type kType = Type::DownloadMedia;
    int64_t msgId = 0;
};

// A media message's preview, never stored: the core answers with ThumbData
// (the embedded JPEG, or one made from a temporary download).
struct Thumbnail {
    static const Type kType = Type::Thumbnail;
    int64_t msgId = 0;
};

// The preview for msgId; empty bytes = none to be had.
struct ThumbData {
    static const Type kType = Type::ThumbData;
    int64_t msgId = 0;
    std::string jpeg;
};

// A download or an upload under way (msgId): bytes done of total (0 =
// unknown); done < 0: it stopped (an upload waiting for the connection).
struct Progress {
    static const Type kType = Type::Progress;
    int64_t msgId = 0;
    int64_t done = 0;
    int64_t total = 0;
};

// The profile picture of a person or group, once per session.
struct FetchAvatar {
    static const Type kType = Type::FetchAvatar;
    std::string jid;
};

// A chat's info page: its full-size picture and about text -> Profile (once
// with what is kept, again when fetched).
struct FetchProfile {
    static const Type kType = Type::FetchProfile;
    std::string jid;
};

// photo: a local file ("" none known); about: a person's status or a group's
// description; since: when it was set (a group: created), unix seconds, 0
// unknown; name: ours only, the name we show others (push name).
struct Profile {
    static const Type kType = Type::Profile;
    std::string jid;
    std::string photo;
    std::string about;
    int64_t since = 0;
    std::string name;
};

// Our own profile changed: then Profile for our jid again (failed: as it was).
struct UpdateProfile {
    static const Type kType = Type::UpdateProfile;
    enum Field : uint8_t { Name = 0, About = 1, Photo = 2, RemovePhoto = 3 };
    uint8_t field = Name;
    std::string value;  // the text, or the picture's file
};

// Someone's presence in the watched chat (SetActiveChat).
struct Presence {
    static const Type kType = Type::Presence;
    std::string jid;
    std::string participant;
    std::string state;     // available | unavailable | composing | recording
    int64_t lastSeen = 0;  // unix seconds; 0 = unknown or hidden
    int32_t online = -1;   // a group's members online, when the server says
};

// ---- SupRT only (0x100 and up) ---------------------------------------------

// The phone's network went up or down (NetworkInformation): the core
// reconnects at once on up instead of waiting out its backoff.
struct NetworkChanged {
    static const Type kType = Type::NetworkChanged;
    bool up = false;
};
// The app is being suspended: close the socket cleanly, flush the writer.
struct Suspend {
    static const Type kType = Type::Suspend;
};
// The app is back: reconnect now.
struct Resume {
    static const Type kType = Type::Resume;
};
// Run the core's self-test. Answered by a Reply at once, then by one
// SelfTestReport with the same reqId when the checks are done (the network
// check may take seconds).
struct SelfTest {
    static const Type kType = Type::SelfTest;
};
// One line per check: "<name> ok <detail>" or "<name> FAIL <detail>".
struct SelfTestReport {
    static const Type kType = Type::SelfTestReport;
    std::string text;
};

// A notification about a chat (Sup's notify::Alert), sent only when it should
// show (notify::shouldShow: not the chat on screen while the UI is in front),
// or to take it back (clear: the chat was read). reqId 0.
struct Notify {
    static const Type kType = Type::Notify;
    std::string jid;
    std::string title;   // the chat's name
    std::string body;    // the latest message; "Sender: text" in groups
    int64_t unread = 0;
    bool clear = false;
};

// ---- 1:1 calls (voip spec §3.3). One call at a time: StartCall's call id
// arrives in the first CallState of an outgoing call.
enum class CallPhase : uint8_t { Calling = 0, Ringing = 1, Connecting = 2, Active = 3, Ended = 4 };

struct StartCall {
    static const Type kType = Type::StartCall;
    std::string jid;
    bool video = false;
};
struct AcceptCall {
    static const Type kType = Type::AcceptCall;
    std::string callId;
};
struct RejectCall {
    static const Type kType = Type::RejectCall;
    std::string callId;
};
struct EndCall {
    static const Type kType = Type::EndCall;
    std::string callId;
};
struct SetCallMuted {
    static const Type kType = Type::SetCallMuted;
    std::string callId;
    bool muted = false;
};
struct SetCallVideo {  // ours on / off; on in an audio call asks the peer to make it video
    static const Type kType = Type::SetCallVideo;
    std::string callId;
    bool on = false;
};
struct AnswerVideoUpgrade {  // to the peer's request (CallState::upgradeRequested)
    static const Type kType = Type::AnswerVideoUpgrade;
    std::string callId;
    bool accept = false;
};
struct SetCallOrientation {
    static const Type kType = Type::SetCallOrientation;
    std::string callId;
    uint8_t quarterTurns = 0;  // 0..3
};
// The whole call as the core sees it: the UI keeps no deltas.
struct CallState {
    static const Type kType = Type::CallState;
    std::string callId, jid;
    bool incoming = false, video = false;
    CallPhase phase = CallPhase::Calling;
    std::string reason;  // baileys' end reason, Ended only (hangup, rejected, relay_timeout, server:<code>, ...)
    bool muted = false, peerMuted = false, sendingVideo = false, peerVideo = false, upgradeRequested = false;
    uint8_t peerOrientation = 0;  // 0..3
    int64_t startedAt = 0;        // ms since the epoch when Active, else 0
};

// ---- Groups (protocol 16). A new group: its subject and members (JIDs, us
// not among them). Reply when created; the chat comes by Changed.
struct CreateGroup {
    static const Type kType = Type::CreateGroup;
    std::string subject;
    std::vector<std::string> participants;
};
// One change of a group we are in; Reply with WhatsApp's answer.
struct GroupAction {
    static const Type kType = Type::GroupAction;
    enum Action : uint8_t { Subject = 0, Description = 1, Add = 2, Remove = 3, Promote = 4, Demote = 5, Leave = 6,
                            Picture = 7 };  // protocol 24: a new group's icon at its making
    std::string jid;
    uint8_t action = Subject;
    std::string value;                      // Subject, Description ("" removes it); Picture: a JPEG's path
    std::vector<std::string> participants;  // Add .. Demote
};

// A place: degrees x 1e7 (the wire has no floats), its name and address ("" none).
struct SendLocation {
    static const Type kType = Type::SendLocation;
    std::string jid;
    int64_t latE7 = 0, lonE7 = 0;
    std::string name, address;
};
// A contact card: the name shown and the vCard 3.0 it is.
struct SendContact {
    static const Type kType = Type::SendContact;
    std::string jid;
    std::string name, vcard;
};

// A text status, seen by the people in our sup.db contacts; Reply when sent.
struct PostStatus {
    static const Type kType = Type::PostStatus;
    std::string text;
};

// The live tile (protocol 17), reqId 0, again after Hello: the core's pictures
// (files under its data folder, scale 240). No chats: nothing unread, the tile
// goes back to its logo.
struct TileState {
    static const Type kType = Type::TileState;
    int64_t unread;
    std::string mediumTile;          // the counter on the medium tile
    std::string smallTile;           // and on the small one ("small" is a macro of rpcndr.h)
    std::vector<std::string> chats;  // newest first, one card each
    std::vector<std::string> wide;   // their wide pictures
    TileState() : unread(0) {}
};

// The phone's history after a sign-in (protocol 18), reqId 0, again after
// Hello: which part its last chunk carried and how far the messages are
// (baileys' syncType and progress), then done - the recent history is in
// (100 %) or the phone stopped sending (120 s: baileys' "paused"). A session
// with no history to send never says done: the UI also ends on quiet.
enum class SyncStage : uint8_t { None = 0, Chats = 1, Contacts = 2, Messages = 3, Statuses = 4 };

// Deletes the call log (protocol 19; 2.16's "delete call history"): every
// call, on this device only. No fields; the lists follow by Changed.
struct ClearCalls {
    static const Type kType = Type::ClearCalls;
};

// A chat's own state, changed through app state as WhatsApp Web does it
// (protocol 20). Reply when the patch went out - Failed offline, and then
// nothing changes here; the chat follows by Changed.
struct ChatAction {
    static const Type kType = Type::ChatAction;
    enum Action : uint8_t { Pin = 0, Unpin = 1, Archive = 2, Unarchive = 3, Mute = 4,
                            MarkUnread = 5, MarkRead = 6, Delete = 7, Clear = 8 };
    std::string jid;
    uint8_t action = Pin;
    int64_t value = 0;  // Mute: until, ms since the epoch; 0 unmutes, -1 always
};

// A message starred or not, through app state as WhatsApp Web does it
// (protocol 21). Reply when the patch went out - Failed offline, and then
// nothing changes here; the message follows by Changed.
struct StarMessage {
    static const Type kType = Type::StarMessage;
    int64_t msgId = 0;  // messages.id
    bool on = true;
};

// A contact's name as WhatsApp keeps it in our account (its "contact" app
// state action, which WhatsApp Web's "edit contact" sends; protocol 22). The
// phone's address book is not touched. Reply when the patch went out - Failed
// offline; the new name follows by Changed.
struct EditContact {
    static const Type kType = Type::EditContact;
    std::string jid;
    std::string firstName;  // UTF-8
    std::string fullName;
};

// A download stopped by the person (protocol 23, the bubble's "cancel"): the
// core gives it up and the message's media.state becomes Cancelled, which
// nothing fetches again by itself (a download asked for later still runs).
// Reply at once; the state follows by Changed. A download already done stays.
struct CancelDownload {
    static const Type kType = Type::CancelDownload;
    int64_t msgId = 0;  // messages.id
};

struct SyncState {
    static const Type kType = Type::SyncState;
    SyncStage stage;
    uint8_t percent;  // the messages' 0..100; kNoPercent unknown
    bool done;
    static const uint8_t kNoPercent = 255;
    SyncState() : stage(SyncStage::None), percent(kNoPercent), done(false) {}
};

std::string encode(uint32_t reqId, const Hello &m);
std::string encode(uint32_t reqId, const Reply &m);
std::string encode(uint32_t reqId, const State &m);
std::string encode(uint32_t reqId, const Changed &m);
std::string encode(uint32_t reqId, const Login &m);
std::string encode(uint32_t reqId, const Logout &m);
std::string encode(uint32_t reqId, const RequestPairingCode &m);
std::string encode(uint32_t reqId, const SendText &m);
std::string encode(uint32_t reqId, const SendMedia &m);
std::string encode(uint32_t reqId, const React &m);
std::string encode(uint32_t reqId, const EditMessage &m);
std::string encode(uint32_t reqId, const DeleteMessage &m);
std::string encode(uint32_t reqId, const MarkRead &m);
std::string encode(uint32_t reqId, const SetActiveChat &m);
std::string encode(uint32_t reqId, const SetForeground &m);
std::string encode(uint32_t reqId, const FetchHistory &m);
std::string encode(uint32_t reqId, const DownloadMedia &m);
std::string encode(uint32_t reqId, const Thumbnail &m);
std::string encode(uint32_t reqId, const ThumbData &m);
std::string encode(uint32_t reqId, const Progress &m);
std::string encode(uint32_t reqId, const FetchAvatar &m);
std::string encode(uint32_t reqId, const FetchProfile &m);
std::string encode(uint32_t reqId, const Profile &m);
std::string encode(uint32_t reqId, const UpdateProfile &m);
std::string encode(uint32_t reqId, const Presence &m);
std::string encode(uint32_t reqId, const NetworkChanged &m);
std::string encode(uint32_t reqId, const Suspend &m);
std::string encode(uint32_t reqId, const Resume &m);
std::string encode(uint32_t reqId, const SelfTest &m);
std::string encode(uint32_t reqId, const SelfTestReport &m);
std::string encode(uint32_t reqId, const Notify &m);
std::string encode(uint32_t reqId, const StartCall &m);
std::string encode(uint32_t reqId, const AcceptCall &m);
std::string encode(uint32_t reqId, const RejectCall &m);
std::string encode(uint32_t reqId, const EndCall &m);
std::string encode(uint32_t reqId, const SetCallMuted &m);
std::string encode(uint32_t reqId, const SetCallVideo &m);
std::string encode(uint32_t reqId, const AnswerVideoUpgrade &m);
std::string encode(uint32_t reqId, const SetCallOrientation &m);
std::string encode(uint32_t reqId, const CallState &m);
std::string encode(uint32_t reqId, const CreateGroup &m);
std::string encode(uint32_t reqId, const GroupAction &m);
std::string encode(uint32_t reqId, const SendLocation &m);
std::string encode(uint32_t reqId, const SendContact &m);
std::string encode(uint32_t reqId, const PostStatus &m);
std::string encode(uint32_t reqId, const TileState &m);
std::string encode(uint32_t reqId, const SyncState &m);
std::string encode(uint32_t reqId, const ClearCalls &m);
std::string encode(uint32_t reqId, const ChatAction &m);
std::string encode(uint32_t reqId, const StarMessage &m);
std::string encode(uint32_t reqId, const EditContact &m);
std::string encode(uint32_t reqId, const CancelDownload &m);

// Each throws wire::Error on a truncated body or trailing bytes.
void decode(const std::string &body, Hello &m);
void decode(const std::string &body, Reply &m);
void decode(const std::string &body, State &m);
void decode(const std::string &body, Changed &m);
void decode(const std::string &body, RequestPairingCode &m);
void decode(const std::string &body, SendText &m);
void decode(const std::string &body, SendMedia &m);
void decode(const std::string &body, React &m);
void decode(const std::string &body, EditMessage &m);
void decode(const std::string &body, DeleteMessage &m);
void decode(const std::string &body, MarkRead &m);
void decode(const std::string &body, SetActiveChat &m);
void decode(const std::string &body, SetForeground &m);
void decode(const std::string &body, FetchHistory &m);
void decode(const std::string &body, DownloadMedia &m);
void decode(const std::string &body, Thumbnail &m);
void decode(const std::string &body, ThumbData &m);
void decode(const std::string &body, Progress &m);
void decode(const std::string &body, FetchAvatar &m);
void decode(const std::string &body, FetchProfile &m);
void decode(const std::string &body, Profile &m);
void decode(const std::string &body, UpdateProfile &m);
void decode(const std::string &body, Presence &m);
void decode(const std::string &body, NetworkChanged &m);
void decode(const std::string &body, SelfTestReport &m);
void decode(const std::string &body, Notify &m);
void decode(const std::string &body, StartCall &m);
void decode(const std::string &body, AcceptCall &m);
void decode(const std::string &body, RejectCall &m);
void decode(const std::string &body, EndCall &m);
void decode(const std::string &body, SetCallMuted &m);
void decode(const std::string &body, SetCallVideo &m);
void decode(const std::string &body, AnswerVideoUpgrade &m);
void decode(const std::string &body, SetCallOrientation &m);
void decode(const std::string &body, CallState &m);
void decode(const std::string &body, CreateGroup &m);
void decode(const std::string &body, GroupAction &m);
void decode(const std::string &body, SendLocation &m);
void decode(const std::string &body, SendContact &m);
void decode(const std::string &body, PostStatus &m);
void decode(const std::string &body, TileState &m);
void decode(const std::string &body, SyncState &m);
void decode(const std::string &body, ClearCalls &m);
void decode(const std::string &body, ChatAction &m);
void decode(const std::string &body, StarMessage &m);
void decode(const std::string &body, EditContact &m);
void decode(const std::string &body, CancelDownload &m);

}} // namespace sup::wire
