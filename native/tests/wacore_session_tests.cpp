// WaCore's connection loop (native\build-tests.cmd, ctest "wacore_session").
//
//   Policy   policy::decide() and friends, the rules ported from Sup's
//            tests/tst_session.cpp: wipes with their texts, 440 stops, 515 at
//            once, 405 re-fetches and backs off, the backoff 1 s .. 60 s, an
//            expired QR stops while nobody looks, a refused registration and
//            a failed handshake back off and give up, isPaired.
//   Pairing  creds.registered, not creds.me: a pairing-code leftover is not
//            "registered", has no me(), and the next connection registers
//            anew; a code is refused on a paired account and waits for the
//            first QR.
//   Loop     a real wacore::Client against BaileysCPP's fake WhatsApp server
//            (tests/fake_wa_server.h): 440 stays closed through network and
//            foreground events and a reconnect asked while connected, a drop
//            backs off from 1 s and networkUp cuts a backoff short, 405
//            retries, 401 wipes, logout tells WhatsApp (connecting first
//            when not connected, or gives up and says so), presence follows
//            the foreground, QR codes stop rotating unseen, an exception or
//            a garbled server hello is retried.
//   Review   the fixes after the review of the port: handshakes that kept
//            failing stop until the network comes back (not for good), an
//            auth state that could not be made after a wipe is one failed
//            attempt (no crash), a connection that opens while a logout is
//            being asked is logged out, a logout that gave up leaves nothing
//            to wipe later, a wipe takes the moved-aside store copies, the
//            write guard forgets what it kept.
//
// Nothing here talks to WhatsApp: every connection goes to 127.0.0.1.
#include "fake_wa_server.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "client.h"
#include "ingest.h"
#include "policy.h"
#include "util.h"
#include "wa_core.h"

#include <sqlite3.h>

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using wacore::policy::Decision;
using wacore::policy::Input;

namespace {

// ------------------------------------------------------------------ helpers

fs::path testDir() {
  const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
  fs::path p = fs::temp_directory_path() / "wacore-session-tests" /
               (std::string(info->test_suite_name()) + "-" + info->name());
  std::error_code ec;
  fs::remove_all(p, ec);
  fs::create_directories(p);
  return p;
}

std::string readFile(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), {});
}

// An auth folder as BaileysCPP leaves it: paired (pair-success ran), or with
// only the creds.me a pairing-code request writes.
void writeCreds(const fs::path& dataDir, bool paired, const std::string& meId, const std::string& name) {
  wa::auth::AuthCreds c = wa::auth::initAuthCreds();
  c.me = wa::auth::Me{.id = meId, .name = name};
  if (paired) {
    c.registered = true;
    c.platform = "android";
  }
  fs::create_directories(dataDir / "auth");
  wa::auth::saveCreds(dataDir / "auth" / "creds.json", c);
}

void writePaired(const fs::path& dataDir) {
  writeCreds(dataDir, true, wa_test::FakeWaServer::kJid, "Test");
}

struct Event {
  std::string type, state, error, text;
  int reason = 0;
};

// Collects the client's events on a thread of its own (wa_next_event's
// queue has one reader).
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

  // Index of the first event from `from` on that matches, or -1.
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
  int log(const std::string& text, size_t from = 0, std::chrono::milliseconds timeout = 30s) {
    return find([&](const Event& e) { return e.type == "log" && e.text.find(text) != std::string::npos; }, from,
                timeout);
  }
  int count(const std::string& type, const std::string& state, size_t from = 0) {
    std::lock_guard<std::mutex> lk(m_);
    int n = 0;
    for (size_t i = from; i < events_.size(); ++i)
      if (events_[i].type == type && (state.empty() || events_[i].state == state)) ++n;
    return n;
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
      e.type = in.str("type");
      e.state = in.str("state");
      e.error = in.str("error");
      e.text = in.str("text");
      e.reason = static_cast<int>(in.num("reason"));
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

// The URL every new connection of a test client goes to (switchable: "the
// network came back").
class Target {
 public:
  void set(const std::string& url) {
    std::lock_guard<std::mutex> lk(m_);
    url_ = url;
  }
  std::string get() {
    std::lock_guard<std::mutex> lk(m_);
    return url_;
  }

 private:
  std::mutex m_;
  std::string url_;
};

// Nothing listens there: connections are refused.
const char* const kDeadUrl = "ws://127.0.0.1:1/ws/chat";

wacore::ClientOptions optionsFor(wa_test::FakeWaServer& server, Target& target) {
  target.set(server.url());
  wacore::ClientOptions o;
  o.fetchVersion = false;
  o.configure = [&server, &target](wa::auth::Config& cfg) {
    cfg.waWebSocketUrl = target.get();
    cfg.noiseCertRootKey = server.rootKey();
    cfg.connectTimeoutMs = 5'000;
    cfg.shouldSyncHistoryMessage = [](const proto::Message_HistorySyncNotification&) { return false; };
  };
  // Enough pre-keys on the "server": no upload of 812 keys on every login.
  server.iqHook = [](const BinaryNode& n) -> std::optional<std::vector<BinaryNode>> {
    if (binary::attrOr(n, "xmlns") == "encrypt" && binary::getChild(n, "count"))
      return std::vector<BinaryNode>{binary::node("count", {{"value", "200"}})};
    return std::nullopt;
  };
  return o;
}

BinaryNode streamError(int code) {
  return BinaryNode{"stream:error", {{"code", std::to_string(code)}}, std::monostate{}};
}

// The `type` of each presence of our own the server got (<presence name type>).
std::vector<std::string> ownPresences(wa_test::FakeWaServer& server) {
  std::lock_guard<std::mutex> lk(server.mtx_);
  std::vector<std::string> out;
  for (const BinaryNode& n : server.received)
    if (n.tag == "presence" && !binary::attrOr(n, "type").empty() && binary::attrOr(n, "to").empty())
      out.push_back(binary::attrOr(n, "type"));
  return out;
}

bool waitUntil(const std::function<bool()>& f, std::chrono::milliseconds timeout = 30s) {
  const auto end = std::chrono::steady_clock::now() + timeout;
  while (std::chrono::steady_clock::now() < end) {
    if (f()) return true;
    std::this_thread::sleep_for(20ms);
  }
  return f();
}

bool gotLogoutNode(wa_test::FakeWaServer& server, std::chrono::seconds t = 10s) {
  return server
      .waitForNode(
          [](const BinaryNode& n) {
            const BinaryNode* r = binary::getChild(n, "remove-companion-device");
            return n.tag == "iq" && r && binary::attrOr(*r, "reason") == "user_initiated";
          },
          t)
      .has_value();
}

int logoutNodes(wa_test::FakeWaServer& server) {
  std::lock_guard<std::mutex> lk(server.mtx_);
  int n = 0;
  for (const BinaryNode& node : server.received)
    if (node.tag == "iq" && binary::getChild(node, "remove-companion-device")) ++n;
  return n;
}

// A "server" that answers the client hello with garbage (a captive portal, a
// broken proxy): every Noise handshake with it fails.
class JunkServer {
 public:
  JunkServer() : port_(freePort()), ws_(port_, "127.0.0.1") {
    ws_.setOnClientMessageCallback(
        [](std::shared_ptr<ix::ConnectionState>, ix::WebSocket& ws, const ix::WebSocketMessagePtr& msg) {
          if (msg->type == ix::WebSocketMessageType::Message) ws.sendBinary(std::string("\x00\x00\x03" "abc", 6));
        });
    ok_ = ws_.listen().first;
    if (ok_) ws_.start();
  }
  ~JunkServer() {
    if (ok_) ws_.stop();
  }
  bool ok() const { return ok_; }
  std::string url() const { return "ws://127.0.0.1:" + std::to_string(port_) + "/ws/chat"; }

 private:
  static int freePort() {
    wa::net::sock::startup();
    int fd = static_cast<int>(::socket(AF_INET, SOCK_STREAM, 0));
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t len = sizeof(a);
    ::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a));
    ::getsockname(fd, reinterpret_cast<sockaddr*>(&a), &len);
    nettest::closeSock(fd);
    return static_cast<int>(ntohs(a.sin_port));
  }

  int port_;
  ix::WebSocketServer ws_;
  bool ok_ = false;
};

