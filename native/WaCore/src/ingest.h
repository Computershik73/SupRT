// BaileysCPP events -> what the store keeps: the rules of Client's event
// handlers as pure functions, so they are tested without a socket (Sup's
// ingest.cpp, which these follow, is pure for the same reason).
//
// JIDs go through a resolver: Client's normalize() (the key's alt JID, the
// LID mappings learned, BaileysCPP's LID store); tests and the store's own
// repairs use Canon, which knows only what it was told.
#pragma once

#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "store.h"
#include "types/contact.h"
#include "types/events.h"

namespace wacore::ingest {

// jid, alt -> the key the store uses (no device; a LID as its phone number
// when known).
using Resolve = std::function<std::string(const std::string& jid, const std::string& alt)>;

// A LID and the phone number it stands for, both without a device, when the
// two JIDs are one of each (BaileysCPP passes some pairs the other way round:
// lid_mapping.cpp storeLIDPNMappings takes them so); nullopt for anything
// else (two numbers, two LIDs, a group, empty), which is no mapping.
std::optional<std::pair<std::string, std::string>> lidPair(const std::string& lid, const std::string& pn);

// A resolver of its own (Sup's Canon): mappings learned, then `lookup`.
class Canon {
 public:
  using Lookup = std::function<std::optional<std::string>(const std::string& lid)>;
  explicit Canon(Lookup lookup = {}) : lookup_(std::move(lookup)) {}
  void learn(const std::string& lid, const std::string& pn);
  std::string jid(const std::string& jid, const std::string& alt = {});
  Resolve resolver() {
    return [this](const std::string& j, const std::string& a) { return jid(j, a); };
  }

 private:
  Lookup lookup_;
  std::map<std::string, std::string> known_;
};

// The chat a message key belongs to (wa::utils::getChatId): a message
// someone sent to their broadcast list goes to the chat with that person;
// "" when the key names none.
std::string chatIdOf(const wa::WAMessageKey& key, const Resolve& canon);

// The author of a message: "" for ours; the key's participant (live), else
// WebMessageInfo.participant (history puts a group author only there), else
// the chat.
std::string authorOf(const wa::WAMessage& m, const std::string& chat, const Resolve& canon);

// Whether a new message counts as unread: an incoming one that is not a
// service line, live ("notify") or from the server's offline queue
// ("append": BaileysCPP's shouldIncrementChatUnread). Our echoes, stubs and
// history do not.
bool countsUnread(const wa::WAMessage& m, const std::string& upsertType);

// Who reacted: "" for us, the participant in a group, the other side of a
// 1:1 chat.
std::string reactorOf(const proto::MessageKey& k, const std::string& chat, const Resolve& canon);

struct Reaction {
  std::string chat, id, sender, emoji;
  int64_t ts = 0;  // senderTimestampMs
};
struct Receipt {
  std::string chat, id, participant;
  int status = 0;  // 3 delivered, 4 read, 5 played
  int64_t ts = 0;  // ms
};
// A participant's receipt: the highest state with its time; nullopt for
// nothing usable.
std::optional<Receipt> receiptOf(const std::string& chat, const std::string& id, const proto::UserReceipt& u,
                                 const Resolve& canon);
// The reactions and receipts WhatsApp keeps inside a history message.
void embedded(const wa::WAMessage& m, const std::string& chat, const Resolve& canon, std::vector<Reaction>& reactions,
              std::vector<Receipt>& receipts);
// ... written to the store (Client::storeEmbedded, and the store's backfill
// of messages stored before cores did so: `replay`). Our own receipts are not
// a reader's. For a group message of ours, the people its receipts list (and
// we) are the group it went to, unless that is known already
// (Store::setRecipients). A replayed snapshot only adds reactions where the
// message has none from that sender (Store::addReaction: one changed or
// taken back since stays so); receipts only ever rise. True when the message
// changed.
bool storeEmbedded(Store& store, const wa::WAMessage& m, const std::string& chat, const Resolve& canon,
                   const std::function<bool(const std::string& jid)>& isMe, bool replay = false);
// The LIDs (without a device) a stored message's snapshot names: who reacted,
// whose receipts it lists - what the backfill's replay has to know the
// numbers of first.
std::vector<std::string> embeddedLids(const proto::WebMessageInfo& info);

// chats.update / chats.upsert: changed fields only. A count above zero is
// Baileys' increment (+1 per message): the store counts new messages
// itself; 0 is read, -1 (0xFFFFFFFF) "marked unread".
ChatPatch liveChatPatch(const wa::Chat& c, bool unreadNulled, const Resolve& canon);
// A history chunk's chat: the counts are absolute, and only the fields the
// Conversation carries change (a chunk without them unarchives nothing).
ChatPatch historyChatPatch(const wa::Chat& c, int64_t lastMessageRecvTs, const Resolve& canon);

struct ContactRecord {
  ContactPatch patch;
  // A LID and its phone number, when the contact gives both.
  std::optional<std::pair<std::string, std::string>> mapping;
  bool avatarChanged = false;
};
// A contact under its phone-number JID when known, its LID kept (also when
// the contact's id itself is the LID).
ContactRecord contactOf(const wa::Contact& c, const Resolve& canon);

// A media re-upload: the new media (new directPath, mediaKey...) into the
// stored message, in its place inside the envelope (ephemeral, view once,
// lottie sticker, a template's header) - the envelope and the outer
// messageContextInfo stay. False when `fresh` has no media for it.
bool replaceMedia(proto::Message& stored, const proto::Message& fresh);

// LIDs the key store had no phone number for (Client::resolveLids): not
// asked again at every open, only once a mapping for them has come.
class LidMisses {
 public:
  // Those of `stored` worth asking for.
  std::vector<std::string> toAsk(const std::vector<std::string>& stored) const;
  void missed(const std::string& lid) { misses_.insert(lid); }
  // A mapping came: asked again (and merged by then anyway).
  void mapped(const std::string& lid) { misses_.erase(lid); }
  void clear() { misses_.clear(); }
  size_t size() const { return misses_.size(); }

