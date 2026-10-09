// The connection loop and the BaileysCPP events. Actions and media are in
// actions.cpp / media.cpp.
#include "client.h"

#include "net_config.h"
#include "policy.h"

#include <cstdlib>

namespace wacore {

namespace fs = std::filesystem;

Client::Client(fs::path dataDir, ClientOptions options) : dataDir_(std::move(dataDir)), options_(std::move(options)) {
  showOnline_ = options_.markOnline;
  // Embedded roots + LovitTls for BaileysCPP's net layer (once per process;
  // WSAStartup is the net layer's own business now).
  net::installNetworking();
  fs::create_directories(dataDir_);
  store_ = std::make_unique<Store>(dataDir_ / "store.db");
  auth_ = std::make_unique<wa::auth::MultiFileAuthState>(dataDir_ / "auth");

  const std::string& lvl = options_.logLevel;
  wa::log::setLevel(lvl == "trace"   ? wa::log::Level::Trace
                    : lvl == "debug" ? wa::log::Level::Debug
                    : lvl == "warn"  ? wa::log::Level::Warn
                    : lvl == "error" ? wa::log::Level::Error
                                     : wa::log::Level::Info);
  wa::log::setSink([this](wa::log::Level level, const std::string& msg) {
    static const char* names[] = {"trace", "debug", "info", "warn", "error", "silent"};
    Json j;
    j.obj().kv("type", "log").kv("level", names[static_cast<int>(level)]).kv("text", msg).end();
    events_.push(j.take());
  });
}

Client::~Client() {
  stop();
  wa::log::setSink({});
  events_.close();
}

// ------------------------------------------------------------- connection

void Client::state(const std::string& s, int reason, const std::string& error) {
  Json j;
  j.obj().kv("type", "state").kv("state", s).opt("reason", static_cast<int64_t>(reason)).opt("error", error).end();
  events_.push(j.take());
}

void Client::start() {
  std::lock_guard<std::mutex> lk(runMtx_);
  if (running_) return;
  if (runner_.joinable()) runner_.join();
  stopping_ = false;
  running_ = true;
  started_ = true;
  runner_ = std::thread([this] {
    try {
      run();
    } catch (const std::exception& e) {
      // run() catches every attempt; this is only the last barrier.
      state("closed", 0, e.what());
    }
    running_ = false;
  });
}

void Client::stop() {
  {
    std::lock_guard<std::mutex> lk(runMtx_);
    stopping_ = true;
  }
  runCv_.notify_all();
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    if (sock_) sock_->end(wa::socket::kConnectionClosed, "stopped", wa::socket::NextAction::Exit);
  }
  qrCv_.notify_all();
  if (runner_.joinable() && runner_.get_id() != std::this_thread::get_id()) runner_.join();
}

void Client::reconnectNow() {
  bool restart = false;
  {
    std::lock_guard<std::mutex> lk(runMtx_);
    // The person asked: the backoff starts over (Sup's login()) and the
    // current wait ends, whatever it is. Asked while connecting or
    // connected, nothing is left set for a later wait: such a flag used to
    // end the next 'closed' wait at once, and after a 440 that took the
    // session back from the other device.
    failures_ = qrRounds_ = refusals_ = handshakes_ = 0;
    if (wait_ != Wait::None) wake_ = true;
    restart = started_ && !running_ && !stopping_;  // the loop ended (it should not)
  }
  runCv_.notify_all();
  if (restart) start();
}

void Client::networkUp() {
  {
    std::lock_guard<std::mutex> lk(runMtx_);
    // Only a pending retry ("only ever a shortcut", Sup's networkUp()): the
    // network reports can be wrong, a 'closed' session stays closed (440 -
    // opened elsewhere), and a connection being made is left alone.
    if (wait_ != Wait::Backoff) return;
    failures_ = handshakes_ = 0;
    wake_ = true;
  }
  runCv_.notify_all();
}

void Client::setForeground(bool foreground, bool showOnline) {
  const bool was = foreground_.exchange(foreground);
  showOnline_ = showOnline;
  if (foreground && !was) {
    {
      std::lock_guard<std::mutex> lk(runMtx_);
      // QR codes stopped rotating while nobody looked: someone does now.
      if (wait_ == Wait::ClosedQr) {
        qrRounds_ = 0;
        wake_ = true;
      }
    }
    runCv_.notify_all();
  }
  schedulePresence();
}

void Client::schedulePresence() {
  std::lock_guard<std::mutex> lk(sockMtx_);
  if (!sock_ || !open_) return;  // the next connection's config carries it
  Socket* s = sock_.get();
  // On the socket's worker, behind what it has queued - BaileysCPP's own
  // presence on open included, so ours comes last. Pending tasks are dropped
  // with the socket: the raw pointer never outlives it.
  s->schedule(std::chrono::milliseconds(0), [this, s] { sendOwnPresence(*s); });
}

void Client::sendOwnPresence(Socket& s) {
  const bool want = wantOnline();
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    if (sock_.get() != &s || conn_.presence == want) return;
    conn_.presence = want;
  }
  try {
    s.sendPresenceUpdate(want ? "available" : "unavailable");
  } catch (const std::exception& e) {
    wa::log::warn(std::string("presence: ") + e.what());
  }
}

