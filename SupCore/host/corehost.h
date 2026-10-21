#pragma once

// The core's composition root and command router: Sup's Daemon
// (sup/src/daemon/daemon.*) without the socket server - frames come from
// sup_core_post and leave through the app's callback, both on the dispatch
// thread. When the core moves into a daemon (spec §14) the pipe sits where the
// callback is; nothing here changes.
//
// Skeleton: it answers Hello the way Sup's daemon does (Reply, then State),
// runs SelfTest (host/selftest.h) on a thread of its own - the network check
// blocks for seconds, the dispatch thread never does - and answers every other
// command with NotImplemented. Session, store, ingest and the lanes are ported
// from Sup in phase 1 (spec §15).

#include <cstdint>
#include <filesystem>
#include <string>
#include <thread>

#include "host/dispatcher.h"
#include "sup_core.h"
#include "wire/protocol.h"

namespace sup::host {

struct CoreConfig {
    std::filesystem::path dataDir;
    std::filesystem::path caFile;
    std::string logCategories;
};

class CoreHost {
public:
    CoreHost(CoreConfig config, sup_frame_fn fn, void *ctx);
    ~CoreHost();  // stop()
    CoreHost(const CoreHost &) = delete;
    CoreHost &operator=(const CoreHost &) = delete;

    // Any thread: copies the bytes and hands them to the dispatch thread.
    bool post(const unsigned char *frame, unsigned len);
    // Stops the dispatch thread; after it returns the callback is not called.
    void stop();

private:
    // dispatch thread only
    void onBytes(const std::string &bytes);
    void onFrame(const wire::Frame &frame);
    void startSelfTest(uint32_t reqId);
    void emit(const std::string &frame);

    CoreConfig config_;
    sup_frame_fn fn_;
    void *ctx_;
    wire::FrameBuffer buffer_;
    bool greeted_ = false;
    wire::State state_;
    bool selfTestRunning_ = false;  // dispatch thread only
    // Started on the dispatch thread; stop() joins it after the dispatcher, so
    // no frame can start another while it is joined.
    std::thread selfTest_;
    Dispatcher dispatcher_;  // last: its thread starts after everything above exists
};

}  // namespace sup::host
