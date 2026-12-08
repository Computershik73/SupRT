// The setup wizard's modes (Data/wizardflow.h): the intro and the network's
// check, a step at a time, "no network" and back, supd's install, the end.

#include <gtest/gtest.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "Data/wizardflow.h"

using sup::data::SetupStep;
using sup::data::WizardFlow;

namespace {

struct Ports : sup::data::WizardPorts
{
    std::vector<std::string> log;
    bool up;
    Ports() : up(true) {}
    void Note(const std::string &s) { log.push_back(s); }
    void intro() override { Note("intro"); }
    void spinner(bool on) override { Note(on ? "ring" : "no ring"); }
    bool online() override { return up; }
    void reveal(bool on, int step) override { Note(std::string(on ? "reveal " : "reveal offline ") + std::to_string(step)); }
    void palette(bool on) override { Note(on ? "sup colours" : "error colours"); }
    void slide(int from, int to) override { Note("slide " + std::to_string(from) + ">" + std::to_string(to)); }
    void enterLogin() override { Note("login"); }
    void probeInjector() override { Note("probe"); }
    void saveLanguage() override { Note("language"); }
    void beginBackground() override { Note("install"); }
    void leaveBackground() override { Note("rollback"); }
    void skipBackground() override { Note("skip"); }
    void backgroundDone() override { Note("installed"); }
    void finish() override { Note("finish"); }
    std::string Take()
    {
        std::string s;
        for (size_t i = 0; i < log.size(); ++i)
            s += (i ? ", " : "") + log[i];
        log.clear();
        return s;
    }
};

struct Wizard
{
    Ports ports;
    WizardFlow flow;
    std::vector<std::pair<int, std::function<void()> > > timers;
    explicit Wizard(SetupStep first = SetupStep::Language) : flow(ports)
    {
        flow.setScheduler([this](int ms, std::function<void()> fire) { timers.push_back(std::make_pair(ms, fire)); });
        flow.open(int(first));
        flow.start();
    }
    // The last timer asked for, which must be of ms.
    void Fire(int ms)
    {
        ASSERT_FALSE(timers.empty());
        ASSERT_EQ(ms, timers.back().first);
        std::function<void()> f = timers.back().second;
        timers.pop_back();
        f();
    }
    void Reveal()
    {
        Fire(WizardFlow::kIntroMs);
        Fire(WizardFlow::kCheckMs);
        ports.Take();
    }
    void Settle() { Fire(WizardFlow::kSlideMs); }
};

} // namespace

TEST(WizardFlow, IntroChecksThenReveals)
{
    Wizard w;
    EXPECT_EQ("intro", w.ports.Take());
    w.Fire(WizardFlow::kIntroMs);
    EXPECT_EQ("ring", w.ports.Take());
    EXPECT_FALSE(w.flow.shown());
    w.flow.network(false);  // the intro's own check decides
    w.Fire(WizardFlow::kCheckMs);
    EXPECT_EQ("no ring, reveal 0", w.ports.Take());
    EXPECT_TRUE(w.flow.shown());
}

TEST(WizardFlow, RevealedOnTheLoginStepLogsIn)
{
    Wizard w(SetupStep::Signin);
    w.flow.go(int(SetupStep::Qr));  // not yet on screen: nothing
    w.Fire(WizardFlow::kIntroMs);
    w.Fire(WizardFlow::kCheckMs);
    EXPECT_EQ("intro, ring, no ring, reveal 3", w.ports.Take());
    w.flow.go(int(SetupStep::Qr));
    EXPECT_EQ("slide 3>4, login", w.ports.Take());
}

TEST(WizardFlow, NoNetworkAtTheCheck)
{
    Wizard w;
    w.ports.up = false;
    w.Fire(WizardFlow::kIntroMs);
    w.Fire(WizardFlow::kCheckMs);
    EXPECT_EQ("intro, ring, no ring, reveal offline 6", w.ports.Take());
    EXPECT_FALSE(w.flow.back());  // the system's: the app closes
    w.flow.retry();
    w.Fire(WizardFlow::kCheckMs);
    EXPECT_EQ("ring, no ring", w.ports.Take());  // still none
    w.ports.up = true;
    w.flow.retry();
    w.flow.retry();  // one check at a time
    w.Fire(WizardFlow::kCheckMs);
    EXPECT_EQ("ring, no ring, sup colours, slide 6>0", w.ports.Take());
    EXPECT_EQ(0, w.flow.step());
}

