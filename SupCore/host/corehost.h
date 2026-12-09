#pragma once

// Sup's Daemon + the server half of ControlServer (sup/src/daemon/daemon.*,
// controlserver.*): the core's composition root and command router. No socket
// server - frames come from sup_core_post and leave through the app's
// callback, both on the dispatch thread. When the core moves into a daemon
// (spec §14) the pipe sits where the callback is; nothing here changes.
//
// SupRT, where it differs from Sup:
// - In-process, the core cannot exit and be respawned: a dead writer becomes
//   an error in State ("storage failed"), a corrupt sup.db is moved aside for
//   the next start, and the app stays up (Sup's daemon exited, upstart
//   restarted it).
// - One client, no connection: a malformed frame restarts the byte stream
//   instead of dropping a client; a rejected Hello leaves the core waiting
//   for another.
// - Notifications leave as Notify frames (Sup's Daemon::onAlerts filter, its
//   Notifier is not here): whoever holds the frames shows them - supd as a
//   toast while the app is away (дизайн фона §4); the app ignores them. They
//   go out without a Hello: the host shows them, not a UI.
// - Suspend / Resume / NetworkChanged / SelfTest are SupRT's frames (0x100+).
// - The live tile (tile/tiles.h): every flush of Changed asks it to look again;
//   what it draws leaves as TileState, the last one again after a Hello (the
//   app puts it on the tile, and one that starts late must not wait for the
//   next message).
// - The phone's history after a sign-in (SyncState): each chunk's part and the
//   messages' progress, then done; the last one again after a Hello.
// - 1:1 calls (call/calls.h, voip spec §3): the call frames go to Calls, whose
//   snapshots leave as CallState (also to a UI that says Hello late); a call's
//   media skips the dispatcher both ways (postMedia, CoreConfig::media).
//   Suspend and Logout hang calls up first, so the peer sees them end.
//
// Teardown (stop()): the dispatcher first - it runs what is queued while
// everything it uses is alive, and once it has stopped the callback is never
// called again - then Sup's order (~Daemon): lanes, session, messenger, auth,
// writer. Their hooks still post to the stopped dispatcher; those posts are
// dropped.

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "host/dispatcher.h"
#include "notify/alerts.h"
#include "sup_core.h"
#include "wire/protocol.h"

namespace sup::auth {
class AuthStore;
}
namespace sup::call {
class Calls;
}
namespace sup::chat {
class Messenger;
}
namespace sup::ops {
class Lane;
}
namespace sup::session {
class Session;
}
namespace sup::store {
class Writer;
}
namespace sup::tile {
class Tiles;
}

namespace sup::host {

struct CoreConfig {
    std::filesystem::path dataDir;
    std::filesystem::path caFile;
    std::string logCategories;
    sup_media_fn media = nullptr;  // the media channel (sup_core.h); nullptr: calls off
    void *mediaCtx = nullptr;
};

// The error State carries for a writer failure (store::Writer::Options::failed):
// "" written again (0), "storage full" (SQLITE_FULL: writes wait for space),
// "storage failed" for anything else (the writer is gone).
std::string storageErrorText(int sqliteCode);
// A corrupt sup.db and its -wal/-shm go to <db>.corrupt-<ms>[-wal|-shm]; the
// next start begins anew. Best effort: Windows refuses to rename a file still
// open (see CoreHost::onStorageFailed).
void moveCorruptAside(const std::string &dbPath, int64_t nowMs);

class CoreHost {
public:
    CoreHost(CoreConfig config, sup_frame_fn fn, void *ctx);
    ~CoreHost();  // stop()
    CoreHost(const CoreHost &) = delete;
    CoreHost &operator=(const CoreHost &) = delete;

    // On the opening thread, before any post: what Sup's Daemon::start() did
    // without the lock file and the socket. False (and *error) when the state
    // in the data folder cannot be opened.
    bool start(std::string *error);
    // Any thread: copies the bytes and hands them to the dispatch thread.
    bool post(const unsigned char *frame, unsigned len);
    // Stops everything; after it returns the callback is not called.
    void stop();
    // Any thread, never blocks: a call's media from the app (sup_core_media_post).
    void postMedia(unsigned kind, const std::string &callId, const unsigned char *data, unsigned len, unsigned arg);

private:
    using ReplyFn = std::function<void(const wire::Reply &)>;

    // dispatch thread only
    void onBytes(const std::string &bytes);
    void onFrame(const wire::Frame &frame);
    void onCommand(const wire::Frame &f, ReplyFn reply);
    void startSelfTest(uint32_t reqId);
    void publishState();
    void notifyChanged(int64_t seq, const std::vector<int64_t> &chats);
    void armFlush();
    void flushChanged();
    void setBackground(bool on);
    // Sup's Daemon::Private::onAlerts: the ones notify::shouldShow lets through, and clears.
    void onAlerts(const std::vector<notify::Alert> &alerts);
    void emitNotify(const notify::Alert &a);
    void onStorageFailed(int code, const std::string &message);
    void emit(const std::string &frame);
    void broadcast(const std::string &frame);

    // Any thread: a frame for the UI once it has said Hello.
    void broadcastLater(std::string frame);
    ReplyFn replyFor(uint32_t reqId);

    CoreConfig config_;
    sup_frame_fn fn_;
    void *ctx_;

    // Dispatch thread only.
    wire::FrameBuffer buffer_;
    bool greeted_ = false;
    wire::State sessionState_;   // as the session last reported it
    std::string storageError_;   // wins over the session's error while it lasts
    bool selfTestRunning_ = false;
    // Changed, coalesced (ControlServer): 100 ms in front, 5 s in the background.
    int64_t pendingSeq_ = 0;
    std::set<int64_t> pendingChats_;
    bool flushArmed_ = false;
    uint64_t flushGen_ = 0;  // a timer of an older generation does nothing
    bool background_ = false;
    std::string activeChat_;     // SetActiveChat: its notifications stay quiet in front

    std::unique_ptr<store::Writer> writer_;
    std::unique_ptr<ops::Lane> interactive_;
    std::unique_ptr<ops::Lane> bulk_;
    std::unique_ptr<ops::Lane> mediaLane_;
    std::unique_ptr<ops::Lane> thumbs_;
    std::unique_ptr<ops::Lane> avatars_;
    std::unique_ptr<auth::AuthStore> auth_;
    std::unique_ptr<chat::Messenger> messenger_;
    std::unique_ptr<ops::Lane> callLane_;
    std::unique_ptr<call::Calls> calls_;
    std::unique_ptr<session::Session> session_;
    std::unique_ptr<tile::Tiles> tiles_;
    std::string lastTile_;  // dispatch thread: the last TileState frame
    wire::SyncState sync_;  // dispatch thread: the history so far

    // Started on the dispatch thread; stop() joins it after the dispatcher, so
    // no frame can start another while it is joined.
    std::thread selfTest_;
    Dispatcher dispatcher_;  // last: its thread starts after everything above exists
};

}  // namespace sup::host
