// WaCore's own tests (desktop x64, native/build-tests.cmd): the parts of the
// core that do not need a WhatsApp connection.
//
//   VoiceEncode  wa_voice_encode: WAV in, Ogg/Opus voice note out - the Ogg
//                framing checked page by page (CRC, sequence, flags, granule
//                positions), the Opus headers, and the packets decoded again
//                with libopus (sample counts, the tone that went in).
//   VoiceToWav   the decoder the app plays received notes through.
//   Proxy        wacore::net: makeProxyUrl, proxyFor, proxyDisplay,
//                checkProxyUrl and the wa_set_proxy* / wa_network_info calls.
//   Store        the SQLite message store on a temporary folder: chats,
//                messages, unread counts, previews, paging, contacts, protos.
//   Json         the JSON writer (escaping, invalid UTF-8 re-encoded from the
//                ANSI code page), JsonIn, the path/file-name helpers: names
//                made of remote data (safeFileName, fileIn) and the
//                extension of a downloaded file (mediaExtension), traversal
//                strings included.
//
// The sources are WaCore.dll's, compiled into a static library with the DLL's
// flags (native/tests/CMakeLists.txt).
#include <gtest/gtest.h>
#include <opus.h>
#include <sqlite3.h>
#include <yyjson.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "common.h"  // wa::base64Decode
#include "net_config.h"
#include "store.h"
#include "util.h"
#include "wa_core.h"

#include <windows.h>  // after WAProto.pb.h (store.h): winnt.h's DELETE

namespace wacore {
// audio.cpp (api.cpp declares them the same way)
bool voiceToWav(const std::string& oggPath, const std::string& wavPath);
}  // namespace wacore

namespace fs = std::filesystem;

namespace {

// ------------------------------------------------------------------ helpers

// One folder per test program under %TEMP%, removed at the end. The first
// Store makes its folder SQLite's temporary directory for the process
// (sqlite3_win32_set_directory8), so nothing is removed before the end.
fs::path gRoot;

class TempRoot : public ::testing::Environment {
 public:
  void SetUp() override {
    gRoot = fs::temp_directory_path() / ("wacore-tests-" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(gRoot, ec);
    fs::create_directories(gRoot);
  }
  void TearDown() override {
    std::error_code ec;
    fs::remove_all(gRoot, ec);
  }
};
::testing::Environment* const kTempRoot = ::testing::AddGlobalTestEnvironment(new TempRoot);

// A fresh folder for the running test.
fs::path testDir() {
  const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
  fs::path d = gRoot / (std::string(info->test_suite_name()) + "." + info->name());
  fs::create_directories(d);
  return d;
}

std::string u8(const fs::path& p) { return wacore::pathToUtf8(p); }

std::string readFile(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

void writeFile(const fs::path& p, const std::string& data) {
  std::ofstream f(p, std::ios::binary | std::ios::trunc);
  f.write(data.data(), std::streamsize(data.size()));
}

void put16(std::string& s, uint32_t v) {
  s += char(v & 0xff);
  s += char((v >> 8) & 0xff);
}
void put32(std::string& s, uint32_t v) {
  for (int i = 0; i < 4; ++i) s += char((v >> (8 * i)) & 0xff);
}
uint16_t le16(const std::string& s, size_t at) {
  return uint16_t(uint8_t(s[at]) | (uint8_t(s[at + 1]) << 8));
}
uint32_t le32(const std::string& s, size_t at) {
  return uint32_t(uint8_t(s[at])) | (uint32_t(uint8_t(s[at + 1])) << 8) | (uint32_t(uint8_t(s[at + 2])) << 16) |
         (uint32_t(uint8_t(s[at + 3])) << 24);
}
uint64_t le64(const std::string& s, size_t at) {
  return uint64_t(le32(s, at)) | (uint64_t(le32(s, at + 4)) << 32);
}

// A WAV file: `format` 1 = 16-bit PCM, 3 = 32-bit float; `extensible` wraps it
// in WAVE_FORMAT_EXTENSIBLE (what Windows' recorders write). A LIST chunk of
// odd size sits before "data", as some recorders put one there.
void writeWav(const fs::path& p, int rate, int channels, int format, const std::vector<float>& interleaved,
              bool extensible = false, int bitsOverride = 0) {
  const int bits = bitsOverride ? bitsOverride : (format == 1 ? 16 : 32);
  std::string data;
  for (float v : interleaved) {
    if (format == 1 && bits == 16) {
      const auto s = int16_t(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767.0f));
      data.append(reinterpret_cast<const char*>(&s), 2);
    } else if (format == 3) {
      data.append(reinterpret_cast<const char*>(&v), 4);
    } else {  // 8 or 24-bit PCM: written, but not something the encoder takes
      const auto s = int32_t(std::lround(std::clamp(v, -1.0f, 1.0f) * 8388607.0f));
      data.append(reinterpret_cast<const char*>(&s), size_t(bits / 8));
    }
  }
  std::string fmt;
  put16(fmt, extensible ? 0xFFFE : uint32_t(format));
  put16(fmt, uint32_t(channels));
  put32(fmt, uint32_t(rate));
  put32(fmt, uint32_t(rate * channels * bits / 8));
  put16(fmt, uint32_t(channels * bits / 8));
  put16(fmt, uint32_t(bits));
  if (extensible) {
    put16(fmt, 22);                         // cbSize
    put16(fmt, uint32_t(bits));             // valid bits
    put32(fmt, channels == 2 ? 3u : 4u);    // channel mask
    put32(fmt, uint32_t(format));           // SubFormat {0000000X-0000-0010-8000-00AA00389B71}
    put16(fmt, 0);
    put16(fmt, 0x10);
    fmt += std::string("\x80\x00\x00\xAA\x00\x38\x9B\x71", 8);
  }
  std::string body = "WAVE";
  body += "fmt ";
  put32(body, uint32_t(fmt.size()));
  body += fmt;
  body += "LIST";
  put32(body, 5);
  body += std::string("INFOx\0", 6);  // 5 bytes + pad
  body += "data";
  put32(body, uint32_t(data.size()));
  body += data;
  std::string file = "RIFF";
  put32(file, uint32_t(body.size()));
  file += body;
  writeFile(p, file);
}

constexpr double kPi = 3.14159265358979323846;

// A 440 Hz tone whose loudness rises from 0.1 to 0.9: the waveform's last bar
// is the loudest.
std::vector<float> rampTone(int rate, double seconds, int channels = 1) {
  const auto n = size_t(std::llround(seconds * rate));
  std::vector<float> out;
  out.reserve(n * size_t(channels));
  for (size_t i = 0; i < n; ++i) {
    const double t = double(i) / rate;
    const double amp = 0.1 + 0.8 * double(i) / double(n);
    const auto v = float(amp * std::sin(2 * kPi * 440.0 * t));
    for (int c = 0; c < channels; ++c) out.push_back(v);
  }
  return out;
}

// The strongest frequency between 100 Hz and 4 kHz (Goertzel, 5 Hz steps) of
// half a second from the middle of `pcm`.
double dominantFrequency(const std::vector<float>& pcm, int rate) {
  const size_t n = std::min(pcm.size(), size_t(rate / 2));
  const size_t from = (pcm.size() - n) / 2;
  double best = 0, bestPower = -1;
  for (double f = 100; f <= 4000; f += 5) {
    const double c = 2 * std::cos(2 * kPi * f / rate);
    double s1 = 0, s2 = 0;
    for (size_t i = from; i < from + n; ++i) {
      const double s = pcm[i] + c * s1 - s2;
      s2 = s1;
      s1 = s;
    }
    const double power = s1 * s1 + s2 * s2 - c * s1 * s2;
    if (power > bestPower) bestPower = power, best = f;
  }
  return best;
}

double rms(const std::vector<float>& pcm) {
  double acc = 0;
  for (float v : pcm) acc += double(v) * v;
  return pcm.empty() ? 0 : std::sqrt(acc / double(pcm.size()));
}

// RFC 7845's Ogg CRC (polynomial 0x04C11DB7, not reflected, initial 0, no
// final xor), bit by bit: independent of the encoder's table.
uint32_t oggCrcRef(const std::string& page) {
  uint32_t crc = 0;
  for (unsigned char c : page) {
    crc ^= uint32_t(c) << 24;
    for (int k = 0; k < 8; ++k) crc = (crc & 0x80000000u) ? (crc << 1) ^ 0x04C11DB7u : crc << 1;
  }
  return crc;
}

struct OggPage {
  uint8_t flags = 0;
  uint64_t granule = 0;
  uint32_t serial = 0, seq = 0;
  bool crcOk = false;
  std::vector<std::string> packets;  // packets that end on this page
  bool openAtEnd = false;            // the last segment is 255: a packet continues
};

// Every page of an Ogg file; nullopt when the bytes are not Ogg pages end to end.
std::optional<std::vector<OggPage>> parseOgg(const std::string& b) {
  std::vector<OggPage> pages;
  std::string partial;
  size_t i = 0;
  while (i < b.size()) {
    if (i + 27 > b.size() || b.compare(i, 4, "OggS") != 0 || b[i + 4] != 0) return std::nullopt;
    OggPage pg;
    pg.flags = uint8_t(b[i + 5]);
    pg.granule = le64(b, i + 6);
    pg.serial = le32(b, i + 14);
    pg.seq = le32(b, i + 18);
    const uint32_t crc = le32(b, i + 22);
    const size_t segs = uint8_t(b[i + 26]);
    if (i + 27 + segs > b.size()) return std::nullopt;
    size_t bodyLen = 0;
    for (size_t s = 0; s < segs; ++s) bodyLen += uint8_t(b[i + 27 + s]);
    const size_t end = i + 27 + segs + bodyLen;
    if (end > b.size()) return std::nullopt;
    std::string page = b.substr(i, end - i);
    for (int k = 0; k < 4; ++k) page[22 + k] = 0;
    pg.crcOk = oggCrcRef(page) == crc;
    size_t at = i + 27 + segs;
    for (size_t s = 0; s < segs; ++s) {
      const size_t len = uint8_t(b[i + 27 + s]);
      partial.append(b, at, len);
      at += len;
      if (len < 255) {
        pg.packets.push_back(std::move(partial));
        partial.clear();
      }
    }
    pg.openAtEnd = segs > 0 && uint8_t(b[i + 27 + segs - 1]) == 255;
    pages.push_back(std::move(pg));
    i = end;
  }
  return pages;
}

// --------------------------------------------------------------- JSON reading

class Doc {
 public:
  explicit Doc(const std::string& text) : doc_(yyjson_read(text.data(), text.size(), 0)) {}
  ~Doc() { yyjson_doc_free(doc_); }
  Doc(const Doc&) = delete;
  Doc& operator=(const Doc&) = delete;
  bool ok() const { return doc_ != nullptr; }
  yyjson_val* root() const { return doc_ ? yyjson_doc_get_root(doc_) : nullptr; }

