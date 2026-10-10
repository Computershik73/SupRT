// What the app asks the account to do: react, delete, edit, forward, read
// receipts, presence, chat changes, our profile, and account/contact
// queries. Sending (the outbox) is outbox.cpp's.
//
// An action on a stored message names it by the key it came with
// (act::storedKey: LID or phone number as WhatsApp addressed it, Sup's
// targetOf) and goes to that key's chat; the key made from the store's
// normalized ids is only the fallback (ours, not echoed yet).
#include "client.h"

#include "binary/node_utils.h"
#include "utils/group_metadata.h"
#include "utils/http.h"

namespace wacore {

namespace fs = std::filesystem;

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
  std::string name = me->name.value_or(me->notify.value_or(""));
  {
    // actions: the name we just set, while the creds still say what they
    // said then (Sup's ownName_: they lag behind the app-state patch). Any
    // other name there is newer than ours - the creds caught up (as
    // WhatsApp keeps it), or it was changed again elsewhere.
    std::lock_guard<std::mutex> lk(selfMtx_);
    if (!ownName_.empty()) {
      if (ownNameOf_ != jid || name != ownNameWas_) {
        ownName_.clear();
        ownNameWas_.clear();
        ownNameOf_.clear();
      } else {
        name = ownName_;
      }
    }
  }
  j.obj().kv("jid", jid).opt("lid", me->lid ? wa::binary::jidNormalizedUser(*me->lid) : std::string());
  j.opt("name", name);
  j.kv("phone", "+" + jid.substr(0, jid.find('@'))).end();
  return j.take();
}

std::string Client::contact(const std::string& jid) {
  std::string c = store_->contactJson(jid);
  // actions: the groups we share with the person (Sup queries::groupInfo).
  if (wa::binary::isJidGroup(jid) || c.size() < 2 || c.back() != '}') return c;
  const std::string groups = store_->commonGroupsJson(jid);
  if (groups == "[]") return c;
  c.pop_back();
  return c + ",\"groups\":" + groups + "}";
}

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

// ---------------------------------------------------------------- actions

static wa::WAMessageKey keyFor(const JsonIn& req, const std::string& chat) {
  wa::WAMessageKey k;
  k.remoteJid = chat;
  k.id = req.str("id");
  k.fromMe = req.boolean("fromMe");
  if (!k.fromMe && chat.find("@g.us") != std::string::npos) k.participant = req.str("sender");
  return k;
}

// The key a message was stored with ...; `fallback` from the app's ids. One
// from someone's broadcast list names the chat it is in (act::actionKey).
wa::WAMessageKey Client::keyOf(const std::string& chat, const std::string& id, const wa::WAMessageKey& fallback) {
  return act::actionKey(act::storedKey(store_->messageProto(chat, id), fallback), chat);
}

// A built key for the store's last message of a chat (fallback of keyOf).
static wa::WAMessageKey lastKey(const std::string& chat, const MessageRef& last) {
  wa::WAMessageKey k;
  k.remoteJid = chat;
  k.id = last.id;
  k.fromMe = last.fromMe;
  if (!last.fromMe && chat.find("@g.us") != std::string::npos) k.participant = last.sender;
  return k;
}

void Client::sendReaction(const JsonIn& req) {
  auto s = socket();
  const std::string chat = req.str("chat");
  const wa::WAMessageKey key = keyOf(chat, req.str("id"), keyFor(req, chat));
  wa::utils::AnyMessageContent content;
  proto::Message_ReactionMessage react;
  *react.mutable_key() = key.toProto();
  react.set_text(req.str("emoji"));
  // The server's clock: the store keeps the newest reaction by this stamp,
  // and a device clock running ahead would hide a later change made on the
  // phone (Sup messenger.cpp).
  const int64_t ts = nowMs() + serverOffsetMs_.load();
  react.set_sendertimestampms(ts);
  content.react = react;
  s->sendMessage(key.remoteJid.empty() ? chat : key.remoteJid, content);
  store_->setReaction(chat, req.str("id"), "", req.str("emoji"), ts);
  emitMessage(chat, req.str("id"), false, false);
}

