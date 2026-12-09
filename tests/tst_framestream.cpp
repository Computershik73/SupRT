// Host tests for sup::ipc::FrameStream (plan task 2): length-prefixed framing
// over a byte stream, shared by the app (pipe server) and the daemon (client).
#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "ipc/framestream.h"

using sup::ipc::FrameStream;

namespace {
std::vector<std::string> collect(FrameStream &fs)
{
    std::vector<std::string> out;
    fs.onFrame = [&out](const std::string &f) { out.push_back(f); };
    return out;
}
void feed(FrameStream &fs, const std::string &bytes)
{
    fs.feed(reinterpret_cast<const unsigned char *>(bytes.data()), bytes.size());
}
}

TEST(FrameStream, OneFrameRoundTrip)
{
    FrameStream fs;
    std::vector<std::string> got;
    fs.onFrame = [&got](const std::string &f) { got.push_back(f); };
    feed(fs, FrameStream::wrap("hello"));
    ASSERT_EQ(1u, got.size());
    EXPECT_EQ("hello", got[0]);
    EXPECT_TRUE(fs.ok());
}

TEST(FrameStream, SplitAcrossReads)
{
    FrameStream fs;
    std::vector<std::string> got;
    fs.onFrame = [&got](const std::string &f) { got.push_back(f); };
    const std::string wrapped = FrameStream::wrap("hello world");
    for (size_t i = 0; i < wrapped.size(); ++i)
        fs.feed(reinterpret_cast<const unsigned char *>(wrapped.data() + i), 1);
    ASSERT_EQ(1u, got.size());
    EXPECT_EQ("hello world", got[0]);
}

TEST(FrameStream, TwoFramesOneChunk)
{
    FrameStream fs;
    std::vector<std::string> got;
    fs.onFrame = [&got](const std::string &f) { got.push_back(f); };
    feed(fs, FrameStream::wrap("a") + FrameStream::wrap("bb"));
    ASSERT_EQ(2u, got.size());
    EXPECT_EQ("a", got[0]);
    EXPECT_EQ("bb", got[1]);
}

TEST(FrameStream, OversizeLengthResetsAndNotOk)
{
    FrameStream fs;
    int calls = 0;
    fs.onFrame = [&calls](const std::string &) { ++calls; };
    const uint32_t bad = FrameStream::kMaxFrame + 1u;
    std::string hdr(4, '\0');
    hdr[0] = static_cast<char>(bad & 0xff);
    hdr[1] = static_cast<char>((bad >> 8) & 0xff);
    hdr[2] = static_cast<char>((bad >> 16) & 0xff);
    hdr[3] = static_cast<char>((bad >> 24) & 0xff);
    feed(fs, hdr);
    EXPECT_EQ(0, calls);
    EXPECT_FALSE(fs.ok());
}

TEST(FrameStream, EmptyFrameAllowed)
{
    FrameStream fs;
    std::vector<std::string> got;
    fs.onFrame = [&got](const std::string &f) { got.push_back(f); };
    feed(fs, FrameStream::wrap(""));
    ASSERT_EQ(1u, got.size());
    EXPECT_EQ("", got[0]);
}