 private:
  yyjson_doc* doc_;
};

yyjson_val* at(yyjson_val* arr, size_t i) { return yyjson_arr_get(arr, i); }
yyjson_val* get(yyjson_val* obj, const char* key) { return yyjson_obj_get(obj, key); }
bool has(yyjson_val* obj, const char* key) { return get(obj, key) != nullptr; }
std::string str(yyjson_val* obj, const char* key) {
  yyjson_val* v = get(obj, key);
  return yyjson_is_str(v) ? std::string(yyjson_get_str(v), yyjson_get_len(v)) : std::string("<missing>");
}
int64_t num(yyjson_val* obj, const char* key) {
  yyjson_val* v = get(obj, key);
  return yyjson_is_int(v) ? yyjson_get_sint(v) : INT64_MIN;
}
bool flag(yyjson_val* obj, const char* key) { return yyjson_is_true(get(obj, key)); }
size_t count(yyjson_val* arr) { return yyjson_arr_size(arr); }

// The values of `key` in an array of objects, in order.
std::vector<std::string> column(yyjson_val* arr, const char* key) {
  std::vector<std::string> out;
  for (size_t i = 0; i < count(arr); ++i) out.push_back(str(at(arr, i), key));
  return out;
}

using Strings = std::vector<std::string>;

// RFC 3629 UTF-8: no overlong forms, no surrogates, nothing past U+10FFFF.
bool strictUtf8(std::string_view s) {
  size_t i = 0;
  while (i < s.size()) {
    const auto c = uint8_t(s[i]);
    int n = 0;
    uint32_t cp = 0;
    if (c < 0x80) {
      ++i;
      continue;
    }
    if (c >= 0xC2 && c <= 0xDF) n = 1, cp = c & 0x1F;
    else if (c >= 0xE0 && c <= 0xEF) n = 2, cp = c & 0x0F;
    else if (c >= 0xF0 && c <= 0xF4) n = 3, cp = c & 0x07;
    else return false;
    if (i + size_t(n) >= s.size()) return false;  // cut short
    for (int k = 1; k <= n; ++k) {
      const auto d = uint8_t(s[i + size_t(k)]);
      if ((d & 0xC0) != 0x80) return false;
      cp = (cp << 6) | (d & 0x3F);
    }
    if ((n == 2 && cp < 0x800) || (n == 3 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp <= 0xDFFF))
      return false;
    i += size_t(n) + 1;
  }
  return true;
}

// What Json does with text that is not UTF-8: the ANSI code page's reading of it.
std::string ansiToUtf8(std::string_view s) {
  const int wlen = MultiByteToWideChar(CP_ACP, 0, s.data(), int(s.size()), nullptr, 0);
  std::wstring w(size_t(wlen), L'\0');
  MultiByteToWideChar(CP_ACP, 0, s.data(), int(s.size()), w.data(), wlen);
  const int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), wlen, nullptr, 0, nullptr, nullptr);
  std::string out(size_t(len), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), wlen, out.data(), len, nullptr, nullptr);
  return out;
}

// Takes a wa_alloc'ed buffer. `len` by reference: in take(wa_x(&len), len) the
// arguments' order of evaluation is unspecified (MSVC: right to left).
std::string take(char* p, const int& len) {
  if (!p) return {};
  std::string s(p, size_t(len));
  wa_free(p);
  return s;
}

// =================================================================== voice

struct EncodedNote {
  std::string json;
  std::string ogg;
  std::vector<OggPage> pages;
  std::string head, tags;
  std::vector<std::string> audio;  // the Opus packets
};

// Encodes `wav` and checks everything about the Ogg framing that holds for
// any input; the caller checks what depends on it.
void encodeAndCheck(const fs::path& wav, EncodedNote& out) {
  const fs::path ogg = wav.parent_path() / (wav.stem().string() + ".ogg");
  int len = -1;
  out.json = take(wa_voice_encode(u8(wav).c_str(), u8(ogg).c_str(), &len), len);
  ASSERT_FALSE(out.json.empty()) << wa_last_error();
  EXPECT_EQ(int(out.json.size()), len);
  EXPECT_STREQ(wa_last_error(), "");
  EXPECT_FALSE(fs::exists(ogg.string() + ".part"));
  out.ogg = readFile(ogg);

  auto pages = parseOgg(out.ogg);
  ASSERT_TRUE(pages.has_value()) << "not Ogg pages end to end";
  out.pages = *pages;
  ASSERT_GE(out.pages.size(), 3u);
  uint64_t lastGranule = 0;
  for (size_t i = 0; i < out.pages.size(); ++i) {
    const OggPage& p = out.pages[i];
    SCOPED_TRACE("page " + std::to_string(i));
    EXPECT_TRUE(p.crcOk);
    EXPECT_EQ(p.seq, uint32_t(i));
    EXPECT_EQ(p.serial, out.pages[0].serial);
    EXPECT_FALSE(p.openAtEnd);           // every page ends on a packet boundary
    EXPECT_EQ(p.flags & 0x01, 0);        // so none continues one
    EXPECT_EQ((p.flags & 0x02) != 0, i == 0);                       // BOS: the first page only
    EXPECT_EQ((p.flags & 0x04) != 0, i + 1 == out.pages.size());    // EOS: the last page only
    EXPECT_GE(p.granule, lastGranule);
    lastGranule = p.granule;
  }
  // RFC 7845: OpusHead alone on the first page, OpusTags alone on the second,
  // both at granule 0; audio from the third page on.
  ASSERT_EQ(out.pages[0].packets.size(), 1u);
  ASSERT_EQ(out.pages[1].packets.size(), 1u);
  EXPECT_EQ(out.pages[0].granule, 0u);
  EXPECT_EQ(out.pages[1].granule, 0u);
  out.head = out.pages[0].packets[0];
  out.tags = out.pages[1].packets[0];
  ASSERT_EQ(out.head.size(), 19u);
  EXPECT_EQ(out.head.substr(0, 8), "OpusHead");
  EXPECT_EQ(uint8_t(out.head[8]), 1);   // version
  EXPECT_EQ(uint8_t(out.head[9]), 1);   // mono
  EXPECT_EQ(le16(out.head, 16), 0);     // output gain
  EXPECT_EQ(uint8_t(out.head[18]), 0);  // channel mapping family
  ASSERT_GE(out.tags.size(), 16u);
  EXPECT_EQ(out.tags.substr(0, 8), "OpusTags");
  const uint32_t vendorLen = le32(out.tags, 8);
  ASSERT_EQ(out.tags.size(), 8 + 4 + vendorLen + 4);
  EXPECT_EQ(out.tags.substr(12, vendorLen), "WaCore");
  EXPECT_EQ(le32(out.tags, 12 + vendorLen), 0u);  // no comments
  for (size_t i = 2; i < out.pages.size(); ++i) {
    EXPECT_LE(out.pages[i].packets.size(), 50u);  // a second of audio per page
    for (const std::string& p : out.pages[i].packets) out.audio.push_back(p);
  }
}

// opus_decode of every packet at 48 kHz; each one is 20 ms.
std::vector<float> decode48(const std::vector<std::string>& packets) {
  int err = 0;
  OpusDecoder* dec = opus_decoder_create(48000, 1, &err);
  EXPECT_EQ(err, OPUS_OK);
  std::vector<float> pcm, buf(5760);
  for (const std::string& p : packets) {
    const auto* d = reinterpret_cast<const unsigned char*>(p.data());
    EXPECT_EQ(opus_packet_get_nb_samples(d, opus_int32(p.size()), 48000), 960);
    const int n = opus_decode_float(dec, d, opus_int32(p.size()), buf.data(), 5760, 0);
    EXPECT_EQ(n, 960);
    if (n > 0) pcm.insert(pcm.end(), buf.begin(), buf.begin() + n);
  }
  opus_decoder_destroy(dec);
  return pcm;
}

// The encoder's lookahead, which it writes as the pre-skip (in 48 kHz samples).
int expectedPreSkip(int rate) {
  int err = 0;
  OpusEncoder* enc = opus_encoder_create(rate, 1, OPUS_APPLICATION_VOIP, &err);
  opus_int32 lookahead = 0;
  opus_encoder_ctl(enc, OPUS_GET_LOOKAHEAD(&lookahead));
  opus_encoder_destroy(enc);
  return int(lookahead) * (48000 / rate);
}

// RFC 7845 granule positions, for `inputSamples` samples at `rate` that went in:
//  - an audio page's granule counts the 48 kHz samples decoded through its last
//    packet, from the stream's starting offset: the first audio page's granule
//    minus the samples of its packets (RFC 7845 4.5 lets it be above 0);
//  - the last page may only trim the padding of the last frame: never more
//    than a frame, never samples the packets do not hold;
//  - its granule minus the pre-skip is the input's length, which is the
//    duration players show (BaileysCPP's getAudioDuration does the same).
void checkGranules(const EncodedNote& note, int preSkip, size_t inputSamples, int rate) {
  const uint64_t input48 = uint64_t(inputSamples) * uint64_t(48000 / rate);
  const OggPage& first = note.pages[2];
  // When the first audio page is also the last (a short note), its granule
  // trims the end and the starting offset is 0 (RFC 7845 4.5).
  const bool firstIsLast = note.pages.size() == 3;
  if (!firstIsLast) ASSERT_GE(first.granule, first.packets.size() * 960);
  const uint64_t offset = firstIsLast ? 0 : first.granule - first.packets.size() * 960;
  EXPECT_LE(offset, uint64_t(preSkip));
  uint64_t decoded = 0;
  for (size_t i = 2; i < note.pages.size(); ++i) {
    decoded += note.pages[i].packets.size() * 960;
    if (i + 1 < note.pages.size()) EXPECT_EQ(note.pages[i].granule, offset + decoded) << "page " << i;
  }
  const uint64_t last = note.pages.back().granule;
  EXPECT_EQ(last - uint64_t(preSkip), input48);
  EXPECT_LE(last - offset, decoded);
  EXPECT_GT(last - offset + 960, decoded);
  // Enough 20 ms packets for the input, at most one more (a flush of the lookahead).
  const size_t frames = (inputSamples + size_t(rate / 50) - 1) / size_t(rate / 50);
  EXPECT_GE(note.audio.size(), frames);
  EXPECT_LE(note.audio.size(), frames + 1);
  ::testing::Test::RecordProperty("granule_offset", int(offset));
}

TEST(VoiceEncode, Mono16kRoundTrip) {
  const fs::path wav = testDir() / "note.wav";
  const auto pcm = rampTone(16000, 2.4);
  writeWav(wav, 16000, 1, 1, pcm);
  EncodedNote note;
  ASSERT_NO_FATAL_FAILURE(encodeAndCheck(wav, note));

  // {"seconds":2,"waveform":"<base64 of 64 bars>"}
  Doc d(note.json);
  ASSERT_TRUE(d.ok()) << note.json;
  EXPECT_EQ(num(d.root(), "seconds"), 2);  // 2.4 s, rounded
  const wa::Bytes bars = wa::base64Decode(str(d.root(), "waveform"));
  ASSERT_EQ(bars.size(), 64u);
  EXPECT_EQ(*std::max_element(bars.begin(), bars.end()), 100);  // the loudest is 100
  EXPECT_LT(bars.front(), 30);                                   // quiet start, loud end
  EXPECT_GE(bars.back(), 95);
  for (size_t i = 8; i < bars.size(); i += 8) EXPECT_GE(bars[i] + 2, bars[i - 8]) << "bar " << i;  // rising

  const int preSkip = expectedPreSkip(16000);
  EXPECT_EQ(le16(note.head, 10), preSkip);
  EXPECT_EQ(le32(note.head, 12), 16000u);  // input sample rate
  ASSERT_NO_FATAL_FAILURE(checkGranules(note, preSkip, pcm.size(), 16000));
  EXPECT_EQ(note.pages.size(), 2u + 3u);  // 50 + 50 + 20 packets

  // What comes out is the tone that went in.
  const std::vector<float> out = decode48(note.audio);
  ASSERT_EQ(out.size(), note.audio.size() * 960);
  EXPECT_EQ(dominantFrequency(out, 48000), 440.0);
  const std::vector<float> body(out.begin() + preSkip + 9600, out.end() - 9600);
  EXPECT_GT(rms(body), 0.2);
}

