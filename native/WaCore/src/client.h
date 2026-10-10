// One WhatsApp account: the connection loop around BaileysCPP's socket, the
// translation of its events into the store and app events, and the actions
// the app asks for.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "actions_rules.h"
#include "baileys.h"
#include "ingest.h"
#include "store.h"
#include "util.h"

namespace wacore {

using Socket = wa::socket::WASocketFull;

struct ClientOptions {
  std::array<std::string, 2> browser{"Windows Phone", "Edge"};
  std::string logLevel = "info";
  // Every history chunk, FULL ones too (Baileys skips them by default); sent
  // at pairing as requireFullSync, so a change needs a new pairing.
  bool syncFullHistory = false;
  // Contacts may see us "online" (the app's setting); the account is online
  // only while the app is in front as well (Client::setForeground).
  bool markOnline = true;

  // ---- tests only (not reachable through the C API) ----
  // Applied to every connection's config after WaCore's own settings: the
  // fake server's URL and certificate root, short QR rotations.
  std::function<void(wa::auth::Config&)> configure;
  bool fetchVersion = true;       // ask web.whatsapp.com for the WA Web version
  int logoutConnectMs = 20'000;   // how long a logout tries to reach WhatsApp
  int logoutGraceMs = 15'000;     // and then how long it waits for the loop to finish it
  // Runs before every auth state is made (auth\ read or begun anew); a throw
  // is a state that could not be made (auth\ still being deleted, a full disk).
  std::function<void()> beforeAuth;
  // Runs inside logout() after its look at the connection and before the
  // request is made: the moment a connection may open unseen.
  std::function<void()> beforeLogoutRequest;
  // Runs in every wipe of the account just before store.db is emptied; a
  // throw is a store that could not be (a StoreError SQLITE_FULL: a full disk).
  std::function<void()> beforeStoreWipe;
  // store.db may not grow past this many pages (0: no limit), as on a full
  // disk (Store's maxPages).
  int64_t storeMaxPages = 0;
  // How often events kept on a full disk (or the disk itself) are tried again.
  int storageRetryMs = 10'000;
  // actions: the least time between two progress events of a transfer.
  int progressEveryMs = 250;
  // actions: how long a query an avatar worker makes (a picture's address,
  // an about) waits for its answer.
  int avatarQueryMs = 10'000;
};

class Client {
 public:
  Client(std::filesystem::path dataDir, ClientOptions options);
  ~Client();
  Client(const Client&) = delete;
  Client& operator=(const Client&) = delete;

  void start();
  void stop();
  // The person asked to connect (banner tap, refresh, settings): the backoff
  // starts over and any wait ends, a 'closed' one included. Made while
  // connecting or connected it changes nothing later.
  void reconnectNow();
  // The network is back or the app resumed: a pending retry is cut short, and
  // a stop after failed handshakes (a proxy or a portal in the way) tries
  // again; any other 'closed' session (440: opened elsewhere) stays closed.
  void networkUp();
  // The app is in front (window visible and active) / contacts may see us
  // online: 'available' only while both hold, sent at once on an open
  // connection and by every new one. In front also lets QR codes rotate.
  void setForeground(bool foreground, bool showOnline);
  // 0: WhatsApp was told (the phone drops this device), 1: wiped here only
  // (WhatsApp not reached within logoutConnectMs). Not connected, it connects
  // first. Throws if the logout could not finish.
  int logout();
  // Paired with a phone (policy::isPaired), not merely creds.me.
  bool registered();
  std::string requestPairingCode(const std::string& phone);

  EventQueue& events() { return events_; }
  Store& store() { return *store_; }

  // queries
  std::string me();
  std::string contact(const std::string& jid);
  std::string group(const std::string& jid);
  std::string onWhatsApp(const std::vector<std::string>& phones);

