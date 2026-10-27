// PipeClient (plan task 3): daemon side of the control channel. The app serves
// the named pipe and announces it; the daemon dials (an app container on WP8.1
// cannot be a pipe client - дизайн §3). Blocking IO on a reader thread; frames
// are length-prefixed by sup::ipc::FrameStream.
#pragma once

#include <windows.h>

#include <functional>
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
    // wrap(frame) + WriteFile. false if the link is down.
    bool send(const std::string &frame);
    void close();

    // Called from the reader thread, once per frame.
    std::function<void(const std::string &frame)> onFrame;

private:
    PipeClient(const PipeClient &);
    PipeClient &operator=(const PipeClient &);
    void readLoop();

    HANDLE _h;
    std::thread _reader;
    FrameStream _in;
};

} // namespace ipc
} // namespace sup
