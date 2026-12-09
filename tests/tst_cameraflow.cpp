// CallVideo's camera steps (Data/cameraflow.h): a stop or a switch whenever it
// comes, keyframe restarts at most once in 2 s.

#include <gtest/gtest.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "Data/cameraflow.h"

using sup::data::CameraFlow;

namespace {

struct Ports : sup::data::CameraPorts
{
    std::vector<std::string> log;
    bool want;
    uint64_t now;
    Ports() : want(true), now(100000) {}
    void open(const std::string &id, bool front) override { log.push_back("open " + id + (front ? " front" : " back")); }
    void startRecord() override { log.push_back("record"); }
    void stopRecord() override { log.push_back("stop record"); }
    bool startPreview() override
    {
        log.push_back("preview");
        return true;
    }
    void stopPreview() override { log.push_back("stop preview"); }
    void detachPreview() override { log.push_back("detach"); }
    void release() override { log.push_back("release"); }
    bool keyWanted() override { return want; }
    uint64_t nowMs() override { return now; }

    std::string Take()
    {
        std::string s;
        for (size_t i = 0; i < log.size(); ++i)
            s += (i ? ", " : "") + log[i];
        log.clear();
        return s;
    }
};

struct Cam
{
    Ports ports;
    CameraFlow flow;
    std::vector<std::pair<int, std::function<void()> > > timers;
    Cam() : flow(ports)
    {
        flow.setScheduler([this](int ms, std::function<void()> fire) { timers.push_back(std::make_pair(ms, fire)); });
        flow.start();
        ports.Take();
    }
    // Open and recording, the preview shown.
    void Run()
    {
        flow.element(true);
        flow.startCamera("c1", true);
        flow.opened();
        flow.recordStarted(true);
        ports.Take();
    }
};

} // namespace

TEST(CameraFlow, OpensRecordsAndPreviews)
{
    Cam c;
    c.flow.element(true);
    c.flow.startCamera("c1", true);
    EXPECT_EQ("open c1 front", c.ports.Take());
    c.flow.opened();
    EXPECT_EQ("preview, record", c.ports.Take());
    c.flow.recordStarted(true);
    EXPECT_TRUE(c.flow.in(&CameraFlow::Recording));
}

TEST(CameraFlow, NoPreviewWithoutAnElementUntilOneComes)
{
    Cam c;
    c.flow.startCamera("c1", true);
    c.flow.opened();
    EXPECT_EQ("open c1 front, record", c.ports.Take());
    c.flow.element(true);
    c.flow.element(true);
    EXPECT_EQ("preview", c.ports.Take());  // once
}

TEST(CameraFlow, StopWhileOpeningWaitsForTheOpen)
{
    Cam c;
    c.flow.startCamera("c1", true);
    c.flow.stopCamera();
    c.ports.Take();
    c.flow.opened();
    EXPECT_EQ("record", c.ports.Take());  // the start in flight is let finish
    c.flow.recordStarted(true);
    EXPECT_EQ("stop record", c.ports.Take());
    c.flow.recordStopped();
    EXPECT_EQ("release", c.ports.Take());  // no preview was shown: none stopped
    EXPECT_TRUE(c.flow.in(&CameraFlow::Off));
}

TEST(CameraFlow, StopWhileStartingNeverClosesUnderTheStart)
{
    Cam c;
    c.flow.element(true);
    c.flow.startCamera("c1", true);
    c.flow.opened();
    c.ports.Take();
    c.flow.stopCamera();  // the recording's start has not answered
    EXPECT_EQ("", c.ports.Take());
    c.flow.recordStarted(true);
    EXPECT_EQ("stop record", c.ports.Take());
    c.flow.recordStopped();
    EXPECT_EQ("stop preview", c.ports.Take());
    c.flow.previewStopped();
    EXPECT_EQ("release", c.ports.Take());
}