void Client::deleteMessage(const JsonIn& req) {
  const std::string chat = req.str("chat");
  const std::string id = req.str("id");
  const bool forEveryone = req.boolean("forEveryone");
  // Ours, in the outbox and not gone out: nothing of it reached anyone -
  // whichever delete it is, it only goes here. Decided with no send of it
  // running (one that can still be stopped is: before it goes, or in its
  // upload; one that cannot - a text in its relay, a file whose upload is
  // done - is waited for, and is then a sent message: revoked, or deleted
  // for me on our devices too), under the lock its sender registers under:
  // none starts it meanwhile, and the entry goes with the row.
  {
    std::unique_lock<std::mutex> lk(transferMtx_);
    settleSend(lk, chat, id, true);
    if (const auto out = store_->outboxRow(chat, id); out && out->state != Store::OutboxSent) {
      if (!act::maybeSent(*out)) {
        const std::string path = store_->mediaPath(chat, id);
        store_->deleteMessage(chat, id);
        lk.unlock();
        removeCachedMedia(path);  // (the app's own file it was sending stays)
        Json j;
        j.obj().kv("type", "message_delete").kv("chat", chat).kv("id", id).end();
        events_.push(j.take());
        emitChat(chat);
        return;
      }
      // Its send was cut off once it was going out: it may have reached
      // them. Deleted as a sent one; for everyone only with the connection
      // the revoke needs (else nothing changes: it goes at the next open,
      // and is deleted then), and never sent again after it.
      if (forEveryone) {
        if (!connected()) throw std::runtime_error("not connected");
        store_->setOutboxState(chat, id, Store::OutboxSent);
      }
    }
  }
  const wa::WAMessageKey key = keyOf(chat, id, keyFor(req, chat));
  const std::string to = key.remoteJid.empty() ? chat : key.remoteJid;
  if (forEveryone) {
    auto s = socket();
    wa::utils::AnyMessageContent content;
    content.deleteKey = key;
    s->sendMessage(to, content);
    store_->markDeleted(chat, id);
    emitMessage(chat, id, false, false);
  } else {
    // "Delete for me": synced to our other devices through app state - and
    // the media with it (Sup: deleteMedia = true, as WhatsApp's own).
    try {
      auto s = socket();
      wa::utils::ChatModification mod;
      wa::utils::ChatModification::DeleteForMe d;
      d.key = key;
      d.timestamp = req.num("ts");
      d.deleteMedia = true;
      mod.deleteForMe = d;
      s->chatModify(mod, to);
    } catch (const std::exception& e) {
      wa::log::warn(std::string("delete for me not synced: ") + e.what());
    }
    // The file downloaded for it goes too (not the app's own: a file it sent).
    const std::string path = store_->mediaPath(chat, id);
    store_->deleteMessage(chat, id);
    removeCachedMedia(path);
    Json j;
    j.obj().kv("type", "message_delete").kv("chat", chat).kv("id", id).end();
    events_.push(j.take());
  }
  emitChat(chat);
}

void Client::editMessage(const JsonIn& req) {
  const std::string chat = req.str("chat");
  const std::string id = req.str("id");
  const std::string text = req.str("text");
  std::vector<std::string> replies;  // they quote the new text now
  auto told = [&] {
    emitMessage(chat, id, false, false);
    for (const std::string& r : replies) emitMessage(chat, r, false, false);
    emitChat(chat);
  };
  // Ours and not gone out (queued, failed): nobody has it to edit - what
  // goes out (by itself, or by wa_resend) is the new text: its outbox entry
  // is rewritten, and no edit is sent (Sup resends the row's text). Decided
  // as a delete is (settleSend): a text being sent is waited for (then it
  // is a sent one); a file still uploading cannot take a new caption now.
  // One whose send was cut off as it went out may have reached them: both -
  // the entry rewritten, and the edit for those who have it.
  bool maybe = false;
  {
    std::unique_lock<std::mutex> lk(transferMtx_);
    if (const auto it = transfers_.find(transferKey(chat, id));
        it != transfers_.end() && it->second->send && it->second->upload && !it->second->committed.load())
      throw std::runtime_error("the file is still being sent: edit it once it has gone out");
    settleSend(lk, chat, id, false);
    if (const auto out = store_->outboxRow(chat, id); out && out->state != Store::OutboxSent) {
      maybe = act::maybeSent(*out);
      if (maybe && !connected()) throw std::runtime_error("not connected");
      store_->reviseOutbox(chat, id, act::revisedRequest(out->kind, out->request, text));
      // The row says what goes out (the edit below may still fail).
      store_->editMessage(chat, id, kind::Text, text, &replies, /*markEdited=*/false);
      if (!maybe) {
        lk.unlock();
        told();
        return;
      }
    }
  }
  replies.clear();
  auto s = socket();
  wa::utils::AnyMessageContent content;
  content.text = text;
  wa::WAMessageKey fallback = keyFor(req, chat);
  fallback.fromMe = true;
  wa::WAMessageKey k = keyOf(chat, id, fallback);
  k.fromMe = true;
  content.edit = k;
  s->sendMessage(k.remoteJid.empty() ? chat : k.remoteJid, content);
  store_->editMessage(chat, id, kind::Text, text, &replies);
  told();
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
    // The server's clock, as every send of ours (Sup sendNow): stored first
    // by the echo or by storeOwn, the time is the same.
    wa::socket::SendMessageOptions o;
    o.timestampSec = serverNow();
    storeOwn(s->sendMessage(to, content, o));
  }
}