TEST(WizardFlow, TapsWhileSlidingAreDropped)
{
    Wizard w;
    w.Reveal();
    w.flow.next();
    EXPECT_EQ("language, slide 0>1, probe", w.ports.Take());
    w.flow.skipBackground();  // on the step going
    w.flow.next();
    EXPECT_EQ("", w.ports.Take());
    EXPECT_TRUE(w.flow.back());  // the key is ours; the step stays
    EXPECT_EQ("", w.ports.Take());
    w.Settle();
    w.flow.skipBackground();
    EXPECT_EQ("skip, slide 1>3", w.ports.Take());
    w.Settle();
    w.flow.next();  // only the language step has "next"
    EXPECT_EQ("", w.ports.Take());
    EXPECT_TRUE(w.flow.back());
    EXPECT_EQ("slide 3>1, probe", w.ports.Take());
}

TEST(WizardFlow, FirstStepBackIsTheSystems)
{
    Wizard w;
    w.Reveal();
    EXPECT_FALSE(w.flow.back());
    EXPECT_EQ("", w.ports.Take());
}

TEST(WizardFlow, NetworkGoneAndBack)
{
    Wizard w(SetupStep::Signin);
    w.Reveal();
    w.flow.go(int(SetupStep::Phone));
    w.ports.Take();
    w.flow.network(false);  // mid-slide too
    EXPECT_EQ("error colours, slide 5>6", w.ports.Take());
    EXPECT_EQ(int(WizardFlow::kOffline), w.flow.step());  // a copy: no definition to odr-use
    w.flow.network(false);
    w.flow.go(int(SetupStep::Qr));
    EXPECT_EQ("", w.ports.Take());
    w.flow.network(true);
    EXPECT_EQ("sup colours, slide 6>5, login", w.ports.Take());
    EXPECT_EQ(int(SetupStep::Phone), w.flow.step());
}

TEST(WizardFlow, NetworkBackDuringARecheck)
{
    Wizard w;
    w.ports.up = false;
    w.Fire(WizardFlow::kIntroMs);
    w.Fire(WizardFlow::kCheckMs);
    w.flow.retry();
    w.ports.Take();
    w.flow.network(true);
    EXPECT_EQ("no ring, sup colours, slide 6>0", w.ports.Take());
    w.Fire(WizardFlow::kSlideMs);
    w.Fire(WizardFlow::kCheckMs);  // the recheck's, late: dropped
    EXPECT_EQ("", w.ports.Take());
}

TEST(WizardFlow, BackgroundInstall)
{
    Wizard w;
    w.Reveal();
    w.flow.next();
    w.Settle();
    w.ports.Take();
    w.flow.enableBackground();
    EXPECT_EQ("slide 1>2, install", w.ports.Take());
    w.flow.network(false);  // the install goes on offline
    EXPECT_EQ("", w.ports.Take());
    EXPECT_TRUE(w.flow.back());  // mid-slide: ours, no rollback yet
    EXPECT_EQ("", w.ports.Take());
    w.Settle();
    EXPECT_TRUE(w.flow.back());
    EXPECT_EQ("rollback", w.ports.Take());
    w.flow.backgroundFinished(false);
    EXPECT_EQ("slide 2>1, probe", w.ports.Take());
}

TEST(WizardFlow, InstallEndingMidSlideWaits)
{
    Wizard w;
    w.Reveal();
    w.flow.next();
    w.Settle();
    w.flow.enableBackground();
    w.ports.Take();
    w.flow.backgroundFinished(true);  // before the install step has come in
    EXPECT_EQ("", w.ports.Take());
    w.Settle();
    EXPECT_EQ("installed, slide 2>3", w.ports.Take());
}

TEST(WizardFlow, SignedInFinishesOnce)
{
    Wizard w;
    w.flow.signedIn();  // even before the intro's check
    EXPECT_EQ("intro, finish", w.ports.Take());
    w.Fire(WizardFlow::kIntroMs);  // dropped: the intro was left
    w.flow.signedIn();
    w.flow.next();
    EXPECT_FALSE(w.flow.back());
    EXPECT_EQ("", w.ports.Take());
}
