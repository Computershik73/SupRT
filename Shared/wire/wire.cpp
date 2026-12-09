#include "wire/wire.h"

#include <utility>

namespace sup { namespace wire {
namespace {

void put(std::string &b, uint64_t v, int bytes)
{
    for (int i = 0; i < bytes; ++i)
        b.push_back(static_cast<char>((v >> (8 * i)) & 0xff));
}

uint64_t get(const char *s, int bytes)
{
    uint64_t v = 0;
    for (int i = 0; i < bytes; ++i)
        v |= static_cast<uint64_t>(static_cast<unsigned char>(s[i])) << (8 * i);
    return v;
}

} // namespace

Writer::Writer(Type type, uint32_t reqId)
{
    buf_.reserve(64);
    put(buf_, 0, 4);  // length, patched by finish()
    put(buf_, static_cast<uint16_t>(type), 2);
    put(buf_, reqId, 4);
}

Writer &Writer::u8(uint8_t v) { put(buf_, v, 1); return *this; }
Writer &Writer::u16(uint16_t v) { put(buf_, v, 2); return *this; }
Writer &Writer::u32(uint32_t v) { put(buf_, v, 4); return *this; }
Writer &Writer::i64(int64_t v) { put(buf_, static_cast<uint64_t>(v), 8); return *this; }

Writer &Writer::str(const std::string &s)
{
    put(buf_, s.size(), 4);
    buf_.append(s);
    return *this;
}

std::string Writer::finish()
{
    const uint64_t len = buf_.size() - 4;
    for (int i = 0; i < 4; ++i)
        buf_[i] = static_cast<char>((len >> (8 * i)) & 0xff);
    return std::move(buf_);
}

const char *Reader::take(size_t n)
{
    if (n_ < n)
        throw Error("wire: truncated field");
    const char *r = p_;
    p_ += n;
    n_ -= n;
    return r;
}

uint8_t Reader::u8() { return static_cast<uint8_t>(get(take(1), 1)); }
uint16_t Reader::u16() { return static_cast<uint16_t>(get(take(2), 2)); }
uint32_t Reader::u32() { return static_cast<uint32_t>(get(take(4), 4)); }
int64_t Reader::i64() { return static_cast<int64_t>(get(take(8), 8)); }

std::string Reader::str()
{
    const uint32_t n = u32();
    return std::string(take(n), n);
}

bool FrameBuffer::next(Frame *frame)
{
    const char *avail = buf_.data() + off_;
    const size_t size = buf_.size() - off_;
    if (size < 4)
        return false;
    const uint32_t len = static_cast<uint32_t>(get(avail, 4));
    if (len < kHeader || len > kMaxFrame)
        throw Error("wire: bad frame length");
    if (size < 4 + static_cast<size_t>(len))
        return false;

    frame->type = static_cast<Type>(get(avail + 4, 2));
    frame->reqId = static_cast<uint32_t>(get(avail + 6, 4));
    frame->body.assign(avail + 4 + kHeader, len - kHeader);
    off_ += 4 + len;
    if (off_ == buf_.size()) {  // everything consumed: reuse the buffer from the start
        buf_.clear();
        off_ = 0;
    }
    return true;
}

}} // namespace sup::wire
