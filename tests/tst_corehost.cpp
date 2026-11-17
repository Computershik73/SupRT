// CoreHost through the C ABI (Shared/sup_core.h), as the app drives it: Sup's
// tst_ipc server-side tests (sup/tests/tst_ipc.cpp) plus what the ABI promises.
// No Login: nothing here touches the network.
//
// Not ported from tst_ipc, and why: clientReconnects, newerClientRetiresDaemon,
// daemonIsSingleInstance (a lock file) - there is no socket, no second binary
// and no lock file in-process (one core per process: Abi.SecondOpenRefused);
// avatar* and sendMedia* test Sup's ControlClient and models, the app's side
// (phase 2).

#include <atomic>
#include <chrono>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "testutil.h"

#include "db/db.h"
#include "host/corehost.h"
#include "paths.h"
#include "sup_core.h"
#include "wire/protocol.h"

using namespace sup;

namespace {

// One core on a fresh data folder; every frame the callback gets, decoded.
struct Core {
    TempDir dir;
    sup_core *core = nullptr;
    std::mutex m;
    std::vector<wire::Frame> frames;
    std::vector<std::thread::id> threads;  // the thread of each callback

    static void SUP_CALL onFrame(void *ctx, const unsigned char *frame, unsigned len)
    {
        Core *self = static_cast<Core *>(ctx);
        wire::FrameBuffer fb;
        fb.append(reinterpret_cast<const char *>(frame), len);
        wire::Frame f;
        const bool whole = fb.next(&f);
        std::lock_guard<std::mutex> lk(self->m);
        self->threads.push_back(std::this_thread::get_id());
        if (whole) self->frames.push_back(f);
    }

    int open(unsigned size = sizeof(sup_core_config))
    {
        const std::wstring data = paths::fsPath(dir.path()).wstring();
        sup_core_config c = {};
        c.size = size;
        c.data_dir = data.c_str();
        return sup_core_open(&c, &Core::onFrame, this, &core);
    }
    void close()
    {
        sup_core_close(core);
        core = nullptr;
    }
    ~Core()
    {
        if (core) close();
    }

    int postRaw(const std::string &frame)
    {
        return sup_core_post(core, reinterpret_cast<const unsigned char *>(frame.data()), static_cast<unsigned>(frame.size()));
    }
    template <class M>
    int post(uint32_t reqId, const M &msg)
    {
        return postRaw(wire::encode(reqId, msg));
    }

    size_t count(wire::Type type)
    {
        std::lock_guard<std::mutex> lk(m);
        size_t n = 0;
        for (const wire::Frame &f : frames) n += f.type == type;
        return n;
    }
    size_t total()
    {
        std::lock_guard<std::mutex> lk(m);
        return frames.size();
    }
    void clear()
    {
        std::lock_guard<std::mutex> lk(m);
        frames.clear();
    }
    std::optional<wire::Frame> find(wire::Type type, uint32_t reqId)
    {
        std::lock_guard<std::mutex> lk(m);
        for (const wire::Frame &f : frames)
            if (f.type == type && f.reqId == reqId) return f;
        return std::nullopt;
    }
    std::vector<wire::Frame> all(wire::Type type)
    {
        std::lock_guard<std::mutex> lk(m);
        std::vector<wire::Frame> out;
        for (const wire::Frame &f : frames)
            if (f.type == type) out.push_back(f);
        return out;
    }
    // The Reply to reqId; a reply with code Failed and error "timeout" if none came.
    wire::Reply reply(uint32_t reqId, int ms = 2000)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        for (;;) {
            if (std::optional<wire::Frame> f = find(wire::Type::Reply, reqId)) {
                wire::Reply r;
                wire::decode(f->body, r);
                return r;
            }
            if (std::chrono::steady_clock::now() >= deadline) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        wire::Reply r;
        r.code = wire::ErrorCode::Failed;
        r.error = "timeout";
        return r;
    }
    bool hello()
    {
        return post(1, wire::Hello()) == SUP_OK && reply(1).ok();
    }
};

wire::State lastState(Core &c)
{
    wire::State s;
    std::vector<wire::Frame> states = c.all(wire::Type::State);
    if (!states.empty()) wire::decode(states.back().body, s);
    return s;
}

wire::SendText text(const std::string &jid, const std::string &body)
{
    wire::SendText m;
    m.jid = jid;
    m.text = body;
    return m;
}

const char *const A = "79001111111@s.whatsapp.net";
const char *const B = "79002222222@s.whatsapp.net";

// Start-up work the messenger queues (stale files, LIDs) has committed.
void settle(Core &c)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    c.clear();
}

} // namespace

