// The message store: what the app shows, kept in SQLite (store.db).
//
// BaileysCPP, like Baileys, keeps no chats or messages of its own: it hands
// them over as events (history sync, upserts, updates). This is where they
// land, and where the app's chat list and chat pages are read from.
//
// The schema is versioned (PRAGMA user_version): append-only steps, each one
// transaction, migrate a store of any earlier version in place - the stores
// on phones hold history that only a new pairing could bring back. Work that
// reads the stored WebMessageInfo of every message again (the full-text
// index of old messages, group authors, albums, templates) is not done while
// the store opens: backfillChunk() does it a chunk at a time, on a thread of
// the store's own once Client starts it.
//
// Writes go through one connection under one (recursive) mutex, each method
// in a transaction of its own or inside the caller's Batch. With WAL the
// app's reads use a second, read-only connection: a history chunk being
// written does not hold up the chat list or getMessage (Sup: a read
// connection per use).
#pragma once

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "message_view.h"

struct sqlite3;

namespace wacore {

class Stmt;

// A failed SQLite call, with its result code: SQLITE_FULL (13) is a full
// disk, SQLITE_CORRUPT (11) / SQLITE_NOTADB (26) a store that cannot be read.
class StoreError : public std::runtime_error {
 public:
  StoreError(int code, const std::string& what) : std::runtime_error(what), code(code) {}
  bool full() const { return (code & 0xff) == 13; }
  bool corrupt() const { return (code & 0xff) == 11 || (code & 0xff) == 26; }
  int code;
};

// Case folding for search: ASCII, Latin-1 and Cyrillic letters lowered, and
// ё / Ё read as е (what SQLite's LIKE does for ASCII only). The SQL function
// wa_fold(text) is the same thing.
std::string foldText(std::string_view text);

struct ChatPatch {
  std::string jid;
  std::optional<std::string> name;
  std::optional<int> unread;        // absolute
  bool markedUnread = false;        // "mark as unread": stored as -1 until a real count comes
  std::optional<bool> archived;
  std::optional<bool> pinned;
  std::optional<int64_t> mutedUntil;  // ms
  std::optional<int64_t> ephemeral;   // seconds
  std::optional<int64_t> ts;          // conversationTimestamp (seconds)
  std::optional<bool> readOnly;
};

struct ContactPatch {
  std::string jid;
  std::optional<std::string> lid, phone, name, notify, verified, status;
};

struct MessageRef {
  std::string id;
  std::string sender;  // participant in groups
  bool fromMe = false;
  int64_t ts = 0;
};

class Store {
 public:
  // The schema this build writes (PRAGMA user_version).
  static constexpr int kSchemaVersion = 4;

  explicit Store(const std::filesystem::path& file);
  ~Store();
  Store(const Store&) = delete;
  Store& operator=(const Store&) = delete;

  // One transaction for many writes (a history chunk, one live event).
  // Nested batches are savepoints. commit() says when the transaction could
  // not be committed (StoreError: a full disk); without it the destructor
  // commits, or rolls back when an exception is leaving the scope.
  class Batch {
   public:
    explicit Batch(Store& s);
    ~Batch();
    Batch(const Batch&) = delete;
    Batch& operator=(const Batch&) = delete;
    void commit();

   private:
    void finish(bool commit);
    Store& s_;
    int depth_ = 0;
    int uncaught_ = 0;
    bool done_ = false;
  };

  struct Put {
    bool stored = false;  // false: deleted "for me" earlier, not stored again
    bool isNew = false;
  };
  // Returns true when the row is new.
  bool upsertMessage(const MessageRow& row, bool unread);
  Put putMessage(const MessageRow& row, bool unread);
  // Status only rises. True when the stored message changed.
  bool updateStatus(const std::string& chat, const std::string& id, int status);
  // The server took our message (an ack without error): at least "on the
  // server". Looked up by id alone when the chat does not match (an ack names
  // the chat as WhatsApp addressed it). Returns the chat when it changed.
  std::optional<std::string> ackOwn(const std::string& chat, const std::string& id);
  // The server refused our message (a nack, e.g. 463): status 0 and the
  // error code, unless it got further already. Returns the chat when it changed.
  std::optional<std::string> failOwn(const std::string& chat, const std::string& id, const std::string& error);
  void markDeleted(const std::string& chat, const std::string& id);
  // False when there is no such message to edit (unknown, revoked). The
  // replies quoting it get its new text: their ids go to `replies`.
  bool editMessage(const std::string& chat, const std::string& id, const std::string& kind, const std::string& text,
                   std::vector<std::string>* replies = nullptr);
  // The newest by senderTimestampMs wins; an empty emoji takes the sender's
  // reaction back (unless a newer one is stored). Only for messages we have.
  // True when the message's reactions changed.
  bool setReaction(const std::string& chat, const std::string& id, const std::string& sender,
                   const std::string& emoji, int64_t tsMs = 0);
  // A participant's receipt (3 delivered, 4 read, 5 played), raised only.
  // Our message's status follows: any receipt means the server has it; in a
  // group the lowest state every member reached. True when something changed.
  bool setReceipt(const std::string& chat, const std::string& id, const std::string& participant, int status,
                  int64_t tsMs);
  // "Delete for me": the row goes, and a re-delivered copy stays gone.
  void deleteMessage(const std::string& chat, const std::string& id);
  void clearChat(const std::string& chat);
  void setMediaPath(const std::string& chat, const std::string& id, const std::string& path);
  std::string mediaPath(const std::string& chat, const std::string& id);
  std::optional<std::string> messageProto(const std::string& chat, const std::string& id);
  // Looks the message up by id alone (retry receipts carry no chat we can trust).
  std::optional<std::string> messageProtoById(const std::string& id);
  // The chat's oldest message that still has its WebMessageInfo, and its time.
  std::optional<std::pair<std::string, int64_t>> oldestProto(const std::string& chat);
  std::optional<MessageRef> lastMessage(const std::string& chat);

