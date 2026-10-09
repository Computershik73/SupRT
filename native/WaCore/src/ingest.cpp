#include "ingest.h"

#include <algorithm>

#include "binary/jid.h"
#include "logger.h"
#include "utils/media.h"

namespace wacore::ingest {

using wa::binary::isLidUser;
using wa::binary::isPnUser;
using wa::binary::jidNormalizedUser;

// ------------------------------------------------------------------ Canon

std::optional<std::pair<std::string, std::string>> lidPair(const std::string& lid, const std::string& pn) {
  if (lid.empty() || pn.empty()) return std::nullopt;
  std::string l = jidNormalizedUser(lid), p = jidNormalizedUser(pn);
  if (isPnUser(l) && isLidUser(p)) std::swap(l, p);
  if (!isLidUser(l) || !isPnUser(p)) return std::nullopt;
  return std::make_pair(l, p);
}

void Canon::learn(const std::string& lid, const std::string& pn) {
  if (auto p = lidPair(lid, pn)) known_[p->first] = p->second;
}

std::string Canon::jid(const std::string& jid, const std::string& alt) {
  if (jid.empty()) return jid;
  const std::string j = jidNormalizedUser(jid);
  if (!isLidUser(j)) return j;
  if (!alt.empty() && isPnUser(alt)) {
    const std::string pn = jidNormalizedUser(alt);
    known_[j] = pn;
    return pn;
  }
  auto it = known_.find(j);
  if (it != known_.end()) return it->second;
  if (lookup_) {
    if (std::optional<std::string> pn = lookup_(j)) {
      const std::string n = jidNormalizedUser(*pn);
      known_[j] = n;
      return n;
    }
  }
  return j;
}

// ------------------------------------------------------------------ rules

std::string chatIdOf(const wa::WAMessageKey& key, const Resolve& canon) {
  if (key.remoteJid.empty()) return {};
  // Someone's broadcast list: the message is theirs, in the chat with them
  // (getChatId). Ours to a list stay under the list, as in WhatsApp.
  if (wa::binary::isJidBroadcast(key.remoteJid) && !wa::binary::isJidStatusBroadcast(key.remoteJid) && !key.fromMe) {
    if (key.participant.empty()) return {};
    return canon(key.participant, key.participantAlt);
  }
  return canon(key.remoteJid, key.remoteJidAlt);
}

std::string authorOf(const wa::WAMessage& m, const std::string& chat, const Resolve& canon) {
  if (m.key.fromMe) return {};
  // Live messages carry the author in the key; history ones in
  // WebMessageInfo.participant (Sup ingest.cpp message()).
  if (!m.key.participant.empty()) return canon(m.key.participant, m.key.participantAlt);
  if (!m.info.participant().empty()) return canon(m.info.participant(), {});
  return chat;
}

bool countsUnread(const wa::WAMessage& m, const std::string& upsertType) {
  return !m.key.fromMe && !m.hasStub() && (upsertType == "notify" || upsertType == "append");
}

std::string reactorOf(const proto::MessageKey& k, const std::string& chat, const Resolve& canon) {
  if (k.fromme()) return {};
  std::string who = canon(!k.participant().empty() ? k.participant() : k.remotejid(), {});
  return who.empty() ? chat : who;
}

std::optional<Receipt> receiptOf(const std::string& chat, const std::string& id, const proto::UserReceipt& u,
                                 const Resolve& canon) {
  Receipt r;
  r.chat = chat;
  r.id = id;
  if (u.userjid().empty()) return std::nullopt;
  r.participant = canon(u.userjid(), {});
  if (u.has_playedtimestamp()) r.status = proto::WebMessageInfo_Status_PLAYED;
  else if (u.has_readtimestamp()) r.status = proto::WebMessageInfo_Status_READ;
  else if (u.has_receipttimestamp()) r.status = proto::WebMessageInfo_Status_DELIVERY_ACK;
  else return std::nullopt;
  r.ts = std::max(u.playedtimestamp(), std::max(u.readtimestamp(), u.receipttimestamp())) * 1000;
  if (r.participant.empty()) return std::nullopt;
  return r;
}

void embedded(const wa::WAMessage& m, const std::string& chat, const Resolve& canon, std::vector<Reaction>& reactions,
              std::vector<Receipt>& receipts) {
  for (const proto::Reaction& x : m.info.reactions())
    reactions.push_back({chat, m.key.id, reactorOf(x.key(), chat, canon), x.text(), x.sendertimestampms()});
  for (const proto::UserReceipt& u : m.info.userreceipt())
    if (auto r = receiptOf(chat, m.key.id, u, canon)) receipts.push_back(std::move(*r));
}

bool storeEmbedded(Store& store, const wa::WAMessage& m, const std::string& chat, const Resolve& canon,
                   const std::function<bool(const std::string&)>& isMe, bool replay) {
  std::vector<Reaction> reactions;
  std::vector<Receipt> receipts;
  embedded(m, chat, canon, reactions, receipts);
  bool any = false;
  for (const Reaction& r : reactions) {
    const bool changed = replay ? store.addReaction(r.chat, r.id, r.sender, r.emoji, r.ts)
                                : store.setReaction(r.chat, r.id, r.sender, r.emoji, r.ts);
    if (changed) any = true;
  }
  if (m.key.fromMe && wa::binary::isJidGroup(chat) && m.info.userreceipt_size() > 0) {
    // WhatsApp lists the people a group message went to: that many others
    // read it -> read (people who joined later never got it).
    std::set<std::string> listed;
    for (const proto::UserReceipt& u : m.info.userreceipt()) {
      if (u.userjid().empty()) continue;
      const std::string who = canon(u.userjid(), {});
      if (!who.empty() && !(isMe && isMe(who))) listed.insert(who);
    }
    if (!listed.empty()) store.setRecipients(chat, m.key.id, static_cast<int>(listed.size()) + 1);
  }
  for (const Receipt& r : receipts) {
    if (isMe && isMe(r.participant)) continue;  // our own device's copy is not a reader
    if (store.setReceipt(r.chat, r.id, r.participant, r.status, r.ts)) any = true;
  }
  return any;
}

std::vector<std::string> embeddedLids(const proto::WebMessageInfo& info) {
  std::set<std::string> out;
  auto add = [&](const std::string& jid) {
    if (jid.empty()) return;
    const std::string j = jidNormalizedUser(jid);
    if (isLidUser(j)) out.insert(j);
  };
  for (const proto::Reaction& x : info.reactions())
    if (!x.key().fromme()) add(!x.key().participant().empty() ? x.key().participant() : x.key().remotejid());
  for (const proto::UserReceipt& u : info.userreceipt()) add(u.userjid());
  return std::vector<std::string>(out.begin(), out.end());
}

ChatPatch liveChatPatch(const wa::Chat& c, bool unreadNulled, const Resolve& canon) {
  ChatPatch p;
  p.jid = canon(c.id(), c.pnjid());
  if (c.has_name() && !c.name().empty()) p.name = c.name();
  if (unreadNulled) {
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
  return p;
}

ChatPatch historyChatPatch(const wa::Chat& c, int64_t lastMessageRecvTs, const Resolve& canon) {
  ChatPatch p;
  p.jid = canon(c.id(), c.pnjid());
  if (!c.name().empty()) p.name = c.name();
  if (c.has_unreadcount()) {
    const int32_t n = static_cast<int32_t>(c.unreadcount());  // 0xFFFFFFFF = -1 = marked unread
    if (n < 0) p.markedUnread = true;
    else p.unread = n;
  }
  if (c.has_markedasunread() && c.markedasunread() && (!p.unread || *p.unread == 0)) p.markedUnread = true;
  if (c.has_archived()) p.archived = c.archived();
  if (c.has_pinned()) p.pinned = c.pinned() != 0;
  if (c.has_muteendtime()) p.mutedUntil = static_cast<int64_t>(c.muteendtime());
  if (c.has_ephemeralexpiration()) p.ephemeral = c.ephemeralexpiration();
  const int64_t ts = std::max(static_cast<int64_t>(c.conversationtimestamp()), lastMessageRecvTs);
  if (ts) p.ts = ts;
  return p;
}

ContactRecord contactOf(const wa::Contact& c, const Resolve& canon) {
  ContactRecord out;
  std::optional<std::string> lid;
  std::string jid;
  if (isLidUser(c.id)) {
    lid = jidNormalizedUser(c.id);
    jid = canon(c.id, c.phoneNumber.value_or(""));
  } else {
    jid = jidNormalizedUser(c.id);
    if (c.lid && !c.lid->empty()) lid = jidNormalizedUser(*c.lid);
  }
  if (lid && isPnUser(jid)) out.mapping = std::make_pair(*lid, jid);
  ContactPatch& p = out.patch;
  p.jid = jid;
  p.lid = lid;
  p.name = c.name;
  p.notify = c.notify;
  p.verified = c.verifiedName;
  p.status = c.status;
  out.avatarChanged = c.imgUrl && (*c.imgUrl == "changed" || *c.imgUrl == "removed");
  return out;
}

// ----------------------------------------------------------- re-uploads

namespace {

proto::Message_FutureProofMessage* mutableEnvelope(proto::Message& m) {
  if (m.has_ephemeralmessage()) return m.mutable_ephemeralmessage();
  if (m.has_viewoncemessage()) return m.mutable_viewoncemessage();
  if (m.has_viewoncemessagev2()) return m.mutable_viewoncemessagev2();
  if (m.has_viewoncemessagev2extension()) return m.mutable_viewoncemessagev2extension();
  if (m.has_documentwithcaptionmessage()) return m.mutable_documentwithcaptionmessage();
  if (m.has_editedmessage()) return m.mutable_editedmessage();
  if (m.has_lottiestickermessage()) return m.mutable_lottiestickermessage();
  if (m.has_groupmentionedmessage()) return m.mutable_groupmentionedmessage();
  if (m.has_botinvokemessage()) return m.mutable_botinvokemessage();
  if (m.has_associatedchildmessage()) return m.mutable_associatedchildmessage();
  return nullptr;
}

// The set field named `type` ("imageMessage") of `holder`, replaced by `fresh`.
bool replaceField(google::protobuf::Message& holder, const std::string& type, const google::protobuf::Message& fresh) {
  const google::protobuf::Descriptor* d = holder.GetDescriptor();
  const google::protobuf::Reflection* r = holder.GetReflection();
  for (int i = 0; i < d->field_count(); i++) {
    const google::protobuf::FieldDescriptor* f = d->field(i);
    if (f->cpp_type() != google::protobuf::FieldDescriptor::CPPTYPE_MESSAGE || f->is_repeated()) continue;
    if (std::string(f->json_name()) != type || !r->HasField(holder, f)) continue;
    google::protobuf::Message* target = r->MutableMessage(&holder, f);
    if (target->GetDescriptor() != fresh.GetDescriptor()) return false;
    target->CopyFrom(fresh);
    return true;
  }
  return false;
}

// A template / buttons / interactive message's header media.
bool replaceHeader(proto::Message& c, const std::string& type, const google::protobuf::Message& fresh) {
  if (c.has_templatemessage()) {
    auto* t = c.mutable_templatemessage();
    if (t->has_hydratedfourrowtemplate() && replaceField(*t->mutable_hydratedfourrowtemplate(), type, fresh)) return true;
    if (t->has_hydratedtemplate() && replaceField(*t->mutable_hydratedtemplate(), type, fresh)) return true;
    if (t->has_interactivemessagetemplate() &&
        replaceField(*t->mutable_interactivemessagetemplate()->mutable_header(), type, fresh))
      return true;
  }
  if (c.has_interactivemessage() && replaceField(*c.mutable_interactivemessage()->mutable_header(), type, fresh))
    return true;
  if (c.has_buttonsmessage() && replaceField(*c.mutable_buttonsmessage(), type, fresh)) return true;
  return false;
}

}  // namespace

bool replaceMedia(proto::Message& stored, const proto::Message& fresh) {
  const std::optional<wa::utils::MediaContent> media = wa::utils::getMediaContent(fresh);
  if (!media || !media->message) return false;
  proto::Message* c = &stored;
  for (int i = 0; c && i < 7; i++) {
    if (replaceField(*c, media->contentType, *media->message)) return true;
    if (replaceHeader(*c, media->contentType, *media->message)) return true;
    proto::Message_FutureProofMessage* inner = mutableEnvelope(*c);
    c = inner ? inner->mutable_message() : nullptr;
  }
  return false;
}

// ----------------------------------------------------------- LID misses

std::vector<std::string> LidMisses::toAsk(const std::vector<std::string>& stored) const {
  std::vector<std::string> out;
  for (const std::string& lid : stored)
    if (!misses_.count(lid)) out.push_back(lid);
  return out;
}

// ----------------------------------------------------------- the guard

bool WriteGuard::attempt(const char* what, const Task& task, bool& full) {
  full = false;
  try {
    task();
    return true;
  } catch (const StoreError& e) {
    if (e.full()) {
      full = true;
      failedAt_ = now();
      if (!full_) {
        full_ = true;
        wa::log::warn(std::string("store: the disk is full (") + what + "): events are kept to be written later");
        if (report_) report_("full");
      }
      return false;
    }
    if (e.corrupt() && !corrupt_) {
      corrupt_ = true;
      if (report_) report_("corrupt");
    }
    wa::log::warn(std::string(what) + ": not stored: " + e.what());
  } catch (const std::exception& e) {
    wa::log::warn(std::string(what) + ": " + e.what());
  } catch (...) {
    wa::log::warn(std::string(what) + ": unknown error");
  }
  return true;  // dropped: BaileysCPP goes on with the next event
}

bool WriteGuard::keep(const char* what, const std::function<Copy()>& later) {
  Copy c;
  if (later) c = later();
  if (!c.task) {
    // A history chunk (thousands of messages): never held in memory.
    wa::log::warn(std::string("store: the disk is full, ") + what + " not stored");
    return false;
  }
  if (c.bytes > limits_.eventBytes) {
    wa::log::warn(std::string("store: the disk is full, ") + what + " (" + std::to_string(c.bytes >> 10) +
                  " KB) too large to keep: not stored");
    return false;
  }
  while (!pending_.empty() && (pending_.size() >= limits_.events || bytes_ + c.bytes > limits_.bytes)) {
    wa::log::warn("store: the disk is still full, an event dropped: " + pending_.front().what);
    bytes_ -= pending_.front().bytes;
    pending_.pop_front();
  }
  bytes_ += c.bytes;
  pending_.push_back(Kept{what, std::move(c.task), c.bytes});
  // Tried again by the owner's timer, not only by the next event (which may
  // not come before the app is suspended).
  if (kept_) kept_();
  return true;
}

bool WriteGuard::drain() {
  while (!pending_.empty()) {
    bool full = false;
    if (!attempt(pending_.front().what.c_str(), pending_.front().task, full)) return false;
    bytes_ -= pending_.front().bytes;
    pending_.pop_front();
  }
  return true;
}

bool WriteGuard::probe() {
  if (!probe_) return false;
  try {
    probe_();
    return true;
  } catch (const StoreError& e) {
    if (e.full()) failedAt_ = now();
    else wa::log::debug(std::string("store: probe: ") + e.what());
  } catch (const std::exception& e) {
    wa::log::debug(std::string("store: probe: ") + e.what());
  }
  return false;
}

void WriteGuard::recovered() {
  if (!full_) return;
  full_ = false;
  wa::log::info("store: writing again");
  if (report_) report_("");
}

void WriteGuard::run(const char* what, const Task& task, const std::function<Copy()>& later) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  if (!pending_.empty() || full_) {
    // What waits goes first, in order; the disk is tried again only when
    // the retry time has come (it does not empty itself between two
    // receipts, and a history chunk is thousands of rows written in vain).
    if (now() - failedAt_ < limits_.retry || !drain()) {
      keep(what, later);
      return;
    }
  }
  bool full = false;
  if (!attempt(what, task, full)) {
    keep(what, later);
    return;
  }
  recovered();
}

bool WriteGuard::retry(bool force) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  if (pending_.empty() && !full_) return true;
  if (!force && now() - failedAt_ < limits_.retry) return false;
  if (!pending_.empty()) {
    if (!drain()) return false;
  } else if (!probe()) {
    // The disk was full (a history chunk dropped, a schema step at open)
    // and nothing is kept: no room yet, or nothing to try it with.
    return false;
  }
  recovered();
  return true;
}

bool WriteGuard::waiting() {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  return !pending_.empty() || full_;
}

void WriteGuard::setKept(std::function<void()> kept) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  kept_ = std::move(kept);
}

void WriteGuard::setProbe(Task probe) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  probe_ = std::move(probe);
}

size_t WriteGuard::pending() {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  return pending_.size();
}

size_t WriteGuard::pendingBytes() {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  return bytes_;
}

// Logout / wipe (Client::clearIngestState): what was kept belongs to the
// store that is gone. A new store: its corruption is reported anew; `full_`
// stays, so that the first write that works again still says so ("").
void WriteGuard::clear() {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  if (!pending_.empty()) wa::log::info("store: " + std::to_string(pending_.size()) + " kept events dropped with the account");
  pending_.clear();
  bytes_ = 0;
  failedAt_ = Clock::time_point{};
  corrupt_ = false;
}

void WriteGuard::note(const std::string& error) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  if (error == "full") full_ = true;
  else if (error == "corrupt") corrupt_ = true;
}

}  // namespace wacore::ingest