// What an unreadable store leaves beside store.db (Store::Store moves it aside).
std::vector<fs::path> writeMovedAsideStores(const fs::path& dir) {
  std::vector<fs::path> out;
  for (const char* name : {"store.db.corrupt-1700000000", "store.db.corrupt-1700000000-wal",
                           "store.db.corrupt-1700000000-shm", "store.db.corrupt-1700000500-journal"}) {
    std::ofstream(dir / name, std::ios::binary) << "old history";
    out.push_back(dir / name);
  }
  return out;
}

}  // namespace

// =================================================================== Policy

TEST(Policy, BackoffGrowsAndCaps) {
  using wacore::policy::backoffMs;
  EXPECT_EQ(backoffMs(0), 0);
  EXPECT_EQ(backoffMs(1), 1000);
  EXPECT_EQ(backoffMs(2), 2000);
  EXPECT_EQ(backoffMs(3), 4000);
  EXPECT_EQ(backoffMs(6), 32000);
  EXPECT_EQ(backoffMs(7), 60000);
  EXPECT_EQ(backoffMs(100), 60000);
}

TEST(Policy, SessionGoneWipesWithItsReason) {
  std::set<std::string> texts;
  for (int r : {401, 403, 411, 419}) {
    Input in;
    in.reason = r;
    in.exit = true;
    in.paired = true;
    const Decision d = wacore::policy::decide(in);
    EXPECT_EQ(d.kind, Decision::Wipe) << r;
    EXPECT_FALSE(d.error.empty()) << r;
    EXPECT_FALSE(d.resetAuth) << r;
    texts.insert(d.error);
  }
  // 401 (unlinked on the phone), 403 (account refused), 411/419 (session invalid).
  EXPECT_EQ(texts.size(), 3u);
}

TEST(Policy, RefusedRegistrationBacksOffThenStops) {
  // A wipe code on a connection that was never paired: a new identity and a
  // pause, not a tight loop of handshakes and store wipes.
  Input in;
  in.reason = 403;
  in.exit = true;
  in.paired = false;
  Decision d = wacore::policy::decide(in);
  EXPECT_EQ(d.kind, Decision::Reconnect);
  EXPECT_TRUE(d.resetAuth);
  EXPECT_EQ(d.delayMs, 1000);
  EXPECT_EQ(d.counter, Decision::Refusal);
  in.refusals = 1;
  EXPECT_EQ(wacore::policy::decide(in).delayMs, 2000);
  in.refusals = wacore::policy::kMaxRefusals - 1;
  d = wacore::policy::decide(in);
  EXPECT_EQ(d.kind, Decision::Stop);
  EXPECT_TRUE(d.resetAuth);
  EXPECT_FALSE(d.softStop);
}

TEST(Policy, ReplacedStops) {
  Input in;
  in.reason = 440;
  in.exit = true;
  in.paired = true;
  const Decision d = wacore::policy::decide(in);
  EXPECT_EQ(d.kind, Decision::Stop);
  EXPECT_FALSE(d.softStop);  // only the person ends it, not resume or the network
  EXPECT_FALSE(d.error.empty());
}

TEST(Policy, RestartAfterPairingIsImmediate) {
  Input in;
  in.reason = 515;
  in.paired = true;
  in.failures = 5;
  const Decision d = wacore::policy::decide(in);
  EXPECT_EQ(d.kind, Decision::Reconnect);
  EXPECT_EQ(d.delayMs, 0);
  EXPECT_EQ(d.counter, Decision::None);
}

TEST(Policy, VersionRejectedRefetchesAndBacksOff) {
  for (bool paired : {true, false}) {
    Input in;
    in.reason = 405;
    in.exit = true;  // BaileysCPP gives up on 405; we never do
    in.paired = paired;
    Decision d = wacore::policy::decide(in);
    EXPECT_EQ(d.kind, Decision::Reconnect);
    EXPECT_TRUE(d.refetchVersion);
    EXPECT_EQ(d.delayMs, 1000);
    EXPECT_EQ(d.counter, Decision::Failure);
    in.failures = 10;
    EXPECT_EQ(wacore::policy::decide(in).delayMs, 60000);
  }
}

