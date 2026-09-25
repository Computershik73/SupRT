// Voice notes: WhatsApp sends Ogg/Opus, which neither Windows Phone 8.1's nor
// Windows 10's MediaElement plays. Opus is already linked in (BaileysCPP
// decodes it for waveforms), so the core turns a downloaded note into a WAV
// file the system player understands.
#include <opus.h>

#include <cstdint>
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

}  // namespace wacore
