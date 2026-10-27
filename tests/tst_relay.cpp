// Host test for supd's relay (plan task 5): a stub of the C ABI stands in for
// SupCore.dll (this target defines SUP_CORE_BUILD, so relay.cpp calls the stub
// below), a test pipe server stands in for the app. The server comes up only
// after the relay is already dialing: the app is often not running yet.
#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "gtest/gtest.h"
#include "ipc/framestream.h"
#include "relay.h"
#include "sup_core.h"

using sup::ipc::FrameStream;
using sup::supd::Relay;

// ---- the stub core --------------------------------------------------------

namespace {
std::mutex g_m;
std::condition_variable g_cv;
std::vector<std::string> g_posted;
sup_frame_fn g_fn;
void *g_ctx;
bool g_closed;
int g_dummy;
}

extern "C" {
unsigned SUP_CALL sup_core_abi(void) { return SUP_CORE_ABI_VERSION; }
int SUP_CALL sup_core_open(const sup_core_config *, sup_frame_fn fn, void *ctx, sup_core **out)
{
    std::lock_guard<std::mutex> lk(g_m);
    g_fn = fn;
    g_ctx = ctx;
    g_closed = false;
    g_posted.clear();
    *out = reinterpret_cast<sup_core *>(&g_dummy);
    return SUP_OK;
}
int SUP_CALL sup_core_post(sup_core *, const unsigned char *frame, unsigned len)
{
    std::lock_guard<std::mutex> lk(g_m);
    g_posted.push_back(std::string(reinterpret_cast<const char *>(frame), len));
    g_cv.notify_all();
    return SUP_OK;
}
void SUP_CALL sup_core_close(sup_core *)
{
    std::lock_guard<std::mutex> lk(g_m);
    g_fn = NULL;
    g_closed = true;
}
}

namespace {

// The stub's dispatch thread: hand the relay a frame as the core would.
void coreEmits(const std::string &f)
{
    sup_frame_fn fn;
    void *ctx;
    {
        std::lock_guard<std::mutex> lk(g_m);
        fn = g_fn;
        ctx = g_ctx;
    }
    if (fn)
        fn(ctx, reinterpret_cast<const unsigned char *>(f.data()), (unsigned)f.size());
}

std::wstring tempPath(const wchar_t *leaf)
{
    wchar_t dir[MAX_PATH];
    GetTempPathW(MAX_PATH, dir);
    return std::wstring(dir) + leaf + std::to_wstring(GetCurrentProcessId());
}

void writeAnnounce(const std::wstring &file, const std::string &pipeName)
{
    FILE *f = _wfopen(file.c_str(), L"wb");
    ASSERT_TRUE(f != NULL);
    fwrite(pipeName.data(), 1, pipeName.size(), f);
    fputs("\r\n", f);
    fclose(f);
}

// The app's side: serve one pipe instance, accept the relay.
struct AppServer {
    HANDLE h;
    explicit AppServer(const std::string &name)
    {
        const std::string full = "\\\\.\\pipe\\" + name;
        h = CreateNamedPipeA(full.c_str(), PIPE_ACCESS_DUPLEX,
                             PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 4096, 4096, 0, NULL);
    }
    bool accept()
    {
        return ConnectNamedPipe(h, NULL) || GetLastError() == ERROR_PIPE_CONNECTED;
    }
    void write(const std::string &frame)
    {
        const std::string out = FrameStream::wrap(frame);
        DWORD wrote = 0;
        WriteFile(h, out.data(), (DWORD)out.size(), &wrote, NULL);
    }
    std::string readFrame()
    {
        FrameStream in;
        std::string got;
        bool done = false;
        in.onFrame = [&](const std::string &f) { if (!done) { got = f; done = true; } };
        char buf[512];
        DWORD n = 0;
        while (!done && ReadFile(h, buf, sizeof buf, &n, NULL) && n > 0)
            in.feed(reinterpret_cast<const unsigned char *>(buf), n);
        return got;
    }
    ~AppServer() { CloseHandle(h); }
};

struct RunningRelay {
    sup_core_config cfg;
    Relay relay;
    HANDLE stop;
    std::thread t;
    std::atomic<bool> result;
    explicit RunningRelay(const std::wstring &announce)
        : cfg(), relay(cfg), stop(CreateEventW(NULL, TRUE, FALSE, NULL)), result(false)
    {
        t = std::thread([this, announce]() { result = relay.run(announce, stop); });
    }
    ~RunningRelay()
    {
        SetEvent(stop);
        t.join();
        CloseHandle(stop);
    }
};

} // namespace

TEST(Relay, FrameFromPipeReachesCore)
{
    const std::wstring announce = tempPath(L"sup-relay-a-");
    const std::string name = "sup-relay-test-a-" + std::to_string(GetCurrentProcessId());
    DeleteFileW(announce.c_str());
    RunningRelay r(announce);
    Sleep(150);                         // relay dials into nothing, backs off

    writeAnnounce(announce, name);
    AppServer app(name);
    ASSERT_TRUE(app.accept());
    app.write("hello-core");

    std::unique_lock<std::mutex> lk(g_m);
    ASSERT_TRUE(g_cv.wait_for(lk, std::chrono::seconds(5), [] { return !g_posted.empty(); }));
    EXPECT_EQ("hello-core", g_posted[0]);
    lk.unlock();
    DeleteFileW(announce.c_str());
}

TEST(Relay, CoreCallbackReachesPipe)
{
    const std::wstring announce = tempPath(L"sup-relay-b-");
    const std::string name = "sup-relay-test-b-" + std::to_string(GetCurrentProcessId());
    writeAnnounce(announce, name);
    AppServer app(name);
    RunningRelay r(announce);
    ASSERT_TRUE(app.accept());

    // The relay's PipeClient may not have its handle yet when accept() returns:
    // the core keeps talking, as it would, until a frame lands.
    std::atomic<bool> got(false);
    std::thread core([&]() {
        for (int i = 0; i < 250 && !got; ++i) {
            coreEmits("state");
            Sleep(20);
        }
    });
    EXPECT_EQ("state", app.readFrame());
    got = true;
    core.join();
    DeleteFileW(announce.c_str());
}

TEST(Relay, StopClosesCore)
{
    const std::wstring announce = tempPath(L"sup-relay-c-");
    DeleteFileW(announce.c_str());
    {
        RunningRelay r(announce);
        Sleep(50);
    }
    std::lock_guard<std::mutex> lk(g_m);
    EXPECT_TRUE(g_closed);
}
