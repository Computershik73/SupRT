// SupCore/call: CallBook (baileys' call events -> snapshots and the call log),
// the media bridge and the Calls module (voip spec §3.2-§3.4).

#include <gtest/gtest.h>

#include <array>
#include <cstring>
#include <atomic>
#include <mutex>
#include <cstdint>
#include <string>
#include <vector>

#include "call/callbook.h"
#include "call/calls.h"
#include "call/mediabridge.h"
#include "config.h"
#include "db/db.h"
#include "ops/lane.h"
#include "store/schema.h"
#include "store/writer.h"
#include "testutil.h"
#include "sup_core.h"
#include "types/contact.h"
#include "types/events.h"
#include "voip/call.h"

using namespace sup;
using call::CallBook;
using call::Local;
using call::Step;

namespace {

const char *const kPeer = "79001111111@s.whatsapp.net";

wa::WACallEvent event(const std::string &id, const std::string &status)
{
    wa::WACallEvent e;
    e.id = id;
    e.from = "123@lid";
    e.chatId = e.from;
    e.status = status;
    e.dateMs = 1000;
    return e;
}

wa::WACallEvent offer(const std::string &id) { return event(id, "offer"); }

}  // namespace

TEST(CallBook, IncomingOfferRings)
{
    CallBook b;
    wa::WACallEvent e = offer("C1");
    e.isVideo = true;
    Step s = b.onUpdate(e, kPeer, 1000);
    ASSERT_TRUE(s.state);
    EXPECT_EQ(s.state->callId, "C1");
    EXPECT_EQ(s.state->jid, kPeer);
    EXPECT_TRUE(s.state->incoming);
    EXPECT_TRUE(s.state->video);
    EXPECT_EQ(s.state->phase, wire::CallPhase::Ringing);
    EXPECT_FALSE(s.record);
}

TEST(CallBook, OfflineOfferOnlyLogsMissed)
{
    CallBook b;
    wa::WACallEvent e = offer("C1");
    e.offline = true;
    e.dateMs = 777;
    Step s = b.onUpdate(e, kPeer, 5000);
    EXPECT_FALSE(s.state);
    ASSERT_TRUE(s.record);
    EXPECT_EQ(s.record->waId, "C1");
    EXPECT_EQ(s.record->peerJid, kPeer);
    EXPECT_EQ(s.record->result, db::CallResult::Missed);
    EXPECT_EQ(s.record->ts, 777);
    EXPECT_FALSE(s.record->fromMe);
    EXPECT_TRUE(b.live().empty());
}

TEST(CallBook, GroupOfferOnlyLogsMissed)
{
    CallBook b;
    wa::WACallEvent e = offer("C1");
    e.isGroup = true;
    Step s = b.onUpdate(e, kPeer, 5000);
    EXPECT_FALSE(s.state);
    ASSERT_TRUE(s.record);
    EXPECT_EQ(s.record->result, db::CallResult::Missed);
    EXPECT_TRUE(s.record->group);
}

TEST(CallBook, RepeatedOfferIsIgnored)
{
    CallBook b;
    b.onUpdate(offer("C1"), kPeer, 1000);
    Step s = b.onUpdate(offer("C1"), kPeer, 1100);
    EXPECT_FALSE(s.state);
    EXPECT_FALSE(s.record);
}

// A linked device that rejected would decline the call on every device of the
// account: a second call rings nowhere here and is only logged.
TEST(CallBook, SecondCallWhileLiveRingsSilently)
{
    CallBook b;
    b.onUpdate(offer("C1"), kPeer, 1000);
    Step s = b.onUpdate(offer("C2"), "79002222222@s.whatsapp.net", 1100);
    EXPECT_FALSE(s.state);
    EXPECT_FALSE(s.record);
    Step t = b.onUpdate(event("C2", "terminate"), "79002222222@s.whatsapp.net", 1200);
    EXPECT_FALSE(t.state);
    ASSERT_TRUE(t.record);
    EXPECT_EQ(t.record->waId, "C2");
    EXPECT_EQ(t.record->result, db::CallResult::Missed);
    ASSERT_EQ(b.live().size(), size_t(1));
    EXPECT_EQ(b.live()[0].callId, "C1");
}