TEST(CameraFlow, SwitchClosesThenOpensTheOther)
{
    Cam c;
    c.Run();
    c.flow.startCamera("c1", true);  // the same: nothing
    EXPECT_EQ("", c.ports.Take());
    c.flow.startCamera("c1", false);
    EXPECT_EQ("stop record", c.ports.Take());
    c.flow.recordStopped();
    c.flow.previewStopped();
    EXPECT_EQ("stop preview, release, open c1 back", c.ports.Take());
    EXPECT_FALSE(c.flow.front());
}

TEST(CameraFlow, OnAndOffQuicklyEndsWhereTheLastTapSaid)
{
    Cam c;
    c.flow.startCamera("c1", true);
    c.flow.stopCamera();
    c.flow.startCamera("c1", true);
    c.flow.opened();
    c.flow.recordStarted(true);
    c.flow.recordStopped();
    c.flow.previewStopped();
    c.ports.Take();
    EXPECT_TRUE(c.flow.in(&CameraFlow::Opening));  // closed for the stop, opened again for the last start
}

TEST(CameraFlow, AFailedOpenLeavesItOff)
{
    Cam c;
    c.flow.startCamera("c1", true);
    c.flow.openFailed();
    EXPECT_EQ("open c1 front, release", c.ports.Take());
    EXPECT_TRUE(c.flow.in(&CameraFlow::Off));
}

TEST(CameraFlow, ARecordingThatDidNotStartKeepsThePreview)
{
    Cam c;
    c.flow.element(true);
    c.flow.startCamera("c1", true);
    c.flow.opened();
    c.flow.recordStarted(false);
    c.ports.Take();
    EXPECT_TRUE(c.flow.in(&CameraFlow::Still));
    c.flow.stopCamera();
    EXPECT_EQ("stop preview", c.ports.Take());
}

TEST(CameraFlow, KeyframeRestartsOnceInTwoSeconds)
{
    Cam c;
    c.Run();
    c.flow.key("c1");
    EXPECT_EQ("stop record", c.ports.Take());
    c.flow.recordStopped();
    c.flow.recordStarted(true);
    EXPECT_EQ("record", c.ports.Take());
    c.ports.now += 500;
    c.flow.key("c1");
    c.flow.key("c1");
    EXPECT_EQ("", c.ports.Take());
    ASSERT_EQ(1u, c.timers.size());  // held for the rest of the 2 s
    EXPECT_EQ(1500, c.timers[0].first);
    c.timers[0].second();
    EXPECT_EQ("stop record", c.ports.Take());
}

TEST(CameraFlow, AHeldKeyframeAnsweredMeanwhileIsDropped)
{
    Cam c;
    c.Run();
    c.flow.key("c1");
    c.flow.recordStopped();
    c.flow.recordStarted(true);
    c.ports.now += 500;
    c.flow.key("c1");
    c.ports.Take();
    c.ports.want = false;  // an IDR of the encoder's own
    c.timers[0].second();
    EXPECT_EQ("", c.ports.Take());
    EXPECT_TRUE(c.flow.in(&CameraFlow::Recording));
    EXPECT_FALSE(c.flow.in(&CameraFlow::KeyHeld));
}

TEST(CameraFlow, AHeldKeyframeGoesWithTheCamera)
{
    Cam c;
    c.Run();
    c.flow.key("c1");
    c.flow.recordStopped();
    c.flow.recordStarted(true);
    c.ports.now += 500;
    c.flow.key("c1");
    c.flow.stopCamera();
    c.ports.Take();
    c.timers[0].second();  // the state that asked was left
    EXPECT_EQ("", c.ports.Take());
}

TEST(CameraFlow, ElementGoingStopsThePreviewFirst)
{
    Cam c;
    c.Run();
    c.flow.element(false);
    EXPECT_EQ("detach", c.ports.Take());
    EXPECT_FALSE(c.flow.previewing());
    c.flow.element(true);
    EXPECT_EQ("preview", c.ports.Take());
}
