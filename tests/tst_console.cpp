// CMD Injector's console as the app types into it (Data/cmdconsole): telnet
// bytes -> text, the markers that say a command finished, CommandRun's pacing;
// and supd's install and remove commands (Data/supdscript) - they run as
// SYSTEM, so their text is pinned here line by line.
#include "gtest/gtest.h"

#include <string>
#include <vector>

#include "Data/cmdconsole.h"
#include "Data/supdscript.h"

using namespace sup::data;

namespace {

std::string bytes(const unsigned char *b, size_t n) { return std::string(reinterpret_cast<const char *>(b), n); }

Command cmd(const char *line, bool check, int tries)
{
    Command c;
    c.line = line;
    c.check = check;
    c.tries = tries;
    return c;
}

// What cmd prints for a marker line: the expanded marker on its own row.
std::string answer(const char *kind, int n, int code)
{
    return "\r\nSUP" + std::string(kind) + std::to_string(n) + "_" + std::to_string(code) + "_\r\nC:\\>";
}

} // namespace

// Every option the server offers or asks for is refused: DO x -> WONT x,
// WILL x -> DONT x; subnegotiation is dropped; IAC IAC is a 0xFF byte.
TEST(Console, TelnetOptionsRefused)
{
    TelnetText t;
    std::string text, replies;
    const unsigned char in[] = {255, 253, 1, 'a', 255, 251, 3, 'b', 255, 250, 24, 1, 255, 240, 'c', 255, 255};
    t.feed(bytes(in, sizeof in), &text, &replies);
    const unsigned char want[] = {255, 252, 1, 255, 254, 3};
    EXPECT_EQ(bytes(want, sizeof want), replies);
    EXPECT_EQ(std::string("abc\xff"), text);
}

// A command split across reads, VT escapes (the console scraper repaints)
// dropped even when one is cut in two.
TEST(Console, EscapesDroppedAcrossReads)
{
    TelnetText t;
    std::string text, replies;
    t.feed("\x1b[2J\x1b[1;1HC:\\>ec", &text, &replies);
    t.feed("ho hi\x1b[", &text, &replies);
    t.feed("0m\r\nhi", &text, &replies);
    EXPECT_EQ("C:\\>echo hi\r\nhi", text);
    EXPECT_TRUE(replies.empty());
}

// The end marker carries the exit code; its echo shows %ERRORLEVEL% and never
// matches; an older command's marker does not match a newer one.
TEST(Console, Markers)
{
    EXPECT_EQ("echo SUPE7_%ERRORLEVEL%_", markerLine("E", 7));
    int code = -2;
    size_t at = 0, end = 0;
    const std::string screen = "C:\\>echo SUPE7_%ERRORLEVEL%_\r\nSUPE7_3_\r\nC:\\>";
    ASSERT_TRUE(findMarker(screen, "E", 7, 0, &code, &at, &end));
    EXPECT_EQ(3, code);
    EXPECT_EQ("SUPE7_3_", screen.substr(at, end - at));
    EXPECT_FALSE(findMarker(screen, "E", 8, 0, &code, &at, &end));
    EXPECT_FALSE(findMarker("echo SUPE7_%ERRORLEVEL%_", "E", 7, 0, &code, &at, &end));
    EXPECT_FALSE(findMarker("SUPE71_0_", "E", 7, 0, &code, &at, &end));   // not 7's
    EXPECT_FALSE(findMarker(screen, "E", 7, end, &code, &at, &end));      // from past it
}

// The text a command printed: between the begin marker's line and the end
// marker's, without cmd's echo of the end marker.
TEST(Console, OutputBetween)
{
    const std::string screen =
        "SUPB2_0_\r\nC:\\>supd.exe status\r\nstate=4\r\nC:\\>echo SUPE2_%ERRORLEVEL%_\r\nSUPE2_0_\r\n";
    int code = 0;
    size_t bAt = 0, bEnd = 0, eAt = 0, eEnd = 0;
    ASSERT_TRUE(findMarker(screen, "B", 2, 0, &code, &bAt, &bEnd));
    ASSERT_TRUE(findMarker(screen, "E", 2, bEnd, &code, &eAt, &eEnd));
    const std::string out = outputBetween(screen, bEnd, eAt);
    EXPECT_NE(std::string::npos, out.find("state=4"));
    EXPECT_EQ(std::string::npos, out.find("SUPE2_"));
}