// Calls off (supd): nothing rings or is published, the log is still kept.
TEST(CallBook, NotRingingBookOnlyLogs)
{
    CallBook b(false);
    Step s = b.onUpdate(offer("C1"), kPeer, 1000);
    EXPECT_FALSE(s.state);
    EXPECT_TRUE(b.live().empty());
    Step t = b.onUpdate(event("C1", "timeout"), kPeer, 2000);
    EXPECT_FALSE(t.state);
    ASSERT_TRUE(t.record);
    EXPECT_EQ(t.record->result, db::CallResult::Missed);
}

// The connection went without a terminate: no call stays live for ever.
TEST(CallBook, ClosingEndsEveryCall)
{
    CallBook b;
    b.onUpdate(offer("C1"), kPeer, 1000);
    b.onUpdate(offer("C2"), "79002222222@s.whatsapp.net", 1100);
    std::vector<Step> steps = b.closeAll("connection_closed", 2000);
    ASSERT_EQ(steps.size(), size_t(2));
    for (const Step &s : steps) {
        ASSERT_TRUE(s.record);
        EXPECT_EQ(s.record->result, db::CallResult::Missed);
    }
    EXPECT_TRUE(b.live().empty());
    EXPECT_TRUE(b.closeAll("connection_closed", 3000).empty());
}

// offerCall's id can end before offerCall returns it: the call is not live.
TEST(CallBook, StartedAfterItsEndIsNotLive)
{
    CallBook b;
    Step early = b.onPhase("C9", wa::voip::CallPhase::Ended, "send_failed", 900);
    EXPECT_FALSE(early.state || early.record);
    Step s = b.onStarted("C9", kPeer, false, 1000);
    ASSERT_TRUE(s.state);
    EXPECT_EQ(s.state->phase, wire::CallPhase::Ended);
    ASSERT_TRUE(s.record);
    EXPECT_EQ(s.record->result, db::CallResult::Failed);
    EXPECT_TRUE(b.live().empty());
}

// Another device of ours took it: the ringing here stops, the log says answered.
TEST(CallBook, AcceptedElsewhereEndsRinging)
{
    CallBook b;
    b.onUpdate(offer("C1"), kPeer, 500);
    Step s = b.onUpdate(event("C1", "accept"), kPeer, 900);
    ASSERT_TRUE(s.state);
    EXPECT_EQ(s.state->phase, wire::CallPhase::Ended);
    EXPECT_EQ(s.state->reason, "accepted_elsewhere");
    ASSERT_TRUE(s.record);
    EXPECT_EQ(s.record->result, db::CallResult::Answered);
    EXPECT_EQ(s.record->duration, 0);
    EXPECT_TRUE(b.live().empty());
}

// The callee's accept of our call, and an echo of our own accept, end nothing.
TEST(CallBook, AcceptOfOurOwnCallsIsNotAnEnd)
{
    CallBook b;
    b.onStarted("C1", kPeer, false, 1000);
    Step out = b.onUpdate(event("C1", "accept"), kPeer, 1100);
    EXPECT_FALSE(out.state || out.record);
    b.onUpdate(offer("C2"), "79002222222@s.whatsapp.net", 1200);
    b.onLocal("C1", Local::End);
    b.onPhase("C1", wa::voip::CallPhase::Ended, "hangup", 1300);
    b.onUpdate(offer("C3"), kPeer, 1400);
    b.onLocal("C3", Local::Accept);
    Step echo = b.onUpdate(event("C3", "accept"), kPeer, 1500);
    EXPECT_FALSE(echo.state || echo.record);
}

// An offer-shaped notice of a call that ended elsewhere (the engine refused it):
// it never rings, it is logged.
TEST(CallBook, OfferTheEngineRefusedOnlyLogsMissed)
{
    CallBook b;
    Step s = b.onUpdate(offer("C1"), kPeer, 1000, false);
    EXPECT_FALSE(s.state);
    ASSERT_TRUE(s.record);
    EXPECT_EQ(s.record->result, db::CallResult::Missed);
    EXPECT_TRUE(b.live().empty());
}

