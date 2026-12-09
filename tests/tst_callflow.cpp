// CallService's decisions (Data/callflow.h): what the call does for each state
// of the core and each tap.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "Data/callflow.h"

namespace wire = sup::wire;
using sup::data::CallFlow;

namespace {

struct Ports : sup::data::CallPorts
{
    std::vector<std::string> log;
    bool speakerOk;
    Ports() : speakerOk(true) {}
    void startCall(const std::string &jid, bool video) override { log.push_back("start " + jid + (video ? " video" : "")); }
    void acceptCall(const std::string &id) override { log.push_back("accept " + id); }
    void rejectCall(const std::string &id) override { log.push_back("reject " + id); }
    void endCall(const std::string &id) override { log.push_back("end " + id); }
    void setMuted(const std::string &id, bool m) override { log.push_back("mute " + id + (m ? " on" : " off")); }
    void setVideo(const std::string &id, bool on) override { log.push_back("video " + id + (on ? " on" : " off")); }
    void answerUpgrade(const std::string &id, bool a) override { log.push_back("upgrade " + id + (a ? " yes" : " no")); }
    void switchCamera(const std::string &id) override { log.push_back("switch " + id); }
    void sendText(const std::string &jid, const std::string &t) override { log.push_back("text " + jid + " " + t); }
    bool setSpeaker(bool on) override
    {
        log.push_back(std::string("speaker ") + (on ? "on" : "off"));
        return speakerOk;
    }
    void keepScreen(bool on) override { log.push_back(std::string("screen ") + (on ? "on" : "off")); }
    void screenOffAtEar(bool on) override { log.push_back(std::string("ear ") + (on ? "on" : "off")); }
    void showScreen() override { log.push_back("show"); }

    std::string Take()
    {
        std::string s;
        for (size_t i = 0; i < log.size(); ++i)
            s += (i ? ", " : "") + log[i];
        log.clear();
        return s;
    }
};

wire::CallState State(const std::string &id, wire::CallPhase phase, bool incoming = false)
{
    wire::CallState s;
    s.callId = id;
    s.jid = "peer@s.whatsapp.net";
    s.phase = phase;
    s.incoming = incoming;
    return s;
}

struct Flow
{
    Ports ports;
    CallFlow flow;
    Flow() : flow(ports) { flow.start(); }
};

} // namespace

TEST(CallFlow, PlaceShowsTheScreenAndAsksTheCore)
{
    Flow f;
    f.flow.place("peer@s.whatsapp.net", false);
    EXPECT_EQ("screen on, ear on, show, start peer@s.whatsapp.net", f.ports.Take());
    ASSERT_NE(nullptr, f.flow.current());
    EXPECT_EQ(wire::CallPhase::Calling, f.flow.current()->phase);
    EXPECT_TRUE(f.flow.in(&CallFlow::Dialling));
    f.flow.place("other@s.whatsapp.net", false);  // live: ignored
    EXPECT_EQ("", f.ports.Take());
}

TEST(CallFlow, TheIdComesAndTheCallGoesOn)
{
    Flow f;
    f.flow.place("peer@s.whatsapp.net", false);
    f.ports.Take();
    f.flow.core(State("c1", wire::CallPhase::Ringing));
    EXPECT_TRUE(f.flow.in(&CallFlow::Outgoing));
    f.flow.core(State("c1", wire::CallPhase::Active));
    EXPECT_TRUE(f.flow.in(&CallFlow::Voice));
    f.flow.hangup();
    EXPECT_EQ("end c1", f.ports.Take());
    f.flow.hangup();  // one tap, one command
    EXPECT_EQ("", f.ports.Take());
    f.flow.core(State("c1", wire::CallPhase::Ended));
    EXPECT_TRUE(f.flow.in(&CallFlow::Ended));
    EXPECT_EQ("ear off, screen off", f.ports.Take());
    EXPECT_FALSE(f.flow.live());
}

TEST(CallFlow, HangupBeforeTheIdEndsItWhenTheIdComes)
{
    Flow f;
    f.flow.place("peer@s.whatsapp.net", false);
    f.ports.Take();
    f.flow.hangup();
    EXPECT_EQ("ear off, screen off", f.ports.Take());
    EXPECT_EQ(wire::CallPhase::Ended, f.flow.current()->phase);
    EXPECT_EQ("hangup", f.flow.current()->reason);
    f.flow.core(State("c1", wire::CallPhase::Calling));
    EXPECT_EQ("end c1", f.ports.Take());
    EXPECT_EQ("hangup", f.flow.current()->reason);  // the screen keeps saying so
    // The next call is not taken for the abandoned one.
    f.flow.place("peer@s.whatsapp.net", false);
    f.ports.Take();
    f.flow.core(State("c2", wire::CallPhase::Calling));
    EXPECT_EQ("", f.ports.Take());
    EXPECT_TRUE(f.flow.in(&CallFlow::Outgoing));
}

