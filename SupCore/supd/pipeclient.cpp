#include "pipeclient.h"

namespace sup {
namespace ipc {

PipeClient::PipeClient() : _h(INVALID_HANDLE_VALUE) {}

PipeClient::~PipeClient() { close(); }

bool PipeClient::dial(const std::wstring &name)
{
    if (_h != INVALID_HANDLE_VALUE)
        close();
    const std::wstring full = L"\\\\.\\pipe\\" + name;
    HANDLE h = CreateFileW(full.c_str(), GENERIC_READ | GENERIC_WRITE, 0, NULL,
                           OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    _h = h;
    _in.onFrame = [this](const std::string &f) {
        if (onFrame)
            onFrame(f);
    };
    _reader = std::thread(&PipeClient::readLoop, this);
    return true;
}

bool PipeClient::send(const std::string &frame)
{
    if (_h == INVALID_HANDLE_VALUE)
        return false;
    const std::string out = FrameStream::wrap(frame);
    DWORD wrote = 0;
    return WriteFile(_h, out.data(), (DWORD)out.size(), &wrote, NULL) && wrote == out.size();
}

void PipeClient::readLoop()
{
    char buf[4096];
    DWORD got = 0;
    while (ReadFile(_h, buf, sizeof buf, &got, NULL) && got > 0)
        _in.feed(reinterpret_cast<const unsigned char *>(buf), got);
}

void PipeClient::close()
{
    if (_h == INVALID_HANDLE_VALUE)
        return;
    CloseHandle(_h);            // unblocks the reader's ReadFile
    if (_reader.joinable())
        _reader.join();
    _h = INVALID_HANDLE_VALUE;
}

} // namespace ipc
} // namespace sup
