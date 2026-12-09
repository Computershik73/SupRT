// Our camera's window over a video call (Data/selfflow.h): put while unseen,
// dragged inside its room, thrown to a side, a glide kept or restarted from
// where it is - never a second board over the first.

#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "Data/selfflow.h"

using sup::data::SelfFlow;
using sup::data::SelfGlide;
using sup::data::SelfRoom;

namespace {

std::string At(double x, double y)
{
    return std::to_string(static_cast<int>(std::lround(x))) + "," + std::to_string(static_cast<int>(std::lround(y)));
}

struct Ports : sup::data::SelfPorts
{
    std::vector<std::string> log;
    SelfRoom r;
    bool laidOut, motion;
    double now;
    SelfGlide last;
    Ports() : laidOut(true), motion(true), now(1000), last()
    {
        r.left = 10;
        r.top = 50;
        r.right = 300;
        r.bottom = 500;
    }
    bool room(SelfRoom *out) override
    {
        *out = r;
        return laidOut;
    }
    void put(double x, double y) override { log.push_back("put " + At(x, y)); }
    void glide(const SelfGlide &g) override
    {
        last = g;
        log.push_back("glide " + At(g.fromX, g.fromY) + "->" + At(g.toX, g.toY));
    }
    void stopGlide() override { log.push_back("stop"); }
    double nowMs() override { return now; }
    bool animated() override { return motion; }
    void held(bool on) override { log.push_back(on ? "held" : "let go"); }
    std::string Take()
    {
        std::string s;
        for (size_t i = 0; i < log.size(); ++i)
            s += (i ? ", " : "") + log[i];
        log.clear();
        return s;
    }
};

struct Window
{
    Ports ports;
    SelfFlow flow;
    std::vector<std::pair<int, std::function<void()> > > timers;
    Window() : flow(ports)
    {
        flow.setScheduler([this](int ms, std::function<void()> fire) { timers.push_back(std::make_pair(ms, fire)); });
        flow.start();
    }
    void FireAll()
    {
        std::vector<std::pair<int, std::function<void()> > > due;
        due.swap(timers);
        for (size_t i = 0; i < due.size(); ++i)
            due[i].second();
    }
    // Shown in its corner, then thrown left from the middle of the bottom: a glide.
    void Throw()
    {
        flow.shown(true);
        flow.press();
        flow.move(-150, 0);   // 150,500
        ports.Take();
        flow.release(-1, 0);  // aims at 30: held to the left side
    }
};

} // namespace

TEST(SelfFlow, ShownInItsCornerAtOnce)
{
    Window w;
    w.flow.shown(true);
    EXPECT_EQ("put 300,500", w.ports.Take());
    EXPECT_TRUE(w.timers.empty());
}

TEST(SelfFlow, UnseenItIsPutNotGlided)
{
    Window w;
    w.ports.r.bottom = 400;
    w.flow.room(true);
    EXPECT_EQ("put 300,400", w.ports.Take());
}

TEST(SelfFlow, NoRoomYetNothingMoves)
{
    Window w;
    w.ports.laidOut = false;
    w.flow.shown(true);
    w.flow.room(true);
    EXPECT_EQ("", w.ports.Take());
}

TEST(SelfFlow, TheFingerMovesItInsideItsRoom)
{
    Window w;
    w.flow.shown(true);
    w.ports.Take();
    w.flow.press();
    EXPECT_EQ("held", w.ports.Take());
    w.flow.move(-100, -1000);
    EXPECT_EQ("put 200,50", w.ports.Take());
    EXPECT_TRUE(w.flow.dragging());
}

TEST(SelfFlow, AThrowGlidesToTheSideItAimsAtThenRests)
{
    Window w;
    w.Throw();
    EXPECT_EQ("let go, glide 150,500->10,500", w.ports.Take());
    EXPECT_TRUE(w.flow.gliding());
    EXPECT_DOUBLE_EQ(-1, w.ports.last.vx);  // at the throw's speed
    ASSERT_EQ(1u, w.timers.size());
    w.ports.now += w.timers[0].first;
    w.FireAll();
    EXPECT_EQ("stop, put 10,500", w.ports.Take());  // at its end: where it goes
    EXPECT_FALSE(w.flow.gliding());
}