  // actions (JSON requests, see wa_core.h)
  std::string sendText(const JsonIn& req);
  std::string sendMedia(const JsonIn& req);
  void sendReaction(const JsonIn& req);
  void deleteMessage(const JsonIn& req);
  void editMessage(const JsonIn& req);
  void forwardMessages(const JsonIn& req);
  void markRead(const std::string& chat);
  void sendPresence(const std::string& chat, const std::string& state);
  void subscribePresence(const std::string& jid);
  void modifyChat(const JsonIn& req);
  // {"subject","participants":[jid...]} -> the new group's chat JSON
  std::string createGroup(const JsonIn& req);
  // Asks the phone for messages older than the oldest stored one; they come
  // back as a "history" event (an ON_DEMAND chunk). False: nothing to page from.
  bool fetchHistory(const std::string& chat);

  // media
  std::string downloadMedia(const std::string& chat, const std::string& id);
  // downloadMedia's Ogg/Opus note decoded to a WAV beside it (wa_voice_wav).
  std::string voiceWav(const std::string& chat, const std::string& id);
  std::string profilePicture(const std::string& jid, bool full);

  // Random-access reads of a message's media (video playback).
  struct Stream {
    Client* client = nullptr;
    std::string chat, id;
    wa::WAMessage message;
    uint64_t size = 0;
    std::string mime;
    std::mutex mtx;
  };
  std::unique_ptr<Stream> openStream(const std::string& chat, const std::string& id);
  int readStream(Stream& s, uint64_t offset, uint8_t* buffer, int count);

  // ============================================================ actions
  // (Sup's Messenger: the outbox, transfers, receipts, profile, stickers;
  // docs/core-api.md "Действия".)
  //
  // sendText / sendMedia store our message first, as a pending row (status
  // 1) with its outbox entry, tell the app ("message") and return that row;
  // the core's sender sends it - texts in order on one thread, files on
  // another - now when connected, else at the next open, until it went out.
  // A send interrupted mid-way (the connection lost, the app killed) goes
  // again with the same id: once for WhatsApp, never a second message.
  //
  // `flags` of downloadMedia: kNoReupload - an automatic download (photo,
  // sticker prefetch): never asks the phone to upload expired media again
  // (an expired link fails at once, 410, with no request), only a download
  // the person asked for does.
  static constexpr int kNoReupload = 1;
  std::string downloadMedia(const std::string& chat, const std::string& id, int flags);
  // `flags` of profilePicture: kPicFull - the large picture; kPicCached -
  // only what is kept, whatever its age, without the network ("" none).
  static constexpr int kPicFull = 1, kPicCached = 2;
  std::string profilePicture(const std::string& jid, int flags);
  // {"chat","path","quotedId"}: a WebP sticker (a favorite's file, one seen
  // in a chat) sent as ours - copied into media\<chat>\ first, its size and
  // animation read from the file.
  std::string sendSticker(const JsonIn& req);
  // A failed message of ours (status 0) sent again from its outbox entry.
  void resend(const std::string& chat, const std::string& id);
  // Stops a running download or upload (or a queued send) of a message:
  // the upload fails as "cancelled" (499) and is not sent again by itself.
  // False when nothing was running or queued for it - or when what runs
  // cannot be stopped any more: a text being sent, a file whose upload is
  // done (the message is going out).
  bool cancelTransfer(const std::string& chat, const std::string& id);
  // A person's about (WhatsApp's status text) and when it was set, or a
  // group's description and creation: {"about","setAt"}. Kept for the
  // contact card (contacts.status). Its query waits avatarQueryMs at most
  // (it runs on an avatar worker): no answer is an error (408).
  std::string about(const std::string& jid);
  // Our own profile: {"name"} | {"about"} | {"photo":path} | {"removePhoto":true}.
  void updateProfile(const JsonIn& req);
  // The sticker panel (Store::stickersJson).
  std::string stickers(int limit);

 private:
  friend class ActionsTestAccess;  // native/tests/wacore_actions_e2e_tests.cpp

  // ---- actions: the outbox
  std::string newMessageId();
  // The quote of a reply as stored ("" when not stored); fromMe: ours.
  std::string quoteOf(const std::string& chat, const std::string& quotedId, bool& fromMe);
  std::string queueMedia(const std::string& chat, const std::string& id, act::MediaAsk ask,
                         const std::string& quotedId, bool quotedFromMe);
  void wakeOutbox(bool texts, bool media);
  void outboxLoop(bool media);
  void drainOutbox(bool media);
  enum class Sent { Ok, Keep, Failed };
  Sent sendFromOutbox(const Store::OutboxRow& row);
  void failOutbox(const std::string& chat, const std::string& id, const std::string& error);
  void stopOutbox();
  bool connected();
  std::mutex outMtx_;
  std::condition_variable outCv_;
  std::thread textSender_, mediaSender_;
  bool outStop_ = false, textWake_ = false, mediaWake_ = false;  // outMtx_