// The console is probed until it answers; then each command goes alone after
// its begin marker, its end marker a tick later; a failed md is let through.
TEST(Console, RunTypesOneLineAtATime)
{
    std::vector<Command> cs;
    cs.push_back(cmd("md X", false, 1));
    cs.push_back(cmd("supd status", true, 1));
    CommandRun run(cs);
    std::string screen;
    std::vector<std::string> out = run.onTick();
    ASSERT_EQ(1u, out.size());
    EXPECT_EQ("echo SUPB1_%ERRORLEVEL%_", out[0]);
    out = run.onTick();                                  // not answered: asked again
    ASSERT_EQ(1u, out.size());
    EXPECT_EQ("echo SUPB1_%ERRORLEVEL%_", out[0]);
    screen += answer("B", 1, 0);
    out = run.onText(screen);
    ASSERT_EQ(1u, out.size());
    EXPECT_EQ("md X", out[0]);
    EXPECT_TRUE(run.onText(screen).empty());             // nothing new
    out = run.onTick();
    ASSERT_EQ(1u, out.size());
    EXPECT_EQ("echo SUPE1_%ERRORLEVEL%_", out[0]);
    screen += "\r\nA subdirectory or file X already exists." + answer("E", 1, 1);
    out = run.onText(screen);
    ASSERT_EQ(1u, out.size());
    EXPECT_EQ("echo SUPB2_%ERRORLEVEL%_", out[0]);
    ASSERT_EQ(1u, run.finished().size());
    EXPECT_EQ(1, run.finished()[0].code);
    EXPECT_NE(std::string::npos, run.finished()[0].output.find("already exists"));
    EXPECT_EQ(CommandRun::Running, run.state());
    EXPECT_TRUE(run.onTick().empty());                   // ready now: no second probe
    screen += answer("B", 2, 1);
    out = run.onText(screen);
    ASSERT_EQ(1u, out.size());
    EXPECT_EQ("supd status", out[0]);
    run.onTick();
    screen += "\r\nstate=4" + answer("E", 2, 0);
    EXPECT_TRUE(run.onText(screen).empty());
    EXPECT_EQ(CommandRun::Done, run.state());
    ASSERT_EQ(2u, run.finished().size());
    EXPECT_NE(std::string::npos, run.finished()[1].output.find("state=4"));
}

// A checked command that fails is typed again while it has tries (a supd.exe
// still stopping holds its file), with a new number; then the run fails.
TEST(Console, RunRetriesThenFails)
{
    std::vector<Command> cs;
    cs.push_back(cmd("copy a b", true, 2));
    CommandRun run(cs);
    std::string screen;
    run.onTick();
    screen += answer("B", 1, 0);
    run.onText(screen);
    run.onTick();
    screen += "\r\nThe process cannot access the file" + answer("E", 1, 1);
    EXPECT_TRUE(run.onText(screen).empty());             // the retry waits a tick
    std::vector<std::string> out = run.onTick();
    ASSERT_EQ(1u, out.size());
    EXPECT_EQ("echo SUPB2_%ERRORLEVEL%_", out[0]);
    screen += answer("B", 2, 1);
    out = run.onText(screen);
    ASSERT_EQ(1u, out.size());
    EXPECT_EQ("copy a b", out[0]);
    run.onTick();
    screen += answer("E", 2, 1);
    run.onText(screen);
    EXPECT_EQ(CommandRun::Failed, run.state());
    EXPECT_NE(std::string::npos, run.failure().find("copy a b"));
}

// A console that never answers fails the run instead of hanging it.
TEST(Console, RunTimesOut)
{
    std::vector<Command> cs;
    cs.push_back(cmd("supd status", true, 1));
    CommandRun run(cs);
    for (int i = 0; i < 1000 && run.state() == CommandRun::Running; ++i) run.onTick();
    EXPECT_EQ(CommandRun::Failed, run.state());
}

