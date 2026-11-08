// SupCore/call: CallBook (baileys' call events -> snapshots and the call log),
// the media bridge and the Calls module (voip spec §3.2-§3.4).

#include <gtest/gtest.h>

#include <string>

#include "call/callbook.h"
#include "types/contact.h"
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
    EXPECT_FALSE(s.reject);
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
    EXPECT_FALSE(s.reject);
}

TEST(CallBook, SecondCallWhileLiveIsRejected)
{
    CallBook b;
    b.onUpdate(offer("C1"), kPeer, 1000);
    Step s = b.onUpdate(offer("C2"), "79002222222@s.whatsapp.net", 1100);
    EXPECT_TRUE(s.reject);
    EXPECT_FALSE(s.state);
    ASSERT_TRUE(s.record);
    EXPECT_EQ(s.record->waId, "C2");
    EXPECT_EQ(s.record->result, db::CallResult::Missed);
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
    EXPECT_FALSE(a.state || a.record || a.reject);
    EXPECT_FALSE(m.state || m.record || m.reject);
    EXPECT_FALSE(t.state || t.record || t.reject);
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
    b.onUpdate(offer("C2"), "79002222222@s.whatsapp.net", 1100);  // busy: rejected
    ASSERT_EQ(b.live().size(), size_t(1));
    EXPECT_EQ(b.live()[0].callId, "C1");
}
