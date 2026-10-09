// Voice notes: WhatsApp sends Ogg/Opus, which neither Windows Phone 8.1's nor
// Windows 10's MediaElement plays. Opus is already linked in (BaileysCPP
// decodes it for waveforms), so the core turns a downloaded note into a WAV
// file the system player understands.
#include <opus.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "util.h"

namespace wacore {

namespace {

uint32_t le32(const uint8_t* p) {
  return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }

// Packets of the first logical stream of an Ogg file.
std::vector<std::vector<uint8_t>> oggPackets(const std::vector<uint8_t>& b) {
  std::vector<std::vector<uint8_t>> packets;
  std::vector<uint8_t> current;
  uint32_t serial = 0;
  bool haveSerial = false;
  for (size_t i = 0; i + 27 <= b.size();) {
    if (std::memcmp(b.data() + i, "OggS", 4) != 0) break;
    const uint32_t pageSerial = le32(b.data() + i + 14);
    const size_t segs = b[i + 26];
    if (i + 27 + segs > b.size()) break;
    size_t body = i + 27 + segs;
    if (!haveSerial) {
      serial = pageSerial;
      haveSerial = true;
    }
    const bool mine = pageSerial == serial;
    for (size_t s = 0; s < segs; ++s) {
      const size_t len = b[i + 27 + s];
      if (body + len > b.size()) break;
      if (mine) current.insert(current.end(), b.begin() + body, b.begin() + body + len);
      body += len;
      if (len < 255 && mine) {
        packets.push_back(std::move(current));
        current.clear();
      }
    }
    i = body;
  }
  return packets;
}

void put16(std::string& s, uint16_t v) {
  s += char(v & 0xff);
  s += char(v >> 8);
}
void put32(std::string& s, uint32_t v) {
  for (int i = 0; i < 4; i++) s += char((v >> (8 * i)) & 0xff);
}

}  // namespace

// Decodes `oggPath` to 16-bit mono WAV at `wavPath`. 16 kHz is plenty for
// speech and keeps a minute of voice under 2 MB.
bool voiceToWav(const std::string& oggPath, const std::string& wavPath) {
  std::ifstream in(pathFromUtf8(oggPath), std::ios::binary);
  if (!in) return false;
  const std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), {});
  const auto packets = oggPackets(b);
  if (packets.size() < 3 || packets[0].size() < 19 || std::memcmp(packets[0].data(), "OpusHead", 8) != 0)
    return false;

  constexpr int kRate = 16000;
  const int channels = std::max(1, std::min(2, int(packets[0][9])));
  // Pre-skip is counted at 48 kHz.
  size_t preSkip = le16(packets[0].data() + 10) * kRate / 48000;

  int err = 0;
  OpusDecoder* dec = opus_decoder_create(kRate, channels, &err);
  if (err != OPUS_OK || !dec) return false;

  std::vector<int16_t> pcm(size_t(5760) * channels);
  std::vector<int16_t> mono;
  mono.reserve(size_t(kRate) * 60);
  for (size_t p = 2; p < packets.size(); ++p) {  // after OpusHead and OpusTags
    const int n = opus_decode(dec, packets[p].data(), int(packets[p].size()), pcm.data(), 5760, 0);
    if (n < 0) continue;
    for (int f = 0; f < n; ++f) {
      if (preSkip) {
        --preSkip;
        continue;
      }
      int v = pcm[size_t(f) * channels];
      if (channels == 2) v = (v + pcm[size_t(f) * 2 + 1]) / 2;
      mono.push_back(int16_t(v));
    }
  }
  opus_decoder_destroy(dec);
  if (mono.empty()) return false;

  std::string h;
  const uint32_t dataBytes = uint32_t(mono.size() * 2);
  h += "RIFF";
  put32(h, 36 + dataBytes);
  h += "WAVEfmt ";
  put32(h, 16);
  put16(h, 1);  // PCM
  put16(h, 1);  // mono
  put32(h, kRate);
  put32(h, kRate * 2);
  put16(h, 2);
  put16(h, 16);
  h += "data";
  put32(h, dataBytes);

  const std::filesystem::path out = pathFromUtf8(wavPath);
  std::filesystem::path tmp = out;
  tmp += ".part";
  {
    std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
    o.write(h.data(), std::streamsize(h.size()));
    o.write(reinterpret_cast<const char*>(mono.data()), std::streamsize(dataBytes));
    if (!o) return false;
  }
  std::error_code ec;
  std::filesystem::rename(tmp, out, ec);
  return !ec;
}

// ------------------------------------------------------------ recording