wa::auth::Config Client::makeConfig() {
  wa::auth::Config cfg;
  // tlsCaFile stays empty: the trust anchors compiled into LovitTls.dll (or
  // their PEM copy for mbedTLS), see net_config.cpp installNetworking().
  // The proxy as it is set now; a change applies from the next connection.
  cfg.agent = net::proxyFor(cfg.waWebSocketUrl);  // the WebSocket
  cfg.fetchAgent = net::proxyUrl();                // media, history and app-state blobs, link previews
  cfg.browser = options_.browser;
  // Online only while the app is in front and the person allows it (Sup:
  // a companion that is always "available" mutes the phone's own push
  // notifications). BaileysCPP sends this itself after every open, after its
  // init queries; a change while connected is sent by setForeground.
  cfg.markOnlineOnConnect = wantOnline();
  cfg.syncFullHistory = options_.syncFullHistory;
  if (options_.syncFullHistory)
    cfg.shouldSyncHistoryMessage = [](const proto::Message_HistorySyncNotification&) { return true; };
  cfg.emitOwnEvents = true;

  const std::string cached = store_->kvGet("waVersion");
  if (!cached.empty()) {
    int a = 0, b = 0, c = 0;
    if (std::sscanf(cached.c_str(), "%d.%d.%d", &a, &b, &c) == 3) cfg.version = {a, b, c};
  }

  cfg.getMessage = [this](const wa::WAMessageKey& key) -> std::optional<proto::Message> {
    auto blob = store_->messageProtoById(key.id);
    if (!blob) return std::nullopt;
    proto::WebMessageInfo info;
    if (!info.ParseFromString(*blob) || !info.has_message()) return std::nullopt;
    return info.message();
  };
  cfg.cachedGroupMetadata = [this](const std::string& jid) -> std::optional<wa::GroupMetadata> {
    std::lock_guard<std::mutex> lk(groupMtx_);
    auto it = groups_.find(jid);
    if (it == groups_.end()) return std::nullopt;
    return it->second;
  };
  if (options_.configure) options_.configure(cfg);  // tests: the fake server
  return cfg;
}

// WhatsApp refuses stale clients (405): take the current WA Web version
// before connecting, and keep it for when the fetch fails.
// At most twice a day: where WhatsApp is blocked the fetch only times out,
// and the first connection attempt should not wait for it.
void Client::refreshVersion(bool force) {
  if (!options_.fetchVersion) return;
  const std::string at = store_->kvGet("waVersionAt");
  const int64_t last = at.empty() ? 0 : std::atoll(at.c_str());
  if (!force && nowSeconds() - last < 12 * 3600) return;
  if (auto v = wa::socket::fetchLatestWaWebVersion("", 5, net::proxyUrl())) {
    store_->kvSet("waVersion", std::to_string((*v)[0]) + "." + std::to_string((*v)[1]) + "." +
                                   std::to_string((*v)[2]));
    store_->kvSet("waVersionAt", std::to_string(nowSeconds()));
  }
}

// The connection loop: one attempt after another, each close judged by
// policy::decide() (policy.h). Nothing that goes wrong inside an attempt ends
// the loop: it is one failed attempt, retried after the backoff.
void Client::run() {
  state("connecting");
  try {
    refreshVersion(false);
  } catch (const std::exception& e) {
    wa::log::warn(std::string("WA Web version: ") + e.what());
  }

  for (;;) {
    {
      std::lock_guard<std::mutex> lk(runMtx_);
      if (stopping_) break;
    }
    try {
      runOnce();
    } catch (const std::exception& e) {
      wa::log::warn(std::string("connection attempt failed: ") + e.what());
      int failures = 0;
      {
        std::lock_guard<std::mutex> lk(runMtx_);
        if (stopping_) break;
        failures = ++failures_;
      }
      state("waiting", 0, e.what());
      waitFor(Wait::Backoff, policy::backoffMs(failures));
    }
  }
  {
    std::lock_guard<std::mutex> lk(runMtx_);
    if (logout_.pending) {  // stopped in the middle of a logout
      logout_.pending = false;
      logout_.result = -1;
      logout_.done = logout_.id;
    }
  }
  runCv_.notify_all();
  state("stopped");
}

void Client::runOnce() {
  if (logoutExpired()) {
    // A logout that could not reach WhatsApp in time: only here.
    wipeAll();
    finishLogout(false, 0);
    return;
  }
  if (versionStale_) {
    versionStale_ = false;
    refreshVersion(true);
  }
  {
    // An unfinished pairing-code attempt left creds.me behind (BaileysCPP
    // writes it before anything is paired). BaileysCPP sends a login node
    // whenever creds.me is set, so the next connection would log in an
    // account that was never linked: register anew instead (Sup resets
    // auth.db after a pairing that did not complete). The store is kept.
    std::lock_guard<std::mutex> lk(authMtx_);
    if (auth_ && policy::isPairingLeftover(auth_->state().creds)) {
      wa::log::info("pairing did not complete: new registration");
      resetAuthLocked();
    }
  }

  std::shared_ptr<Socket> s;
  bool presence = false;
  {
    std::lock_guard<std::mutex> lk(authMtx_);
    wa::auth::Config cfg = makeConfig();
    presence = cfg.markOnlineOnConnect;
    s = std::shared_ptr<Socket>(wa::socket::makeWASocket(std::move(cfg), auth_->state()).release());
  }
  // However this attempt ends (an exception included), the socket is ended
  // and destroyed before the next one.
  struct Drop {
    Client& c;
    std::shared_ptr<Socket>& s;
    ~Drop() { c.dropSocket(s); }
  } drop{*this, s};

  hook(*s);
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    sock_ = s;
    open_ = false;
    conn_ = Conn{};
    conn_.presence = presence;
  }
  qrCv_.notify_all();
  state("connecting");
  {
    std::lock_guard<std::mutex> lk(runMtx_);
    if (stopping_) s->end(wa::socket::kConnectionClosed, "stopped", wa::socket::NextAction::Exit);
  }
  s->connect();
  const wa::socket::NextAction next = s->waitForClose();
  Conn seen;
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    seen = conn_;
  }
  const int reason = s->lastDisconnectReason().value_or(0);
  dropSocket(s);  // joins the socket's threads

  {
    std::lock_guard<std::mutex> lk(runMtx_);
    if (stopping_) return;
  }
  closed(reason, next == wa::socket::NextAction::Exit, seen);
}