  // ---- actions: transfers (progress, cancel)
  //
  // A send of ours registers its transfer before it reads its outbox entry
  // again, and passes its point of no return under transferMtx_: a text
  // right before it goes, a file once its whole body is up. A cancel, a
  // delete or an edit decides under the same lock - with no send of the
  // message running that can still go out (it stops one that can be
  // stopped and waits for one that cannot any more), or by the entry a
  // sender reads only after registering - so none of them takes a message
  // for unsent while it is going out. A send that throws has sent nothing
  // (BaileysCPP writes the stanza last): it stays a message nobody has.
  struct Transfer {
    std::atomic<int> cancel{0};  // kCancelPerson, kCancelStop
    bool send = false;           // an outbox send (else a download); set before it is registered
    bool upload = false;         // a send of a file
    std::atomic<bool> committed{false};  // set under transferMtx_: going out, nothing stops it now
  };
  static constexpr int kCancelPerson = 1, kCancelStop = 2;
  static std::string transferKey(const std::string& chat, const std::string& id) { return chat + "\n" + id; }
  std::shared_ptr<Transfer> beginTransfer(const std::string& chat, const std::string& id, bool send = false,
                                          bool upload = false);
  void endTransfer(const std::string& chat, const std::string& id, const std::shared_ptr<Transfer>& t);
  void cancelAllTransfers(int why);
  // `lk` holds transferMtx_: returns once no send of the message can still
  // go out. With `stop`, one that can still be stopped is, at once - it
  // never goes now, though its sender may run on until it notices (and a
  // download of it); one that cannot is waited for (a text in its relay, a
  // file whose upload is done: seconds). Without `stop`, any send of it is
  // waited for.
  void settleSend(std::unique_lock<std::mutex>& lk, const std::string& chat, const std::string& id, bool stop);
  // {"type":"progress","chat","id","done","total"}; done -1: it stopped.
  void progressEvent(const std::string& chat, const std::string& id, int64_t done, int64_t total);
  std::mutex transferMtx_;
  std::condition_variable transferCv_;  // transferMtx_: a transfer ended
  std::map<std::string, std::shared_ptr<Transfer>> transfers_;

  // ---- actions: keys, receipts
  // The key the message came with (act::storedKey), `fallback` without one.
  wa::WAMessageKey keyOf(const std::string& chat, const std::string& id, const wa::WAMessageKey& fallback);
  // Sends what the chat owes (receipts, the app-state read). Throws when
  // they could not go (they stay owed).
  void sendOwed(Socket& s, const std::string& chat);
  // At every open: everything owed, the outbox, stale partial files, the
  // favorite stickers.
  void afterOpenActions(Socket& s);

  // ---- actions: stickers
  void onSticker(const wa::StickerActionUpdate& u);
  void fetchStickers(bool withFailed);
  // Once per store (kv "stickers.synced"): the favorites in the app state's
  // snapshots that went by before they were kept - read from the snapshots
  // themselves, nothing else in them applied again.
  void readFavoriteSnapshots(Socket& s);
  std::atomic<bool> fetchingStickers_{false}, stickersAgain_{false};

  // ---- actions: downloads that go with what is deleted
  // A file of the download cache (<data>\media\...), and the WAV made of a
  // voice note beside it; anything else (the app's own files) stays.
  void removeCachedMedia(const std::string& path);
  // A chat's folder of downloads (<data>\media\<chat>\).
  void removeChatMedia(const std::string& chat);

  // ---- actions: our profile, the probe after a resume
  // selfMtx_: the name we set (Sup's ownName_), shown while the creds still
  // carry the name they had then (`ownNameWas_`): any other name there is
  // newer - they caught up (maybe as WhatsApp keeps it, trimmed), or it was
  // changed again elsewhere. Only for the account it was set on
  // (`ownNameOf_`); a wipe or another account drops it.
  std::string ownName_, ownNameWas_, ownNameOf_;
  void forgetOwnName();
  std::atomic<bool> probing_{false};
  std::atomic<bool> partsSwept_{false};

