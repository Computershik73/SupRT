// The outbox and the transfers: Sup's Messenger::sendText / sendMedia /
// sendNow / sendMediaNow / resendOutbox and its progress reports, ported.
//
// Our message is stored first - a pending row (status 1, the clock) with the
// outbox entry that says how to send it - and the app sees it at once; then
// one of the core's two senders sends it: texts in their order on one thread
// (Sup's interactive lane), files on another (its media lane), so a text
// never waits for an upload. Each sender, woken, sends every queued entry of
// its kind oldest first, re-reading each from the store (a cancel, a delete
// or another drain may have taken it meanwhile). Sent with the pending row's
// id and time (the server's clock): the echo BaileysCPP posts and storeOwn
// land on the same row. What a failure leaves is act::sendOutcome's: the
// connection went - queued, sent again at the next open (afterOpenActions);
// anything else - failed (status 0, sendError), sent again only by
// wa_resend; the person's cancel - failed, never by itself.
//
// Unlike Sup's (from_me AND status = 1), what is in the outbox is said by
// the outbox table: history brings our old messages (and service lines) as
// pending too, and an entry that went out (state "sent") is not sent again
// while it waits for the server's ack - a resend after a lost ack would
// have been a second message for nothing.
#include "client.h"

#include <fstream>
#include <iterator>

#include "net_config.h"
#include "utils/messages.h"

namespace wacore {

namespace fs = std::filesystem;

namespace {

wa::Bytes readAll(const std::string& path) {
  if (path.empty()) return {};
  std::ifstream in(pathFromUtf8(path), std::ios::binary);
  if (!in) return {};
  return wa::Bytes(std::istreambuf_iterator<char>(in), {});
}

}  // namespace

// ------------------------------------------------------------- queueing

std::string Client::newMessageId() {
  std::string me;
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    if (sock_)
      if (const auto u = sock_->user()) me = u->id;
  }
  if (me.empty()) {
    std::lock_guard<std::mutex> lk(selfMtx_);
    me = selfPn_;
  }
  if (me.empty()) throw std::runtime_error("not logged in");
  return wa::utils::generateMessageIDV2(me);
}

std::string Client::quoteOf(const std::string& chat, const std::string& quotedId, bool& fromMe) {
  fromMe = false;
  if (quotedId.empty()) return {};
  const auto q = loadMessage(chat, quotedId);
  if (!q) return {};  // not stored: sent without the quote, as before
  fromMe = q->key.fromMe;
  return quotedId;
}

std::string Client::sendText(const JsonIn& req) {
  const std::string chat = req.str("chat");
  const std::string text = req.str("text");
  if (chat.empty()) throw std::runtime_error("no chat to send to");
  if (text.empty()) throw std::runtime_error("nothing to send");
  bool quotedFromMe = false;
  const std::string quotedId = quoteOf(chat, req.str("quotedId"), quotedFromMe);
  const std::vector<std::string> mentions = req.strings("mentions");
  const std::string id = newMessageId();
  // The server's clock (Sup: nowMs() + serverOffsetMs_): the message, its
  // echo and the stored row sort with the replies around it.
  const int64_t ts = serverNow();
  Store::OutboxRow out;
  out.chat = chat;
  out.id = id;
  out.kind = "text";
  out.ts = ts;
  out.request = act::textRequest(chat, text, quotedId, mentions);
  store_->putPending(act::pendingText(chat, id, ts, text, mentions, quotedId, quotedFromMe), "", out);
  emitMessage(chat, id, true, false);
  emitChat(chat);
  wakeOutbox(true, false);
  return store_->messageJson(chat, id);
}

std::string Client::sendMedia(const JsonIn& req) {
  const std::string chat = req.str("chat");
  if (chat.empty()) throw std::runtime_error("no chat to send to");
  act::MediaAsk ask = act::mediaAsk(req);
  bool quotedFromMe = false;
  const std::string quotedId = quoteOf(chat, req.str("quotedId"), quotedFromMe);
  return queueMedia(chat, newMessageId(), std::move(ask), quotedId, quotedFromMe);
}