void Client::dropSocket(std::shared_ptr<Socket>& s) {
  if (!s) return;
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    if (sock_ == s) {
      sock_.reset();
      open_ = false;
    }
  }
  qrCv_.notify_all();
  try {
    joinBackground();
    // A no-op for a closed socket; after an exception it ends the
    // connection, and the destructor joins the socket's threads.
    s->end(wa::socket::kConnectionClosed, "Connection Closed", wa::socket::NextAction::Exit);
  } catch (const std::exception& e) {
    wa::log::warn(std::string("socket cleanup: ") + e.what());
  }
  s.reset();
}

namespace {

const char* kindName(policy::Decision::Kind k) {
  switch (k) {
    case policy::Decision::Wipe: return "wipe";
    case policy::Decision::Stop: return "stop";
    default: return "reconnect";
  }
}

}  // namespace

// One connection ended: what decide() says, and the state the app sees.
void Client::closed(int reason, bool exit, const Conn& seen) {
  policy::Input in;
  in.reason = reason;
  in.exit = exit;
  in.error = seen.closeError;
  in.paired = registered();
  in.foreground = foreground_;
  bool logout = false;
  std::chrono::steady_clock::time_point logoutBy;
  {
    std::lock_guard<std::mutex> lk(runMtx_);
    // Reaching WhatsApp ends a run of failures (the backoff starts at 1 s
    // after the next drop); an open connection ends every run.
    if (seen.opened) failures_ = qrRounds_ = refusals_ = handshakes_ = 0;
    else if (seen.qrSeen) failures_ = refusals_ = handshakes_ = 0;
    in.failures = failures_;
    in.qrRounds = qrRounds_;
    in.refusals = refusals_;
    in.handshakeFailures = handshakes_;
    logout = logout_.pending;
    logoutBy = logout_.deadline;
  }
  const policy::Decision d = policy::decide(in);
  {
    std::lock_guard<std::mutex> lk(runMtx_);
    switch (d.counter) {
      case policy::Decision::Failure: ++failures_; break;
      case policy::Decision::QrRound: ++qrRounds_; break;
      case policy::Decision::Refusal: ++refusals_; break;
      case policy::Decision::Handshake:
        ++handshakes_;
        ++failures_;
        break;
      default: break;
    }
  }
  const std::string error = d.error.empty() ? seen.closeError : d.error;
  wa::log::info("closed " + std::to_string(reason) + (error.empty() ? std::string() : " (" + error + ")") + " -> " +
                kindName(d.kind) + (d.delayMs > 0 ? " in " + std::to_string(d.delayMs) + " ms" : std::string()));

  if (logout) {
    // Connected only to tell WhatsApp. 401 answers our remove-companion-
    // device (or the phone dropped us already): told. Whatever else ends the
    // session or the attempts, or the deadline, leaves the local wipe only.
    if (reason == wa::socket::kLoggedOut) {
      wipeAll();
      finishLogout(true, reason);
      return;
    }
    if (d.kind != policy::Decision::Reconnect || std::chrono::steady_clock::now() >= logoutBy) {
      wipeAll();
      finishLogout(false, reason);
      return;
    }
    if (d.refetchVersion) versionStale_ = true;
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(logoutBy - std::chrono::steady_clock::now());
    const int delay = std::min<int>(d.delayMs, static_cast<int>(std::max<int64_t>(0, left.count())));
    if (delay > 0) {
      state("waiting", reason, error);
      waitFor(Wait::Backoff, delay);
    }
    return;
  }

  if (d.resetAuth) resetAuth();
  if (d.refetchVersion) versionStale_ = true;
  switch (d.kind) {
    case policy::Decision::Wipe:
      // Removed from the phone's linked devices (401), or a session WhatsApp
      // no longer takes (403, 411, 419): start over with a new QR.
      wipeAll();
      state("logged_out", reason, d.error);
      return;
    case policy::Decision::Stop:
      state("closed", reason, error);
      waitFor(d.softStop ? Wait::ClosedQr : Wait::Closed, 0);
      return;
    case policy::Decision::Reconnect:
      if (d.delayMs > 0) {
        state("waiting", reason, error);
        waitFor(Wait::Backoff, d.delayMs);
      }
      return;
  }
}