  // ---- actions: the owed wipe across restarts (<data>\wipe.owed)
  std::filesystem::path wipeMarkerFile() const { return dataDir_ / "wipe.owed"; }
  // The marker gone (a few tries: a scanner may hold it a moment); false
  // when it is still there - the wipe then stays owed, or the next start
  // would wipe whichever account is linked by then.
  bool removeWipeMarker();
  // A wipe whose store.db cannot be emptied for a reason that stays (a
  // damaged page; a full disk is only waited out): the file is replaced by a
  // new, empty store (Store::recreate) - the account's data goes all the
  // same, and the wipe does not try for ever. Throws when not even that worked.
  void replaceStore(const std::string& why);

 private:
  // connection
  void run();
  void hook(Socket& s);
  std::shared_ptr<Socket> socket();  // the open socket, or throws
  void background(std::function<void()> task);
  void joinBackground();
  wa::auth::Config makeConfig();
  void state(const std::string& state, int reason = 0, const std::string& error = {});

  // event handlers (socket worker thread)
  void onConnection(Socket& s, const wa::socket::ConnectionUpdate& u);
  void onUpsert(const wa::MessagesUpsert& u);
  void onUpdate(const wa::MessagesUpdate& u);
  void onReaction(const wa::MessagesReaction& u);
  void onDelete(const wa::MessagesDelete& u);
  void onHistory(const wa::MessagingHistorySet& h);
  void onChats(const std::vector<wa::Chat>& chats, const std::vector<wa::ChatUpdateExtras>* extras = nullptr);
  // `live`: a contact whose name changed re-lists its chat (history reloads the list instead).
  void onContacts(const std::vector<wa::Contact>& contacts, bool live = true);
  void onGroups(const std::vector<wa::GroupMetadata>& groups);
  void onPresence(const wa::PresenceUpdate& p);
  void onCalls(const wa::CallUpdate& c);
  void afterOpen(Socket& s);

  // JIDs: chats are keyed by phone-number JIDs when the LID is known
  std::string normalize(const std::string& jid, const std::string& alt = {});
  // Only what is known here (lidToPn_), never BaileysCPP's key store: for
  // the store's backfill thread, which holds the store's write lock.
  std::string normalizeKnown(const std::string& jid);
  // Only a LID and a phone number (ingest::lidPair) are kept.
  void rememberLid(const std::string& lid, const std::string& pn);
  std::string chatOf(const wa::WAMessageKey& key);
  bool isMe(const std::string& jid);
  // Who we are as last known (creds at start, the socket on open): isMe
  // without a socket, and for the backfill thread.
  bool isSelf(const std::string& jid);
  void rememberSelf(const std::optional<wa::auth::Me>& me);
  // Normalizes the parts of a row the store keeps as JIDs (quoted author).
  void fixRow(MessageRow& row);
  std::string senderOf(const wa::WAMessageKey& key, const std::string& chat);

  std::optional<wa::WAMessage> loadMessage(const std::string& chat, const std::string& id);
  void storeOwn(const wa::WAMessage& msg);
  void emitMessage(const std::string& chat, const std::string& id, bool isNew, bool notify);
  void emitChat(const std::string& chat);
  std::string groupToJson(const wa::GroupMetadata& g);

  std::filesystem::path dataDir_;
  ClientOptions options_;
  EventQueue events_;
  std::unique_ptr<Store> store_;

  std::mutex authMtx_;
  std::unique_ptr<wa::auth::MultiFileAuthState> auth_;

  std::mutex sockMtx_;
  std::shared_ptr<Socket> sock_;
  bool open_ = false;
  Socket* keptRetryOn_ = nullptr;  // sockMtx_: sock_, when its worker has the kept-event retry timer
  std::vector<std::thread> tasks_;  // background work of the current connection

  std::thread runner_;
  std::mutex runMtx_;
  std::condition_variable runCv_;
  bool stopping_ = false;
  std::atomic<bool> running_{false};