// Read here at once; the receipts go now when connected, and are owed
// otherwise (or when they could not go): sent at the next open, or with the
// next read of the chat (Sup Messenger::markRead: read_ts advances only
// once readMessages worked). They go with the keys the messages came with -
// LID or phone number as the sender addressed them.
void Client::markRead(const std::string& chat) {
  store_->clearUnread(chat);
  emitChat(chat);
  std::shared_ptr<Socket> s;
  {
    std::lock_guard<std::mutex> lk(sockMtx_);
    if (sock_ && open_) s = sock_;
  }
  if (!s) return;
  try {
    sendOwed(*s, chat);
  } catch (const std::exception& e) {
    wa::log::warn(std::string("read receipts kept for later: ") + e.what());
  }
}

void Client::sendOwed(Socket& s, const std::string& chat) {
  bool appState = false;
  for (const Store::OwedChat& o : store_->owedChats())
    if (o.chat == chat) appState = o.appState;
  const std::vector<Store::Owed> owed = store_->owedReceipts(chat, 200);
  if (!owed.empty()) {
    const bool group = wa::binary::isJidGroup(chat);
    std::vector<wa::WAMessageKey> keys;
    std::vector<std::string> ids;
    for (const Store::Owed& o : owed) {
      wa::WAMessageKey fallback;
      fallback.remoteJid = chat;
      fallback.id = o.id;
      if (group) fallback.participant = o.sender;
      wa::WAMessageKey k = act::storedKey(o.proto, fallback);
      k.fromMe = false;
      keys.push_back(std::move(k));
      ids.push_back(o.id);
    }
    s.readMessages(keys);
    store_->receiptsSent(chat, ids);
  }
  // Unread by the count from history with no message here, or "marked
  // unread" on the phone: the chat is read through app state, which the
  // phone follows too - up to the chat's last message now. Owed since a read
  // made offline, it waits while the chat has something unread again (new
  // messages came, or the phone marked it unread since): those were never
  // seen, and the read - with its echo, which BaileysCPP applies here too -
  // would take them as read on the phone and here. It goes with the next
  // read of the chat.
  if (appState && store_->unreadCount(chat) != 0) {
    wa::log::info("the chat's read through app state waits: something came unread since it was read");
    appState = false;
  }
  if (appState) {
    wa::utils::ChatModification mod;
    mod.markRead = true;
    if (auto last = store_->lastMessage(chat)) {
      wa::utils::LastMessage lm;
      lm.key = keyOf(chat, last->id, lastKey(chat, *last));
      lm.messageTimestamp = last->ts;
      mod.lastMessages.push_back(lm);
    }
    s.chatModify(mod, chat);
    store_->appStateReadSent(chat);
  }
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
    lm.key = keyOf(chat, last->id, lastKey(chat, *last));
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
    removeChatMedia(chat);  // actions: the chat's downloads go with it
    Json j;
    j.obj().kv("type", "chat_delete").kv("chat", chat).end();
    events_.push(j.take());
    return;
  }
  if (mod.clear) {
    store_->clearChat(chat);
    removeChatMedia(chat);
  }
  store_->upsertChat(p);
  emitChat(chat);
}

// ============================================================ actions