  void upsertChat(const ChatPatch& patch);
  void deleteChat(const std::string& jid);
  bool chatExists(const std::string& jid);
  // Unread incoming messages of a chat (newest first), then clears the count.
  std::vector<MessageRef> takeUnread(const std::string& chat, int limit);
  int unreadCount(const std::string& chat);

  // True when what names the contact (name, WhatsApp name, business name)
  // changed: its chat's title may have.
  bool upsertContact(const ContactPatch& patch);
  // A WhatsApp name from history: set only where none is known (an old
  // message's name does not replace a newer one).
  bool fillNotify(const std::string& jid, const std::string& notify);
  std::string displayName(const std::string& jid);

  // One key per person: what was stored under the LID (its chat, the
  // contact, group authors, quotes, reactions, receipts) goes to the phone
  // number once the mapping is known (Sup records.cpp mergeLid).
  struct Merge {
    bool chatMerged = false;           // there was a chat under the LID: gone now
    std::vector<std::string> touched;  // chats whose rows named the LID
  };
  Merge mergeLid(const std::string& lid, const std::string& pn);
  // LIDs the store still keys something by (contacts, chats, authors, quotes).
  std::vector<std::string> lidJids();

  void setGroup(const std::string& jid, const std::string& subject, const std::string& json);
  std::optional<std::pair<std::string, int64_t>> groupJson(const std::string& jid);  // json, fetched at

  std::string kvGet(const std::string& key);
  void kvSet(const std::string& key, const std::string& value);

  // JSON for the app.
  std::string chatsJson(bool archived, int offset, int limit, const std::string& search);
  std::string chatJson(const std::string& jid);
  std::string messagesJson(const std::string& chat, int64_t beforeTs, const std::string& beforeId, int limit);
  // Messages newer than (afterTs, afterId), the `limit` closest to it; newest first.
  std::string messagesAfterJson(const std::string& chat, int64_t afterTs, const std::string& afterId, int limit);
  // A window around a message (a search hit): `after` newer ones, the
  // message, `before` older ones; newest first. [] when it is not stored.
  std::string messagesAroundJson(const std::string& chat, const std::string& id, int before, int after);
  std::string messageJson(const std::string& chat, const std::string& id);
  std::string contactJson(const std::string& jid);
  // People with a phone number: those the phone's address book names first,
  // then everyone else we know a WhatsApp name of.
  std::string contactsJson(const std::string& search);
  // Full-text search over message text: each word a prefix, case and ё/е
  // folded; `chat` empty = every chat. Newest first.
  std::string searchMessagesJson(const std::string& query, const std::string& chat, int limit, int64_t beforeTs,
                                 const std::string& beforeId);
  // A chat's photos and videos ("media"), "photos", "videos", "files",
  // "audio" or "links", newest first; revoked ones left out.
  std::string chatMediaJson(const std::string& chat, const std::string& kind, int64_t beforeTs,
                            const std::string& beforeId, int limit);
  // Who got / read a message: [{"jid","name","status","ts"}].
  std::string receiptsJson(const std::string& chat, const std::string& id);

  // Logout: everything of the account goes, in one transaction; what is
  // not the account's stays (the WA Web version, the store's own markers).
  void wipe();

  // Backfills after a schema step: one chunk (a few hundred rows); true while
  // more remains. Chats whose rows changed go to `changedChats`.
  bool backfillChunk(std::vector<std::string>* changedChats = nullptr);
  // Runs backfillChunk on a thread of its own until done; `onChats` gets the
  // chat JSON of chats that changed. Stopped by the destructor.
  void startBackfill(std::function<void(const std::vector<std::string>& chatJson)> onChats);
  void stopBackfill();

  int schemaVersion();
  // The store's size limit in pages (PRAGMA max_page_count): what a full
  // disk looks like, for the tests.
  void limitPages(int64_t pages);

 private:
  class Read;
  void open(const std::filesystem::path& file, bool walWanted);
  void close();
  void exec(const char* sql);
  void migrate();
  void addColumn(const char* table, const char* column, const char* decl);
  void toV2();
  void toV3();
  void toV4();
  void writeChat(Stmt& st, Json& j);
  void writeMessage(sqlite3* db, Stmt& st, Json& j);
  void refreshLast(const std::string& chat);
  void repairLastMessages();
  bool raiseStatus(const std::string& chat, const std::string& id, int status);
  // Our message's chat: `chat` when it has it, else found by id alone.
  std::optional<std::string> ownChat(const std::string& chat, const std::string& id);
  bool backfillIndex();
  bool backfillMessages(std::vector<std::string>& changed);

  std::recursive_mutex mtx_;
  sqlite3* db_ = nullptr;
  int depth_ = 0;                            // open Batch levels (under mtx_)
  std::atomic<std::thread::id> txnOwner_{};  // the thread in a write transaction

  // The app's reads (WAL): a read-only connection of their own.
  std::mutex rmtx_;
  sqlite3* rdb_ = nullptr;

  std::thread backfill_;
  std::mutex backfillMtx_;
  std::condition_variable backfillCv_;
  bool backfillStop_ = false;
};

}  // namespace wacore