TEST(Policy, LostConnectionBacksOffNeverZero) {
  Input in;
  in.reason = 428;
  in.paired = true;
  Decision d = wacore::policy::decide(in);
  EXPECT_EQ(d.kind, Decision::Reconnect);
  EXPECT_EQ(d.delayMs, 1000);  // the first drop after an open waits a second, not 0
  EXPECT_TRUE(d.error.empty());
  in.failures = 2;
  EXPECT_EQ(wacore::policy::decide(in).delayMs, 4000);
  // An exception inside an attempt (reason 0) is a failure like any other.
  Input boom;
  boom.error = "sqlite: disk I/O error";
  d = wacore::policy::decide(boom);
  EXPECT_EQ(d.kind, Decision::Reconnect);
  EXPECT_EQ(d.delayMs, 1000);
  // An unpaired connection dropped on the login page tries again too.
  Input login;
  login.reason = 428;
  login.paired = false;
  EXPECT_EQ(wacore::policy::decide(login).kind, Decision::Reconnect);
}

TEST(Policy, ExpiredQrStopsWhileNobodyLooks) {
  Input in;
  in.reason = 408;
  in.exit = true;  // "QR refs attempts ended"
  in.paired = false;
  in.foreground = true;
  Decision d = wacore::policy::decide(in);
  EXPECT_EQ(d.kind, Decision::Reconnect);  // fresh codes at once
  EXPECT_EQ(d.delayMs, 0);
  EXPECT_EQ(d.counter, Decision::QrRound);
  in.qrRounds = wacore::policy::kMaxQrRounds - 1;
  d = wacore::policy::decide(in);
  EXPECT_EQ(d.kind, Decision::Stop);
  EXPECT_TRUE(d.softStop);
  in.qrRounds = 0;
  in.foreground = false;
  d = wacore::policy::decide(in);
  EXPECT_EQ(d.kind, Decision::Stop);
  EXPECT_TRUE(d.softStop);
  // A Noise handshake timeout (408, Reconnect) is a dropped connection.
  Input timeout;
  timeout.reason = 408;
  timeout.paired = false;
  EXPECT_EQ(wacore::policy::decide(timeout).kind, Decision::Reconnect);
  EXPECT_EQ(wacore::policy::decide(timeout).delayMs, 1000);
}

TEST(Policy, FailedHandshakeRetriesBounded) {
  Input in;
  in.reason = 500;
  in.exit = true;
  in.error = "noise handshake failed: invalid server hello";
  in.paired = true;
  Decision d = wacore::policy::decide(in);
  EXPECT_EQ(d.kind, Decision::Reconnect);
  EXPECT_EQ(d.delayMs, 1000);
  EXPECT_EQ(d.counter, Decision::Handshake);
  in.handshakeFailures = wacore::policy::kMaxHandshakeFailures - 1;
  in.failures = 4;
  d = wacore::policy::decide(in);
  EXPECT_EQ(d.kind, Decision::Stop);
  // Other ends BaileysCPP makes final stay final.
  Input pairing;
  pairing.reason = 500;
  pairing.exit = true;
  pairing.error = "error in pairing: hmac mismatch";
  EXPECT_EQ(wacore::policy::decide(pairing).kind, Decision::Stop);
}

TEST(Policy, PairedIsRegisteredNotMe) {
  wa::auth::AuthCreds c = wa::auth::initAuthCreds();
  EXPECT_FALSE(wacore::policy::isPaired(c));
  EXPECT_FALSE(wacore::policy::isPairingLeftover(c));
  c.me = wa::auth::Me{.id = "79001234567@s.whatsapp.net", .name = "~"};  // requestPairingCode
  EXPECT_FALSE(wacore::policy::isPaired(c));
  EXPECT_TRUE(wacore::policy::isPairingLeftover(c));
  wa::auth::AuthCreds r = c;
  r.registered = true;
  EXPECT_TRUE(wacore::policy::isPaired(r));
  EXPECT_FALSE(wacore::policy::isPairingLeftover(r));
  // Any trace of a pair-success or a login counts (auth folders where
  // `registered` was never written).
  wa::auth::AuthCreds a = c;
  a.account = wa::Bytes{1, 2, 3};
  EXPECT_TRUE(wacore::policy::isPaired(a));
  wa::auth::AuthCreds l = c;
  l.me->lid = "123456789:12@lid";
  EXPECT_TRUE(wacore::policy::isPaired(l));
  wa::auth::AuthCreds s = c;
  s.signalIdentities.push_back(wa::auth::SignalIdentity{"79001234567:12@s.whatsapp.net", 0, {}});
  EXPECT_TRUE(wacore::policy::isPaired(s));
}

// ================================================================== Pairing

TEST(Pairing, LeftoverIsNotRegistered) {
  const fs::path dir = testDir();
  writeCreds(dir, false, "79001234567@s.whatsapp.net", "~");
  wacore::Client c(dir, wacore::ClientOptions{});
  EXPECT_FALSE(c.registered());
  EXPECT_EQ(c.me(), "null");

  // Through the C API as the app sees it at start (App::navigateFirst).
  wa_client* api = wa_client_create(dir.string().c_str(), "{}");
  ASSERT_NE(api, nullptr);
  EXPECT_EQ(wa_client_is_registered(api), 0);
  int len = 0;
  char* me = wa_get_me(api, &len);
  ASSERT_NE(me, nullptr);
  EXPECT_STREQ(me, "null");
  wa_free(me);
  wa_client_destroy(api);
}

TEST(Pairing, PairedCredsAreRegistered) {
  const fs::path dir = testDir();
  writePaired(dir);
  wacore::Client c(dir, wacore::ClientOptions{});
  EXPECT_TRUE(c.registered());
  wacore::JsonIn me(c.me().c_str());
  EXPECT_EQ(me.str("jid"), "15551234567@s.whatsapp.net");
  EXPECT_EQ(me.str("name"), "Test");
}

