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
//             cancelled never goes; a file gone fails; "delete for
//             everyone" while the text is being sent waits for it and
//             revokes it (a cancel says it cannot stop it); an edit before
//             it went out changes what goes; a send cut off in its relay is
//             still unsent (an offline edit and delete take it, nothing goes
//             out); a delete during an upload is done at once; a cancel
//             stays one when the client stops.
//   Receipts  read while offline: the receipts go at the open, to the key
//             the message came with (a LID); a count from history gets its
//             receipts; an owed app-state read waits for what came since.
//   Keys      a reaction goes to the LID the message came from, with the
//             key it came with; "delete for me" tells our devices to drop
//             the media too (deleteMedia, read back from the app-state
//             patch the server got); a broadcast-list message is answered
//             in the sender's chat.
//   Prefetch  an expired link fails at once without a request; a link gone
//             from the CDN asks the phone only when the person asked.
//   Transfers download progress; a cancel stops a download (499).
//   Profile   a picture whose body broke off is not kept; the kept one at
//             once; a picture query that stays unanswered keeps the old
//             face (10 s); the about from WhatsApp, kept on the card; an
//             unanswered about gives up soon; our set name stands in only
//             until the creds change.
//   Presence  a group's "N online".
//   Probe     a resume on a dead connection: it ends within ~10 s and the
//             next one opens; an answered probe changes nothing.
//   Stickers  a favorite kept, fetched, listed, taken back; the snapshots
//             read once: the favorites only - a "delete chat" and an
//             "archive" in them change nothing; a failed snapshot query
//             counts as a try, one the connection cut off does not.
//   History   a chunk (newest first) is stored oldest first: messages of
//             one second in the order sent, the chat's last the newest, the
//             newest push name; an ON_DEMAND chunk alike.
//   Wipe      an owed wipe left by a killed run is finished by the loop of
//             the next one, before it connects (not in its constructor); a
//             marker that cannot be removed keeps the wipe owed; a
//             store.db that cannot be emptied (a damaged page) is replaced
//             and the wipe ends.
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

#include <windows.h>  // after WAProto.pb.h (client.h): winnt.h's DELETE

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
  // The name we set, as updateProfile leaves it when the creds lag behind
  // (their own patch not applied yet): `was` what they said then.
  static void setOwnName(Client& c, const std::string& name, const std::string& was, const std::string& of) {
    std::lock_guard<std::mutex> lk(c.selfMtx_);
    c.ownName_ = name;
    c.ownNameWas_ = was;
    c.ownNameOf_ = of;
  }
  static void rememberSelf(Client& c, const std::optional<wa::auth::Me>& me) { c.rememberSelf(me); }
  static void clearIngestState(Client& c) { c.clearIngestState(); }
  static void onHistory(Client& c, const wa::MessagingHistorySet& h) { c.onHistory(h); }
  // What Client::stop does to the transfers running, at a moment of the
  // test's choosing.
  static void stopTransfers(Client& c) { c.cancelAllTransfers(Client::kCancelStop); }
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

// An app-state patch our client uploaded (an iq with a collection's <patch>).
bool isPatchIq(const BinaryNode& n) {
  if (n.tag != "iq" || binary::attrOr(n, "xmlns") != "w:sync:app:state") return false;
  const BinaryNode* sync = binary::getChild(n, "sync");
  const BinaryNode* coll = sync ? binary::getChild(*sync, "collection") : nullptr;
  return coll && binary::getChild(*coll, "patch");
}

// Its mutations, decoded with our app-state key.
std::vector<wa::utils::ChatMutation> patchMutations(const BinaryNode& iq, const std::string& keyId, const Bytes& keyData) {
  const BinaryNode* coll = binary::getChild(*binary::getChild(iq, "sync"), "collection");
  const Bytes& patchBytes = std::get<Bytes>(binary::getChild(*coll, "patch")->content);
  proto::SyncdPatch patch;
  EXPECT_TRUE(patch.ParseFromArray(patchBytes.data(), static_cast<int>(patchBytes.size())));
  const wa::utils::AppStateKeyFetcher getKey = [&](const std::string& id) -> std::optional<proto::Message_AppStateSyncKeyData> {
    if (id != keyId) return std::nullopt;
    proto::Message_AppStateSyncKeyData d;
    d.set_keydata(std::string(keyData.begin(), keyData.end()));
    return d;
  };
  std::vector<wa::utils::ChatMutation> mutations;
  (void)wa::utils::decodeSyncdPatch(patch, binary::attrOr(*coll, "name"), wa::utils::LTHashState{}, getKey,
                                    [&](const wa::utils::ChatMutation& m) { mutations.push_back(m); }, false);
  return mutations;
}

