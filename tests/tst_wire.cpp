// Shared/wire against itself: what one side encodes the other decodes. Sup's
// tst_wire comes over in phase 1; these are SupRT's own frames.

#include <gtest/gtest.h>

#include "wire/protocol.h"

namespace w = sup::wire;

namespace {

w::Frame onlyFrame(const std::string &bytes)
{
    w::FrameBuffer buf;
    buf.append(bytes.data(), bytes.size());
    w::Frame f;
    EXPECT_TRUE(buf.next(&f));
    return f;
}

}  // namespace

TEST(Wire, SelfTestRoundTrip)
{
    w::Frame f = onlyFrame(w::encode(7, w::SelfTest()));
    EXPECT_EQ(f.type, w::Type::SelfTest);
    EXPECT_EQ(f.reqId, 7u);
    EXPECT_TRUE(f.body.empty());
}

TEST(Wire, SelfTestReportRoundTrip)
{
    w::SelfTestReport r;
    r.text = "exception ok\ntls FAIL timeout\n";
    w::Frame f = onlyFrame(w::encode(9, r));
    EXPECT_EQ(f.type, w::Type::SelfTestReport);
    EXPECT_EQ(f.reqId, 9u);
    w::SelfTestReport back;
    w::decode(f.body, back);
    EXPECT_EQ(back.text, r.text);
}

TEST(Wire, SelfTestReportTruncatedThrows)
{
    w::SelfTestReport r;
    r.text = "abc";
    w::Frame f = onlyFrame(w::encode(1, r));
    w::SelfTestReport back;
    EXPECT_THROW(w::decode(f.body.substr(0, f.body.size() - 1), back), w::Error);
}