TEST(CallBook, AnsweredIncomingHasDuration)
{
    CallBook b;
    b.onUpdate(offer("C1"), kPeer, 500);
    b.onLocal("C1", Local::Accept);
    Step active = b.onPhase("C1", wa::voip::CallPhase::Active, "", 1000);
    ASSERT_TRUE(active.state);
    EXPECT_EQ(active.state->phase, wire::CallPhase::Active);
    EXPECT_EQ(active.state->startedAt, 1000);
    Step end = b.onPhase("C1", wa::voip::CallPhase::Ended, "hangup", 43000);
    ASSERT_TRUE(end.state);
    EXPECT_EQ(end.state->phase, wire::CallPhase::Ended);
    EXPECT_EQ(end.state->reason, "hangup");
    ASSERT_TRUE(end.record);
    EXPECT_EQ(end.record->result, db::CallResult::Answered);
    EXPECT_EQ(end.record->duration, 42);
    EXPECT_EQ(end.record->ts, 1000);  // the offer's date
    EXPECT_TRUE(b.live().empty());
}

TEST(CallBook, RejectedIncoming)
{
    CallBook b;
    b.onUpdate(offer("C1"), kPeer, 500);
    b.onLocal("C1", Local::Reject);
    Step s = b.onPhase("C1", wa::voip::CallPhase::Ended, "rejected", 900);
    ASSERT_TRUE(s.record);
    EXPECT_EQ(s.record->result, db::CallResult::Rejected);
}

// Suspend ends a ringing call (Local::End): the user never answered it.
TEST(CallBook, SuspendWhileRingingIsMissed)
{
    CallBook b;
    b.onUpdate(offer("C1"), kPeer, 500);
    b.onLocal("C1", Local::End);
    Step s = b.onPhase("C1", wa::voip::CallPhase::Ended, "hangup", 900);
    ASSERT_TRUE(s.record);
    EXPECT_EQ(s.record->result, db::CallResult::Missed);
}

TEST(CallBook, OutgoingStartsCalling)
{
    CallBook b;
    Step s = b.onStarted("C1", kPeer, true, 1000);
    ASSERT_TRUE(s.state);
    EXPECT_FALSE(s.state->incoming);
    EXPECT_TRUE(s.state->video);
    EXPECT_EQ(s.state->phase, wire::CallPhase::Calling);
}

TEST(CallBook, OutgoingCancelled)
{
    CallBook b;
    b.onStarted("C1", kPeer, false, 1000);
    b.onLocal("C1", Local::End);
    Step s = b.onPhase("C1", wa::voip::CallPhase::Ended, "hangup", 2000);
    ASSERT_TRUE(s.record);
    EXPECT_EQ(s.record->result, db::CallResult::Cancelled);
    EXPECT_TRUE(s.record->fromMe);
    EXPECT_EQ(s.record->ts, 1000);
}

TEST(CallBook, OutgoingRejected)
{
    CallBook b;
    b.onStarted("C1", kPeer, false, 1000);
    Step s = b.onPhase("C1", wa::voip::CallPhase::Ended, "rejected", 2000);
    ASSERT_TRUE(s.record);
    EXPECT_EQ(s.record->result, db::CallResult::Rejected);
}

TEST(CallBook, OutgoingUnavailable)
{
    CallBook b;
    b.onStarted("C1", kPeer, false, 1000);
    Step s = b.onPhase("C1", wa::voip::CallPhase::Ended, "timeout", 2000);
    ASSERT_TRUE(s.record);
    EXPECT_EQ(s.record->result, db::CallResult::Unavailable);
}

TEST(CallBook, OutgoingFailed)
{
    CallBook b;
    b.onStarted("C1", kPeer, false, 1000);
    Step s = b.onPhase("C1", wa::voip::CallPhase::Ended, "relay_timeout", 2000);
    ASSERT_TRUE(s.record);
    EXPECT_EQ(s.record->result, db::CallResult::Failed);
}

