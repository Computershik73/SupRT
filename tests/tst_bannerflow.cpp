// The in-app banner's modes (Data/bannerflow.h): 5 s on screen, swiped away or
// back, tapped open, the call's banner that stays.

#include <gtest/gtest.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "Data/bannerflow.h"

using sup::data::BannerBoard;
using sup::data::BannerFlow;

namespace {

const char *const kNames[] = { "appear", "timeout", "dismiss", "restore" };

struct Ports : sup::data::BannerPorts
{
    std::vector<std::string> log;
    double shared;
    Ports() : shared(0) {}
    void play(BannerBoard board) override { log.push_back(kNames[int(board)]); }
    void grab() override { log.push_back("grab"); }
    double share() override { return shared; }
    void restored() override { log.push_back("restored"); }
    void close() override { log.push_back("close"); }
    void openChat() override { log.push_back("chat"); }
    void openCall() override { log.push_back("call"); }
    std::string Take()
    {
        std::string s;
        for (size_t i = 0; i < log.size(); ++i)
            s += (i ? ", " : "") + log[i];
        log.clear();
        return s;
    }
};

struct Banner
{
    Ports ports;
    BannerFlow flow;
    std::vector<std::pair<int, std::function<void()> > > timers;
    explicit Banner(bool staying = false) : flow(ports, staying)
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

TEST(BannerFlow, GoesAfterFiveSeconds)
{
    Banner b;
    ASSERT_EQ(1u, b.timers.size());
    EXPECT_EQ(int(BannerFlow::kTimeoutMs), b.timers[0].first);
    b.Fire(0);
    EXPECT_EQ("timeout", b.ports.Take());
    b.flow.done(BannerBoard::Appear);  // another board's end: nothing
    b.flow.done(BannerBoard::TimeoutDismiss);
    EXPECT_EQ("close", b.ports.Take());
    EXPECT_TRUE(b.flow.closed());
}

TEST(BannerFlow, TapOpensTheChatOnceGone)
{
    Banner b;
    b.flow.tap();
    b.flow.tap();
    b.flow.drag();  // tapped: going
    EXPECT_EQ("timeout", b.ports.Take());
    b.Fire(0);  // the 5 s, dropped
    b.flow.done(BannerBoard::TimeoutDismiss);
    EXPECT_EQ("close, chat", b.ports.Take());
}

TEST(BannerFlow, SwipedPastAThirdGoes)
{
    Banner b;
    b.flow.drag();
    b.flow.move();
    b.Fire(0);  // the 5 s: a drag holds it
    EXPECT_EQ("grab", b.ports.Take());
    b.ports.shared = 0.5;
    b.flow.release(0);
    EXPECT_EQ("dismiss", b.ports.Take());
    b.flow.done(BannerBoard::UserDismiss);
    EXPECT_EQ("close", b.ports.Take());
}

TEST(BannerFlow, FlickedGoesAndShortComesBack)
{
    Banner b;
    b.flow.drag();
    b.ports.shared = 0.1;
    b.flow.release(-400);  // flicked back: stays
    EXPECT_EQ("grab, restore", b.ports.Take());
    b.flow.done(BannerBoard::UserRestore);
    EXPECT_EQ("restored", b.ports.Take());
    b.flow.drag();
    b.flow.release(400);
    EXPECT_EQ("grab, dismiss", b.ports.Take());
}

TEST(BannerFlow, DragLostAfterTwoAndAHalfSecondsWithoutAMove)
{
    Banner b;
    b.flow.drag();
    b.flow.move();
    b.ports.Take();
    const size_t first = b.timers.size() - 2;
    b.Fire(first);  // the drag's own: a move came after
    EXPECT_EQ("", b.ports.Take());
    b.Fire(first + 1);
    EXPECT_EQ("restore", b.ports.Take());
}

TEST(BannerFlow, RestoredWaitsFiveSecondsAgain)
{
    Banner b;
    b.flow.drag();
    b.flow.release(0);
    b.flow.done(BannerBoard::UserRestore);
    b.ports.Take();
    b.Fire(b.timers.size() - 2);  // the drag's, gone with it
    EXPECT_EQ("", b.ports.Take());
    b.Fire(b.timers.size() - 1);  // Waiting's, entered again with Restoring
    EXPECT_EQ("timeout", b.ports.Take());
}

TEST(BannerFlow, TheCallsBannerStays)
{
    Banner b(true);
    EXPECT_TRUE(b.timers.empty());
    b.flow.drag();
    b.flow.tap();
    EXPECT_EQ("call", b.ports.Take());
    b.flow.close();
    b.flow.close();
    EXPECT_EQ("close", b.ports.Take());
}
