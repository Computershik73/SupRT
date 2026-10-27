#include "relay.h"

#include "wire/protocol.h"
#include "wire/wire.h"

namespace sup {
namespace supd {

namespace {

// Suspend/Resume follow the app's process, not the session: the phone froze
// or woke the app. Behind the daemon the session stays up, so they are
// answered here and never reach the core (in-process they close the socket).
bool isLifecycle(const std::string &f, uint32_t &reqId)
{
    try {
        wire::FrameBuffer fb;
        fb.append(f.data(), f.size());
        wire::Frame frame;
        if (!fb.next(&frame))
            return false;
        reqId = frame.reqId;
        return frame.type == wire::Type::Suspend || frame.type == wire::Type::Resume;
    } catch (...) {
        return false;   // malformed: the core reports it as it always has
    }
}

} // namespace

Relay::Relay(const sup_core_config &cfg) : _cfg(cfg), _core(NULL) {}

void SUP_CALL Relay::onCore(void *ctx, const unsigned char *frame, unsigned len)
{
    // The core's dispatch thread. A broken or absent link drops the frame.
    static_cast<Relay *>(ctx)->_pipe.send(std::string(reinterpret_cast<const char *>(frame), len));
}

std::wstring Relay::readAnnounce(const std::wstring &file)
{
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return std::wstring();
    char buf[512];
    DWORD got = 0;
    const BOOL ok = ReadFile(h, buf, sizeof buf, &got, NULL);
    CloseHandle(h);
    if (!ok)
        return std::wstring();
    DWORD b = 0, e = got;
    while (b < e && (unsigned char)buf[b] <= ' ') ++b;
    while (e > b && (unsigned char)buf[e - 1] <= ' ') --e;
    if (b == e)
        return std::wstring();
    wchar_t wide[512];
    const int n = MultiByteToWideChar(CP_UTF8, 0, buf + b, (int)(e - b), wide, 512);
    return std::wstring(wide, n > 0 ? n : 0);
}

bool Relay::run(const std::wstring &announceFile, HANDLE stop)
{
    if (sup_core_open(&_cfg, &Relay::onCore, this, &_core) != SUP_OK)
        return false;
    _pipe.onFrame = [this](const std::string &f) {
        uint32_t reqId = 0;
        if (isLifecycle(f, reqId))
            _pipe.send(wire::encode(reqId, wire::Reply()));
        else
            sup_core_post(_core, reinterpret_cast<const unsigned char *>(f.data()), (unsigned)f.size());
    };
    DWORD backoff = kMinBackoffMs;
    for (;;) {
        const std::wstring name = readAnnounce(announceFile);
        if (!name.empty() && _pipe.dial(name)) {
            backoff = kMinBackoffMs;
            HANDLE wait[2] = { stop, _pipe.brokenEvent() };
            if (WaitForMultipleObjects(2, wait, FALSE, INFINITE) == WAIT_OBJECT_0)
                break;
            _pipe.close();
            // The app may have died in front: for the core it is away now. A
            // live app says SetForeground(true) again when it reconnects.
            // reqId 0: no app request has it, its Reply is ignored.
            wire::SetForeground away;
            away.on = false;
            const std::string f = wire::encode(0, away);
            sup_core_post(_core, reinterpret_cast<const unsigned char *>(f.data()), (unsigned)f.size());
            continue;          // the app usually re-serves at once
        }
        if (WaitForSingleObject(stop, backoff) == WAIT_OBJECT_0)
            break;
        backoff = backoff * 2 < kMaxBackoffMs ? backoff * 2 : kMaxBackoffMs;
    }
    _pipe.close();             // joins the reader: no sup_core_post after this
    sup_core_close(_core);     // after it, no onCore either
    _core = NULL;
    return true;
}

} // namespace supd
} // namespace sup
