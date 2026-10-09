// WaCore's media reads against a local HTTP server (native\build-tests.cmd,
// ctest "wacore_media").
//
//   Stream    Client::readStream (wa_stream_read, video playback): a range cut
//             short keeps the bytes that came (a short read, the reader goes
//             on from there), a cut before any byte is retried once and a
//             second failure is the error; gone from the CDN by
//             utils::mediaGoneFromCdn (404/410, a 403 past `oe` or without
//             one) asks the phone for a re-upload, a 403 on a link still valid
//             is retried as any other error - judged by the server's clock:
//             the open socket's, and after it closed the offset its login
//             gave (a phone's own clock can be far off).
//   Download  Client::downloadMedia: a failed download leaves no
//             "<file>.part" behind, a good one only the file.
//
// The media server is a plain TCP server on 127.0.0.1 (BaileysCPP's
// tests/net_test_util.h), scripted per request; the connected cases use
// BaileysCPP's fake WhatsApp server (tests/fake_wa_server.h) on 127.0.0.1 as
// well. Nothing here talks to WhatsApp.
#include "fake_wa_server.h"
#include "net_test_util.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "client.h"
#include "message_view.h"
#include "util.h"
#include "utils/generics.h"
#include "utils/media.h"

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

const char* const kPeer = "15550001111@s.whatsapp.net";
const char* const kId = "VIDEO1";

fs::path testDir() {
  const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
  fs::path p = fs::temp_directory_path() / "wacore-media-tests" /
               (std::string(info->test_suite_name()) + "-" + info->name());
  std::error_code ec;
  fs::remove_all(p, ec);
  fs::create_directories(p);
  return p;
}

Bytes pattern(size_t n) {
  Bytes b(n);
  for (size_t i = 0; i < n; ++i) b[i] = static_cast<uint8_t>((i * 31 + i / 251) & 0xff);
  return b;
}

std::string hex(int64_t v) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "%llx", static_cast<long long>(v));
  return buf;
}

// Serves one encrypted file over HTTP/1.1 (Range honoured, "Connection:
// close": no connection is kept). What each request gets follows `script`,
// in order, its last entry repeating: 0 the whole answer, n > 0 the head and
// only n body bytes before the connection closes, n < 0 HTTP -n and no body.
class MediaServer {
 public:
  void set(Bytes body, std::vector<long> script) {
    std::lock_guard<std::mutex> lk(m_);
    body_ = std::move(body);
    script_ = std::move(script);
    requests_ = 0;
  }
  void script(std::vector<long> script) {
    std::lock_guard<std::mutex> lk(m_);
    script_ = std::move(script);
  }
  int requests() {
    std::lock_guard<std::mutex> lk(m_);
    return requests_;
  }
  std::string url(const std::string& query) const {
    return "http://127.0.0.1:" + std::to_string(server_.port()) + "/v/t62.7161-24/video.enc?" + query;
  }

 private:
  void handle(int fd) {
    nettest::Conn c(fd);
    std::string head = c.readHead();
    if (head.empty()) return;
    std::string lower = head;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char ch) { return std::tolower(ch); });
    long mode = 0;
    Bytes body;
    {
      std::lock_guard<std::mutex> lk(m_);
      const size_t i = static_cast<size_t>(requests_++);
      if (!script_.empty()) mode = script_[std::min(i, script_.size() - 1)];
      body = body_;
    }
    if (mode < 0) {
      c.writeAll("HTTP/1.1 " + std::to_string(-mode) +
                 " Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
      return;
    }
    size_t from = 0, to = body.size() - 1;
    bool ranged = false;
    if (const size_t r = lower.find("\r\nrange: bytes="); r != std::string::npos) {
      ranged = true;
      const size_t a = r + 15;
      from = std::stoull(head.substr(a));
      const size_t dash = head.find('-', a);
      if (dash != std::string::npos && dash + 1 < head.size() && std::isdigit(static_cast<unsigned char>(head[dash + 1])))
        to = std::min<size_t>(to, std::stoull(head.substr(dash + 1)));
    }
    const size_t len = to + 1 - from;
    std::string resp = ranged ? "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + std::to_string(from) + "-" +
                                    std::to_string(to) + "/" + std::to_string(body.size()) + "\r\n"
                              : "HTTP/1.1 200 OK\r\n";
    resp += "Content-Type: application/octet-stream\r\nContent-Length: " + std::to_string(len) +
            "\r\nConnection: close\r\n\r\n";
    if (!c.writeAll(resp)) return;
    c.writeAll(body.data() + from, mode > 0 ? std::min<size_t>(len, static_cast<size_t>(mode)) : len);
  }

  std::mutex m_;
  Bytes body_;
  std::vector<long> script_;
  int requests_ = 0;
  nettest::TcpServer server_{[this](int fd) { handle(fd); }};  // last: the rest is ready before it runs
};

