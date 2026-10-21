#pragma once

// Control messages on top of wire.h: one struct per frame type with
// encode()/decode(), Sup's (sup/src/common/wire/protocol.h) in field order and
// meaning. Only the frames SupRT's first version speaks (spec §5.4) are here;
// the rest of Sup's set is added with the feature that needs it, at Sup's
// number and with Sup's field order.
//
// MSVC 2013 forces the same changes as in wire.h: const instead of constexpr,
// std::string instead of std::string_view, nested namespaces long-hand.

#include <stdint.h>

#include <string>
#include <vector>

#include "wire/wire.h"

namespace sup { namespace wire {

// Sup's counter: the frames up to 0xFF are Sup's and mean what they mean there.
const uint32_t kProtocolVersion = 14;

// The sup.db schema the UI reads (spec §6: Sup's v9 tables as SupRT's v1).
// Hello carries it, so a core and a UI that disagree about the database never
// talk.
const uint32_t kSchemaVersion = 1;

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

std::string encode(uint32_t reqId, const Hello &m);
std::string encode(uint32_t reqId, const Reply &m);
std::string encode(uint32_t reqId, const State &m);
std::string encode(uint32_t reqId, const Changed &m);
std::string encode(uint32_t reqId, const Login &m);
std::string encode(uint32_t reqId, const Logout &m);
std::string encode(uint32_t reqId, const RequestPairingCode &m);
std::string encode(uint32_t reqId, const SendText &m);
std::string encode(uint32_t reqId, const MarkRead &m);
std::string encode(uint32_t reqId, const SetActiveChat &m);
std::string encode(uint32_t reqId, const SetForeground &m);
std::string encode(uint32_t reqId, const FetchHistory &m);
std::string encode(uint32_t reqId, const Presence &m);
std::string encode(uint32_t reqId, const NetworkChanged &m);
std::string encode(uint32_t reqId, const Suspend &m);
std::string encode(uint32_t reqId, const Resume &m);
std::string encode(uint32_t reqId, const SelfTest &m);
std::string encode(uint32_t reqId, const SelfTestReport &m);

// Each throws wire::Error on a truncated body or trailing bytes.
void decode(const std::string &body, Hello &m);
void decode(const std::string &body, Reply &m);
void decode(const std::string &body, State &m);
void decode(const std::string &body, Changed &m);
void decode(const std::string &body, RequestPairingCode &m);
void decode(const std::string &body, SendText &m);
void decode(const std::string &body, MarkRead &m);
void decode(const std::string &body, SetActiveChat &m);
void decode(const std::string &body, SetForeground &m);
void decode(const std::string &body, FetchHistory &m);
void decode(const std::string &body, Presence &m);
void decode(const std::string &body, NetworkChanged &m);
void decode(const std::string &body, SelfTestReport &m);

}} // namespace sup::wire
