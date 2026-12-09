// Relay (plan task 5): the daemon's body. Opens the core once and keeps it up
// for the whole service lifetime - the WhatsApp session must live while the
// app is closed (дизайн §1) - and moves frames between the C ABI and the app's
// pipe: a pipe frame goes to sup_core_post, a core callback goes to the pipe.
// Nothing C++ crosses the C ABI.
//
// The app serves the pipe (дизайн §3) and may not be running, so the relay
// dials with backoff and re-dials after every break. The pipe name is read
// from the app's announce file before each dial: the app writes it when it
// serves. Suspend/Resume from the app are answered here, not posted: they
// mean the app froze, and the session must outlive that. Frames the core
// emits while no app is connected are dropped - a new
// app session starts with Hello and catches up by seq from sup.db (§14).
//
// Notify frames (the core's notifications) also go to onNotify with whether
// the app is in front - its last SetForeground, false before any app and
// after its pipe breaks - so supd can toast while the app is away (§4).
// watchNetwork: the phone's network changes become NetworkChanged(true) for
// the core - with the app closed nobody else tells it the network is back,
// and it would wait out its backoff (up to a minute).
#pragma once

#include <windows.h>

#include <atomic>
#include <functional>
#include <string>

#include "pipeclient.h"
#include "sup_core.h"
#include "wire/protocol.h"

namespace sup {
namespace supd {

class Relay {
public:
    // cfg's strings must outlive run().
    explicit Relay(const sup_core_config &cfg);

    // Set before run(). onNotify runs on the core's dispatch thread.
    typedef std::function<void(const wire::Notify &n, bool appInFront)> NotifyFn;
    NotifyFn onNotify;
    bool watchNetwork = false;

    // Until `stop` (an event) is set: dial, relay, re-dial. Then closes the
    // pipe and the core. false if the core does not open.
    bool run(const std::wstring &announceFile, HANDLE stop);

    // shortcut: polls the announce file while the app is away (one CreateFile
    // per kMaxBackoffMs); a wake event from the app would end it - upgrade if
    // the device pass shows the wakeups in the battery numbers.
    static const DWORD kMinBackoffMs = 100;
    static const DWORD kMaxBackoffMs = 5000;

    // The announce file: the pipe name in UTF-8, surrounding whitespace ignored.
    static std::wstring readAnnounce(const std::wstring &file);

private:
    Relay(const Relay &);
    Relay &operator=(const Relay &);
    static void SUP_CALL onCore(void *ctx, const unsigned char *frame, unsigned len);
    static void WINAPI onNetwork(void *ctx, void *row, int type);
    void postToCore(const std::string &frame);

    sup_core_config _cfg;
    sup_core *_core;
    ipc::PipeClient _pipe;
    std::atomic<bool> _appInFront;
};

} // namespace supd
} // namespace sup