TEST(CallBook, EventsAfterEndedAreIgnored)
{
    CallBook b;
    b.onUpdate(offer("C1"), kPeer, 500);
    b.onPhase("C1", wa::voip::CallPhase::Ended, "hangup", 900);
    Step a = b.onPhase("C1", wa::voip::CallPhase::Active, "", 1000);
    Step m = b.onPeerMuted("C1", true);
    Step t = b.onUpdate(event("C1", "terminate"), kPeer, 1100);
    EXPECT_FALSE(a.state || a.record);
    EXPECT_FALSE(m.state || m.record);
    EXPECT_FALSE(t.state || t.record);
}

TEST(CallBook, PeerMutedAndVideoUpdateSnapshot)
{
    CallBook b;
    b.onUpdate(offer("C1"), kPeer, 500);
    Step m = b.onPeerMuted("C1", true);
    ASSERT_TRUE(m.state);
    EXPECT_TRUE(m.state->peerMuted);
    wa::voip::VideoState v;
    v.peerSending = true;
    v.upgradeRequested = true;
    v.orientation = 1;
    Step s = b.onVideo("C1", v);
    ASSERT_TRUE(s.state);
    EXPECT_TRUE(s.state->peerVideo);
    EXPECT_TRUE(s.state->upgradeRequested);
    EXPECT_EQ(s.state->peerOrientation, 1);
    EXPECT_TRUE(s.state->peerMuted);  // the snapshot keeps what came before
}

TEST(CallBook, LocalTogglesUpdateSnapshot)
{
    CallBook b;
    b.onStarted("C1", kPeer, false, 1000);
    EXPECT_TRUE(b.onLocal("C1", Local::Mute).state->muted);
    EXPECT_TRUE(b.onLocal("C1", Local::VideoOn).state->sendingVideo);
    EXPECT_FALSE(b.onLocal("C1", Local::Unmute).state->muted);
    EXPECT_FALSE(b.onLocal("C1", Local::VideoOff).state->sendingVideo);
}

TEST(CallBook, LiveListsOpenCalls)
{
    CallBook b;
    b.onUpdate(offer("C1"), kPeer, 1000);
    b.onUpdate(offer("C2"), "79002222222@s.whatsapp.net", 1100);  // busy: silent
    ASSERT_EQ(b.live().size(), size_t(1));
    EXPECT_EQ(b.live()[0].callId, "C1");
}

// ---- the media bridge (voip spec §3.4)

namespace {

std::array<int16_t, 960> frameOf(int16_t v)
{
    std::array<int16_t, 960> f;
    f.fill(v);
    return f;
}

}  // namespace

TEST(MediaBridge, EmptyRingReadsSilence)
{
    auto source = call::ringSource(std::make_shared<call::AudioRing>());
    std::array<float, 960> out;
    out.fill(0.5f);
    EXPECT_TRUE(source->read(out));
    for (float x : out) ASSERT_EQ(x, 0.0f);
}

TEST(MediaBridge, RingTakesUnalignedBytes)
{
    call::AudioRing ring;
    std::vector<uint8_t> buf(1920 + 1);
    std::array<int16_t, 960> in = frameOf(0x1234);
    std::memcpy(buf.data() + 1, in.data(), 1920);
    ring.push(buf.data() + 1);
    std::array<int16_t, 960> out;
    ASSERT_TRUE(ring.pop(out.data()));
    EXPECT_EQ(out, in);
}

TEST(MediaBridge, RingDropsOldest)
{
    call::AudioRing ring(3);
    for (int16_t v = 1; v <= 4; ++v) ring.push(reinterpret_cast<const uint8_t *>(frameOf(v).data()));
    std::array<int16_t, 960> out;
    for (int16_t v = 2; v <= 4; ++v) {
        ASSERT_TRUE(ring.pop(out.data()));
        EXPECT_EQ(out[0], v);
        EXPECT_EQ(out[959], v);
    }
    EXPECT_FALSE(ring.pop(out.data()));
}

