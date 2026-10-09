// What the app asks the account to do: send, react, delete, edit, forward,
// read receipts, presence, chat changes, and account/contact queries.
#include "client.h"

#include <fstream>

namespace wacore {

namespace {

wa::Bytes readFileBytes(const std::string& path) {
  if (path.empty()) return {};
  std::ifstream in(pathFromUtf8(path), std::ios::binary);
  if (!in) return {};
  return wa::Bytes(std::istreambuf_iterator<char>(in), {});
}

}  // namespace

// ---------------------------------------------------------------- queries

std::string Client::me() {
  // Not paired, there is no account of ours: creds.me alone is what a
  // pairing-code request leaves (the number with the name "~").
  if (!registered()) return "null";
  std::optional<wa::auth::Me> me;
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    if (sock_) me = sock_->user();
  }
  if (!me) {
    std::lock_guard<std::mutex> lk(authMtx_);
    if (auth_) me = auth_->state().creds.me;
  }
  Json j;
  if (!me) return "null";
  const std::string jid = wa::binary::jidNormalizedUser(me->id);
  j.obj().kv("jid", jid).opt("lid", me->lid ? wa::binary::jidNormalizedUser(*me->lid) : std::string());
  j.opt("name", me->name.value_or(me->notify.value_or("")));
  j.kv("phone", "+" + jid.substr(0, jid.find('@'))).end();
  return j.take();
}

std::string Client::contact(const std::string& jid) { return store_->contactJson(jid); }

std::string Client::group(const std::string& jid) {
  auto cached = store_->groupJson(jid);
  if (cached && nowSeconds() - cached->second < 3600) return cached->first;
  try {
    auto s = socket();
    wa::GroupMetadata g = s->groupMetadata(jid);
    onGroups({g});
    return store_->groupJson(jid)->first;
  } catch (...) {
    if (cached) return cached->first;  // offline: the old copy is better than nothing
    throw;
  }
}

std::string Client::onWhatsApp(const std::vector<std::string>& phones) {
  auto s = socket();
  Json j;
  j.arr();
  for (const auto& r : s->onWhatsApp(phones)) j.obj().kv("jid", r.jid).kvb("exists", r.exists).end();
  j.end();
  return j.take();
}

// ---------------------------------------------------------------- sending

static void quoteIfAny(Client& c, Store& store, const std::string& chat, const std::string& quotedId,
                       wa::socket::SendMessageOptions& o) {
  if (quotedId.empty()) return;
  auto blob = store.messageProto(chat, quotedId);
  if (!blob) return;
  proto::WebMessageInfo info;
  if (info.ParseFromString(*blob)) o.quoted = wa::WAMessage::fromProto(info);
  (void)c;
}

std::string Client::sendText(const JsonIn& req) {
  auto s = socket();
  const std::string chat = req.str("chat");
  wa::utils::AnyMessageContent content;
  content.text = req.str("text");
  content.mentions = req.strings("mentions");
  wa::socket::SendMessageOptions o;
  quoteIfAny(*this, *store_, chat, req.str("quotedId"), o);
  const wa::WAMessage sent = s->sendMessage(chat, content, o);
  storeOwn(sent);
  return store_->messageJson(chatOf(sent.key), sent.key.id);
}

std::string Client::sendMedia(const JsonIn& req) {
  auto s = socket();
  const std::string chat = req.str("chat");
  const std::string kindName = req.str("kind");

  wa::utils::MediaMessageInput m;
  m.media = wa::utils::MediaInput::fromFile(pathToUtf8(pathFromUtf8(req.str("path"))));
  m.caption = req.str("caption");
  m.mimetype = req.str("mime");
  m.fileName = req.str("fileName");
  if (const wa::Bytes thumb = readFileBytes(req.str("thumbPath")); !thumb.empty()) m.jpegThumbnail = thumb;
  if (req.num("width")) m.width = static_cast<uint32_t>(req.num("width"));
  if (req.num("height")) m.height = static_cast<uint32_t>(req.num("height"));
  if (req.num("seconds")) m.seconds = static_cast<uint32_t>(req.num("seconds"));
  m.gifPlayback = req.boolean("gif");
  if (const std::string w = req.str("waveform"); !w.empty()) m.waveform = wa::base64Decode(w);

  wa::utils::AnyMessageContent content;
  if (kindName == "image") {
    content.image = m;
  } else if (kindName == "video" || kindName == "ptv") {
    m.ptv = kindName == "ptv";
    content.video = m;
  } else if (kindName == "audio" || kindName == "ptt") {
    m.ptt = kindName == "ptt";
    if (m.ptt && m.mimetype.empty()) m.mimetype = "audio/ogg; codecs=opus";
    content.audio = m;
  } else if (kindName == "sticker") {
    content.sticker = m;
  } else {
    if (m.fileName.empty()) m.fileName = pathToUtf8(pathFromUtf8(req.str("path")).filename());
    content.document = m;
  }
  wa::socket::SendMessageOptions o;
  quoteIfAny(*this, *store_, chat, req.str("quotedId"), o);
  const wa::WAMessage sent = s->sendMessage(chat, content, o);
  storeOwn(sent);
  // The file we sent is the media: no need to download it back.
  const std::string sentChat = chatOf(sent.key);
  store_->setMediaPath(sentChat, sent.key.id, req.str("path"));
  return store_->messageJson(sentChat, sent.key.id);
}