// ShowControls and the head's SizeChanged both said "place it" in one tick: a
// second glide stopped the first, the window flickered (2026-11-18).
TEST(SelfFlow, TheSameRoomKeepsTheGlide)
{
    Window w;
    w.Throw();
    w.ports.Take();
    w.flow.room(true);
    w.flow.room(true);
    EXPECT_EQ("", w.ports.Take());
    EXPECT_TRUE(w.flow.gliding());
}

TEST(SelfFlow, AnotherRoomGlidesOnFromWhereItIs)
{
    Window w;
    w.Throw();
    w.ports.Take();
    const SelfGlide first = w.ports.last;
    w.ports.now += 100;
    double x = 0, y = 0;
    sup::data::selfGlideAt(first, 100, &x, &y);
    w.ports.r.bottom = 400;  // the controls came up
    w.flow.room(true);
    EXPECT_EQ("stop, put " + At(x, y) + ", glide " + At(x, y) + "->10,400", w.ports.Take());
    EXPECT_DOUBLE_EQ(0, w.ports.last.vx);  // from rest
    // The first glide's timer is dropped: its state was left.
    ASSERT_EQ(2u, w.timers.size());
    w.timers[0].second();
    EXPECT_EQ("", w.ports.Take());
    EXPECT_TRUE(w.flow.gliding());
}

TEST(SelfFlow, ANewPageSizePutsItThereAtOnce)
{
    Window w;
    w.Throw();
    w.ports.Take();
    w.ports.now += 50;
    const SelfGlide first = w.ports.last;
    double x = 0, y = 0;
    sup::data::selfGlideAt(first, 50, &x, &y);
    w.ports.r.bottom = 400;
    w.flow.room(false);
    EXPECT_EQ("stop, put " + At(x, y) + ", put 10,400", w.ports.Take());
    EXPECT_FALSE(w.flow.gliding());
}

TEST(SelfFlow, APressStopsTheGlideWhereItIs)
{
    Window w;
    w.Throw();
    w.ports.Take();
    w.ports.now += 80;
    double x = 0, y = 0;
    sup::data::selfGlideAt(w.ports.last, 80, &x, &y);
    w.flow.press();
    EXPECT_EQ("stop, put " + At(x, y) + ", held", w.ports.Take());
    w.flow.move(10, 0);
    EXPECT_EQ("put " + At(x + 10, y), w.ports.Take());
}

TEST(SelfFlow, AnimationsOffItIsPut)
{
    Window w;
    w.ports.motion = false;
    w.Throw();
    EXPECT_EQ("put 10,500, let go", w.ports.Take());
    EXPECT_FALSE(w.flow.gliding());
    w.ports.r.bottom = 400;
    w.flow.room(true);
    EXPECT_EQ("put 10,400", w.ports.Take());
}

TEST(SelfFlow, TheRoomWaitsForTheRelease)
{
    Window w;
    w.flow.shown(true);
    w.flow.press();
    w.ports.Take();
    w.ports.r.bottom = 400;
    w.flow.room(true);
    EXPECT_EQ("", w.ports.Take());
    w.flow.release(0, 0);  // at 300,500: held to the corner of the new room
    EXPECT_EQ("let go, glide 300,500->300,400", w.ports.Take());
}

TEST(SelfFlow, HiddenWhileHeldLetsTheControlsGo)
{
    Window w;
    w.flow.shown(true);
    w.flow.press();
    w.ports.Take();
    w.flow.shown(false);
    EXPECT_EQ("let go", w.ports.Take());
    w.flow.release(-5, 0);  // the manipulation's end, after: nothing
    w.flow.move(-5, 0);
    EXPECT_EQ("", w.ports.Take());
}

TEST(SelfFlow, ANewCallStartsInTheCorner)
{
    Window w;
    w.Throw();
    w.ports.now += 1000;
    w.FireAll();
    w.ports.Take();
    w.flow.reset();
    EXPECT_EQ("put 300,500", w.ports.Take());
}