TEST(VoiceEncode, Stereo44kIsResampledTo16k) {
  const fs::path wav = testDir() / "cd.wav";
  const auto pcm = rampTone(44100, 1.0, 2);
  writeWav(wav, 44100, 2, 1, pcm);
  EncodedNote note;
  ASSERT_NO_FATAL_FAILURE(encodeAndCheck(wav, note));
  Doc d(note.json);
  EXPECT_EQ(num(d.root(), "seconds"), 1);
  EXPECT_EQ(le32(note.head, 12), 16000u);  // not a rate Opus takes: resampled
  const int preSkip = expectedPreSkip(16000);
  EXPECT_EQ(le16(note.head, 10), preSkip);
  // 44100 frames -> 16000 samples at 16 kHz (the step is not exact in binary:
  // one sample either way).
  const uint64_t last = note.pages.back().granule - uint64_t(preSkip);
  EXPECT_NEAR(double(last), 48000.0, 3.0);
  ASSERT_NO_FATAL_FAILURE(checkGranules(note, preSkip, size_t(last / 3), 16000));
  EXPECT_EQ(dominantFrequency(decode48(note.audio), 48000), 440.0);
}

TEST(VoiceEncode, ExtensibleFloat48k) {
  const fs::path wav = testDir() / "float.wav";
  const auto pcm = rampTone(48000, 0.5, 2);
  writeWav(wav, 48000, 2, 3, pcm, /*extensible=*/true);
  EncodedNote note;
  ASSERT_NO_FATAL_FAILURE(encodeAndCheck(wav, note));
  Doc d(note.json);
  EXPECT_EQ(num(d.root(), "seconds"), 1);  // 0.5 s rounds up; never 0
  EXPECT_EQ(le32(note.head, 12), 48000u);   // kept
  const int preSkip = expectedPreSkip(48000);
  EXPECT_EQ(le16(note.head, 10), preSkip);
  ASSERT_NO_FATAL_FAILURE(checkGranules(note, preSkip, pcm.size() / 2, 48000));
  EXPECT_EQ(dominantFrequency(decode48(note.audio), 48000), 440.0);
}

TEST(VoiceEncode, PartialLastFrame) {
  // 1.01 s at 8 kHz: 50 full 20 ms frames and one of 80 samples, padded.
  const fs::path wav = testDir() / "odd.wav";
  const auto pcm = rampTone(8000, 1.01);
  ASSERT_EQ(pcm.size(), 8080u);
  writeWav(wav, 8000, 1, 1, pcm);
  EncodedNote note;
  ASSERT_NO_FATAL_FAILURE(encodeAndCheck(wav, note));
  const int preSkip = expectedPreSkip(8000);
  EXPECT_EQ(le32(note.head, 12), 8000u);
  ASSERT_NO_FATAL_FAILURE(checkGranules(note, preSkip, pcm.size(), 8000));
  EXPECT_EQ(note.pages.size(), 4u);  // head, tags, 50 packets, the rest
}

TEST(VoiceEncode, OverwritesAnEarlierNote) {
  const fs::path dir = testDir();
  writeWav(dir / "a.wav", 16000, 1, 1, rampTone(16000, 1.0));
  writeFile(dir / "a.ogg", "old contents");
  int len = 0;
  const std::string json = take(wa_voice_encode(u8(dir / "a.wav").c_str(), u8(dir / "a.ogg").c_str(), &len), len);
  ASSERT_FALSE(json.empty()) << wa_last_error();
  EXPECT_EQ(readFile(dir / "a.ogg").substr(0, 4), "OggS");
}

TEST(VoiceEncode, Rejects) {
  const fs::path dir = testDir();
  auto rejected = [&](const fs::path& wav, const char* what) {
    SCOPED_TRACE(what);
    const fs::path ogg = dir / (wav.stem().string() + ".ogg");
    int len = 123;
    char* r = wa_voice_encode(u8(wav).c_str(), u8(ogg).c_str(), &len);
    EXPECT_EQ(r, nullptr);
    wa_free(r);
    EXPECT_EQ(len, 0);
    EXPECT_STRNE(wa_last_error(), "");
    EXPECT_FALSE(fs::exists(ogg));
    EXPECT_FALSE(fs::exists(ogg.string() + ".part"));
  };
  rejected(dir / "missing.wav", "no file");
  writeFile(dir / "text.wav", "this is not a RIFF file at all");
  rejected(dir / "text.wav", "not a WAV");
  writeWav(dir / "short.wav", 16000, 1, 1, rampTone(16000, 0.1));
  rejected(dir / "short.wav", "under 0.2 s");
  writeWav(dir / "pcm24.wav", 16000, 1, 1, rampTone(16000, 1.0), false, 24);
  rejected(dir / "pcm24.wav", "24-bit PCM");
  writeWav(dir / "pcm8.wav", 16000, 1, 1, rampTone(16000, 1.0), false, 8);
  rejected(dir / "pcm8.wav", "8-bit PCM");
  // A header without a data chunk.
  std::string noData = "RIFF";
  put32(noData, 4 + 8 + 16);
  noData += "WAVEfmt ";
  put32(noData, 16);
  put16(noData, 1), put16(noData, 1), put32(noData, 16000), put32(noData, 32000), put16(noData, 2), put16(noData, 16);
  writeFile(dir / "nodata.wav", noData);
  rejected(dir / "nodata.wav", "no data chunk");

  // A null path is an error, not a crash.
  int len = 7;
  EXPECT_EQ(wa_voice_encode(nullptr, nullptr, &len), nullptr);
  EXPECT_EQ(len, 0);
}

TEST(VoiceToWav, DecodesAnEncodedNote) {
  const fs::path dir = testDir();
  const auto pcm = rampTone(16000, 2.0);
  writeWav(dir / "in.wav", 16000, 1, 1, pcm);
  int len = 0;
  ASSERT_FALSE(take(wa_voice_encode(u8(dir / "in.wav").c_str(), u8(dir / "note.ogg").c_str(), &len), len).empty());
  ASSERT_TRUE(wacore::voiceToWav(u8(dir / "note.ogg"), u8(dir / "out.wav")));
  EXPECT_FALSE(fs::exists(dir / "out.wav.part"));

  const std::string w = readFile(dir / "out.wav");
  ASSERT_GE(w.size(), 44u);
  EXPECT_EQ(w.substr(0, 4), "RIFF");
  EXPECT_EQ(le32(w, 4), w.size() - 8);
  EXPECT_EQ(w.substr(8, 8), "WAVEfmt ");
  EXPECT_EQ(le32(w, 16), 16u);
  EXPECT_EQ(le16(w, 20), 1);       // PCM
  EXPECT_EQ(le16(w, 22), 1);       // mono
  EXPECT_EQ(le32(w, 24), 16000u);  // the decoder's rate
  EXPECT_EQ(le32(w, 28), 32000u);
  EXPECT_EQ(le16(w, 32), 2);
  EXPECT_EQ(le16(w, 34), 16);
  EXPECT_EQ(w.substr(36, 4), "data");
  const uint32_t dataBytes = le32(w, 40);
  ASSERT_EQ(dataBytes, w.size() - 44);
  // The pre-skip is dropped; the last frame's padding is not trimmed.
  const size_t samples = dataBytes / 2;
  const int lookahead16 = expectedPreSkip(16000) / 3;
  EXPECT_GE(samples + size_t(lookahead16), pcm.size());
  EXPECT_LT(samples, pcm.size() + 320);
  std::vector<float> decoded;
  for (size_t i = 0; i < samples; ++i) decoded.push_back(float(int16_t(le16(w, 44 + 2 * i))) / 32768.0f);
  EXPECT_EQ(dominantFrequency(decoded, 16000), 440.0);

  EXPECT_FALSE(wacore::voiceToWav(u8(dir / "in.wav"), u8(dir / "bad.wav")));  // not Ogg
  EXPECT_FALSE(wacore::voiceToWav(u8(dir / "nothing.ogg"), u8(dir / "bad.wav")));
  EXPECT_FALSE(fs::exists(dir / "bad.wav"));
}

// =================================================================== proxy

// The proxy is process-wide: every test leaves it direct.
class Proxy : public ::testing::Test {
 protected:
  void TearDown() override { wacore::net::setProxyUrl(""); }
};

TEST_F(Proxy, MakeProxyUrl) {
  using wacore::net::makeProxyUrl;
  EXPECT_EQ(makeProxyUrl("http", "10.0.0.1", 3128, "", ""), "http://10.0.0.1:3128");
  EXPECT_EQ(makeProxyUrl("socks5h", "proxy.example", 1080, "bob", ""), "socks5h://bob@proxy.example:1080");
  EXPECT_EQ(makeProxyUrl("http", "h", 1, "", "secret"), "http://:secret@h:1");
  // Credentials are percent-encoded: RFC 3986's unreserved characters stay.
  EXPECT_EQ(makeProxyUrl("http", "h", 8080, "us er", "p@ss:w/rd%#?"),
            "http://us%20er:p%40ss%3Aw%2Frd%25%23%3F@h:8080");
  EXPECT_EQ(makeProxyUrl("http", "h", 8080, "a-b.c_d~Z9", "x"), "http://a-b.c_d~Z9:x@h:8080");
  EXPECT_EQ(makeProxyUrl("http", "h", 8080, "\xD0\xBF", "\xFF"), "http://%D0%BF:%FF@h:8080");  // bytes, upper-case hex
  // IPv6 hosts get brackets, once.
  EXPECT_EQ(makeProxyUrl("http", "::1", 8080, "", ""), "http://[::1]:8080");
  EXPECT_EQ(makeProxyUrl("socks5", "fe80::1:2", 1080, "u", "p"), "socks5://u:p@[fe80::1:2]:1080");
  EXPECT_EQ(makeProxyUrl("http", "[2001:db8::7]", 3128, "", ""), "http://[2001:db8::7]:3128");
  // No host or no usable port: direct.
  EXPECT_EQ(makeProxyUrl("http", "", 3128, "u", "p"), "");
  EXPECT_EQ(makeProxyUrl("http", "h", 0, "", ""), "");
  EXPECT_EQ(makeProxyUrl("http", "h", -1, "", ""), "");
  EXPECT_EQ(makeProxyUrl("http", "h", 65536, "", ""), "");
  EXPECT_EQ(makeProxyUrl("http", "h", 65535, "", ""), "http://h:65535");
}

TEST_F(Proxy, MakeProxyUrlRoundTripsThroughParseUrl) {
  const std::string user = "us:er@x y/%", pass = "\xD0\xBF\xD0\xB0:@%2541";
  for (const char* host : {"10.1.2.3", "proxy.example", "::1", "2001:db8::42"}) {
    SCOPED_TRACE(host);
    const std::string url = wacore::net::makeProxyUrl("socks5", host, 1081, user, pass);
    ASSERT_NO_THROW(wacore::net::checkProxyUrl(url)) << url;
    const wa::net::Url u = wa::net::parseUrl(url);
    EXPECT_EQ(u.scheme, "socks5");
    EXPECT_EQ(u.host, host);
    EXPECT_EQ(u.port, 1081);
    EXPECT_EQ(u.user, user);
    EXPECT_EQ(u.password, pass);
  }
}

