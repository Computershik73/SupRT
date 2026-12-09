#include "ipc/framestream.h"

namespace sup {
namespace ipc {

std::string FrameStream::wrap(const std::string &frame)
{
    std::uint32_t n = static_cast<std::uint32_t>(frame.size());
    std::string out;
    out.reserve(4 + frame.size());
    out.push_back(static_cast<char>(n & 0xff));
    out.push_back(static_cast<char>((n >> 8) & 0xff));
    out.push_back(static_cast<char>((n >> 16) & 0xff));
    out.push_back(static_cast<char>((n >> 24) & 0xff));
    out += frame;
    return out;
}

bool FrameStream::ok() const { return _ok; }

void FrameStream::feed(const unsigned char *data, std::size_t len)
{
    if (!_ok)
        return;
    _buf.append(reinterpret_cast<const char *>(data), len);
    for (;;) {
        if (_buf.size() < 4)
            return;
        std::uint32_t n = static_cast<std::uint8_t>(_buf[0]) |
                          (static_cast<std::uint32_t>(static_cast<std::uint8_t>(_buf[1])) << 8) |
                          (static_cast<std::uint32_t>(static_cast<std::uint8_t>(_buf[2])) << 16) |
                          (static_cast<std::uint32_t>(static_cast<std::uint8_t>(_buf[3])) << 24);
        if (n > kMaxFrame) {
            _ok = false;
            _buf.clear();
            return;
        }
        if (_buf.size() < 4u + n)
            return;
        std::string frame = _buf.substr(4, n);
        _buf.erase(0, 4u + n);
        if (onFrame)
            onFrame(frame);
    }
}

} // namespace ipc
} // namespace sup
