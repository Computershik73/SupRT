#pragma once

// 1:1 calls in the core (voip spec §3.2): baileys' call events in, the call's
// snapshot (wire::CallState), its call-log row and its media out; the UI's
// call commands in. SupRT's own module - Sup for MeeGo had no calls, so there
// is nothing to keep a diff readable against.
//
// Threads. Events arrive on baileys' worker, commands on the dispatch thread,
// media on the app's audio / camera threads and baileys' media thread. The
// CallBook (callbook.h: every rule) sits under one lock; what it returns is
// acted on outside it: snapshots through hooks.state (any thread), rows
// through the writer, socket calls on the lane - offerCall blocks on USync and
// pre-keys, and the dispatch thread must not wait. endAll() is the exception:
// Suspend and Logout end calls right there, before the socket goes, so the peer
// sees the end rather than a call that just stops.
//
// Calls are on only when the host gave a media callback (hooks.media): supd
// gives none, and then baileys handles <call> as Baileys does - CallUpdates
// only, which still feed the call log (missed calls while the app is away) -
// and nothing is published: a UI on supd's pipe could not answer a call.
// Nothing is rejected on its own (callbook.h says why).
//
// The media of a call is wired when the book first knows the call (an offer, or
// offerCall's id): the app's captured audio goes into a short ring the call's
// source reads; what baileys plays and shows goes straight to hooks.media.

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "call/callbook.h"
#include "call/mediabridge.h"
#include "wire/protocol.h"

namespace wa::auth {
struct Config;
}
namespace wa::socket {
class CallsSocket;
}
namespace wa {
struct CallUpdate;
}
namespace sup::ops {
class Lane;
}
namespace sup::store {
class Writer;
}

namespace sup::call {

class Calls {
public:
    using Socket = wa::socket::CallsSocket;
    using ReplyFn = std::function<void(const wire::Reply &)>;
    struct Hooks {
        std::function<void(wire::CallState)> state;  // any thread
        MediaFn media;                                // empty: calls off (supd)
    };

    Calls(store::Writer &writer, ops::Lane &lane, std::function<std::shared_ptr<Socket>()> socket, Hooks hooks);

    void configure(wa::auth::Config &cfg);  // calls.enabled = bool(hooks.media)
    void attach(Socket &sock);              // the call events below, from this socket

    // The events (baileys' worker; public so the host tests feed them).
    void onCallUpdate(const wa::CallUpdate &u);
    void onStateChanged(const wa::voip::CallStateChanged &s);
    void onPeerMuted(const wa::voip::CallPeerMuted &m);
    void onVideoState(const wa::voip::CallVideoState &v);
    void onKeyframeRequest(const wa::voip::CallKeyframeRequest &k);
    void onClose();  // the connection is gone: every call ends (session thread)

    // Commands (dispatch thread): the work and the reply happen on the lane.
    // No socket: NotConnected; a baileys refusal (WaError): Failed with its text.
    void start(const wire::StartCall &m, ReplyFn reply);
    void act(const wire::Frame &f, ReplyFn reply);  // the other call command frames

    // Any thread, never blocks: the app's media (sup_core_media_post).
    void postMedia(unsigned kind, const std::string &callId, const uint8_t *data, size_t len, unsigned arg);
    std::vector<wire::CallState> live() const;  // any thread
    void endAll();                              // Suspend / Logout: hang up every live call, here and now

private:
    void apply(const Step &s, const std::string &callId);
    void wireMedia(const std::string &callId);
    void forget(const std::string &callId);
    std::string peerOf(const wa::WACallEvent &e) const;
    void run(const std::string &callId, ReplyFn reply, std::function<void(Socket &)> fn);

    store::Writer &writer_;
    ops::Lane &lane_;
    std::function<std::shared_ptr<Socket>()> socket_;
    Hooks hooks_;
    Socket *attached_ = nullptr;  // for LID -> PN; the socket outlives its handlers

    mutable std::mutex m_;
    CallBook book_;
    std::map<std::string, std::string> from_;                     // call id -> the CallUpdate's from (rejectCall)
    std::map<std::string, std::shared_ptr<AudioRing>> rings_;     // call id -> the app's captured audio
};

}  // namespace sup::call