static wa::WAMessageKey keyFor(const JsonIn& req, const std::string& chat) {
  wa::WAMessageKey k;
  k.remoteJid = chat;
  k.id = req.str("id");
  k.fromMe = req.boolean("fromMe");
  if (!k.fromMe && chat.find("@g.us") != std::string::npos) k.participant = req.str("sender");
  return k;
}

void Client::sendReaction(const JsonIn& req) {
  auto s = socket();
  const std::string chat = req.str("chat");
  wa::utils::AnyMessageContent content;
  proto::Message_ReactionMessage react;
  *react.mutable_key() = keyFor(req, chat).toProto();
  react.set_text(req.str("emoji"));
  // The server's clock: the store keeps the newest reaction by this stamp,
  // and a device clock running ahead would hide a later change made on the
  // phone (Sup messenger.cpp).
  const int64_t ts = nowMs() + serverOffsetMs_.load();
  react.set_sendertimestampms(ts);
  content.react = react;
  s->sendMessage(chat, content);
  store_->setReaction(chat, req.str("id"), "", req.str("emoji"), ts);
  emitMessage(chat, req.str("id"), false, false);
}

void Client::deleteMessage(const JsonIn& req) {
  const std::string chat = req.str("chat");
  const std::string id = req.str("id");
  if (req.boolean("forEveryone")) {
    auto s = socket();
    wa::utils::AnyMessageContent content;
    content.deleteKey = keyFor(req, chat);
    s->sendMessage(chat, content);
    store_->markDeleted(chat, id);
    emitMessage(chat, id, false, false);
  } else {
    // "Delete for me": synced to our other devices through app state.
    try {
      auto s = socket();
      wa::utils::ChatModification mod;
      wa::utils::ChatModification::DeleteForMe d;
      d.key = keyFor(req, chat);
      d.timestamp = req.num("ts");
      mod.deleteForMe = d;
      s->chatModify(mod, chat);
    } catch (const std::exception& e) {
      wa::log::warn(std::string("delete for me not synced: ") + e.what());
    }
    store_->deleteMessage(chat, id);
    Json j;
    j.obj().kv("type", "message_delete").kv("chat", chat).kv("id", id).end();
    events_.push(j.take());
  }
  emitChat(chat);
}

void Client::editMessage(const JsonIn& req) {
  auto s = socket();
  const std::string chat = req.str("chat");
  wa::utils::AnyMessageContent content;
  content.text = req.str("text");
  wa::WAMessageKey k = keyFor(req, chat);
  k.fromMe = true;
  content.edit = k;
  s->sendMessage(chat, content);
  std::vector<std::string> replies;  // they quote the new text now
  store_->editMessage(chat, req.str("id"), kind::Text, req.str("text"), &replies);
  emitMessage(chat, req.str("id"), false, false);
  for (const std::string& r : replies) emitMessage(chat, r, false, false);
  emitChat(chat);
}

void Client::forwardMessages(const JsonIn& req) {
  auto s = socket();
  const std::string from = req.str("chat");
  const std::string to = req.str("to");
  for (const std::string& id : req.strings("ids")) {
    auto msg = loadMessage(from, id);
    if (!msg) continue;
    wa::utils::AnyMessageContent content;
    content.forward = *msg;
    storeOwn(s->sendMessage(to, content));
  }
}

