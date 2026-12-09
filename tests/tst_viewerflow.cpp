// The media viewer's modes (Data/viewerflow.h): arriving or landing, the
// chrome's 3 s, leaving once.

#include <gtest/gtest.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "Data/viewerflow.h"

using sup::data::ViewerFlow;

namespace {

struct Ports : sup::data::ViewerPorts
{
    std::vector<std::string> log;
    void chrome(bool shown) override { log.push_back(shown ? "chrome" : "no chrome"); }
    void landed() override { log.push_back("landed"); }
    void leave() override { log.push_back("leave"); }
    std::string Take()
    {
        std::string s;
        for (size_t i = 0; i < log.size(); ++i)
            s += (i ? ", " : "") + log[i];
        log.clear();
        return s;
    }
};

struct Viewer
{
    Ports ports;
    ViewerFlow flow;
    std::vector<std::pair<int, std::function<void()> > > timers;
    explicit Viewer(bool landing) : flow(ports, landing)
    {
        flow.setScheduler([this](int ms, std::function<void()> fire) { timers.push_back(std::make_pair(ms, fire)); });
        flow.start();
    }
    void Fire(size_t i)
    {
        ASSERT_LT(i, timers.size());
        std::function<void()> f = timers[i].second;
        f();
    }
};

} // namespace

TEST(ViewerFlow, ArrivedShowsTheChromeForThreeSeconds)
{
    Viewer v(false);
    v.flow.tap();  // not there yet
    EXPECT_EQ("", v.ports.Take());
    v.flow.arrived();
    EXPECT_EQ("chrome", v.ports.Take());
    ASSERT_EQ(1u, v.timers.size());
    EXPECT_EQ(int(ViewerFlow::kChromeMs), v.timers[0].first);
    v.Fire(0);
    EXPECT_EQ("no chrome", v.ports.Take());
    v.flow.tap();
    EXPECT_EQ("chrome", v.ports.Take());
    v.flow.drag();
    EXPECT_EQ("no chrome", v.ports.Take());
}

TEST(ViewerFlow, LandingWaitsForThePicture)
{
    Viewer v(true);
    v.flow.arrived();
    v.flow.tap();
    EXPECT_TRUE(v.flow.landing());
    EXPECT_EQ("", v.ports.Take());
    v.flow.pictured();
    EXPECT_EQ("landed, chrome", v.ports.Take());
    v.flow.pictured();  // a better picture later: nothing
    EXPECT_EQ("", v.ports.Take());
}

TEST(ViewerFlow, KeepRestartsAndHoldStays)
{
    Viewer v(false);
    v.flow.arrived();
    v.ports.Take();
    v.flow.keep(false);  // a save: 3 s from now
    EXPECT_EQ("chrome", v.ports.Take());
    v.Fire(0);  // the first 3 s, dropped
    EXPECT_EQ("", v.ports.Take());
    v.flow.keep(true);  // a download offered
    v.Fire(2);
    EXPECT_EQ("chrome", v.ports.Take());
    v.flow.keep(false);  // downloaded
    v.Fire(3);
    EXPECT_EQ("chrome, no chrome", v.ports.Take());
}

TEST(ViewerFlow, HeldWhileHiddenComesBackHeld)
{
    Viewer v(false);
    v.flow.arrived();
    v.flow.tap();
    v.flow.keep(true);
    v.flow.tap();
    EXPECT_EQ("chrome, no chrome, chrome", v.ports.Take());
    v.Fire(v.timers.size() - 1);
    EXPECT_EQ("", v.ports.Take());
}

TEST(ViewerFlow, LeavesOnce)
{
    Viewer v(true);
    v.flow.leave();  // before the picture came
    v.flow.leave();
    v.flow.pictured();
    v.flow.tap();
    EXPECT_EQ("leave", v.ports.Take());
    EXPECT_TRUE(v.flow.leaving());
    EXPECT_FALSE(v.flow.shown());
}
