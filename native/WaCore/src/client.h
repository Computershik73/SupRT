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