void Client::markRead(const std::string& chat) {
  const int count = store_->unreadCount(chat);
  const std::vector<MessageRef> unread = store_->takeUnread(chat, 200);
  emitChat(chat);
  if (unread.empty()) {
    if (count == 0) return;
    // Unread by the count from history (or "marked unread" on the phone),
    // without messages of ours to send receipts for: mark the chat read
    // through app state, which the phone follows too.
    auto s = socket();
    wa::utils::ChatModification mod;
    mod.markRead = true;
    if (auto last = store_->lastMessage(chat)) {
      wa::utils::LastMessage lm;
      lm.key.remoteJid = chat;
      lm.key.id = last->id;
      lm.key.fromMe = last->fromMe;
      if (!last->fromMe && chat.find("@g.us") != std::string::npos) lm.key.participant = last->sender;
      lm.messageTimestamp = last->ts;
      mod.lastMessages.push_back(lm);
    }
    s->chatModify(mod, chat);
    return;
  }
  auto s = socket();
  std::vector<wa::WAMessageKey> keys;
  const bool group = chat.find("@g.us") != std::string::npos;
  for (const MessageRef& r : unread) {
    wa::WAMessageKey k;
    k.remoteJid = chat;
    k.id = r.id;
    k.fromMe = false;
    if (group) k.participant = r.sender;
    keys.push_back(std::move(k));
  }
  s->readMessages(keys);
}

void Client::sendPresence(const std::string& chat, const std::string& state) {
  socket()->sendPresenceUpdate(state, chat);
}

void Client::subscribePresence(const std::string& jid) { socket()->presenceSubscribe(jid); }

std::string Client::createGroup(const JsonIn& req) {
  const std::string subject = req.str("subject");
  if (subject.empty()) throw std::runtime_error("the group needs a name");
  const std::vector<std::string> people = req.strings("participants");
  if (people.empty()) throw std::runtime_error("the group needs someone besides you");
  const wa::GroupMetadata g = socket()->groupCreate(subject, people);
  // At the top of the list right away: a group without messages has no time.
  ChatPatch p;
  p.jid = g.id;
  p.name = subject;
  p.ts = serverNow();
  store_->upsertChat(p);
  onGroups({g});
  return store_->chatJson(g.id);
}

bool Client::fetchHistory(const std::string& chat) {
  // The phone needs the oldest message's key as WhatsApp addressed it (LID or
  // phone number): the stored WebMessageInfo has it.
  auto oldest = store_->oldestProto(chat);
  if (!oldest) return false;
  proto::WebMessageInfo info;
  if (!info.ParseFromString(oldest->first)) return false;
  const int64_t ts = info.messagetimestamp() ? static_cast<int64_t>(info.messagetimestamp()) : oldest->second;
  socket()->fetchMessageHistory(50, wa::WAMessageKey::fromProto(info.key()), ts * 1000);
  return true;
}

void Client::modifyChat(const JsonIn& req) {
  const std::string chat = req.str("chat");
  auto s = socket();
  wa::utils::ChatModification mod;
  if (auto last = store_->lastMessage(chat)) {
    wa::utils::LastMessage lm;
    lm.key.remoteJid = chat;
    lm.key.id = last->id;
    lm.key.fromMe = last->fromMe;
    if (!last->fromMe && chat.find("@g.us") != std::string::npos) lm.key.participant = last->sender;
    lm.messageTimestamp = last->ts;
    mod.lastMessages.push_back(lm);
  }
  ChatPatch p;
  p.jid = chat;
  if (req.has("archive")) {
    mod.archive = req.boolean("archive");
    p.archived = *mod.archive;
  } else if (req.has("pin")) {
    mod.pin = req.boolean("pin");
    p.pinned = *mod.pin;
  } else if (req.has("muteUntilMs")) {
    mod.mute = req.num("muteUntilMs");
    p.mutedUntil = *mod.mute;
  } else if (req.boolean("delete")) {
    mod.deleteChat = true;
  } else if (req.boolean("clear")) {
    mod.clear = true;
  } else if (req.has("markUnread")) {
    mod.markRead = !req.boolean("markUnread");
    // "Marked unread" (-1, no number): the next message makes it one, not two.
    if (req.boolean("markUnread")) p.markedUnread = true;
    else p.unread = 0;
  }
  s->chatModify(mod, chat);
  if (mod.deleteChat) {
    store_->deleteChat(chat);
    Json j;
    j.obj().kv("type", "chat_delete").kv("chat", chat).end();
    events_.push(j.take());
    return;
  }
  if (mod.clear) store_->clearChat(chat);
  store_->upsertChat(p);
  emitChat(chat);
}

}  // namespace wacore