TEST(Pairing, CodeRefusedWhenPairedAndCredsKept) {
  const fs::path dir = testDir();
  writePaired(dir);
  const std::string before = readFile(dir / "auth" / "creds.json");
  wacore::Client c(dir, wacore::ClientOptions{});
  try {
    c.requestPairingCode("+7 900 123-45-67");
    FAIL() << "a paired account asked for a pairing code";
  } catch (const std::exception& e) {
    EXPECT_STREQ(e.what(), "already logged in");
  }
  EXPECT_EQ(readFile(dir / "auth" / "creds.json"), before);  // our own creds.me untouched
  EXPECT_THROW(c.requestPairingCode("12345"), std::runtime_error);  // fewer than 7 digits
}

TEST(Pairing, LeftoverRegistersAgain) {
  // An unfinished pairing-code attempt must not turn the next connection into
  // a login for an account that was never linked.
  const fs::path dir = testDir();
  writeCreds(dir, false, "79001234567@s.whatsapp.net", "~");
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::Client c(dir, optionsFor(server, target));
  Watcher w(c);
  c.start();
  ASSERT_GE(w.find([](const Event& e) { return e.type == "qr"; }), 0);
  {
    std::lock_guard<std::mutex> lk(server.mtx_);
    EXPECT_TRUE(server.registration.has_value());
    EXPECT_FALSE(server.login.has_value());
  }
  EXPECT_GE(w.log("pairing did not complete: new registration"), 0);
  EXPECT_EQ(readFile(dir / "auth" / "creds.json").find("~"), std::string::npos);
  EXPECT_FALSE(c.registered());
}

TEST(Pairing, CodeWaitsForTheFirstQr) {
  const fs::path dir = testDir();
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::Client c(dir, optionsFor(server, target));
  Watcher w(c);
  c.start();
  // Asked at once, before the code screen: it waits for this connection's QR.
  const std::string code = c.requestPairingCode("79001234567");
  EXPECT_EQ(code.size(), 8u);
  EXPECT_GE(w.find([](const Event& e) { return e.type == "qr"; }, 0, 1s), 0);
  ASSERT_TRUE(server
                  .waitForNode([](const BinaryNode& n) {
                    const BinaryNode* r = binary::getChild(n, "link_code_companion_reg");
                    return n.tag == "iq" && r != nullptr;
                  })
                  .has_value());
  EXPECT_FALSE(c.registered());  // creds.me is set now, and still nothing is paired
  EXPECT_EQ(c.me(), "null");
}

// ===================================================================== Loop

TEST(Loop, ReplacedStaysClosedUntilAsked) {
  const fs::path dir = testDir();
  writePaired(dir);
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::Client c(dir, optionsFor(server, target));
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  // Asked while connected (resume, refresh, a proxy change): nothing is
  // left set for later.
  c.reconnectNow();
  c.networkUp();
  const size_t m = w.mark();
  server.deliver(streamError(440));
  const int closed = w.state("closed", m);
  ASSERT_GE(closed, 0);
  EXPECT_EQ(w.at(closed).reason, 440);
  const size_t after = w.mark();
  // Resume, the network, the window: none takes the session back.
  c.networkUp();
  c.setForeground(false, true);
  c.setForeground(true, true);
  EXPECT_LT(w.state("connecting", after, 2500ms), 0);
  // The person asks.
  c.reconnectNow();
  EXPECT_GE(w.state("connecting", after, 5s), 0);
  EXPECT_GE(w.state("open", after), 0);
}

TEST(Loop, DropBacksOffFromOneSecondAndNetworkUpCutsItShort) {
  const fs::path dir = testDir();
  writePaired(dir);
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::Client c(dir, optionsFor(server, target));
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);

  size_t m = w.mark();
  server.deliver(BinaryNode{"xmlstreamend", {}, std::monostate{}});
  EXPECT_GE(w.log("-> reconnect in 1000 ms", m), 0);  // never at once after a drop
  const int waiting = w.state("waiting", m);
  ASSERT_GE(waiting, 0);
  EXPECT_EQ(w.at(waiting).reason, 428);
  ASSERT_GE(w.state("open", m), 0);

  // WhatsApp unreachable: 1 s, 2 s, 4 s ...
  target.set(kDeadUrl);
  m = w.mark();
  server.deliver(BinaryNode{"xmlstreamend", {}, std::monostate{}});
  ASSERT_GE(w.log("-> reconnect in 4000 ms", m, 60s), 0);
  // The network is back: no waiting out the 4 s.
  target.set(server.url());
  const size_t net = w.mark();
  const auto t0 = std::chrono::steady_clock::now();
  c.networkUp();
  ASSERT_GE(w.state("open", net, 10s), 0);
  EXPECT_LT(std::chrono::steady_clock::now() - t0, 3500ms);
  // The run of failures ended with the open: the next drop waits 1 s again.
  m = w.mark();
  server.deliver(BinaryNode{"xmlstreamend", {}, std::monostate{}});
  EXPECT_GE(w.log("-> reconnect in 1000 ms", m), 0);
}

TEST(Loop, VersionRejectedRetries) {
  const fs::path dir = testDir();
  writePaired(dir);
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::Client c(dir, optionsFor(server, target));
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  const size_t m = w.mark();
  server.deliver(streamError(405));
  const int waiting = w.state("waiting", m);
  ASSERT_GE(waiting, 0);
  EXPECT_EQ(w.at(waiting).reason, 405);
  EXPECT_GE(w.state("open", m), 0);
  EXPECT_EQ(w.count("state", "closed", m), 0);
}

TEST(Loop, UnlinkedOnThePhoneWipes) {
  const fs::path dir = testDir();
  writePaired(dir);
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::Client c(dir, optionsFor(server, target));
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  const size_t m = w.mark();
  server.deliver(BinaryNode{"failure", {{"reason", "401"}}, std::monostate{}});
  const int out = w.state("logged_out", m);
  ASSERT_GE(out, 0);
  EXPECT_EQ(w.at(out).reason, 401);
  EXPECT_EQ(w.at(out).error, "logged out on the phone");
  EXPECT_FALSE(c.registered());
  // Fresh codes at once.
  EXPECT_GE(w.find([](const Event& e) { return e.type == "qr"; }, static_cast<size_t>(out)), 0);
}

