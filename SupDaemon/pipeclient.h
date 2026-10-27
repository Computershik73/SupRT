// PipeClient (plan task 3): daemon side of the control channel. The app serves
// the named pipe and announces it; the daemon dials (an app container on WP8.1
// cannot be a pipe client - дизайн §3). Frames are length-prefixed by
// sup::ipc::FrameStream.
//
// Overlapped, not blocking: on a synchronous handle Windows serializes all I/O
// on the file object, so with the reader parked in ReadFile every send() waited
// for the app to write first, and CloseHandle did not wake the reader either -
// both hung (tst_pipe SendWhileReaderBlocked). A write that the app does not
// drain in kWriteTimeoutMs (a suspended app stops reading) breaks the link
// instead of stalling the core's dispatch thread; the app re-syncs on Hello.
// close() also sets an event the reader waits on: CancelIoEx alone missed a
// reader that was in onFrame between two reads (tst_pipe CloseWhileReaderBusy).
#pragma once

#include <windows.h>

#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include "ipc/framestream.h"

namespace sup {
namespace ipc {

class PipeClient {
public:
    PipeClient();
    ~PipeClient();

    // Dial \\.\pipe\<name>. false if the server is not there yet (caller retries).
    bool dial(const std::wstring &name);
    // wrap(frame) + WriteFile. false if the link is down or the write timed out.
    // Any thread; sends are serialized.
    bool send(const std::string &frame);
    void close();

    // Manual-reset; set when the link breaks (server gone, bad stream, stuck
    // write). Reset by dial(). For WaitForMultipleObjects in the relay.
    HANDLE brokenEvent() const { return _broken; }

    // Called from the reader thread, once per frame.
    std::function<void(const std::string &frame)> onFrame;

    static const DWORD kWriteTimeoutMs = 3000;

private:
    PipeClient(const PipeClient &);
    PipeClient &operator=(const PipeClient &);
    void readLoop(HANDLE h);

    std::mutex _sendLock;   // guards _h against close() and serializes writes
    HANDLE _h;
    HANDLE _broken;
    HANDLE _readDone;
    HANDLE _writeDone;
    HANDLE _closing;    // set by close(): the reader may be between two reads
    std::thread _reader;
    FrameStream _in;
};

} // namespace ipc
} // namespace sup
