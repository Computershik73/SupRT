// The message store: what the app shows, kept in SQLite (store.db).
//
// BaileysCPP, like Baileys, keeps no chats or messages of its own: it hands
// them over as events (history sync, upserts, updates). This is where they
// land, and where the app's chat list and chat pages are read from.
//
// The schema is versioned (PRAGMA user_version): append-only steps, each one
// transaction, migrate a store of any earlier version in place - the stores
// on phones hold history that only a new pairing could bring back. A step
// only changes the schema and sets markers (O(1): the app opens the store on
// its window thread at launch); whatever reads the rows (indexes over
// messages, moving rows, the full-text index of old messages, group
// authors, albums, templates, what WhatsApp kept inside stored messages) is
// done by backfillChunk(), a chunk at a time, on a thread of the store's own
// once Client starts it.
//
// A step that fails (a full disk, a damaged page) leaves the store at the
// version it has: it is opened as it is, openProblem() says why, reads leave
// out what needs the newer schema, and writes wait for the steps (each write
// tries them again, at most every few seconds; they are tried again at every
// open). Only a store whose header or schema cannot be read is moved aside.
//
// Writes go through one connection under one (recursive) mutex, each method
// in a transaction of its own or inside the caller's Batch. With WAL the
// app's reads use a second, read-only connection: a history chunk being
// written does not hold up the chat list or getMessage (Sup: a read
// connection per use).
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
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
  static constexpr int kSchemaVersion = 6;

  // `maxPages` (tests): the file may not grow past this many pages, as on a
  // full disk (PRAGMA max_page_count, set before the schema steps).
  explicit Store(const std::filesystem::path& file, int64_t maxPages = 0);
  ~Store();
  Store(const Store&) = delete;
  Store& operator=(const Store&) = delete;

  // Why the schema steps did not all run at open: "" (they did), "full",
  // "corrupt" (a damaged page or a schema that is not ours: the store is kept
  // as it is, not moved aside).
  std::string openProblem();
  // The schema steps still to do, now; true when the store is current.
  bool upgrade();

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
  // `markEdited` false (actions: ours, not gone out yet - it goes out with
  // this text): not shown as edited.
  bool editMessage(const std::string& chat, const std::string& id, const std::string& kind, const std::string& text,
                   std::vector<std::string>* replies = nullptr, bool markEdited = true);
  // The newest by senderTimestampMs wins; an empty emoji takes the sender's
  // reaction back (unless a newer one is stored). Only for messages we have.
  // True when the message's reactions changed.
  bool setReaction(const std::string& chat, const std::string& id, const std::string& sender,
                   const std::string& emoji, int64_t tsMs = 0);
  // A reaction from a snapshot (what WhatsApp kept inside a stored message,
  // replayed by the backfill): added only when the message has none from
  // that sender - an existing one is never replaced nor taken back, and a
  // removal of it is not known here. True when it was added.
  bool addReaction(const std::string& chat, const std::string& id, const std::string& sender,
                   const std::string& emoji, int64_t tsMs = 0);
  // A participant's receipt (3 delivered, 4 read, 5 played), raised only.
  // Our message's status follows: any receipt means the server has it; in a
  // group the lowest state every member it went to reached (the members as
  // of its sending or its first receipt: people who join later never get
  // it, and do not take a "read" back). A message stored before schema v5
  // is not given members so (who was in the group then is not known): its
  // status rises by the group as it is now, and nothing caps what is shown.
  // True when something changed.
  bool setReceipt(const std::string& chat, const std::string& id, const std::string& participant, int status,
                  int64_t tsMs);
  // The size of the group (us included) a message of ours went to, when it
  // is not known yet: the people WhatsApp's own receipt list names.
  void setRecipients(const std::string& chat, const std::string& id, int members);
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
  // Only for a LID and a phone number (anything else changes nothing).
  Merge mergeLid(const std::string& lid, const std::string& pn);
  // LIDs the store still keys something by (contacts, chats, authors,
  // quotes, reactions, receipts).
  std::vector<std::string> lidJids();
  // The phone numbers the contacts give for these LIDs (contacts.lid, what
  // earlier sessions learned): lid -> number, for those it knows.
  std::map<std::string, std::string> lidNumbers(const std::vector<std::string>& lids);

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
  // chat JSON of chats that changed, and the chats that went (a broadcast
  // list's, its messages moved to their senders). Stopped by the destructor.
  void startBackfill(
      std::function<void(const std::vector<std::string>& chatJson, const std::vector<std::string>& gone)> onChats);
  void stopBackfill();
  // The reactions and receipts WhatsApp kept inside the messages stored
  // before they were written as a message was stored (cores before schema
  // v4: rowids up to store.reparse.upto) are written by the client, which
  // knows who we are and the LIDs (ingest::storeEmbedded, as a replay:
  // reactions only added, receipts only raised): `fn` is called by the
  // backfill for each such message that has them, inside the store's
  // transaction; true when the message changed. `prepare` gets each chunk's
  // messages first, outside the store's locks (the client learns the
  // numbers of the LIDs they name there). Until a handler is set, that part
  // of the backfill waits (the others go on), and so does the thread: the
  // client sets it once the LIDs it can know are known.
  using EmbeddedFn =
      std::function<bool(const std::string& chat, const std::string& id, const proto::WebMessageInfo& info)>;
  using EmbeddedPrepareFn = std::function<void(const std::vector<const proto::WebMessageInfo*>& infos)>;
  void setEmbeddedHandler(EmbeddedFn fn, EmbeddedPrepareFn prepare = {});

  int schemaVersion();
  // The store's size limit in pages (PRAGMA max_page_count): what a full
  // disk looks like, for the tests.
  void limitPages(int64_t pages);

  // ======================================================== actions (v6)
  //
  // Sup's Messenger keeps what it sends and what it owes in the store, so
  // that nothing the person did is lost to a dropped connection or a killed
  // app: our messages go in as a pending row first (status 1, the clock) and
  // are sent from the outbox - again at the next open while they did not go
  // out; read receipts stay owed until they went out; the phone's favorite
  // stickers are kept. Schema v6 adds the three tables (outbox, read_owed,
  // stickers); nothing of v1-v5 changes. In a store behind v6 (a step that
  // could not run) the reads below give nothing and the writes wait, as every
  // write does (ensureSchema).

  // ---- the outbox
  enum OutboxState { OutboxQueued = 0, OutboxSent = 1, OutboxFailed = 2 };
  struct OutboxRow {
    std::string chat, id;
    std::string kind;     // "text", or the media kind of wa_send_media
    std::string request;  // the request as the app made it (wa_send_text / wa_send_media JSON)
    int64_t ts = 0;       // the pending row's time (the server's clock, seconds)
    int state = OutboxQueued;
    std::string error;
  };
  // Our message before it goes: the pending row (`row`, status 1; media with
  // the local file as its media path) and its outbox entry, in one
  // transaction. Throws when that id is stored already.
  void putPending(const MessageRow& row, const std::string& mediaPath, const OutboxRow& out);
  std::optional<OutboxRow> outboxRow(const std::string& chat, const std::string& id);
  // Queued rows, oldest first: texts (`media` false) or everything else.
  std::vector<OutboxRow> outboxQueued(bool media, int limit);
  void setOutboxState(const std::string& chat, const std::string& id, int state, const std::string& error = {});
  // A new request for an entry that has not gone out (an edit before it
  // went: the new text goes). False when there is no such entry.
  bool reviseOutbox(const std::string& chat, const std::string& id, const std::string& request);
  void removeOutbox(const std::string& chat, const std::string& id);
  // Rows that went out and that WhatsApp has (status 2 and up), whose
  // message is gone, or a week old; failed ones whose message is gone.
  void pruneOutbox(int64_t nowSeconds);
  // A failed message of ours made pending again (a resend): status 1 and no
  // sendError. False when it is not ours or not failed.
  bool retryOwn(const std::string& chat, const std::string& id);

  // ---- read receipts owed (Sup Messenger::markRead: read_ts advances only
  // once readMessages worked)
  struct Owed {
    std::string id, sender;
    int64_t ts = 0;
    std::optional<std::string> proto;  // WebMessageInfo: the key as the message came
  };
  // The chat read here, at once: no unread count, and its unread incoming
  // messages owe their receipts (messages.unread 2) - for a count above them
  // (history, the offline queue) the newest incoming messages too. A count
  // with no message behind it ("marked unread") owes the app-state read
  // instead. True when anything changed.
  bool clearUnread(const std::string& chat);
  // Receipts owed in a chat, newest first.
  std::vector<Owed> owedReceipts(const std::string& chat, int limit);
  // These went out: owed no more (and the chat, when nothing else is).
  void receiptsSent(const std::string& chat, const std::vector<std::string>& ids);
  struct OwedChat {
    std::string chat;
    bool appState = false;  // the app-state read is owed
  };
  std::vector<OwedChat> owedChats();
  void appStateReadSent(const std::string& chat);

  // ---- the phone's favorite stickers (app state StickerAction)
  // StickerFailed given to setStickerFile counts: the state is 2 after the
  // first failure, 3 after the next... - tried again at an open while under
  // 2 + kStickerTries; StickerGone (gone from the CDN) never by itself. A
  // new media key or link (putSticker) starts over.
  enum StickerState { StickerPending = 0, StickerDone = 1, StickerFailed = 2, StickerGone = 9 };
  static constexpr int kStickerTries = 3;
  struct StickerRow {
    std::string key;  // the mutation's index (the file's hash)
    std::string directPath, url, mime;
    wa::Bytes mediaKey;
    uint32_t width = 0, height = 0;
    uint64_t size = 0;
    bool lottie = false, animated = false;
    int64_t ts = 0;  // ms, when it was marked (newest first)
    int state = StickerPending;
    std::string path;
  };
  // Kept; a new media key means the file is fetched again.
  void putSticker(const StickerRow& s);
  // Gone: the file it had ("" for none), for the caller to remove.
  std::string removeSticker(const std::string& key);
  // Not fetched yet (Lottie ones are not shown: never fetched); `withFailed`:
  // those that failed too, fewer than kStickerTries times since (tried again
  // at an open) - not those gone from the CDN.
  std::vector<StickerRow> stickersToFetch(bool withFailed = false);
  // `animated`: what the file says (an animated WebP), -1 unknown.
  void setStickerFile(const std::string& key, int state, const std::string& path, int animated = -1);
  // The sticker panel: favorites with their file first (newest first), then
  // the stickers of the chats - one per file (same size, width and height),
  // newest first, Lottie left out (Sup queries.cpp chatMedia kind 6).
  // [{"path","width","height","animated","favorite","key"} | {..., "chat","id"}]
  std::string stickersJson(int limit);

  // ---- groups we share with a person (by number or by LID), the most
  // recently active first: [{"jid","title"}]
  std::string commonGroupsJson(const std::string& jid);

  // ---- a wipe that cannot be done inside the file (a damaged page): the
  // file goes (and its -wal, -shm, -journal) and a new, empty store takes
  // its place, under the same object - callers on other threads wait for
  // the swap and then use the new one.
  void recreate();

 private:
  // ---- actions (v6)
  void toV6();
  bool hasActionTables() const { return version_ >= 6; }
  std::filesystem::path file_;
  // recreate() did not get its new file (the old one held elsewhere): the
  // store in use is an empty one in memory, and the next wipe() is that
  // replacement again.
  std::atomic<bool> replaceOwed_{false};
  std::function<void(const std::vector<std::string>&, const std::vector<std::string>&)> backfillChats_;

 private:
  class Read;
  // `repair` false (actions: recreate(), with the read lock held): the
  // once-per-store preview repair is left to the caller.
  void open(const std::filesystem::path& file, bool walWanted, bool repair = true);
  void close();
  void exec(const char* sql);
  // The header and the schema can be read (else: a store to move aside).
  void probe();
  void migrate();
  // Writes wait while the schema is behind: the steps are tried again (at
  // most every few seconds), and a StoreError with the step's failure says
  // they still could not run.
  void ensureSchema();
  bool hasTable(const char* name);
  void addColumn(const char* table, const char* column, const char* decl);
  void toV2();
  void toV3();
  void toV4();
  void toV5();
  // The SELECTs of the app's chats and messages for the schema reached.
  std::string chatSelect() const;
  std::string messageSelect() const;
  void writeChat(Stmt& st, Json& j);
  void writeMessage(sqlite3* db, Stmt& st, Json& j);
  void refreshLast(const std::string& chat);
  void repairLastMessages();
  bool raiseStatus(const std::string& chat, const std::string& id, int status);
  // Our message's chat: `chat` when it has it, else found by id alone.
  std::optional<std::string> ownChat(const std::string& chat, const std::string& id);
  // The background jobs, each true while more of it remains.
  bool backfillLidIndexes(std::vector<std::string>& changed);
  bool backfillGroupSizes(std::vector<std::string>& changed);
  bool backfillBroadcasts(std::vector<std::string>& changed);
  bool backfillIndex(std::vector<std::string>& changed);
  bool backfillMessages(std::vector<std::string>& changed);
  bool backfillEmbedded(std::vector<std::string>& changed);

  std::recursive_mutex mtx_;
  sqlite3* db_ = nullptr;
  int depth_ = 0;                            // open Batch levels (under mtx_)
  std::atomic<std::thread::id> txnOwner_{};  // the thread in a write transaction

  // The schema reached, and why the steps stopped short of kSchemaVersion
  // (the SQLite code of the failed step, 0 for none).
  std::atomic<int> version_{0};
  std::atomic<int> problem_{0};
  int64_t maxPages_ = 0;
  bool migrating_ = false;      // under mtx_
  bool anySchema_ = false;      // under mtx_: a write that works on any version (the wipe)
  std::chrono::steady_clock::time_point nextMigrate_{};  // under mtx_

  // The app's reads (WAL): a read-only connection of their own.
  std::mutex rmtx_;
  sqlite3* rdb_ = nullptr;

  // A new store whose v1 tables could not all be made (kSchemaV1).
  bool hasV1Tables();

  std::thread backfill_;
  std::mutex backfillMtx_;
  std::condition_variable backfillCv_;
  bool backfillStop_ = false;
  bool embeddedSet_ = false;            // under backfillMtx_: a handler came (setEmbeddedHandler)
  std::atomic<bool> embeddedWaits_{false};  // backfillEmbedded has rows to replay and no handler
  EmbeddedFn embedded_;                 // under mtx_
  EmbeddedPrepareFn embeddedPrepare_;   // under mtx_
  std::set<int> skippedJobs_;           // under mtx_: failed this session (not a full disk)
};

}  // namespace wacore
