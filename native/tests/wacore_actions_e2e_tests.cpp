// WaCore's actions against BaileysCPP's fake WhatsApp server and a fake
// media CDN (desktop x64, ctest "wacore_actions"). Every connection goes to
// 127.0.0.1; nothing here talks to WhatsApp.
//
//   Outbox    a text sent offline is a pending row at once and goes out at
//             the open - once, with its id; one sent connected carries the
//             server's clock; a send that lost its connection goes once at
//             the next open; a failure while connected is failed (status
//             0, its code) and wa_resend sends it; a file shows at once with
//             its local path and uploads with progress; a queued upload
//             cancelled never goes; a file gone fails.
//   Receipts  read while offline: the receipts go at the open, to the key
//             the message came with (a LID); a count from history gets its
//             receipts.
//   Keys      a reaction goes to the LID the message came from, with the
//             key it came with; "delete for me" tells our devices to drop
//             the media too (deleteMedia, read back from the app-state
//             patch the server got).
//   Prefetch  an expired link fails at once without a request; a link gone
//             from the CDN asks the phone only when the person asked.
//   Transfers download progress; a cancel stops a download (499).
//   Profile   a picture whose body broke off is not kept; the kept one at
//             once; a picture query that stays unanswered keeps the old
//             face (10 s); the about from WhatsApp, kept on the card.
//   Presence  a group's "N online".
//   Probe     a resume on a dead connection: it ends within ~10 s and the
//             next one opens; an answered probe changes nothing.
//   Stickers  a favorite kept, fetched, listed, taken back; the snapshots
//             read once: the favorites only - a "delete chat" and an
//             "archive" in them change nothing.
//   Wipe      an owed wipe left by a killed run is finished by the next
//             one's constructor; a store.db that cannot be emptied (a
//             damaged page) is replaced and the wipe ends.
#include "fake_wa_server.h"
#include "net_test_util.h"

#include <ixwebsocket/IXHttpServer.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "client.h"
#include "message_view.h"
#include "util.h"
#include "wa_core.h"
#include "utils/chat_utils.h"
#include "utils/generics.h"
#include "utils/media.h"
#include "utils/proto_json.h"

#include <sqlite3.h>
#include <yyjson.h>

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace wacore {

// Client's private parts these tests drive directly.
class ActionsTestAccess {
 public:
  static std::shared_ptr<Socket> socket(Client& c) {
    std::lock_guard<std::mutex> lk(c.sockMtx_);
    return c.sock_;
  }
  static void onSticker(Client& c, const wa::StickerActionUpdate& u) { c.onSticker(u); }
  static void readFavoriteSnapshots(Client& c, Socket& s) { c.readFavoriteSnapshots(s); }
};

}  // namespace wacore

namespace {

using wacore::ActionsTestAccess;

const std::string kOwn = "15551234567@s.whatsapp.net";
const std::string kPeer = "15550009999@s.whatsapp.net";
const std::string kPeerLid = "88880009999@lid";
const std::string kGroup = "120363000000000000@g.us";
const std::string kMe = wa_test::FakeWaServer::kJid;  // 15551234567:12@s.whatsapp.net

fs::path testDir() {
  const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
  fs::path p = fs::temp_directory_path() / "wacore-actions-tests" /
               (std::string(info->test_suite_name()) + "-" + info->name());
  std::error_code ec;
  fs::remove_all(p, ec);
  fs::create_directories(p);
  return p;
}

void writeFile(const fs::path& p, const std::string& data) {
  std::ofstream out(p, std::ios::binary);
  out.write(data.data(), static_cast<std::streamsize>(data.size()));
}

Bytes patterned(size_t n, uint8_t seed) {
  Bytes b(n);
  for (size_t i = 0; i < n; i++) b[i] = static_cast<uint8_t>((i * 31 + seed) ^ (i >> 7));
  return b;
}

std::string hex(int64_t v) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "%llx", static_cast<long long>(v));
  return buf;
}

// A paired auth folder (pair-success ran), optionally with an app-state key
// of our own (chatModify needs one).
void writePaired(const fs::path& dir, const std::string& appStateKeyId = {}, const Bytes& keyData = {}) {
  wa::auth::AuthCreds c = wa::auth::initAuthCreds();
  c.me = wa::auth::Me{.id = kMe, .name = "Test"};
  c.registered = true;
  c.platform = "android";
  if (!appStateKeyId.empty()) c.myAppStateKeyId = appStateKeyId;
  fs::create_directories(dir / "auth");
  wa::auth::saveCreds(dir / "auth" / "creds.json", c);
  if (!appStateKeyId.empty()) {
    wa::auth::MultiFileAuthState auth(dir / "auth");
    proto::Message_AppStateSyncKeyData data;
    data.set_keydata(std::string(keyData.begin(), keyData.end()));
    auth.state().keys->setOne(wa::auth::KeyType::AppStateSyncKey, appStateKeyId, wa::utils::protoToJson(data));
  }
}

// ------------------------------------------------------------------ events

class Doc {
 public:
  explicit Doc(const std::string& text) : doc_(yyjson_read(text.data(), text.size(), 0)) {}
  ~Doc() { yyjson_doc_free(doc_); }
  Doc(const Doc&) = delete;
  Doc& operator=(const Doc&) = delete;
  yyjson_val* root() const { return doc_ ? yyjson_doc_get_root(doc_) : nullptr; }

 private:
  yyjson_doc* doc_;
};
yyjson_val* get(yyjson_val* o, const char* k) { return yyjson_obj_get(o, k); }
std::string str(yyjson_val* o, const char* k) {
  yyjson_val* v = get(o, k);
  return yyjson_is_str(v) ? std::string(yyjson_get_str(v), yyjson_get_len(v)) : std::string();
}
int64_t num(yyjson_val* o, const char* k) {
  yyjson_val* v = get(o, k);
  return yyjson_is_int(v) ? yyjson_get_sint(v) : INT64_MIN;
}

struct Event {
  std::string type, state, error, text, chat, id;
  int reason = 0;
  int64_t done = 0, total = 0, online = -1;
  std::string raw;
};

// Collects the client's events on a thread of its own (one reader).
class Watcher {
 public:
  explicit Watcher(wacore::Client& c) : c_(c), thread_([this] { pump(); }) {}
  ~Watcher() {
    done_ = true;
    thread_.join();
  }
  size_t mark() {
    std::lock_guard<std::mutex> lk(m_);
    return events_.size();
  }
  template <class Pred>
  int find(Pred pred, size_t from = 0, std::chrono::milliseconds timeout = 30s) {
    std::unique_lock<std::mutex> lk(m_);
    int found = -1;
    cv_.wait_for(lk, timeout, [&] {
      for (size_t i = from; i < events_.size(); ++i)
        if (pred(events_[i])) {
          found = static_cast<int>(i);
          return true;
        }
      return false;
    });
    return found;
  }
  int state(const std::string& s, size_t from = 0, std::chrono::milliseconds timeout = 30s) {
    return find([&](const Event& e) { return e.type == "state" && e.state == s; }, from, timeout);
  }
  std::vector<Event> all(const std::string& type, size_t from = 0) {
    std::lock_guard<std::mutex> lk(m_);
    std::vector<Event> out;
    for (size_t i = from; i < events_.size(); ++i)
      if (events_[i].type == type) out.push_back(events_[i]);
    return out;
  }
  Event at(int i) {
    std::lock_guard<std::mutex> lk(m_);
    return events_.at(static_cast<size_t>(i));
  }

 private:
  void pump() {
    while (!done_) {
      auto raw = c_.events().pop(50);
      if (!raw) continue;
      wacore::JsonIn in(raw->c_str());
      Event e;
      e.raw = *raw;
      e.type = in.str("type");
      e.state = in.str("state");
      e.error = in.str("error");
      e.text = in.str("text");
      e.chat = in.str("chat");
      e.id = in.str("id");
      e.reason = static_cast<int>(in.num("reason"));
      e.done = in.num("done");
      e.total = in.num("total");
      e.online = in.has("online") ? in.num("online") : -1;
      if (e.type == "message" || e.type == "message_update") {
        Doc d(*raw);
        e.id = str(get(d.root(), "message"), "id");
      }
      std::lock_guard<std::mutex> lk(m_);
      events_.push_back(std::move(e));
      cv_.notify_all();
    }
  }
  wacore::Client& c_;
  std::mutex m_;
  std::condition_variable cv_;
  std::vector<Event> events_;
  std::atomic<bool> done_{false};
  std::thread thread_;
};

