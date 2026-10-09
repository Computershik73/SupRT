// One WhatsApp account: the connection loop around BaileysCPP's socket, the
// translation of its events into the store and app events, and the actions
// the app asks for.
#pragma once

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "baileys.h"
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
  bool markOnline = true;
};

class Client {
 public:
  Client(std::filesystem::path dataDir, ClientOptions options);
  ~Client();
  Client(const Client&) = delete;
  Client& operator=(const Client&) = delete;

  void start();
  void stop();
  void reconnectNow();
  void logout();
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
  void onContacts(const std::vector<wa::Contact>& contacts);
  void onGroups(const std::vector<wa::GroupMetadata>& groups);
  void onPresence(const wa::PresenceUpdate& p);
  void onCalls(const wa::CallUpdate& c);
  void afterOpen(Socket& s);

  // JIDs: chats are keyed by phone-number JIDs when the LID is known
  std::string normalize(const std::string& jid, const std::string& alt = {});
  void rememberLid(const std::string& lid, const std::string& pn);
  std::string chatOf(const wa::WAMessageKey& key);
  bool isMe(const std::string& jid);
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
  std::vector<std::thread> tasks_;  // background work of the current connection

  std::thread runner_;
  std::mutex runMtx_;
  std::condition_variable runCv_;
  bool stopping_ = false;
  bool wakeUp_ = false;
  std::atomic<bool> running_{false};

  // The server's clock minus ours, from the login answer (<success t=…>): our
  // own messages are stamped with it, or a phone whose clock is behind sorts
  // them above the replies they got.
  std::atomic<int64_t> serverOffsetMs_{0};
  int64_t serverNow() const { return (nowMs() + serverOffsetMs_.load()) / 1000; }

  std::mutex lidMtx_;
  std::map<std::string, std::string> lidToPn_;  // user@lid -> user@s.whatsapp.net

  std::mutex groupMtx_;
  std::map<std::string, wa::GroupMetadata> groups_;

  std::mutex downloadMtx_;
  std::set<std::string> downloading_;
  std::condition_variable downloadCv_;
};

}  // namespace wacore
