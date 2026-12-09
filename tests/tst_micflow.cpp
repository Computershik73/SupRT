// The microphone of a chat's input (Data/micflow.h): a tap is no message,
// hold to record, slide to drop, slide up to lock, "send".

#include <gtest/gtest.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "Data/micflow.h"

using sup::data::MicFlow;

namespace {

struct Ports : sup::data::MicPorts
{
    std::vector<std::string> log;
    bool busy;
    Ports() : busy(false) {}
    bool recorderBusy() override { return busy; }
    void shake() override { log.push_back("shake"); }
    void hint(bool on) override { log.push_back(on ? "hint" : "no hint"); }
    void recording(bool on) override { log.push_back(on ? "panel" : "box"); }
    void startRecorder() override { log.push_back("start"); }
    void stopRecorder(bool send) override { log.push_back(send ? "send" : "drop"); }
    void followLock(double up) override { log.push_back("up " + std::to_string(int(up))); }
    void followSlide(double left) override { log.push_back("left " + std::to_string(int(left))); }
    void lock() override { log.push_back("lock"); }
    std::string Take()
    {
        std::string s;
        for (size_t i = 0; i < log.size(); ++i)
            s += (i ? ", " : "") + log[i];
        log.clear();
        return s;
    }
};

struct Mic
{
    Ports ports;
    MicFlow flow;
    std::vector<std::pair<int, std::function<void()> > > timers;
    Mic() : flow(ports)
    {
        flow.setScheduler([this](int ms, std::function<void()> fire) { timers.push_back(std::make_pair(ms, fire)); });
        flow.start();
    }
    // The oldest timer still pending, which must be of ms.
    void Fire(int ms)
    {
        ASSERT_FALSE(timers.empty());
        ASSERT_EQ(ms, timers.front().first);
        std::function<void()> f = timers.front().second;
        timers.erase(timers.begin());
        f();
    }
    void Record()
    {
        ASSERT_TRUE(flow.press(100, 100));
        Fire(MicFlow::kHoldMs);
        flow.started(true);
        ports.Take();
    }
};

} // namespace

TEST(MicFlow, HoldRecordsReleaseSends)
{
    Mic m;
    EXPECT_TRUE(m.flow.press(100, 100));
    EXPECT_EQ("", m.ports.Take());
    m.Fire(MicFlow::kHoldMs);
    EXPECT_EQ("panel, start", m.ports.Take());
    EXPECT_TRUE(m.flow.recording());
    m.flow.started(true);
    m.flow.release();
    EXPECT_EQ("send, box", m.ports.Take());
    EXPECT_FALSE(m.flow.recording());
}

TEST(MicFlow, TapShakesAndHintsForOneAndAHalfSecondsAfterTheLastTap)
{
    Mic m;
    m.flow.press(100, 100);
    m.flow.release();
    EXPECT_EQ("shake, hint", m.ports.Take());
    m.Fire(MicFlow::kHoldMs);  // the press's own, dropped
    m.flow.press(100, 100);
    m.flow.release();  // again: the hint stays, 1.5 s more
    EXPECT_EQ("shake", m.ports.Take());
    m.Fire(MicFlow::kHintMs);
    EXPECT_EQ("", m.ports.Take());
    m.Fire(MicFlow::kHoldMs);
    m.Fire(MicFlow::kHintMs);
    EXPECT_EQ("no hint", m.ports.Take());
}

TEST(MicFlow, HeldDuringTheHintRecords)
{
    Mic m;
    m.flow.press(100, 100);
    m.flow.release();
    m.ports.Take();
    m.Fire(MicFlow::kHoldMs);
    m.flow.press(100, 100);
    m.Fire(MicFlow::kHintMs);  // the hint's: a press holds it
    EXPECT_EQ("", m.ports.Take());
    m.Fire(MicFlow::kHoldMs);
    EXPECT_EQ("no hint, panel, start", m.ports.Take());
}

TEST(MicFlow, SlideLeftDrops)
{
    Mic m;
    m.Record();
    m.flow.move(50, 100);
    EXPECT_EQ("up 0, left 50", m.ports.Take());
    m.flow.move(-101, 100);
    EXPECT_EQ("up 0, drop, box", m.ports.Take());
    m.flow.release();
    m.flow.move(0, 0);
    EXPECT_EQ("", m.ports.Take());
}

TEST(MicFlow, LockedRecordsOnAndTheLockingFingerDoesNothing)
{
    Mic m;
    m.Record();
    m.flow.move(100, 70);
    EXPECT_EQ("up 30, left 0", m.ports.Take());
    m.flow.move(100, 30);
    EXPECT_EQ("lock", m.ports.Take());
    EXPECT_TRUE(m.flow.locked());
    m.flow.move(-200, 30);  // the locking finger: no drop
    m.flow.release();       // nor a send
    EXPECT_EQ("", m.ports.Take());
    EXPECT_TRUE(m.flow.recording());
    // "send": a slide short of 200 goes back, a tap sends.
    EXPECT_TRUE(m.flow.press(100, 100));
    m.flow.move(60, 100);
    m.flow.release();
    EXPECT_EQ("left 40, left 0", m.ports.Take());
    m.flow.press(100, 100);
    m.flow.move(95, 100);
    m.flow.release();
    EXPECT_EQ("left 5, send, box", m.ports.Take());
}

TEST(MicFlow, LockedSlideDrops)
{
    Mic m;
    m.Record();
    m.flow.move(100, 0);
    m.flow.release();
    m.ports.Take();
    m.flow.press(100, 100);
    m.flow.move(-150, 100);
    EXPECT_EQ("drop, box", m.ports.Take());
}

TEST(MicFlow, RecorderRefused)
{
    Mic m;
    m.flow.press(100, 100);
    m.Fire(MicFlow::kHoldMs);
    m.flow.started(false);
    EXPECT_EQ("panel, start, box", m.ports.Take());
    m.flow.release();  // the finger, still down: nothing
    EXPECT_EQ("", m.ports.Take());
}

TEST(MicFlow, BusyRecorderRefusesThePress)
{
    Mic m;
    m.ports.busy = true;
    EXPECT_FALSE(m.flow.press(100, 100));
    EXPECT_TRUE(m.timers.empty());
}

TEST(MicFlow, PageGoingDropsTheRecording)
{
    Mic m;
    m.Record();
    m.flow.cancel();
    EXPECT_EQ("drop, box", m.ports.Take());
    m.flow.press(100, 100);
    m.flow.release();
    m.ports.Take();
    m.flow.cancel();
    EXPECT_EQ("no hint", m.ports.Take());
}