TEST_F(Proxy, ProxyForSkipsLoopbackTargets) {
  using wacore::net::proxyFor;
  EXPECT_EQ(proxyFor("wss://web.whatsapp.com/ws/chat"), "");  // direct: nothing to skip
  wacore::net::setProxyUrl("http://10.0.0.1:3128");
  EXPECT_EQ(proxyFor("wss://web.whatsapp.com/ws/chat"), "http://10.0.0.1:3128");
  EXPECT_EQ(proxyFor("https://mmg.whatsapp.net/v/t62/x?ccb=1"), "http://10.0.0.1:3128");
  EXPECT_EQ(proxyFor("http://127.0.0.1:8080/x"), "");
  EXPECT_EQ(proxyFor("https://127.10.20.30/"), "");
  EXPECT_EQ(proxyFor("ws://localhost:9000/"), "");
  EXPECT_EQ(proxyFor("wss://[::1]:8443/ws"), "");
  EXPECT_EQ(proxyFor("http://user:pw@127.0.0.1:1/"), "");
  // Names that only look local go through the proxy.
  EXPECT_EQ(proxyFor("http://localhost.example.com/"), "http://10.0.0.1:3128");
  EXPECT_EQ(proxyFor("http://10.127.0.1/"), "http://10.0.0.1:3128");
  // Not a URL: the proxy (the request itself reports the URL).
  EXPECT_EQ(proxyFor("not a url"), "http://10.0.0.1:3128");
}

TEST_F(Proxy, CheckProxyUrlSchemes) {
  using wacore::net::checkProxyUrl;
  for (const char* ok : {"http://h:1", "https://h:443", "socks://h", "socks5://u:p@h:1080", "socks5h://h:1",
                         "socks4://h:1", "socks4a://h:1", "HTTP://H:3128", "socks5://[::1]:1080"}) {
    EXPECT_NO_THROW(checkProxyUrl(ok)) << ok;
  }
  for (const char* bad : {"ftp://h:21", "ws://h:80", "wss://h:443", "socks6://h:1"}) {
    EXPECT_THROW(checkProxyUrl(bad), wa::net::NetError) << bad;
  }
  // What parseUrl refuses.
  for (const char* bad : {"", "10.0.0.1:3128", "http://", "http://:3128", "http://h:0", "http://h:65536",
                          "http://h:12ab", "http://[::1", "http://[::1]x"}) {
    EXPECT_THROW(checkProxyUrl(bad), wa::net::NetError) << bad;
  }
}

TEST_F(Proxy, CApi) {
  // wa_set_proxy: the HTTP CONNECT form, credentials encoded.
  wa_set_proxy("10.0.0.1", 3128, "user", "p@ss");
  EXPECT_EQ(wacore::net::proxyUrl(), "http://user:p%40ss@10.0.0.1:3128");
  EXPECT_STREQ(wa_last_error(), "");
  int len = 0;
  std::string info = take(wa_network_info(&len), len);
  {
    Doc d(info);
    ASSERT_TRUE(d.ok()) << info;
    EXPECT_EQ(str(d.root(), "proxy"), "http://10.0.0.1:3128");  // never the credentials
    EXPECT_TRUE(has(d.root(), "lovitTls"));
    EXPECT_TRUE(has(d.root(), "lastSession"));
  }
  wa_set_proxy(nullptr, 3128, nullptr, nullptr);
  EXPECT_EQ(wacore::net::proxyUrl(), "");
  wa_set_proxy("h", 0, nullptr, nullptr);
  EXPECT_EQ(wacore::net::proxyUrl(), "");
  wa_set_proxy("::1", 8080, nullptr, nullptr);
  EXPECT_EQ(wacore::net::proxyUrl(), "http://[::1]:8080");

  // wa_set_proxy_url: trimmed, checked, and kept even when it is refused.
  wa_set_proxy_url("  socks5h://u:p@[2001:db8::1]:1080 \r\n");
  EXPECT_STREQ(wa_last_error(), "");
  EXPECT_EQ(wacore::net::proxyUrl(), "socks5h://u:p@[2001:db8::1]:1080");
  EXPECT_EQ(wacore::net::proxyDisplay(), "socks5h://[2001:db8::1]:1080");
  info = take(wa_network_info(&len), len);
  {
    Doc d(info);
    EXPECT_EQ(str(d.root(), "proxy"), "socks5h://[2001:db8::1]:1080");
  }
  wa_set_proxy_url("ftp://h:21");
  EXPECT_STRNE(wa_last_error(), "");
  EXPECT_EQ(wacore::net::proxyUrl(), "ftp://h:21");  // connections fail rather than go around it
  wa_set_proxy_url("garbage");
  EXPECT_STRNE(wa_last_error(), "");
  EXPECT_EQ(wacore::net::proxyDisplay(), "invalid");
  wa_set_proxy_url("http://h");  // default port
  EXPECT_EQ(wacore::net::proxyDisplay(), "http://h:80");
  wa_set_proxy_url(nullptr);
  EXPECT_STREQ(wa_last_error(), "");
  EXPECT_EQ(wacore::net::proxyUrl(), "");
  info = take(wa_network_info(&len), len);
  {
    Doc d(info);
    EXPECT_FALSE(has(d.root(), "proxy"));  // direct
  }
  wa_set_proxy_url("   ");
  EXPECT_EQ(wacore::net::proxyUrl(), "");
}

TEST_F(Proxy, TlsBackend) {
  using wacore::net::TlsBackend;
  wa_set_tls_backend(2);
  EXPECT_EQ(wacore::net::tlsBackend(), TlsBackend::MbedTls);
  wa_set_tls_backend(1);
  EXPECT_EQ(wacore::net::tlsBackend(), TlsBackend::Lovit);
  wa_set_tls_backend(42);
  EXPECT_EQ(wacore::net::tlsBackend(), TlsBackend::Auto);
  wa_set_tls_backend(0);
  EXPECT_EQ(wacore::net::tlsBackend(), TlsBackend::Auto);
  // The trust anchors for an empty tlsCaFile are PEM certificates.
  const std::string& pem = wacore::net::embeddedRootsPem();
  EXPECT_NE(pem.find("-----BEGIN CERTIFICATE-----"), std::string::npos);
  EXPECT_NE(pem.rfind("-----END CERTIFICATE-----"), std::string::npos);
}

// =================================================================== store

using wacore::ChatPatch;
using wacore::ContactPatch;
using wacore::MessageRow;
using wacore::Store;

const std::string kAlice = "79001110001@s.whatsapp.net";
const std::string kBob = "79001110002@s.whatsapp.net";
const std::string kGroup = "120363000000000001@g.us";

MessageRow message(const std::string& chat, const std::string& id, int64_t ts, const std::string& text,
                   bool fromMe = false, const std::string& sender = "") {
  MessageRow r;
  r.chat = chat;
  r.id = id;
  r.ts = ts;
  r.kind = "text";
  r.text = text;
  r.fromMe = fromMe;
  r.sender = fromMe ? std::string() : (sender.empty() ? chat : sender);
  r.status = fromMe ? 2 : 0;
  return r;
}

ChatPatch chat(const std::string& jid) {
  ChatPatch p;
  p.jid = jid;
  return p;
}

fs::path dbPath() { return testDir() / "wa" / "store.db"; }

// The chat list's entry for `jid` (nullptr when it is not listed).
yyjson_val* findChat(yyjson_val* list, const std::string& jid) {
  for (size_t i = 0; i < count(list); ++i)
    if (str(at(list, i), "jid") == jid) return at(list, i);
  return nullptr;
}

TEST(Store, ChatListOrderAndFilters) {
  Store s(dbPath());
  auto a = chat(kAlice);
  a.name = "Alice";
  a.ts = 100;
  s.upsertChat(a);
  auto b = chat(kBob);
  b.name = "Bob";
  b.ts = 300;
  s.upsertChat(b);
  auto pinned = chat("79001110003@s.whatsapp.net");
  pinned.ts = 200;
  pinned.pinned = true;
  s.upsertChat(pinned);
  auto g = chat(kGroup);
  g.name = "Family";
  s.upsertChat(g);  // no time: a group is listed all the same
  auto empty = chat("79001110004@s.whatsapp.net");
  empty.name = "Nobody";
  s.upsertChat(empty);  // no time, no messages: not listed
  auto arch = chat("79001110005@s.whatsapp.net");
  arch.ts = 500;
  arch.archived = true;
  s.upsertChat(arch);

  {
    Doc d(s.chatsJson(false, 0, 0, ""));
    ASSERT_TRUE(d.ok());
    // pinned first, then the newest
    EXPECT_EQ(column(d.root(), "jid"), (Strings{"79001110003@s.whatsapp.net", kBob, kAlice, kGroup}));
    EXPECT_EQ(column(d.root(), "title"), (Strings{"+79001110003", "Bob", "Alice", "Family"}));
    yyjson_val* p = at(d.root(), 0);
    EXPECT_TRUE(flag(p, "pinned"));
    EXPECT_EQ(num(p, "ts"), 200);
    EXPECT_EQ(num(p, "unread"), 0);
    EXPECT_FALSE(flag(p, "group"));
    EXPECT_FALSE(has(p, "lastId"));
    EXPECT_TRUE(flag(at(d.root(), 3), "group"));
    EXPECT_FALSE(flag(at(d.root(), 3), "pinned"));
  }
  {
    Doc d(s.chatsJson(true, 0, 0, ""));
    EXPECT_EQ(column(d.root(), "jid"), (Strings{"79001110005@s.whatsapp.net"}));
    EXPECT_TRUE(flag(at(d.root(), 0), "archived"));
  }
  {
    Doc d(s.chatsJson(false, 1, 2, ""));  // offset, limit
    EXPECT_EQ(column(d.root(), "jid"), (Strings{kBob, kAlice}));
  }
  {
    Doc d(s.chatsJson(false, 0, 0, "ali"));  // title, case-insensitive
    EXPECT_EQ(column(d.root(), "jid"), (Strings{kAlice}));
  }
  {
    Doc d(s.chatsJson(false, 0, 0, "110002"));  // jid
    EXPECT_EQ(column(d.root(), "jid"), (Strings{kBob}));
  }

  // A patch changes only what it carries; the chat time moves only forward,
  // and only while the chat has no messages.
  auto again = chat(kAlice);
  again.ts = 50;
  again.mutedUntil = int64_t(1) << 40;
  s.upsertChat(again);
  {
    Doc d(s.chatJson(kAlice));
    EXPECT_EQ(str(d.root(), "title"), "Alice");
    EXPECT_EQ(num(d.root(), "ts"), 100);
    EXPECT_EQ(num(d.root(), "mutedUntil"), int64_t(1) << 40);
  }
  // Names: the chat's own, then the contact's (address book, WhatsApp name).
  ContactPatch carol;
  carol.jid = "79001110003@s.whatsapp.net";
  carol.notify = "Carol";
  s.upsertContact(carol);
  ContactPatch alice;
  alice.jid = kAlice;
  alice.name = "Alice from the address book";
  s.upsertContact(alice);
  {
    Doc d(s.chatsJson(false, 0, 0, ""));
    EXPECT_EQ(str(findChat(d.root(), "79001110003@s.whatsapp.net"), "title"), "Carol");
    EXPECT_EQ(str(findChat(d.root(), kAlice), "title"), "Alice");
  }
  // A chat we know nothing of.
  {
    Doc d(s.chatJson("12345@lid"));
    EXPECT_EQ(str(d.root(), "jid"), "12345@lid");
    EXPECT_EQ(str(d.root(), "title"), "12345");
    EXPECT_FALSE(flag(d.root(), "group"));
  }
  EXPECT_TRUE(s.chatExists(kAlice));
  s.deleteChat(kAlice);
  EXPECT_FALSE(s.chatExists(kAlice));
}

