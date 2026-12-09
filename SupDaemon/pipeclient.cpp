#include "pipeclient.h"

namespace sup {
namespace ipc {

PipeClient::PipeClient()
    : _h(INVALID_HANDLE_VALUE),
      _broken(CreateEventW(NULL, TRUE, FALSE, NULL)),
      _readDone(CreateEventW(NULL, TRUE, FALSE, NULL)),
      _writeDone(CreateEventW(NULL, TRUE, FALSE, NULL)),
      _closing(CreateEventW(NULL, TRUE, FALSE, NULL))
{
}

PipeClient::~PipeClient()
{
    close();
    CloseHandle(_closing);
    CloseHandle(_writeDone);
    CloseHandle(_readDone);
    CloseHandle(_broken);
}

bool PipeClient::dial(const std::wstring &name)
{
    close();
    const std::wstring full = L"\\\\.\\pipe\\" + name;
    HANDLE h = CreateFileW(full.c_str(), GENERIC_READ | GENERIC_WRITE, 0, NULL,
                           OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    _in = FrameStream();   // a dropped link may have left half a frame
    _in.onFrame = [this](const std::string &f) {
        if (onFrame)
            onFrame(f);
    };
    ResetEvent(_broken);
    ResetEvent(_closing);
    {
        std::lock_guard<std::mutex> lk(_sendLock);
        _h = h;
    }
    _reader = std::thread(&PipeClient::readLoop, this, h);
    return true;
}

bool PipeClient::send(const std::string &frame)
{
    std::lock_guard<std::mutex> lk(_sendLock);
    if (_h == INVALID_HANDLE_VALUE || WaitForSingleObject(_broken, 0) == WAIT_OBJECT_0)
        return false;
    const std::string out = FrameStream::wrap(frame);
    OVERLAPPED ov = {};
    ov.hEvent = _writeDone;
    DWORD wrote = 0;
    bool ok = WriteFile(_h, out.data(), (DWORD)out.size(), NULL, &ov) || GetLastError() == ERROR_IO_PENDING;
    if (ok && WaitForSingleObject(_writeDone, kWriteTimeoutMs) != WAIT_OBJECT_0) {
        CancelIoEx(_h, &ov);
        ok = false;
    }
    // Waits for the cancel too: ov lives on this stack.
    ok = GetOverlappedResult(_h, &ov, &wrote, TRUE) && ok && wrote == out.size();
    if (!ok)
        SetEvent(_broken);
    return ok;
}

void PipeClient::readLoop(HANDLE h)
{
    char buf[4096];
    for (;;) {
        OVERLAPPED ov = {};
        ov.hEvent = _readDone;
        DWORD got = 0;
        if (!ReadFile(h, buf, sizeof buf, NULL, &ov) && GetLastError() != ERROR_IO_PENDING)
            break;
        // Not GetOverlappedResult(TRUE) alone: close() may come while this
        // thread is in onFrame, with no read pending for it to cancel.
        HANDLE wait[2] = { _readDone, _closing };
        if (WaitForMultipleObjects(2, wait, FALSE, INFINITE) != WAIT_OBJECT_0)
            CancelIoEx(h, &ov);
        if (!GetOverlappedResult(h, &ov, &got, TRUE) || got == 0)
            break;   // server gone, or close() cancelled us
        _in.feed(reinterpret_cast<const unsigned char *>(buf), got);
        if (!_in.ok())
            break;   // garbage length: the stream cannot resync
    }
    SetEvent(_broken);
}

void PipeClient::close()
{
    HANDLE h;
    {
        std::lock_guard<std::mutex> lk(_sendLock);   // no write in flight past here
        h = _h;
        _h = INVALID_HANDLE_VALUE;
    }
    if (h == INVALID_HANDLE_VALUE)
        return;
    SetEvent(_closing);         // the reader's next wait, if it is between reads
    CancelIoEx(h, NULL);        // the reader's pending ReadFile, if it is in one
    if (_reader.joinable())
        _reader.join();
    CloseHandle(h);
}

} // namespace ipc
} // namespace sup