std::string Client::sendSticker(const JsonIn& req) {
  const std::string chat = req.str("chat");
  if (chat.empty()) throw std::runtime_error("no chat to send to");
  const fs::path from = pathFromUtf8(req.str("path"));
  std::error_code ec;
  const uint64_t size = fs::file_size(from, ec);
  if (ec || size == 0) throw std::runtime_error("cannot send: not a readable file");
  if (size > 4u * 1024 * 1024) throw std::runtime_error("cannot send: too large for a sticker");
  const wa::Bytes data = readAll(req.str("path"));
  const std::optional<act::WebpInfo> info = act::webpInfo(data.data(), data.size());
  // A Lottie sticker (.was) cannot go out as a sticker of ours (Sup leaves
  // them out of the panel as well).
  if (!info) throw std::runtime_error("cannot send: not a WebP sticker");
  const std::string id = newMessageId();
  // A copy of our own, as for a download: the sticker the row points at stays
  // whatever happens to the favorite or the message it came from.
  const fs::path dir = fileIn(dataDir_ / "media", safeFileName(chat));
  fs::create_directories(dir);
  const fs::path file = fileIn(dir, safeFileName(id) + ".webp");
  fs::copy_file(from, file, fs::copy_options::overwrite_existing);
  act::MediaAsk ask;
  ask.kind = "sticker";
  ask.path = pathToUtf8(file);
  ask.mime = "image/webp";
  ask.width = info->width;
  ask.height = info->height;
  ask.animated = info->animated;
  bool quotedFromMe = false;
  const std::string quotedId = quoteOf(chat, req.str("quotedId"), quotedFromMe);
  try {
    return queueMedia(chat, id, std::move(ask), quotedId, quotedFromMe);
  } catch (...) {
    fs::remove(file, ec);
    throw;
  }
}

std::string Client::queueMedia(const std::string& chat, const std::string& id, act::MediaAsk ask,
                               const std::string& quotedId, bool quotedFromMe) {
  std::error_code ec;
  const uint64_t size = ask.path.empty() ? 0 : fs::file_size(pathFromUtf8(ask.path), ec);
  if (ask.path.empty() || ec) throw std::runtime_error("cannot send: not a readable file");
  if (ask.kind.empty()) ask.kind = "document";
  if (ask.thumb.empty() && !ask.thumbPath.empty()) ask.thumb = readAll(ask.thumbPath);
  const int64_t ts = serverNow();
  Store::OutboxRow out;
  out.chat = chat;
  out.id = id;
  out.kind = ask.kind;
  out.ts = ts;
  out.request = act::mediaRequest(chat, ask, quotedId);
  // The local file is the media at once: the bubble shows it while it
  // uploads (Sup insertOutgoingMedia).
  store_->putPending(act::pendingMedia(chat, id, ts, ask, size, quotedId, quotedFromMe), ask.path, out);
  emitMessage(chat, id, true, false);
  emitChat(chat);
  wakeOutbox(false, true);
  return store_->messageJson(chat, id);
}

void Client::resend(const std::string& chat, const std::string& id) {
  const std::optional<Store::OutboxRow> row = store_->outboxRow(chat, id);
  if (!row) throw std::runtime_error("nothing to send again: the message is not in the outbox");
  if (!store_->retryOwn(chat, id)) throw std::runtime_error("not a failed message of ours");
  store_->setOutboxState(chat, id, Store::OutboxQueued);
  emitMessage(chat, id, false, false);
  emitChat(chat);
  const bool text = row->kind == "text";
  wakeOutbox(text, !text);
}

// ------------------------------------------------------------- senders

bool Client::connected() {
  std::lock_guard<std::mutex> lk(sockMtx_);
  return sock_ && open_;
}

void Client::wakeOutbox(bool texts, bool media) {
  {
    std::lock_guard<std::mutex> lk(outMtx_);
    if (outStop_) return;
    if (texts) textWake_ = true;
    if (media) mediaWake_ = true;
    // Started at the first send (or open): two threads less on a phone that
    // only reads.
    if (!textSender_.joinable()) textSender_ = std::thread([this] { outboxLoop(false); });
    if (!mediaSender_.joinable()) mediaSender_ = std::thread([this] { outboxLoop(true); });
  }
  outCv_.notify_all();
}

void Client::outboxLoop(bool media) {
  for (;;) {
    {
      std::unique_lock<std::mutex> lk(outMtx_);
      bool& wake = media ? mediaWake_ : textWake_;
      outCv_.wait(lk, [&] { return outStop_ || wake; });
      if (outStop_) return;
      wake = false;
    }
    try {
      drainOutbox(media);
    } catch (const std::exception& e) {
      wa::log::warn(std::string("outbox: ") + e.what());
    }
  }
}

