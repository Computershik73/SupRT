// The connection loop and the BaileysCPP events. Actions and media are in
// actions.cpp / media.cpp.
#include "client.h"

#include "net_config.h"

#include <cstdlib>

namespace wacore {

namespace fs = std::filesystem;

Client::Client(fs::path dataDir, ClientOptions options) : dataDir_(std::move(dataDir)), options_(std::move(options)) {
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
  runner_ = std::thread([this] {
    try {
      run();
    } catch (const std::exception& e) {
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
  if (runner_.joinable() && runner_.get_id() != std::this_thread::get_id()) runner_.join();
}

void Client::reconnectNow() {
  {
    std::lock_guard<std::mutex> lk(runMtx_);
    wakeUp_ = true;
  }
  runCv_.notify_all();
}

wa::auth::Config Client::makeConfig() {
  wa::auth::Config cfg;
  // tlsCaFile stays empty: the trust anchors compiled into LovitTls.dll (or
  // their PEM copy for mbedTLS), see net_config.cpp installNetworking().
  // The proxy as it is set now; a change applies from the next connection.
  cfg.agent = net::proxyFor(cfg.waWebSocketUrl);  // the WebSocket
  cfg.fetchAgent = net::proxyUrl();                // media, history and app-state blobs, link previews
  cfg.browser = options_.browser;
  cfg.markOnlineOnConnect = options_.markOnline;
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
  return cfg;
}

void Client::run() {
  // WhatsApp refuses stale clients (405): take the current WA Web version
  // before connecting, and keep it for when the fetch fails.
  // At most twice a day: where WhatsApp is blocked the fetch only times out,
  // and the first connection attempt should not wait for it.
  auto refreshVersion = [this](bool force) {
    const std::string at = store_->kvGet("waVersionAt");
    const int64_t last = at.empty() ? 0 : std::atoll(at.c_str());
    if (!force && nowSeconds() - last < 12 * 3600) return;
    if (auto v = wa::socket::fetchLatestWaWebVersion("", 5, net::proxyUrl())) {
      store_->kvSet("waVersion", std::to_string((*v)[0]) + "." + std::to_string((*v)[1]) + "." +
                                     std::to_string((*v)[2]));
      store_->kvSet("waVersionAt", std::to_string(nowSeconds()));
    }
  };
  state("connecting");
  refreshVersion(false);

  int failures = 0;
  for (;;) {
    {
      std::lock_guard<std::mutex> lk(runMtx_);
      if (stopping_) break;
      wakeUp_ = false;
    }
    std::shared_ptr<Socket> s;
    {
      std::lock_guard<std::mutex> lk(authMtx_);
      s = std::shared_ptr<Socket>(wa::socket::makeWASocket(makeConfig(), auth_->state()).release());
    }
    hook(*s);
    {
      std::lock_guard<std::mutex> lk(sockMtx_);
      sock_ = s;
      open_ = false;
    }
    state("connecting");
    bool reached = false;
    const auto reachedId = s->ev.on<wa::socket::ConnectionUpdate>([&reached](const wa::socket::ConnectionUpdate& u) {
      if (u.qr || u.connection == "open") reached = true;
    });
    std::string lastError;
    const auto errorId = s->ev.on<wa::socket::ConnectionUpdate>([&lastError](const wa::socket::ConnectionUpdate& u) {
      if (u.connection == "close" && u.error) lastError = *u.error;
    });

    {
      std::lock_guard<std::mutex> lk(runMtx_);
      if (stopping_) s->end(wa::socket::kConnectionClosed, "stopped", wa::socket::NextAction::Exit);
    }
    s->connect();
    const wa::socket::NextAction next = s->waitForClose();
    s->ev.off(reachedId);
    s->ev.off(errorId);
    {
      std::lock_guard<std::mutex> lk(sockMtx_);
      sock_.reset();
      open_ = false;
    }
    joinBackground();
    const int reason = s->lastDisconnectReason().value_or(0);
    s.reset();  // joins the socket's threads

    {
      std::lock_guard<std::mutex> lk(runMtx_);
      if (stopping_) break;
    }

    if (reason == wa::socket::kLoggedOut || reason == wa::socket::kForbidden || reason == 419 ||
        reason == wa::socket::kMultideviceMismatch) {
      // Removed from the phone's linked devices (401), or a session WhatsApp
      // no longer takes (403, 411, 419): start over with a new QR.
      {
        std::lock_guard<std::mutex> lk(authMtx_);
        auth_.reset();
        std::error_code ec;
        fs::remove_all(dataDir_ / "auth", ec);
        fs::remove_all(dataDir_ / "media", ec);
        fs::remove_all(dataDir_ / "avatars", ec);
        store_->wipe();
        auth_ = std::make_unique<wa::auth::MultiFileAuthState>(dataDir_ / "auth");
      }
      state("logged_out", reason);
      failures = 0;
      continue;
    }

    if (next == wa::socket::NextAction::Exit && reason == wa::socket::kTimedOut && !registered()) {
      // "QR refs attempts ended": nobody scanned the codes of this
      // connection. The login screen is still showing — start over with
      // fresh codes instead of leaving it on a dead one.
      failures = 0;
      continue;
    }

    if (next == wa::socket::NextAction::Exit) {
      if (reason == 405) {
        // Stale client version: with a newer one from WA Web, try again.
        const std::string before = store_->kvGet("waVersion");
        refreshVersion(true);
        if (store_->kvGet("waVersion") != before) {
          state("waiting", reason, "client version updated");
          continue;
        }
      }
      state("closed", reason, lastError);
      // Wait for the app to ask again (reconnectNow) or to stop.
      std::unique_lock<std::mutex> lk(runMtx_);
      runCv_.wait(lk, [this] { return stopping_ || wakeUp_; });
      continue;
    }

    // 515 right after pairing is expected; back off on repeated failures.
    failures = (reached || reason == wa::socket::kRestartRequired) ? 0 : failures + 1;
    const int delayMs = failures == 0 ? 0 : std::min(30'000, 1'000 << std::min(failures, 5));
    if (delayMs > 0) {
      state("waiting", reason, lastError);
      std::unique_lock<std::mutex> lk(runMtx_);
      runCv_.wait_for(lk, std::chrono::milliseconds(delayMs), [this] { return stopping_ || wakeUp_; });
    }
  }
  state("stopped");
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
    if (sock_) return sock_->user().has_value();
  }
  std::lock_guard<std::mutex> lk(authMtx_);
  return auth_ && auth_->state().creds.me.has_value();
}

std::string Client::requestPairingCode(const std::string& phone) {
  std::shared_ptr<Socket> s;
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    s = sock_;
  }
  if (!s) throw std::runtime_error("not connected");
  std::string digits;
  for (char c : phone)
    if (c >= '0' && c <= '9') digits += c;
  return s->requestPairingCode(digits);
}

void Client::logout() {
  std::shared_ptr<Socket> s;
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    if (open_) s = sock_;
  }
  if (s) {
    // The server answers with 401, and run() wipes everything and shows a
    // new QR code.
    s->logout();
    return;
  }
  stop();
  {
    std::lock_guard<std::mutex> lk(authMtx_);
    auth_.reset();
    std::error_code ec;
    fs::remove_all(dataDir_ / "auth", ec);
    fs::remove_all(dataDir_ / "media", ec);
    fs::remove_all(dataDir_ / "avatars", ec);
    store_->wipe();
    auth_ = std::make_unique<wa::auth::MultiFileAuthState>(dataDir_ / "auth");
  }
  state("logged_out");
  start();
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
    Json j;
    j.obj().kv("type", "qr").kv("code", *u.qr).end();
    events_.push(j.take());
  }
  if (u.isNewLogin) events_.push(R"({"type":"paired"})");
  if (!u.connection) return;
  if (*u.connection == "open") {
    {
      std::lock_guard<std::mutex> lk(sockMtx_);
      open_ = true;
    }
    state("open");
    events_.push(std::string(R"({"type":"me","me":)") + me() + "}");
    background([this, &s] { afterOpen(s); });
  } else if (*u.connection == "close") {
    std::lock_guard<std::mutex> lk(sockMtx_);
    open_ = false;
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
