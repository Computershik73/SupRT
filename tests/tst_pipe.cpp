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

TEST(Pipe, DialMissingServerFails)
{
    PipeClient client;
    EXPECT_FALSE(client.dial(L"sup-test-pipe-does-not-exist-4821"));
}