// A person's about (fetchStatus: WhatsApp's status text and when it was
// set), or a group's description and creation (Sup Messenger::fetchProfile).
// The queries are fetchStatus's and groupMetadata's, with a short timeout:
// they run on an avatar worker (WaClient's AvatarLane, two of them), and an
// unanswered one held it for BaileysCPP's 60 s default - as the picture's
// address did (profilePicture).
std::string Client::about(const std::string& jid) {
  auto s = socket();
  const std::chrono::milliseconds wait(options_.avatarQueryMs);
  std::string text;
  int64_t setAt = 0;
  if (wa::binary::isJidGroup(jid)) {
    const wa::GroupMetadata g = wa::utils::extractGroupMetadata(
        s->query(wa::binary::node("iq", {{"type", "get"}, {"xmlns", "w:g2"}, {"to", jid}},
                                  std::vector<wa::binary::BinaryNode>{
                                      wa::binary::node("query", {{"request", "interactive"}})}),
                 wait));
    text = g.desc.value_or("");
    setAt = g.creation.value_or(0);
  } else {
    wa::socket::USyncQuery q;
    q.withStatusProtocol();
    q.withUser(wa::socket::USyncUser().withId(jid));
    const std::optional<wa::socket::USyncQueryResult> res = q.parseResult(s->query(q.toNode(s->generateMessageTag()), wait));
    const std::vector<wa::socket::USyncResultItem> r = res ? res->list : std::vector<wa::socket::USyncResultItem>{};
    if (!r.empty() && r[0].status) {
      // "" when hidden by the person's privacy settings.
      text = r[0].status->status.value_or("");
      setAt = r[0].status->setAt;
      ContactPatch c;
      c.jid = normalize(jid);
      c.status = text;  // the contact card shows it next time without asking
      store_->upsertContact(c);
    }
  }
  Json j;
  j.obj().kv("about", text).kv("setAt", setAt).end();
  return j.take();
}

// Our own profile (Sup Messenger::updateProfile): the name (an app-state
// push-name patch), the about, the picture (centre-cropped to 640x640 by
// BaileysCPP) or none. The app hears of it as for anyone: "me" with the new
// name, "avatar" for our picture.
void Client::updateProfile(const JsonIn& req) {
  auto s = socket();
  const std::optional<wa::auth::Me> me = s->user();
  if (!me) throw std::runtime_error("not logged in");
  const std::string jid = wa::binary::jidNormalizedUser(me->id);
  auto pictureChanged = [&] {
    std::error_code ec;
    for (const char* suffix : {".jpg", "_full.jpg", ".none"}) fs::remove(fileIn(dataDir_ / "avatars", safeFileName(jid) + suffix), ec);
    Json j;
    j.obj().kv("type", "avatar").kv("jid", jid).end();
    events_.push(j.take());
  };
  if (req.has("name")) {
    const std::string name = req.str("name");
    if (name.empty()) throw std::runtime_error("the name cannot be empty");
    s->updateProfileName(name);
    {
      std::lock_guard<std::mutex> lk(selfMtx_);
      ownName_ = name;
      ownNameWas_ = me->name.value_or(me->notify.value_or(""));  // what the creds say until they catch up
      ownNameOf_ = jid;
    }
    events_.push(std::string(R"({"type":"me","me":)") + this->me() + "}");
  } else if (req.has("about")) {
    const std::string text = req.str("about");
    s->updateProfileStatus(text);
    ContactPatch c;
    c.jid = jid;
    c.status = text;
    store_->upsertContact(c);
  } else if (req.has("photo")) {
    const std::string path = pathToUtf8(pathFromUtf8(req.str("photo")));
    std::error_code ec;
    if (!fs::is_regular_file(pathFromUtf8(path), ec)) throw std::runtime_error("cannot read the picture");
    s->updateProfilePicture(jid, wa::utils::MediaInput::fromFile(path));
    pictureChanged();
  } else if (req.boolean("removePhoto")) {
    s->removeProfilePicture(jid);
    pictureChanged();
  } else {
    throw std::runtime_error("nothing to change: name, about, photo or removePhoto");
  }
}

void Client::forgetOwnName() {
  std::lock_guard<std::mutex> lk(selfMtx_);
  ownName_.clear();
  ownNameWas_.clear();
  ownNameOf_.clear();
}

std::string Client::stickers(int limit) { return store_->stickersJson(limit); }

}  // namespace wacore