namespace {

// Ogg page CRC: polynomial 0x04c11db7, no reflection, initial 0.
uint32_t oggCrc(const uint8_t* d, size_t n) {
  static uint32_t table[256];
  static bool ready = false;
  if (!ready) {
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t r = i << 24;
      for (int k = 0; k < 8; ++k) r = (r & 0x80000000u) ? (r << 1) ^ 0x04c11db7u : r << 1;
      table[i] = r;
    }
    ready = true;
  }
  uint32_t crc = 0;
  for (size_t i = 0; i < n; ++i) crc = (crc << 8) ^ table[((crc >> 24) ^ d[i]) & 0xff];
  return crc;
}

class OggWriter {
 public:
  explicit OggWriter(uint32_t serial) : serial_(serial) {}

  // One page per call: each header packet alone, audio a second at a time.
  void page(const std::vector<std::string>& packets, uint64_t granule, uint8_t flags) {
    std::string lacing;
    std::string body;
    for (const std::string& p : packets) {
      size_t left = p.size();
      while (left >= 255) {
        lacing += char(255);
        left -= 255;
      }
      lacing += char(left);
      body += p;
    }
    std::string h = "OggS";
    h += char(0);
    h += char(flags);
    for (int i = 0; i < 8; ++i) h += char((granule >> (8 * i)) & 0xff);
    put32(h, serial_);
    put32(h, seq_++);
    put32(h, 0);  // CRC, below
    h += char(lacing.size());
    h += lacing;
    h += body;
    const uint32_t crc = oggCrc(reinterpret_cast<const uint8_t*>(h.data()), h.size());
    for (int i = 0; i < 4; ++i) h[22 + i] = char((crc >> (8 * i)) & 0xff);
    out_ += h;
  }
  const std::string& bytes() const { return out_; }

 private:
  uint32_t serial_;
  uint32_t seq_ = 0;
  std::string out_;
};

// 16-bit or float WAV -> mono samples in [-1, 1] and the sample rate.
bool readWav(const std::vector<uint8_t>& b, std::vector<float>& mono, int& rate) {
  if (b.size() < 12 || std::memcmp(b.data(), "RIFF", 4) != 0 || std::memcmp(b.data() + 8, "WAVE", 4) != 0)
    return false;
  int format = 0, channels = 0, bits = 0;
  rate = 0;
  for (size_t i = 12; i + 8 <= b.size();) {
    const uint32_t size = le32(b.data() + i + 4);
    const size_t body = i + 8;
    const size_t end = std::min(b.size(), body + size);
    if (std::memcmp(b.data() + i, "fmt ", 4) == 0 && size >= 16) {
      format = le16(b.data() + body);
      channels = le16(b.data() + body + 2);
      rate = int(le32(b.data() + body + 4));
      bits = le16(b.data() + body + 14);
      if (format == 0xFFFE && size >= 26) format = le16(b.data() + body + 24);  // WAVE_FORMAT_EXTENSIBLE
    } else if (std::memcmp(b.data() + i, "data", 4) == 0) {
      if (channels <= 0 || rate <= 0) return false;
      const size_t frame = size_t(channels) * size_t(bits / 8);
      if (frame == 0) return false;
      for (size_t f = body; f + frame <= end; f += frame) {
        float sum = 0;
        for (int c = 0; c < channels; ++c) {
          const uint8_t* p = b.data() + f + size_t(c) * size_t(bits / 8);
          if (format == 1 && bits == 16) {
            sum += float(int16_t(le16(p))) / 32768.0f;
          } else if (format == 3 && bits == 32) {
            float v;
            std::memcpy(&v, p, 4);
            sum += v;
          } else {
            return false;
          }
        }
        mono.push_back(sum / float(channels));
      }
      return !mono.empty();
    }
    i = body + size + (size & 1);
  }
  return false;
}

}  // namespace