TEST(Loop, LogoutWhenOpenTellsWhatsApp) {
  const fs::path dir = testDir();
  writePaired(dir);
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::Client c(dir, optionsFor(server, target));
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  const size_t m = w.mark();
  EXPECT_EQ(c.logout(), 0);
  EXPECT_TRUE(gotLogoutNode(server));
  const int out = w.state("logged_out", m, 5s);
  ASSERT_GE(out, 0);
  EXPECT_EQ(w.at(out).error, "logout");
  EXPECT_FALSE(c.registered());
  EXPECT_GE(w.find([](const Event& e) { return e.type == "qr"; }, static_cast<size_t>(out)), 0);
}

TEST(Loop, LogoutWhileClosedConnectsFirst) {
  const fs::path dir = testDir();
  writePaired(dir);
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::Client c(dir, optionsFor(server, target));
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  server.deliver(streamError(440));
  ASSERT_GE(w.state("closed"), 0);
  const size_t m = w.mark();
  // Not connected: connect to tell the phone, then log out - with no "open"
  // for the app (no group sync, no presence).
  EXPECT_EQ(c.logout(), 0);
  EXPECT_TRUE(gotLogoutNode(server));
  const int out = w.state("logged_out", m, 5s);
  ASSERT_GE(out, 0);
  EXPECT_EQ(w.at(out).error, "logout");
  EXPECT_EQ(w.count("state", "open", m), 0);
  EXPECT_FALSE(c.registered());
}

TEST(Loop, LogoutOfflineGivesUpAndSaysSo) {
  const fs::path dir = testDir();
  writePaired(dir);
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::ClientOptions o = optionsFor(server, target);
  o.logoutConnectMs = 1500;
  target.set(kDeadUrl);
  wacore::Client c(dir, o);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("waiting"), 0);
  const size_t m = w.mark();
  const auto t0 = std::chrono::steady_clock::now();
  EXPECT_EQ(c.logout(), 1);  // wiped here only: the phone still lists the device
  EXPECT_LT(std::chrono::steady_clock::now() - t0, 20s);
  const int out = w.state("logged_out", m, 5s);
  ASSERT_GE(out, 0);
  EXPECT_EQ(w.at(out).error, "logout-local");
  EXPECT_FALSE(c.registered());
  EXPECT_GE(w.log("logged out here only", m), 0);
}

// The connection drops on the remove-companion-device itself. BaileysCPP
// (patch 0018) ends a socket whose logout request is out as 401 whatever
// closes it, so this is a logout told to WhatsApp at once - not a 428 that
// reconnects with the session kept, logs out again into the same drop and
// ends in a local wipe at the deadline.
TEST(Loop, LogoutStandsWhenTheConnectionDropsOnIt) {
  const fs::path dir = testDir();
  writePaired(dir);
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::Client c(dir, optionsFor(server, target));
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  {
    std::lock_guard<std::mutex> lk(server.mtx_);
    server.closeHook = [](const BinaryNode& n) {
      return n.tag == "iq" && binary::getChild(n, "remove-companion-device") != nullptr;
    };
  }
  const size_t m = w.mark();
  const auto t0 = std::chrono::steady_clock::now();
  EXPECT_EQ(c.logout(), 0);
  EXPECT_LT(std::chrono::steady_clock::now() - t0, 10s);
  EXPECT_TRUE(gotLogoutNode(server));
  const int out = w.state("logged_out", m, 5s);
  ASSERT_GE(out, 0);
  EXPECT_EQ(w.at(out).error, "logout");
  EXPECT_EQ(w.count("state", "waiting", m), 0);  // no reconnect in between
  EXPECT_FALSE(c.registered());
  {
    std::lock_guard<std::mutex> lk(server.mtx_);
    server.closeHook = nullptr;
  }
}

// Connected only to log out, the request out but not answered when
// logoutConnectMs runs out: Client::logout ends that connection, and as the
// request is out, the close is 401 - told (0), as BaileysCPP's own 10 s
// without an answer would have it. Only a request that never went out is a
// local wipe (LogoutOfflineGivesUpAndSaysSo).
TEST(Loop, LogoutDeadlineWithTheRequestOutIsTold) {
  const fs::path dir = testDir();
  writePaired(dir);
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::ClientOptions o = optionsFor(server, target);
  o.logoutConnectMs = 4000;
  wacore::Client c(dir, o);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  server.deliver(streamError(440));
  ASSERT_GE(w.state("closed"), 0);
  {
    std::lock_guard<std::mutex> lk(server.mtx_);
    server.ignoreHook = [](const BinaryNode& n) {
      return n.tag == "iq" && binary::getChild(n, "remove-companion-device") != nullptr;
    };
  }
  const size_t m = w.mark();
  const auto t0 = std::chrono::steady_clock::now();
  EXPECT_EQ(c.logout(), 0);
  EXPECT_LT(std::chrono::steady_clock::now() - t0, 9s);  // the deadline, not BaileysCPP's 10 s
  EXPECT_TRUE(gotLogoutNode(server));
  const int out = w.state("logged_out", m, 5s);
  ASSERT_GE(out, 0);
  EXPECT_EQ(w.at(out).error, "logout");
  EXPECT_EQ(w.count("state", "open", m), 0);
  EXPECT_FALSE(c.registered());
  {
    std::lock_guard<std::mutex> lk(server.mtx_);
    server.ignoreHook = nullptr;
  }
}

TEST(Loop, PresenceFollowsTheForeground) {
  const fs::path dir = testDir();
  writePaired(dir);
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::Client c(dir, optionsFor(server, target));
  Watcher w(c);
  c.setForeground(false, true);  // in the background from the start
  c.start();
  ASSERT_GE(w.state("open"), 0);
  // BaileysCPP's own presence on open carries it: not "available".
  ASSERT_TRUE(waitUntil([&] { return ownPresences(server).size() == 1; }));
  EXPECT_EQ(ownPresences(server), (std::vector<std::string>{"unavailable"}));
  c.setForeground(true, true);
  ASSERT_TRUE(waitUntil([&] { return ownPresences(server).size() == 2; }));
  c.setForeground(true, true);   // no change: nothing sent
  c.setForeground(true, false);  // the setting off: never "online"
  ASSERT_TRUE(waitUntil([&] { return ownPresences(server).size() == 3; }));
  c.setForeground(false, false);
  std::this_thread::sleep_for(300ms);
  EXPECT_EQ(ownPresences(server), (std::vector<std::string>{"unavailable", "available", "unavailable"}));

  // Every new connection sends the current one again.
  c.setForeground(true, true);
  ASSERT_TRUE(waitUntil([&] { return ownPresences(server).size() == 4; }));
  const size_t m = w.mark();
  server.deliver(BinaryNode{"xmlstreamend", {}, std::monostate{}});
  ASSERT_GE(w.state("open", m), 0);
  ASSERT_TRUE(waitUntil([&] { return ownPresences(server).size() == 5; }));
  EXPECT_EQ(ownPresences(server).back(), "available");
}