// A video message whose media is `enc`, at `url` (no directPath: the link is
// used as it is).
wa::WAMessage videoAt(const std::string& url, const wa::utils::EncryptedMedia& enc, uint64_t size) {
  proto::WebMessageInfo info;
  info.mutable_key()->set_remotejid(kPeer);
  info.mutable_key()->set_fromme(false);
  info.mutable_key()->set_id(kId);
  info.set_messagetimestamp(1700000000);
  auto* v = info.mutable_message()->mutable_videomessage();
  v->set_url(url);
  v->set_mediakey(std::string(enc.mediaKey.begin(), enc.mediaKey.end()));
  v->set_fileencsha256(std::string(enc.fileEncSha256.begin(), enc.fileEncSha256.end()));
  v->set_filesha256(std::string(enc.fileSha256.begin(), enc.fileSha256.end()));
  v->set_filelength(size);
  v->set_mimetype("video/mp4");
  return wa::WAMessage::fromProto(info);
}

// What a read (or a download) ended with: bytes, or the error.
struct Outcome {
  int n = -1;
  int status = 0;           // a WaError's statusCode
  std::string error;        // any exception's text
};

Outcome readAt(wacore::Client& c, wacore::Client::Stream& st, uint64_t offset, std::vector<uint8_t>& buf) {
  Outcome o;
  try {
    o.n = c.readStream(st, offset, buf.data(), static_cast<int>(buf.size()));
  } catch (const wa::WaError& e) {
    o.status = e.statusCode;
    o.error = e.what();
  } catch (const std::exception& e) {
    o.error = e.what();
  }
  return o;
}

// Waits (as the app's one reader of the client's events) for a state event.
bool waitState(wacore::Client& c, const std::string& state, std::chrono::seconds timeout = 30s) {
  const auto until = std::chrono::steady_clock::now() + timeout;
  while (std::chrono::steady_clock::now() < until) {
    auto raw = c.events().pop(100);
    if (!raw) continue;
    wacore::JsonIn in(raw->c_str());
    if (in.str("type") == "state" && in.str("state") == state) return true;
  }
  return false;
}

// A paired auth folder (pair-success ran) and a client set up for `server`,
// as in wacore_session_tests.cpp.
wacore::ClientOptions connectedOptions(const fs::path& dir, wa_test::FakeWaServer& server) {
  wa::auth::AuthCreds creds = wa::auth::initAuthCreds();
  creds.me = wa::auth::Me{.id = wa_test::FakeWaServer::kJid, .name = "Test"};
  creds.registered = true;
  creds.platform = "android";
  fs::create_directories(dir / "auth");
  wa::auth::saveCreds(dir / "auth" / "creds.json", creds);
  wacore::ClientOptions o;
  o.fetchVersion = false;
  o.configure = [&server](wa::auth::Config& cfg) {
    cfg.waWebSocketUrl = server.url();
    cfg.noiseCertRootKey = server.rootKey();
    cfg.connectTimeoutMs = 5'000;
    cfg.shouldSyncHistoryMessage = [](const proto::Message_HistorySyncNotification&) { return false; };
  };
  // Enough pre-keys on the "server": no upload of 812 keys on login.
  server.iqHook = [](const BinaryNode& n) -> std::optional<std::vector<BinaryNode>> {
    if (binary::attrOr(n, "xmlns") == "encrypt" && binary::getChild(n, "count"))
      return std::vector<BinaryNode>{binary::node("count", {{"value", "200"}})};
    return std::nullopt;
  };
  return o;
}

}  // namespace

// ==================================================================== Stream