// Waits until the wait is ended (wake_: only by a request this kind of wait
// takes), the loop stops, a pending logout's deadline passes or - Backoff -
// the delay is over.
void Client::waitFor(Wait kind, int delayMs) {
  using Clock = std::chrono::steady_clock;
  std::unique_lock<std::mutex> lk(runMtx_);
  if (stopping_) return;
  wait_ = kind;
  wake_ = false;
  const Clock::time_point until =
      kind == Wait::Backoff ? Clock::now() + std::chrono::milliseconds(delayMs) : Clock::time_point::max();
  for (;;) {
    if (stopping_ || wake_) break;
    const Clock::time_point now = Clock::now();
    if (kind == Wait::Backoff && now >= until) break;
    Clock::time_point next = until;
    if (logout_.pending) {
      // A logout wants a connection now: a 'closed' wait ends at once (one
      // asked while this close was being judged, too); a backoff between
      // logout attempts lasts until the deadline at most.
      if (kind != Wait::Backoff || now >= logout_.deadline) break;
      next = std::min(next, logout_.deadline);
    }
    if (next == Clock::time_point::max()) runCv_.wait(lk);
    else runCv_.wait_until(lk, next);
  }
  wait_ = Wait::None;
  wake_ = false;
}

void Client::resetAuthLocked() {
  auth_.reset();
  std::error_code ec;
  fs::remove_all(dataDir_ / "auth", ec);
  auth_ = std::make_unique<wa::auth::MultiFileAuthState>(dataDir_ / "auth");
}

void Client::resetAuth() {
  std::lock_guard<std::mutex> lk(authMtx_);
  resetAuthLocked();
}

void Client::wipeAll() {
  std::lock_guard<std::mutex> lk(authMtx_);
  // The session first: whatever fails after it, the device is unlinked here.
  resetAuthLocked();
  std::error_code ec;
  fs::remove_all(dataDir_ / "media", ec);
  fs::remove_all(dataDir_ / "avatars", ec);
  store_->wipe();
}

bool Client::logoutExpired() {
  std::lock_guard<std::mutex> lk(runMtx_);
  return logout_.pending && std::chrono::steady_clock::now() >= logout_.deadline;
}

void Client::finishLogout(bool told, int reason) {
  wa::log::info(told ? "logged out: WhatsApp was told"
                     : "logout: WhatsApp not reached; logged out here only (the phone still lists this device)");
  state("logged_out", reason, told ? "logout" : "logout-local");
  {
    std::lock_guard<std::mutex> lk(runMtx_);
    logout_.pending = false;
    logout_.result = told ? 0 : 1;
    logout_.done = logout_.id;
  }
  runCv_.notify_all();
}

std::shared_ptr<Socket> Client::socket() {
  std::lock_guard<std::mutex> lk(sockMtx_);
  if (!sock_ || !open_) throw std::runtime_error("not connected");
  return sock_;
}

void Client::background(std::function<void()> task) {
  std::lock_guard<std::mutex> lk(sockMtx_);
  tasks_.emplace_back([task = std::move(task)] {
    try {
      task();
    } catch (const std::exception& e) {
      wa::log::warn(std::string("background task: ") + e.what());
    }
  });
}

void Client::joinBackground() {
  std::vector<std::thread> tasks;
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    tasks.swap(tasks_);
  }
  for (auto& t : tasks) t.join();
}

bool Client::registered() {
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    if (sock_) return policy::isPaired(*sock_->credsView());
  }
  std::lock_guard<std::mutex> lk(authMtx_);
  return auth_ && policy::isPaired(auth_->state().creds);
}

std::string Client::requestPairingCode(const std::string& phone) {
  std::string digits;
  for (char c : phone)
    if (c >= '0' && c <= '9') digits += c;
  if (digits.size() < 7) throw std::runtime_error("enter the phone number with the country code");
  // BaileysCPP writes creds.me = {phone, "~"} before it asks: on a paired
  // socket that would replace our own "phone:device@" id, and the next login
  // would be built from it.
  if (registered()) throw std::runtime_error("already logged in");
  std::shared_ptr<Socket> s;
  {
    std::unique_lock<std::mutex> lk(sockMtx_);
    if (open_) throw std::runtime_error("already logged in");
    if (!(sock_ && conn_.qrSeen)) {
      // Asked before the code screen (connecting, waiting, closed): connect
      // now and ask on this connection's first QR (Sup asks on the next QR).
      lk.unlock();
      reconnectNow();
      lk.lock();
    }
    const bool ready = qrCv_.wait_for(lk, std::chrono::seconds(20), [this] {
      return open_ || (sock_ && conn_.qrSeen) || !running_;
    });
    if (open_) throw std::runtime_error("already logged in");
    if (!ready || !sock_ || !conn_.qrSeen) throw std::runtime_error("not connected: no QR code from WhatsApp yet");
    s = sock_;
  }
  return s->requestPairingCode(digits);
}