TEST(CoreHost, helloThenState)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    ASSERT_EQ(c.post(1, wire::Hello()), SUP_OK);
    EXPECT_TRUE(c.reply(1).ok());
    // One State for the handshake, maybe one more when the session's first
    // report comes after it (Sup sends State on every report too).
    SUP_TRY_EXPECT(c.count(wire::Type::State) >= 1, 2000);
    {  // Sup's order: the Reply, then the State
        std::lock_guard<std::mutex> lk(c.m);
        ASSERT_GE(c.frames.size(), size_t(2));
        EXPECT_EQ(int(c.frames[0].type), int(wire::Type::Reply));
        EXPECT_EQ(int(c.frames[1].type), int(wire::Type::State));
    }
    EXPECT_EQ(int(lastState(c).conn), int(wire::Conn::LoggedOut));  // never paired

    // Later state changes are pushed: a logout (never paired, so no network)
    // publishes the state again.
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const size_t states = c.count(wire::Type::State);
    ASSERT_EQ(c.post(2, wire::Logout()), SUP_OK);
    EXPECT_TRUE(c.reply(2).ok());
    SUP_TRY_EXPECT(c.count(wire::Type::State) > states, 2000);
}

TEST(CoreHost, rejectsVersionMismatch)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    wire::Hello h;
    h.schema = db::kSchemaVersion + 1;
    ASSERT_EQ(c.post(9, h), SUP_OK);
    EXPECT_EQ(int(c.reply(9).code), int(wire::ErrorCode::VersionMismatch));
    // Not greeted: commands are refused (Sup drops the connection).
    ASSERT_EQ(c.post(10, wire::Logout()), SUP_OK);
    wire::Reply r = c.reply(10);
    EXPECT_EQ(int(r.code), int(wire::ErrorCode::BadRequest));
    EXPECT_EQ(r.error, std::string("Hello first"));
    EXPECT_EQ(c.count(wire::Type::State), size_t(0));
}

// Garbage from the UI: the core lives on (Sup drops that client; in-process
// the stream starts over), and a good Hello after it is answered.
TEST(CoreHost, dropsGarbage)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    ASSERT_EQ(c.postRaw(std::string("\xff\xff\xff\xff garbage", 12)), SUP_OK);
    ASSERT_EQ(c.postRaw(std::string("\x05\x00\x00", 3)), SUP_OK);  // a truncated frame...
    ASSERT_EQ(c.postRaw(std::string("\xff\xff\xff\xff", 4)), SUP_OK);  // ...that turns to garbage
    std::string unknown = wire::Writer(wire::Type(0x7777), 3).finish();
    ASSERT_EQ(c.postRaw(unknown), SUP_OK);  // an unknown type before Hello
    EXPECT_EQ(int(c.reply(3).code), int(wire::ErrorCode::BadRequest));
    EXPECT_TRUE(c.hello());
}

// Three commits within the window reach the UI as one Changed.
TEST(CoreHost, coalescesChanged)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    ASSERT_TRUE(c.hello());
    settle(c);
    ASSERT_EQ(c.post(2, text(A, "one")), SUP_OK);
    ASSERT_EQ(c.post(3, text(B, "two")), SUP_OK);
    ASSERT_EQ(c.post(4, text(A, "three")), SUP_OK);
    SUP_TRY_EXPECT(c.count(wire::Type::Changed) == 1, 2000);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    std::vector<wire::Frame> changed = c.all(wire::Type::Changed);
    ASSERT_EQ(changed.size(), size_t(1));
    wire::Changed ch;
    wire::decode(changed[0].body, ch);
    EXPECT_GT(ch.seq, int64_t(0));
    EXPECT_EQ(ch.chats.size(), size_t(2));  // A and B, once each
}

// UI in the background: commits wait (the UI's reader stops waking the CPU on
// every message); back in front, what waited goes out at once.
TEST(CoreHost, backgroundCoalescesChanged)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    ASSERT_TRUE(c.hello());
    wire::SetForeground fg;
    fg.on = false;
    ASSERT_EQ(c.post(2, fg), SUP_OK);
    ASSERT_TRUE(c.reply(2).ok());
    settle(c);
    ASSERT_EQ(c.post(3, text(A, "one")), SUP_OK);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    ASSERT_EQ(c.post(4, text(B, "two")), SUP_OK);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    EXPECT_EQ(c.count(wire::Type::Changed), size_t(0));  // still waiting after a second
    fg.on = true;
    ASSERT_EQ(c.post(5, fg), SUP_OK);
    SUP_TRY_EXPECT(c.count(wire::Type::Changed) == 1, 500);
    std::vector<wire::Frame> changed = c.all(wire::Type::Changed);
    ASSERT_EQ(changed.size(), size_t(1));
    wire::Changed ch;
    wire::decode(changed[0].body, ch);
    EXPECT_EQ(ch.chats.size(), size_t(2));
}