void Client::drainOutbox(bool media) {
  // Each entry at most once a drain: a failure ends it as failed, a lost
  // connection ends the drain (the rest goes at the next open).
  std::set<std::string> tried;
  for (;;) {
    {
      std::lock_guard<std::mutex> lk(outMtx_);
      if (outStop_) return;
    }
    if (!connected()) return;
    bool any = false;
    for (const Store::OutboxRow& row : store_->outboxQueued(media, 20)) {
      if (!tried.insert(transferKey(row.chat, row.id)).second) continue;
      any = true;
      if (sendFromOutbox(row) == Sent::Keep) return;
      std::lock_guard<std::mutex> lk(outMtx_);
      if (outStop_) return;
    }
    if (!any) return;
  }
}

Client::Sent Client::sendFromOutbox(const Store::OutboxRow& queued) {
  const std::string chat = queued.chat, id = queued.id;
  // Registered before the entry is read again: a cancel, a delete or an
  // edit finds either the transfer (and stops it, or waits for it) or the
  // entry as it left it (failed, gone, rewritten) - which this reads.
  const std::shared_ptr<Transfer> transfer = beginTransfer(chat, id, true, queued.kind != "text");
  struct End {
    Client& c;
    const std::string& chat;
    const std::string& id;
    const std::shared_ptr<Transfer>& t;
    ~End() { c.endTransfer(chat, id, t); }
  } end{*this, chat, id, transfer};

  const std::optional<Store::OutboxRow> row = store_->outboxRow(chat, id);
  if (!row || row->state != Store::OutboxQueued) return Sent::Ok;  // sent, cancelled or deleted meanwhile
  std::shared_ptr<Socket> s;
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    if (sock_ && open_) s = sock_;
  }
  if (!s) return Sent::Keep;

  JsonIn req(row->request.c_str());
  const bool media = row->kind != "text";
  wa::utils::AnyMessageContent content;
  wa::socket::SendMessageOptions o;
  o.messageId = id;         // the pending row's: the echo and storeOwn land on it
  o.timestampSec = row->ts;  // the server's clock, as stamped on the row
  if (const std::string q = req.str("quotedId"); !q.empty())
    if (auto quoted = loadMessage(chat, q)) o.quoted = *quoted;

  act::ProgressThrottle throttle(std::chrono::steady_clock::now(), std::chrono::milliseconds(options_.progressEveryMs));
  uint64_t lastTotal = 0;
  if (!media) {
    content.text = req.str("text");
    content.mentions = req.strings("mentions");
  } else {
    act::MediaAsk ask = act::mediaAsk(req);
    std::error_code ec;
    if (!fs::is_regular_file(pathFromUtf8(ask.path), ec)) {
      // Deleted since: it cannot go out any more (Sup: "the file is gone").
      wa::log::warn("outbox: " + id + ": the file is gone");
      failOutbox(chat, id, "file");
      return Sent::Failed;
    }
    const std::string kindName = act::mediaKind(ask);
    wa::utils::MediaMessageInput m;
    m.media = wa::utils::MediaInput::fromFile(pathToUtf8(pathFromUtf8(ask.path)));
    m.caption = ask.caption;
    m.mimetype = ask.mime.empty() ? act::mimeFor(ask.path, kindName) : ask.mime;
    m.fileName = ask.fileName;
    if (const wa::Bytes thumb = readAll(ask.thumbPath); !thumb.empty()) m.jpegThumbnail = thumb;
    if (ask.width) m.width = ask.width;
    if (ask.height) m.height = ask.height;
    if (ask.seconds) m.seconds = ask.seconds;
    m.gifPlayback = ask.gif;
    if (!ask.waveform.empty()) m.waveform = ask.waveform;
    if (ask.kind == "image") {
      content.image = m;
    } else if (ask.kind == "video" || ask.kind == "ptv") {
      m.ptv = ask.kind == "ptv";
      content.video = m;
    } else if (ask.kind == "audio" || ask.kind == "ptt") {
      m.ptt = ask.kind == "ptt";
      content.audio = m;
    } else if (ask.kind == "sticker") {
      m.isAnimated = ask.animated;
      content.sticker = m;
    } else {
      if (m.fileName.empty()) m.fileName = pathToUtf8(pathFromUtf8(ask.path).filename());
      content.document = m;
    }
    // Upload progress about four times a second (Sup sendMediaNow); a
    // cancel stops the upload from here (BaileysCPP: WaError 499) - even at
    // the report of its last piece. Once that report returns, nothing stops
    // the message any more: committed (a cancel says 0, a delete waits).
    o.onUploadProgress = [&](uint64_t sent, uint64_t total) {
      auto stop = [](int why) { throw std::runtime_error(why == kCancelPerson ? "cancelled" : "the client stops"); };
      if (sent >= total) {
        std::lock_guard<std::mutex> lk(transferMtx_);
        if (const int why = transfer->cancel.load()) stop(why);
        transfer->committed = true;
      } else if (const int why = transfer->cancel.load()) {
        stop(why);
      }
      lastTotal = total;
      if (sent < total && throttle.due(std::chrono::steady_clock::now(), sent))
        progressEvent(chat, id, static_cast<int64_t>(sent), static_cast<int64_t>(total));
    };
  }

  // The person's cancel (or delete) before it goes; past this a text cannot
  // be stopped: committed under the lock they decide under.
  bool cancelled = false;
  {
    std::lock_guard<std::mutex> lk(transferMtx_);
    cancelled = transfer->cancel.load() == kCancelPerson;
    if (!cancelled && !media) transfer->committed = true;
  }
  int status = 0;
  std::string error;
  try {
    if (cancelled) throw wa::WaError("cancelled", 499);
    const wa::WAMessage sent = s->sendMessage(chat, content, o);
    // Out: never sent again by the outbox, whatever comes of the ack.
    store_->setOutboxState(chat, id, Store::OutboxSent);
    if (throttle.any()) progressEvent(chat, id, static_cast<int64_t>(lastTotal), static_cast<int64_t>(lastTotal));
    try {
      storeOwn(sent);
    } catch (const std::exception& e) {
      wa::log::warn(std::string("outbox: sent, not stored: ") + e.what());
    }
    return Sent::Ok;
  } catch (const wa::WaError& e) {
    status = e.statusCode;
    error = e.what();
  } catch (const std::exception& e) {
    error = e.what();
  }
  if (throttle.any()) progressEvent(chat, id, -1, static_cast<int64_t>(lastTotal));
  const int why = transfer->cancel.load();
  bool stopping = why == kCancelStop;
  {
    std::lock_guard<std::mutex> lk(outMtx_);
    stopping = stopping || outStop_;
  }
  const act::SendOutcome outcome = act::sendOutcome(status, connected(), why == kCancelPerson, stopping);
  wa::log::warn("outbox: " + id + " not sent (" + std::to_string(status) + " " + error + "): " +
                (outcome == act::SendOutcome::Keep ? "again at the next open" : "failed"));
  switch (outcome) {
    case act::SendOutcome::Keep:
      // Queued as it was: it goes again at the next open (the same id). A
      // sendMessage that throws has sent nothing, even one cut off in its
      // relay or after its upload: BaileysCPP writes the stanza last (after
      // the device lookups and the pre-keys) and only queues it there
      // (WsClient::send never throws; sendFrameLocked throws before it
      // writes). So it is still a message nobody has - a delete takes it
      // here, an edit rewrites what goes (actions.cpp).
      return Sent::Keep;
    case act::SendOutcome::Cancel:
      failOutbox(chat, id, "cancelled");
      return Sent::Failed;
    case act::SendOutcome::Fail:
      break;
  }
  failOutbox(chat, id, status ? std::to_string(status) : std::string("error"));
  return Sent::Failed;
}