bool waitUntil(const std::function<bool()>& f, std::chrono::milliseconds timeout = 30s) {
  const auto end = std::chrono::steady_clock::now() + timeout;
  while (std::chrono::steady_clock::now() < end) {
    if (f()) return true;
    std::this_thread::sleep_for(20ms);
  }
  return f();
}

// ------------------------------------------------------------ the peers

// A contact whose pre-key bundle the fake server hands out (test_e2e.cpp's).
struct BundlePeer : wa_test::Peer {
  BundlePeer() { keys.setOne(wa::auth::KeyType::PreKey, "1", wa::auth::encodeKeyPair(wa::crypto::generateKeyPair())); }
  std::vector<BinaryNode> bundle() const {
    auto be = [](uint32_t v, size_t n) { return binary::encodeBigEndian(v, n); };
    return {
        binary::node("registration", {}, be(creds.registrationId, 4)),
        binary::node("type", {}, Bytes{5}),
        binary::node("identity", {}, creds.signedIdentityKey.pub),
        binary::node("skey", {},
                     std::vector<BinaryNode>{binary::node("id", {}, be(creds.signedPreKey.keyId, 3)),
                                             binary::node("value", {}, creds.signedPreKey.keyPair.pub),
                                             binary::node("signature", {}, creds.signedPreKey.signature)}),
    };
  }
  proto::Message open(const BinaryNode& stanza, const std::string& myJid, const std::string& fromJid) {
    const BinaryNode* parts = binary::getChild(stanza, "participants");
    if (!parts) return {};
    for (const BinaryNode* to : binary::getChildren(*parts, "to")) {
      if (binary::attrOr(*to, "jid") != myJid) continue;
      const BinaryNode* enc = binary::getChild(*to, "enc");
      const Bytes plain =
          wa::utils::unpadRandomMax16(repo.decryptMessage(fromJid, binary::attrOr(*enc, "type"), std::get<Bytes>(enc->content)));
      proto::Message m;
      m.ParseFromArray(plain.data(), static_cast<int>(plain.size()));
      return m;
    }
    ADD_FAILURE() << "no <to jid=" << myJid << "> in " << binary::toString(stanza);
    return {};
  }
};

int freeLocalPort() {
  wa::net::sock::startup();
  int fd = static_cast<int>(::socket(AF_INET, SOCK_STREAM, 0));
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t len = sizeof(a);
  ::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a));
  ::getsockname(fd, reinterpret_cast<sockaddr*>(&a), &len);
  nettest::closeSock(fd);
  return ntohs(a.sin_port);
}

// WhatsApp's media CDN in miniature (test_e2e.cpp's): uploads, downloads.
class FakeMediaServer {
 public:
  FakeMediaServer() : port_(freeLocalPort()), server_(port_, "127.0.0.1") {
    server_.setOnConnectionCallback([this](ix::HttpRequestPtr req, std::shared_ptr<ix::ConnectionState>) {
      std::lock_guard<std::mutex> lk(mtx);
      return handle(*req);
    });
    auto res = server_.listen();
    if (!res.first) throw std::runtime_error("media listen failed: " + res.second);
    server_.start();
  }
  ~FakeMediaServer() { server_.stop(); }
  std::string host() const { return "127.0.0.1:" + std::to_string(port_); }

  std::mutex mtx;
  std::map<std::string, std::string> blobs;  // direct path -> stored bytes
  int uploads = 0, gets = 0;

 private:
  ix::HttpResponsePtr respond(int code, std::string body) {
    return std::make_shared<ix::HttpResponse>(code, code == 200 ? "OK" : "Error", ix::HttpErrorCode::Ok,
                                              ix::WebSocketHttpHeaders{}, std::move(body));
  }
  ix::HttpResponsePtr handle(const ix::HttpRequest& req) {
    if (req.method == "POST") {
      ++uploads;
      const std::string token = req.uri.substr(req.uri.rfind("token=") + 6);
      const std::string path = "/v/t62.7118-24/" + std::to_string(blobs.size()) + "_" + token;
      blobs[path] = req.body;
      return respond(200, "{\"url\":\"http://" + host() + path + "?ccb=1\",\"direct_path\":\"" + path + "\"}");
    }
    ++gets;
    const std::string path = req.uri.substr(0, req.uri.find('?'));
    if (!blobs.count(path)) return respond(404, "Not Found: expired media");
    return respond(200, blobs[path]);
  }
  int port_;
  ix::HttpServer server_;
};

// Everything a connected test needs: the fake server knowing the peer (its
// devices under its LID, as WhatsApp keeps sessions now), the media CDN, a
// paired data folder, the options pointing there.
struct Rig {
  explicit Rig(const std::string& keyId = {}, const Bytes& keyData = {}) : dir(testDir()) {
    writePaired(dir, keyId, keyData);
    {
      std::lock_guard<std::mutex> lk(server.mtx_);
      server.usyncDevices[kOwn] = {12};
      server.usyncDevices[kPeer] = {0};
      server.usyncLids[kPeer] = kPeerLid;
      server.usyncDevices[kPeerLid] = {0};
      server.keyBundles[kPeerLid] = peer.bundle();
      server.mediaHost = media.host();
      server.successTime = std::to_string(wacore::nowSeconds());  // the server's clock is ours
    }
    opts.fetchVersion = false;
    opts.progressEveryMs = 0;
    opts.configure = [this](wa::auth::Config& cfg) {
      cfg.waWebSocketUrl = server.url();
      cfg.noiseCertRootKey = server.rootKey();
      cfg.connectTimeoutMs = 5'000;
      cfg.mediaUrlScheme = "http";  // the fake CDN speaks plain HTTP
      cfg.shouldSyncHistoryMessage = [](const proto::Message_HistorySyncNotification&) { return false; };
    };
    server.iqHook = [this](const BinaryNode& n) -> std::optional<std::vector<BinaryNode>> {
      if (extra)
        if (auto r = extra(n)) return r;
      // Enough pre-keys on the "server": no upload of 812 keys on login.
      if (binary::attrOr(n, "xmlns") == "encrypt" && binary::getChild(n, "count"))
        return std::vector<BinaryNode>{binary::node("count", {{"value", "200"}})};
      return std::nullopt;
    };
  }
  // The <message> stanzas with this id the server got.
  int messages(const std::string& id) {
    std::lock_guard<std::mutex> lk(server.mtx_);
    return static_cast<int>(std::count_if(server.received.begin(), server.received.end(), [&](const BinaryNode& n) {
      return n.tag == "message" && binary::attrOr(n, "id") == id;
    }));
  }
  std::optional<BinaryNode> message(const std::string& id, std::chrono::seconds t = 30s) {
    return server.waitForNode(
        [&](const BinaryNode& n) { return n.tag == "message" && binary::attrOr(n, "id") == id; }, t);
  }

  wa_test::FakeWaServer server{wa_test::Scenario::Normal};
  FakeMediaServer media;
  BundlePeer peer;
  fs::path dir;
  wacore::ClientOptions opts;
  // Answers iqs first (under the server's lock).
  std::function<std::optional<std::vector<BinaryNode>>(const BinaryNode&)> extra;
};

// An incoming message as stored, its key as WhatsApp addressed it.
wacore::MessageRow incoming(const std::string& chat, const std::string& id, int64_t ts, const std::string& keyJid,
                            const std::string& participant = {}) {
  proto::WebMessageInfo info;
  info.mutable_key()->set_remotejid(keyJid);
  info.mutable_key()->set_id(id);
  if (!participant.empty()) info.mutable_key()->set_participant(participant);
  info.mutable_message()->set_conversation("hi " + id);
  info.set_messagetimestamp(static_cast<uint64_t>(ts));
  wa::WAMessage m = wa::WAMessage::fromProto(info);
  return wacore::makeRow(m, chat, participant.empty() ? chat : participant);
}

// A request read as the C API reads it (JsonIn keeps no copy of its text).
struct In {
  explicit In(std::string t) : text(std::move(t)), in(text.c_str()) {}
  operator const wacore::JsonIn&() const { return in; }
  std::string text;
  wacore::JsonIn in;
};