  // ---- connection policy (run(), policy.h) ----
  // Which wait run() is in, so that each request ends only the waits it may
  // end: none of them leaves a flag behind for a later wait.
  // ClosedQr ends when the app comes to front, ClosedNet when the network
  // comes back; Closed only when the person asks.
  enum class Wait { None, Backoff, Closed, ClosedQr, ClosedNet };
  // What onConnection saw of the current connection (sockMtx_).
  struct Conn {
    bool qrSeen = false;
    bool opened = false;
    bool presence = false;  // our presence on it: sent by BaileysCPP on open, then by us
    bool loggingOut = false;  // a logout was sent on it (once: logout() or the open)
    std::string closeError;
  };
  void refreshVersion(bool force);
  void runOnce();
  void closed(int reason, bool exit, const Conn& seen);
  void dropSocket(std::shared_ptr<Socket>& s);
  void waitFor(Wait kind, int delayMs);
  // A wipe of the account and what the app is told once it is done
  // (logged_out with its reason). A wipe that began is owed until it is done
  // (wipe_): auth\ goes first, so a store.db that could not be emptied (a
  // full disk) is wiped again by the loop, after its backoff, until it is -
  // never left half done because a logout was given up.
  struct Wipe {
    bool owed = false;
    bool logout = false;  // finishLogout(told, reason); else state("logged_out", reason, error)
    bool told = false;
    int reason = 0;
    std::string error;
  };
  void wipeAndSay(Wipe w);
  void wipeAll();
  void resetAuth();
  void resetAuthLocked();  // authMtx_ held
  // authMtx_ held: the auth state, made again when a reset could not make it
  // (a throw here is one failed attempt, never a null state used).
  wa::auth::MultiFileAuthState& authLocked();
  void makeAuthLocked();
  bool logoutExpired();
  void finishLogout(bool told, int reason);
  // The logout goes out on `s` (still the current socket), once per connection.
  bool claimLogout(const Socket& s);
  bool wantOnline() const { return foreground_ && showOnline_; }
  void schedulePresence();
  void sendOwnPresence(Socket& s);

  Conn conn_;                     // sockMtx_
  std::condition_variable qrCv_;  // sockMtx_: a QR came, the socket changed or opened
  Wait wait_ = Wait::None;        // runMtx_
  bool wake_ = false;             // runMtx_: the current wait is to end
  bool started_ = false;          // runMtx_
  // runMtx_: closes in a row without reaching WhatsApp, expired QR rounds,
  // refused registrations, failed Noise handshakes.
  int failures_ = 0, qrRounds_ = 0, refusals_ = 0, handshakes_ = 0;
  bool versionStale_ = false;     // run() only: fetch the WA Web version first
  std::atomic<bool> foreground_{true};
  std::atomic<bool> showOnline_{true};
  struct Logout {
    bool pending = false;
    std::chrono::steady_clock::time_point deadline;
    uint64_t id = 0, done = 0;
    int result = 0;
  } logout_;                      // runMtx_
  static constexpr int kLogoutGaveUp = -2;  // logout_.result: logout() gave up, nothing wiped
  Wipe wipe_;                     // runMtx_: a wipe begun and not done

  // The server's clock minus ours, from the login answer (<success t=…>): our
  // own messages are stamped with it, or a phone whose clock is behind sorts
  // them above the replies they got.
  std::atomic<int64_t> serverOffsetMs_{0};
  int64_t serverNow() const { return (nowMs() + serverOffsetMs_.load()) / 1000; }

  std::mutex lidMtx_;
  std::map<std::string, std::string> lidToPn_;  // user@lid -> user@s.whatsapp.net
  ingest::LidMisses lidMisses_;                 // lidMtx_: asked at an open, no number then

  std::mutex selfMtx_;
  std::string selfPn_, selfLid_;  // without a device

  std::mutex groupMtx_;
  std::map<std::string, wa::GroupMetadata> groups_;

  std::mutex downloadMtx_;
  std::set<std::string> downloading_;
  std::condition_variable downloadCv_;