TEST(Store, UnreadCountsNewIncomingMessagesOnce) {
  Store s(dbPath());
  EXPECT_TRUE(s.upsertMessage(message(kAlice, "A1", 10, "hi"), true));
  EXPECT_EQ(s.unreadCount(kAlice), 1);
  EXPECT_FALSE(s.upsertMessage(message(kAlice, "A1", 10, "hi"), true));  // the same message again
  EXPECT_EQ(s.unreadCount(kAlice), 1);
  EXPECT_TRUE(s.upsertMessage(message(kAlice, "A2", 20, "there"), true));
  EXPECT_TRUE(s.upsertMessage(message(kAlice, "M1", 30, "mine", true), false));
  EXPECT_TRUE(s.upsertMessage(message(kAlice, "H1", 5, "history"), false));  // history: not unread
  EXPECT_EQ(s.unreadCount(kAlice), 2);
  // A message seen again keeps its unread mark (history after the live copy).
  EXPECT_FALSE(s.upsertMessage(message(kAlice, "A2", 20, "there"), false));
  {
    Doc d(s.chatsJson(false, 0, 0, ""));
    EXPECT_EQ(num(findChat(d.root(), kAlice), "unread"), 2);
  }

  // Unread incoming ones, newest first; then none.
  const auto refs = s.takeUnread(kAlice, 10);
  ASSERT_EQ(refs.size(), 2u);
  EXPECT_EQ(refs[0].id, "A2");
  EXPECT_EQ(refs[0].ts, 20);
  EXPECT_EQ(refs[0].sender, kAlice);
  EXPECT_FALSE(refs[0].fromMe);
  EXPECT_EQ(refs[1].id, "A1");
  EXPECT_EQ(s.unreadCount(kAlice), 0);
  EXPECT_TRUE(s.takeUnread(kAlice, 10).empty());

  // The limit caps what is returned, not what is cleared.
  for (int i = 0; i < 5; ++i) s.upsertMessage(message(kAlice, "B" + std::to_string(i), 100 + i, "b"), true);
  EXPECT_EQ(s.unreadCount(kAlice), 5);
  const auto two = s.takeUnread(kAlice, 2);
  ASSERT_EQ(two.size(), 2u);
  EXPECT_EQ(two[0].id, "B4");
  EXPECT_EQ(two[1].id, "B3");
  EXPECT_TRUE(s.takeUnread(kAlice, 10).empty());

  // Read on the phone (unread 0): the marks go too.
  s.upsertMessage(message(kAlice, "C1", 200, "c"), true);
  s.upsertMessage(message(kAlice, "C2", 201, "c"), true);
  auto read = chat(kAlice);
  read.unread = 0;
  s.upsertChat(read);
  EXPECT_EQ(s.unreadCount(kAlice), 0);
  EXPECT_TRUE(s.takeUnread(kAlice, 10).empty());

  // An absolute count; "mark as unread" keeps a real count, else is -1
  // (marked, no number: the next message makes it one).
  auto seven = chat(kAlice);
  seven.unread = 7;
  s.upsertChat(seven);
  EXPECT_EQ(s.unreadCount(kAlice), 7);
  auto marked = chat(kAlice);
  marked.markedUnread = true;
  s.upsertChat(marked);
  EXPECT_EQ(s.unreadCount(kAlice), 7);
  s.upsertChat(read);
  s.upsertChat(marked);
  EXPECT_EQ(s.unreadCount(kAlice), -1);
  EXPECT_TRUE(s.takeUnread(kAlice, 10).empty());  // no message behind the mark
  EXPECT_EQ(s.unreadCount(kAlice), 0);
  EXPECT_EQ(s.unreadCount("unknown@s.whatsapp.net"), 0);
}

TEST(Store, PreviewIsTheLastRealMessage) {
  Store s(dbPath());
  ContactPatch alice;
  alice.jid = kAlice;
  alice.notify = "Alice";
  s.upsertContact(alice);
  s.upsertMessage(message(kAlice, "m1", 10, "first"), false);
  auto mine = message(kAlice, "m2", 20, "second", true);
  s.upsertMessage(mine, false);
  auto last = [&] {
    Doc d(s.chatJson(kAlice));
    EXPECT_TRUE(d.ok());
    return std::make_tuple(str(d.root(), "lastId"), str(d.root(), "preview"), num(d.root(), "ts"),
                           flag(d.root(), "lastFromMe"), num(d.root(), "lastStatus"));
  };
  EXPECT_EQ(last(), std::make_tuple(std::string("m2"), std::string("second"), int64_t(20), true, int64_t(2)));

  s.upsertMessage(message(kAlice, "old", 15, "older, from history"), false);  // older: no change
  EXPECT_EQ(std::get<0>(last()), "m2");
  auto stub = message(kAlice, "sys", 30, "");
  stub.kind = "system";
  s.upsertMessage(stub, false);  // a service line does not replace a real message
  EXPECT_EQ(std::get<0>(last()), "m2");
  EXPECT_EQ(std::get<2>(last()), 20);

  s.updateStatus(kAlice, "m2", 4);  // read
  EXPECT_EQ(std::get<4>(last()), 4);
  s.updateStatus(kAlice, "m2", 3);  // a late delivery receipt: status never goes down
  EXPECT_EQ(std::get<4>(last()), 4);
  {
    Doc d(s.messageJson(kAlice, "m2"));
    EXPECT_EQ(num(d.root(), "status"), 4);
  }
  mine.status = 2;
  s.upsertMessage(mine, false);  // the same message again, as first stored (e.g. a media re-upload)
  {
    Doc d(s.messageJson(kAlice, "m2"));
    EXPECT_EQ(num(d.root(), "status"), 4);
  }
  EXPECT_EQ(std::get<4>(last()), 4);  // the chat list shows the message as stored

  // A newer incoming message, with the sender's name.
  s.upsertMessage(message(kAlice, "m3", 40, "third"), false);
  EXPECT_EQ(last(), std::make_tuple(std::string("m3"), std::string("third"), int64_t(40), false, int64_t(0)));
  {
    Doc d(s.chatJson(kAlice));
    EXPECT_EQ(str(d.root(), "lastSender"), "Alice");
  }
  // Media: the kind's emoji and the caption.
  auto photo = message(kAlice, "m4", 50, "");
  photo.kind = "image";
  s.upsertMessage(photo, false);
  EXPECT_EQ(std::get<1>(last()), "\xF0\x9F\x93\xB7");
  photo.id = "m5";
  photo.ts = 60;
  photo.text = "look";
  s.upsertMessage(photo, false);
  EXPECT_EQ(std::get<1>(last()), "\xF0\x9F\x93\xB7 look");

  // Deleting the last message falls back to the one before; revoking blanks it.
  s.deleteMessage(kAlice, "m5");
  EXPECT_EQ(std::get<0>(last()), "m4");
  s.deleteMessage(kAlice, "m4");
  EXPECT_EQ(std::get<0>(last()), "m3");
  s.markDeleted(kAlice, "m3");
  {
    Doc d(s.chatJson(kAlice));
    EXPECT_EQ(str(d.root(), "lastKind"), "deleted");
    EXPECT_EQ(str(d.root(), "preview"), "");
  }
  // Clearing the chat keeps it, empty.
  s.clearChat(kAlice);
  {
    Doc d(s.chatJson(kAlice));
    EXPECT_FALSE(has(d.root(), "lastId"));
    EXPECT_EQ(str(d.root(), "preview"), "");
    Doc m(s.messagesJson(kAlice, 0, "", 0));
    EXPECT_EQ(count(m.root()), 0u);
  }

  // A chat with nothing but a service line shows it.
  auto onlyStub = message(kBob, "s1", 5, "");
  onlyStub.kind = "system";
  s.upsertMessage(onlyStub, false);
  {
    Doc d(s.chatJson(kBob));
    EXPECT_EQ(str(d.root(), "lastId"), "s1");
    EXPECT_EQ(str(d.root(), "lastKind"), "system");
  }
  // ...until a real one comes, even an older one, whose time is then the
  // chat's time (store.cpp, upsertMessage: a service line never sets it).
  s.upsertMessage(message(kBob, "r1", 3, "real"), false);
  {
    Doc d(s.chatJson(kBob));
    EXPECT_EQ(str(d.root(), "lastId"), "r1");
    EXPECT_EQ(num(d.root(), "ts"), 3);
  }

  // Groups name the sender: a contact's name, or the phone number.
  s.upsertMessage(message(kGroup, "g1", 70, "hello all", false, kAlice), false);
  {
    Doc d(s.chatJson(kGroup));
    EXPECT_TRUE(flag(d.root(), "group"));
    EXPECT_EQ(str(d.root(), "lastSender"), "Alice");
  }
  s.upsertMessage(message(kGroup, "g2", 71, "hi", false, "79009990000@s.whatsapp.net"), false);
  {
    Doc d(s.chatJson(kGroup));
    EXPECT_EQ(str(d.root(), "lastSender"), "+79009990000");
  }
}

TEST(Store, MessagesJsonPagesNewestFirst) {
  Store s(dbPath());
  for (int i = 1; i <= 5; ++i) s.upsertMessage(message(kAlice, "M" + std::to_string(i), i * 10, "t"), false);
  s.upsertMessage(message(kAlice, "M6", 50, "same second as M5"), false);
  s.upsertMessage(message(kBob, "X1", 60, "another chat"), false);

  auto ids = [&](int64_t beforeTs, const std::string& beforeId, int limit) {
    Doc d(s.messagesJson(kAlice, beforeTs, beforeId, limit));
    EXPECT_TRUE(d.ok());
    return column(d.root(), "id");
  };
  EXPECT_EQ(ids(0, "", 3), (Strings{"M6", "M5", "M4"}));
  EXPECT_EQ(ids(40, "M4", 3), (Strings{"M3", "M2", "M1"}));
  EXPECT_EQ(ids(10, "M1", 3), Strings{});
  EXPECT_EQ(ids(50, "M6", 1), (Strings{"M5"}));  // same second: by id
  EXPECT_EQ(ids(0, "", 0).size(), 6u);         // 0 = the default page (40)
  for (int i = 0; i < 50; ++i) s.upsertMessage(message(kBob, "Y" + std::to_string(100 + i), 100 + i, "y"), false);
  {
    Doc d(s.messagesJson(kBob, 0, "", 0));
    EXPECT_EQ(count(d.root()), 40u);
  }

  // What a message carries.
  MessageRow r = message(kGroup, "Q1", 77, "quote \"this\"\n", false, kBob);
  r.pushName = "Bobby";
  r.forwarded = true;
  r.quotedId = "Q0";
  r.quotedSender = kAlice;
  r.quotedText = "earlier";
  r.quotedKind = "text";
  r.mentionsJson = "[\"" + kAlice + "\"]";
  s.upsertMessage(r, false);
  {
    Doc d(s.messageJson(kGroup, "Q1"));
    ASSERT_TRUE(d.ok());
    yyjson_val* m = d.root();
    EXPECT_EQ(str(m, "chat"), kGroup);
    EXPECT_EQ(str(m, "id"), "Q1");
    EXPECT_FALSE(flag(m, "fromMe"));
    EXPECT_EQ(str(m, "sender"), kBob);
    EXPECT_EQ(str(m, "senderName"), "Bobby");  // no contact: the push name
    EXPECT_EQ(num(m, "ts"), 77);
    EXPECT_EQ(str(m, "kind"), "text");
    EXPECT_EQ(str(m, "text"), "quote \"this\"\n");
    EXPECT_TRUE(flag(m, "forwarded"));
    EXPECT_FALSE(has(m, "edited"));
    yyjson_val* q = get(m, "quoted");
    EXPECT_EQ(str(q, "id"), "Q0");
    EXPECT_EQ(str(q, "sender"), kAlice);
    EXPECT_EQ(str(q, "senderName"), "+79001110001");
    EXPECT_EQ(str(q, "text"), "earlier");
    EXPECT_STREQ(yyjson_get_str(at(get(m, "mentions"), 0)), kAlice.c_str());
    EXPECT_FALSE(has(m, "media"));
  }
  ContactPatch bob;
  bob.jid = kBob;
  bob.name = "Bob B.";
  s.upsertContact(bob);
  {
    Doc d(s.messageJson(kGroup, "Q1"));
    EXPECT_EQ(str(d.root(), "senderName"), "Bob B.");  // the contact's name wins
  }
  {
    Doc d(s.messageJson(kGroup, "nope"));
    EXPECT_TRUE(yyjson_is_null(d.root()));
  }
}