TEST(Loop, QrStopsWhileNobodyLooks) {
  const fs::path dir = testDir();
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::ClientOptions o = optionsFor(server, target);
  auto base = o.configure;
  o.configure = [base](wa::auth::Config& cfg) {
    base(cfg);
    cfg.qrTimeoutMs = 150;  // two refs: the round is over in ~0.3 s
  };
  wacore::Client c(dir, o);
  Watcher w(c);
  c.setForeground(false, true);
  c.start();
  const int closed = w.state("closed");
  ASSERT_GE(closed, 0);
  EXPECT_EQ(w.at(closed).reason, 408);
  EXPECT_EQ(w.at(closed).error, "QR code expired");
  const size_t m = w.mark();
  EXPECT_LT(w.state("connecting", m, 1500ms), 0);  // no codes for nobody
  c.networkUp();                                    // not a reason either
  EXPECT_LT(w.state("connecting", m, 500ms), 0);
  c.setForeground(true, true);  // someone looks
  EXPECT_GE(w.state("connecting", m, 5s), 0);
  EXPECT_GE(w.find([](const Event& e) { return e.type == "qr"; }, m), 0);
}

TEST(Loop, QrRoundsWhileInFrontAreBounded) {
  const fs::path dir = testDir();
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::ClientOptions o = optionsFor(server, target);
  auto base = o.configure;
  o.configure = [base](wa::auth::Config& cfg) {
    base(cfg);
    cfg.qrTimeoutMs = 150;
  };
  wacore::Client c(dir, o);
  Watcher w(c);
  c.start();
  const int closed = w.state("closed");
  ASSERT_GE(closed, 0);
  EXPECT_EQ(w.at(closed).reason, 408);
  // A connection per round: new codes at once, then the page waits for a tap.
  EXPECT_EQ(w.count("state", "connecting"), 1 + wacore::policy::kMaxQrRounds);
  const size_t m = w.mark();
  c.reconnectNow();
  EXPECT_GE(w.state("connecting", m, 5s), 0);
}

TEST(Loop, ExceptionInsideTheLoopIsRetried) {
  const fs::path dir = testDir();
  writePaired(dir);
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::ClientOptions o = optionsFor(server, target);
  auto base = o.configure;
  auto calls = std::make_shared<std::atomic<int>>(0);
  o.configure = [base, calls](wa::auth::Config& cfg) {
    if ((*calls)++ == 0) throw std::runtime_error("boom");
    base(cfg);
  };
  wacore::Client c(dir, o);
  Watcher w(c);
  c.start();
  const int waiting = w.state("waiting");
  ASSERT_GE(waiting, 0);
  EXPECT_EQ(w.at(waiting).error, "boom");
  EXPECT_GE(w.state("open", static_cast<size_t>(waiting)), 0);
}

TEST(Loop, GarbledServerHelloIsRetried) {
  // A "server" that answers the client hello with garbage (a captive portal,
  // a broken proxy): the handshake fails, and the loop tries again.
  JunkServer junk;
  ASSERT_TRUE(junk.ok());

  const fs::path dir = testDir();
  writePaired(dir);
  wacore::ClientOptions o;
  o.fetchVersion = false;
  o.configure = [url = junk.url()](wa::auth::Config& cfg) {
    cfg.waWebSocketUrl = url;
    cfg.connectTimeoutMs = 5'000;
  };
  wacore::Client c(dir, o);
  Watcher w(c);
  c.start();
  const int waiting = w.state("waiting");
  ASSERT_GE(waiting, 0);
  EXPECT_EQ(w.at(waiting).reason, 500);
  EXPECT_EQ(w.at(waiting).error.rfind("noise handshake failed", 0), 0u) << w.at(waiting).error;
  EXPECT_EQ(w.count("state", "closed"), 0);
  EXPECT_GE(w.state("connecting", static_cast<size_t>(waiting), 5s), 0);  // and again
  c.stop();
}

// ================================================================== Review

TEST(Review, HandshakeStopIsNotADeadEnd) {
  // Five failed handshakes in a row stop the loop - the proxy or portal in
  // the way may stay - but the network coming back (or a resume, which the
  // app reports the same way) tries again; the window alone does not.
  {
    Input in;
    in.reason = 500;
    in.exit = true;
    in.error = "noise handshake failed: invalid server hello";
    in.paired = true;
    in.handshakeFailures = wacore::policy::kMaxHandshakeFailures - 1;
    const Decision d = wacore::policy::decide(in);
    EXPECT_EQ(d.kind, Decision::Stop);
    EXPECT_TRUE(d.networkStop);
    EXPECT_FALSE(d.softStop);
    Input replaced;
    replaced.reason = 440;
    replaced.exit = true;
    replaced.paired = true;
    EXPECT_FALSE(wacore::policy::decide(replaced).networkStop);  // 440 waits for the person only
  }

  JunkServer junk;
  ASSERT_TRUE(junk.ok());
  const fs::path dir = testDir();
  writePaired(dir);
  wacore::ClientOptions o;
  o.fetchVersion = false;
  o.configure = [url = junk.url()](wa::auth::Config& cfg) {
    cfg.waWebSocketUrl = url;
    cfg.connectTimeoutMs = 5'000;
  };
  wacore::Client c(dir, o);
  Watcher w(c);
  c.start();
  // 1 + 2 + 4 + 8 s of backoff between the five.
  const int closed = w.state("closed", 0, 60s);
  ASSERT_GE(closed, 0);
  EXPECT_EQ(w.at(closed).reason, 500);
  EXPECT_EQ(w.count("state", "connecting"), 1 + wacore::policy::kMaxHandshakeFailures);  // run() + each attempt
  const size_t m = w.mark();
  c.setForeground(false, true);
  c.setForeground(true, true);
  EXPECT_LT(w.state("connecting", m, 1500ms), 0);
  c.networkUp();
  EXPECT_GE(w.state("connecting", m, 5s), 0);
  c.stop();
}

