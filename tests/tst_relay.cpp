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
#include "wire/protocol.h"
#include "wire/wire.h"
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
    // The next frame, or "" after 5 s: a missing answer fails, never hangs.
    // One stream for the server's life - one read may carry two frames.
    std::string readFrame()
    {
        in.onFrame = [this](const std::string &f) { frames.push_back(f); };
        char buf[512];
        for (int i = 0; i < 250 && frames.empty(); ++i) {
            DWORD avail = 0, n = 0;
            if (!PeekNamedPipe(h, NULL, 0, NULL, &avail, NULL))
                break;
            if (!avail) { Sleep(20); continue; }
            if (!ReadFile(h, buf, avail < sizeof buf ? avail : sizeof buf, &n, NULL) || !n)
                break;
            in.feed(reinterpret_cast<const unsigned char *>(buf), n);
        }
        if (frames.empty())
            return std::string();
        const std::string f = frames.front();
        frames.erase(frames.begin());
        return f;
    }
    FrameStream in;
    std::vector<std::string> frames;
    ~AppServer() { CloseHandle(h); }
};

struct RunningRelay {
    sup_core_config cfg;
    Relay relay;
    HANDLE stop;
    std::thread t;
    std::atomic<bool> result;
    explicit RunningRelay(const std::wstring &announce, Relay::NotifyFn onNotify = Relay::NotifyFn())
        : cfg(), relay(cfg), stop(CreateEventW(NULL, TRUE, FALSE, NULL)), result(false)
    {
        relay.onNotify = onNotify;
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

// The app sends Suspend when the phone freezes it; in-process that lets the
// core close its socket. Behind the daemon the session must stay up - that is
// the point of the daemon - so the relay answers Suspend/Resume itself.
TEST(Relay, SuspendResumeAnsweredNotPosted)
{
    const std::wstring announce = tempPath(L"sup-relay-d-");
    const std::string name = "sup-relay-test-d-" + std::to_string(GetCurrentProcessId());
    writeAnnounce(announce, name);
    AppServer app(name);
    RunningRelay r(announce);
    ASSERT_TRUE(app.accept());

    app.write(sup::wire::encode(41, sup::wire::Suspend()));
    app.write(sup::wire::encode(42, sup::wire::Resume()));
    app.write(sup::wire::encode(43, sup::wire::Logout()));
    for (uint32_t want = 41; want <= 42; ++want) {
        sup::wire::FrameBuffer fb;
        const std::string got = app.readFrame();
        fb.append(got.data(), got.size());
        sup::wire::Frame f;
        ASSERT_TRUE(fb.next(&f));
        EXPECT_EQ(sup::wire::Type::Reply, f.type);
        EXPECT_EQ(want, f.reqId);
    }
    std::unique_lock<std::mutex> lk(g_m);
    ASSERT_TRUE(g_cv.wait_for(lk, std::chrono::seconds(5), [] { return !g_posted.empty(); }));
    ASSERT_EQ(1u, g_posted.size());     // only Logout reached the core
    EXPECT_EQ(sup::wire::encode(43, sup::wire::Logout()), g_posted[0]);
    lk.unlock();
    DeleteFileW(announce.c_str());
}

// The app died in front (a crash, a kill): its last word to the core was
// SetForeground(true). With the pipe gone the relay tells the core the UI is
// away, or the core would keep holding back what it does for a closed app.
TEST(Relay, AppGoneMeansBackground)
{
    const std::wstring announce = tempPath(L"sup-relay-e-");
    const std::string name = "sup-relay-test-e-" + std::to_string(GetCurrentProcessId());
    writeAnnounce(announce, name);
    RunningRelay r(announce);
    {
        AppServer app(name);
        ASSERT_TRUE(app.accept());
        sup::wire::SetForeground fg;
        fg.on = true;
        app.write(sup::wire::encode(5, fg));
        std::unique_lock<std::mutex> lk(g_m);
        ASSERT_TRUE(g_cv.wait_for(lk, std::chrono::seconds(5), [] { return g_posted.size() >= 1; }));
        DeleteFileW(announce.c_str());   // no app to come back to
    }                                    // the app's end closes
    std::unique_lock<std::mutex> lk(g_m);
    ASSERT_TRUE(g_cv.wait_for(lk, std::chrono::seconds(5), [] { return g_posted.size() >= 2; }));
    sup::wire::FrameBuffer fb;
    fb.append(g_posted[1].data(), g_posted[1].size());
    sup::wire::Frame f;
    ASSERT_TRUE(fb.next(&f));
    ASSERT_EQ(sup::wire::Type::SetForeground, f.type);
    sup::wire::SetForeground m;
    m.on = true;
    sup::wire::decode(f.body, m);
    EXPECT_FALSE(m.on);
}

// The core's notifications: supd shows them while the app is away (a toast)
// and passes them on to the app all the same. Away is before any app, and
// after it says SetForeground(false) or its pipe breaks.
TEST(Relay, NotifyGoesOutWithTheAppsPlace)
{
    const std::wstring announce = tempPath(L"sup-relay-f-");
    const std::string name = "sup-relay-test-f-" + std::to_string(GetCurrentProcessId());
    DeleteFileW(announce.c_str());
    std::mutex m;
    std::condition_variable cv;
    std::vector<std::pair<std::string, bool> > seen;  // jid, app in front
    RunningRelay r(announce, [&](const sup::wire::Notify &n, bool front) {
        std::lock_guard<std::mutex> lk(m);
        seen.push_back(std::make_pair(n.jid, front));
        cv.notify_all();
    });
    auto notify = [](const char *jid) {
        sup::wire::Notify n;
        n.jid = jid;
        n.title = "t";
        return sup::wire::encode(0, n);
    };
    auto waitSeenFor = [&](size_t count, int ms) {
        std::unique_lock<std::mutex> lk(m);
        return cv.wait_for(lk, std::chrono::milliseconds(ms), [&] { return seen.size() >= count; });
    };
    auto waitSeen = [&](size_t count) { return waitSeenFor(count, 5000); };

    for (int i = 0; i < 250 && !waitSeenFor(1, 20); ++i)
        coreEmits(notify("a"));                       // no app yet; the core opens meanwhile
    ASSERT_TRUE(waitSeen(1));
    EXPECT_FALSE(seen[0].second);

    writeAnnounce(announce, name);
    AppServer app(name);
    ASSERT_TRUE(app.accept());
    sup::wire::SetForeground fg;
    fg.on = true;
    app.write(sup::wire::encode(5, fg));
    {
        std::unique_lock<std::mutex> lk(g_m);
        ASSERT_TRUE(g_cv.wait_for(lk, std::chrono::seconds(5), [] { return !g_posted.empty(); }));
    }
    std::atomic<bool> got(false);
    std::thread core([&]() {                          // until the pipe carries it
        for (int i = 0; i < 250 && !got; ++i) {
            coreEmits(notify("b"));
            Sleep(20);
        }
    });
    const std::string passed = app.readFrame();
    got = true;
    core.join();
    sup::wire::FrameBuffer fb;
    fb.append(passed.data(), passed.size());
    sup::wire::Frame f;
    ASSERT_TRUE(fb.next(&f));
    EXPECT_EQ(sup::wire::Type::Notify, f.type);       // the app gets it too
    {
        std::lock_guard<std::mutex> lk(m);
        EXPECT_TRUE(seen.back().second);              // in front now
        EXPECT_EQ("b", seen.back().first);
    }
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