TEST(Store, EditsDeletionsMediaAndReactions) {
  Store s(dbPath());
  MessageRow r = message(kAlice, "E1", 10, "original");
  s.upsertMessage(r, false);
  s.editMessage(kAlice, "E1", "text", "edited");
  s.upsertMessage(r, false);  // the original again (history): the edit stays
  {
    Doc d(s.messageJson(kAlice, "E1"));
    EXPECT_EQ(str(d.root(), "text"), "edited");
    EXPECT_TRUE(flag(d.root(), "edited"));
    Doc c(s.chatJson(kAlice));
    EXPECT_EQ(str(c.root(), "preview"), "edited");
  }
  s.markDeleted(kAlice, "E1");
  s.upsertMessage(r, false);  // a revoked message stays revoked
  s.editMessage(kAlice, "E1", "text", "too late");
  {
    Doc d(s.messageJson(kAlice, "E1"));
    EXPECT_EQ(str(d.root(), "kind"), "deleted");
    EXPECT_FALSE(has(d.root(), "text"));
    Doc c(s.chatJson(kAlice));
    EXPECT_EQ(str(c.root(), "lastKind"), "deleted");
    EXPECT_EQ(str(c.root(), "preview"), "");
  }

  MessageRow img = message(kAlice, "I1", 20, "caption");
  img.kind = "image";
  img.mime = "image/jpeg";
  img.width = 640;
  img.height = 480;
  img.size = 12345;
  img.thumb = {1, 2, 3};
  s.upsertMessage(img, false);
  s.setMediaPath(kAlice, "I1", "C:\\media\\I1.jpg");
  img.thumb.clear();  // a copy without its thumbnail keeps the stored one
  s.upsertMessage(img, false);
  EXPECT_EQ(s.mediaPath(kAlice, "I1"), "C:\\media\\I1.jpg");
  EXPECT_EQ(s.mediaPath(kAlice, "none"), "");
  {
    Doc d(s.messageJson(kAlice, "I1"));
    yyjson_val* m = get(d.root(), "media");
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(str(m, "mime"), "image/jpeg");
    EXPECT_EQ(num(m, "width"), 640);
    EXPECT_EQ(num(m, "height"), 480);
    EXPECT_EQ(num(m, "size"), 12345);
    EXPECT_EQ(str(m, "thumb"), "AQID");
    EXPECT_EQ(str(m, "path"), "C:\\media\\I1.jpg");
    EXPECT_FALSE(has(m, "waveform"));
  }
  // A path an older core wrote from a hostile mimetype is not handed out:
  // the app asks for the file again and gets it under a checked name.
  MessageRow stale = message(kAlice, "I2", 21, "");
  stale.kind = "image";
  stale.mime = "image/jpeg";
  s.upsertMessage(stale, false);
  s.setMediaPath(kAlice, "I2", "C:\\wa\\media\\chat\\I2..\\..\\..\\..\\settings.ini");
  {
    Doc d(s.messageJson(kAlice, "I2"));
    yyjson_val* m = get(d.root(), "media");
    ASSERT_NE(m, nullptr);
    EXPECT_FALSE(has(m, "path"));
    Doc page(s.messagesJson(kAlice, 0, "", 0));
    bool listed = false;
    for (size_t i = 0; i < count(page.root()); ++i) {
      yyjson_val* row = at(page.root(), i);
      if (str(row, "id") != "I2") continue;
      listed = true;
      EXPECT_FALSE(has(get(row, "media"), "path"));
    }
    EXPECT_TRUE(listed);
  }
  s.deleteMessage(kAlice, "I2");
  MessageRow voice = message(kAlice, "V1", 30, "");
  voice.kind = "ptt";
  voice.mime = "audio/ogg; codecs=opus";
  voice.seconds = 75;
  voice.waveform = wa::Bytes(64, 50);
  s.upsertMessage(voice, false);
  {
    Doc d(s.messageJson(kAlice, "V1"));
    yyjson_val* m = get(d.root(), "media");
    EXPECT_EQ(num(m, "seconds"), 75);
    EXPECT_EQ(wa::base64Decode(str(m, "waveform")), wa::Bytes(64, 50));
    Doc c(s.chatJson(kAlice));
    EXPECT_EQ(str(c.root(), "preview"), "\xF0\x9F\x8E\xA4 1:15");
  }

  // Reactions: emoji -> count, ours marked; "" takes one back.
  s.setReaction(kAlice, "I1", "", "\xF0\x9F\x91\x8D");      // ours
  s.setReaction(kAlice, "I1", kBob, "\xF0\x9F\x91\x8D");
  s.setReaction(kAlice, "I1", kGroup, "\xE2\x9D\xA4");
  s.setReaction(kAlice, "I1", kGroup, "\xF0\x9F\x98\x82");  // a new reaction replaces the old
  {
    Doc d(s.messageJson(kAlice, "I1"));
    yyjson_val* rs = get(d.root(), "reactions");
    ASSERT_EQ(count(rs), 2u);
    EXPECT_EQ(str(at(rs, 0), "emoji"), "\xF0\x9F\x91\x8D");
    EXPECT_EQ(num(at(rs, 0), "count"), 2);
    EXPECT_TRUE(flag(at(rs, 0), "mine"));
    EXPECT_EQ(str(at(rs, 1), "emoji"), "\xF0\x9F\x98\x82");
    EXPECT_FALSE(has(at(rs, 1), "mine"));
  }
  s.setReaction(kAlice, "I1", "", "");
  s.setReaction(kAlice, "I1", kGroup, "");
  {
    Doc d(s.messageJson(kAlice, "I1"));
    yyjson_val* rs = get(d.root(), "reactions");
    ASSERT_EQ(count(rs), 1u);
    EXPECT_EQ(num(at(rs, 0), "count"), 1);
    EXPECT_FALSE(has(at(rs, 0), "mine"));
  }
  s.deleteMessage(kAlice, "I1");
  s.upsertMessage(img, false);  // deleted for me: the same id again stays gone (a tombstone)
  {
    Doc d(s.messageJson(kAlice, "I1"));
    EXPECT_TRUE(yyjson_is_null(d.root()));
  }
}

TEST(Store, OldestProto) {
  Store s(dbPath());
  auto withProto = [](MessageRow r, std::string proto) {
    r.proto = std::move(proto);
    return r;
  };
  s.upsertMessage(withProto(message(kAlice, "P30", 30, "a"), "proto-30"), false);
  s.upsertMessage(message(kAlice, "N10", 10, "no proto"), false);
  s.upsertMessage(withProto(message(kAlice, "P20", 20, "b"), std::string("\x00\x01proto-20\xFF", 11)), false);
  s.upsertMessage(withProto(message(kBob, "O1", 1, "c"), "other chat"), false);

  const auto oldest = s.oldestProto(kAlice);
  ASSERT_TRUE(oldest.has_value());
  EXPECT_EQ(oldest->first, std::string("\x00\x01proto-20\xFF", 11));  // binary, intact
  EXPECT_EQ(oldest->second, 20);
  EXPECT_FALSE(s.oldestProto("nobody@s.whatsapp.net").has_value());

  EXPECT_EQ(s.messageProto(kAlice, "P30"), std::optional<std::string>("proto-30"));
  EXPECT_FALSE(s.messageProto(kAlice, "N10").has_value());
  EXPECT_FALSE(s.messageProto(kAlice, "missing").has_value());
  EXPECT_EQ(s.messageProtoById("O1"), std::optional<std::string>("other chat"));
  EXPECT_FALSE(s.messageProtoById("N10").has_value());

  // Same second: the smaller id is the older.
  s.upsertMessage(withProto(message(kBob, "B", 0, "d"), "b"), false);
  s.upsertMessage(withProto(message(kBob, "A", 0, "e"), "a"), false);
  EXPECT_EQ(s.oldestProto(kBob)->first, "a");

  const auto lastRef = s.lastMessage(kAlice);
  ASSERT_TRUE(lastRef.has_value());
  EXPECT_EQ(lastRef->id, "P30");
  EXPECT_EQ(lastRef->sender, kAlice);
}

TEST(Store, ContactsJson) {
  Store s(dbPath());
  auto contact = [&](const std::string& jid, std::optional<std::string> name, std::optional<std::string> notify,
                     std::optional<std::string> verified) {
    ContactPatch p;
    p.jid = jid;
    p.name = std::move(name);
    p.notify = std::move(notify);
    p.verified = std::move(verified);
    s.upsertContact(p);
  };
  contact("79001112233@s.whatsapp.net", "zoe", std::nullopt, std::nullopt);  // address book
  contact("79001112244@s.whatsapp.net", "Adam", "adam!", std::nullopt);
  contact("79001112255@s.whatsapp.net", std::nullopt, "bob", std::nullopt);       // WhatsApp name only
  contact("79001112266@s.whatsapp.net", std::nullopt, std::nullopt, "Acme Inc");  // a business
  contact("79001112277@s.whatsapp.net", std::nullopt, std::nullopt, std::nullopt);  // nothing to show
  contact("79001112288@s.whatsapp.net", "", "", "");                                // nor here
  contact("123456789@lid", "Lid Only", std::nullopt, std::nullopt);                 // no phone number
  contact(kGroup, "A group", std::nullopt, std::nullopt);

  Doc d(s.contactsJson(""));
  ASSERT_TRUE(d.ok());
  // Address-book names first, then the rest, each alphabetically, any case.
  EXPECT_EQ(column(d.root(), "title"), (Strings{"Adam", "zoe", "Acme Inc", "bob"}));
  yyjson_val* adam = at(d.root(), 0);
  EXPECT_EQ(str(adam, "jid"), "79001112244@s.whatsapp.net");
  EXPECT_EQ(str(adam, "phoneNumber"), "+79001112244");
  EXPECT_EQ(str(adam, "name"), "Adam");
  EXPECT_EQ(str(adam, "notify"), "adam!");
  EXPECT_FALSE(has(adam, "verifiedName"));
  EXPECT_EQ(str(at(d.root(), 2), "verifiedName"), "Acme Inc");
  EXPECT_FALSE(has(at(d.root(), 3), "name"));

  {
    Doc f(s.contactsJson("ADA"));  // any field, any case
    EXPECT_EQ(column(f.root(), "title"), (Strings{"Adam"}));
  }
  {
    Doc f(s.contactsJson("112255"));
    EXPECT_EQ(column(f.root(), "title"), (Strings{"bob"}));
  }
  {
    Doc f(s.contactsJson("nobody"));
    EXPECT_EQ(count(f.root()), 0u);
  }

  // A patch keeps what it does not carry.
  ContactPatch st;
  st.jid = "79001112255@s.whatsapp.net";
  st.status = "Hey there";
  s.upsertContact(st);
  {
    Doc c(s.contactJson("79001112255@s.whatsapp.net"));
    EXPECT_EQ(str(c.root(), "title"), "bob");
    EXPECT_EQ(str(c.root(), "notify"), "bob");
    EXPECT_EQ(str(c.root(), "status"), "Hey there");
    EXPECT_EQ(str(c.root(), "phoneNumber"), "+79001112255");
  }
  EXPECT_EQ(s.displayName("79001112277@s.whatsapp.net"), "+79001112277");
  EXPECT_EQ(s.displayName("79001112266@s.whatsapp.net"), "Acme Inc");
  EXPECT_EQ(s.displayName("79001112244:12@s.whatsapp.net"), "+79001112244");  // a device jid
}

