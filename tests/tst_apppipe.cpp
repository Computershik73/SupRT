// Host test of both ends of the daemon's channel together (plan task 6): the
// app's Sup/Platform/NamedPipe (plain Win32, compiled here by llvm-mingw) and
// supd's PipeClient. Outside an app container the server's DACL is SYSTEM +
// this user, in the global namespace; the namespace and the package half are
// the device's to check.
#include <windows.h>

#include <condition_variable>
#include <mutex>
#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "Platform/NamedPipe.h"
#include "pipeclient.h"

using Sup::Native::PipeServer;
using sup::ipc::PipeClient;

namespace {

struct Inbox {
    std::mutex m;
    std::condition_variable cv;
    std::vector<std::string> frames;
    void push(const std::string &f)
    {
        std::lock_guard<std::mutex> lk(m);
        frames.push_back(f);
        cv.notify_all();
    }
    bool waitFor(size_t n)
    {
        std::unique_lock<std::mutex> lk(m);
        return cv.wait_for(lk, std::chrono::seconds(5), [&] { return frames.size() >= n; });
    }
};

std::wstring tempDir()
{
    wchar_t dir[MAX_PATH];
    GetTempPathW(MAX_PATH, dir);
    return std::wstring(dir) + L"sup-apppipe-" + std::to_wstring(GetCurrentProcessId());
}

std::string readFile(const std::wstring &path)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return std::string();
    char buf[512];
    DWORD n = 0;
    ReadFile(h, buf, sizeof buf, &n, NULL);
    CloseHandle(h);
    return std::string(buf, n);
}

bool dialSoon(PipeClient &c, const std::wstring &name)
{
    for (int i = 0; i < 100; ++i) {
        if (c.dial(name)) return true;
        Sleep(20);   // the server re-arms ConnectNamedPipe after a drop
    }
    return false;
}

bool connectedSoon(const PipeServer &s, bool want)
{
    for (int i = 0; i < 100; ++i) {
        if (s.Connected() == want) return true;
        Sleep(20);
    }
    return false;
}

} // namespace

TEST(AppPipe, GreetingFirstQueueKeptBothWays)
{
    const std::wstring name = L"sup-apppipe-test-" + std::to_wstring(GetCurrentProcessId());
    const std::wstring announce = tempDir() + L"\\sup\\ui\\ui.pipe";
    EXPECT_EQ(L"", PipeServer::LocalNamespace());   // a desktop process: global namespace

    Inbox app;
    PipeServer server;
    server.Greet(0, "hello");
    server.Greet(1, "fg-on");
    server.Send("queued-before-daemon");
    ASSERT_TRUE(server.Listen(name, announce, [&](const std::string &f) { app.push(f); }));
    EXPECT_EQ(std::string(name.begin(), name.end()), readFile(announce));

    Inbox daemon;
    PipeClient client;
    client.onFrame = [&](const std::string &f) { daemon.push(f); };
    ASSERT_TRUE(dialSoon(client, name));
    ASSERT_TRUE(daemon.waitFor(3));
    EXPECT_EQ("hello", daemon.frames[0]);
    EXPECT_EQ("fg-on", daemon.frames[1]);
    EXPECT_EQ("queued-before-daemon", daemon.frames[2]);

    ASSERT_TRUE(client.send("from-daemon"));
    ASSERT_TRUE(app.waitFor(1));
    EXPECT_EQ("from-daemon", app.frames[0]);

    // A greeting replaced while connected goes out now, too.
    server.Greet(1, "fg-off");
    ASSERT_TRUE(daemon.waitFor(4));
    EXPECT_EQ("fg-off", daemon.frames[3]);

    // The daemon restarts: the new connection handshakes again, in order,
    // with the latest of each.
    client.close();
    ASSERT_TRUE(dialSoon(client, name));
    ASSERT_TRUE(daemon.waitFor(6));
    EXPECT_EQ("hello", daemon.frames[4]);
    EXPECT_EQ("fg-off", daemon.frames[5]);
    client.close();
}

TEST(AppPipe, ConnectedFollowsTheDaemon)
{
    const std::wstring name = L"sup-apppipe-conn-" + std::to_wstring(GetCurrentProcessId());
    PipeServer server;
    ASSERT_TRUE(server.Listen(name, tempDir() + L"\\conn.pipe", [](const std::string &) {}));
    EXPECT_FALSE(server.Connected());

    PipeClient client;
    ASSERT_TRUE(dialSoon(client, name));
    EXPECT_TRUE(connectedSoon(server, true));
    client.close();
    EXPECT_TRUE(connectedSoon(server, false));
}

// The app switches back to its own core and later to supd again (background
// setup design §4): Close drops the daemon, takes the announce file away so
// it stops dialling, and the same server serves the same name again - with
// the greeting.
TEST(AppPipe, ServesAgainAfterClose)
{
    const std::wstring name = L"sup-apppipe-again-" + std::to_wstring(GetCurrentProcessId());
    const std::wstring announce = tempDir() + L"\\again.pipe";
    PipeServer server;
    server.Greet(0, "hello");
    ASSERT_TRUE(server.Listen(name, announce, [](const std::string &) {}));

    Inbox first;
    PipeClient a;
    a.onFrame = [&](const std::string &f) { first.push(f); };
    ASSERT_TRUE(dialSoon(a, name));
    ASSERT_TRUE(first.waitFor(1));

    server.Close();
    EXPECT_EQ(WAIT_OBJECT_0, WaitForSingleObject(a.brokenEvent(), 5000));
    EXPECT_EQ(INVALID_FILE_ATTRIBUTES, GetFileAttributesW(announce.c_str()));
    EXPECT_FALSE(server.Connected());
    a.close();

    ASSERT_TRUE(server.Listen(name, announce, [](const std::string &) {}));
    EXPECT_EQ(std::string(name.begin(), name.end()), readFile(announce));
    Inbox second;
    PipeClient b;
    b.onFrame = [&](const std::string &f) { second.push(f); };
    ASSERT_TRUE(dialSoon(b, name));
    ASSERT_TRUE(second.waitFor(1));
    EXPECT_EQ("hello", second.frames[0]);
    b.close();
}

TEST(AppPipe, SecondServerOnTheNameRefused)
{
    const std::wstring name = L"sup-apppipe-dup-" + std::to_wstring(GetCurrentProcessId());
    const std::wstring announce = tempDir() + L"\\dup.pipe";
    PipeServer a, b;
    ASSERT_TRUE(a.Listen(name, announce, [](const std::string &) {}));
    EXPECT_FALSE(b.Listen(name, announce, [](const std::string &) {}));
}
