#include "call/callbook.h"

namespace sup::call {

namespace {

bool startsWith(const std::string &s, const char *prefix) { return s.rfind(prefix, 0) == 0; }

// An outgoing call that never became Active, by baileys' end reason.
db::CallResult unanswered(const std::string &reason)
{
    if (reason == "rejected") return db::CallResult::Rejected;
    if (startsWith(reason, "relay_") || startsWith(reason, "media_") || startsWith(reason, "server:") ||
        reason == "send_failed")
        return db::CallResult::Failed;
    return db::CallResult::Unavailable;
}

}  // namespace

store::CallRecord CallBook::missed(const wa::WACallEvent &e, const std::string &peerJid, int64_t nowMs)
{
    ended_.insert(e.id);
    store::CallRecord r;
    r.waId = e.id;
    r.peerJid = peerJid;
    r.video = e.isVideo.value_or(false);
    r.group = e.isGroup.value_or(false);
    r.ts = e.dateMs ? e.dateMs : nowMs;
    r.result = db::CallResult::Missed;
    return r;
}

Step CallBook::onUpdate(const wa::WACallEvent &e, const std::string &peerJid, int64_t nowMs, bool callable)
{
    Step s;
    if (ended_.count(e.id)) return s;
    auto it = calls_.find(e.id);
    if (e.status == "offer") {
        if (it != calls_.end()) return s;  // re-sent
        if (e.offline || e.isGroup.value_or(false) || !callable) {
            s.record = missed(e, peerJid, nowMs);
            return s;
        }
        Entry en;
        en.silent = !ring_ || !live().empty();
        en.state.callId = e.id;
        en.state.jid = peerJid;
        en.state.incoming = true;
        en.state.video = e.isVideo.value_or(false);
        en.state.phase = wire::CallPhase::Ringing;
        en.ts = e.dateMs ? e.dateMs : nowMs;
        if (!en.silent) s.state = en.state;
        calls_.emplace(e.id, en);
        return s;
    }
    if (it == calls_.end()) return s;
    if (e.status == "terminate" || e.status == "timeout" || e.status == "reject") return end(it, e.status, nowMs);
    if (e.status == "accept" && it->second.state.incoming && !it->second.localAccept) {
        it->second.elsewhere = true;
        return end(it, "accepted_elsewhere", nowMs);
    }
    return s;
}

Step CallBook::onStarted(const std::string &callId, const std::string &peerJid, bool video, int64_t nowMs)
{
    auto early = endedEarly_.find(callId);
    Entry en;
    en.state.callId = callId;
    en.state.jid = peerJid;
    en.state.video = video;
    en.state.sendingVideo = video;
    en.state.phase = wire::CallPhase::Calling;
    en.ts = nowMs;
    if (early != endedEarly_.end()) {
        const std::string reason = early->second;
        endedEarly_.erase(early);
        ended_.erase(callId);
        return end(calls_.emplace(callId, en).first, reason, nowMs);
    }
    calls_[callId] = en;
    auto phase = earlyPhase_.find(callId);
    if (phase != earlyPhase_.end()) {
        const wa::voip::CallPhase p = phase->second;
        earlyPhase_.erase(phase);
        return onPhase(callId, p, std::string(), nowMs);
    }
    Step s;
    s.state = en.state;
    return s;
}

Step CallBook::onPhase(const std::string &callId, wa::voip::CallPhase phase, const std::string &reason,
                       int64_t nowMs)
{
    auto it = calls_.find(callId);
    if (it == calls_.end()) {
        // Ours, before offerCall returned the id (onStarted logs it), or a stray.
        if (phase == wa::voip::CallPhase::Ended && !ended_.count(callId)) {
            ended_.insert(callId);
            endedEarly_[callId] = reason;
            earlyPhase_.erase(callId);
        } else if (phase != wa::voip::CallPhase::Ended && !ended_.count(callId)) {
            earlyPhase_[callId] = phase;  // the furthest so far: the engine only advances
        }
        return Step();
    }
    if (phase == wa::voip::CallPhase::Ended) return end(it, reason, nowMs);
    wire::CallState &st = it->second.state;
    const bool silent = it->second.silent;
    switch (phase) {
    case wa::voip::CallPhase::Calling: st.phase = wire::CallPhase::Calling; break;
    case wa::voip::CallPhase::Ringing: st.phase = wire::CallPhase::Ringing; break;
    case wa::voip::CallPhase::Connecting: st.phase = wire::CallPhase::Connecting; break;
    default:
        st.phase = wire::CallPhase::Active;
        if (!st.startedAt) st.startedAt = nowMs;
        break;
    }
    Step s;
    if (!silent) s.state = st;
    return s;
}

Step CallBook::end(std::map<std::string, Entry>::iterator it, const std::string &reason, int64_t nowMs)
{
    Entry en = it->second;
    calls_.erase(it);
    ended_.insert(en.state.callId);
    en.state.phase = wire::CallPhase::Ended;
    en.state.reason = reason;

    store::CallRecord r;
    r.waId = en.state.callId;
    r.peerJid = en.state.jid;
    r.fromMe = !en.state.incoming;
    r.video = en.state.video;
    r.ts = en.ts;
    if (en.state.startedAt) {
        r.result = db::CallResult::Answered;
        r.duration = (nowMs - en.state.startedAt) / 1000;
    } else if (en.elsewhere) {
        r.result = db::CallResult::Answered;
    } else if (en.state.incoming) {
        r.result = en.localReject ? db::CallResult::Rejected : db::CallResult::Missed;
    } else {
        r.result = en.localEnd ? db::CallResult::Cancelled : unanswered(reason);
    }
    Step s;
    if (!en.silent) s.state = en.state;
    s.record = r;
    return s;
}

Step CallBook::onPeerMuted(const std::string &callId, bool muted)
{
    auto it = calls_.find(callId);
    if (it == calls_.end()) return Step();
    it->second.state.peerMuted = muted;
    Step s;
    if (!it->second.silent) s.state = it->second.state;
    return s;
}

Step CallBook::onVideo(const std::string &callId, const wa::voip::VideoState &v)
{
    auto it = calls_.find(callId);
    if (it == calls_.end()) return Step();
    wire::CallState &st = it->second.state;
    st.peerVideo = v.peerSending;
    st.upgradeRequested = v.upgradeRequested;
    st.peerOrientation = static_cast<uint8_t>(v.orientation & 3);
    Step s;
    if (!it->second.silent) s.state = st;
    return s;
}

Step CallBook::onLocal(const std::string &callId, Local what)
{
    auto it = calls_.find(callId);
    if (it == calls_.end()) return Step();
    Entry &en = it->second;
    switch (what) {
    case Local::Accept: en.localAccept = true; return Step();
    case Local::Reject: en.localReject = true; return Step();
    case Local::End: en.localEnd = true; return Step();
    case Local::Mute: en.state.muted = true; break;
    case Local::Unmute: en.state.muted = false; break;
    case Local::VideoOn: en.state.sendingVideo = true; break;
    case Local::VideoOff: en.state.sendingVideo = false; break;
    }
    Step s;
    if (!en.silent) s.state = en.state;
    return s;
}

std::vector<wire::CallState> CallBook::live() const
{
    std::vector<wire::CallState> out;
    for (const auto &kv : calls_)
        if (!kv.second.silent) out.push_back(kv.second.state);
    return out;
}

std::vector<Step> CallBook::closeAll(const std::string &reason, int64_t nowMs)
{
    std::vector<Step> out;
    while (!calls_.empty()) out.push_back(end(calls_.begin(), reason, nowMs));
    return out;
}

}  // namespace sup::call