int Client::logout() {
  std::shared_ptr<Socket> open;
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    if (open_) open = sock_;
  }
  if (!open && !registered()) {
    // Never paired: nothing to tell WhatsApp.
    stop();
    wipeAll();
    state("logged_out", 0, "logout");
    start();
    return 0;
  }

  using Clock = std::chrono::steady_clock;
  uint64_t id = 0;
  Clock::time_point deadline;
  {
    std::lock_guard<std::mutex> lk(runMtx_);
    if (!logout_.pending) {  // asked twice: one logout
      logout_.pending = true;
      logout_.deadline = Clock::now() + std::chrono::milliseconds(options_.logoutConnectMs);
      ++logout_.id;
      // Paired but not connected: connect now to tell the phone (Sup's
      // logoutBy_), from whatever wait the loop is in.
      if (wait_ != Wait::None) wake_ = true;
      if (!open) wa::log::info("logout: connecting to tell WhatsApp");
    }
    id = logout_.id;
    deadline = logout_.deadline;
  }
  runCv_.notify_all();
  if (open) {
    // The server answers with 401; run() then wipes everything and shows a
    // new QR code.
    try {
      open->logout();
    } catch (const std::exception& e) {
      wa::log::warn(std::string("logout: ") + e.what());  // the loop connects again and tells it then
    }
  }

  std::unique_lock<std::mutex> lk(runMtx_);
  auto finished = [this, id] { return logout_.done >= id || stopping_; };
  if (!runCv_.wait_until(lk, deadline, finished)) {
    // WhatsApp not reached in time. A connection still being made is given
    // up (an open one is finishing the logout itself); run() then wipes here.
    lk.unlock();
    {
      std::lock_guard<std::mutex> sl(sockMtx_);
      if (sock_ && !open_)
        sock_->end(wa::socket::kConnectionClosed, "logout: WhatsApp not reached", wa::socket::NextAction::Exit);
    }
    runCv_.notify_all();
    lk.lock();
    runCv_.wait_for(lk, std::chrono::seconds(15), finished);
  }
  if (logout_.done < id) throw std::runtime_error("the logout did not finish");
  return logout_.result;
}

// ------------------------------------------------------------------ hooks

void Client::hook(Socket& s) {
  using namespace wa;
  s.ev.on<socket::CredsUpdate>([this](const socket::CredsUpdate&) {
    std::lock_guard<std::mutex> lk(authMtx_);
    if (auth_) auth_->saveCreds();
  });
  s.ev.on<socket::ConnectionUpdate>([this, &s](const socket::ConnectionUpdate& u) { onConnection(s, u); });
  s.onNode("CB:success", [this](const binary::BinaryNode& n) {
    auto it = n.attrs.find("t");
    if (it == n.attrs.end()) return;
    const int64_t t = std::atoll(it->second.c_str());
    if (t <= 0) return;
    serverOffsetMs_ = t * 1000 - nowMs();
    wa::log::info("server clock offset " + std::to_string(serverOffsetMs_.load()) + " ms");
  });
  s.ev.on<MessagesUpsert>([this](const MessagesUpsert& u) { onUpsert(u); });
  s.ev.on<MessagesUpdate>([this](const MessagesUpdate& u) { onUpdate(u); });
  s.ev.on<MessagesReaction>([this](const MessagesReaction& u) { onReaction(u); });
  s.ev.on<MessagesDelete>([this](const MessagesDelete& u) { onDelete(u); });
  s.ev.on<MessagingHistorySet>([this](const MessagingHistorySet& h) { onHistory(h); });
  s.ev.on<ChatsUpsert>([this](const ChatsUpsert& c) { onChats(c.chats); });
  s.ev.on<ChatsUpdate>([this](const ChatsUpdate& c) { onChats(c.updates, &c.extras); });
  s.ev.on<ChatsDelete>([this](const ChatsDelete& c) {
    for (const auto& id : c.ids) {
      const std::string jid = normalize(id);
      store_->deleteChat(jid);
      Json j;
      j.obj().kv("type", "chat_delete").kv("chat", jid).end();
      events_.push(j.take());
    }
  });
  s.ev.on<ContactsUpsert>([this](const ContactsUpsert& c) { onContacts(c.contacts); });
  s.ev.on<ContactsUpdate>([this](const ContactsUpdate& c) { onContacts(c.updates); });
  s.ev.on<GroupsUpsert>([this](const GroupsUpsert& g) { onGroups(g.groups); });
  s.ev.on<GroupsUpdate>([this](const GroupsUpdate& g) {
    for (const auto& u : g.updates) {
      {
        std::lock_guard<std::mutex> lk(groupMtx_);
        groups_.erase(u.id);  // refetched on the next group send
      }
      if (u.subject) {
        ChatPatch p;
        p.jid = u.id;
        p.name = *u.subject;
        store_->upsertChat(p);
        emitChat(u.id);
      }
    }
  });
  s.ev.on<GroupParticipantsUpdate>([this](const GroupParticipantsUpdate& u) {
    std::lock_guard<std::mutex> lk(groupMtx_);
    groups_.erase(u.id);
  });
  s.ev.on<PresenceUpdate>([this](const PresenceUpdate& p) { onPresence(p); });
  s.ev.on<CallUpdate>([this](const CallUpdate& c) { onCalls(c); });
  s.ev.on<LidMappingUpdate>([this](const LidMappingUpdate& m) { rememberLid(m.lid, m.pn); });
}

void Client::onConnection(Socket& s, const wa::socket::ConnectionUpdate& u) {
  if (u.qr) {
    {
      std::lock_guard<std::mutex> lk(sockMtx_);
      if (sock_.get() == &s) conn_.qrSeen = true;
    }
    qrCv_.notify_all();  // a pairing-code request waits for the code screen
    Json j;
    j.obj().kv("type", "qr").kv("code", *u.qr).end();
    events_.push(j.take());
  }
  if (u.isNewLogin) events_.push(R"({"type":"paired"})");
  if (!u.connection) return;
  if (*u.connection == "open") {
    bool forLogout = false;
    {
      std::lock_guard<std::mutex> lk(runMtx_);
      forLogout = logout_.pending;
    }
    if (forLogout) {
      // Connected only to log out (Sup: never onOpen): no "open" for the
      // app, no group sync, no presence; the 401 that follows ends it.
      {
        std::lock_guard<std::mutex> lk(sockMtx_);
        if (sock_.get() == &s) conn_.opened = true;
      }
      wa::log::info("logout: connected, telling WhatsApp");
      background([&s] { s.logout(); });
      return;
    }
    bool presence = false;
    {
      std::lock_guard<std::mutex> lk(sockMtx_);
      open_ = true;
      if (sock_.get() == &s) conn_.opened = true;
      presence = conn_.presence != wantOnline();
    }
    qrCv_.notify_all();
    state("open");
    events_.push(std::string(R"({"type":"me","me":)") + me() + "}");
    background([this, &s] { afterOpen(s); });
    // The app came to front (or left) since this connection's config was made.
    if (presence) schedulePresence();
  } else if (*u.connection == "close") {
    std::lock_guard<std::mutex> lk(sockMtx_);
    open_ = false;
    if (sock_.get() == &s && u.error) conn_.closeError = *u.error;
  }
}

