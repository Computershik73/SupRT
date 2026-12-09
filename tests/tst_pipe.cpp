// Host test for the named-pipe transport (plan task 3), daemon side. The app's
// real PipeServer is MSVC/WinRT and is verified on device; here a minimal
// llvm-mingw test server stands in to exercise PipeClient + the wire framing.
#include <windows.h>

#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

#include "gtest/gtest.h"
#include "pipeclient.h"
#include "ipc/framestream.h"

using sup::ipc::PipeClient;
using sup::ipc::FrameStream;

namespace {

std::wstring uniqueName()
{
    return L"sup-test-pipe-" + std::to_wstring(GetCurrentProcessId());
}

// Minimal server: create the pipe, accept one client, echo the first frame back.
struct EchoServer {
    std::thread t;
    void start(const std::wstring &name)
    {
        const std::wstring full = L"\\\\.\\pipe\\" + name;
        t = std::thread([full]() {
            HANDLE h = CreateNamedPipeW(full.c_str(), PIPE_ACCESS_DUPLEX,
                                        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
                                        1, 4096, 4096, 0, NULL);
            if (h == INVALID_HANDLE_VALUE)
                return;
            BOOL ok = ConnectNamedPipe(h, NULL);
            if (!ok && GetLastError() != ERROR_PIPE_CONNECTED) {
                CloseHandle(h);
                return;
            }
            FrameStream in;
            bool echoed = false;
            in.onFrame = [&](const std::string &f) {
                if (echoed) return;
                std::string out = FrameStream::wrap(f);
                DWORD wrote = 0;
                WriteFile(h, out.data(), (DWORD)out.size(), &wrote, NULL);
                echoed = true;
            };
            char buf[512];
            DWORD got = 0;
            while (!echoed && ReadFile(h, buf, sizeof buf, &got, NULL) && got > 0)
                in.feed(reinterpret_cast<const unsigned char *>(buf), got);
            FlushFileBuffers(h);
            CloseHandle(h);
        });
    }
    ~EchoServer() { if (t.joinable()) t.join(); }
};

} // namespace

