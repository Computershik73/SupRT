// The connection loop and the BaileysCPP events. Actions and media are in
// actions.cpp / media.cpp.
#include "client.h"

#include "net_config.h"
#include "policy.h"
#include "utils/http.h"   // actions: closeIdleConnections
#include "utils/media.h"  // getMediaContent: a messages.update carrying re-uploaded media

#include <cstdlib>

namespace wacore {

namespace fs = std::filesystem;

Client::Client(fs::path dataDir, ClientOptions options) : dataDir_(std::move(dataDir)), options_(std::move(options)) {
  showOnline_ = options_.markOnline;
  // Embedded roots + LovitTls for BaileysCPP's net layer (once per process;
  // WSAStartup is the net layer's own business now).
  net::installNetworking();
  fs::create_directories(dataDir_);
  store_ = std::make_unique<Store>(dataDir_ / "store.db", options_.storeMaxPages);
  makeAuthLocked();  // nothing runs yet: no lock to take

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

  // ---- store: who we are, as the creds say (isSelf: the backfill below
  // runs before any socket).
  {
    std::lock_guard<std::mutex> lk(authMtx_);
    rememberSelf(auth_->state().creds.me);
  }
  // ---- store: the write guard's timer (events kept on a full disk) and how
  // it sees that there is room again with nothing kept: one small write,
  // the schema steps that wait for room first (Store::Batch).
  guard_.setKept([this] { scheduleKeptRetry(); });
  guard_.setProbe([this] { store_->kvSet("store.writable", std::to_string(nowSeconds())); });
  // A schema step that could not run at open (a full disk, a damaged page):
  // the store is used at the version it has; the app is told (and the
  // guard's timer tries again from the first open on).
  const std::string problem = store_->openProblem();
  if (!problem.empty()) {
    storageEvent(problem);
    guard_.note(problem);
  }
  // ---- store: what a migrated store.db still has to read again (LID
  // indexes, broadcast lists, the full-text index of old messages, group
  // authors, albums, templates, the receipts and reactions kept inside old
  // messages), a chunk at a time in the background; chats that change are
  // re-listed. The replay of the receipts and reactions waits for the first
  // LID resolution (enableEmbeddedReplay).
  store_->startBackfill([this](const std::vector<std::string>& chats, const std::vector<std::string>& gone) {
    for (const std::string& c : gone) {
      Json j;
      j.obj().kv("type", "chat_delete").kv("chat", c).end();
      events_.push(j.take());
    }
    for (const std::string& c : chats) events_.push(std::string(R"({"type":"chat","chat":)") + c + "}");
  });

  // ---- actions: a wipe a previous run began and did not finish (the app
  // was killed, or store.db could not be emptied) is owed: the loop does it
  // first (runOnce), before anything connects, and says logged_out - not
  // here, on the app's window thread at launch (wa_client_create): a wipe
  // is left over mostly because it was long, and WP8.1 kills an app whose
  // launch runs past its deadline - at every launch again. Meanwhile the
  // account is not registered (registered()): the app shows its login
  // page, not the chats of the account that goes.
  if (const std::optional<act::WipeMarker> m = act::readWipeMarker(wipeMarkerFile())) {
    wipe_.owed = true;  // nothing runs yet: no lock to take
    wipe_.logout = m->logout;
    wipe_.told = m->told;
    wipe_.reason = m->reason;
    wipe_.error = m->error;
    wa::log::info("a wipe of the account that began earlier is owed: done before connecting");
  } else {
    std::error_code ec;
    fs::remove(wipeMarkerFile(), ec);  // a torn marker: no wipe began behind it
  }
}

Client::~Client() {
  // The backfill thread calls back into this object (LIDs, who we are):
  // stopped before any member it uses goes.
  if (store_) store_->stopBackfill();
  stop();
  stopOutbox();  // actions: the senders, after the socket (a send in flight ends with it)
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
  // actions: transfers running stop (an upload stays queued for the next
  // start), and the HTTP connections kept for reuse go.
  cancelAllTransfers(kCancelStop);
  wa::utils::closeIdleConnections();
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
  // ---- actions: after a resume or a network switch the kept HTTP
  // connections are likely dead (they go), and so may be the WebSocket that
  // still looks open: a ping now, which ends it within 10 s when nothing
  // answers (BaileysCPP probeConnection: 408, reconnected at once), rather
  // than the keep-alive's 30-35 s. On its own thread: this never blocks.
  wa::utils::closeIdleConnections();
  {
    std::shared_ptr<Socket> open;
    {
      std::lock_guard<std::mutex> lk(sockMtx_);
      if (sock_ && open_) open = sock_;
    }
    if (open && !probing_.exchange(true)) {
      background([this, open] {
        struct Done {
          std::atomic<bool>& flag;
          ~Done() { flag = false; }
        } done{probing_};
        if (!open->probeConnection(std::chrono::seconds(10)))
          wa::log::info("the connection did not answer after a resume or a network change: connecting again");
      });
    }
  }
  {
    std::lock_guard<std::mutex> lk(runMtx_);
    // Only a pending retry ("only ever a shortcut", Sup's networkUp()), and
    // the stop after handshakes that kept failing (what was in the way may
    // be gone with the old network): the network reports can be wrong, a
    // 'closed' session stays closed (440 - opened elsewhere), and a
    // connection being made is left alone.
    if (wait_ != Wait::Backoff && wait_ != Wait::ClosedNet) return;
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
  Wipe owed;
  {
    std::lock_guard<std::mutex> lk(runMtx_);
    owed = wipe_;
  }
  if (owed.owed) {
    // A wipe that began and did not finish (store.db on a full disk): done
    // again, after the backoff, before anything connects - the old
    // account's data never stays under the next one.
    wa::log::info("wiping the account again: the last wipe did not finish");
    wipeAndSay(owed);
    return;
  }
  if (logoutExpired()) {
    // A logout that could not reach WhatsApp in time: only here.
    Wipe w;
    w.logout = true;
    wipeAndSay(w);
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
    if (policy::isPairingLeftover(authLocked().state().creds)) {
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
    s = std::shared_ptr<Socket>(wa::socket::makeWASocket(std::move(cfg), authLocked().state()).release());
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
    keptRetryOn_ = nullptr;  // a timer of the last connection went with it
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
      keptRetryOn_ = nullptr;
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
    if (reason == wa::socket::kLoggedOut || d.kind != policy::Decision::Reconnect ||
        std::chrono::steady_clock::now() >= logoutBy) {
      Wipe w;
      w.logout = true;
      w.told = reason == wa::socket::kLoggedOut;
      w.reason = reason;
      wipeAndSay(w);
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
    case policy::Decision::Wipe: {
      // Removed from the phone's linked devices (401), or a session WhatsApp
      // no longer takes (403, 411, 419): start over with a new QR.
      Wipe w;
      w.reason = reason;
      w.error = d.error;
      wipeAndSay(w);
      return;
    }
    case policy::Decision::Stop:
      state("closed", reason, error);
      waitFor(d.softStop ? Wait::ClosedQr : d.networkStop ? Wait::ClosedNet : Wait::Closed, 0);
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
    if (logout_.pending && !wipe_.owed) {
      // A logout wants a connection now: a 'closed' wait ends at once (one
      // asked while this close was being judged, too); a backoff between
      // logout attempts lasts until the deadline at most. (Its wipe begun
      // and failed: no connection is wanted, the backoff holds.)
      if (kind != Wait::Backoff || now >= logout_.deadline) break;
      next = std::min(next, logout_.deadline);
    }
    if (next == Clock::time_point::max()) runCv_.wait(lk);
    else runCv_.wait_until(lk, next);
  }
  wait_ = Wait::None;
  wake_ = false;
}

void Client::makeAuthLocked() {
  if (options_.beforeAuth) options_.beforeAuth();  // tests
  auth_ = std::make_unique<wa::auth::MultiFileAuthState>(dataDir_ / "auth");
}

wa::auth::MultiFileAuthState& Client::authLocked() {
  if (!auth_) makeAuthLocked();
  return *auth_;
}

void Client::resetAuthLocked() {
  auth_.reset();
  std::error_code ec;
  fs::remove_all(dataDir_ / "auth", ec);
  if (ec) wa::log::warn("auth: not all removed: " + ec.message());
  rememberSelf(std::nullopt);  // nobody until the next pairing
  // The new identity. When it cannot be made now (auth\ still being deleted
  // by another handle, a full disk), auth_ stays empty and the next attempt
  // makes it (authLocked): until then nothing is registered, and no socket is
  // made from an empty state.
  makeAuthLocked();
}

void Client::resetAuth() {
  std::lock_guard<std::mutex> lk(authMtx_);
  resetAuthLocked();
}

void Client::wipeAndSay(Wipe w) {
  w.owed = true;
  {
    std::lock_guard<std::mutex> lk(runMtx_);
    wipe_ = w;
  }
  // actions: owed across restarts too - the marker goes only once it is done
  // (the next run's constructor finishes it otherwise).
  act::WipeMarker marker;
  marker.logout = w.logout;
  marker.told = w.told;
  marker.reason = w.reason;
  marker.error = w.error;
  if (!act::writeWipeMarker(wipeMarkerFile(), marker)) wa::log::warn("wipe: its marker could not be written");
  wipeAll();  // throws when store.db could not be emptied: still owed
  // Done - once its marker is gone too: a marker left behind would wipe
  // whichever account is linked by the next start. Still there, the wipe
  // stays owed (done again after the backoff; nothing connects meanwhile).
  if (!removeWipeMarker()) throw std::runtime_error("wipe: its marker could not be removed");
  {
    std::lock_guard<std::mutex> lk(runMtx_);
    wipe_ = Wipe{};
  }
  if (w.logout) finishLogout(w.told, w.reason);
  else state("logged_out", w.reason, w.error);
}

void Client::wipeAll() {
  {
    std::lock_guard<std::mutex> lk(authMtx_);
    // The session first: whatever fails after it, the device is unlinked here.
    try {
      resetAuthLocked();
    } catch (const std::exception& e) {
      // auth\ is gone; its new state is made by the next attempt. The rest
      // of the account goes all the same.
      wa::log::warn(std::string("auth: new state not made: ") + e.what());
    }
    std::error_code ec;
    fs::remove_all(dataDir_ / "media", ec);
    fs::remove_all(dataDir_ / "avatars", ec);
    fs::remove_all(dataDir_ / "stickers", ec);  // actions: the favorites' files
    // Unreadable stores moved aside (Store::Store) hold the whole history of
    // this account: they go with it.
    std::vector<fs::path> aside;
    for (fs::directory_iterator it(dataDir_, ec), end; !ec && it != end; it.increment(ec))
      if (it->path().filename().wstring().rfind(L"store.db.corrupt-", 0) == 0) aside.push_back(it->path());
    for (const fs::path& p : aside) {
      std::error_code rm;
      fs::remove_all(p, rm);
      if (rm) wa::log::warn("store: a moved-aside copy not removed: " + rm.message());
    }
    try {
      if (options_.beforeStoreWipe) options_.beforeStoreWipe();  // tests
      store_->wipe();
    } catch (const StoreError& e) {
      if (e.full()) throw;  // a full disk: the loop tries again after its backoff
      replaceStore(e.what());
    } catch (const std::exception& e) {
      replaceStore(e.what());
    }
  }
  // What was held for the store in memory is the old account's too: events
  // kept while the disk was full, acks before their rows, LID merges, the
  // LIDs known and those asked in vain. None is written into (or decides
  // for) the next account's store.
  clearIngestState();
}

bool Client::removeWipeMarker() {
  const fs::path marker = wipeMarkerFile();
  for (int i = 0;; ++i) {
    std::error_code ec;
    fs::remove(marker, ec);
    if (!fs::exists(marker, ec) && !ec) return true;
    if (i == 4) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  wa::log::warn("wipe: its marker could not be removed (held by another program?)");
  return false;
}

void Client::replaceStore(const std::string& why) {
  wa::log::warn("store: the wipe could not empty store.db (" + why + "): it is replaced by a new one");
  store_->recreate();
  // What could not be removed was moved aside under the name the wipe removes.
  std::error_code ec;
  std::vector<fs::path> aside;
  for (fs::directory_iterator it(dataDir_, ec), end; !ec && it != end; it.increment(ec))
    if (it->path().filename().wstring().rfind(L"store.db.corrupt-", 0) == 0) aside.push_back(it->path());
  for (const fs::path& p : aside) fs::remove_all(p, ec);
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

bool Client::claimLogout(const Socket& s) {
  std::lock_guard<std::mutex> lk(sockMtx_);
  if (sock_.get() != &s || conn_.loggingOut) return false;
  conn_.loggingOut = true;
  return true;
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
    // actions: a wipe owed (left by an earlier run, or begun and not done):
    // its account goes - nobody is paired until the next pairing.
    std::lock_guard<std::mutex> lk(runMtx_);
    if (wipe_.owed) return false;
  }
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
    Wipe w;
    w.error = "logout";
    try {
      wipeAndSay(w);
    } catch (const std::exception& e) {
      // store.db could not be emptied: the loop wipes again (wipe_) and says
      // logged_out once it is done. The loop runs in any case.
      wa::log::warn(std::string("logout: the wipe did not finish (") + e.what() + "); tried again until it does");
      start();
      throw std::runtime_error("the logout did not finish");
    }
    start();
    return 0;
  }

  if (options_.beforeLogoutRequest) options_.beforeLogoutRequest();  // tests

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
  if (!open) {
    // A connection that opened since the first look (onConnection saw no
    // logout yet and opened it for the app) is told here; one that opens
    // from now on sees the request itself (onConnection looks again after
    // open_ is set, so one of the two always sees the other).
    std::lock_guard<std::mutex> lk(sockMtx_);
    if (open_) open = sock_;
  }
  if (open && claimLogout(*open)) {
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
    runCv_.wait_for(lk, std::chrono::milliseconds(options_.logoutGraceMs), finished);
  }
  if (logout_.done < id && logout_.pending && logout_.id == id) {
    if (wipe_.owed) {
      // Its wipe began (auth\ is gone, the device unlinked here) and could
      // not finish (store.db on a full disk): nothing to give up any more.
      // The loop wipes again, after its backoff, until it is done, and then
      // says logged_out (wipe_); the request stays until then.
      wa::log::warn("logout: the wipe did not finish yet; tried again until it does, then logged out");
    } else {
      // Given up: the request goes with it. Left pending, it would wipe the
      // account whenever this connection drops later - long after the
      // person was told the logout did not work.
      logout_.pending = false;
      logout_.result = kLogoutGaveUp;
      logout_.done = id;
      runCv_.notify_all();
      wa::log::warn("logout: did not finish; the session stays");
    }
  }
  if (logout_.done < id || logout_.result == kLogoutGaveUp) throw std::runtime_error("the logout did not finish");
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
    auto del = [this, ids = c.ids] {
    for (const auto& id : ids) {
      const std::string jid = normalize(id);
      store_->deleteChat(jid);
      removeChatMedia(jid);  // actions: its downloads with it
      Json j;
      j.obj().kv("type", "chat_delete").kv("chat", jid).end();
      events_.push(j.take());
    }
    };
    guard_.run("chats.delete", del, [&] { return ingest::WriteGuard::Copy{del, c.ids.size() * 128 + 128}; });
  });
  s.ev.on<ContactsUpsert>([this](const ContactsUpsert& c) { onContacts(c.contacts); });
  s.ev.on<ContactsUpdate>([this](const ContactsUpdate& c) { onContacts(c.updates); });
  // Kept on a full disk, about the size of their participant lists.
  auto groupBytes = [](const std::vector<GroupMetadata>& groups) {
    size_t bytes = 0;
    for (const GroupMetadata& g : groups) bytes += 512 + g.participants.size() * 160;
    return bytes;
  };
  s.ev.on<GroupsUpsert>([this, groupBytes](const GroupsUpsert& g) {
    guard_.run("groups.upsert", [&] { onGroups(g.groups); }, [&] {
      return ingest::WriteGuard::Copy{[this, copy = g.groups] { onGroups(copy); }, groupBytes(g.groups)};
    });
  });
  s.ev.on<GroupsUpdate>([this, groupBytes](const GroupsUpdate& g) {
    auto update = [this, updates = g.updates] {
    for (const auto& u : updates) {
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
    };
    guard_.run("groups.update", update, [&] { return ingest::WriteGuard::Copy{update, groupBytes(g.updates)}; });
  });
  s.ev.on<GroupParticipantsUpdate>([this](const GroupParticipantsUpdate& u) {
    std::lock_guard<std::mutex> lk(groupMtx_);
    groups_.erase(u.id);
  });
  s.ev.on<PresenceUpdate>([this](const PresenceUpdate& p) { onPresence(p); });
  s.ev.on<CallUpdate>([this](const CallUpdate& c) { onCalls(c); });
  s.ev.on<LidMappingUpdate>([this](const LidMappingUpdate& m) { onLidMapping(m); });

  // ---- store: per-participant receipts (groups) and the server's acks of
  // what we send (one tick; a nack comes as messages.update ERROR).
  s.ev.on<MessageReceiptUpdate>([this](const MessageReceiptUpdate& u) { onReceipts(u); });
  s.onNode("CB:ack,class:message", [this](const binary::BinaryNode& n) { onAck(n); });

  // ---- actions: the phone's favorite stickers (app state, patch 0021).
  s.ev.on<StickerActionUpdate>([this](const StickerActionUpdate& u) { onSticker(u); });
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
  if (u.isNewLogin) {
    // actions: a new account is linked - a wipe marker still lying there
    // (its removal failed) is not this account's to wipe at the next start.
    // (Nothing connects while a wipe is owed: none can be pending here.)
    bool owed = false;
    {
      std::lock_guard<std::mutex> lk(runMtx_);
      owed = wipe_.owed;
    }
    if (!owed) {
      std::error_code ec;
      fs::remove(wipeMarkerFile(), ec);
    }
    events_.push(R"({"type":"paired"})");
  }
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
      if (claimLogout(s)) {
        wa::log::info("logout: connected, telling WhatsApp");
        background([&s] { s.logout(); });
      }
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
    {
      // A logout asked between the look above and open_: logout() may have
      // seen no open connection - it is told on this one (whichever of the
      // two claims it first), and the app gets no "open" for it.
      std::lock_guard<std::mutex> lk(runMtx_);
      forLogout = logout_.pending;
    }
    if (forLogout) {
      if (claimLogout(s)) {
        wa::log::info("logout: connected meanwhile, telling WhatsApp");
        background([&s] { s.logout(); });
      }
      return;
    }
    rememberSelf(s.user());
    state("open");
    events_.push(std::string(R"({"type":"me","me":)") + me() + "}");
    background([this, &s] { afterOpen(s); });
    // The app came to front (or left) since this connection's config was made.
    if (presence) schedulePresence();
    // Events kept from a full disk, or a full disk (a schema step at open):
    // tried again on this connection's worker.
    if (guard_.waiting()) scheduleKeptRetry();
  } else if (*u.connection == "close") {
    std::lock_guard<std::mutex> lk(sockMtx_);
    open_ = false;
    if (sock_.get() == &s && u.error) conn_.closeError = *u.error;
  }
}

void Client::afterOpen(Socket& s) {
  // Group names and members: the chat list shows subjects, and sends to a
  // group need its participants.
  try {
    auto groups = s.groupFetchAllParticipating();
    std::vector<wa::GroupMetadata> list;
    for (auto& [jid, g] : groups) list.push_back(std::move(g));
    onGroups(list);
  } catch (const std::exception& e) {
    wa::log::warn(std::string("groups: ") + e.what());
  }

  // ---- store: chats, contacts and authors still under a LID whose number
  // is known by now go to the number (Sup Messenger::resolveLids). After
  // the groups: those come first, and their participants bring mappings.
  try {
    resolveLids(s);
  } catch (const std::exception& e) {
    wa::log::warn(std::string("resolving LIDs: ") + e.what());
  }
  // What old messages kept inside, with the LIDs known now.
  enableEmbeddedReplay();

  // ---- actions: what did not go out (outbox, read receipts), favorite
  // stickers, partial files.
  afterOpenActions(s);
}

// ------------------------------------------------------------------- JIDs

void Client::rememberLid(const std::string& lid, const std::string& pn) {
  const auto pair = ingest::lidPair(lid, pn);
  if (!pair) return;  // not a LID and a number: no mapping
  const std::string& l = pair->first;
  const std::string& p = pair->second;
  bool fresh = false;
  {
    std::lock_guard<std::mutex> lk(lidMtx_);
    auto [it, inserted] = lidToPn_.emplace(l, p);
    fresh = inserted || it->second != p;
    it->second = p;
    lidMisses_.mapped(l);
  }
  // A mapping learned now: what the store has under the LID moves to the
  // number (merged at the end of the event, flushMerges).
  if (fresh) queueMerge(l, p);
}

std::string Client::normalizeKnown(const std::string& jid) {
  if (jid.empty()) return jid;
  const std::string j = wa::binary::jidNormalizedUser(jid);
  if (!wa::binary::isLidUser(j)) return j;
  std::lock_guard<std::mutex> lk(lidMtx_);
  auto it = lidToPn_.find(j);
  return it != lidToPn_.end() ? it->second : j;
}

void Client::rememberSelf(const std::optional<wa::auth::Me>& me) {
  std::lock_guard<std::mutex> lk(selfMtx_);
  const std::string pn = me && !me->id.empty() ? wa::binary::jidNormalizedUser(me->id) : std::string();
  // actions: the name we set belongs to the account it was set on.
  if (pn != selfPn_ || pn != ownNameOf_) {
    ownName_.clear();
    ownNameWas_.clear();
    ownNameOf_.clear();
  }
  selfPn_ = pn;
  selfLid_ = me && me->lid && !me->lid->empty() ? wa::binary::jidNormalizedUser(*me->lid) : std::string();
}

bool Client::isSelf(const std::string& jid) {
  if (jid.empty()) return false;
  const std::string j = wa::binary::jidNormalizedUser(jid);
  std::lock_guard<std::mutex> lk(selfMtx_);
  return (!selfPn_.empty() && j == selfPn_) || (!selfLid_.empty() && j == selfLid_);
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

// A broadcast-list message from someone goes to the chat with them (ingest.h).
std::string Client::chatOf(const wa::WAMessageKey& key) { return ingest::chatIdOf(key, canon()); }

std::string Client::senderOf(const wa::WAMessageKey& key, const std::string& chat) {
  if (key.fromMe) return {};
  if (!key.participant.empty()) return normalize(key.participant, key.participantAlt);
  return chat;
}

bool Client::isMe(const std::string& jid) {
  if (jid.empty()) return false;
  // From the live socket (events arrive while it exists), else who we were
  // last: taking authMtx_ here (inside a store batch) would invert the lock
  // order of run().
  std::optional<wa::auth::Me> me;
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    if (sock_) me = sock_->user();
  }
  if (!me) return isSelf(jid);
  const std::string j = wa::binary::jidNormalizedUser(jid);
  return j == wa::binary::jidNormalizedUser(me->id) || (me->lid && j == wa::binary::jidNormalizedUser(*me->lid));
}

void Client::fixRow(MessageRow& row) {
  if (row.quotedSender.empty()) return;  // nobody named: not ours either
  // Our own messages are quoted with our JID (or LID): marked ours, and the
  // app shows "Вы".
  if (isMe(row.quotedSender)) {
    row.quotedFromMe = true;
    row.quotedSender.clear();
  } else {
    row.quotedSender = normalize(row.quotedSender);
  }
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

// ---- event handlers. Each runs inside guard_ (a store error never reaches
// BaileysCPP; a full disk keeps the event for later), writes the event in
// one transaction (Store::Batch) and emits the app's events after the
// commit, so the app never reads a row before it is there.

ingest::Resolve Client::canon() {
  return [this](const std::string& jid, const std::string& alt) { return normalize(jid, alt); };
}

namespace {

// About how much memory the kept copy of an event holds (WriteGuard keeps a
// bounded amount): a parsed protobuf takes about twice its wire size.
size_t protoBytes(const google::protobuf::MessageLite& m) { return m.ByteSizeLong() * 2 + 128; }

size_t textBytes(const std::optional<std::string>& s) { return s ? s->size() : 0; }

}  // namespace

void Client::onUpsert(const wa::MessagesUpsert& u) {
  guard_.run("messages.upsert", [&] { ingestUpsert(u); }, [&] {
    size_t bytes = 0;
    for (const wa::WAMessage& m : u.messages) bytes += protoBytes(m.info);
    return ingest::WriteGuard::Copy{[this, copy = u] { ingestUpsert(copy); }, bytes};
  });
}

void Client::ingestUpsert(const wa::MessagesUpsert& u) {
  struct Out {
    std::string chat, id;
    bool isNew, notify;
  };
  std::vector<Out> out;
  std::vector<std::pair<std::string, std::string>> touched;  // reactions / receipts carried along
  std::set<std::string> chats;
  std::vector<std::string> retitled;
  {
    Store::Batch batch(*store_);
    for (const wa::WAMessage& m : u.messages) {
      const bool show = isDisplayable(m);
      const bool carried = m.info.reactions_size() > 0 || m.info.userreceipt_size() > 0;
      if (!show && !carried) continue;
      const std::string chat = chatOf(m.key);
      if (chat.empty() || wa::binary::isJidStatusBroadcast(chat)) continue;
      if (show) {
        const std::string sender = ingest::authorOf(m, chat, canon());
        MessageRow row = makeRow(m, chat, sender);
        fixRow(row);
        if (!m.key.fromMe && !row.pushName.empty() && !sender.empty()) {
          ContactPatch c;
          c.jid = sender;
          c.notify = row.pushName;
          if (store_->upsertContact(c)) retitled.push_back(sender);  // a new push name renames the chat
        }
        // Offline-queue messages ("append") count as unread too; only live
        // ones notify.
        const Store::Put put = store_->putMessage(row, ingest::countsUnread(m, u.type));
        if (put.stored) {
          if (m.key.fromMe) applyEarlyAck(chat, row.id);
          out.push_back({chat, row.id, put.isNew, put.isNew && u.type == "notify" && !m.key.fromMe});
          chats.insert(chat);
        }
      }
      if (carried) storeEmbedded(m, chat, &touched);
    }
    batch.commit();
  }
  std::set<std::pair<std::string, std::string>> emitted;
  for (const Out& o : out) {
    emitMessage(o.chat, o.id, o.isNew, o.notify);
    emitted.emplace(o.chat, o.id);
  }
  for (const auto& t : touched)
    if (emitted.insert(t).second) emitMessage(t.first, t.second, false, false);
  for (const std::string& jid : retitled)
    if (!chats.count(jid) && store_->chatExists(jid)) chats.insert(jid);
  for (const auto& c : chats) emitChat(c);
  flushMerges();
}

void Client::onUpdate(const wa::MessagesUpdate& u) {
  guard_.run("messages.update", [&] { ingestUpdate(u); }, [&] {
    size_t bytes = 0;
    for (const wa::WAMessageUpdate& x : u.updates) bytes += protoBytes(x.update);
    return ingest::WriteGuard::Copy{[this, copy = u] { ingestUpdate(copy); }, bytes};
  });
}

void Client::ingestUpdate(const wa::MessagesUpdate& u) {
  std::vector<std::pair<std::string, std::string>> changedMessages;
  std::set<std::string> chats;
  {
    Store::Batch batch(*store_);
    for (const wa::WAMessageUpdate& upd : u.updates) {
      const std::string chat = chatOf(upd.key);
      if (chat.empty()) continue;
      const std::string& id = upd.key.id;
      const proto::WebMessageInfo& w = upd.update;
      std::string where = chat;
      bool changed = false;
      if (upd.messageDeleted ||
          (w.has_messagestubtype() && w.messagestubtype() == proto::WebMessageInfo_StubType_REVOKE)) {
        store_->markDeleted(chat, id);
        changed = true;
      }
      if (w.has_status()) {
        if (upd.key.fromMe && w.status() == proto::WebMessageInfo_Status_ERROR) {
          // The server refused it (a nack: 463, 479...): failed, not a clock
          // forever; the code is kept for the app.
          const std::string code = w.messagestubparameters_size() ? w.messagestubparameters(0) : std::string();
          if (const auto c = store_->failOwn(chat, id, code)) {
            where = *c;
            changed = true;
          } else {
            rememberAck(id, code.empty() ? std::string("error") : code);
          }
        } else if (store_->updateStatus(chat, id, static_cast<int>(w.status()))) {
          changed = true;
        }
      }
      if (w.has_message() && w.message().has_editedmessage()) {
        proto::Message storage;
        std::string k, text;
        describeContent(unwrapContent(&w.message().editedmessage().message(), storage), k, text);
        std::vector<std::string> replies;
        if (store_->editMessage(chat, id, k, text, &replies)) changed = true;
        for (const std::string& r : replies) changedMessages.emplace_back(chat, r);
      } else if (w.has_message() && !upd.messageDeleted && wa::utils::getMediaContent(w.message())) {
        // A re-uploaded media message (new directPath): the new media goes
        // into the stored message where it was, inside its envelope.
        if (auto old = loadMessage(chat, id)) {
          if (!ingest::replaceMedia(*old->info.mutable_message(), w.message()))
            old->info.mutable_message()->CopyFrom(w.message());
          MessageRow row = makeRow(*old, chat, ingest::authorOf(*old, chat, canon()));
          fixRow(row);
          store_->putMessage(row, false);
        }
      }
      if (changed) {
        changedMessages.emplace_back(where, id);
        chats.insert(where);
      }
    }
    batch.commit();
  }
  for (const auto& [chat, id] : changedMessages) emitMessage(chat, id, false, false);
  for (const auto& c : chats) emitChat(c);
  flushMerges();
}

void Client::onReaction(const wa::MessagesReaction& u) {
  guard_.run("messages.reaction", [&] { ingestReaction(u); }, [&] {
    size_t bytes = 0;
    for (const wa::MessageReaction& x : u.reactions) bytes += protoBytes(x.reaction) + 256;
    return ingest::WriteGuard::Copy{[this, copy = u] { ingestReaction(copy); }, bytes};
  });
}

void Client::ingestReaction(const wa::MessagesReaction& u) {
  std::vector<std::pair<std::string, std::string>> changed;
  {
    Store::Batch batch(*store_);
    for (const wa::MessageReaction& r : u.reactions) {
      const std::string chat = chatOf(r.key);
      if (chat.empty()) continue;
      const std::string who = ingest::reactorOf(r.reaction.key(), chat, canon());
      // The newest by its sender's clock wins (a late copy changes nothing).
      if (store_->setReaction(chat, r.key.id, who, r.reaction.text(),
                              static_cast<int64_t>(r.reaction.sendertimestampms())))
        changed.emplace_back(chat, r.key.id);
    }
    batch.commit();
  }
  for (const auto& [chat, id] : changed) emitMessage(chat, id, false, false);
  flushMerges();
}

void Client::onDelete(const wa::MessagesDelete& u) {
  guard_.run("messages.delete", [&] { ingestDelete(u); }, [&] {
    return ingest::WriteGuard::Copy{[this, copy = u] { ingestDelete(copy); }, u.keys.size() * 256 + 128};
  });
}

void Client::ingestDelete(const wa::MessagesDelete& u) {
  if (u.all && u.jid) {
    const std::string chat = normalize(*u.jid);
    store_->clearChat(chat);
    removeChatMedia(chat);  // actions: its downloads with it
    emitChat(chat);
    return;
  }
  std::vector<std::pair<std::string, std::string>> gone;
  std::vector<std::string> files;  // actions: their downloads (deleteMedia, as the phone does)
  {
    Store::Batch batch(*store_);
    for (const auto& k : u.keys) {
      const std::string chat = chatOf(k);
      if (chat.empty()) continue;
      files.push_back(store_->mediaPath(chat, k.id));
      store_->deleteMessage(chat, k.id);  // and a re-delivered copy stays gone
      gone.emplace_back(chat, k.id);
    }
    batch.commit();
  }
  for (const std::string& f : files) removeCachedMedia(f);
  std::set<std::string> chats;
  for (const auto& [chat, id] : gone) {
    Json j;
    j.obj().kv("type", "message_delete").kv("chat", chat).kv("id", id).end();
    events_.push(j.take());
    chats.insert(chat);
  }
  for (const auto& c : chats) emitChat(c);
}

void Client::onChats(const std::vector<wa::Chat>& chats, const std::vector<wa::ChatUpdateExtras>* extras) {
  guard_.run("chats", [&] { ingestChats(chats, extras); }, [&] {
    std::vector<wa::ChatUpdateExtras> e = extras ? *extras : std::vector<wa::ChatUpdateExtras>();
    const bool has = extras != nullptr;
    size_t bytes = e.size() * 16;
    for (const wa::Chat& c : chats) bytes += protoBytes(c);
    return ingest::WriteGuard::Copy{[this, copy = chats, e, has] { ingestChats(copy, has ? &e : nullptr); }, bytes};
  });
}

void Client::ingestChats(const std::vector<wa::Chat>& chats, const std::vector<wa::ChatUpdateExtras>* extras) {
  std::vector<std::string> jids;
  {
    Store::Batch batch(*store_);
    for (size_t i = 0; i < chats.size(); i++) {
      const bool nulled = extras && i < extras->size() && (*extras)[i].unreadCountNull;
      // Live updates carry unreadCount as Baileys does: an increment, not a
      // total; the store counts new messages itself (ingest.h).
      const ChatPatch p = ingest::liveChatPatch(chats[i], nulled, canon());
      if (p.jid.empty() || wa::binary::isJidStatusBroadcast(p.jid)) continue;
      store_->upsertChat(p);
      jids.push_back(p.jid);
    }
    batch.commit();
  }
  for (const std::string& jid : jids) emitChat(jid);
  flushMerges();
}

void Client::onContacts(const std::vector<wa::Contact>& contacts, bool live) {
  auto body = [this, live](const std::vector<wa::Contact>& list) {
    std::vector<std::string> retitled;
    {
      Store::Batch batch(*store_);
      ingestContacts(list, &retitled);
      batch.commit();
    }
    // The chat list and the open chat take the new name at once.
    if (live)
      for (const std::string& jid : retitled)
        if (store_->chatExists(jid)) emitChat(jid);
    flushMerges();
  };
  guard_.run("contacts", [&] { body(contacts); }, [&] {
    size_t bytes = 0;
    for (const wa::Contact& c : contacts)
      bytes += 256 + c.id.size() + textBytes(c.lid) + textBytes(c.phoneNumber) + textBytes(c.name) +
               textBytes(c.notify) + textBytes(c.username) + textBytes(c.verifiedName) + textBytes(c.imgUrl) +
               textBytes(c.status);
    return ingest::WriteGuard::Copy{[body, copy = contacts] { body(copy); }, bytes};
  });
}

void Client::ingestContacts(const std::vector<wa::Contact>& contacts, std::vector<std::string>* retitled) {
  for (const wa::Contact& c : contacts) {
    const ingest::ContactRecord rec = ingest::contactOf(c, canon());
    if (rec.mapping) rememberLid(rec.mapping->first, rec.mapping->second);
    const std::string& jid = rec.patch.jid;
    if (jid.empty()) continue;
    if (store_->upsertContact(rec.patch) && retitled) retitled->push_back(jid);
    if (rec.avatarChanged) {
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
  // A history chunk (thousands of messages, their thumbnails) is never kept
  // for later on a full disk - a phone has not the memory for a dozen of
  // them: reported and dropped.
  guard_.run("history", [&] { ingestHistory(h); }, [&] {
    wa::log::warn("store: the disk is full: a history chunk dropped (" + std::to_string(h.messages.size()) +
                  " messages, " + std::to_string(h.chats.size()) + " chats)");
    return ingest::WriteGuard::Copy{};
  });
}

void Client::ingestHistory(const wa::MessagingHistorySet& h) {
  size_t stored = 0;
  {
    Store::Batch batch(*store_);
    for (const auto& [lid, pn] : h.lidPnMappings) rememberLid(lid, pn);
    ingestContacts(h.contacts, nullptr);
    for (const wa::Chat& c : h.chats) {
      int64_t recv = 0;
      auto it = h.lastMessageRecvTimestamps.find(c.id());
      if (it != h.lastMessageRecvTimestamps.end()) recv = it->second;
      // Only the fields the chunk carries change (ingest.h historyChatPatch).
      const ChatPatch p = ingest::historyChatPatch(c, recv, canon());
      if (p.jid.empty() || wa::binary::isJidStatusBroadcast(p.jid)) continue;
      store_->upsertChat(p);
    }
    // A chunk lists each conversation's messages newest first (BaileysCPP
    // history.cpp keeps the first as the chat's latest and takes the
    // newest incoming time from the first incoming; Baileys' own store
    // prepends them one by one) - the initial sync and an ON_DEMAND chunk
    // (older messages from the phone, wa_fetch_history) alike. They are
    // stored oldest first: messages of one second are ordered by their
    // rowid (their arrival, Store::messagesJson), so a forwarded batch or an
    // album of one second keeps the order it was sent in, and the chat's
    // last message is the newest of that second, not the oldest.
    //
    // Push names first, newest first (the chunk's order): they name people
    // the address book does not - a missing name is filled, with the newest
    // message's, and an older message's never replaces it.
    std::set<std::string> named;
    for (const wa::WAMessage& m : h.messages) {
      if (m.key.fromMe || !isDisplayable(m)) continue;
      const std::string chat = chatOf(m.key);
      if (chat.empty() || wa::binary::isJidStatusBroadcast(chat)) continue;
      const std::string push = m.info.pushname();
      if (push.empty()) continue;
      // A group author from history is in WebMessageInfo.participant.
      const std::string sender = ingest::authorOf(m, chat, canon());
      if (!sender.empty() && named.insert(sender).second) store_->fillNotify(sender, push);
    }
    for (auto it = h.messages.rbegin(); it != h.messages.rend(); ++it) {
      const wa::WAMessage& m = *it;
      const bool show = isDisplayable(m);
      const bool carried = m.info.reactions_size() > 0 || m.info.userreceipt_size() > 0;
      if (!show && !carried) continue;
      const std::string chat = chatOf(m.key);
      if (chat.empty() || wa::binary::isJidStatusBroadcast(chat)) continue;
      if (show) {
        const std::string sender = ingest::authorOf(m, chat, canon());
        MessageRow row = makeRow(m, chat, sender);
        fixRow(row);
        if (store_->putMessage(row, false).stored) stored++;
      }
      // Reactions and receipts WhatsApp keeps inside history messages.
      if (carried) storeEmbedded(m, chat, nullptr);
    }
    batch.commit();
  }
  Json j;
  j.obj().kv("type", "history").kv("messages", static_cast<int64_t>(stored));
  j.kv("chats", static_cast<int64_t>(h.chats.size()));
  if (h.progress) j.kv("progress", static_cast<int64_t>(*h.progress));
  if (h.syncType) j.kv("syncType", static_cast<int64_t>(*h.syncType));
  j.end();
  events_.push(j.take());
  flushMerges();
}

void Client::storeEmbedded(const wa::WAMessage& m, const std::string& chat,
                           std::vector<std::pair<std::string, std::string>>* changed) {
  const bool any =
      ingest::storeEmbedded(*store_, m, chat, canon(), [this](const std::string& jid) { return isMe(jid); });
  if (any && changed) changed->emplace_back(chat, m.key.id);
}

void Client::onReceipts(const wa::MessageReceiptUpdate& u) {
  guard_.run("message-receipt.update", [&] { ingestReceipts(u); }, [&] {
    return ingest::WriteGuard::Copy{[this, copy = u] { ingestReceipts(copy); }, u.updates.size() * 256 + 128};
  });
}

void Client::ingestReceipts(const wa::MessageReceiptUpdate& u) {
  std::vector<std::pair<std::string, std::string>> changed;
  std::set<std::string> chats;
  {
    Store::Batch batch(*store_);
    for (const wa::MessageUserReceiptUpdate& r : u.updates) {
      const std::string chat = chatOf(r.key);
      if (chat.empty() || wa::binary::isJidStatusBroadcast(chat)) continue;
      const std::string who = normalize(r.receipt.userjid());
      std::optional<std::string> moved;
      if (isMe(who)) {
        // Our phone's own receipt for its copy ("sender", read stamped): not
        // a reader, but the server has the message (when it is ours: a
        // "read-self" for someone else's comes keyed fromMe too).
        if (r.key.fromMe) moved = store_->ackOwn(chat, r.key.id);
      } else if (const auto rec = ingest::receiptOf(chat, r.key.id, r.receipt, canon())) {
        if (store_->setReceipt(rec->chat, rec->id, rec->participant, rec->status, rec->ts)) moved = chat;
      }
      if (moved) {
        changed.emplace_back(*moved, r.key.id);
        chats.insert(*moved);
      }
    }
    batch.commit();
  }
  for (const auto& [chat, id] : changed) emitMessage(chat, id, false, false);
  for (const auto& c : chats) emitChat(c);
}

void Client::onAck(const wa::binary::BinaryNode& n) {
  auto attr = [&](const char* k) {
    auto it = n.attrs.find(k);
    return it == n.attrs.end() ? std::string() : it->second;
  };
  // A nack (error="463"...) is BaileysCPP's: it comes as messages.update ERROR.
  if (!attr("error").empty()) return;
  const std::string id = attr("id"), from = attr("from");
  if (id.empty()) return;
  auto ack = [this, id, from] {
    if (const auto chat = store_->ackOwn(normalize(from), id)) {
      emitMessage(*chat, id, false, false);
      emitChat(*chat);
    } else {
      rememberAck(id, std::string());  // our row may not be stored yet (storeOwn)
    }
  };
  guard_.run("ack", ack, [&] { return ingest::WriteGuard::Copy{ack, 256}; });
}

void Client::onLidMapping(const wa::LidMappingUpdate& m) {
  // Only a LID and a phone number (either way round): BaileysCPP forwards
  // these unchecked, and a merge of anything else would turn a person's
  // chat into a LID chat (Store::mergeLid checks it too).
  const auto pair = ingest::lidPair(m.lid, m.pn);
  if (!pair) {
    if (!m.lid.empty() || !m.pn.empty()) wa::log::debug("lid-mapping: not a LID and a number: " + m.lid + " " + m.pn);
    return;
  }
  auto merge = [this, lid = pair->first, pn = pair->second] {
    rememberLid(lid, pn);
    queueMerge(lid, pn);  // also when known: a store row may still name the LID
    flushMerges();
  };
  guard_.run("lid-mapping", merge, [&] { return ingest::WriteGuard::Copy{merge, 256}; });
}

void Client::queueMerge(const std::string& lid, const std::string& pn) {
  if (!wa::binary::isLidUser(lid) || !wa::binary::isPnUser(pn)) return;
  std::lock_guard<std::mutex> lk(mergeMtx_);
  pendingMerges_.emplace_back(lid, pn);
}

void Client::flushMerges() {
  std::vector<std::pair<std::string, std::string>> todo;
  {
    std::lock_guard<std::mutex> lk(mergeMtx_);
    todo.swap(pendingMerges_);
  }
  if (todo.empty()) return;
  std::vector<std::pair<std::string, std::string>> gone;
  std::set<std::string> touched;
  try {
    Store::Batch batch(*store_);
    for (const auto& [lid, pn] : todo) {
      const Store::Merge m = store_->mergeLid(lid, pn);
      if (m.chatMerged) gone.emplace_back(lid, pn);
      touched.insert(m.touched.begin(), m.touched.end());
    }
    batch.commit();
  } catch (const StoreError& e) {
    // A full disk: tried again after the next event (and at every open).
    if (e.full()) {
      std::lock_guard<std::mutex> lk(mergeMtx_);
      pendingMerges_.insert(pendingMerges_.begin(), todo.begin(), todo.end());
    }
    wa::log::warn(std::string("LID merge: ") + e.what());
    return;
  } catch (const std::exception& e) {
    wa::log::warn(std::string("LID merge: ") + e.what());
    return;
  }
  for (const auto& [lid, pn] : gone) {
    // The LID's chat is the number's now: the app drops the row and shows
    // (or opens) the number's chat instead.
    Json j;
    j.obj().kv("type", "chat_delete").kv("chat", lid).kv("mergedInto", pn).end();
    events_.push(j.take());
  }
  try {
    for (const std::string& c : touched)
      if (store_->chatExists(c)) emitChat(c);
  } catch (const std::exception& e) {
    wa::log::warn(std::string("LID merge: ") + e.what());
  }
}

void Client::resolveLids(Socket& s) {
  const std::vector<std::string> stored = store_->lidJids();
  std::vector<std::string> ask;
  {
    std::lock_guard<std::mutex> lk(lidMtx_);
    ask = lidMisses_.toAsk(stored);
  }
  if (!ask.empty()) {
    // One look-up for all of them (big LID-addressed groups name hundreds
    // of authors without a number), not one key-store read each.
    std::vector<wa::signal::LIDMapping> found;
    try {
      found = s.signalRepository().lidMapping().getPNsForLIDs(ask);
    } catch (const std::exception& e) {
      wa::log::warn(std::string("resolving LIDs: ") + e.what());
      return;
    }
    std::set<std::string> mapped;
    for (const wa::signal::LIDMapping& f : found) {
      const auto pair = ingest::lidPair(f.lid, f.pn);
      if (!pair) continue;
      mapped.insert(pair->first);
      rememberLid(pair->first, pair->second);
      queueMerge(pair->first, pair->second);  // also when known: a store row still names the LID
    }
    std::lock_guard<std::mutex> lk(lidMtx_);
    for (const std::string& lid : ask)
      if (!mapped.count(lid)) lidMisses_.missed(lid);  // asked again once a mapping for it comes
  }
  flushMerges();
}

void Client::lookUpLids(Socket& s, const std::vector<std::string>& lids) {
  std::vector<std::string> ask;
  {
    std::lock_guard<std::mutex> lk(lidMtx_);
    for (const std::string& lid : lidMisses_.toAsk(lids))
      if (!lidToPn_.count(lid)) ask.push_back(lid);
  }
  if (ask.empty()) return;
  const std::vector<wa::signal::LIDMapping> found = s.signalRepository().lidMapping().getPNsForLIDs(ask);
  std::set<std::string> mapped;
  for (const wa::signal::LIDMapping& f : found) {
    const auto pair = ingest::lidPair(f.lid, f.pn);
    if (!pair) continue;
    mapped.insert(pair->first);
    rememberLid(pair->first, pair->second);
  }
  std::lock_guard<std::mutex> lk(lidMtx_);
  for (const std::string& lid : ask)
    if (!mapped.count(lid)) lidMisses_.missed(lid);
}

void Client::enableEmbeddedReplay() {
  if (embeddedReplay_.exchange(true)) return;
  // On the store's backfill thread. The handler runs inside the store's
  // transaction: it resolves only by what is known here (normalizeKnown)
  // and who we are - BaileysCPP's key store is asked before, by
  // learnEmbeddedLids, outside the store's locks.
  store_->setEmbeddedHandler(
      [this](const std::string& chat, const std::string& id, const proto::WebMessageInfo& info) {
        wa::WAMessage m = wa::WAMessage::fromProto(info);
        m.key.id = id;
        return ingest::storeEmbedded(
            *store_, m, chat, [this](const std::string& jid, const std::string&) { return normalizeKnown(jid); },
            [this](const std::string& jid) { return isSelf(jid); }, /*replay=*/true);
      },
      [this](const std::vector<const proto::WebMessageInfo*>& infos) { learnEmbeddedLids(infos); });
}

void Client::learnEmbeddedLids(const std::vector<const proto::WebMessageInfo*>& infos) {
  std::set<std::string> lids;
  for (const proto::WebMessageInfo* info : infos)
    for (const std::string& lid : ingest::embeddedLids(*info)) lids.insert(lid);
  std::vector<std::string> unknown;
  {
    std::lock_guard<std::mutex> lk(lidMtx_);
    for (const std::string& lid : lids)
      if (!lidToPn_.count(lid)) unknown.push_back(lid);
  }
  if (unknown.empty()) return;
  // What earlier sessions learned (the contacts' lid), then BaileysCPP's
  // LID store, while a connection is there.
  for (const auto& [lid, pn] : store_->lidNumbers(unknown)) rememberLid(lid, pn);
  std::shared_ptr<Socket> s;
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    s = sock_;
  }
  if (s) {
    try {
      lookUpLids(*s, unknown);
    } catch (const std::exception& e) {
      wa::log::warn(std::string("resolving LIDs: ") + e.what());
    }
  }
  flushMerges();  // what the store had under them already
}

void Client::rememberAck(const std::string& id, const std::string& error) {
  std::lock_guard<std::mutex> lk(ackMtx_);
  if (earlyAcks_.size() >= 64) earlyAcks_.pop_front();
  earlyAcks_.emplace_back(id, error);
}

void Client::applyEarlyAck(const std::string& chat, const std::string& id) {
  std::optional<std::string> error;
  {
    std::lock_guard<std::mutex> lk(ackMtx_);
    for (auto it = earlyAcks_.begin(); it != earlyAcks_.end(); ++it) {
      if (it->first != id) continue;
      error = it->second;
      earlyAcks_.erase(it);
      break;
    }
  }
  if (!error) return;
  if (error->empty()) store_->ackOwn(chat, id);
  else store_->failOwn(chat, id, *error);
}

void Client::storageEvent(const std::string& error) {
  Json j;
  j.obj().kv("type", "storage").kv("error", error).end();
  events_.push(j.take());
  if (error == "full") scheduleKeptRetry();
}

void Client::scheduleKeptRetry() {
  std::lock_guard<std::mutex> lk(sockMtx_);
  // No connection: the next one's open arms it. Armed on this one already:
  // one timer.
  if (!sock_ || keptRetryOn_ == sock_.get()) return;
  Socket* s = sock_.get();
  keptRetryOn_ = s;
  // On the socket's worker, in order with the events; dropped with the
  // socket, so the raw pointer never outlives it.
  s->schedule(guard_.retryEvery(), [this, s] { retryKept(*s); });
}

void Client::retryKept(Socket& s) {
  guard_.retry(true);  // what is kept, oldest first; nothing kept but full: the probe
  const bool again = guard_.waiting();
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    if (sock_.get() != &s) return;  // another connection's open arms its own
    if (again) {
      s.schedule(guard_.retryEvery(), [this, &s] { retryKept(s); });
      return;
    }
    keptRetryOn_ = nullptr;
  }
  // An event kept between the look and here found the timer still armed:
  // armed again for it.
  if (guard_.waiting()) scheduleKeptRetry();
}

void Client::clearIngestState() {
  guard_.clear();
  forgetOwnName();  // actions: the name set for the account that is gone
  {
    std::lock_guard<std::mutex> lk(ackMtx_);
    earlyAcks_.clear();
  }
  {
    std::lock_guard<std::mutex> lk(mergeMtx_);
    pendingMerges_.clear();
  }
  std::lock_guard<std::mutex> lk(lidMtx_);
  lidToPn_.clear();
  lidMisses_.clear();
}

void Client::onPresence(const wa::PresenceUpdate& p) {
  Json j;
  j.obj().kv("type", "presence").kv("chat", normalize(p.id)).key("presences").arr();
  std::optional<int> online;  // actions: a group's members online (Sup Presence.online)
  for (const auto& [who, d] : p.presences) {
    j.obj().kv("jid", normalize(who)).kv("state", d.lastKnownPresence);
    if (d.lastSeen) j.kv("lastSeen", *d.lastSeen);
    if (d.groupOnlineCount) {
      j.kv("online", *d.groupOnlineCount);
      online = d.groupOnlineCount;
    }
    j.end();
  }
  j.end();
  if (online) j.kv("online", *online);
  j.end();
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
  // Every send of ours carries the server's clock already (timestampSec:
  // the outbox, forwards): the message, its echo and this row agree, so the
  // echo stored first no longer keeps this device's time.
  const bool isNew = store_->upsertMessage(row, false);
  try {
    applyEarlyAck(chat, row.id);  // the server's ack may have come first
  } catch (const std::exception& e) {
    wa::log::warn(std::string("ack: ") + e.what());
  }
  emitMessage(chat, row.id, isNew, false);
  emitChat(chat);
  flushMerges();
}

}  // namespace wacore
