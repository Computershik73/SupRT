// Host tests for supd's pure arg helpers (plan task 4). SCM behavior is on the
// device; here only the parsing the console feeds us.
#include "gtest/gtest.h"
#include "service.h"

using namespace sup::supd;

TEST(SupdArgs, CleanStripsTrailingCR)
{
    EXPECT_EQ("status", cleanArg("status\r"));
    EXPECT_EQ("status", cleanArg("  status \r\n"));
    EXPECT_EQ("", cleanArg(nullptr));
}

TEST(SupdArgs, VerbParse)
{
    EXPECT_EQ(Verb::Install, parseVerb("install"));
    EXPECT_EQ(Verb::Start, parseVerb("start"));
    EXPECT_EQ(Verb::Status, parseVerb("status"));
    EXPECT_EQ(Verb::Version, parseVerb("version"));
    EXPECT_EQ(Verb::Unknown, parseVerb("wat"));
    EXPECT_EQ(Verb::None, parseVerb(""));
}

TEST(SupdArgs, RunVerb)
{
    EXPECT_EQ(Verb::Run, parseVerb("run"));
}

// SCM hands the binary path's arguments to main(): both paths quoted, the data
// folder after the `run` verb (Package folders have no spaces, Documents can).
TEST(SupdArgs, ServiceCommandLineQuotesPaths)
{
    EXPECT_EQ(L"\"C:\\Data\\Users\\Public\\Documents\\SupRT\\supd.exe\" run \"C:\\a b\\sup\"",
              serviceCommandLine(L"C:\\Data\\Users\\Public\\Documents\\SupRT\\supd.exe", L"C:\\a b\\sup"));
}

// `supd stop` reaches a console daemon too (no SCM entry to stop): the
// console waits on a named event that stop sets. The phone has no taskkill.
TEST(SupdArgs, StopSignalsAConsole)
{
    HANDLE e = createConsoleStop();
    ASSERT_TRUE(e != NULL);
    EXPECT_EQ(WAIT_TIMEOUT, WaitForSingleObject(e, 0));
    EXPECT_TRUE(signalConsoleStop());
    EXPECT_EQ(WAIT_OBJECT_0, WaitForSingleObject(e, 0));
    CloseHandle(e);
    EXPECT_FALSE(signalConsoleStop());  // no console left to stop
}

// app.dir as cmd's echo writes it (CRLF, maybe a space); supd.fails as written,
// or damaged. A path that cannot be read is never taken for gone.
TEST(SupdArgs, AppDirFailsAndMissing)
{
    EXPECT_EQ(L"C:\Data\Programs\{X}\Install", parseAppDir("C:\Data\Programs\{X}\Install \r\n"));
    EXPECT_EQ(L"", parseAppDir(""));
    EXPECT_EQ(0, parseFails(""));
    EXPECT_EQ(2, parseFails("2\n"));
    EXPECT_EQ(1000, parseFails("99999999999999"));
    EXPECT_TRUE(missingError(ERROR_FILE_NOT_FOUND));
    EXPECT_TRUE(missingError(ERROR_PATH_NOT_FOUND));
    EXPECT_FALSE(missingError(ERROR_ACCESS_DENIED));
}
