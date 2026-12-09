#pragma once

// What baileys says about calls, turned into what SupRT shows and keeps (voip
// spec §3.2, §3.5): a wire::CallState snapshot to publish on every change and
// one call-log row when a call ends. Pure: no socket, no clock, no threads -
// Calls (calls.h) feeds it under its lock and acts on the Step it returns, so
// every rule here is host-tested (tst_calls).
//
// Why a book and not baileys' callInfo(): the log needs what baileys forgets -
// whether *we* declined or hung up (Rejected vs Missed, Cancelled vs
// Unavailable), when the call became Active - and the UI needs a snapshot for a
// late Hello. Ended calls stay known by id: a late CallStateChanged or a
// re-sent offer of a call that is over does nothing (no second row, no ring).
//
// Rules: an offer sent while Sup was closed (offline) and a group offer never
// ring, they are logged Missed. Nothing is ever rejected on its own: a linked
// device's reject declines the call on every device of the account (the
// user's phone too). So a second offer while a call is live, and every offer
// when calls are off (supd: a book that does not ring), is tracked silently -
// no snapshot, not live - and only logged when it ends. With calls off only
// CallUpdates come, so terminate / timeout / reject end a call as the engine's
// Ended would; a connection that goes without them ends every call
// (closeAll). An outgoing call's Ended can come before offerCall returns its
// id: onStarted then logs it at once and it is never live - and so can its
// Ringing (the callee's preaccept beat the id on a Lumia 930): onStarted then
// starts the call in that phase.
// An offer the engine did not take as a call (callable false: the offer-shaped
// notice of a call that ended or was answered elsewhere) is logged, never rung.
// An "accept" for an incoming call we did not accept is another device of ours
// answering it: it ends here, logged Answered (its length is not ours to know).

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "store/records.h"
#include "types/contact.h"
#include "voip/call.h"
#include "wire/protocol.h"

namespace sup::call {

struct Step {
    std::optional<wire::CallState> state;     // publish
    std::optional<store::CallRecord> record;  // write
};

// What the user did, as far as the log and the snapshot care.
enum class Local { Accept, Reject, End, Mute, Unmute, VideoOn, VideoOff };

class CallBook {
public:
    // ring: calls are on (the app takes their media); off, nothing is published.
    explicit CallBook(bool ring = true) : ring_(ring) {}
    // peerJid: callerPn as a PN-JID when present, else e.from. callable: the
    // call engine took this offer as a call (calls on); false logs it only.
    Step onUpdate(const wa::WACallEvent &e, const std::string &peerJid, int64_t nowMs, bool callable = true);
    Step onStarted(const std::string &callId, const std::string &peerJid, bool video, int64_t nowMs);
    Step onPhase(const std::string &callId, wa::voip::CallPhase phase, const std::string &reason, int64_t nowMs);
    Step onPeerMuted(const std::string &callId, bool muted);
    Step onVideo(const std::string &callId, const wa::voip::VideoState &v);
    Step onLocal(const std::string &callId, Local what);
    std::vector<wire::CallState> live() const;  // the ringing / talking call (not the silent ones)
    std::vector<Step> closeAll(const std::string &reason, int64_t nowMs);  // the connection is gone

private:
    struct Entry {
        wire::CallState state;
        int64_t ts = 0;  // the offer's date / our start, ms
        bool localAccept = false, localReject = false, localEnd = false;
        bool elsewhere = false;  // another device of ours answered it
        bool silent = false;  // never published: calls off, or a second call
    };
    Step end(std::map<std::string, Entry>::iterator it, const std::string &reason, int64_t nowMs);
    store::CallRecord missed(const wa::WACallEvent &e, const std::string &peerJid, int64_t nowMs);

    bool ring_;
    std::map<std::string, Entry> calls_;
    std::set<std::string> ended_;
    std::map<std::string, std::string> endedEarly_;  // Ended before onStarted knew the id: its reason
    std::map<std::string, wa::voip::CallPhase> earlyPhase_;  // a phase before onStarted knew the id
};

}  // namespace sup::call