TEST(CoreHost, stateCarriesMe)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    ASSERT_TRUE(c.hello());
    SUP_TRY_EXPECT(c.count(wire::Type::State) >= 1, 2000);
    EXPECT_EQ(lastState(c).me, std::string());  // not paired: no JID yet
}

// A UI still running from before (a database recreated after corruption) only
// catches up on a higher seq: a fresh sup.db starts its seq and epoch at the clock.
TEST(CoreHost, freshDatabaseStartsAboveOldSeq)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    c.close();
    db::Db db(c.dir.file("sup.db"), db::Mode::Reader);
    db::Stmt s = db.prepare("SELECT (SELECT value FROM meta WHERE key = 'seq'), (SELECT value FROM meta WHERE key = 'epoch')");
    ASSERT_TRUE(s.step());
    EXPECT_GT(s.i64(0), int64_t(1600000000000LL));
    EXPECT_GT(s.i64(1), int64_t(1600000000000LL));
}

// Every Sup command reaches its handler (a Reply, not NotImplemented); the
// ones Sup never implemented, and unknown ones, get NotImplemented.
TEST(CoreHost, commandsAreRouted)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    ASSERT_TRUE(c.hello());
    uint32_t id = 100;
    auto routed = [&](const std::string &frame, const char *what) {
        ASSERT_EQ(c.postRaw(frame), SUP_OK) << what;
        const wire::Reply r = c.reply(id);
        EXPECT_NE(r.error, std::string("timeout")) << what;
        EXPECT_NE(int(r.code), int(wire::ErrorCode::NotImplemented)) << what;
    };
    wire::SendMedia media;
    media.jid = A;
    media.path = c.dir.file("missing.jpg");
    media.type = 1;
    wire::React react;
    react.msgId = 1;
    react.emoji = "x";
    wire::EditMessage edit;
    edit.msgId = 1;
    edit.text = "y";
    wire::DeleteMessage del;
    del.msgId = 1;
    wire::MarkRead read;
    read.jid = A;
    wire::SetActiveChat active;
    active.jid = A;
    wire::SetForeground fg;
    fg.on = true;
    wire::DownloadMedia dl;
    dl.msgId = 1;
    wire::Thumbnail thumb;
    thumb.msgId = 1;
    wire::FetchAvatar avatar;
    avatar.jid = A;
    wire::FetchProfile profile;
    profile.jid = A;
    wire::UpdateProfile update;
    update.field = wire::UpdateProfile::Name;
    update.value = "Me";
    wire::FetchHistory history;
    history.jid = A;
    wire::RequestPairingCode code;
    code.phone = "12";  // too short: refused before any connection
    routed(wire::encode(++id, text(A, "hi")), "SendText");
    routed(wire::encode(++id, media), "SendMedia");
    routed(wire::encode(++id, react), "React");
    routed(wire::encode(++id, edit), "EditMessage");
    routed(wire::encode(++id, del), "DeleteMessage");
    routed(wire::encode(++id, read), "MarkRead");
    routed(wire::encode(++id, active), "SetActiveChat");
    routed(wire::encode(++id, fg), "SetForeground");
    routed(wire::encode(++id, dl), "DownloadMedia");
    routed(wire::encode(++id, thumb), "Thumbnail");
    routed(wire::encode(++id, avatar), "FetchAvatar");
    routed(wire::encode(++id, profile), "FetchProfile");
    routed(wire::encode(++id, update), "UpdateProfile");
    routed(wire::encode(++id, history), "FetchHistory");
    routed(wire::encode(++id, code), "RequestPairingCode");
    EXPECT_EQ(int(c.reply(id).code), int(wire::ErrorCode::BadRequest));
    wire::ChatAction chat;
    chat.jid = A;
    routed(wire::encode(++id, chat), "ChatAction");
    wire::StarMessage star;
    routed(wire::encode(++id, star), "StarMessage");
    wire::EditContact contact;
    contact.jid = A;
    routed(wire::encode(++id, contact), "EditContact");
    routed(wire::encode(++id, wire::CancelDownload()), "CancelDownload");
    routed(wire::encode(++id, wire::Logout()), "Logout");

    ASSERT_EQ(c.postRaw(wire::Writer(wire::Type::Cancel, ++id).finish()), SUP_OK);
    EXPECT_EQ(int(c.reply(id).code), int(wire::ErrorCode::NotImplemented));
    ASSERT_EQ(c.postRaw(wire::Writer(wire::Type(0x7777), ++id).finish()), SUP_OK);
    EXPECT_EQ(int(c.reply(id).code), int(wire::ErrorCode::NotImplemented));
}