  // ------------------------------------------- event ingest (the store's side)
  //
  // Every handler writes one event in one transaction and emits its app
  // events after the commit; its store writes run inside guard_, so no store
  // error reaches BaileysCPP's listeners (ingest.h WriteGuard).
  void ingestUpsert(const wa::MessagesUpsert& u);
  void ingestUpdate(const wa::MessagesUpdate& u);
  void ingestReaction(const wa::MessagesReaction& u);
  void ingestDelete(const wa::MessagesDelete& u);
  void ingestHistory(const wa::MessagingHistorySet& h);
  void ingestChats(const std::vector<wa::Chat>& chats, const std::vector<wa::ChatUpdateExtras>* extras);
  // Chats whose title changed go to `retitled`.
  void ingestContacts(const std::vector<wa::Contact>& contacts, std::vector<std::string>* retitled);
  void ingestReceipts(const wa::MessageReceiptUpdate& u);
  // Per-participant receipts (groups): BaileysCPP reports them only so.
  void onReceipts(const wa::MessageReceiptUpdate& u);
  // The server's ack of a message we sent: "on the server" (one tick).
  void onAck(const wa::binary::BinaryNode& n);
  void onLidMapping(const wa::LidMappingUpdate& m);
  ingest::Resolve canon();
  // Reactions and receipts embedded in a message (history), stored; the
  // messages that changed go to `changed`.
  void storeEmbedded(const wa::WAMessage& m, const std::string& chat,
                     std::vector<std::pair<std::string, std::string>>* changed);
  // LID chats/contacts merged into the phone-number ones (queued by
  // rememberLid when a mapping is new, done here in one transaction).
  void queueMerge(const std::string& lid, const std::string& pn);
  void flushMerges();
  // At every open, after the group fetch: what the store still keys by a LID
  // whose number BaileysCPP's LID store knows now, asked in one batch. A LID
  // it had no number for is not asked again until a mapping for it comes
  // (lidMisses_).
  void resolveLids(Socket& s);
  // `lids` not known here (lidToPn_) nor asked in vain (lidMisses_), asked of
  // BaileysCPP's LID store in one batch: the mappings found are remembered
  // (and merged). Never under the store's write lock.
  void lookUpLids(Socket& s, const std::vector<std::string>& lids);
  // The store's replay of what old messages kept inside (reactions,
  // receipts: Store::setEmbeddedHandler) starts after the first LID
  // resolution of the session, so that it keys nobody by a LID whose number
  // can be known; each chunk's LIDs are looked up first (embeddedLids):
  // the contacts' (earlier sessions), then BaileysCPP's LID store.
  void enableEmbeddedReplay();
  void learnEmbeddedLids(const std::vector<const proto::WebMessageInfo*>& infos);
  std::atomic<bool> embeddedReplay_{false};
  // An ack (or a nack) that came before its message was stored.
  void rememberAck(const std::string& id, const std::string& error);
  void applyEarlyAck(const std::string& chat, const std::string& id);
  void storageEvent(const std::string& error);
  // While the guard waits (events kept, or the disk full and not seen to
  // recover: guard_.waiting()), it is tried again on the socket's worker
  // every guard_.retryEvery(), in order with the events: armed whenever an
  // event is kept (guard_.setKept), by "full", and at every open (a "full"
  // from a schema step at open, events kept while no connection was there).
  // One timer per connection (keptRetryOn_).
  void scheduleKeptRetry();
  void retryKept(Socket& s);
  // For the wipe paths (logout, 401/403): what the event handlers keep
  // between events belongs to the store and account that are gone - events
  // kept on a full disk, early acks, queued LID merges, LIDs asked, mappings.
  void clearIngestState();

  static ingest::WriteGuard::Limits guardLimits(const ClientOptions& o) {
    ingest::WriteGuard::Limits l;
    l.retry = std::chrono::milliseconds(o.storageRetryMs);
    return l;
  }
  ingest::WriteGuard guard_{[this](const std::string& error) { storageEvent(error); }, guardLimits(options_)};
  std::mutex mergeMtx_;
  std::vector<std::pair<std::string, std::string>> pendingMerges_;
  std::mutex ackMtx_;
  std::deque<std::pair<std::string, std::string>> earlyAcks_;  // id, error ("" = acked)
};

}  // namespace wacore