TEST(Store, PersistsBatchesAndWipes) {
  const fs::path db = dbPath();
  {
    Store s(db);
    Store::Batch batch(s);
    for (int i = 0; i < 1000; ++i) s.upsertMessage(message(kAlice, "H" + std::to_string(i), 1000 + i, "h"), false);
    s.upsertMessage(message(kAlice, "real", 5000, "hello"), false);
    auto stub = message(kAlice, "stub", 6000, "");
    stub.kind = "system";
    s.upsertMessage(stub, false);
    s.kvSet("me", "{\"jid\":\"x\"}");
  }
  // A store from before the "last real message" rule: a service line as the
  // chat's last message is corrected when the store opens (once per store:
  // the kv key that says it was done goes too).
  {
    sqlite3* raw = nullptr;
    ASSERT_EQ(sqlite3_open(u8(db).c_str(), &raw), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(raw,
                           "UPDATE chats SET last_id='stub', last_kind='system', last_preview='';"
                           "DELETE FROM kv WHERE k='lastRule'",
                           nullptr, nullptr, nullptr),
              SQLITE_OK);
    sqlite3_close(raw);
  }
  {
    Store s(db);
    Doc page(s.messagesJson(kAlice, 0, "", 2000));
    EXPECT_EQ(count(page.root()), 1002u);
    Doc c(s.chatJson(kAlice));
    EXPECT_EQ(str(c.root(), "lastId"), "real");
    EXPECT_EQ(str(c.root(), "preview"), "hello");
    EXPECT_EQ(s.kvGet("me"), "{\"jid\":\"x\"}");
    EXPECT_EQ(s.kvGet("other"), "");
    s.setGroup(kGroup, "Subject", "{\"subject\":\"Subject\"}");
    const auto g = s.groupJson(kGroup);
    ASSERT_TRUE(g.has_value());
    EXPECT_EQ(g->first, "{\"subject\":\"Subject\"}");
    EXPECT_GT(g->second, 0);
    EXPECT_EQ(s.displayName(kGroup), "Subject");  // the subject names the chat
    s.wipe();
    Doc empty(s.chatsJson(false, 0, 0, ""));
    EXPECT_EQ(empty.root() ? count(empty.root()) : 99u, 0u);
    EXPECT_EQ(s.kvGet("me"), "");
    EXPECT_FALSE(s.groupJson(kGroup).has_value());
  }
}

// ==================================================================== json

TEST(Json, Structure) {
  wacore::Json j;
  j.obj().kv("a", 1).key("b").arr().num(-2).str("x").boolean(false).null().obj().end().arr().end().end();
  j.kv("c", "d").opt("empty", std::string()).opt("zero", int64_t(0)).optb("no", false).opt("one", int64_t(1));
  j.kvb("yes", true).key("raw").raw("{\"k\":[1]}").kv("big", uint64_t(1) << 53).end();
  EXPECT_EQ(j.text(), R"({"a":1,"b":[-2,"x",false,null,{},[]],"c":"d","one":1,"yes":true,"raw":{"k":[1]},"big":9007199254740992})");
  Doc d(j.text());
  EXPECT_TRUE(d.ok());

  wacore::Json r;
  r.arr().real(0.5).real(std::nan("")).real(INFINITY).real(-1.25e-7).real(1e21).end();
  EXPECT_EQ(r.text(), "[0.5,null,null,-1.25e-07,1e+21]");

  wacore::Json e;
  e.arr().end();
  EXPECT_EQ(e.take(), "[]");
}

TEST(Json, Escapes) {
  const std::string text = "q\"b\\s/\n\r\t\b\f\x01\x1f\x7f end";
  wacore::Json j;
  j.obj().kv("k\"ey", text).end();
  EXPECT_EQ(j.text(), "{\"k\\\"ey\":\"q\\\"b\\\\s/\\n\\r\\t\\b\\f\\u0001\\u001f\x7f end\"}");
  wacore::Json nul;
  nul.str(std::string("a\0b", 3));
  EXPECT_EQ(nul.text(), "\"a\\u0000b\"");
  Doc d(j.text());
  ASSERT_TRUE(d.ok());
  EXPECT_EQ(str(d.root(), "k\"ey"), text);
}

TEST(Json, ValidUtf8IsKept) {
  for (const char* s : {"\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82",  // Привет
                        "\xF0\x9F\x91\x8B emoji \xE2\x82\xAC",               // 👋 €
                        "\xC2\xA0", "\xEF\xBF\xBD", "\xF4\x8F\xBF\xBF", "plain ascii"}) {
    wacore::Json j;
    j.str(s);
    EXPECT_EQ(j.text(), std::string("\"") + s + "\"");
  }
}

TEST(Json, InvalidUtf8IsReadAsAnsi) {
  // System error texts (strerror, Winsock) come in the ANSI code page:
  // CP1251 on a Russian Windows. They are re-encoded, never emitted as is.
  const std::string cp1251 = "\xCD\xE5 \xF3\xE4\xE0\xEB\xEE\xF1\xFC";  // "Не удалось" in CP1251
  const std::vector<std::string> inputs = {
      cp1251,
      "cut short \xD0",                 // a lead byte at the end
      "\x80 lone continuation",
      "\xF8\x88\x80\x80\x80 five bytes",
      "\xE2\x82 two of three",
      "\xD0\x9F\xD1\x80\xD0\xB8 valid, then \xFF",  // one bad byte: all of it is ANSI
  };
  for (const std::string& in : inputs) {
    SCOPED_TRACE(in);
    wacore::Json j;
    j.str(in);
    EXPECT_EQ(j.text(), "\"" + ansiToUtf8(in) + "\"");
    EXPECT_TRUE(strictUtf8(j.text()));
    Doc d(j.text());
    EXPECT_TRUE(d.ok());
  }
  if (GetACP() == 1251) {
    wacore::Json j;
    j.str(cp1251);
    EXPECT_EQ(j.text(), "\"\xD0\x9D\xD0\xB5 \xD1\x83\xD0\xB4\xD0\xB0\xD0\xBB\xD0\xBE\xD1\x81\xD1\x8C\"");  // Не удалось
  }
  // Escaping still applies to the re-encoded text; keys are treated alike.
  wacore::Json k;
  k.obj().kv("\xCF", "\"\xCF\"\n").end();
  const std::string p = ansiToUtf8("\xCF");
  EXPECT_EQ(k.text(), "{\"" + p + "\":\"\\\"" + p + "\\\"\\n\"}");
}

TEST(Json, In) {
  wacore::JsonIn in(R"({"s":"text","i":42,"neg":-7,"r":2.9,"si":"123","bad":"12x","t":true,"f":false,"one":1,
                        "n":null,"arr":["a",1,"b",null],"obj":{"x":1}})");
  ASSERT_TRUE(in.ok());
  EXPECT_EQ(in.str("s"), "text");
  EXPECT_EQ(in.str("i"), "42");  // a number where a string is expected
  EXPECT_EQ(in.str("missing"), "");
  EXPECT_EQ(in.str("obj"), "");
  EXPECT_EQ(in.num("i"), 42);
  EXPECT_EQ(in.num("neg"), -7);
  EXPECT_EQ(in.num("r"), 2);
  EXPECT_EQ(in.num("si"), 123);
  EXPECT_EQ(in.num("bad"), 12);  // std::stoll: the leading digits
  EXPECT_EQ(in.num("s", -1), -1);
  EXPECT_EQ(in.num("missing", 5), 5);
  EXPECT_TRUE(in.boolean("t"));
  EXPECT_FALSE(in.boolean("f", true));
  EXPECT_TRUE(in.boolean("one"));
  EXPECT_TRUE(in.boolean("missing", true));
  EXPECT_TRUE(in.has("s"));
  EXPECT_FALSE(in.has("n"));  // null is absent
  EXPECT_FALSE(in.has("missing"));
  EXPECT_EQ(in.strings("arr"), (Strings{"a", "b"}));
  EXPECT_TRUE(in.strings("s").empty());

  EXPECT_FALSE(wacore::JsonIn(nullptr).ok());
  EXPECT_FALSE(wacore::JsonIn("").ok());
  EXPECT_FALSE(wacore::JsonIn("{broken").ok());
  EXPECT_FALSE(wacore::JsonIn("[1,2]").ok());  // the root must be an object
  wacore::JsonIn none("{broken");
  EXPECT_EQ(none.str("s"), "");
  EXPECT_EQ(none.num("i", 3), 3);
  EXPECT_TRUE(none.strings("arr").empty());
}

TEST(Json, PathsAndFileNames) {
  const std::string name = "\xD0\x93\xD0\xBE\xD0\xBB\xD0\xBE\xD1\x81 \xF0\x9F\x8E\xA4.ogg";  // "Голос 🎤.ogg"
  const fs::path p = wacore::pathFromUtf8(name);
  EXPECT_EQ(p.wstring(), L"\x0413\x043E\x043B\x043E\x0441 \xD83C\xDFA4.ogg");
  EXPECT_EQ(wacore::pathToUtf8(p), name);
  // A real file under that name.
  const fs::path f = testDir() / p;
  writeFile(f, "x");
  EXPECT_TRUE(fs::exists(wacore::pathFromUtf8(u8(f))));

  EXPECT_EQ(wacore::safeFileName("3EB0A1B2C3.jpg"), "3EB0A1B2C3.jpg");
  EXPECT_EQ(wacore::safeFileName("a/b\\c:d*e?f\"g<h>i|j k"), "a_b_c_d_e_f_g_h_i_j_k");
  EXPECT_EQ(wacore::safeFileName(""), "_");
  EXPECT_EQ(wacore::safeFileName("\xD0\x9F"), "__");  // bytes, not letters
  EXPECT_EQ(wacore::safeFileName("79001110001@s.whatsapp.net"), "79001110001_s.whatsapp.net");
}

