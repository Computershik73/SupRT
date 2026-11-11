#include "chat/voicenote.h"

#include <algorithm>
#include <cstring>
#include <memory>

#include <opus.h>

namespace sup::voice {

namespace {

constexpr int kRate = 16000;      // WhatsApp's voice notes: 16 kHz mono
constexpr int kFrame = 320;       // 20 ms
constexpr int kMaxFrame = 1920;   // 120 ms, Opus' longest, at 16 kHz
constexpr int kBitrate = 24000;
constexpr size_t kPacketsPerPage = 50;  // a page a second

uint16_t le16(const uint8_t *p) { return uint16_t(p[0] | (p[1] << 8)); }
uint32_t le32(const uint8_t *p)
{
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
uint64_t le64(const uint8_t *p) { return uint64_t(le32(p)) | (uint64_t(le32(p + 4)) << 32); }

void put(Bytes &b, const char *s) { b.insert(b.end(), s, s + std::strlen(s)); }
void put16(Bytes &b, uint16_t v) { b.push_back(uint8_t(v)); b.push_back(uint8_t(v >> 8)); }
void put32(Bytes &b, uint32_t v) { put16(b, uint16_t(v)); put16(b, uint16_t(v >> 16)); }
void put64(Bytes &b, uint64_t v) { put32(b, uint32_t(v)); put32(b, uint32_t(v >> 32)); }

bool fail(std::string *error, const char *why)
{
    if (error) *error = why;
    return false;
}

// The first channel of a RIFF WAV as -1..1, and its rate.
bool wavSamples(const Bytes &b, std::vector<float> *out, uint32_t *rate, std::string *error)
{
    if (b.size() < 12 || std::memcmp(b.data(), "RIFF", 4) != 0 || std::memcmp(b.data() + 8, "WAVE", 4) != 0)
        return fail(error, "not a WAV file");
    uint16_t format = 0, channels = 0, bits = 0;
    uint32_t sampleRate = 0;
    const uint8_t *data = nullptr;
    size_t dataSize = 0;
    for (size_t i = 12; i + 8 <= b.size();) {
        const uint32_t len = le32(b.data() + i + 4);
        const uint8_t *body = b.data() + i + 8;
        const size_t avail = b.size() - (i + 8);
        if (std::memcmp(b.data() + i, "fmt ", 4) == 0 && len >= 16 && avail >= 16) {
            format = le16(body);
            channels = le16(body + 2);
            sampleRate = le32(body + 4);
            bits = le16(body + 14);
            if (format == 0xFFFE && len >= 26 && avail >= 26) format = le16(body + 24);  // extensible: its subformat
        } else if (std::memcmp(b.data() + i, "data", 4) == 0) {
            data = body;
            dataSize = std::min<size_t>(len, avail);  // a recording cut short may claim more
            break;
        }
        i += 8 + size_t(len) + (len & 1);
    }
    const size_t bytes = bits / 8;
    if (!data || !channels || !sampleRate || (format != 1 && format != 3) || bytes == 0 || bytes > 4 ||
        (format == 3 && bits != 32))
        return fail(error, "unsupported WAV format");
    const size_t stride = bytes * channels, n = dataSize / stride;
    out->resize(n);
    for (size_t k = 0; k < n; ++k) {
        const uint8_t *s = data + k * stride;
        float v;
        if (format == 3) {
            std::memcpy(&v, s, 4);
        } else if (bits == 8) {
            v = (int(s[0]) - 128) / 128.0f;
        } else if (bits == 16) {
            v = int16_t(le16(s)) / 32768.0f;
        } else if (bits == 24) {
            v = (int32_t((uint32_t(s[0]) << 8) | (uint32_t(s[1]) << 16) | (uint32_t(s[2]) << 24)) >> 8) / 8388608.0f;
        } else {
            v = int32_t(le32(s)) / 2147483648.0f;
        }
        (*out)[k] = std::clamp(v, -1.0f, 1.0f);
    }
    *rate = sampleRate;
    return true;
}

// Linear: the app records at 16 kHz already; this is for a WAV that is not.
std::vector<float> resample(const std::vector<float> &in, uint32_t rate)
{
    if (rate == uint32_t(kRate) || in.empty()) return in;
    std::vector<float> out(size_t(double(in.size()) * kRate / rate));
    for (size_t j = 0; j < out.size(); ++j) {
        const double pos = double(j) * rate / kRate;
        const size_t a = std::min(size_t(pos), in.size() - 1);
        const float x1 = a + 1 < in.size() ? in[a + 1] : in[a];
        out[j] = in[a] + float((x1 - in[a]) * (pos - double(a)));
    }
    return out;
}

uint32_t crc(const uint8_t *p, size_t n)
{
    static uint32_t table[256];
    static const bool made = [] {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t r = i << 24;
            for (int k = 0; k < 8; ++k) r = (r & 0x80000000u) ? (r << 1) ^ 0x04C11DB7u : r << 1;
            table[i] = r;
        }
        return true;
    }();
    (void)made;
    uint32_t c = 0;
    for (size_t i = 0; i < n; ++i) c = (c << 8) ^ table[((c >> 24) ^ p[i]) & 0xFF];
    return c;
}

// One Ogg logical stream, whole packets per page (RFC 3533).
class OggWriter {
public:
    explicit OggWriter(Bytes &out) : out_(out) {}
    bool fits(size_t len) const { return lacing_.size() + len / 255 + 1 <= 255; }
    void add(const uint8_t *p, size_t len)
    {
        for (size_t left = len;; left -= 255) {
            lacing_.push_back(uint8_t(std::min<size_t>(left, 255)));
            if (left < 255) break;
        }
        body_.insert(body_.end(), p, p + len);
        ++packets_;
    }
    size_t packets() const { return packets_; }
    void flush(uint64_t granule, uint8_t flags)
    {
        const size_t start = out_.size();
        put(out_, "OggS");
        out_.push_back(0);
        out_.push_back(flags);
        put64(out_, granule);
        put32(out_, 0x53757052);  // serial: "SupR"
        put32(out_, seq_++);
        put32(out_, 0);           // the CRC, below
        out_.push_back(uint8_t(lacing_.size()));
        out_.insert(out_.end(), lacing_.begin(), lacing_.end());
        out_.insert(out_.end(), body_.begin(), body_.end());
        const uint32_t c = crc(out_.data() + start, out_.size() - start);
        for (int k = 0; k < 4; ++k) out_[start + 22 + k] = uint8_t(c >> (8 * k));
        lacing_.clear();
        body_.clear();
        packets_ = 0;
    }

private:
    Bytes &out_;
    std::vector<uint8_t> lacing_;
    Bytes body_;
    size_t packets_ = 0;
    uint32_t seq_ = 0;
};

} // namespace

bool encode(const Bytes &wav, Bytes *ogg, std::string *error)
{
    std::vector<float> pcm;
    uint32_t rate = 0;
    if (!wavSamples(wav, &pcm, &rate, error)) return false;
    pcm = resample(pcm, rate);
    int err = 0;
    std::unique_ptr<OpusEncoder, void (*)(OpusEncoder *)> enc(
        opus_encoder_create(kRate, 1, OPUS_APPLICATION_VOIP, &err), opus_encoder_destroy);
    if (err != OPUS_OK || !enc) return fail(error, "opus_encoder_create failed");
    opus_encoder_ctl(enc.get(), OPUS_SET_BITRATE(kBitrate));
    opus_int32 lookahead = 0;
    opus_encoder_ctl(enc.get(), OPUS_GET_LOOKAHEAD(&lookahead));
    const uint16_t preSkip = uint16_t(lookahead * 3);  // in 48 kHz samples, as Ogg/Opus counts
    const uint64_t end = preSkip + uint64_t(pcm.size()) * 3;

    ogg->clear();
    OggWriter w(*ogg);
    Bytes head;
    put(head, "OpusHead");
    head.push_back(1);  // version
    head.push_back(1);  // channels
    put16(head, preSkip);
    put32(head, kRate);
    put16(head, 0);     // gain
    head.push_back(0);  // mapping family
    w.add(head.data(), head.size());
    w.flush(0, 2);      // beginning of stream
    Bytes tags;
    put(tags, "OpusTags");
    put32(tags, 3);
    put(tags, "Sup");
    put32(tags, 0);
    w.add(tags.data(), tags.size());
    w.flush(0, 0);

    // Frames until the encoder's lookahead is out too.
    const size_t frames = (pcm.size() + size_t(lookahead) + kFrame - 1) / kFrame;
    std::vector<float> frame(kFrame);
    unsigned char packet[1500];
    for (size_t f = 0; f < frames; ++f) {
        std::fill(frame.begin(), frame.end(), 0.0f);
        const size_t from = f * kFrame;
        if (from < pcm.size())
            std::copy(pcm.begin() + from, pcm.begin() + std::min(from + kFrame, pcm.size()), frame.begin());
        const int len = opus_encode_float(enc.get(), frame.data(), kFrame, packet, sizeof packet);
        if (len < 0) return fail(error, "opus_encode failed");
        if (!w.fits(size_t(len))) w.flush(std::min<uint64_t>(uint64_t(f) * kFrame * 3, end), 0);
        w.add(packet, size_t(len));
        const bool last = f + 1 == frames;
        if (last || w.packets() == kPacketsPerPage)
            w.flush(std::min<uint64_t>(uint64_t(f + 1) * kFrame * 3, end), last ? 4 : 0);
    }
    if (frames == 0) w.flush(end, 4);
    return true;
}

bool decode(const Bytes &ogg, Bytes *wav, std::string *error)
{
    std::vector<Bytes> packets;
    Bytes current;
    uint64_t granule = ~uint64_t(0);
    for (size_t i = 0; i + 27 <= ogg.size();) {
        if (std::memcmp(ogg.data() + i, "OggS", 4) != 0) return fail(error, "not an Ogg stream");
        const size_t segments = ogg[i + 26], header = 27 + segments;
        if (i + header > ogg.size()) return fail(error, "truncated Ogg page");
        size_t at = i + header;
        for (size_t s = 0; s < segments; ++s) {
            const size_t len = ogg[i + 27 + s];
            if (at + len > ogg.size()) return fail(error, "truncated Ogg page");
            current.insert(current.end(), ogg.begin() + at, ogg.begin() + at + len);
            at += len;
            if (len < 255) packets.push_back(std::move(current)), current.clear();
        }
        const uint64_t g = le64(ogg.data() + i + 6);
        if (g != ~uint64_t(0)) granule = g;
        i = at;
    }
    if (packets.size() < 2 || packets[0].size() < 19 || std::memcmp(packets[0].data(), "OpusHead", 8) != 0)
        return fail(error, "not Ogg/Opus");
    const uint64_t preSkip = le16(packets[0].data() + 10);
    int err = 0;
    std::unique_ptr<OpusDecoder, void (*)(OpusDecoder *)> dec(opus_decoder_create(kRate, 1, &err), opus_decoder_destroy);
    if (err != OPUS_OK || !dec) return fail(error, "opus_decoder_create failed");
    std::vector<int16_t> pcm;
    opus_int16 buf[kMaxFrame];
    for (size_t p = 2; p < packets.size(); ++p) {  // after OpusHead and OpusTags
        const int n = opus_decode(dec.get(), packets[p].data(), opus_int32(packets[p].size()), buf, kMaxFrame, 0);
        if (n < 0) continue;  // a damaged packet: its 20 ms left out
        pcm.insert(pcm.end(), buf, buf + n);
    }
    size_t skip = size_t(preSkip / 3), total = pcm.size() > skip ? pcm.size() - skip : 0;
    if (granule != ~uint64_t(0) && granule >= preSkip) total = std::min<size_t>(total, size_t((granule - preSkip) / 3));

    wav->clear();
    put(*wav, "RIFF");
    put32(*wav, uint32_t(36 + total * 2));
    put(*wav, "WAVEfmt ");
    put32(*wav, 16);
    put16(*wav, 1);           // PCM
    put16(*wav, 1);           // mono
    put32(*wav, kRate);
    put32(*wav, kRate * 2);   // bytes a second
    put16(*wav, 2);           // block
    put16(*wav, 16);          // bits
    put(*wav, "data");
    put32(*wav, uint32_t(total * 2));
    for (size_t k = 0; k < total; ++k) put16(*wav, uint16_t(pcm[skip + k]));
    return true;
}

} // namespace sup::voice