void Client::failOutbox(const std::string& chat, const std::string& id, const std::string& error) {
  store_->setOutboxState(chat, id, Store::OutboxFailed, error);
  if (const auto where = store_->failOwn(chat, id, error)) {
    emitMessage(*where, id, false, false);
    emitChat(*where);
  }
}

void Client::stopOutbox() {
  {
    std::lock_guard<std::mutex> lk(outMtx_);
    outStop_ = true;
  }
  outCv_.notify_all();
  cancelAllTransfers(kCancelStop);
  if (textSender_.joinable()) textSender_.join();
  if (mediaSender_.joinable()) mediaSender_.join();
}

// ------------------------------------------------------------ transfers

std::shared_ptr<Client::Transfer> Client::beginTransfer(const std::string& chat, const std::string& id, bool send,
                                                        bool upload) {
  auto t = std::make_shared<Transfer>();
  t->send = send;
  t->upload = upload;
  std::lock_guard<std::mutex> lk(transferMtx_);
  transfers_[transferKey(chat, id)] = t;
  return t;
}

void Client::endTransfer(const std::string& chat, const std::string& id, const std::shared_ptr<Transfer>& t) {
  {
    std::lock_guard<std::mutex> lk(transferMtx_);
    auto it = transfers_.find(transferKey(chat, id));
    if (it != transfers_.end() && it->second == t) transfers_.erase(it);
  }
  transferCv_.notify_all();  // a delete or an edit waiting for this send
}