std::string msgJson(wacore::Client& c, const std::string& chat, const std::string& id) {
  return c.store().messageJson(chat, id);
}

// A usync query that asks about `jid` (a device lookup for it).
bool asksAbout(const BinaryNode& n, const std::string& jid) {
  if (n.tag != "iq" || binary::attrOr(n, "xmlns") != "usync") return false;
  const BinaryNode* usync = binary::getChild(n, "usync");
  const BinaryNode* list = usync ? binary::getChild(*usync, "list") : nullptr;
  if (!list) return false;
  for (const BinaryNode* u : binary::getChildren(*list, "user"))
    if (binary::attrOr(*u, "jid") == jid) return true;
  return false;
}

// Read receipts: "read", or "read-self" when the privacy settings (none here)
// do not say "all".
bool isReadReceipt(const BinaryNode& n) {
  const std::string t = binary::attrOr(n, "type");
  return n.tag == "receipt" && (t == "read" || t == "read-self");
}

std::set<std::string> receiptIds(const BinaryNode& receipt) {
  std::set<std::string> ids{binary::attrOr(receipt, "id")};
  if (const BinaryNode* list = binary::getChild(receipt, "list"))
    for (const BinaryNode* item : binary::getChildren(*list, "item")) ids.insert(binary::attrOr(*item, "id"));
  return ids;
}

std::string mediaRequest(const std::string& chat, const std::string& kindName, const fs::path& file,
                         const std::string& fileName = {}) {
  wacore::Json j;
  j.obj().kv("chat", chat).kv("kind", kindName).kv("path", wacore::pathToUtf8(file)).opt("fileName", fileName).end();
  return j.take();
}

std::string stickerRequest(const std::string& chat, const fs::path& file) {
  wacore::Json j;
  j.obj().kv("chat", chat).kv("path", wacore::pathToUtf8(file)).end();
  return j.take();
}

// Serves one body slowly (8 KiB every 20 ms): a download a cancel can catch.
class SlowServer {
 public:
  explicit SlowServer(std::string body) : body_(std::move(body)) {}
  std::string url(const std::string& path) const { return "http://127.0.0.1:" + std::to_string(server_.port()) + path; }

 private:
  void handle(int fd) {
    nettest::Conn c(fd);
    if (c.readHead().empty()) return;
    if (!c.writeAll("HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: " +
                    std::to_string(body_.size()) + "\r\nConnection: close\r\n\r\n"))
      return;
    for (size_t at = 0; at < body_.size(); at += 8192) {
      const size_t n = std::min<size_t>(8192, body_.size() - at);
      if (!c.writeAll(reinterpret_cast<const uint8_t*>(body_.data() + at), n)) return;
      std::this_thread::sleep_for(20ms);
    }
  }
  std::string body_;
  nettest::TcpServer server_{[this](int fd) { handle(fd); }};
};

}  // namespace

// ==================================================================== Outbox

// Sent offline: a pending row at once (status 1, the clock), told to the
// app; at the open it goes - once, with that id - and stays one row.
TEST(Outbox, ATextSentOfflineGoesOutOnceAtTheOpen) {
  Rig rig;
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  Doc sent(c.sendText(In(R"({"chat":")" + kPeer + R"(","text":"привет"})")));
  const std::string id = str(sent.root(), "id");
  ASSERT_FALSE(id.empty());
  EXPECT_EQ(num(sent.root(), "status"), 1);
  EXPECT_LT(std::llabs(num(sent.root(), "ts") - wacore::nowSeconds()), 5);
  ASSERT_GE(w.find([&](const Event& e) { return e.type == "message" && e.id == id; }, 0, 5s), 0);

  c.start();
  ASSERT_GE(w.state("open"), 0);
  auto stanza = rig.message(id);
  ASSERT_TRUE(stanza);
  EXPECT_EQ(rig.peer.open(*stanza, kPeer, kMe).extendedtextmessage().text(), "привет");
  ASSERT_TRUE(waitUntil([&] {
    const auto row = c.store().outboxRow(kPeer, id);
    return row && row->state == wacore::Store::OutboxSent;
  }));
  std::this_thread::sleep_for(500ms);
  EXPECT_EQ(rig.messages(id), 1);
  Doc chat(c.store().chatsJson(false, 0, 10, ""));
  EXPECT_EQ(yyjson_arr_size(chat.root()), 1u);  // one chat, one row
  Doc m(msgJson(c, kPeer, id));
  EXPECT_EQ(str(m.root(), "text"), "привет");
  c.stop();
}

// Connected, the row carries the server's clock (a week ahead of this
// device here): the message, its echo and the row agree.
TEST(Outbox, OurSendsCarryTheServersClock) {
  Rig rig;
  const int64_t serverNow = wacore::nowSeconds() + 7 * 86400;
  rig.server.successTime = std::to_string(serverNow);
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  // The login's <success t=...> taken (its handler runs beside the open).
  ASSERT_GE(w.find([](const Event& e) { return e.type == "log" && e.text.find("server clock offset") != std::string::npos; }),
            0);
  Doc sent(c.sendText(In(R"({"chat":")" + kPeer + R"(","text":"later"})")));
  const std::string id = str(sent.root(), "id");
  EXPECT_GE(num(sent.root(), "ts"), serverNow - 5);
  ASSERT_TRUE(rig.message(id));
  ASSERT_TRUE(waitUntil([&] {
    Doc m(msgJson(c, kPeer, id));
    return num(m.root(), "status") >= 1 && c.store().messageProto(kPeer, id).has_value();
  }));
  proto::WebMessageInfo info;
  ASSERT_TRUE(info.ParseFromString(*c.store().messageProto(kPeer, id)));
  EXPECT_GE(static_cast<int64_t>(info.messagetimestamp()), serverNow - 5);
  Doc m(msgJson(c, kPeer, id));
  EXPECT_GE(num(m.root(), "ts"), serverNow - 5);
  c.stop();
}

// The connection drops in the middle of the send (the device lookup): it
// stays queued and goes once the next connection opens - one message.
TEST(Outbox, ASendThatLostItsConnectionGoesOnceAtTheNextOpen) {
  Rig rig;
  std::atomic<int> lookups{0};
  rig.server.closeHook = [&](const BinaryNode& n) { return asksAbout(n, kPeer) && ++lookups == 1; };
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  const size_t m = w.mark();
  Doc sent(c.sendText(In(R"({"chat":")" + kPeer + R"(","text":"once"})")));
  const std::string id = str(sent.root(), "id");
  ASSERT_GE(w.state("open", m + 1), 0);  // the connection dropped and came back
  ASSERT_TRUE(rig.message(id));
  ASSERT_TRUE(waitUntil([&] {
    const auto row = c.store().outboxRow(kPeer, id);
    return row && row->state == wacore::Store::OutboxSent;
  }));
  std::this_thread::sleep_for(500ms);
  EXPECT_EQ(rig.messages(id), 1);
  Doc row(msgJson(c, kPeer, id));
  EXPECT_NE(num(row.root(), "status"), 0);
  c.stop();
}

// Refused while connected (here the device lookup answers an error): failed,
// with the code; wa_resend sends it again, the same id.
TEST(Outbox, AFailureWhileConnectedIsFailedAndCanBeResent) {
  Rig rig;
  std::atomic<bool> refuse{true};
  rig.extra = [&](const BinaryNode& n) -> std::optional<std::vector<BinaryNode>> {
    if (refuse && asksAbout(n, kPeer))
      return std::vector<BinaryNode>{binary::node("error", {{"code", "406"}, {"text", "not-acceptable"}})};
    return std::nullopt;
  };
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  Doc sent(c.sendText(In(R"({"chat":")" + kPeer + R"(","text":"again"})")));
  const std::string id = str(sent.root(), "id");
  ASSERT_TRUE(waitUntil([&] {
    Doc m(msgJson(c, kPeer, id));
    return num(m.root(), "status") == 0;
  }));
  {
    Doc m(msgJson(c, kPeer, id));
    EXPECT_EQ(str(m.root(), "sendError"), "406");
    EXPECT_EQ(c.store().outboxRow(kPeer, id)->state, wacore::Store::OutboxFailed);
  }
  EXPECT_EQ(rig.messages(id), 0);
  refuse = false;
  c.resend(kPeer, id);
  ASSERT_TRUE(rig.message(id));
  ASSERT_TRUE(waitUntil([&] { return c.store().outboxRow(kPeer, id)->state == wacore::Store::OutboxSent; }));
  Doc m(msgJson(c, kPeer, id));
  EXPECT_EQ(num(m.root(), "status"), 1);
  EXPECT_EQ(str(m.root(), "sendError"), "");
  EXPECT_THROW(c.resend(kPeer, id), std::runtime_error);  // not failed
  c.stop();
}