// supd's install: stop before copy (its files are locked while it runs), copy
// tried again, the service pointed at this app's data. md and stop may fail.
TEST(SupdScript, InstallLinesAndChecks)
{
    const std::vector<Command> s = installScript("C:\\Data\\Programs\\{X}\\Install",
        "C:\\Data\\Users\\DefApps\\APPDATA\\Local\\Packages\\P_1\\LocalState\\sup");
    ASSERT_EQ(8u, s.size());
    EXPECT_EQ("md \"C:\\Data\\Users\\Public\\Documents\\SupRT\"", s[0].line);
    EXPECT_EQ("md \"C:\\Data\\Users\\DefApps\\APPDATA\\Local\\Packages\\P_1\\LocalState\\sup\"", s[1].line);
    EXPECT_EQ("\"C:\\Data\\Users\\Public\\Documents\\SupRT\\supd.exe\" stop", s[2].line);
    // supd's files from the package's root, the app's own core beside it (no supd\:
    // the Release deploy's MDIL step flattens folders and lost supd\SupCore.dll).
    EXPECT_EQ("copy /y \"C:\\Data\\Programs\\{X}\\Install\\supd.exe\" \"C:\\Data\\Users\\Public\\Documents\\SupRT\\\""
              " && copy /y \"C:\\Data\\Programs\\{X}\\Install\\SupCore.dll\" \"C:\\Data\\Users\\Public\\Documents\\SupRT\\\""
              " && copy /y \"C:\\Data\\Programs\\{X}\\Install\\sqlite3.dll\" \"C:\\Data\\Users\\Public\\Documents\\SupRT\\\""
              " && copy /y \"C:\\Data\\Programs\\{X}\\Install\\cacert.pem\" \"C:\\Data\\Users\\Public\\Documents\\SupRT\\\"",
              s[3].line);
    EXPECT_EQ("echo C:\\Data\\Programs\\{X}\\Install> \"C:\\Data\\Users\\Public\\Documents\\SupRT\\app.dir\"", s[4].line);
    EXPECT_EQ("\"C:\\Data\\Users\\Public\\Documents\\SupRT\\supd.exe\" install "
              "\"C:\\Data\\Users\\DefApps\\APPDATA\\Local\\Packages\\P_1\\LocalState\\sup\"", s[5].line);
    EXPECT_EQ("\"C:\\Data\\Users\\Public\\Documents\\SupRT\\supd.exe\" start", s[6].line);
    EXPECT_EQ("\"C:\\Data\\Users\\Public\\Documents\\SupRT\\supd.exe\" status", s[7].line);
    EXPECT_FALSE(s[0].check);
    EXPECT_FALSE(s[1].check);
    EXPECT_FALSE(s[2].check);
    EXPECT_TRUE(s[3].check);
    EXPECT_EQ(10, s[3].tries);
    EXPECT_TRUE(s[4].check);
    EXPECT_TRUE(s[5].check);
    EXPECT_TRUE(s[6].check);
    EXPECT_TRUE(s[7].check);
}

// Removing tolerates what is gone already; the folder still there is the
// failure (rd leaves ERRORLEVEL 0 on files it could not delete).
TEST(SupdScript, RemoveScriptToleratesWhatIsGone)
{
    const std::vector<Command> s = removeScript();
    ASSERT_EQ(3u, s.size());
    EXPECT_EQ("\"C:\\Data\\Users\\Public\\Documents\\SupRT\\supd.exe\" stop", s[0].line);
    EXPECT_EQ("\"C:\\Data\\Users\\Public\\Documents\\SupRT\\supd.exe\" remove", s[1].line);
    EXPECT_EQ("rd /s /q \"C:\\Data\\Users\\Public\\Documents\\SupRT\" & if exist "
              "\"C:\\Data\\Users\\Public\\Documents\\SupRT\\\" (cmd /c exit 1) else (cmd /c exit 0)", s[2].line);
    EXPECT_FALSE(s[0].check);
    EXPECT_FALSE(s[1].check);
    EXPECT_TRUE(s[2].check);
    EXPECT_EQ(10, s[2].tries);
}

// The console's code page is unknown: a path it could garble gives no script.
TEST(SupdScript, InstallScriptRefusesNonAscii)
{
    EXPECT_TRUE(installScript("C:\\Data\\\xd0\x9f", "C:\\x").empty());
    EXPECT_TRUE(installScript("C:\\x", "C:\\Data\\\xd0\x9f").empty());
}