TEST(MediaBridge, PcmScaling)
{
    auto ring = std::make_shared<call::AudioRing>();
    std::array<int16_t, 960> in = frameOf(0);
    in[0] = 32767;
    in[1] = -32768;
    ring->push(reinterpret_cast<const uint8_t *>(in.data()));
    std::array<float, 960> f;
    ASSERT_TRUE(call::ringSource(ring)->read(f));
    EXPECT_FLOAT_EQ(f[0], 32767 / 32768.0f);
    EXPECT_FLOAT_EQ(f[1], -1.0f);
    EXPECT_FLOAT_EQ(f[2], 0.0f);

    std::vector<int16_t> got;
    std::string gotId;
    unsigned gotKind = 0;
    auto sink = call::callbackSink("C1", [&](unsigned kind, const std::string &id, const uint8_t *data, size_t len,
                                             unsigned) {
        gotKind = kind;
        gotId = id;
        got.assign(reinterpret_cast<const int16_t *>(data), reinterpret_cast<const int16_t *>(data) + len / 2);
    });
    std::array<float, 960> pcm;
    pcm.fill(0.0f);
    pcm[0] = 1.5f;
    pcm[1] = -1.0f;
    pcm[2] = 0.5f;
    sink->write(pcm);
    EXPECT_EQ(gotKind, SUP_MEDIA_AUDIO);
    EXPECT_EQ(gotId, "C1");
    ASSERT_EQ(got.size(), size_t(960));
    EXPECT_EQ(got[0], 32767);
    EXPECT_EQ(got[1], -32767);
    EXPECT_EQ(got[2], 16384);
}

TEST(MediaBridge, VideoSinkArg)
{
    unsigned gotArg = 0;
    std::vector<uint8_t> got;
    auto sink = call::callbackVideoSink("C1", [&](unsigned kind, const std::string &, const uint8_t *data,
                                                  size_t len, unsigned arg) {
        EXPECT_EQ(kind, SUP_MEDIA_VIDEO);
        gotArg = arg;
        got.assign(data, data + len);
    });
    const uint8_t au[] = {0, 0, 0, 1, 0x65, 0x88};
    wa::voip::VideoFrame f;
    f.annexB = std::span<const uint8_t>(au, sizeof au);
    f.rotation = 2;
    f.keyframe = true;
    sink->write(f);
    EXPECT_EQ(gotArg, 2u | SUP_MEDIA_VIDEO_KEY);
    EXPECT_EQ(got, std::vector<uint8_t>(au, au + sizeof au));
}

// ---- the Calls module (voip spec §3.2): events in, snapshots, rows and media out

namespace {

// A Calls over a real sup.db writer and lane, with no socket (no session).
struct CallsFixture {
    TempDir dir;
    std::string path = dir.file("sup.db");
    std::unique_ptr<store::Writer> writer;
    ops::Lane lane{"test-calls"};
    std::mutex m;
    std::vector<wire::CallState> states;
    std::atomic<int> media{0};
    std::unique_ptr<call::Calls> calls;

    explicit CallsFixture(bool withMedia = true)
    {
        {
            db::Db db(path, db::Mode::Writer);
            store::migrate(db);
        }
        writer.reset(new store::Writer(path, [](store::Committed) {}));
        call::Calls::Hooks hooks;
        hooks.state = [this](wire::CallState st) {
            std::lock_guard<std::mutex> lk(m);
            states.push_back(st);
        };
        if (withMedia) hooks.media = [this](unsigned, const std::string &, const uint8_t *, size_t, unsigned) { ++media; };
        calls.reset(new call::Calls(*writer, lane, [] { return std::shared_ptr<call::Calls::Socket>(); }, hooks));
    }
    int64_t rows(const char *sql)
    {
        lane.stop();
        writer->stop();
        db::Db db(path, db::Mode::Writer);
        db::Stmt st = db.prepare(sql);
        return st.step() ? st.i64(0) : -1;
    }
};

wa::CallUpdate update(const wa::WACallEvent &e)
{
    wa::CallUpdate u;
    u.calls.push_back(e);
    return u;
}

}  // namespace

TEST(Calls, DisabledWithoutMedia)
{
    CallsFixture off(false), on(true);
    wa::auth::Config a, b;
    off.calls->configure(a);
    on.calls->configure(b);
    EXPECT_FALSE(a.calls.enabled);
    EXPECT_TRUE(b.calls.enabled);
}