TEST(Pipe, DialSendEcho)
{
    const std::wstring name = uniqueName();
    EchoServer server;
    server.start(name);

    PipeClient client;
    std::mutex m;
    std::condition_variable cv;
    std::string received;
    bool got = false;
    client.onFrame = [&](const std::string &f) {
        std::lock_guard<std::mutex> lk(m);
        received = f;
        got = true;
        cv.notify_one();
    };

    bool dialed = false;
    for (int i = 0; i < 100 && !dialed; ++i) {
        dialed = client.dial(name);
        if (!dialed) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    ASSERT_TRUE(dialed);
    ASSERT_TRUE(client.send("ping"));

    std::unique_lock<std::mutex> lk(m);
    ASSERT_TRUE(cv.wait_for(lk, std::chrono::seconds(5), [&] { return got; }));
    EXPECT_EQ("ping", received);
    lk.unlock();
    client.close();
}

// The relay always has a read pending while the core sends. On a synchronous
// handle Windows serializes the two, so send() would wait for the app to write
// first. The server here stays silent for 2 s, then writes "wake" (which frees
// a serialized send); a working send gets "ping" echoed long before that.
TEST(Pipe, SendWhileReaderBlocked)
{
    const std::wstring name = uniqueName() + L"-blocked";
    const std::wstring full = L"\\\\.\\pipe\\" + name;
    HANDLE srv = CreateNamedPipeW(full.c_str(), PIPE_ACCESS_DUPLEX,
                                  PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
                                  1, 4096, 4096, 0, NULL);
    ASSERT_NE(INVALID_HANDLE_VALUE, srv);
    std::thread server([srv]() {
        ConnectNamedPipe(srv, NULL);
        DWORD avail = 0;
        for (int i = 0; i < 100 && !avail; ++i) {
            PeekNamedPipe(srv, NULL, 0, NULL, &avail, NULL);
            if (!avail) Sleep(20);
        }
        if (!avail) {
            const std::string wake = FrameStream::wrap("wake");
            DWORD wrote = 0;
            WriteFile(srv, wake.data(), (DWORD)wake.size(), &wrote, NULL);
        }
        FrameStream in;
        bool done = false;
        in.onFrame = [&](const std::string &f) {
            const std::string out = FrameStream::wrap(f);
            DWORD wrote = 0;
            WriteFile(srv, out.data(), (DWORD)out.size(), &wrote, NULL);
            done = true;
        };
        char buf[512];
        DWORD got = 0;
        while (!done && ReadFile(srv, buf, sizeof buf, &got, NULL) && got > 0)
            in.feed(reinterpret_cast<const unsigned char *>(buf), got);
        FlushFileBuffers(srv);
    });

    PipeClient client;
    std::mutex m;
    std::condition_variable cv;
    std::string first;
    client.onFrame = [&](const std::string &f) {
        std::lock_guard<std::mutex> lk(m);
        if (first.empty()) first = f;
        cv.notify_one();
    };
    ASSERT_TRUE(client.dial(name));
    Sleep(100);                       // the reader is now inside ReadFile
    ASSERT_TRUE(client.send("ping"));
    {
        std::unique_lock<std::mutex> lk(m);
        ASSERT_TRUE(cv.wait_for(lk, std::chrono::seconds(5), [&] { return !first.empty(); }));
        EXPECT_EQ("ping", first);
    }
    client.close();
    server.join();
    CloseHandle(srv);
}

// The relay re-dials when the app goes away: brokenEvent() must fire.
TEST(Pipe, BrokenWhenServerCloses)
{
    const std::wstring name = uniqueName() + L"-broken";
    const std::wstring full = L"\\\\.\\pipe\\" + name;
    HANDLE srv = CreateNamedPipeW(full.c_str(), PIPE_ACCESS_DUPLEX,
                                  PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
                                  1, 4096, 4096, 0, NULL);
    ASSERT_NE(INVALID_HANDLE_VALUE, srv);
    PipeClient client;
    ASSERT_TRUE(client.dial(name));
    EXPECT_EQ(WAIT_TIMEOUT, WaitForSingleObject(client.brokenEvent(), 50));
    DisconnectNamedPipe(srv);
    CloseHandle(srv);
    EXPECT_EQ(WAIT_OBJECT_0, WaitForSingleObject(client.brokenEvent(), 2000));
    EXPECT_FALSE(client.send("late"));
    client.close();
}

// close() while the reader is inside onFrame, between two ReadFiles: there is
// no read to cancel yet, and the next ReadFile must not park forever - the
// service's stop waits on this. On a hang the server lets go after 3 s, so
// the test fails instead of stalling.
TEST(Pipe, CloseWhileReaderBusy)
{
    const std::wstring name = uniqueName() + L"-busy";
    const std::wstring full = L"\\\\.\\pipe\\" + name;
    HANDLE srv = CreateNamedPipeW(full.c_str(), PIPE_ACCESS_DUPLEX,
                                  PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
                                  1, 4096, 4096, 0, NULL);
    ASSERT_NE(INVALID_HANDLE_VALUE, srv);
    PipeClient client;
    HANDLE inFrame = CreateEventW(NULL, TRUE, FALSE, NULL);
    client.onFrame = [&](const std::string &) {
        SetEvent(inFrame);
        Sleep(300);              // close() runs now, before the next ReadFile
    };
    ASSERT_TRUE(client.dial(name));
    const std::string f = FrameStream::wrap("one");
    DWORD wrote = 0;
    WriteFile(srv, f.data(), (DWORD)f.size(), &wrote, NULL);
    ASSERT_EQ(WAIT_OBJECT_0, WaitForSingleObject(inFrame, 5000));

    HANDLE closed = CreateEventW(NULL, TRUE, FALSE, NULL);
    std::thread closer([&]() { client.close(); SetEvent(closed); });
    const DWORD r = WaitForSingleObject(closed, 3000);
    if (r != WAIT_OBJECT_0)
        DisconnectNamedPipe(srv);   // unstick the parked read
    closer.join();
    EXPECT_EQ(WAIT_OBJECT_0, r);
    CloseHandle(closed);
    CloseHandle(inFrame);
    CloseHandle(srv);
}

TEST(Pipe, DialMissingServerFails)
{
    PipeClient client;
    EXPECT_FALSE(client.dial(L"sup-test-pipe-does-not-exist-4821"));
}