// A file: the bubble at once with the local file, then the upload with
// progress (done rising, the last one whole) and the message.
TEST(Outbox, AFileShowsAtOnceAndUploadsWithProgress) {
  Rig rig;
  const fs::path file = rig.dir / "report.pdf";
  const Bytes body = patterned(300'000, 3);
  writeFile(file, std::string(body.begin(), body.end()));
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  const std::string path = wacore::pathToUtf8(file);
  Doc sent(c.sendMedia(wacore::JsonIn(mediaRequest(kPeer, "document", file, "report.pdf").c_str())));
  const std::string id = str(sent.root(), "id");
  EXPECT_EQ(num(sent.root(), "status"), 1);
  EXPECT_EQ(str(get(sent.root(), "media"), "path"), path);
  EXPECT_EQ(num(get(sent.root(), "media"), "size"), 300'000);
  auto stanza = rig.message(id);
  ASSERT_TRUE(stanza);
  const proto::Message got = rig.peer.open(*stanza, kPeer, kMe);
  EXPECT_EQ(got.documentmessage().filename(), "report.pdf");
  EXPECT_EQ(got.documentmessage().mimetype(), "application/pdf");
  ASSERT_TRUE(waitUntil([&] { return c.store().outboxRow(kPeer, id)->state == wacore::Store::OutboxSent; }));
  const auto progress = w.all("progress");
  ASSERT_GE(progress.size(), 2u);
  int64_t last = -1;
  for (const Event& e : progress) {
    EXPECT_EQ(e.chat, kPeer);
    EXPECT_EQ(e.id, id);
    EXPECT_GT(e.done, last);
    last = e.done;
  }
  EXPECT_EQ(progress.back().done, progress.back().total);
  EXPECT_GT(progress.back().total, 300'000);  // the encrypted file
  EXPECT_EQ(c.store().mediaPath(kPeer, id), path);  // the echo leaves the local file
  c.stop();
}

// Cancelled while it waits for a connection: failed ("cancelled") at once,
// and it never goes; a file deleted meanwhile fails ("file").
TEST(Outbox, ACancelledOrVanishedFileNeverGoes) {
  Rig rig;
  const fs::path a = rig.dir / "a.jpg", b = rig.dir / "b.jpg";
  writeFile(a, "jpeg a");
  writeFile(b, "jpeg b");
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  auto send = [&](const fs::path& f) {
    Doc sent(c.sendMedia(wacore::JsonIn(mediaRequest(kPeer, "image", f).c_str())));
    return str(sent.root(), "id");
  };
  const std::string cancelled = send(a);
  const std::string vanished = send(b);
  EXPECT_TRUE(c.cancelTransfer(kPeer, cancelled));
  EXPECT_FALSE(c.cancelTransfer(kPeer, "nothing"));
  {
    Doc m(msgJson(c, kPeer, cancelled));
    EXPECT_EQ(num(m.root(), "status"), 0);
    EXPECT_EQ(str(m.root(), "sendError"), "cancelled");
  }
  fs::remove(b);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  ASSERT_TRUE(waitUntil([&] {
    Doc m(msgJson(c, kPeer, vanished));
    return num(m.root(), "status") == 0;
  }));
  Doc m(msgJson(c, kPeer, vanished));
  EXPECT_EQ(str(m.root(), "sendError"), "file");
  std::this_thread::sleep_for(500ms);
  EXPECT_EQ(rig.messages(cancelled), 0);
  EXPECT_EQ(rig.messages(vanished), 0);
  {
    std::lock_guard<std::mutex> lk(rig.media.mtx);
    EXPECT_EQ(rig.media.uploads, 0);
  }
  c.stop();
}

// ================================================================== Receipts

// Read while offline: no count at once; the receipts go at the open, to the
// LID the message came from, with its id - and are owed no more.
TEST(Receipts, ReadOfflineGoOutAtTheOpenWithTheKeyTheyCameWith) {
  Rig rig;
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.store().putMessage(incoming(kPeer, "IN1", 1700000000, kPeerLid), true);
  c.store().putMessage(incoming(kPeer, "IN2", 1700000001, kPeerLid), true);
  ASSERT_EQ(c.store().unreadCount(kPeer), 2);
  c.markRead(kPeer);  // offline: no error
  EXPECT_EQ(c.store().unreadCount(kPeer), 0);
  EXPECT_EQ(c.store().owedReceipts(kPeer, 10).size(), 2u);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  auto receipt = rig.server.waitForNode(isReadReceipt);
  ASSERT_TRUE(receipt);
  EXPECT_EQ(binary::attrOr(*receipt, "to"), kPeerLid);
  EXPECT_EQ(receiptIds(*receipt), (std::set<std::string>{"IN1", "IN2"}));
  ASSERT_TRUE(waitUntil([&] { return c.store().owedReceipts(kPeer, 10).empty(); }));
  EXPECT_TRUE(c.store().owedChats().empty());
  c.stop();
}

// A count the phone's history gave (no message marked): the newest incoming
// messages get their receipts.
TEST(Receipts, ACountFromHistoryGetsItsReceipts) {
  Rig rig;
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  for (int i = 1; i <= 3; ++i) c.store().putMessage(incoming(kPeer, "H" + std::to_string(i), 1700000000 + i, kPeer), false);
  wacore::ChatPatch p;
  p.jid = kPeer;
  p.unread = 2;
  c.store().upsertChat(p);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  c.markRead(kPeer);
  auto receipt = rig.server.waitForNode(isReadReceipt);
  ASSERT_TRUE(receipt);
  EXPECT_EQ(receiptIds(*receipt), (std::set<std::string>{"H2", "H3"}));
  c.stop();
}

// ====================================================================== Keys

// A reaction names the message by the key it came with: sent to the LID the
// message came from, its key the stored one (not the number the store keys
// the chat by).
TEST(Keys, AReactionGoesToTheKeyTheMessageCameWith) {
  Rig rig;
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.store().putMessage(incoming(kPeer, "LID1", 1700000000, kPeerLid), false);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  c.sendReaction(In(R"({"chat":")" + kPeer + R"(","id":"LID1","fromMe":false,"emoji":"+"})"));
  auto stanza = rig.server.waitForNode([](const BinaryNode& n) {
    return n.tag == "message" && binary::attrOr(n, "type") == "reaction";
  });
  ASSERT_TRUE(stanza);
  EXPECT_EQ(binary::attrOr(*stanza, "to"), kPeerLid);
  const proto::Message got = rig.peer.open(*stanza, kPeerLid, kMe);
  ASSERT_TRUE(got.has_reactionmessage());
  EXPECT_EQ(got.reactionmessage().key().remotejid(), kPeerLid);
  EXPECT_EQ(got.reactionmessage().key().id(), "LID1");
  EXPECT_EQ(got.reactionmessage().text(), "+");
  c.stop();
}

// "Delete for me" reaches our other devices with deleteMedia (Sup, and
// WhatsApp's own): read back from the app-state patch the server got.
TEST(Keys, DeleteForMeTellsOurDevicesToDropTheMedia) {
  const std::string keyId = wa::base64Encode(Bytes{0, 0, 0, 0, 0, 7});
  const Bytes keyData = patterned(32, 5);
  Rig rig(keyId, keyData);
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.store().putMessage(incoming(kPeer, "GONE1", 1700000000, kPeerLid), false);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  c.deleteMessage(In(R"({"chat":")" + kPeer + R"(","id":"GONE1","fromMe":false,"ts":1700000000})"));
  EXPECT_EQ(c.store().messageJson(kPeer, "GONE1"), "null");
  auto iq = rig.server.waitForNode([](const BinaryNode& n) {
    if (n.tag != "iq" || binary::attrOr(n, "xmlns") != "w:sync:app:state") return false;
    const BinaryNode* sync = binary::getChild(n, "sync");
    const BinaryNode* coll = sync ? binary::getChild(*sync, "collection") : nullptr;
    return coll && binary::getChild(*coll, "patch");
  });
  ASSERT_TRUE(iq);
  const BinaryNode* coll = binary::getChild(*binary::getChild(*iq, "sync"), "collection");
  const Bytes& patchBytes = std::get<Bytes>(binary::getChild(*coll, "patch")->content);
  proto::SyncdPatch patch;
  ASSERT_TRUE(patch.ParseFromArray(patchBytes.data(), static_cast<int>(patchBytes.size())));
  const wa::utils::AppStateKeyFetcher getKey = [&](const std::string& id) -> std::optional<proto::Message_AppStateSyncKeyData> {
    if (id != keyId) return std::nullopt;
    proto::Message_AppStateSyncKeyData d;
    d.set_keydata(std::string(keyData.begin(), keyData.end()));
    return d;
  };
  std::vector<wa::utils::ChatMutation> mutations;
  (void)wa::utils::decodeSyncdPatch(patch, binary::attrOr(*coll, "name"), wa::utils::LTHashState{}, getKey,
                                    [&](const wa::utils::ChatMutation& m) { mutations.push_back(m); }, false);
  ASSERT_EQ(mutations.size(), 1u);
  const proto::SyncActionValue& v = mutations[0].syncAction.value();
  ASSERT_TRUE(v.has_deletemessageformeaction());
  EXPECT_TRUE(v.deletemessageformeaction().deletemedia());
  // The index names the message as it came: the LID chat.
  ASSERT_GE(mutations[0].index.size(), 3u);
  EXPECT_EQ(mutations[0].index[0], "deleteMessageForMe");
  EXPECT_EQ(mutations[0].index[1], kPeerLid);
  EXPECT_EQ(mutations[0].index[2], "GONE1");
  c.stop();
}

// ================================================================== Prefetch

// An automatic download never asks the phone: an expired link (by the
// server's clock) fails at once without even a request to the CDN; a link
// gone from it fails without a re-upload request - one the person asked
// for still asks the phone.
TEST(Prefetch, AnAutomaticDownloadNeverAsksThePhone) {
  Rig rig;
  const int64_t now = wacore::nowSeconds();
  std::atomic<int> retryRequests{0};
  rig.server.stanzaHook = [&](const BinaryNode& n) -> std::optional<BinaryNode> {
    if (n.tag != "receipt" || binary::attrOr(n, "type") != "server-error") return std::nullopt;
    ++retryRequests;
    return BinaryNode{"notification",
                      {{"from", "@s.whatsapp.net"}, {"type", "mediaretry"}, {"id", binary::attrOr(n, "id")},
                       {"t", std::to_string(now)}},
                      std::vector<BinaryNode>{binary::node("rmr", {{"jid", kPeer}, {"from_me", "false"}}),
                                              binary::node("error", {{"code", "2"}})}};
  };
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  auto photo = [&](const std::string& id, const std::string& directPath) {
    proto::WebMessageInfo info;
    info.mutable_key()->set_remotejid(kPeer);
    info.mutable_key()->set_id(id);
    info.set_messagetimestamp(1700000000);
    auto* img = info.mutable_message()->mutable_imagemessage();
    img->set_directpath(directPath);
    img->set_url("http://" + rig.media.host() + directPath);
    img->set_mediakey(std::string(32, 'k'));
    img->set_filelength(1000);
    img->set_mimetype("image/jpeg");
    c.store().putMessage(wacore::makeRow(wa::WAMessage::fromProto(info), kPeer, kPeer), false);
  };
  photo("EXPIRED", "/v/t62.7118-24/old.enc?ccb=11-4&oe=" + hex(now - 3600));
  photo("GONE", "/v/t62.7118-24/gone.enc?ccb=11-4");
  try {
    c.downloadMedia(kPeer, "EXPIRED", wacore::Client::kNoReupload);
    ADD_FAILURE() << "an expired link downloaded";
  } catch (const wa::WaError& e) {
    EXPECT_EQ(e.statusCode, 410) << e.what();
  }
  {
    std::lock_guard<std::mutex> lk(rig.media.mtx);
    EXPECT_EQ(rig.media.gets, 0);
  }
  try {
    c.downloadMedia(kPeer, "GONE", wacore::Client::kNoReupload);
    ADD_FAILURE() << "a link gone from the CDN downloaded";
  } catch (const wa::WaError& e) {
    EXPECT_EQ(e.statusCode, 404) << e.what();
  }
  EXPECT_EQ(retryRequests, 0);
  // Asked for: the phone is asked (its answer here: no such media).
  EXPECT_ANY_THROW(c.downloadMedia(kPeer, "GONE"));
  EXPECT_EQ(retryRequests, 1);
  c.stop();
}

// ================================================================= Transfers

// A download reports its progress (bytes off the network, rising, the last
// one whole); a cancel from the person stops it (499) and says "stopped".
TEST(Transfers, DownloadProgressAndCancel) {
  Rig rig;
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  const Bytes plain = patterned(400'000, 9);
  const wa::utils::EncryptedMedia enc = wa::utils::encryptMedia(plain, "document");
  const std::string path = "/v/t62.7119-24/doc.enc";
  {
    std::lock_guard<std::mutex> lk(rig.media.mtx);
    rig.media.blobs[path] = std::string(enc.encrypted.begin(), enc.encrypted.end());
  }
  auto doc = [&](const std::string& id) {
    proto::WebMessageInfo info;
    info.mutable_key()->set_remotejid(kPeer);
    info.mutable_key()->set_id(id);
    info.set_messagetimestamp(1700000000);
    auto* d = info.mutable_message()->mutable_documentmessage();
    d->set_url("http://" + rig.media.host() + path);
    d->set_directpath(path);
    d->set_mediakey(std::string(enc.mediaKey.begin(), enc.mediaKey.end()));
    d->set_fileencsha256(std::string(enc.fileEncSha256.begin(), enc.fileEncSha256.end()));
    d->set_filesha256(std::string(enc.fileSha256.begin(), enc.fileSha256.end()));
    d->set_filelength(plain.size());
    d->set_mimetype("application/pdf");
    d->set_filename("doc.pdf");
    c.store().putMessage(wacore::makeRow(wa::WAMessage::fromProto(info), kPeer, kPeer), false);
  };
  doc("DOC1");
  size_t m = w.mark();
  const fs::path file = wacore::pathFromUtf8(c.downloadMedia(kPeer, "DOC1"));
  EXPECT_EQ(fs::file_size(file), plain.size());
  auto progress = w.all("progress", m);
  ASSERT_FALSE(progress.empty());
  for (const Event& e : progress) EXPECT_EQ(e.id, "DOC1");
  EXPECT_EQ(progress.back().done, static_cast<int64_t>(plain.size()));
  EXPECT_EQ(progress.back().total, static_cast<int64_t>(plain.size()));

  // Cancelled at its first report (a slow CDN: the cancel catches it):
  // stopped, the error is 499, "stopped" said, no file.
  SlowServer slow(std::string(enc.encrypted.begin(), enc.encrypted.end()));
  {
    proto::WebMessageInfo info;
    info.mutable_key()->set_remotejid(kPeer);
    info.mutable_key()->set_id("DOC2");
    info.set_messagetimestamp(1700000000);
    auto* d = info.mutable_message()->mutable_documentmessage();
    d->set_url(slow.url(path));
    d->set_mediakey(std::string(enc.mediaKey.begin(), enc.mediaKey.end()));
    d->set_fileencsha256(std::string(enc.fileEncSha256.begin(), enc.fileEncSha256.end()));
    d->set_filesha256(std::string(enc.fileSha256.begin(), enc.fileSha256.end()));
    d->set_filelength(plain.size());
    d->set_mimetype("application/pdf");
    c.store().putMessage(wacore::makeRow(wa::WAMessage::fromProto(info), kPeer, kPeer), false);
  }
  m = w.mark();
  std::atomic<bool> cancelled{false};
  std::thread canceller([&] {
    if (w.find([](const Event& e) { return e.type == "progress" && e.id == "DOC2"; }, m, 10s) >= 0)
      cancelled = c.cancelTransfer(kPeer, "DOC2");
  });
  int status = 0;
  try {
    c.downloadMedia(kPeer, "DOC2");
  } catch (const wa::WaError& e) {
    status = e.statusCode;
  }
  canceller.join();
  EXPECT_TRUE(cancelled);
  EXPECT_EQ(status, 499);
  EXPECT_GE(w.find([](const Event& e) { return e.type == "progress" && e.id == "DOC2" && e.done == -1; }, m, 5s), 0);
  EXPECT_EQ(c.store().mediaPath(kPeer, "DOC2"), "");
  c.stop();
}

// =================================================================== Profile

// A picture server scripted per request: n > 0 sends the head and only n
// body bytes before closing; 0 the whole picture.
class PictureServer {
 public:
  explicit PictureServer(std::string body) : body_(std::move(body)) {}
  void script(std::vector<long> s) {
    std::lock_guard<std::mutex> lk(m_);
    script_ = std::move(s);
  }
  int requests() {
    std::lock_guard<std::mutex> lk(m_);
    return requests_;
  }
  std::string url() const { return "http://127.0.0.1:" + std::to_string(server_.port()) + "/pic.jpg"; }

 private:
  void handle(int fd) {
    nettest::Conn c(fd);
    if (c.readHead().empty()) return;
    long mode = 0;
    {
      std::lock_guard<std::mutex> lk(m_);
      const size_t i = static_cast<size_t>(requests_++);
      if (!script_.empty()) mode = script_[std::min(i, script_.size() - 1)];
    }
    c.writeAll("HTTP/1.1 200 OK\r\nContent-Type: image/jpeg\r\nContent-Length: " + std::to_string(body_.size()) +
               "\r\nConnection: close\r\n\r\n");
    c.writeAll(reinterpret_cast<const uint8_t*>(body_.data()), mode > 0 ? static_cast<size_t>(mode) : body_.size());
  }
  std::mutex m_;
  std::string body_;
  std::vector<long> script_;
  int requests_ = 0;
  nettest::TcpServer server_{[this](int fd) { handle(fd); }};
};

// A picture whose body broke off is not kept (it was, for 24 h, half gray):
// the next request fetches it whole. The kept one is there at once, without
// asking.
TEST(Profile, APictureCutShortIsNotKept) {
  Rig rig;
  PictureServer pics(std::string(5000, 'j'));
  pics.script({1200, 0});
  std::atomic<int> queries{0};
  rig.extra = [&](const BinaryNode& n) -> std::optional<std::vector<BinaryNode>> {
    if (binary::attrOr(n, "xmlns") != "w:profile:picture") return std::nullopt;
    ++queries;
    return std::vector<BinaryNode>{binary::node("picture", {{"url", pics.url()}, {"id", "1"}})};
  };
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  const fs::path kept = rig.dir / "avatars" / (wacore::safeFileName(kPeer) + ".jpg");
  EXPECT_ANY_THROW(c.profilePicture(kPeer, false));
  EXPECT_FALSE(fs::exists(kept));
  EXPECT_FALSE(fs::exists(fs::path(kept) += ".part"));
  EXPECT_EQ(c.profilePicture(kPeer, wacore::Client::kPicCached), "");  // nothing kept
  const std::string path = c.profilePicture(kPeer, false);
  EXPECT_EQ(fs::file_size(wacore::pathFromUtf8(path)), 5000u);
  EXPECT_EQ(pics.requests(), 2);
  const int asked = queries;
  EXPECT_EQ(c.profilePicture(kPeer, wacore::Client::kPicCached), path);
  EXPECT_EQ(queries, asked);
  c.stop();
}

// A picture query nobody answers waits 10 s, not 60: the kept picture (a
// day old here) stays the face; with none kept, the error.
TEST(Profile, AnUnansweredQueryKeepsTheOldFace) {
  Rig rig;
  rig.server.ignoreHook = [](const BinaryNode& n) {
    return n.tag == "iq" && binary::attrOr(n, "xmlns") == "w:profile:picture";
  };
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  fs::create_directories(rig.dir / "avatars");
  const fs::path kept = rig.dir / "avatars" / (wacore::safeFileName(kPeer) + ".jpg");
  writeFile(kept, "old face");
  fs::last_write_time(kept, fs::file_time_type::clock::now() - 48h);
  const auto start = std::chrono::steady_clock::now();
  EXPECT_EQ(c.profilePicture(kPeer, false), wacore::pathToUtf8(kept));
  const auto took = std::chrono::steady_clock::now() - start;
  EXPECT_GE(took, 9s);
  EXPECT_LT(took, 20s);
  c.stop();
}

// A person's about, from WhatsApp (usync status), with when it was set -
// kept on the contact card.
TEST(Profile, TheAboutFromWhatsApp) {
  Rig rig;
  rig.extra = [](const BinaryNode& n) -> std::optional<std::vector<BinaryNode>> {
    const BinaryNode* usync = binary::getChild(n, "usync");
    const BinaryNode* query = usync ? binary::getChild(*usync, "query") : nullptr;
    if (binary::attrOr(n, "xmlns") != "usync" || !query || !binary::getChild(*query, "status")) return std::nullopt;
    const std::string about = "Занят";
    BinaryNode status{"status", {{"t", "1700000123"}}, Bytes(about.begin(), about.end())};
    BinaryNode user{"user", {{"jid", kPeer}}, std::vector<BinaryNode>{status}};
    return std::vector<BinaryNode>{
        binary::node("usync", {}, std::vector<BinaryNode>{binary::node("list", {}, std::vector<BinaryNode>{user})})};
  };
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  Doc about(c.about(kPeer));
  EXPECT_EQ(str(about.root(), "about"), "Занят");
  EXPECT_EQ(num(about.root(), "setAt"), 1700000123);
  Doc card(c.contact(kPeer));
  EXPECT_EQ(str(card.root(), "status"), "Занят");
  c.stop();
}

// ================================================================== Presence

TEST(Presence, AGroupsMembersOnline) {
  Rig rig;
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  rig.server.deliver(BinaryNode{
      "presence", {{"from", kGroup}, {"participant", kPeer}, {"type", "available"}, {"count", "3"}}, std::monostate{}});
  const int i = w.find([](const Event& e) { return e.type == "presence"; });
  ASSERT_GE(i, 0);
  EXPECT_EQ(w.at(i).chat, kGroup);
  EXPECT_EQ(w.at(i).online, 3);
  c.stop();
}

// ===================================================================== Probe

// After a resume (networkUp) an open connection is pinged: a dead one (its
// pings unanswered) ends within ~10 s and the next one opens; an answered
// probe changes nothing.
TEST(Probe, AResumeOnADeadConnectionReconnects) {
  Rig rig;
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  size_t m = w.mark();
  c.networkUp();  // the server answers
  std::this_thread::sleep_for(1500ms);
  EXPECT_EQ(w.all("state", m).size(), 0u);
  rig.server.ignoreHook = [](const BinaryNode& n) { return n.tag == "iq" && binary::getChild(n, "ping"); };
  m = w.mark();
  const auto start = std::chrono::steady_clock::now();
  c.networkUp();
  ASSERT_GE(w.state("open", m, 25s), 0);
  EXPECT_LT(std::chrono::steady_clock::now() - start, 20s);
  EXPECT_EQ(rig.server.connections, 2);
  c.stop();
}

// ================================================================== Stickers

// A favorite from the phone: kept, its file fetched (stickers\fav-<key>.webp),
// listed first; taken back, the file goes too.
TEST(Stickers, AFavoriteIsKeptFetchedAndTakenBack) {
  Rig rig;
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  // A still WebP (VP8L, 64x32) as the phone would have it.
  std::string webp("RIFF\x15\0\0\0WEBPVP8L\x05\0\0\0\x2f", 21);
  const uint32_t bits = (64 - 1) | ((32 - 1) << 14);
  for (int i = 0; i < 4; ++i) webp += static_cast<char>((bits >> (8 * i)) & 0xff);
  const wa::utils::EncryptedMedia enc = wa::utils::encryptMedia(Bytes(webp.begin(), webp.end()), "sticker");
  const std::string path = "/v/t62.15575-24/fav.enc";
  {
    std::lock_guard<std::mutex> lk(rig.media.mtx);
    rig.media.blobs[path] = std::string(enc.encrypted.begin(), enc.encrypted.end());
  }
  wa::StickerActionUpdate u;
  u.index = {"favoriteSticker", "FAV1"};
  proto::SyncActionValue_StickerAction a;
  a.set_directpath(path);
  a.set_url("http://" + rig.media.host() + path);
  a.set_mediakey(std::string(enc.mediaKey.begin(), enc.mediaKey.end()));
  a.set_fileencsha256(std::string(enc.fileEncSha256.begin(), enc.fileEncSha256.end()));
  a.set_mimetype("image/webp");
  a.set_width(64);
  a.set_height(32);
  a.set_filelength(webp.size());
  a.set_isfavorite(true);
  u.action = a;
  ActionsTestAccess::onSticker(c, u);
  const fs::path file = rig.dir / "stickers" / "fav-FAV1.webp";
  ASSERT_TRUE(waitUntil([&] { return fs::exists(file); }, 10s));
  ASSERT_TRUE(waitUntil([&] { return c.stickers(10) != "[]"; }, 10s));
  {
    Doc list(c.stickers(10));
    yyjson_val* first = yyjson_arr_get(list.root(), 0);
    EXPECT_EQ(str(first, "key"), "FAV1");
    EXPECT_EQ(str(first, "path"), wacore::pathToUtf8(file));
    EXPECT_TRUE(yyjson_is_true(get(first, "favorite")));
  }
  EXPECT_GE(w.find([](const Event& e) { return e.type == "stickers"; }, 0, 5s), 0);
  std::ifstream in(file, std::ios::binary);
  EXPECT_EQ(std::string(std::istreambuf_iterator<char>(in), {}), webp);
  in.close();

  u.removed = true;  // unfavorited on the phone: a REMOVE, still carrying the sticker
  ActionsTestAccess::onSticker(c, u);
  EXPECT_FALSE(fs::exists(file));
  EXPECT_EQ(c.stickers(10), "[]");

  // Sent as ours: copied, sent as an (unanimated) sticker.
  ActionsTestAccess::onSticker(c, wa::StickerActionUpdate{u.index, a, false});
  ASSERT_TRUE(waitUntil([&] { return fs::exists(file); }, 10s));
  Doc sent(c.sendSticker(wacore::JsonIn(stickerRequest(kPeer, file).c_str())));
  const std::string id = str(sent.root(), "id");
  EXPECT_EQ(str(sent.root(), "kind"), "sticker");
  EXPECT_EQ(num(get(sent.root(), "media"), "width"), 64);
  auto stanza = rig.message(id);
  ASSERT_TRUE(stanza);
  const proto::Message got = rig.peer.open(*stanza, kPeer, kMe);
  ASSERT_TRUE(got.has_stickermessage());
  EXPECT_FALSE(got.stickermessage().isanimated());
  // A Lottie archive is not a sticker of ours to send.
  writeFile(rig.dir / "lottie.was", "PK\x03\x04 zip");
  EXPECT_ANY_THROW(c.sendSticker(wacore::JsonIn(stickerRequest(kPeer, rig.dir / "lottie.was").c_str())));
  c.stop();
}

// The favorites that went by before they were kept: read once from the app
// state's snapshots - only the sticker actions. A "delete chat" and an
// "archive" in the same collection change nothing (resyncAppState would have
// applied them again), and the app state's own version stays.
TEST(Stickers, TheSnapshotsAreReadOnceForTheFavoritesOnly) {
  const std::string keyId = wa::base64Encode(Bytes{0, 0, 0, 0, 0, 9});
  const Bytes keyData = patterned(32, 11);
  Rig rig(keyId, keyData);  // the phone shared its app-state key earlier
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.store().putMessage(incoming(kPeer, "NEW", 1700000000, kPeer), false);  // a chat with a message since
  const wa::utils::AppStateKeyFetcher getKey = [&](const std::string& id) -> std::optional<proto::Message_AppStateSyncKeyData> {
    if (id != keyId) return std::nullopt;
    proto::Message_AppStateSyncKeyData d;
    d.set_keydata(std::string(keyData.begin(), keyData.end()));
    return d;
  };
  wa::utils::LTHashState state;
  std::vector<BinaryNode> patchNodes;
  auto add = [&](wa::utils::WAPatchCreate p) {
    p.type = "regular_low";
    auto enc = wa::utils::encodeSyncdPatch(p, keyId, state, getKey);
    enc.patch.mutable_version()->set_version(enc.state.version);
    state = enc.state;
    const std::string bytes = enc.patch.SerializeAsString();
    patchNodes.push_back(binary::node("patch", {}, Bytes(bytes.begin(), bytes.end())));
  };
  auto favorite = [&](const std::string& key, proto::SyncdMutation_SyncdOperation op) {
    wa::utils::WAPatchCreate p;
    p.index = {"favoriteSticker", key};
    p.apiVersion = 7;
    p.operation = op;
    p.syncAction.set_timestamp(1700000000000);
    auto* s = p.syncAction.mutable_stickeraction();
    s->set_directpath("/v/" + key);
    s->set_url("http://" + rig.media.host() + "/v/" + key);  // not on the CDN: its fetch fails here
    s->set_mediakey(std::string(32, 'k'));
    s->set_isfavorite(true);
    add(p);
  };
  favorite("AAA", proto::SyncdMutation_SyncdOperation_SET);
  favorite("BBB", proto::SyncdMutation_SyncdOperation_SET);
  favorite("AAA", proto::SyncdMutation_SyncdOperation_REMOVE);
  {
    wa::utils::WAPatchCreate del;
    del.index = {"deleteChat", kPeer, "1"};
    del.apiVersion = 6;
    del.syncAction.set_timestamp(1690000000000);
    del.syncAction.mutable_deletechataction();
    add(del);
    wa::utils::WAPatchCreate arch;
    arch.index = {"archive", kPeer};
    arch.apiVersion = 3;
    arch.syncAction.set_timestamp(1690000000000);
    arch.syncAction.mutable_archivechataction()->set_archived(true);
    add(arch);
  }
  std::atomic<int> reads{0};
  rig.extra = [&](const BinaryNode& n) -> std::optional<std::vector<BinaryNode>> {
    const BinaryNode* sync = binary::getChild(n, "sync");
    if (binary::attrOr(n, "xmlns") != "w:sync:app:state" || !sync) return std::nullopt;
    ++reads;
    std::vector<BinaryNode> colls;
    for (const BinaryNode* coll : binary::getChildren(*sync, "collection")) {
      const std::string name = binary::attrOr(*coll, "name");
      if (name == "regular_low")
        colls.push_back(BinaryNode{"collection", {{"name", name}, {"version", "0"}},
                                   std::vector<BinaryNode>{binary::node("patches", {}, patchNodes)}});
      else
        colls.push_back(binary::node("collection", {{"name", name}, {"version", "0"}}));
    }
    return std::vector<BinaryNode>{binary::node("sync", {}, std::move(colls))};
  };
  c.start();
  ASSERT_GE(w.state("open"), 0);
  // At the open (afterOpenActions), once per store.
  ASSERT_TRUE(waitUntil([&] { return c.store().kvGet("stickers.synced") == "1"; }, 15s));
  EXPECT_EQ(reads, 1);
  auto s = ActionsTestAccess::socket(c);
  ASSERT_TRUE(s);
  ActionsTestAccess::readFavoriteSnapshots(c, *s);  // read again: the same, nothing else
  EXPECT_EQ(reads, 2);
  const auto todo = c.store().stickersToFetch(true);
  ASSERT_EQ(todo.size(), 1u);
  EXPECT_EQ(todo[0].key, "BBB");
  EXPECT_EQ(todo[0].ts, 1700000000000);
  // Nothing else of the snapshots applied: the chat is there, not archived.
  EXPECT_TRUE(c.store().chatExists(kPeer));
  Doc chat(c.store().chatJson(kPeer));
  EXPECT_FALSE(yyjson_is_true(get(chat.root(), "archived")));
  EXPECT_FALSE(s->keys().getOne(wa::auth::KeyType::AppStateSyncVersion, "regular_low"));
  c.stop();
}

// ====================================================================== Wipe

// A wipe that began and was never finished (the app killed): the next run's
// constructor finishes it before anything connects, and says logged_out.
TEST(Wipe, AnOwedWipeIsFinishedByTheNextRun) {
  Rig rig;
  {
    wacore::Store s(rig.dir / "store.db");
    s.putMessage(incoming(kPeer, "OLD", 1700000000, kPeer), true);
  }
  fs::create_directories(rig.dir / "media" / "x");
  writeFile(rig.dir / "media" / "x" / "photo.jpg", "old");
  wacore::act::WipeMarker marker;
  marker.logout = true;
  marker.told = true;
  marker.reason = 401;
  ASSERT_TRUE(wacore::act::writeWipeMarker(rig.dir / "wipe.owed", marker));
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  const int out = w.state("logged_out", 0, 5s);
  ASSERT_GE(out, 0);
  EXPECT_EQ(w.at(out).error, "logout");
  EXPECT_EQ(w.at(out).reason, 401);
  EXPECT_EQ(c.store().chatsJson(false, 0, 0, ""), "[]");
  EXPECT_FALSE(c.registered());
  EXPECT_FALSE(fs::exists(rig.dir / "wipe.owed"));
  EXPECT_FALSE(fs::exists(rig.dir / "media"));
}

// A torn marker (the write did not finish) wipes nothing.
TEST(Wipe, ATornMarkerWipesNothing) {
  Rig rig;
  {
    wacore::Store s(rig.dir / "store.db");
    s.putMessage(incoming(kPeer, "KEEP", 1700000000, kPeer), true);
  }
  writeFile(rig.dir / "wipe.owed", "{\"v\":1,\"lo");
  wacore::Client c(rig.dir, rig.opts);
  EXPECT_TRUE(c.registered());
  EXPECT_NE(c.store().chatsJson(false, 0, 0, ""), "[]");
  EXPECT_FALSE(fs::exists(rig.dir / "wipe.owed"));
}

// The wipe could not empty store.db (a full disk): the marker stays - the
// next run (here the disk has room) finishes it in its constructor.
TEST(Wipe, AWipeOwedAcrossARestart) {
  Rig rig;
  {
    wacore::ClientOptions o = rig.opts;
    o.beforeStoreWipe = [] { throw wacore::StoreError(13, "database or disk is full"); };
    wacore::Client c(rig.dir, o);
    Watcher w(c);
    c.store().putMessage(incoming(kPeer, "OLD", 1700000000, kPeer), true);
    c.start();
    ASSERT_GE(w.state("open"), 0);
    rig.server.deliver(BinaryNode{"failure", {{"reason", "401"}}, std::monostate{}});
    ASSERT_TRUE(waitUntil([&] { return fs::exists(rig.dir / "wipe.owed"); }, 10s));
    EXPECT_FALSE(c.registered());
    EXPECT_NE(c.store().chatsJson(false, 0, 0, ""), "[]");  // not emptied yet
    c.stop();
  }
  ASSERT_TRUE(fs::exists(rig.dir / "wipe.owed"));
  wacore::Client next(rig.dir, rig.opts);
  Watcher w(next);
  const int out = w.state("logged_out", 0, 5s);
  ASSERT_GE(out, 0);
  EXPECT_EQ(w.at(out).reason, 401);
  EXPECT_EQ(next.store().chatsJson(false, 0, 0, ""), "[]");
  EXPECT_FALSE(fs::exists(rig.dir / "wipe.owed"));
}

// ====================================================================== C API

// The C API of the actions (wa_core.h), on a client that is not connected:
// a text and a sticker are pending rows at once; what needs WhatsApp says
// "not connected"; the cached picture, the panel and a cancel answer.
TEST(CApi, TheActionsFunctions) {
  Rig rig;
  wa_client* c = wa_client_create(wacore::pathToUtf8(rig.dir).c_str(), "{\"logLevel\":\"warn\"}");
  ASSERT_NE(c, nullptr) << wa_last_error();
  auto take = [](char* p, int len) {
    std::string s = p ? std::string(p, static_cast<size_t>(len)) : std::string();
    wa_free(p);
    return s;
  };
  int len = 0;
  const std::string text = R"({"chat":")" + kPeer + R"(","text":"offline"})";
  char* row = wa_send_text(c, text.c_str(), &len);
  ASSERT_NE(row, nullptr) << wa_last_error();
  {
    Doc d(take(row, len));
    EXPECT_EQ(num(d.root(), "status"), 1);
  }
  std::string webp("RIFF\x15\0\0\0WEBPVP8L\x05\0\0\0\x2f", 21);
  webp += std::string("\x3f\xc0\x07\x00", 4);  // 64 x 32
  writeFile(rig.dir / "s.webp", webp);
  char* st = wa_send_sticker(c, stickerRequest(kPeer, rig.dir / "s.webp").c_str(), &len);
  ASSERT_NE(st, nullptr) << wa_last_error();
  {
    Doc d(take(st, len));
    EXPECT_EQ(str(d.root(), "kind"), "sticker");
    EXPECT_EQ(num(get(d.root(), "media"), "width"), 64);
  }
  char* panel = wa_get_stickers(c, "{\"limit\":5}", &len);  // (len read only after the call)
  ASSERT_NE(panel, nullptr);
  {
    Doc d(take(panel, len));
    ASSERT_EQ(yyjson_arr_size(d.root()), 1u);  // the one just sent: a sticker of a chat
    EXPECT_EQ(str(yyjson_arr_get(d.root(), 0), "chat"), kPeer);
  }
  char* pic = wa_profile_picture_ex(c, kPeer.c_str(), WA_PIC_CACHED | WA_PIC_FULL, &len);
  ASSERT_NE(pic, nullptr);
  EXPECT_EQ(take(pic, len), "");
  EXPECT_EQ(wa_cancel_transfer(c, kPeer.c_str(), "NONE"), 0);
  EXPECT_EQ(wa_resend(c, kPeer.c_str(), "NONE"), -1);
  EXPECT_NE(std::string(wa_last_error()).find("outbox"), std::string::npos);
  EXPECT_EQ(wa_get_about(c, kPeer.c_str(), &len), nullptr);
  EXPECT_EQ(std::string(wa_last_error()), "not connected");
  EXPECT_EQ(wa_update_profile(c, "{\"name\":\"x\"}"), -1);
  EXPECT_EQ(std::string(wa_last_error()), "not connected");
  EXPECT_EQ(wa_download_media_ex(c, kPeer.c_str(), "NONE", WA_DL_NO_REUPLOAD, &len), nullptr);
  EXPECT_EQ(std::string(wa_last_error()), "no such message");
  wa_client_destroy(c);
}

// store.db cannot be emptied for a reason that stays (a damaged page): the
// wipe does not try for ever - the file is replaced by a new, empty store,
// and logged_out comes.
TEST(Wipe, AStoreThatCannotBeEmptiedIsReplaced) {
  Rig rig;
  wacore::ClientOptions o = rig.opts;
  o.beforeStoreWipe = [] { throw wacore::StoreError(11, "database disk image is malformed"); };
  wacore::Client c(rig.dir, o);
  Watcher w(c);
  c.store().putMessage(incoming(kPeer, "OLD", 1700000000, kPeer), true);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  rig.server.deliver(BinaryNode{"failure", {{"reason", "401"}}, std::monostate{}});
  const int out = w.state("logged_out", 0, 15s);
  ASSERT_GE(out, 0);
  EXPECT_EQ(w.at(out).reason, 401);
  EXPECT_EQ(c.store().chatsJson(false, 0, 0, ""), "[]");
  EXPECT_FALSE(fs::exists(rig.dir / "wipe.owed"));
  c.store().putMessage(incoming(kPeer, "NEW", 1700000001, kPeer), true);  // the new store works
  EXPECT_NE(c.store().messageJson(kPeer, "NEW"), "null");
  // The next connection (a new registration) is through its handshake before
  // the client stops: BaileysCPP's WASocket::shutdown can race its I/O thread
  // mid-handshake (ws_ reset while onWsBytes sends the client finish).
  EXPECT_GE(w.find([](const Event& e) { return e.type == "qr"; }, static_cast<size_t>(out), 15s), 0);
  c.stop();
}
