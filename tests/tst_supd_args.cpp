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