// A range cut short (patch 0014 makes it WaError 500) still delivered a
// correct prefix: readStream returns it as a short read, and asks nothing
// again - the reader goes on from where it ends. Before, the whole read
// failed and the player stopped.
TEST(Stream, CutRangeKeepsWhatCame) {
  MediaServer media;
  const Bytes plain = pattern(700'000);
  const wa::utils::EncryptedMedia enc = wa::utils::encryptMedia(plain, "video");
  media.set(enc.encrypted, {300'000});
  wacore::Client c(testDir(), wacore::ClientOptions{});
  wacore::Client::Stream st;
  st.client = &c;
  st.message = videoAt(media.url("ccb=11-4"), enc, plain.size());
  st.size = plain.size();
  std::vector<uint8_t> buf(512 * 1024);
  const uint64_t offset = 70'001;
  const Outcome o = readAt(c, st, offset, buf);
  ASSERT_GT(o.n, 64 * 1024) << o.error;  // past the 64 KiB BaileysCPP holds back
  EXPECT_LT(o.n, static_cast<int>(buf.size()));
  EXPECT_TRUE(std::equal(buf.begin(), buf.begin() + o.n, plain.begin() + offset));
  EXPECT_EQ(media.requests(), 1);

  // The rest from there, to the end of the file: whole.
  media.script({0});
  const uint64_t next = offset + static_cast<uint64_t>(o.n);
  const Outcome rest = readAt(c, st, next, buf);
  ASSERT_EQ(rest.n, static_cast<int>(plain.size() - next)) << rest.error;
  EXPECT_TRUE(std::equal(buf.begin(), buf.begin() + rest.n, plain.begin() + next));
  EXPECT_EQ(media.requests(), 2);
}

// Nothing came (cut within the held-back first 64 KiB, or no connection):
// once more; a second failure is the error.
TEST(Stream, NothingCameRetriesOnce) {
  MediaServer media;
  const Bytes plain = pattern(700'000);
  const wa::utils::EncryptedMedia enc = wa::utils::encryptMedia(plain, "video");
  media.set(enc.encrypted, {1000, 0});
  wacore::Client c(testDir(), wacore::ClientOptions{});
  wacore::Client::Stream st;
  st.client = &c;
  st.message = videoAt(media.url("ccb=11-4"), enc, plain.size());
  st.size = plain.size();
  std::vector<uint8_t> buf(512 * 1024);
  Outcome o = readAt(c, st, 0, buf);
  ASSERT_EQ(o.n, static_cast<int>(buf.size())) << o.error;
  EXPECT_TRUE(std::equal(buf.begin(), buf.end(), plain.begin()));
  EXPECT_EQ(media.requests(), 2);

  media.set(enc.encrypted, {1000, 1000, 0});
  o = readAt(c, st, 0, buf);
  EXPECT_EQ(o.n, -1);
  EXPECT_EQ(o.status, 500) << o.error;  // the network error, not a re-upload
  EXPECT_EQ(media.requests(), 2);       // twice, not three times
}

// Gone from the CDN (utils::mediaGoneFromCdn, as downloadMediaMessage):
// 404, a 403 on a link without `oe`, a 403 past `oe` - the phone is asked
// for a re-upload at once (here: not connected, so that is the error). A 403
// on a link whose `oe` has not passed is an error like any other: retried
// once, then the 403.
TEST(Stream, GoneFromTheCdnAsksThePhone) {
  MediaServer media;
  const Bytes plain = pattern(200'000);
  const wa::utils::EncryptedMedia enc = wa::utils::encryptMedia(plain, "video");
  wacore::Client c(testDir(), wacore::ClientOptions{});
  const int64_t now = wa::utils::unixTimestampSeconds();
  std::vector<uint8_t> buf(64 * 1024);
  struct Case {
    const char* what;
    long status;
    std::string query;
    bool gone;
  };
  const Case cases[] = {
      {"404", -404, "ccb=11-4", true},
      {"403 without oe", -403, "ccb=11-4", true},
      {"403 past oe", -403, "oe=" + hex(now - 3600) + "&ccb=11-4", true},
      {"403 within oe", -403, "oe=" + hex(now + 86400) + "&ccb=11-4", false},
  };
  for (const Case& k : cases) {
    SCOPED_TRACE(k.what);
    media.set(enc.encrypted, {k.status});
    wacore::Client::Stream st;
    st.client = &c;
    st.message = videoAt(media.url(k.query), enc, plain.size());
    st.size = plain.size();
    const Outcome o = readAt(c, st, 0, buf);
    EXPECT_EQ(o.n, -1);
    if (k.gone) {
      EXPECT_EQ(o.error, "not connected");  // on its way to the phone's re-upload
      EXPECT_EQ(media.requests(), 1);
    } else {
      EXPECT_EQ(o.status, 403) << o.error;
      EXPECT_EQ(media.requests(), 2);
    }
  }
}

// The link's `oe` is judged by the server's clock: a week ahead of this
// device here, so a link valid by the device's clock is expired. Connected,
// the phone is asked for a re-upload (a server-error receipt; the phone
// answers that it has no such media). After the connection closed, the
// offset from that login still decides.
TEST(Stream, ExpiryByTheServersClock) {
  const fs::path dir = testDir();
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  const int64_t now = wa::utils::unixTimestampSeconds();
  server.successTime = std::to_string(now + 7 * 86400);
  std::atomic<int> retryRequests{0};
  server.stanzaHook = [&](const BinaryNode& n) -> std::optional<BinaryNode> {
    if (n.tag != "receipt" || binary::attrOr(n, "type") != "server-error") return std::nullopt;
    ++retryRequests;
    return BinaryNode{"notification",
                      {{"from", "@s.whatsapp.net"}, {"type", "mediaretry"}, {"id", binary::attrOr(n, "id")},
                       {"t", server.successTime}},
                      std::vector<BinaryNode>{binary::node("rmr", {{"jid", kPeer}, {"from_me", "false"}}),
                                              binary::node("error", {{"code", "2"}})}};  // NOT_FOUND
  };
  wacore::Client c(dir, connectedOptions(dir, server));
  c.start();
  ASSERT_TRUE(waitState(c, "open"));

  MediaServer media;
  const Bytes plain = pattern(200'000);
  const wa::utils::EncryptedMedia enc = wa::utils::encryptMedia(plain, "video");
  media.set(enc.encrypted, {-403});
  wacore::Client::Stream st;
  st.client = &c;
  st.message = videoAt(media.url("oe=" + hex(now + 86400) + "&ccb=11-4"), enc, plain.size());
  st.size = plain.size();
  std::vector<uint8_t> buf(64 * 1024);
  Outcome o = readAt(c, st, 0, buf);
  EXPECT_EQ(o.n, -1);
  EXPECT_NE(o.error, "not connected");
  EXPECT_NE(o.status, 403) << o.error;  // not the CDN's answer: the phone's
  EXPECT_EQ(retryRequests, 1);
  EXPECT_EQ(media.requests(), 1);

  // Closed (440): no socket now, the offset its login gave stays.
  server.deliver(BinaryNode{"stream:error", {{"code", "440"}}, std::monostate{}});
  ASSERT_TRUE(waitState(c, "closed"));
  o = readAt(c, st, 0, buf);
  EXPECT_EQ(o.error, "not connected");  // gone: on its way to the phone again
  EXPECT_EQ(media.requests(), 2);
  EXPECT_EQ(retryRequests, 1);
  c.stop();
}

// ================================================================== Download

// downloadMedia writes "<file>.part" and renames it once the file is whole
// and checked. A failed download (here: the connection dropped mid-file)
// leaves neither; the next good one leaves only the file.
TEST(Download, AFailedDownloadLeavesNoPartFile) {
  const fs::path dir = testDir();
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  wacore::Client c(dir, connectedOptions(dir, server));
  c.start();
  ASSERT_TRUE(waitState(c, "open"));

  MediaServer media;
  const Bytes plain = pattern(300'000);
  const wa::utils::EncryptedMedia enc = wa::utils::encryptMedia(plain, "video");
  media.set(enc.encrypted, {150'000, 0});
  const wa::WAMessage msg = videoAt(media.url("ccb=11-4"), enc, plain.size());
  ASSERT_TRUE(c.store().upsertMessage(wacore::makeRow(msg, kPeer, {}), false));

  auto partFiles = [&] {
    int n = 0;
    std::error_code ec;
    for (const auto& e : fs::recursive_directory_iterator(dir / "media", ec))
      if (e.path().extension() == ".part") ++n;
    return n;
  };
  try {
    c.downloadMedia(kPeer, kId);
    ADD_FAILURE() << "a download cut short succeeded";
  } catch (const wa::WaError& e) {
    EXPECT_EQ(e.statusCode, 500) << e.what();
  }
  EXPECT_EQ(partFiles(), 0);
  EXPECT_EQ(media.requests(), 1);

  const fs::path file = wacore::pathFromUtf8(c.downloadMedia(kPeer, kId));
  EXPECT_EQ(partFiles(), 0);
  std::error_code ec;
  EXPECT_EQ(fs::file_size(file, ec), plain.size());
  c.stop();
}