void Client::afterOpen(Socket& s) {
  // Group names and members: the chat list shows subjects, and sends to a
  // group need its participants.
  auto groups = s.groupFetchAllParticipating();
  std::vector<wa::GroupMetadata> list;
  for (auto& [jid, g] : groups) list.push_back(std::move(g));
  onGroups(list);
}

// ------------------------------------------------------------------- JIDs

void Client::rememberLid(const std::string& lid, const std::string& pn) {
  if (lid.empty() || pn.empty()) return;
  std::lock_guard<std::mutex> lk(lidMtx_);
  lidToPn_[wa::binary::jidNormalizedUser(lid)] = wa::binary::jidNormalizedUser(pn);
}

std::string Client::normalize(const std::string& jid, const std::string& alt) {
  if (jid.empty()) return jid;
  std::string j = wa::binary::jidNormalizedUser(jid);
  if (!wa::binary::isLidUser(j)) return j;
  if (!alt.empty() && wa::binary::isPnUser(alt)) {
    const std::string pn = wa::binary::jidNormalizedUser(alt);
    rememberLid(j, pn);
    return pn;
  }
  {
    std::lock_guard<std::mutex> lk(lidMtx_);
    auto it = lidToPn_.find(j);
    if (it != lidToPn_.end()) return it->second;
  }
  std::shared_ptr<Socket> s;
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    s = sock_;
  }
  if (s) {
    try {
      if (auto pn = s->signalRepository().lidMapping().getPNForLID(j)) {
        const std::string p = wa::binary::jidNormalizedUser(*pn);
        rememberLid(j, p);
        return p;
      }
    } catch (...) {
    }
  }
  return j;
}

std::string Client::chatOf(const wa::WAMessageKey& key) { return normalize(key.remoteJid, key.remoteJidAlt); }

std::string Client::senderOf(const wa::WAMessageKey& key, const std::string& chat) {
  if (key.fromMe) return {};
  if (!key.participant.empty()) return normalize(key.participant, key.participantAlt);
  return chat;
}

bool Client::isMe(const std::string& jid) {
  if (jid.empty()) return false;
  // Only from the live socket: events arrive while it exists, and taking
  // authMtx_ here (inside a store batch) would invert the lock order of run().
  std::optional<wa::auth::Me> me;
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    if (sock_) me = sock_->user();
  }
  if (!me) return false;
  const std::string j = wa::binary::jidNormalizedUser(jid);
  return j == wa::binary::jidNormalizedUser(me->id) || (me->lid && j == wa::binary::jidNormalizedUser(*me->lid));
}

void Client::fixRow(MessageRow& row) {
  if (row.quotedSender.empty()) return;
  // Our own messages are quoted with our JID (or LID): the app shows "Вы".
  row.quotedSender = isMe(row.quotedSender) ? std::string() : normalize(row.quotedSender);
}

// ----------------------------------------------------------------- events

void Client::emitChat(const std::string& chat) {
  events_.push(std::string(R"({"type":"chat","chat":)") + store_->chatJson(chat) + "}");
}

void Client::emitMessage(const std::string& chat, const std::string& id, bool isNew, bool notify) {
  Json j;
  j.obj().kv("type", isNew ? "message" : "message_update").kv("chat", chat).optb("notify", notify);
  j.key("message").raw(store_->messageJson(chat, id)).end();
  events_.push(j.take());
}

void Client::onUpsert(const wa::MessagesUpsert& u) {
  const bool notify = u.type == "notify";
  std::set<std::string> chats;
  for (const wa::WAMessage& m : u.messages) {
    if (!isDisplayable(m)) continue;
    const std::string chat = chatOf(m.key);
    if (chat.empty() || wa::binary::isJidStatusBroadcast(chat)) continue;
    const std::string sender = senderOf(m.key, chat);
    MessageRow row = makeRow(m, chat, sender);
    fixRow(row);
    if (!m.key.fromMe && !row.pushName.empty() && !sender.empty()) {
      ContactPatch c;
      c.jid = sender;
      c.notify = row.pushName;
      store_->upsertContact(c);
    }
    const bool isNew = store_->upsertMessage(row, notify && !m.key.fromMe);
    emitMessage(chat, row.id, isNew, isNew && notify && !m.key.fromMe);
    chats.insert(chat);
  }
  for (const auto& c : chats) emitChat(c);
}

