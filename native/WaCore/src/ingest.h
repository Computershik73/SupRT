// BaileysCPP events -> what the store keeps: the rules of Client's event
// handlers as pure functions, so they are tested without a socket (Sup's
// ingest.cpp, which these follow, is pure for the same reason).
//
// JIDs go through a resolver: Client's normalize() (the key's alt JID, the
// LID mappings learned, BaileysCPP's LID store); tests and the store's own
// repairs use Canon, which knows only what it was told.
#pragma once

#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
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

// Store writes inside BaileysCPP's event listeners must not throw into it
// (the rest of the event flush would be lost): an error is caught here. A
// full disk keeps the event to be written again before the next one (Sup's
// writer keeps its queue), and is reported once ("full"), as is the
// recovery (""); a corrupt store is reported ("corrupt"); anything else is
// logged and that event dropped.
class WriteGuard {
 public:
  using Task = std::function<void()>;
  using Report = std::function<void(const std::string& error)>;
  explicit WriteGuard(Report report, size_t keep = 64) : report_(std::move(report)), keep_(keep) {}

  // Runs `now`; when the disk is full, `later()` makes the task kept for a
  // retry (a copy of the event: only made when it is needed).
  void run(const char* what, const Task& now, const std::function<Task()>& later);
  size_t pending();

  // ---- session: the account is wiped (logout, 401/403/411/419) - what is
  // kept is the old account's, never to be written into the next one's store.
  void clear();

 private:
  bool attempt(const char* what, const Task& task, bool& full);

  std::recursive_mutex mtx_;
  Report report_;
  size_t keep_;
  std::deque<std::pair<std::string, Task>> pending_;
  bool full_ = false;
  bool corrupt_ = false;
};

}  // namespace wacore::ingest