void Client::cancelAllTransfers(int why) {
  std::lock_guard<std::mutex> lk(transferMtx_);
  // A person's cancel (or delete) stays one: the client stopping meanwhile
  // would have left a cancelled send queued, to go at the next open.
  for (auto& [key, t] : transfers_)
    if (t->cancel.load() != kCancelPerson) t->cancel = why;
}

void Client::settleSend(std::unique_lock<std::mutex>& lk, const std::string& chat, const std::string& id, bool stop) {
  const std::string key = transferKey(chat, id);
  for (;;) {
    const auto it = transfers_.find(key);
    if (it == transfers_.end()) return;
    Transfer& t = *it->second;
    if (!t.send) {
      if (stop) t.cancel = kCancelPerson;  // a download of what goes: no file for it
      return;
    }
    if (stop && !t.committed.load()) {
      // Stopped, and not waited for: its commit point reads the cancel
      // under this lock, so it never goes now - and an upload notices only
      // at its next piece (after the file's encryption, a media_conn query,
      // a connect: up to a minute on a stalled link), holding the caller (an
      // ActionLane worker) all that time for nothing. What its sender does
      // once it notices (failOutbox, failOwn) finds the entry and the row
      // gone.
      t.cancel = kCancelPerson;
      return;
    }
    transferCv_.wait(lk);
  }
}

bool Client::cancelTransfer(const std::string& chat, const std::string& id) {
  std::lock_guard<std::mutex> lk(transferMtx_);
  auto it = transfers_.find(transferKey(chat, id));
  if (it != transfers_.end()) {
    // Going out already (a text being sent, a file whose upload is done):
    // nothing stops it now, and it is not reported as stopped.
    if (it->second->committed.load()) return false;
    it->second->cancel = kCancelPerson;
    return true;
  }
  // Queued, not started: failed now - under the lock a sender registers
  // under, so one that starts it after this reads it failed.
  const std::optional<Store::OutboxRow> row = store_->outboxRow(chat, id);
  if (row && row->state == Store::OutboxQueued) {
    failOutbox(chat, id, "cancelled");
    return true;
  }
  return false;
}

void Client::progressEvent(const std::string& chat, const std::string& id, int64_t done, int64_t total) {
  Json j;
  j.obj().kv("type", "progress").kv("chat", chat).kv("id", id).kv("done", done).kv("total", total).end();
  events_.push(j.take());
}

// --------------------------------------------------------- at every open

void Client::afterOpenActions(Socket& s) {
  // Partial files a killed app left (Sup removeStaleMediaFiles): once a
  // run, not the ones a download writes right now.
  if (!partsSwept_.exchange(true)) {
    size_t n = 0;
    for (const char* dir : {"media", "avatars", "stickers"})
      n += act::removeStaleParts(dataDir_ / dir, std::chrono::seconds(60));
    if (n) wa::log::info("removed " + std::to_string(n) + " partial files of downloads that never finished");
  }
  // What did not go out before: the outbox (oldest first), then the read
  // receipts owed.
  try {
    store_->pruneOutbox(serverNow());
  } catch (const std::exception& e) {
    wa::log::warn(std::string("outbox: ") + e.what());
  }
  wakeOutbox(true, true);
  try {
    for (const Store::OwedChat& o : store_->owedChats()) {
      if (!connected()) break;
      try {
        sendOwed(s, o.chat);
      } catch (const std::exception& e) {
        wa::log::warn(std::string("read receipts kept for later: ") + e.what());
      }
    }
  } catch (const std::exception& e) {
    wa::log::warn(std::string("read receipts: ") + e.what());
  }
  // The phone's favorite stickers: those of earlier sessions from the app
  // state's snapshots (once), then the files not here yet.
  try {
    if (store_->kvGet("stickers.synced") != "1") readFavoriteSnapshots(s);
  } catch (const std::exception& e) {
    wa::log::warn(std::string("favorite stickers: ") + e.what());
  }
  fetchStickers(true);
}

}  // namespace wacore