// What a late Hello is sent: the ringing call, published once.
TEST(Calls, OfferIsLiveAndPublished)
{
    CallsFixture f;
    wa::WACallEvent e = offer("C1");
    e.callerPn = std::string("79001111111@s.whatsapp.net");
    f.calls->onCallUpdate(update(e));
    ASSERT_EQ(f.calls->live().size(), size_t(1));
    std::lock_guard<std::mutex> lk(f.m);
    ASSERT_EQ(f.states.size(), size_t(1));
    EXPECT_EQ(f.states[0].phase, wire::CallPhase::Ringing);
    EXPECT_EQ(f.states[0].jid, "79001111111@s.whatsapp.net");
}

TEST(Calls, OfflineOfferIsLogged)
{
    CallsFixture f;
    wa::WACallEvent e = offer("C1");
    e.offline = true;
    f.calls->onCallUpdate(update(e));
    EXPECT_TRUE(f.calls->live().empty());
    EXPECT_EQ(f.rows("SELECT count(*) FROM calls WHERE wa_id = 'C1' AND result = 0"), int64_t(1));
}

// The engine's Ended for a ringing call: the row lands, the call leaves.
TEST(Calls, EndedCallIsLogged)
{
    CallsFixture f;
    f.calls->onCallUpdate(update(offer("C1")));
    wa::voip::CallStateChanged ended;
    ended.callId = "C1";
    ended.phase = wa::voip::CallPhase::Ended;
    ended.reason = "terminated";
    f.calls->onStateChanged(ended);
    EXPECT_TRUE(f.calls->live().empty());
    EXPECT_EQ(f.rows("SELECT count(*) FROM calls WHERE wa_id = 'C1' AND result = 0"), int64_t(1));
}

TEST(Calls, PostMediaForUnknownCallIsDropped)
{
    CallsFixture f;
    std::vector<uint8_t> pcm(1920);
    f.calls->postMedia(SUP_MEDIA_AUDIO, "nope", pcm.data(), pcm.size(), 0);
    f.calls->postMedia(SUP_MEDIA_VIDEO, "nope", pcm.data(), 10, 33000);
    EXPECT_EQ(f.media.load(), 0);
}

TEST(Calls, KeyframeRequestGoesToTheApp)
{
    CallsFixture f;
    f.calls->onCallUpdate(update(offer("C1")));
    wa::voip::CallKeyframeRequest k;
    k.callId = "C1";
    f.calls->onKeyframeRequest(k);
    EXPECT_EQ(f.media.load(), 1);
}

// supd: no snapshot reaches the pipe's UI, the missed call is logged.
TEST(Calls, DisabledCallsPublishNothing)
{
    CallsFixture f(false);
    f.calls->onCallUpdate(update(offer("C1")));
    f.calls->onCallUpdate(update(event("C1", "terminate")));
    EXPECT_TRUE(f.calls->live().empty());
    {
        std::lock_guard<std::mutex> lk(f.m);
        EXPECT_TRUE(f.states.empty());
    }
    EXPECT_EQ(f.rows("SELECT count(*) FROM calls WHERE wa_id = 'C1' AND result = 0"), int64_t(1));
}

TEST(Calls, CloseEndsLiveCalls)
{
    CallsFixture f;
    f.calls->onCallUpdate(update(offer("C1")));
    f.calls->onClose();
    EXPECT_TRUE(f.calls->live().empty());
    EXPECT_EQ(f.rows("SELECT count(*) FROM calls WHERE wa_id = 'C1' AND result = 0"), int64_t(1));
}

// The callee's preaccept (Ringing) can beat offerCall's return with the id
// (seen on a Lumia 930): the call starts ringing, not dialling.
TEST(CallBook, StartedAfterItsRingingRings)
{
    CallBook b;
    Step early = b.onPhase("C9", wa::voip::CallPhase::Ringing, "", 900);
    EXPECT_FALSE(early.state || early.record);
    Step s = b.onStarted("C9", kPeer, false, 1000);
    ASSERT_TRUE(s.state);
    EXPECT_EQ(s.state->phase, wire::CallPhase::Ringing);
    EXPECT_FALSE(s.state->incoming);
    ASSERT_EQ(b.live().size(), size_t(1));
}