// The stickers table as it is: key -> (ts, state).
std::map<std::string, std::pair<int64_t, int>> stickerRows(const fs::path& dir) {
  std::map<std::string, std::pair<int64_t, int>> rows;
  sqlite3* db = nullptr;
  if (sqlite3_open_v2(wacore::pathToUtf8(dir / "store.db").c_str(), &db, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT key, ts, state FROM stickers", -1, &st, nullptr) == SQLITE_OK)
      while (sqlite3_step(st) == SQLITE_ROW)
        rows[reinterpret_cast<const char*>(sqlite3_column_text(st, 0))] = {sqlite3_column_int64(st, 1),
                                                                           sqlite3_column_int(st, 2)};
    sqlite3_finalize(st);
  }
  sqlite3_close(db);
  return rows;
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

// Review: "delete for everyone" while the text is being sent (the device
// lookup of a new contact on a slow link: seconds). It cannot be stopped
// any more - a cancel says so (false) - and it is not taken for unsent: the
// delete waits for the send, and the revoke goes after it. Before, the
// message went out and no revoke ever followed.
TEST(Outbox, ADeleteForEveryoneDuringItsSendRevokesIt) {
  Rig rig;
  std::atomic<bool> armed{false}, inLookup{false};
  rig.extra = [&](const BinaryNode& n) -> std::optional<std::vector<BinaryNode>> {
    if (armed && asksAbout(n, kPeer) && !inLookup.exchange(true)) std::this_thread::sleep_for(1500ms);
    return std::nullopt;  // then answered as usual
  };
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  armed = true;
  Doc sent(c.sendText(In(R"({"chat":")" + kPeer + R"(","text":"oops"})")));
  const std::string id = str(sent.root(), "id");
  ASSERT_TRUE(waitUntil([&] { return inLookup.load(); }, 10s));
  EXPECT_FALSE(c.cancelTransfer(kPeer, id));
  c.deleteMessage(In(R"({"chat":")" + kPeer + R"(","id":")" + id + R"(","fromMe":true,"forEveryone":true})"));
  auto stanza = rig.message(id, 5s);
  ASSERT_TRUE(stanza);
  EXPECT_EQ(rig.peer.open(*stanza, kPeer, kMe).extendedtextmessage().text(), "oops");
  auto revoke = rig.server.waitForNode(
      [&](const BinaryNode& n) { return n.tag == "message" && binary::attrOr(n, "id") != id; }, 10s);
  ASSERT_TRUE(revoke);
  const proto::Message r = rig.peer.open(*revoke, kPeer, kMe);
  ASSERT_TRUE(r.has_protocolmessage());
  EXPECT_EQ(r.protocolmessage().type(), proto::Message_ProtocolMessage_Type_REVOKE);
  EXPECT_EQ(r.protocolmessage().key().id(), id);
  EXPECT_TRUE(r.protocolmessage().key().fromme());
  Doc m(msgJson(c, kPeer, id));
  EXPECT_EQ(str(m.root(), "kind"), "deleted");
  EXPECT_EQ(c.store().outboxRow(kPeer, id)->state, wacore::Store::OutboxSent);
  c.stop();
}

// Review: an edit of a message that has not gone out (failed here) sends
// no edit - nobody has it - and what goes out at the resend is the new text
// (the outbox kept the old one, the bubble showed the new one).
TEST(Outbox, AnEditBeforeItWentOutChangesWhatGoes) {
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
  Doc sent(c.sendText(In(R"({"chat":")" + kPeer + R"(","text":"tpyo"})")));
  const std::string id = str(sent.root(), "id");
  ASSERT_TRUE(waitUntil([&] {
    Doc m(msgJson(c, kPeer, id));
    return num(m.root(), "status") == 0;
  }));
  c.editMessage(In(R"({"chat":")" + kPeer + R"(","id":")" + id + R"(","text":"typo"})"));
  {
    Doc m(msgJson(c, kPeer, id));
    EXPECT_EQ(str(m.root(), "text"), "typo");
    EXPECT_FALSE(yyjson_is_true(get(m.root(), "edited")));
    const auto row = c.store().outboxRow(kPeer, id);
    ASSERT_TRUE(row);
    EXPECT_EQ(wacore::JsonIn(row->request.c_str()).str("text"), "typo");
  }
  refuse = false;
  c.resend(kPeer, id);
  auto stanza = rig.message(id);
  ASSERT_TRUE(stanza);
  EXPECT_EQ(rig.peer.open(*stanza, kPeer, kMe).extendedtextmessage().text(), "typo");
  ASSERT_TRUE(waitUntil([&] { return c.store().outboxRow(kPeer, id)->state == wacore::Store::OutboxSent; }));
  std::this_thread::sleep_for(500ms);
  std::lock_guard<std::mutex> lk(rig.server.mtx_);
  EXPECT_EQ(std::count_if(rig.server.received.begin(), rig.server.received.end(),
                          [](const BinaryNode& n) { return n.tag == "message"; }),
            1);  // the message, no edit
}

// The <message> stanzas the server got, of any id.
static int allMessages(Rig& rig) {
  std::lock_guard<std::mutex> lk(rig.server.mtx_);
  return static_cast<int>(std::count_if(rig.server.received.begin(), rig.server.received.end(),
                                        [](const BinaryNode& n) { return n.tag == "message"; }));
}

// The media_conn query an upload begins with (BaileysCPP refreshMediaConn).
static bool isMediaConn(const BinaryNode& n) {
  return n.tag == "iq" && binary::attrOr(n, "xmlns") == "w:m" && binary::getChild(n, "media_conn");
}

// Review (stage 2): a send cut off in its relay (the connection dropped at
// the peer's device lookup) sent nothing - BaileysCPP writes the stanza
// last, so a sendMessage that throws has written none. It stays queued as
// unsent, with no "maybe-sent" mark: offline an edit rewrites what goes and
// "delete for everyone" takes it here (an entry an earlier core marked
// "maybe-sent" too), and nothing goes out at the next open - neither the
// message nor a revoke. Before, the delete was refused offline ("not
// connected") and the message went out at the next open anyway.
TEST(Outbox, ASendCutOffInItsRelayIsStillUnsent) {
  Rig rig;
  std::atomic<bool> drop{true};
  rig.server.closeHook = [&](const BinaryNode& n) { return drop.load() && asksAbout(n, kPeer); };
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  Doc sent(c.sendText(In(R"({"chat":")" + kPeer + R"(","text":"maybe"})")));
  const std::string id = str(sent.root(), "id");
  ASSERT_GE(w.find([&](const Event& e) {
    return e.type == "log" && e.text.find("outbox: " + id + " not sent") != std::string::npos;
  }), 0);
  c.stop();  // offline from here (every lookup of the peer dropped until now)
  drop = false;
  {
    const auto row = c.store().outboxRow(kPeer, id);
    ASSERT_TRUE(row);
    EXPECT_EQ(row->state, wacore::Store::OutboxQueued);
    EXPECT_EQ(row->error, "");
  }
  c.editMessage(In(R"({"chat":")" + kPeer + R"(","id":")" + id + R"(","text":"edited"})"));
  {
    const auto row = c.store().outboxRow(kPeer, id);
    ASSERT_TRUE(row);
    EXPECT_EQ(wacore::JsonIn(row->request.c_str()).str("text"), "edited");
    Doc m(msgJson(c, kPeer, id));
    EXPECT_EQ(str(m.root(), "text"), "edited");
  }
  // As the earlier core left such an entry.
  c.store().setOutboxState(kPeer, id, wacore::Store::OutboxQueued, "maybe-sent");
  c.deleteMessage(In(R"({"chat":")" + kPeer + R"(","id":")" + id + R"(","fromMe":true,"forEveryone":true})"));
  EXPECT_EQ(msgJson(c, kPeer, id), "null");
  EXPECT_FALSE(c.store().outboxRow(kPeer, id));
  const size_t m = w.mark();
  c.start();
  ASSERT_GE(w.state("open", m), 0);
  std::this_thread::sleep_for(1s);
  EXPECT_EQ(allMessages(rig), 0);  // not the message, an edit or a revoke
  c.stop();
}

// Review (stage 2): a delete of a file whose upload has not committed is
// done at once - not when the upload notices (at its next piece: here it
// waits for a media_conn answer that never comes, up to a minute, as on a
// stalled link), which held an ActionLane worker all that time for nothing:
// the commit point reads the cancel under the lock the delete decides
// under, so it never goes. Its sender, once it notices, finds nothing.
TEST(Outbox, ADeleteDuringAnUploadIsDoneAtOnce) {
  Rig rig;
  std::atomic<bool> asked{false};
  rig.server.ignoreHook = [&](const BinaryNode& n) {
    if (!isMediaConn(n)) return false;
    asked = true;
    return true;
  };
  const fs::path file = rig.dir / "clip.bin";
  const Bytes body = patterned(200'000, 5);
  writeFile(file, std::string(body.begin(), body.end()));
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  Doc sent(c.sendMedia(wacore::JsonIn(mediaRequest(kPeer, "document", file, "clip.bin").c_str())));
  const std::string id = str(sent.root(), "id");
  ASSERT_TRUE(waitUntil([&] { return asked.load(); }, 10s));
  const auto began = std::chrono::steady_clock::now();
  c.deleteMessage(In(R"({"chat":")" + kPeer + R"(","id":")" + id + R"(","fromMe":true,"forEveryone":true})"));
  EXPECT_LT(std::chrono::steady_clock::now() - began, 2s);
  EXPECT_EQ(msgJson(c, kPeer, id), "null");
  EXPECT_FALSE(c.store().outboxRow(kPeer, id));
  EXPECT_GE(w.find([&](const Event& e) { return e.type == "message_delete" && e.id == id; }, 0, 5s), 0);
  EXPECT_TRUE(fs::exists(file));  // the app's own file stays
  c.stop();  // the media_conn query ends with the connection: the upload ends
  std::this_thread::sleep_for(500ms);
  EXPECT_EQ(msgJson(c, kPeer, id), "null");
  EXPECT_FALSE(c.store().outboxRow(kPeer, id));
  EXPECT_EQ(allMessages(rig), 0);
  std::lock_guard<std::mutex> lk(rig.media.mtx);
  EXPECT_EQ(rig.media.uploads, 0);
}

// A person's cancel of an upload that has not noticed it yet, then the
// client stopping (the app suspended): the cancel stays one - failed
// "cancelled", never sent by itself. Before, the stop's mark replaced it:
// queued, and the file went at the next open.
TEST(Outbox, ACancelStaysOneWhenTheClientStops) {
  Rig rig;
  std::atomic<bool> hold{true}, asked{false};
  rig.server.ignoreHook = [&](const BinaryNode& n) {
    if (!hold.load() || !isMediaConn(n)) return false;
    asked = true;
    return true;
  };
  const fs::path file = rig.dir / "photo.jpg";
  writeFile(file, "jpeg body");
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  Doc sent(c.sendMedia(wacore::JsonIn(mediaRequest(kPeer, "image", file).c_str())));
  const std::string id = str(sent.root(), "id");
  ASSERT_TRUE(waitUntil([&] { return asked.load(); }, 10s));
  EXPECT_TRUE(c.cancelTransfer(kPeer, id));
  ActionsTestAccess::stopTransfers(c);  // the stop's mark, before the upload noticed
  c.stop();
  ASSERT_TRUE(waitUntil([&] {
    Doc m(msgJson(c, kPeer, id));
    return num(m.root(), "status") == 0;
  }, 10s));
  {
    Doc m(msgJson(c, kPeer, id));
    EXPECT_EQ(str(m.root(), "sendError"), "cancelled");
    EXPECT_EQ(c.store().outboxRow(kPeer, id)->state, wacore::Store::OutboxFailed);
  }
  hold = false;
  const size_t m = w.mark();
  c.start();
  ASSERT_GE(w.state("open", m), 0);
  std::this_thread::sleep_for(1s);
  EXPECT_EQ(rig.messages(id), 0);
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

// Review: the app-state read owed by a read made offline ("marked unread"
// here) does not go while messages that came since are unread - it would
// mark them read on the phone and, by its echo, here. It goes with the next
// read of the chat, up to the message read then.
TEST(Receipts, AnOwedAppStateReadWaitsForWhatCameSince) {
  const std::string keyId = wa::base64Encode(Bytes{0, 0, 0, 0, 0, 3});
  const Bytes keyData = patterned(32, 4);
  Rig rig(keyId, keyData);
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.store().putMessage(incoming(kPeer, "OLD", 1700000000, kPeer), false);
  wacore::ChatPatch p;
  p.jid = kPeer;
  p.markedUnread = true;  // on the phone
  c.store().upsertChat(p);
  c.markRead(kPeer);  // tapped while still connecting: the app-state read owed
  ASSERT_EQ(c.store().owedChats().size(), 1u);
  ASSERT_TRUE(c.store().owedChats()[0].appState);
  c.store().putMessage(incoming(kPeer, "NEW", 1700000100, kPeer), true);  // from the offline queue
  ASSERT_EQ(c.store().unreadCount(kPeer), 1);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  // afterOpenActions went by (the owed things, then the stickers' snapshots).
  ASSERT_TRUE(waitUntil([&] { return !c.store().kvGet("stickers.tries").empty(); }, 15s));
  std::this_thread::sleep_for(300ms);
  {
    std::lock_guard<std::mutex> lk(rig.server.mtx_);
    EXPECT_EQ(std::count_if(rig.server.received.begin(), rig.server.received.end(), isPatchIq), 0);
  }
  EXPECT_EQ(c.store().unreadCount(kPeer), 1);
  ASSERT_EQ(c.store().owedChats().size(), 1u);
  EXPECT_TRUE(c.store().owedChats()[0].appState);

  c.markRead(kPeer);  // read now: up to NEW
  auto iq = rig.server.waitForNode(isPatchIq);
  ASSERT_TRUE(iq);
  const auto mutations = patchMutations(*iq, keyId, keyData);
  ASSERT_EQ(mutations.size(), 1u);
  ASSERT_GE(mutations[0].index.size(), 2u);
  EXPECT_EQ(mutations[0].index[0], "markChatAsRead");
  const proto::SyncActionValue& v = mutations[0].syncAction.value();
  ASSERT_TRUE(v.has_markchatasreadaction());
  EXPECT_TRUE(v.markchatasreadaction().read());
  ASSERT_EQ(v.markchatasreadaction().messagerange().messages_size(), 1);
  EXPECT_EQ(v.markchatasreadaction().messagerange().messages(0).key().id(), "NEW");
  ASSERT_TRUE(waitUntil([&] { return c.store().owedChats().empty(); }));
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

// Review: a message someone sent us through their broadcast list (its key:
// the list, the sender as participant; stored in the chat with them). A
// reaction goes to that chat - not to <list>@broadcast, which nobody gets -
// and "delete for me" names it there for our devices.
TEST(Keys, ABroadcastListMessageIsAnsweredInTheSendersChat) {
  const std::string keyId = wa::base64Encode(Bytes{0, 0, 0, 0, 0, 5});
  const Bytes keyData = patterned(32, 6);
  const std::string list = "1696871234@broadcast";
  Rig rig(keyId, keyData);
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.store().putMessage(incoming(kPeer, "BL1", 1700000000, list, kPeer), false);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  c.sendReaction(In(R"({"chat":")" + kPeer + R"(","id":"BL1","fromMe":false,"emoji":"+"})"));
  auto stanza = rig.server.waitForNode([](const BinaryNode& n) {
    return n.tag == "message" && binary::attrOr(n, "type") == "reaction";
  });
  ASSERT_TRUE(stanza);
  EXPECT_EQ(binary::attrOr(*stanza, "to"), kPeer);
  const proto::Message got = rig.peer.open(*stanza, kPeer, kMe);
  ASSERT_TRUE(got.has_reactionmessage());
  EXPECT_EQ(got.reactionmessage().key().remotejid(), kPeer);
  EXPECT_EQ(got.reactionmessage().key().id(), "BL1");
  EXPECT_EQ(got.reactionmessage().key().participant(), "");

  c.deleteMessage(In(R"({"chat":")" + kPeer + R"(","id":"BL1","fromMe":false,"ts":1700000000})"));
  auto iq = rig.server.waitForNode(isPatchIq);
  ASSERT_TRUE(iq);
  const auto mutations = patchMutations(*iq, keyId, keyData);
  ASSERT_EQ(mutations.size(), 1u);
  ASSERT_GE(mutations[0].index.size(), 3u);
  EXPECT_EQ(mutations[0].index[0], "deleteMessageForMe");
  EXPECT_EQ(mutations[0].index[1], kPeer);
  EXPECT_EQ(mutations[0].index[2], "BL1");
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

// Review: an about nobody answers (a person's usync status, a group's
// metadata) gives up after the short wait (avatarQueryMs; 10 s in the app),
// not BaileysCPP's 60 s: it runs on one of the two avatar workers.
TEST(Profile, AnUnansweredAboutGivesUpSoon) {
  Rig rig;
  rig.opts.avatarQueryMs = 1500;
  rig.server.ignoreHook = [](const BinaryNode& n) {
    if (n.tag != "iq") return false;
    if (binary::attrOr(n, "xmlns") == "w:g2" && binary::attrOr(n, "to") == kGroup) return true;
    const BinaryNode* usync = binary::getChild(n, "usync");
    const BinaryNode* query = usync ? binary::getChild(*usync, "query") : nullptr;
    return binary::attrOr(n, "xmlns") == "usync" && query && binary::getChild(*query, "status");
  };
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  for (const std::string& jid : {kPeer, kGroup}) {
    const auto start = std::chrono::steady_clock::now();
    int status = 0;
    try {
      c.about(jid);
      ADD_FAILURE() << jid << ": answered";
    } catch (const wa::WaError& e) {
      status = e.statusCode;
    }
    const auto took = std::chrono::steady_clock::now() - start;
    EXPECT_EQ(status, 408) << jid;
    EXPECT_GE(took, 1s) << jid;
    EXPECT_LT(took, 8s) << jid;
  }
  c.stop();
}

// Review: the name we set stands in for the creds' only while they still
// say what they said then: a newer name there wins - the creds caught up
// as WhatsApp keeps it (trimmed), or it was changed on the phone - and it
// is the set account's only (another account, a wipe drop it).
TEST(Profile, OurNameStandsInOnlyUntilTheCredsChange) {
  const std::string keyId = wa::base64Encode(Bytes{0, 0, 0, 0, 0, 8});
  const Bytes keyData = patterned(32, 8);
  Rig rig(keyId, keyData);
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  auto name = [&] {
    Doc me(c.me());
    return str(me.root(), "name");
  };
  auto credsName = [&](const std::string& n) {
    ActionsTestAccess::socket(c)->updateCreds([&](wa::auth::AuthCreds& cr) { cr.me->name = n; });
  };
  c.updateProfile(In(R"({"name":"Ann "})"));  // through app state (BaileysCPP applies its own patch)
  EXPECT_EQ(name(), "Ann ");

  // Set while the creds lagged ("Test" then): it stands in...
  credsName("Test");
  ActionsTestAccess::setOwnName(c, "Ann ", "Test", kOwn);
  EXPECT_EQ(name(), "Ann ");
  EXPECT_EQ(name(), "Ann ");
  // ... until they change: caught up, as WhatsApp keeps it.
  credsName("Ann");
  EXPECT_EQ(name(), "Ann");
  credsName("Test");
  EXPECT_EQ(name(), "Test");  // dropped for good
  // Renamed on the phone meanwhile.
  ActionsTestAccess::setOwnName(c, "Bob", "Test", kOwn);
  EXPECT_EQ(name(), "Bob");
  credsName("Anna");
  EXPECT_EQ(name(), "Anna");
  // Another account linked in this run; a wipe.
  ActionsTestAccess::setOwnName(c, "Bob", "Anna", kOwn);
  ActionsTestAccess::rememberSelf(c, wa::auth::Me{.id = "15550001111:3@s.whatsapp.net", .name = "Other"});
  EXPECT_EQ(name(), "Anna");
  ActionsTestAccess::setOwnName(c, "Bob", "Anna", kOwn);
  ActionsTestAccess::clearIngestState(c);
  EXPECT_EQ(name(), "Anna");
  // Set for another account than the one connected: not ours.
  ActionsTestAccess::setOwnName(c, "Bob", "Anna", "15550001111@s.whatsapp.net");
  EXPECT_EQ(name(), "Anna");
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
  // BBB only, marked when the phone marked it; its fetch at the open found
  // nothing on the CDN (404): gone - not fetched again at every open.
  ASSERT_TRUE(waitUntil([&] {
    const auto rows = stickerRows(rig.dir);
    return rows.count("BBB") && rows.at("BBB").second != wacore::Store::StickerPending;
  }, 10s));
  const auto rows = stickerRows(rig.dir);
  ASSERT_EQ(rows.size(), 1u);
  EXPECT_EQ(rows.at("BBB").first, 1700000000000);
  EXPECT_EQ(rows.at("BBB").second, wacore::Store::StickerGone);
  EXPECT_TRUE(c.store().stickersToFetch(true).empty());
  // Nothing else of the snapshots applied: the chat is there, not archived.
  EXPECT_TRUE(c.store().chatExists(kPeer));
  Doc chat(c.store().chatJson(kPeer));
  EXPECT_FALSE(yyjson_is_true(get(chat.root(), "archived")));
  EXPECT_FALSE(s->keys().getOne(wa::auth::KeyType::AppStateSyncVersion, "regular_low"));
  c.stop();
}

// Review: the snapshots' query failing (an error answer here; or a blob
// that does not come) counts as a try too - read again at the next open,
// the third try the last - not again at every open for ever.
TEST(Stickers, ASnapshotReadThatFailsCountsAsATry) {
  Rig rig;
  std::atomic<int> reads{0};
  rig.extra = [&](const BinaryNode& n) -> std::optional<std::vector<BinaryNode>> {
    if (binary::attrOr(n, "xmlns") != "w:sync:app:state" || !binary::getChild(n, "sync")) return std::nullopt;
    ++reads;
    return std::vector<BinaryNode>{binary::node("error", {{"code", "500"}, {"text", "internal-server-error"}})};
  };
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  ASSERT_TRUE(waitUntil([&] { return c.store().kvGet("stickers.tries") == "1"; }, 15s));
  EXPECT_NE(c.store().kvGet("stickers.synced"), "1");
  auto s = ActionsTestAccess::socket(c);
  ASSERT_TRUE(s);
  ActionsTestAccess::readFavoriteSnapshots(c, *s);  // the next open's try
  EXPECT_EQ(c.store().kvGet("stickers.tries"), "2");
  EXPECT_NE(c.store().kvGet("stickers.synced"), "1");
  ActionsTestAccess::readFavoriteSnapshots(c, *s);  // the last
  EXPECT_EQ(c.store().kvGet("stickers.tries"), "3");
  EXPECT_EQ(c.store().kvGet("stickers.synced"), "1");
  EXPECT_EQ(reads, 3);
  c.stop();
}

// Review (stage 2): the snapshots' query cut off by the connection (428:
// the app suspended, the link dropped right after the open) is no read at
// all, and no try - three such opens used to end the import for good
// without one real read. Read again at the next open; a real failure
// counts.
TEST(Stickers, ASnapshotReadCutOffByTheConnectionIsNoTry) {
  Rig rig;
  std::atomic<int> drops{0}, reads{0};
  rig.server.closeHook = [&](const BinaryNode& n) {
    return binary::attrOr(n, "xmlns") == "w:sync:app:state" && binary::getChild(n, "sync") && ++drops <= 3;
  };
  rig.extra = [&](const BinaryNode& n) -> std::optional<std::vector<BinaryNode>> {
    if (binary::attrOr(n, "xmlns") != "w:sync:app:state" || !binary::getChild(n, "sync")) return std::nullopt;
    ++reads;
    return std::vector<BinaryNode>{binary::node("error", {{"code", "500"}, {"text", "internal-server-error"}})};
  };
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  // Three opens whose read the connection cut off, then the fourth's answered.
  ASSERT_TRUE(waitUntil([&] { return c.store().kvGet("stickers.tries") == "1"; }, 45s));
  EXPECT_EQ(drops.load(), 4);
  EXPECT_EQ(reads.load(), 1);
  EXPECT_NE(c.store().kvGet("stickers.synced"), "1");
  EXPECT_GE(w.find([](const Event& e) {
    return e.type == "log" && e.text.find("the connection went before the app state's snapshots came") !=
                                  std::string::npos;
  }, 0, 1s), 0);
  c.stop();
}

// =================================================================== History

// A history message as a chunk carries it.
static wa::WAMessage historyMessage(const std::string& chat, const std::string& id, int64_t ts,
                                    const std::string& pushName = {}) {
  proto::WebMessageInfo info;
  info.mutable_key()->set_remotejid(chat);
  info.mutable_key()->set_id(id);
  info.mutable_key()->set_fromme(false);
  info.mutable_message()->set_conversation("text " + id);
  info.set_messagetimestamp(static_cast<uint64_t>(ts));
  if (!pushName.empty()) info.set_pushname(pushName);
  return wa::WAMessage::fromProto(info);
}

static std::vector<std::string> pageIds(wacore::Client& c, const std::string& chat) {
  Doc d(c.store().messagesJson(chat, 0, "", 20));
  std::vector<std::string> ids;
  for (size_t i = 0; i < yyjson_arr_size(d.root()); ++i) ids.push_back(str(yyjson_arr_get(d.root(), i), "id"));
  return ids;
}

// Review (stage 2): a history chunk lists each conversation's messages
// newest first; they are stored oldest first, so messages of one second (a
// forwarded batch, an album) keep the order they were sent in - the store
// orders a second by arrival - and the chat's last message is the newest of
// them, not the oldest. The newest message's push name names the sender.
// An ON_DEMAND chunk (older messages from the phone) the same way.
TEST(History, AChunkIsStoredOldestFirst) {
  Rig rig;
  wacore::Client c(rig.dir, rig.opts);  // not started: the chunk is handed in
  const std::string kOther = "15550001111@s.whatsapp.net";
  const int64_t t = 1700000100;
  wa::MessagingHistorySet h;
  h.syncType = proto::HistorySync_HistorySyncType_INITIAL_BOOTSTRAP;
  h.messages = {historyMessage(kPeer, "M3", t, "Иван Новый"), historyMessage(kPeer, "M2", t),
                historyMessage(kPeer, "M1", t), historyMessage(kPeer, "M0", t - 10, "Иван Старый"),
                historyMessage(kOther, "X2", t + 100), historyMessage(kOther, "X1", t + 100)};
  ActionsTestAccess::onHistory(c, h);
  EXPECT_EQ(pageIds(c, kPeer), (std::vector<std::string>{"M3", "M2", "M1", "M0"}));
  EXPECT_EQ(pageIds(c, kOther), (std::vector<std::string>{"X2", "X1"}));
  {
    Doc chat(c.store().chatJson(kPeer));
    EXPECT_EQ(str(chat.root(), "lastId"), "M3");
    Doc other(c.store().chatJson(kOther));
    EXPECT_EQ(str(other.root(), "lastId"), "X2");
  }
  EXPECT_EQ(c.store().displayName(kPeer), "Иван Новый");
  // Older messages from the phone, newest first as well; one of the same
  // second as the oldest shown would go after it (its rowid is higher) - a
  // second at the edge of a page the phone sent, nothing else.
  wa::MessagingHistorySet older;
  older.syncType = proto::HistorySync_HistorySyncType_ON_DEMAND;
  older.messages = {historyMessage(kPeer, "O2", t - 50), historyMessage(kPeer, "O1", t - 50, "Иван Давний")};
  ActionsTestAccess::onHistory(c, older);
  EXPECT_EQ(pageIds(c, kPeer), (std::vector<std::string>{"M3", "M2", "M1", "M0", "O2", "O1"}));
  Doc chat(c.store().chatJson(kPeer));
  EXPECT_EQ(str(chat.root(), "lastId"), "M3");
  EXPECT_EQ(c.store().displayName(kPeer), "Иван Новый");
}

// ====================================================================== Wipe

// A wipe that began and was never finished (the app killed): owed. Review:
// not done in the constructor (wa_client_create runs on the app's window
// thread at launch, and a long wipe there got the app killed by WP8.1 at
// every launch) - the account is not registered meanwhile, and the loop
// finishes it first, before anything connects, and says logged_out.
TEST(Wipe, AnOwedWipeIsFinishedByTheLoopBeforeItConnects) {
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
  // Created: nothing wiped yet, but nobody is registered.
  EXPECT_FALSE(c.registered());
  EXPECT_EQ(c.me(), "null");
  EXPECT_TRUE(fs::exists(rig.dir / "wipe.owed"));
  EXPECT_TRUE(fs::exists(rig.dir / "media" / "x" / "photo.jpg"));
  EXPECT_LT(w.state("logged_out", 0, 300ms), 0);
  c.start();
  const int out = w.state("logged_out", 0, 10s);
  ASSERT_GE(out, 0);
  EXPECT_EQ(rig.server.connections, 0);  // before anything connected
  EXPECT_EQ(w.at(out).error, "logout");
  EXPECT_EQ(w.at(out).reason, 401);
  EXPECT_EQ(c.store().chatsJson(false, 0, 0, ""), "[]");
  EXPECT_FALSE(c.registered());
  EXPECT_FALSE(fs::exists(rig.dir / "wipe.owed"));
  EXPECT_FALSE(fs::exists(rig.dir / "media"));
  // Then a new registration (through its handshake before the stop: the
  // BaileysCPP shutdown race, see AStoreThatCannotBeEmptiedIsReplaced).
  EXPECT_GE(w.find([](const Event& e) { return e.type == "qr"; }, static_cast<size_t>(out), 15s), 0);
  c.stop();
}

// Review: a marker that cannot be removed after the wipe (another program
// holds it a while) keeps the wipe owed - wiped again after the backoff,
// nothing connected meanwhile - instead of being left to wipe whichever
// account is linked by the next start. Let go, the wipe ends.
TEST(Wipe, AMarkerThatCannotBeRemovedKeepsTheWipeOwed) {
  Rig rig;
  {
    wacore::Store s(rig.dir / "store.db");
    s.putMessage(incoming(kPeer, "OLD", 1700000000, kPeer), true);
  }
  wacore::act::WipeMarker marker;
  marker.reason = 401;
  const fs::path file = rig.dir / "wipe.owed";
  ASSERT_TRUE(wacore::act::writeWipeMarker(file, marker));
  HANDLE held = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
  ASSERT_NE(held, INVALID_HANDLE_VALUE);
  wacore::Client c(rig.dir, rig.opts);
  Watcher w(c);
  c.start();
  const int waiting = w.state("waiting", 0, 10s);
  ASSERT_GE(waiting, 0);
  EXPECT_NE(w.at(waiting).error.find("marker"), std::string::npos) << w.at(waiting).error;
  EXPECT_LT(w.state("logged_out", 0, 300ms), 0);
  EXPECT_EQ(rig.server.connections, 0);
  EXPECT_FALSE(c.registered());
  EXPECT_TRUE(fs::exists(file));
  CloseHandle(held);
  const int out = w.state("logged_out", 0, 15s);
  ASSERT_GE(out, 0);
  EXPECT_EQ(w.at(out).reason, 401);
  EXPECT_FALSE(fs::exists(file));
  EXPECT_EQ(c.store().chatsJson(false, 0, 0, ""), "[]");
  EXPECT_GE(w.find([](const Event& e) { return e.type == "qr"; }, static_cast<size_t>(out), 15s), 0);
  c.stop();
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
// next run (here the disk has room) finishes it in its loop, before it
// connects.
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
  EXPECT_FALSE(next.registered());
  const int connections = rig.server.connections;
  next.start();
  const int out = w.state("logged_out", 0, 10s);
  ASSERT_GE(out, 0);
  EXPECT_EQ(rig.server.connections, connections);  // before it connected
  EXPECT_EQ(w.at(out).reason, 401);
  EXPECT_EQ(next.store().chatsJson(false, 0, 0, ""), "[]");
  EXPECT_FALSE(fs::exists(rig.dir / "wipe.owed"));
  EXPECT_GE(w.find([](const Event& e) { return e.type == "qr"; }, static_cast<size_t>(out), 15s), 0);
  next.stop();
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
