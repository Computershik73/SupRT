// SupCore/host/selftest.cpp on the host: the checks that need no network pass
// here, and a check that throws becomes a FAIL line instead of an escape.

#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "host/selftest.h"

using namespace sup::host;

TEST(SelfTest, ExceptionThreadEntropyPassOnHost)
{
    EXPECT_TRUE(runCheck("exception", checkException).ok);
    EXPECT_TRUE(runCheck("thread", checkThread).ok);
    EXPECT_TRUE(runCheck("entropy", checkEntropy).ok);
}

TEST(SelfTest, RunCheckReportsThrowAsFail)
{
    Check c = runCheck("tls", []() -> std::string { throw std::runtime_error("no route"); });
    EXPECT_FALSE(c.ok);
    EXPECT_EQ(c.detail.rfind("no route", 0), 0u);
}

TEST(SelfTest, FormatReport)
{
    std::vector<Check> v = {{"exception", true, "caught (0 ms)"}, {"tls", false, "timeout (15000 ms)"}};
    EXPECT_EQ(formatReport(v), "exception ok caught (0 ms)\ntls FAIL timeout (15000 ms)\n");
}
