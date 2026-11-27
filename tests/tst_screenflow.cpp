// The call screen's modes (Data/screenflow.h): ringing, the video's controls
// going after 3 s, the end shown for 2 s.

#include <gtest/gtest.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "Data/screenflow.h"

using sup::data::CallScreen;
using sup::data::ScreenFlow;

namespace {

struct Ports : sup::data::ScreenPorts
{
    std::vector<std::string> log;
    void ring(bool on) override { log.push_back(on ? "ring" : "quiet"); }
    void showBars(bool show) override { log.push_back(show ? "bars" : "no bars"); }
    void endLook(bool ended) override { log.push_back(ended ? "ended" : "live"); }
    void leave() override { log.push_back("leave"); }
    void backUnder() override { log.push_back("under"); }
    std::string Take()
    {
        std::string s;
        for (size_t i = 0; i < log.size(); ++i)
            s += (i ? ", " : "") + log[i];
        log.clear();
        return s;
    }
};

struct Screen
{
    Ports ports;
    ScreenFlow flow;
    std::vector<std::pair<int, std::function<void()> > > timers;
    Screen() : flow(ports)
    {
        flow.setScheduler([this](int ms, std::function<void()> fire) { timers.push_back(std::make_pair(ms, fire)); });
        flow.start();
    }
    void Fire(size_t i)
    {
        std::function<void()> f = timers[i].second;
        f();
    }
};

} // namespace

TEST(ScreenFlow, RingsWhileIncoming)
{
    Screen s;
    s.flow.sync(CallScreen::Incoming, false);
    s.flow.sync(CallScreen::Incoming, false);
    EXPECT_EQ("ring", s.ports.Take());
    s.flow.back();  // a ringing call keeps the page
    EXPECT_EQ("", s.ports.Take());
    s.flow.sync(CallScreen::InCall, false);
    EXPECT_EQ("quiet", s.ports.Take());
    s.flow.back();
    EXPECT_EQ("under", s.ports.Take());
}

TEST(ScreenFlow, VideoControlsGoAfterThreeSeconds)
{
    Screen s;
    s.flow.sync(CallScreen::InCall, true);
    EXPECT_EQ("bars", s.ports.Take());
    ASSERT_EQ(1u, s.timers.size());
    EXPECT_EQ(3000, s.timers[0].first);
    s.Fire(0);
    EXPECT_EQ("no bars", s.ports.Take());
    EXPECT_FALSE(s.flow.barsShown());
    s.flow.tap();
    EXPECT_EQ("bars", s.ports.Take());
    s.flow.tap();
    EXPECT_EQ("no bars", s.ports.Take());
}

TEST(ScreenFlow, ATileKeepsThemAnotherThreeSeconds)
{
    Screen s;
    s.flow.sync(CallScreen::InCall, true);
    s.flow.keep();
    ASSERT_EQ(2u, s.timers.size());
    s.ports.Take();
    s.Fire(0);  // the first one's state was left and entered again
    EXPECT_EQ("", s.ports.Take());
    s.Fire(1);
    EXPECT_EQ("no bars", s.ports.Take());
}

TEST(ScreenFlow, NotWhileTheWindowIsDragged)
{
    Screen s;
    s.flow.sync(CallScreen::InCall, true);
    s.flow.drag(true);
    s.ports.Take();
    s.Fire(1);
    EXPECT_EQ("", s.ports.Take());
    s.flow.drag(false);  // let go: another 3 s
    s.Fire(2);
    EXPECT_EQ("bars, no bars", s.ports.Take());
}

TEST(ScreenFlow, VideoGoneShowsTheControls)
{
    Screen s;
    s.flow.sync(CallScreen::InCall, true);
    s.Fire(0);
    s.ports.Take();
    s.flow.sync(CallScreen::InCall, false);
    EXPECT_EQ("bars", s.ports.Take());
    EXPECT_TRUE(s.flow.barsShown());
}

TEST(ScreenFlow, TheEndShowsTwoSecondsThenLeaves)
{
    Screen s;
    s.flow.sync(CallScreen::InCall, true);
    s.flow.sync(CallScreen::Ended, false);
    EXPECT_EQ("bars, bars, ended", s.ports.Take());
    EXPECT_TRUE(s.flow.ended());
    EXPECT_EQ(2000, s.timers.back().first);
    s.timers.back().second();
    EXPECT_EQ("leave", s.ports.Take());
    s.flow.back();
    s.flow.sync(CallScreen::Incoming, false);  // going: nothing holds it now
    EXPECT_EQ("", s.ports.Take());
}

TEST(ScreenFlow, BackLeavesAtOnceOnceEnded)
{
    Screen s;
    s.flow.sync(CallScreen::Ended, false);
    s.ports.Take();
    s.flow.back();
    EXPECT_EQ("leave", s.ports.Take());
}

TEST(ScreenFlow, ANewCallWhileTheEndShows)
{
    Screen s;
    s.flow.sync(CallScreen::Ended, false);
    s.ports.Take();
    s.flow.sync(CallScreen::Incoming, false);
    EXPECT_EQ("live, ring", s.ports.Take());
    s.timers[0].second();  // the end's 2 s: its state is gone
    EXPECT_EQ("", s.ports.Take());
}
