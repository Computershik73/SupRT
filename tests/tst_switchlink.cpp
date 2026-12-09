// Services/SwitchCoreLink: the one link ControlClient keeps while the app moves
// between its own core and supd's (background setup design §4). What goes
// out goes to the current link; what comes back is heard only from it - a
// closed core's late frames must not reach ControlClient.
#include "gtest/gtest.h"

#include <string>
#include <vector>

#include "Services/SwitchCoreLink.h"

using Sup::Services::CoreLink;
using Sup::Services::SwitchCoreLink;

namespace {

struct FakeLink : CoreLink {
    std::vector<std::string> posted;
    virtual void Post(const std::string &frame) { posted.push_back(frame); }
    void Deliver(const std::string &frame)
    {
        if (_sink) _sink(frame);
    }
};

} // namespace

TEST(SwitchLink, PostGoesToTheCurrent)
{
    FakeLink a, b;
    SwitchCoreLink s;
    s.Use(a);
    s.Post("x");
    s.Use(b);
    s.Post("y");
    ASSERT_EQ(1u, a.posted.size());
    EXPECT_EQ("x", a.posted[0]);
    ASSERT_EQ(1u, b.posted.size());
    EXPECT_EQ("y", b.posted[0]);
}

TEST(SwitchLink, DropsTheOldLinksFrames)
{
    FakeLink a, b;
    SwitchCoreLink s;
    std::vector<std::string> heard;
    s.SetSink([&heard](const std::string &f) { heard.push_back(f); });
    s.Use(a);
    a.Deliver("a1");
    s.Use(b);
    a.Deliver("a2");   // the closed core's late frame
    b.Deliver("b1");
    ASSERT_EQ(2u, heard.size());
    EXPECT_EQ("a1", heard[0]);
    EXPECT_EQ("b1", heard[1]);
}