TEST(CallFlow, AFailedStartAfterAHangupLeavesNothingBehind)
{
    Flow f;
    f.flow.place("peer@s.whatsapp.net", false);
    f.flow.hangup();
    f.flow.placeFailed("peer@s.whatsapp.net");
    EXPECT_TRUE(f.flow.in(&CallFlow::Ended));
    EXPECT_FALSE(f.flow.in(&CallFlow::Abandoned));
    f.flow.place("peer@s.whatsapp.net", false);
    f.ports.Take();
    f.flow.core(State("c2", wire::CallPhase::Calling));
    EXPECT_EQ("", f.ports.Take());  // not ended as the abandoned one's
}

TEST(CallFlow, TheCoreRefusesTheStart)
{
    Flow f;
    f.flow.place("peer@s.whatsapp.net", false);
    f.flow.placeFailed("someone@s.whatsapp.net");  // not this call's
    EXPECT_TRUE(f.flow.in(&CallFlow::Dialling));
    f.flow.placeFailed("peer@s.whatsapp.net");
    EXPECT_TRUE(f.flow.in(&CallFlow::Ended));
    EXPECT_EQ("start_failed", f.flow.current()->reason);
}

TEST(CallFlow, IncomingShowsTheScreenOnce)
{
    Flow f;
    f.flow.core(State("c1", wire::CallPhase::Ringing, true));
    EXPECT_EQ("screen on, ear on, show", f.ports.Take());
    f.flow.core(State("c1", wire::CallPhase::Ringing, true));
    EXPECT_EQ("", f.ports.Take());
}

TEST(CallFlow, AnswerOnceUntilThePhaseChanges)
{
    Flow f;
    wire::CallState s = State("c1", wire::CallPhase::Ringing, true);
    s.video = true;
    f.flow.core(s);
    f.ports.Take();
    f.flow.answer();
    EXPECT_EQ("accept c1, video c1 on", f.ports.Take());
    f.flow.answer();
    f.flow.decline();
    f.flow.core(s);  // the same phase again: still waiting
    f.flow.answer();
    EXPECT_EQ("", f.ports.Take());
    EXPECT_TRUE(f.flow.in(&CallFlow::Answering));
    s.phase = wire::CallPhase::Connecting;
    f.flow.core(s);
    EXPECT_TRUE(f.flow.in(&CallFlow::Visual));  // began as video
}

TEST(CallFlow, ReplyWithTextDeclines)
{
    Flow f;
    f.flow.core(State("c1", wire::CallPhase::Ringing, true));
    f.ports.Take();
    f.flow.replyWithText("busy");
    EXPECT_EQ("text peer@s.whatsapp.net busy, reject c1", f.ports.Take());
    f.flow.decline();
    EXPECT_EQ("", f.ports.Take());
}

TEST(CallFlow, AnotherCallWhileOursIsLiveIsIgnored)
{
    Flow f;
    f.flow.core(State("c1", wire::CallPhase::Active));
    f.flow.core(State("c2", wire::CallPhase::Ringing, true));
    EXPECT_EQ("c1", f.flow.current()->callId);
    f.flow.hangup();
    f.flow.core(State("c2", wire::CallPhase::Ringing, true));
    EXPECT_EQ("c1", f.flow.current()->callId);  // still ours until it ended
}

TEST(CallFlow, VideoGoesToTheSpeakerOnceAndStaysVisual)
{
    Flow f;
    f.flow.core(State("c1", wire::CallPhase::Active));
    f.ports.Take();
    wire::CallState s = State("c1", wire::CallPhase::Active);
    s.peerVideo = true;
    f.flow.core(s);
    EXPECT_EQ("speaker on, ear off", f.ports.Take());
    EXPECT_TRUE(f.flow.speaker());
    s.peerVideo = false;
    f.flow.core(s);
    EXPECT_TRUE(f.flow.in(&CallFlow::Visual));
    f.flow.setSpeaker(false);
    EXPECT_EQ("speaker off, ear on", f.ports.Take());
    s.peerVideo = true;
    f.flow.core(s);
    EXPECT_EQ("", f.ports.Take());  // once a call
}

TEST(CallFlow, ARefusedSpeakerKeepsTheEar)
{
    Flow f;
    f.flow.core(State("c1", wire::CallPhase::Active));
    f.ports.Take();
    f.ports.speakerOk = false;
    f.flow.setSpeaker(true);
    EXPECT_EQ("speaker on", f.ports.Take());
    EXPECT_FALSE(f.flow.speaker());
}

TEST(CallFlow, CommandsNeedTheId)
{
    Flow f;
    f.flow.place("peer@s.whatsapp.net", true);
    f.ports.Take();
    f.flow.setMuted(true);
    f.flow.setVideo(false);
    f.flow.switchCamera();
    EXPECT_EQ("", f.ports.Take());
    wire::CallState s = State("c1", wire::CallPhase::Active);
    s.sendingVideo = true;
    f.flow.core(s);
    f.ports.Take();
    f.flow.setMuted(true);
    f.flow.switchCamera();
    f.flow.answerUpgrade(true);  // nobody asked
    EXPECT_EQ("mute c1 on, switch c1", f.ports.Take());
    s.upgradeRequested = true;
    f.flow.core(s);
    f.flow.answerUpgrade(true);
    EXPECT_EQ("upgrade c1 yes, video c1 on", f.ports.Take());
}