void Client::onUpdate(const wa::MessagesUpdate& u) {
  std::set<std::string> chats;
  for (const wa::WAMessageUpdate& upd : u.updates) {
    const std::string chat = chatOf(upd.key);
    const std::string& id = upd.key.id;
    const proto::WebMessageInfo& w = upd.update;
    bool changed = false;
    if (upd.messageDeleted ||
        (w.has_messagestubtype() && w.messagestubtype() == proto::WebMessageInfo_StubType_REVOKE)) {
      store_->markDeleted(chat, id);
      changed = true;
    }
    if (w.has_status()) {
      store_->updateStatus(chat, id, static_cast<int>(w.status()));
      changed = true;
    }
    if (w.has_message() && w.message().has_editedmessage()) {
      proto::Message storage;
      std::string k, text;
      describeContent(unwrapContent(&w.message().editedmessage().message(), storage), k, text);
      store_->editMessage(chat, id, k, text);
      changed = true;
    } else if (w.has_message() && !upd.messageDeleted) {
      // A re-uploaded media message (new directPath): keep the new copy.
      if (auto old = loadMessage(chat, id)) {
        old->info.mutable_message()->CopyFrom(w.message());
        MessageRow row = makeRow(*old, chat, senderOf(old->key, chat));
        fixRow(row);
        store_->upsertMessage(row, false);
      }
    }
    if (changed) {
      emitMessage(chat, id, false, false);
      chats.insert(chat);
    }
  }
  for (const auto& c : chats) emitChat(c);
}

void Client::onReaction(const wa::MessagesReaction& u) {
  for (const wa::MessageReaction& r : u.reactions) {
    const std::string chat = chatOf(r.key);
    const proto::MessageKey& by = r.reaction.key();
    std::string who;
    if (!by.fromme()) {
      who = by.participant().empty() ? normalize(by.remotejid()) : normalize(by.participant());
      if (who.empty()) who = chat;
    }
    store_->setReaction(chat, r.key.id, who, r.reaction.text());
    emitMessage(chat, r.key.id, false, false);
  }
}

void Client::onDelete(const wa::MessagesDelete& u) {
  if (u.all && u.jid) {
    const std::string chat = normalize(*u.jid);
    store_->clearChat(chat);
    emitChat(chat);
    return;
  }
  for (const auto& k : u.keys) {
    const std::string chat = chatOf(k);
    store_->deleteMessage(chat, k.id);
    Json j;
    j.obj().kv("type", "message_delete").kv("chat", chat).kv("id", k.id).end();
    events_.push(j.take());
    emitChat(chat);
  }
}

void Client::onChats(const std::vector<wa::Chat>& chats, const std::vector<wa::ChatUpdateExtras>* extras) {
  for (size_t i = 0; i < chats.size(); i++) {
    const wa::Chat& c = chats[i];
    std::string jid = c.id();
    if (wa::binary::isLidUser(jid) && !c.pnjid().empty()) rememberLid(jid, c.pnjid());
    jid = normalize(jid, c.pnjid());
    if (jid.empty() || wa::binary::isJidStatusBroadcast(jid)) continue;
    ChatPatch p;
    p.jid = jid;
    if (c.has_name() && !c.name().empty()) p.name = c.name();
    // Live updates carry unreadCount as Baileys does: an increment (+1 per
    // new message, summed by the event buffer), not a total. The store
    // counts new messages itself (upsertMessage), so only the two absolute
    // cases matter here: 0 = read (on the phone, too), -1 = marked unread.
    const bool nulled = extras && i < extras->size() && (*extras)[i].unreadCountNull;
    if (nulled) {
      p.unread = 0;
    } else if (c.has_unreadcount()) {
      const int32_t n = static_cast<int32_t>(c.unreadcount());
      if (n == 0) p.unread = 0;
      else if (n < 0) p.markedUnread = true;
    }
    if (c.has_markedasunread() && c.markedasunread()) p.markedUnread = true;
    if (c.has_archived()) p.archived = c.archived();
    if (c.has_pinned()) p.pinned = c.pinned() != 0;
    if (c.has_muteendtime()) p.mutedUntil = static_cast<int64_t>(c.muteendtime());
    if (c.has_ephemeralexpiration()) p.ephemeral = c.ephemeralexpiration();
    if (c.has_conversationtimestamp()) p.ts = static_cast<int64_t>(c.conversationtimestamp());
    if (c.has_readonly()) p.readOnly = c.readonly();
    store_->upsertChat(p);
    emitChat(jid);
  }
}

void Client::onContacts(const std::vector<wa::Contact>& contacts) {
  for (const wa::Contact& c : contacts) {
    std::string jid = c.id;
    if (wa::binary::isLidUser(jid)) {
      if (c.phoneNumber && !c.phoneNumber->empty()) rememberLid(jid, *c.phoneNumber);
      jid = normalize(jid, c.phoneNumber.value_or(""));
    } else {
      jid = wa::binary::jidNormalizedUser(jid);
      if (c.lid) rememberLid(*c.lid, jid);
    }
    ContactPatch p;
    p.jid = jid;
    p.lid = c.lid;
    p.name = c.name;
    p.notify = c.notify;
    p.verified = c.verifiedName;
    p.status = c.status;
    store_->upsertContact(p);
    if (c.imgUrl && (*c.imgUrl == "changed" || *c.imgUrl == "removed")) {
      std::error_code ec;
      for (const char* suffix : {".jpg", "_full.jpg", ".none"}) {
        try {
          fs::remove(fileIn(dataDir_ / "avatars", safeFileName(jid) + suffix), ec);
        } catch (const std::exception&) {
          // not a name of ours: nothing to remove
        }
      }
      Json j;
      j.obj().kv("type", "avatar").kv("jid", jid).end();
      events_.push(j.take());
    }
  }
}