TEST(Review, AuthStateNotMadeAfterAWipeIsRetried) {
  // A paired session is unlinked (401): auth\ is removed, and the new state
  // cannot be made at once (the folder still delete-pending under another
  // handle, a full disk). The wipe still completes, the next attempt is one
  // failed attempt - not a null state handed to a socket - and then the
  // state is made and fresh codes come.
  const fs::path dir = testDir();
  writePaired(dir);
  const std::vector<fs::path> aside = writeMovedAsideStores(dir);
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::ClientOptions o = optionsFor(server, target);
  auto calls = std::make_shared<std::atomic<int>>(0);
  o.beforeAuth = [calls] {
    const int n = ++*calls;  // 1: the constructor; 2: the reset of the wipe; 3: the next attempt
    if (n == 2 || n == 3) throw std::runtime_error("auth folder busy");
  };
  wacore::Client c(dir, o);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  const size_t m = w.mark();
  server.deliver(BinaryNode{"failure", {{"reason", "401"}}, std::monostate{}});
  const int out = w.state("logged_out", m);
  ASSERT_GE(out, 0);
  EXPECT_EQ(w.at(out).reason, 401);
  EXPECT_FALSE(c.registered());
  for (const fs::path& p : aside) EXPECT_FALSE(fs::exists(p)) << p;  // the wipe went on
  const int waiting = w.state("waiting", static_cast<size_t>(out));
  ASSERT_GE(waiting, 0);
  EXPECT_EQ(w.at(waiting).error, "auth folder busy");
  EXPECT_GE(w.find([](const Event& e) { return e.type == "qr"; }, static_cast<size_t>(waiting)), 0);
  EXPECT_GE(calls->load(), 4);
  EXPECT_FALSE(c.registered());
}

TEST(Review, LogoutTellsAConnectionThatOpenedMeanwhile) {
  // The connection opens between logout()'s look at it and its request: the
  // open saw no logout and opened for the app, logout() saw no open
  // connection. Nobody told WhatsApp, and the request stayed to wipe the
  // account at some later drop. Now logout() looks again.
  const fs::path dir = testDir();
  writePaired(dir);
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::ClientOptions o = optionsFor(server, target);
  o.logoutConnectMs = 5'000;
  o.logoutGraceMs = 2'000;
  Watcher* watch = nullptr;
  wacore::Client* client = nullptr;
  o.beforeLogoutRequest = [&] {
    const size_t m = watch->mark();
    target.set(server.url());
    client->networkUp();
    ASSERT_GE(watch->state("open", m, 10s), 0);
  };
  target.set(kDeadUrl);
  wacore::Client c(dir, o);
  client = &c;
  Watcher w(c);
  watch = &w;
  c.start();
  ASSERT_GE(w.state("waiting"), 0);
  const size_t m = w.mark();
  EXPECT_EQ(c.logout(), 0);  // WhatsApp was told
  EXPECT_TRUE(gotLogoutNode(server));
  const int out = w.state("logged_out", m, 5s);
  ASSERT_GE(out, 0);
  EXPECT_EQ(w.at(out).error, "logout");
  EXPECT_FALSE(c.registered());
  EXPECT_EQ(logoutNodes(server), 1);  // once, not by both sides
}

TEST(Review, LogoutGivenUpWipesNothingLater) {
  // A logout that could not finish (here: the loop is not running at all)
  // throws - and takes its request with it: the session that stays is not
  // wiped by the next connection.
  const fs::path dir = testDir();
  writePaired(dir);
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::ClientOptions o = optionsFor(server, target);
  o.logoutConnectMs = 300;
  o.logoutGraceMs = 300;
  wacore::Client c(dir, o);
  Watcher w(c);
  EXPECT_THROW(c.logout(), std::runtime_error);
  EXPECT_TRUE(c.registered());
  c.start();
  ASSERT_GE(w.state("open"), 0);
  std::this_thread::sleep_for(300ms);
  EXPECT_EQ(w.count("state", "logged_out"), 0);
  EXPECT_TRUE(c.registered());
  EXPECT_EQ(logoutNodes(server), 0);
}

TEST(Review, WipesTakeTheMovedAsideStores) {
  // store.db.corrupt-* hold the whole history of the account: unlinked on
  // the phone, or logged out here only, they go with it. Nothing else does.
  for (const bool unlinked : {true, false}) {
    SCOPED_TRACE(unlinked ? "401" : "logout-local");
    const fs::path dir = testDir();
    writePaired(dir);
    const std::vector<fs::path> aside = writeMovedAsideStores(dir);
    std::ofstream(dir / "store.db.corrupt", std::ios::binary) << "not one of them";
    wa_test::FakeWaServer server(wa_test::Scenario::Normal);
    Target target;
    wacore::ClientOptions o = optionsFor(server, target);
    o.logoutConnectMs = 1'500;
    if (!unlinked) target.set(kDeadUrl);
    wacore::Client c(dir, o);
    Watcher w(c);
    c.start();
    if (unlinked) {
      ASSERT_GE(w.state("open"), 0);
      server.deliver(BinaryNode{"failure", {{"reason", "401"}}, std::monostate{}});
    } else {
      ASSERT_GE(w.state("waiting"), 0);
      EXPECT_EQ(c.logout(), 1);
    }
    ASSERT_GE(w.state("logged_out"), 0);
    for (const fs::path& p : aside) EXPECT_FALSE(fs::exists(p)) << p;
    EXPECT_TRUE(fs::exists(dir / "store.db"));
    EXPECT_TRUE(fs::exists(dir / "store.db.corrupt"));
    c.stop();
  }
}

