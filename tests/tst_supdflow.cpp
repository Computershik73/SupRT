// Installing and removing supd (Data/supdflow.h): auto, by hand, stopped,
// rolled back, removed, Back at every step.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "Data/supdflow.h"

using sup::data::SupdFlow;
using sup::data::SupdLook;

namespace {

const char *const kLooks[] = { "choose", "installing", "waiting", "by hand", "rolling back", "remove by hand" };

std::string Key(const wchar_t *key)
{
    std::string s;
    for (; key != nullptr && *key; ++key)
        s += char(*key);
    return s;
}

struct Ports : sup::data::SupdPorts
{
    std::vector<std::string> log;
    bool typable;
    bool anyCopied;
    Ports() : typable(true), anyCopied(false) {}
    void Note(const std::string &s) { log.push_back(s); }
    void show(SupdLook look, const wchar_t *hint, const wchar_t *problem) override
    {
        std::string s = kLooks[int(look)];
        if (problem != nullptr)
            s += " (" + Key(problem) + ")";
        (void) hint;
        Note(s);
    }
    bool canInstall() override { return typable; }
    void toPipe() override { Note("to pipe"); }
    void toCore() override { Note("to core"); }
    void runInstall() override { Note("install"); }
    void runRemove() override { Note("remove"); }
    void stopRun() override { Note("stop"); }
    void waitUp() override { Note("wait up"); }
    void waitGone() override { Note("wait gone"); }
    void byHand(bool remove) override { Note(remove ? "remove commands" : "install commands"); }
    void showCommands() override {}
    bool copied() override { return anyCopied; }
    void background(bool on) override { Note(on ? "background on" : "background off"); }
    void finished(bool ok) override { Note(ok ? "finished" : "finished false"); }
    std::string Take()
    {
        std::string s;
        for (size_t i = 0; i < log.size(); ++i)
            s += (i ? ", " : "") + log[i];
        log.clear();
        return s;
    }
};

struct Install
{
    Ports ports;
    SupdFlow flow;
    Install() : flow(ports) { flow.start(); }
};

} // namespace

TEST(SupdFlow, AutoInstall)
{
    Install s;
    s.flow.begin(true);
    EXPECT_EQ("choose", s.ports.Take());
    s.flow.autoInstall();
    EXPECT_EQ("installing, to pipe", s.ports.Take());
    s.flow.piped(true);
    EXPECT_EQ("install", s.ports.Take());
    s.flow.ran(true, true);
    EXPECT_EQ("waiting, wait up", s.ports.Take());
    s.flow.waited(true);
    EXPECT_EQ("background on, finished", s.ports.Take());
    EXPECT_TRUE(s.flow.idle());
}

TEST(SupdFlow, NoInjectorRollsBackToTheChoice)
{
    Install s;
    s.flow.begin(true);
    s.flow.autoInstall();
    s.flow.piped(true);
    s.ports.Take();
    s.flow.ran(false, false);  // nothing typed: only the core back
    EXPECT_EQ("rolling back, to core", s.ports.Take());
    s.flow.cored(true);
    EXPECT_EQ("choose (SupBgNoInjector)", s.ports.Take());
}

TEST(SupdFlow, StoppedRunRemovesWithoutAProblem)
{
    Install s;
    s.flow.begin(true);
    s.flow.autoInstall();
    s.flow.piped(true);
    s.ports.Take();
    s.flow.stop();
    EXPECT_EQ("stop", s.ports.Take());
    s.flow.ran(false, true);
    EXPECT_EQ("rolling back, remove", s.ports.Take());
    s.flow.ran(true, true);
    s.flow.waited(true);
    s.flow.cored(true);
    EXPECT_EQ("wait gone, to core, choose", s.ports.Take());
}

TEST(SupdFlow, BackWhileTheCoreMovesWaitsThenFinishesFalse)
{
    Install s;
    s.flow.begin(true);
    s.flow.autoInstall();
    s.flow.leave();
    s.flow.piped(true);
    EXPECT_EQ("choose, installing, to pipe, stop, rolling back, to core", s.ports.Take());
    s.flow.cored(true);
    EXPECT_EQ("finished false", s.ports.Take());
}

TEST(SupdFlow, ByHand)
{
    Install s;
    s.flow.begin(true);
    s.flow.manualInstall();
    s.flow.piped(true);
    EXPECT_EQ("choose, installing, to pipe, install commands, by hand", s.ports.Take());
    EXPECT_TRUE(s.flow.manual());
    s.flow.done();
    s.flow.waited(false);  // no supd yet: the commands again, and why
    EXPECT_EQ("waiting, wait up, by hand (SupBgNoDaemon)", s.ports.Take());
    s.flow.done();
    s.flow.waited(true);
    EXPECT_EQ("waiting, wait up, background on, finished", s.ports.Take());
}

TEST(SupdFlow, BackByHandWithNothingCopiedOnlyMovesTheCoreBack)
{
    Install s;
    s.flow.begin(true);
    s.flow.manualInstall();
    s.flow.piped(true);
    s.ports.Take();
    s.flow.leave();
    EXPECT_EQ("rolling back, to core", s.ports.Take());
    s.flow.cored(true);
    EXPECT_EQ("finished false", s.ports.Take());
}

TEST(SupdFlow, PathNotTypable)
{
    Install s;
    s.ports.typable = false;
    s.flow.begin(true);
    s.flow.autoInstall();
    EXPECT_EQ("choose, choose (SupBgCommandFailed)", s.ports.Take());
}

TEST(SupdFlow, Removal)
{
    Install s;
    s.flow.begin(false);
    EXPECT_EQ("rolling back, remove", s.ports.Take());
    s.flow.ran(true, true);
    s.flow.waited(true);
    s.flow.cored(true);
    EXPECT_EQ("wait gone, to core, background off, finished", s.ports.Take());
}

TEST(SupdFlow, FailedRemovalByHandAndBack)
{
    Install s;
    s.flow.begin(false);
    s.flow.ran(false, true);
    EXPECT_EQ("rolling back, remove, remove commands, remove by hand (SupBgRemoveFailed)", s.ports.Take());
    s.flow.done();
    s.flow.waited(false);
    EXPECT_EQ("waiting, wait gone, remove commands, remove by hand (SupBgRemoveFailed)", s.ports.Take());
    s.flow.leave();  // the removal did not happen: the background stays on
    EXPECT_EQ("finished false", s.ports.Take());
}

TEST(SupdFlow, FailedInstallRemovalByHandBackRemovesAgain)
{
    Install s;
    s.flow.begin(true);
    s.flow.autoInstall();
    s.flow.piped(true);
    s.flow.ran(true, true);
    s.flow.waited(false);  // no supd: removed again
    s.flow.ran(false, true);
    s.ports.Take();
    s.flow.leave();
    EXPECT_EQ("rolling back, remove", s.ports.Take());
    s.flow.ran(true, true);
    s.flow.waited(true);
    s.flow.cored(true);
    EXPECT_EQ("wait gone, to core, finished false", s.ports.Take());
}

TEST(SupdFlow, BeginWhileRunningIsIgnored)
{
    Install s;
    s.flow.begin(true);
    s.flow.autoInstall();
    s.ports.Take();
    s.flow.begin(false);
    EXPECT_EQ("", s.ports.Take());
}