// A recorded WAV -> an Ogg/Opus voice note as WhatsApp sends them (mono
// speech). The duration and the 64-bar waveform go into the message.
bool wavToVoice(const std::string& wavPath, const std::string& oggPath, uint32_t& seconds, std::string& waveform) {
  std::ifstream in(pathFromUtf8(wavPath), std::ios::binary);
  if (!in) return false;
  const std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), {});
  std::vector<float> src;
  int srcRate = 0;
  if (!readWav(b, src, srcRate)) return false;

  // Opus takes 8/12/16/24/48 kHz; anything else is resampled to 16 kHz.
  int rate = srcRate;
  std::vector<float> pcm;
  if (rate == 8000 || rate == 12000 || rate == 16000 || rate == 24000 || rate == 48000) {
    pcm = std::move(src);
  } else {
    rate = 16000;
    const double step = double(srcRate) / rate;
    const size_t n = size_t(double(src.size()) / step);
    pcm.resize(n);
    for (size_t i = 0; i < n; ++i) {
      const double x = double(i) * step;
      const size_t k = size_t(x);
      const double t = x - double(k);
      const float a = src[std::min(k, src.size() - 1)], c = src[std::min(k + 1, src.size() - 1)];
      pcm[i] = float(a + (c - a) * t);
    }
  }
  if (pcm.size() < size_t(rate) / 5) return false;  // under 0.2 s: nothing said
  seconds = uint32_t((pcm.size() + size_t(rate) / 2) / size_t(rate));
  if (seconds == 0) seconds = 1;

  // Waveform: 64 bars, 0..100, the loudest = 100.
  {
    std::vector<float> bars(64, 0.0f);
    const size_t per = std::max<size_t>(1, pcm.size() / 64);
    float top = 0;
    for (size_t i = 0; i < 64; ++i) {
      double acc = 0;
      size_t n = 0;
      for (size_t k = i * per; k < std::min(pcm.size(), (i + 1) * per); ++k, ++n) acc += double(pcm[k]) * pcm[k];
      bars[i] = n ? float(std::sqrt(acc / double(n))) : 0.0f;
      top = std::max(top, bars[i]);
    }
    waveform.clear();
    for (float v : bars) waveform += char(top > 0 ? int(std::lround(v / top * 100.0f)) : 0);
  }

  int err = 0;
  OpusEncoder* enc = opus_encoder_create(rate, 1, OPUS_APPLICATION_VOIP, &err);
  if (err != OPUS_OK || !enc) return false;
  opus_encoder_ctl(enc, OPUS_SET_BITRATE(24000));
  opus_encoder_ctl(enc, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
  opus_int32 lookahead = 0;
  opus_encoder_ctl(enc, OPUS_GET_LOOKAHEAD(&lookahead));
  const uint32_t scale = 48000 / uint32_t(rate);  // granule positions count 48 kHz samples
  const uint16_t preSkip = uint16_t(uint32_t(lookahead) * scale);

  OggWriter ogg(0x57614331u);
  {
    std::string head = "OpusHead";
    head += char(1);  // version
    head += char(1);  // channels
    put16(head, preSkip);
    put32(head, uint32_t(rate));
    put16(head, 0);   // output gain
    head += char(0);  // channel mapping family
    ogg.page({head}, 0, 0x02);
    std::string tags = "OpusTags";
    const std::string vendor = "WaCore";
    put32(tags, uint32_t(vendor.size()));
    tags += vendor;
    put32(tags, 0);
    ogg.page({tags}, 0, 0);
  }

  // RFC 7845 layout, as opusenc writes it: granule positions count the 48 kHz
  // samples the packets so far decode to, from 0; the packets cover the
  // pre-skip plus all of the input (the encoder's lookahead delays it, so
  // there is a frame more at the end); and the last page's granule, pre-skip
  // + input, trims what is past the input.
  const int frame = rate / 50;  // 20 ms
  std::vector<float> chunk(size_t(frame), 0.0f);
  std::vector<unsigned char> packet(1500);
  std::vector<std::string> pending;
  const uint64_t inputSamples = uint64_t(pcm.size());
  const uint64_t needed = uint64_t(preSkip) / scale + inputSamples;  // at the input rate
  const size_t frames = size_t((needed + uint64_t(frame) - 1) / uint64_t(frame));
  bool ok = true;
  for (size_t f = 0; f < frames; ++f) {
    const size_t at = f * size_t(frame);
    const size_t n = at < pcm.size() ? std::min(size_t(frame), pcm.size() - at) : 0;
    std::fill(chunk.begin(), chunk.end(), 0.0f);
    if (n) std::memcpy(chunk.data(), pcm.data() + at, n * sizeof(float));
    const int len = opus_encode_float(enc, chunk.data(), frame, packet.data(), int(packet.size()));
    if (len < 0) {
      ok = false;
      break;
    }
    pending.emplace_back(reinterpret_cast<const char*>(packet.data()), size_t(len));
    const bool last = f + 1 == frames;
    if (pending.size() == 50 || last) {
      const uint64_t decoded = uint64_t(f + 1) * uint64_t(frame) * scale;
      const uint64_t granule = last ? uint64_t(preSkip) + inputSamples * scale : decoded;
      ogg.page(pending, granule, last ? 0x04 : 0);
      pending.clear();
    }
  }
  opus_encoder_destroy(enc);
  if (!ok) return false;

  const std::filesystem::path out = pathFromUtf8(oggPath);
  std::filesystem::path tmp = out;
  tmp += ".part";
  {
    std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
    o.write(ogg.bytes().data(), std::streamsize(ogg.bytes().size()));
    if (!o) return false;
  }
  std::error_code ec;
  std::filesystem::remove(out, ec);
  std::filesystem::rename(tmp, out, ec);
  return !ec;
}

}  // namespace wacore
