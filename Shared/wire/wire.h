#pragma once

// Control-channel framing: Sup's wire format (sup/src/common/wire/wire.h, Sup
// spec §1), byte for byte.
//
//   [u32 length][u16 type][u32 reqId][fields...]    little-endian; length
//                                                   counts everything after it
//   fields: fixed-width integers; string = [u32 len][UTF-8]; list = [u32 n][items]
//
// On the N9 these frames run over a unix socket. Here they cross the C ABI of
// SupCore.dll (Shared/sup_core.h) inside one process, and later a pipe to the
// daemon - nothing in this file knows which. Compiled by both sides: MSVC 2013
// (the app, C++11, no WinRT: CompileAsWinRT=false) and llvm-mingw (the core,
// C++20). Malformed input throws wire::Error.
//
// Not a copy of Sup's file, because MSVC 2013 cannot compile that (C++23). The
// same format and API with only what the compiler forces (as EchoHelper's port):
//
//   Sup (C++23)                          here (C++11)
//   std::optional<Frame> next()          bool next(Frame *frame)
//   std::string_view                     pointer + length (Reader), std::string
//   inline constexpr / constexpr         const
//   namespace sup::wire                  namespace sup { namespace wire {
//   using runtime_error::runtime_error   a written-out constructor

#include <stddef.h>
#include <stdint.h>

#include <stdexcept>
#include <string>

namespace sup { namespace wire {

const uint32_t kMaxFrame = 1u << 20;   // a command is never near this; garbage is
const uint32_t kHeader = 6;            // type + reqId

// Sup's numbering, kept whole: the numbers are the wire contract. SupRT's own
// frames start at 0x100, outside Sup's range (spec §5.4).
enum class Type : uint16_t {
    // the handshake and the core's notifications
    Hello = 1,
    Reply = 2,
    State = 3,
    Changed = 4,
    Progress = 5,
    // UI -> core
    Login = 0x10,
    Logout,
    RequestPairingCode,
    SendText,
    MarkRead,
    SetActiveChat,
    SetForeground,
    DownloadMedia,
    FetchAvatar,
    Cancel,
    FetchHistory,
    Thumbnail,      // UI -> core
    ThumbData,      // core -> UI
    SendMedia,      // protocol 8
    React,          // protocol 9
    Presence,       // protocol 10, core -> UI
    EditMessage,    // protocol 12
    DeleteMessage,  // protocol 12
    FetchProfile,   // protocol 13
    Profile,        // protocol 13, core -> UI
    UpdateProfile,  // protocol 14

    // SupRT only: the phone's lifecycle and network, which on the N9 the
    // daemon watched itself.
    NetworkChanged = 0x100,
    Suspend,
    Resume,
    // Phase 0's on-device checks, kept as a diagnostic: the emulator and the
    // phone differ (the emulator refused 6.3 images the phone took).
    SelfTest,        // UI -> core
    SelfTestReport,  // core -> UI
    // What Sup's daemon showed itself (notify::Alert), for whoever shows it
    // here: supd as a toast while the app is away. core -> UI.
    Notify,
    // 1:1 calls (voip spec §3.3): commands UI -> core, then the call's
    // snapshot core -> UI (CallState, reqId 0) on every change.
    StartCall,
    AcceptCall,
    RejectCall,
    EndCall,
    SetCallMuted,
    SetCallVideo,
    AnswerVideoUpgrade,
    SetCallOrientation,
    CallState,
    // Groups (protocol 16), UI -> core, each answered by a Reply when
    // WhatsApp has answered; the group's rows follow by Changed.
    CreateGroup,
    GroupAction,
    // A place and a contact card (protocol 16), UI -> core; the message shows
    // by the socket's own echo, as one sent from the phone would.
    SendLocation,
    SendContact,
    // Our text status to our contacts (protocol 16), UI -> core.
    PostStatus,
    // The live tile (protocol 17, design 2026-11-12 §3), core -> UI: what to
    // put on it, drawn already.
    TileState,
    // What the phone is sending after a sign-in (protocol 18), core -> UI.
    SyncState,
    // "Delete call history" (protocol 19), UI -> core: the whole call log.
    ClearCalls,
    // A chat pinned, archived, muted, marked, deleted or cleared (protocol 20),
    // UI -> core, answered when the app state patch went out.
    ChatAction,
    // A message starred or not (protocol 21), UI -> core, answered when the
    // app state patch went out.
    StarMessage,
    // A contact's name edited (protocol 22), UI -> core, answered when the app
    // state patch went out.
    EditContact,
    // A download stopped (protocol 23), UI -> core, answered at once.
    CancelDownload,
};

struct Error : std::runtime_error {
    explicit Error(const char *what) : std::runtime_error(what) {}
};

class Writer {
public:
    Writer(Type type, uint32_t reqId);
    Writer &u8(uint8_t v);
    Writer &u16(uint16_t v);
    Writer &u32(uint32_t v);
    Writer &i64(int64_t v);
    Writer &str(const std::string &s);
    std::string finish();  // the frame, length patched in; leaves the Writer empty

private:
    std::string buf_;
};

// Reads fields off a frame body. It borrows the bytes, as Sup's string_view
// does: the body must outlive the Reader.
class Reader {
public:
    explicit Reader(const std::string &body) : p_(body.data()), n_(body.size()) {}
    Reader(const char *data, size_t n) : p_(data), n_(n) {}
    uint8_t u8();
    uint16_t u16();
    uint32_t u32();
    int64_t i64();
    std::string str();
    bool atEnd() const { return n_ == 0; }

private:
    const char *take(size_t n);
    const char *p_;
    size_t n_;
};

struct Frame {
    Frame() : type(Type(0)), reqId(0) {}
    Type type;
    uint32_t reqId;
    std::string body;
};

// Reassembles frames from a byte stream. In-process every post is one whole
// frame, but the pipe of a future daemon splits and merges them.
class FrameBuffer {
public:
    FrameBuffer() : off_(0) {}
    void append(const char *data, size_t n) { buf_.append(data, n); }
    // The next complete frame into *frame, or false until more bytes arrive.
    // Throws wire::Error on a length no frame can have.
    bool next(Frame *frame);

private:
    std::string buf_;
    size_t off_;
};

}} // namespace sup::wire