// Protocol 20: a chat's state changes only once its app state patch went
// out - offline the command fails and sup.db stays as it was.
TEST(CoreHost, chatActionOfflineFails)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    ASSERT_TRUE(c.hello());
    wire::ChatAction pin;
    pin.jid = A;
    pin.action = wire::ChatAction::Pin;
    ASSERT_EQ(c.postRaw(wire::encode(7, pin)), SUP_OK);
    const wire::Reply r = c.reply(7);
    EXPECT_EQ(int(r.code), int(wire::ErrorCode::Failed));
    EXPECT_EQ(r.error, std::string("not connected"));
    db::Db db(c.dir.file("sup.db"), db::Mode::Reader);
    db::Stmt s = db.prepare("SELECT count(*) FROM chats WHERE pinned != 0");
    ASSERT_TRUE(s.step());
    EXPECT_EQ(s.i64(0), int64_t(0));
}

TEST(CoreHost, editContactOfflineFails)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    ASSERT_TRUE(c.hello());
    wire::EditContact contact;
    contact.jid = "79001234567@s.whatsapp.net";
    contact.fullName = "Ivan";
    ASSERT_EQ(c.postRaw(wire::encode(7, contact)), SUP_OK);
    const wire::Reply r = c.reply(7);
    EXPECT_EQ(int(r.code), int(wire::ErrorCode::Failed));
    EXPECT_EQ(r.error, std::string("not connected"));
}

TEST(CoreHost, starOfflineFails)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    ASSERT_TRUE(c.hello());
    wire::StarMessage star;
    star.msgId = 1;
    ASSERT_EQ(c.postRaw(wire::encode(7, star)), SUP_OK);
    const wire::Reply r = c.reply(7);
    EXPECT_EQ(int(r.code), int(wire::ErrorCode::Failed));
    EXPECT_EQ(r.error, std::string("not connected"));
}

// The chat read here: whoever shows its notification (supd's toast) takes it
// back - Sup's daemon cleared it itself on MarkRead.
TEST(CoreHost, markReadTakesBackTheNotification)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    ASSERT_TRUE(c.hello());
    settle(c);
    wire::MarkRead read;
    read.jid = A;
    ASSERT_EQ(c.post(5, read), SUP_OK);
    EXPECT_TRUE(c.reply(5).ok());
    SUP_TRY_EXPECT(c.count(wire::Type::Notify) == 1, 2000);
    std::vector<wire::Frame> n = c.all(wire::Type::Notify);
    ASSERT_EQ(n.size(), size_t(1));
    wire::Notify back;
    wire::decode(n[0].body, back);
    EXPECT_EQ(back.jid, A);
    EXPECT_TRUE(back.clear);
}

TEST(CoreHost, SuspendResumeRouted)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    ASSERT_TRUE(c.hello());
    wire::NetworkChanged up;
    up.up = true;
    ASSERT_EQ(c.post(2, wire::Suspend()), SUP_OK);
    ASSERT_EQ(c.post(3, wire::Resume()), SUP_OK);
    ASSERT_EQ(c.post(4, up), SUP_OK);
    EXPECT_TRUE(c.reply(2).ok());
    EXPECT_TRUE(c.reply(3).ok());
    EXPECT_TRUE(c.reply(4).ok());
}

TEST(CoreHost, WriterDeathIsReported)
{
    EXPECT_EQ(host::storageErrorText(0), std::string());
    EXPECT_EQ(host::storageErrorText(13), std::string("storage full"));
    EXPECT_EQ(host::storageErrorText(11), std::string("storage failed"));
    EXPECT_EQ(host::storageErrorText(14), std::string("storage failed"));
}

TEST(CoreHost, CorruptDatabaseMovedAside)
{
    TempDir dir;
    for (const char *n : {"sup.db", "sup.db-wal", "sup.db-shm"}) std::ofstream(paths::fsPath(dir.file(n))) << n;
    host::moveCorruptAside(dir.file("sup.db"), 1234);
    for (const char *n : {"sup.db.corrupt-1234", "sup.db.corrupt-1234-wal", "sup.db.corrupt-1234-shm"})
        EXPECT_TRUE(std::filesystem::exists(paths::fsPath(dir.file(n)))) << n;
    for (const char *n : {"sup.db", "sup.db-wal", "sup.db-shm"})
        EXPECT_FALSE(std::filesystem::exists(paths::fsPath(dir.file(n)))) << n;
}

