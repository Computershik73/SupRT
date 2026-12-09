#include "call/calls.h"

#include <chrono>
#include <span>

#include "binary/jid.h"
#include "config.h"
#include "log/log.h"
#include "ops/lane.h"
#include "socket/make_socket.h"
#include "store/writer.h"
#include "sup_core.h"
#include "types/events.h"
#include "wa_error.h"

namespace sup::call {

namespace {

int64_t nowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

wire::Reply failure(wire::ErrorCode code, const std::string &text)
{
    wire::Reply r;
    r.code = code;
    r.error = text;
    return r;
}

}  // namespace

Calls::Calls(store::Writer &writer, ops::Lane &lane, std::function<std::shared_ptr<Socket>()> socket, Hooks hooks)
    : writer_(writer), lane_(lane), socket_(std::move(socket)), hooks_(std::move(hooks)),
      book_(static_cast<bool>(hooks_.media))
{
}

void Calls::configure(wa::auth::Config &cfg)
{
    cfg.calls.enabled = static_cast<bool>(hooks_.media);
}

void Calls::attach(Socket &sock)
{
    {
        std::lock_guard<std::mutex> lk(m_);
        attached_ = &sock;
    }
    sock.ev.on<wa::CallUpdate>([this](const wa::CallUpdate &u) { onCallUpdate(u); });
    sock.ev.on<wa::voip::CallStateChanged>([this](const wa::voip::CallStateChanged &s) { onStateChanged(s); });
    sock.ev.on<wa::voip::CallPeerMuted>([this](const wa::voip::CallPeerMuted &m) { onPeerMuted(m); });
    sock.ev.on<wa::voip::CallVideoState>([this](const wa::voip::CallVideoState &v) { onVideoState(v); });
    sock.ev.on<wa::voip::CallKeyframeRequest>(
        [this](const wa::voip::CallKeyframeRequest &k) { onKeyframeRequest(k); });
}

// The caller as the chats know them: its number when the offer or the LID
// mapping has it, else its LID; no device part either way.
std::string Calls::peerOf(const wa::WACallEvent &e) const
{
    if (e.callerPn && !e.callerPn->empty()) {
        const std::string &pn = *e.callerPn;
        return wa::binary::jidNormalizedUser(pn.find('@') == std::string::npos ? pn + "@s.whatsapp.net" : pn);
    }
    std::string from = wa::binary::jidNormalizedUser(e.from);
    if (attached_) {
        if (std::optional<std::string> pn = attached_->signalRepository().lidMapping().getPNForLID(from))
            return wa::binary::jidNormalizedUser(*pn);
    }
    return from;
}

void Calls::onCallUpdate(const wa::CallUpdate &u)
{
    for (const wa::WACallEvent &e : u.calls) {
        SUP_LOG("call") << "update" << e.id.c_str() << e.status.c_str() << "from" << e.from.c_str()
                        << (e.offline ? "offline" : "");
        // The engine sees a <call> before its CallUpdate goes out, and refuses
        // the offer-shaped notice of a call that ended or was answered
        // elsewhere: what it does not know (callInfo throws) is not ringing.
        bool callable = true;
        if (hooks_.media && e.status == "offer" && !e.offline && attached_) {
            try {
                (void)attached_->callInfo(e.id);
            } catch (const std::exception &) {
                callable = false;
            }
        }
        Step s;
        {
            std::lock_guard<std::mutex> lk(m_);
            s = book_.onUpdate(e, peerOf(e), nowMs(), callable);
            if (s.state && e.status == "offer") from_[e.id] = e.from;  // a new ringing call
        }
        if (s.state && e.status == "offer") wireMedia(e.id);
        apply(s, e.id);
    }
}

void Calls::onStateChanged(const wa::voip::CallStateChanged &c)
{
    Step s;
    {
        std::lock_guard<std::mutex> lk(m_);
        s = book_.onPhase(c.callId, c.phase, c.reason, nowMs());
    }
    SUP_LOG("call") << "phase" << c.callId.c_str() << static_cast<int>(c.phase) << c.reason.c_str();
    apply(s, c.callId);
}

void Calls::onPeerMuted(const wa::voip::CallPeerMuted &m)
{
    Step s;
    {
        std::lock_guard<std::mutex> lk(m_);
        s = book_.onPeerMuted(m.callId, m.muted);
    }
    apply(s, m.callId);
}

void Calls::onVideoState(const wa::voip::CallVideoState &v)
{
    Step s;
    {
        std::lock_guard<std::mutex> lk(m_);
        s = book_.onVideo(v.callId, v.state);
    }
    apply(s, v.callId);
}

void Calls::onKeyframeRequest(const wa::voip::CallKeyframeRequest &k)
{
    {
        std::lock_guard<std::mutex> lk(m_);
        if (!rings_.count(k.callId)) return;
    }
    if (hooks_.media) hooks_.media(SUP_MEDIA_KEYFRAME, k.callId, nullptr, 0, 0);
}

void Calls::onClose()
{
    std::vector<Step> steps;
    {
        std::lock_guard<std::mutex> lk(m_);
        steps = book_.closeAll("connection_closed", nowMs());
    }
    for (const Step &s : steps) apply(s, s.record ? s.record->waId : std::string());
}

// Publishes the snapshot, writes the row, and forgets an ended call.
void Calls::apply(const Step &s, const std::string &callId)
{
    if (s.record) {
        store::CallRecord r = *s.record;
        writer_.post([r](store::Txn &t) { store::recordCall(t, r); });
    }
    if (s.record) forget(callId);  // a row is written once, when the call is over
    if (s.state && hooks_.state) hooks_.state(*s.state);
}

void Calls::forget(const std::string &callId)
{
    std::lock_guard<std::mutex> lk(m_);
    from_.erase(callId);
    rings_.erase(callId);
}

void Calls::wireMedia(const std::string &callId)
{
    if (!hooks_.media) return;
    auto ring = std::make_shared<AudioRing>();
    {
        std::lock_guard<std::mutex> lk(m_);
        rings_[callId] = ring;
    }
    if (std::shared_ptr<Socket> sock = socket_()) {
        try {
            sock->setCallAudio(callId, ringSource(ring), callbackSink(callId, hooks_.media));
            sock->setCallVideoSink(callId, callbackVideoSink(callId, hooks_.media));
        } catch (const std::exception &ex) {
            SUP_WARN("call") << "media" << callId.c_str() << ex.what();
        }
    }
}

void Calls::run(const std::string &callId, ReplyFn reply, std::function<void(Socket &)> fn)
{
    lane_.post([this, callId, reply, fn] {
        std::shared_ptr<Socket> sock = socket_();
        if (!sock) {
            reply(failure(wire::ErrorCode::NotConnected, "not connected"));
            return;
        }
        try {
            fn(*sock);
            reply(wire::Reply());
        } catch (const std::exception &ex) {
            SUP_WARN("call") << callId.c_str() << ex.what();
            reply(failure(wire::ErrorCode::Failed, ex.what()));
        }
    });
}

void Calls::start(const wire::StartCall &m, ReplyFn reply)
{
    lane_.post([this, m, reply] {
        std::shared_ptr<Socket> sock = socket_();
        if (!sock) {
            reply(failure(wire::ErrorCode::NotConnected, "not connected"));
            return;
        }
        std::string id;
        try {
            wa::socket::OfferCallOptions o;
            o.video = m.video;
            id = sock->offerCall(m.jid, o);
        } catch (const std::exception &ex) {
            SUP_WARN("call") << "offer" << ex.what();
            reply(failure(wire::ErrorCode::Failed, ex.what()));
            return;
        }
        Step s;
        {
            std::lock_guard<std::mutex> lk(m_);
            s = book_.onStarted(id, wa::binary::jidNormalizedUser(m.jid), m.video, nowMs());
        }
        wireMedia(id);
        reply(wire::Reply());
        apply(s, id);
    });
}

void Calls::act(const wire::Frame &f, ReplyFn reply)
{
    // The book learns what we did before baileys reports its outcome: a reject
    // or a hang-up must be ours when the Ended that follows is classified.
    auto local = [this](const std::string &id, Local what) {
        Step s;
        {
            std::lock_guard<std::mutex> lk(m_);
            s = book_.onLocal(id, what);
        }
        apply(s, id);
    };
    switch (f.type) {
    case wire::Type::AcceptCall: {
        wire::AcceptCall m;
        wire::decode(f.body, m);
        run(m.callId, reply, [m, local](Socket &s) {
            local(m.callId, Local::Accept);  // first: an echo of our accept is not "elsewhere"
            s.acceptCall(m.callId);
        });
        break;
    }
    case wire::Type::RejectCall: {
        wire::RejectCall m;
        wire::decode(f.body, m);
        run(m.callId, reply, [this, m, local](Socket &s) {
            std::string from;
            {
                std::lock_guard<std::mutex> lk(m_);
                auto it = from_.find(m.callId);
                if (it != from_.end()) from = it->second;
            }
            local(m.callId, Local::Reject);
            s.rejectCall(m.callId, from);
        });
        break;
    }
    case wire::Type::EndCall: {
        wire::EndCall m;
        wire::decode(f.body, m);
        run(m.callId, reply, [m, local](Socket &s) {
            local(m.callId, Local::End);
            s.terminateCall(m.callId);
        });
        break;
    }
    case wire::Type::SetCallMuted: {
        wire::SetCallMuted m;
        wire::decode(f.body, m);
        run(m.callId, reply, [m, local](Socket &s) {
            s.setCallMuted(m.callId, m.muted);
            local(m.callId, m.muted ? Local::Mute : Local::Unmute);
        });
        break;
    }
    case wire::Type::SetCallVideo: {
        wire::SetCallVideo m;
        wire::decode(f.body, m);
        run(m.callId, reply, [m, local](Socket &s) {
            if (m.on) s.startCallVideo(m.callId);
            else s.stopCallVideo(m.callId);
            local(m.callId, m.on ? Local::VideoOn : Local::VideoOff);
        });
        break;
    }
    case wire::Type::AnswerVideoUpgrade: {
        wire::AnswerVideoUpgrade m;
        wire::decode(f.body, m);
        run(m.callId, reply, [m](Socket &s) {
            if (m.accept) s.acceptCallVideo(m.callId);
            else s.rejectCallVideo(m.callId);
        });
        break;
    }
    case wire::Type::SetCallOrientation: {
        wire::SetCallOrientation m;
        wire::decode(f.body, m);
        run(m.callId, reply, [m](Socket &s) { s.setCallVideoOrientation(m.callId, m.quarterTurns & 3); });
        break;
    }
    default:
        reply(failure(wire::ErrorCode::NotImplemented, "not a call command"));
        break;
    }
}

void Calls::postMedia(unsigned kind, const std::string &callId, const uint8_t *data, size_t len, unsigned arg)
{
    if (kind == SUP_MEDIA_AUDIO) {
        std::shared_ptr<AudioRing> ring;
        {
            std::lock_guard<std::mutex> lk(m_);
            auto it = rings_.find(callId);
            if (it == rings_.end()) return;  // over, or never ours
            ring = it->second;
        }
        if (len == wa::voip::kAudioFrameSamples * sizeof(int16_t))
            ring->push(data);
        return;
    }
    if (kind != SUP_MEDIA_VIDEO) return;
    {
        std::lock_guard<std::mutex> lk(m_);
        if (!rings_.count(callId)) return;
    }
    if (std::shared_ptr<Socket> sock = socket_()) {
        try {
            sock->sendCallVideo(callId, std::span<const uint8_t>(data, len), std::chrono::microseconds(arg));
        } catch (const std::exception &) {
            // the call ended between the check and the send: nothing to do
        }
    }
}

std::vector<wire::CallState> Calls::live() const
{
    std::lock_guard<std::mutex> lk(m_);
    return book_.live();
}

void Calls::endAll()
{
    std::vector<wire::CallState> calls;
    {
        std::lock_guard<std::mutex> lk(m_);
        calls = book_.live();
        for (const wire::CallState &c : calls) book_.onLocal(c.callId, Local::End);
    }
    if (calls.empty()) return;
    std::shared_ptr<Socket> sock = socket_();
    if (!sock) return;
    for (const wire::CallState &c : calls) {
        try {
            sock->terminateCall(c.callId);
        } catch (const std::exception &ex) {
            SUP_WARN("call") << "end" << c.callId.c_str() << ex.what();
        }
    }
}

}  // namespace sup::call