std::string Client::groupToJson(const wa::GroupMetadata& g) {
  Json j;
  j.obj().kv("jid", g.id).kv("subject", g.subject.value_or("")).opt("desc", g.desc.value_or(""));
  j.opt("owner", normalize(g.owner.value_or(""), g.ownerPn.value_or("")));
  j.opt("creation", g.creation.value_or(0)).optb("announce", g.announce.value_or(false));
  j.optb("restrict", g.restrict.value_or(false)).optb("community", g.isCommunity.value_or(false));
  j.opt("ephemeral", g.ephemeralDuration.value_or(0));
  j.key("participants").arr();
  for (const auto& p : g.participants) {
    const std::string jid = normalize(p.id, p.phoneNumber.value_or(""));
    j.obj().kv("jid", jid).kv("name", store_->displayName(jid)).opt("admin", p.admin.value_or("")).end();
  }
  j.end().end();
  return j.take();
}

void Client::onGroups(const std::vector<wa::GroupMetadata>& groups) {
  for (const wa::GroupMetadata& g : groups) {
    {
      std::lock_guard<std::mutex> lk(groupMtx_);
      groups_[g.id] = g;
    }
    store_->setGroup(g.id, g.subject.value_or(""), groupToJson(g));
    emitChat(g.id);
  }
}

void Client::onHistory(const wa::MessagingHistorySet& h) {
  size_t stored = 0;
  {
    Store::Batch batch(*store_);
    for (const auto& [lid, pn] : h.lidPnMappings) rememberLid(lid, pn);
    for (const wa::Contact& c : h.contacts) onContacts({c});
    for (const wa::Chat& c : h.chats) {
      std::string jid = normalize(c.id(), c.pnjid());
      if (jid.empty() || wa::binary::isJidStatusBroadcast(jid)) continue;
      ChatPatch p;
      p.jid = jid;
      if (!c.name().empty()) p.name = c.name();
      p.unread = static_cast<int>(c.unreadcount());
      if (c.markedasunread() && *p.unread == 0) p.unread = 1;
      p.archived = c.archived();
      p.pinned = c.pinned() != 0;
      if (c.has_muteendtime()) p.mutedUntil = static_cast<int64_t>(c.muteendtime());
      if (c.has_ephemeralexpiration()) p.ephemeral = c.ephemeralexpiration();
      int64_t ts = static_cast<int64_t>(c.conversationtimestamp());
      auto it = h.lastMessageRecvTimestamps.find(c.id());
      if (it != h.lastMessageRecvTimestamps.end()) ts = std::max(ts, it->second);
      if (ts) p.ts = ts;
      store_->upsertChat(p);
    }
    for (const wa::WAMessage& m : h.messages) {
      if (!isDisplayable(m)) continue;
      const std::string chat = chatOf(m.key);
      if (chat.empty() || wa::binary::isJidStatusBroadcast(chat)) continue;
      MessageRow row = makeRow(m, chat, senderOf(m.key, chat));
      fixRow(row);
      store_->upsertMessage(row, false);
      stored++;
    }
  }
  Json j;
  j.obj().kv("type", "history").kv("messages", static_cast<int64_t>(stored));
  j.kv("chats", static_cast<int64_t>(h.chats.size()));
  if (h.progress) j.kv("progress", static_cast<int64_t>(*h.progress));
  if (h.syncType) j.kv("syncType", static_cast<int64_t>(*h.syncType));
  j.end();
  events_.push(j.take());
}

void Client::onPresence(const wa::PresenceUpdate& p) {
  Json j;
  j.obj().kv("type", "presence").kv("chat", normalize(p.id)).key("presences").arr();
  for (const auto& [who, d] : p.presences) {
    j.obj().kv("jid", normalize(who)).kv("state", d.lastKnownPresence);
    if (d.lastSeen) j.kv("lastSeen", *d.lastSeen);
    j.end();
  }
  j.end().end();
  events_.push(j.take());
}

void Client::onCalls(const wa::CallUpdate& c) {
  for (const auto& call : c.calls) {
    Json j;
    j.obj().kv("type", "call").kv("id", call.id).kv("chat", normalize(call.chatId));
    j.kv("from", normalize(call.from, call.callerPn.value_or(""))).kv("status", call.status);
    j.kvb("video", call.isVideo.value_or(false)).kvb("group", call.isGroup.value_or(false));
    j.kv("ts", call.dateMs / 1000).end();
    events_.push(j.take());
  }
}

std::optional<wa::WAMessage> Client::loadMessage(const std::string& chat, const std::string& id) {
  auto blob = store_->messageProto(chat, id);
  if (!blob) return std::nullopt;
  proto::WebMessageInfo info;
  if (!info.ParseFromString(*blob)) return std::nullopt;
  return wa::WAMessage::fromProto(info);
}

void Client::storeOwn(const wa::WAMessage& msg) {
  const std::string chat = chatOf(msg.key);
  MessageRow row = makeRow(msg, chat, {});
  fixRow(row);
  // BaileysCPP stamps a new message with this device's clock.
  if (row.fromMe && std::llabs(row.ts - nowSeconds()) < 120) row.ts = serverNow();
  const bool isNew = store_->upsertMessage(row, false);
  emitMessage(chat, row.id, isNew, false);
  emitChat(chat);
}

}  // namespace wacore