// Two cores on one sup.db would corrupt it: one per process.
TEST(Abi, SecondOpenRefused)
{
    Core a, b;
    ASSERT_EQ(a.open(), SUP_OK);
    EXPECT_EQ(b.open(), SUP_E_STATE);
    EXPECT_EQ(b.core, nullptr);
    a.close();
    EXPECT_EQ(b.open(), SUP_OK);
}

TEST(Abi, NoCallbackAfterClose)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    ASSERT_TRUE(c.hello());
    c.close();
    const size_t n = c.total();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    EXPECT_EQ(c.total(), n);
}

TEST(Abi, PostNeverCallsBack)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    ASSERT_TRUE(c.hello());
    ASSERT_EQ(c.post(2, wire::Logout()), SUP_OK);
    ASSERT_TRUE(c.reply(2).ok());
    std::lock_guard<std::mutex> lk(c.m);
    ASSERT_FALSE(c.threads.empty());
    for (const std::thread::id &t : c.threads) EXPECT_NE(t, std::this_thread::get_id());
}

// ---- the media channel (C ABI v2, voip spec §3.4)

TEST(Abi, VersionIs3)
{
    EXPECT_EQ(sup_core_abi(), 3u);
}

// The voice exports, file to file (the codec itself: tst_voicenote).
TEST(Abi, VoiceExportsCheckTheirFiles)
{
    EXPECT_EQ(sup_voice_encode(nullptr, L"x.ogg"), SUP_E_ARG);
    EXPECT_EQ(sup_voice_decode(L"no-such-file.ogg", L"x.wav"), SUP_E_IO);
}

// A v1 host's config ends before media: accepted, calls stay off.
TEST(Abi, V1ConfigSizeAccepted)
{
    Core c;
    EXPECT_EQ(c.open(unsigned(offsetof(sup_core_config, media))), SUP_OK);
}

// A frame for a call that is over (or never was) is dropped, not an error.
TEST(Abi, MediaPostUnknownCallIsOk)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    std::vector<unsigned char> pcm(1920);
    EXPECT_EQ(sup_core_media_post(c.core, SUP_MEDIA_AUDIO, "nope", pcm.data(), 1920, 0), SUP_OK);
}

TEST(Abi, MediaPostRejectsBadArguments)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    std::vector<unsigned char> pcm(1920);
    EXPECT_EQ(sup_core_media_post(c.core, SUP_MEDIA_AUDIO, nullptr, pcm.data(), 1920, 0), SUP_E_ARG);
    EXPECT_EQ(sup_core_media_post(c.core, SUP_MEDIA_AUDIO, "C1", nullptr, 1920, 0), SUP_E_ARG);
    EXPECT_EQ(sup_core_media_post(c.core, SUP_MEDIA_VIDEO, "C1", nullptr, 10, 0), SUP_E_ARG);
    EXPECT_EQ(sup_core_media_post(c.core, SUP_MEDIA_AUDIO, "C1", pcm.data(), 1000, 0), SUP_E_ARG);  // not 960 samples
    EXPECT_EQ(sup_core_media_post(nullptr, SUP_MEDIA_AUDIO, "C1", pcm.data(), 1920, 0), SUP_E_ARG);
}

// ---- calls (voip spec §3.3): no session here, so every call command is NotConnected

TEST(CoreHostCalls, StartCallWithoutSessionIsNotConnected)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    ASSERT_TRUE(c.hello());
    wire::StartCall m;
    m.jid = "79001111111@s.whatsapp.net";
    ASSERT_EQ(c.post(2, m), SUP_OK);
    EXPECT_EQ(c.reply(2).code, wire::ErrorCode::NotConnected);
}

TEST(CoreHostCalls, CallFrameWithoutSessionIsNotConnected)
{
    Core c;
    ASSERT_EQ(c.open(), SUP_OK);
    ASSERT_TRUE(c.hello());
    wire::AcceptCall a;
    a.callId = "nope";
    wire::SetCallMuted mu;
    mu.callId = "nope";
    ASSERT_EQ(c.post(2, a), SUP_OK);
    ASSERT_EQ(c.post(3, mu), SUP_OK);
    EXPECT_EQ(c.reply(2).code, wire::ErrorCode::NotConnected);
    EXPECT_EQ(c.reply(3).code, wire::ErrorCode::NotConnected);
}