TEST(Review, WriteGuardForgetsWhatItKept) {
  // Events kept while the disk was full belong to the account that is wiped:
  // after clear() none is written into the next one's store.
  std::vector<std::string> reports;
  wacore::ingest::WriteGuard guard([&](const std::string& e) { reports.push_back(e); });
  bool full = true;
  std::vector<int> written;
  auto event = [&](int n) {
    return [&, n] {
      if (full) throw wacore::StoreError(13, "database or disk is full");
      written.push_back(n);
    };
  };
  for (int n = 1; n <= 3; ++n)
    guard.run("event", event(n), [&, n] { return wacore::ingest::WriteGuard::Copy{event(n), 64}; });
  EXPECT_EQ(guard.pending(), 3u);
  guard.clear();
  EXPECT_EQ(guard.pending(), 0u);
  full = false;
  guard.run("event", event(4), [&] { return wacore::ingest::WriteGuard::Copy{event(4), 64}; });
  EXPECT_EQ(written, (std::vector<int>{4}));  // only the new account's
  EXPECT_EQ(reports, (std::vector<std::string>{"full", ""}));  // the recovery is still said
}

// ========================================================== Review, round 2

TEST(Review, AWipeThatFailedIsDoneBeforeAnythingElse) {
  // WhatsApp was told (401), but store.db could not be emptied (a full
  // phone): auth\ is gone already. logout() gives up waiting and says so -
  // but the request is not dropped with a wipe half done: the loop wipes
  // again after its backoff, connects nowhere meanwhile (no new pairing on
  // top of the old account's store), and once the wipe is done says
  // logged_out, as told.
  const fs::path dir = testDir();
  writePaired(dir);
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::ClientOptions o = optionsFor(server, target);
  o.logoutConnectMs = 2'000;
  o.logoutGraceMs = 1'000;
  auto wipes = std::make_shared<std::atomic<int>>(0);
  o.beforeStoreWipe = [wipes] {
    if (++*wipes <= 3) throw wacore::StoreError(13, "database or disk is full");
  };
  wacore::Client c(dir, o);
  wacore::MessageRow r;
  r.chat = "79001111111@s.whatsapp.net";
  r.id = "OLD";
  r.ts = 1700000000;
  r.kind = "text";
  r.text = "the old account's";
  r.sender = r.chat;
  c.store().upsertMessage(r, false);
  Watcher w(c);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  const size_t m = w.mark();
  EXPECT_THROW(c.logout(), std::runtime_error);  // the wipe failed twice by then (backoff 1 s, 2 s)
  EXPECT_FALSE(c.registered());                  // auth\ went first
  EXPECT_GE(w.log("the wipe did not finish yet", m, 5s), 0);
  const int out = w.state("logged_out", m, 20s);
  ASSERT_GE(out, 0);
  EXPECT_EQ(w.at(out).error, "logout");  // told: the 401 came
  EXPECT_EQ(w.at(out).reason, 401);
  EXPECT_EQ(wipes->load(), 4);
  EXPECT_EQ(c.store().chatsJson(false, 0, 0, ""), "[]");
  const int qr = w.find([](const Event& e) { return e.type == "qr"; }, m, 0ms);
  EXPECT_TRUE(qr < 0 || qr > out) << "a connection before the wipe was done";
  c.stop();
}

TEST(Review, AFullDiskAtOpenIsTriedAgainByTheTimer) {
  // A store.db behind its schema on a full disk: the steps cannot run at
  // open ("full" at once). Nothing else writes: the guard's timer, armed at
  // the open, tries again - and once there is room, the steps run and ""
  // is said, with no event needed to find out.
  const fs::path dir = testDir();
  writePaired(dir);
  const fs::path db = dir / "store.db";
  { wacore::Store s(db); }
  {
    // Back to v1 (the released core's), the space of v2's tables given back.
    sqlite3* raw = nullptr;
    ASSERT_EQ(sqlite3_open(wacore::pathToUtf8(db).c_str(), &raw), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(raw, "DROP TABLE receipts; DROP TABLE gone; PRAGMA user_version=1; VACUUM;", nullptr,
                           nullptr, nullptr),
              SQLITE_OK);
    sqlite3_close(raw);
  }
  int64_t pages = 0;
  {
    sqlite3* raw = nullptr;
    ASSERT_EQ(sqlite3_open(wacore::pathToUtf8(db).c_str(), &raw), SQLITE_OK);
    sqlite3_stmt* st = nullptr;
    ASSERT_EQ(sqlite3_prepare_v2(raw, "PRAGMA page_count", -1, &st, nullptr), SQLITE_OK);
    ASSERT_EQ(sqlite3_step(st), SQLITE_ROW);
    pages = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    sqlite3_close(raw);
  }
  wa_test::FakeWaServer server(wa_test::Scenario::Normal);
  Target target;
  wacore::ClientOptions o = optionsFor(server, target);
  o.storeMaxPages = pages;
  o.storageRetryMs = 300;
  wacore::Client c(dir, o);
  Watcher w(c);
  auto storage = [](const std::string& error) {
    return [error](const Event& e) { return e.type == "storage" && e.error == error; };
  };
  ASSERT_GE(w.find(storage("full")), 0);  // said by the constructor
  EXPECT_LT(c.store().schemaVersion(), wacore::Store::kSchemaVersion);
  c.start();
  ASSERT_GE(w.state("open"), 0);
  std::this_thread::sleep_for(1s);  // the timer's probes: still no room
  const size_t m = w.mark();
  EXPECT_LT(w.find(storage(""), 0, 0ms), 0);
  c.store().limitPages(1 << 30);  // room again; no event comes
  const int back = w.find(storage(""), m, 15s);
  EXPECT_GE(back, 0);
  EXPECT_EQ(c.store().schemaVersion(), wacore::Store::kSchemaVersion);
  c.stop();
}

TEST(Review, ANewStoreOnAFullDiskMakesNoClient) {
  // The first start on a full phone: store.db cannot get even its tables. No
  // client (wa_client_create fails and says why), not one that fails every
  // read and every connection attempt for the rest of the session.
  const fs::path dir = testDir();
  wacore::ClientOptions o;
  o.fetchVersion = false;
  o.storeMaxPages = 1;
  try {
    wacore::Client c(dir, o);
    ADD_FAILURE() << "a client on a store without tables";
  } catch (const wacore::StoreError& e) {
    EXPECT_TRUE(e.full()) << e.what();
  }
  o.storeMaxPages = 0;
  wacore::Client c(dir, o);  // with room: made
  EXPECT_EQ(c.store().schemaVersion(), wacore::Store::kSchemaVersion);
}