 private:
  std::set<std::string> misses_;
};

// Store writes inside BaileysCPP's event listeners must not throw into it
// (the rest of the event flush would be lost): an error is caught here. A
// full disk keeps a copy of the event to be written later, in order (Sup's
// writer keeps its queue), and is reported once ("full"), as is the
// recovery (""); a corrupt store is reported ("corrupt"); anything else is
// logged and that event dropped.
//
// What is kept is bounded by its size as well as its count (a phone has
// little memory, and a full disk often comes during a history sync): an
// event too large to keep, or with no copy (a history chunk), is reported
// in the log and dropped. While the disk is full (events wait, or one was
// dropped), it is tried again only when `Limits::retry` has passed since the
// last failure (or by retry(), on the client's timer): a new event meanwhile
// goes behind the others untried. The timer runs while waiting() says so:
// whenever an event is kept (setKept's callback arms it), and while the disk
// is full with nothing kept, when retry() tries the probe (setProbe: a small
// write) to see whether there is room again.
class WriteGuard {
 public:
  using Task = std::function<void()>;
  using Report = std::function<void(const std::string& error)>;
  using Clock = std::chrono::steady_clock;
  // A copy of an event to write later, and about how much memory it holds.
  struct Copy {
    Task task;
    size_t bytes = 0;
  };
  struct Limits {
    size_t events = 64;
    size_t bytes = 2u << 20;          // all copies together, about
    size_t eventBytes = 512u << 10;   // one copy larger than this is not kept
    std::chrono::milliseconds retry{10000};
  };
  explicit WriteGuard(Report report, Limits limits = {}, std::function<Clock::time_point()> now = {})
      : report_(std::move(report)), limits_(limits), now_(std::move(now)) {}

  // Runs `task`; when the disk is full, `later()` makes the copy kept for a
  // retry (only made when it is needed). Without `later` the event is not kept.
  void run(const char* what, const Task& task, const std::function<Copy()>& later);
  // Writes what is kept, oldest first, when the retry time has come (or
  // `force`); with nothing kept while the disk is full, tries the probe.
  // False while events still wait or the disk is still full.
  bool retry(bool force = false);
  // Something to retry: events kept, or a full disk not seen to recover.
  bool waiting();
  // Called (inside the guard) whenever an event is kept: the owner's timer.
  void setKept(std::function<void()> kept);
  // A small write that throws as a store write does: whether there is room
  // again, while the disk is full and no event is kept to try.
  void setProbe(Task probe);
  size_t pending();
  size_t pendingBytes();
  // Logout / wipe: what was kept belongs to the store that is gone.
  void clear();
  // The store reported this itself (a schema step at open): not again, and
  // the first write that works after "full" reports "".
  void note(const std::string& error);
  std::chrono::milliseconds retryEvery() const { return limits_.retry; }


 private:
  struct Kept {
    std::string what;
    Task task;
    size_t bytes = 0;
  };
  bool attempt(const char* what, const Task& task, bool& full);
  bool keep(const char* what, const std::function<Copy()>& later);  // true: kept
  bool drain();  // false: the disk is still full
  bool probe();  // false: no room yet (or no probe)
  void recovered();
  Clock::time_point now() const { return now_ ? now_() : Clock::now(); }

  std::recursive_mutex mtx_;
  Report report_;
  Limits limits_;
  std::function<Clock::time_point()> now_;
  std::function<void()> kept_;
  Task probe_;
  std::deque<Kept> pending_;
  size_t bytes_ = 0;
  Clock::time_point failedAt_{};
  bool full_ = false;
  bool corrupt_ = false;
};

}  // namespace wacore::ingest