// Names made of remote data (JIDs, message ids): nothing Windows would read
// as another place, trim, or open as a device.
TEST(Json, SafeFileNameRules) {
  using wacore::safeFileName;
  EXPECT_EQ(safeFileName("."), "_");
  EXPECT_EQ(safeFileName(".."), "__");
  EXPECT_EQ(safeFileName("..."), "___");
  EXPECT_EQ(safeFileName("abc."), "abc_");
  EXPECT_EQ(safeFileName("abc.."), "abc__");
  EXPECT_EQ(safeFileName("abc. "), "abc._");  // the space is '_' first, so the dot stays inside
  EXPECT_EQ(safeFileName(".hidden"), ".hidden");
  EXPECT_EQ(safeFileName("a..b"), "a..b");
  EXPECT_EQ(safeFileName("../../auth/creds.json"), ".._.._auth_creds.json");
  EXPECT_EQ(safeFileName("..\\..\\settings.ini"), ".._.._settings.ini");
  EXPECT_EQ(safeFileName("C:\\x"), "C__x");
  EXPECT_EQ(safeFileName("x:stream"), "x_stream");
  // Device names, any case, with or without an extension.
  EXPECT_EQ(safeFileName("CON"), "_CON");
  EXPECT_EQ(safeFileName("nul"), "_nul");
  EXPECT_EQ(safeFileName("Nul.jpg"), "_Nul.jpg");
  EXPECT_EQ(safeFileName("aux.tar.gz"), "_aux.tar.gz");
  EXPECT_EQ(safeFileName("COM1"), "_COM1");
  EXPECT_EQ(safeFileName("lpt9.txt"), "_lpt9.txt");
  EXPECT_EQ(safeFileName("CONIN$"), "CONIN_");  // '$' is replaced: no longer the device
  EXPECT_EQ(safeFileName("CONSOLE"), "CONSOLE");
  EXPECT_EQ(safeFileName("COM10"), "COM10");
  EXPECT_EQ(safeFileName("nul_"), "nul_");
  EXPECT_TRUE(wacore::isDeviceName("conout$"));
  EXPECT_TRUE(wacore::isDeviceName("PRN.x"));
  EXPECT_FALSE(wacore::isDeviceName("prnx"));
  // Long names are cut, and keep a hash of the whole.
  const std::string longA(300, 'a'), longB = std::string(299, 'a') + "b";
  const std::string a = safeFileName(longA), b = safeFileName(longB);
  EXPECT_EQ(a.size(), wacore::kMaxFileName);
  EXPECT_EQ(b.size(), wacore::kMaxFileName);
  EXPECT_NE(a, b);
  EXPECT_EQ(a, safeFileName(longA));
  const std::string dots = safeFileName(std::string(300, '.'));
  EXPECT_NE(dots.back(), '.');
  EXPECT_NE(dots.find_first_not_of('.'), std::string::npos);
  // Whatever goes in: one component, no trailing dot or space, no device.
  for (const char* in : {"", ".", "..", "....", "a/..", "..\\", "/", "\\\\?\\C:\\", "x.", "x ", "nul", "COM3.jpg",
                         "\x01\x02", "a\0b"}) {
    const std::string out = safeFileName(in);
    EXPECT_FALSE(out.empty()) << in;
    EXPECT_EQ(out.find_first_of("/\\: "), std::string::npos) << in;
    EXPECT_NE(out.back(), '.') << in;
    EXPECT_FALSE(wacore::isDeviceName(out)) << in;
    EXPECT_NO_THROW(wacore::fileIn(testDir(), out)) << in;
  }
}

TEST(Json, FileInRefusesNamesThatLeaveTheFolder) {
  const fs::path dir = testDir() / "media" / "chat";
  EXPECT_EQ(wacore::fileIn(dir, "3EB0.jpg"), dir / "3EB0.jpg");
  EXPECT_EQ(wacore::fileIn(dir / "", "3EB0.jpg").lexically_normal(), (dir / "3EB0.jpg").lexically_normal());
  for (const char* bad : {"", ".", "..", "a/b", "a\\b", "../x", "..\\x", "id../../../../auth/creds.json",
                          "id..\\..\\..\\..\\auth\\creds.json", "C:x", "x:stream", "x.", "x ", "nul", "CON.jpg",
                          "/abs", "\\\\server\\share"}) {
    EXPECT_THROW(wacore::fileIn(dir, bad), std::runtime_error) << bad;
  }
  EXPECT_THROW(wacore::fileIn(dir, std::string_view("id\0/../../x.jpg", 15)), std::runtime_error);
  EXPECT_THROW(wacore::fileIn(dir, "a\x01.jpg"), std::runtime_error);
  EXPECT_THROW(wacore::fileIn(dir, "a?.jpg"), std::runtime_error);
  EXPECT_NO_THROW(wacore::fileIn(dir, "\xD0\x93\xD0\xBE\xD0\xBB\xD0\xBE\xD1\x81 1.wav"));  // our own notes' names
  EXPECT_TRUE(wacore::hasParentRef(wacore::pathFromUtf8("C:\\wa\\media\\c\\id..\\..\\..\\..\\auth\\creds.json")));
  EXPECT_TRUE(wacore::hasParentRef(wacore::pathFromUtf8("C:/wa/media/c/id../../x.jpg")));
  EXPECT_FALSE(wacore::hasParentRef(wacore::pathFromUtf8("C:\\wa\\media\\c\\id...jpg")));
  EXPECT_FALSE(wacore::hasParentRef(wacore::pathFromUtf8("C:\\wa\\media\\c\\..id.jpg")));
}

// The extension of a downloaded file: the sender's mimetype and file name,
// [a-z0-9]{1,10} only.
TEST(Json, MediaExtension) {
  using wacore::mediaExtension;
  namespace kind = wacore::kind;
  // Fixed per kind.
  EXPECT_EQ(mediaExtension(kind::Sticker, false, "image/webp", ""), ".webp");
  EXPECT_EQ(mediaExtension(kind::Sticker, true, "application/was", ""), ".was");
  EXPECT_EQ(mediaExtension(kind::Voice, false, "audio/ogg; codecs=opus", ""), ".ogg");
  EXPECT_EQ(mediaExtension(kind::Voice, false, "audio/../../x", ""), ".ogg");
  // The table.
  EXPECT_EQ(mediaExtension(kind::Image, false, "image/jpeg", ""), ".jpg");
  EXPECT_EQ(mediaExtension(kind::Image, false, "IMAGE/JPEG", ""), ".jpg");
  EXPECT_EQ(mediaExtension(kind::Image, false, "image/png", ""), ".png");
  EXPECT_EQ(mediaExtension(kind::Image, false, "image/webp", ""), ".webp");
  EXPECT_EQ(mediaExtension(kind::Gif, false, "image/gif", ""), ".gif");
  EXPECT_EQ(mediaExtension(kind::Video, false, "video/mp4", ""), ".mp4");
  EXPECT_EQ(mediaExtension(kind::Video, false, "video/3gpp", ""), ".3gp");
  EXPECT_EQ(mediaExtension(kind::Audio, false, "audio/ogg; codecs=opus", ""), ".ogg");
  EXPECT_EQ(mediaExtension(kind::Audio, false, "audio/mpeg", ""), ".mp3");
  EXPECT_EQ(mediaExtension(kind::Audio, false, "audio/mp4", ""), ".m4a");
  EXPECT_EQ(mediaExtension(kind::Audio, false, "audio/aac", ""), ".aac");
  EXPECT_EQ(mediaExtension(kind::Document, false, "application/pdf", "x.exe"), ".pdf");
  EXPECT_EQ(mediaExtension(kind::Document, false,
                           "application/vnd.openxmlformats-officedocument.wordprocessingml.document", ""),
            ".docx");
  // A plain subtype, cut at ';' and '+'.
  EXPECT_EQ(mediaExtension(kind::Image, false, "image/svg+xml", ""), ".svg");
  EXPECT_EQ(mediaExtension(kind::Image, false, "image/avif; q=1", ""), ".avif");
  EXPECT_EQ(mediaExtension(kind::Document, false, "application/json", "a.txt"), ".json");
  // Traversal and other junk in the mimetype: never part of the name.
  const char* hostile[] = {"image/../../../../auth/creds.json", "image/..\\..\\..\\settings.ini",
                           "image/x/../../y", "image/.", "image/..", "image/a.b", "image/C:x", "image/x:y",
                           "image/ jpg", "image/abcdefghijk", "image/", "image", "", "image/x y",
                           "image/\xD0\x9F", "image/x\x01", "/../../a"};
  for (const char* mime : hostile) {
    const std::string ext = mediaExtension(kind::Image, false, mime, "");
    EXPECT_EQ(ext, ".jpg") << mime;  // the kind's own
  }
  for (const char* mime : hostile) {
    const std::string ext = mediaExtension(kind::Document, false, mime, "");
    EXPECT_EQ(ext, ".bin") << mime;
    EXPECT_EQ(mediaExtension(kind::Document, false, mime, "Report.PDF"), ".pdf") << mime;
  }
  // The file name's extension, then the kind's, then ".bin".
  EXPECT_EQ(mediaExtension(kind::Document, false, "application/octet-stream", "notes.final.TXT"), ".txt");
  EXPECT_EQ(mediaExtension(kind::Document, false, "", "archive.tar.gz"), ".gz");
  EXPECT_EQ(mediaExtension(kind::Document, false, "", "noextension"), ".bin");
  EXPECT_EQ(mediaExtension(kind::Document, false, "", "x.."), ".bin");
  EXPECT_EQ(mediaExtension(kind::Document, false, "", "a.b/../../c"), ".bin");
  EXPECT_EQ(mediaExtension(kind::Document, false, "", "a.b\\..\\c"), ".bin");
  EXPECT_EQ(mediaExtension(kind::Document, false, "", "a.jpg:stream"), ".bin");
  EXPECT_EQ(mediaExtension(kind::Document, false, "", "a.verylongextension"), ".bin");
  EXPECT_EQ(mediaExtension(kind::Video, false, "video/x-unknown", ""), ".mp4");
  EXPECT_EQ(mediaExtension(kind::RoundVideo, false, "", ""), ".mp4");
  EXPECT_EQ(mediaExtension(kind::Audio, false, "", ""), ".ogg");
  EXPECT_EQ(mediaExtension(kind::Location, false, "", ""), ".bin");
  // What Windows runs when it is opened: never from the sender's data.
  for (const char* name : {"setup.exe", "a.BAT", "a.cmd", "a.scr", "a.lnk", "a.url", "a.js", "a.vbs", "a.ps1",
                           "a.hta", "a.msi", "a.reg", "a.jar", "a.com", "a.pif", "a.cpl", "a.wsf"}) {
    EXPECT_EQ(mediaExtension(kind::Document, false, "", name), ".bin") << name;
    EXPECT_EQ(mediaExtension(kind::Document, false, "application/octet-stream", name), ".bin") << name;
  }
  EXPECT_EQ(mediaExtension(kind::Document, false, "application/exe", ""), ".bin");
  EXPECT_EQ(mediaExtension(kind::Document, false, "application/hta", "a.pdf"), ".pdf");
  // Every result is "." + [a-z0-9]{1,10}, a safe name with an id in front.
  for (const char* mime : hostile) {
    for (const char* k : {kind::Image, kind::Video, kind::Audio, kind::Document, kind::Gif}) {
      const std::string ext = mediaExtension(k, false, mime, "..\\..\\x.y/z");
      ASSERT_GE(ext.size(), 2u);
      EXPECT_EQ(ext[0], '.');
      EXPECT_LE(ext.size(), 11u);
      for (size_t i = 1; i < ext.size(); i++)
        EXPECT_TRUE((ext[i] >= 'a' && ext[i] <= 'z') || (ext[i] >= '0' && ext[i] <= '9')) << ext;
      const fs::path dir = testDir() / "media" / "chat";
      EXPECT_EQ(wacore::fileIn(dir, wacore::safeFileName("3EB0") + ext).parent_path(), dir) << ext;
    }
  }
}

TEST(Misc, QrEncode) {
  int size = 0;
  unsigned char* qr = wa_qr_encode("2@abcdefghijklmnopqrstuvwxyz,0123456789,ABCDEFGH=,ijklmnop=", &size);
  ASSERT_NE(qr, nullptr);
  ASSERT_GE(size, 21);
  EXPECT_EQ((size - 17) % 4, 0);  // 17 + 4 * version modules
  // The three finder patterns: dark 7x7 outlines in three corners.
  for (auto [x0, y0] : {std::pair{0, 0}, std::pair{size - 7, 0}, std::pair{0, size - 7}}) {
    for (int i = 0; i < 7; ++i) {
      EXPECT_EQ(qr[y0 * size + x0 + i], 1);
      EXPECT_EQ(qr[(y0 + 6) * size + x0 + i], 1);
      EXPECT_EQ(qr[(y0 + i) * size + x0], 1);
      EXPECT_EQ(qr[(y0 + i) * size + x0 + 6], 1);
    }
  }
  for (int i = 0; i < size * size; ++i) ASSERT_LE(qr[i], 1);
  wa_free(qr);
  EXPECT_STRNE(wa_version(), "");
}

}  // namespace
