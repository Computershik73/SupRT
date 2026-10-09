// The message store: what the app shows, kept in SQLite (store.db).
//
// BaileysCPP, like Baileys, keeps no chats or messages of its own: it hands
// them over as events (history sync, upserts, updates). This is where they
// land, and where the app's chat list and chat pages are read from.
#pragma once

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "message_view.h"

struct sqlite3;

namespace wacore {

class Stmt;

struct ChatPatch {
  std::string jid;
  std::optional<std::string> name;
  std::optional<int> unread;        // absolute
  bool markedUnread = false;        // "mark as unread": at least one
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
  explicit Store(const std::filesystem::path& file);
  ~Store();
  Store(const Store&) = delete;
  Store& operator=(const Store&) = delete;

  // Batches (history sync): one transaction for thousands of rows.
  class Batch {
   public:
    explicit Batch(Store& s);
    ~Batch();

   private:
    Store& s_;
  };

  // Returns true when the row is new.
  bool upsertMessage(const MessageRow& row, bool unread);
  void updateStatus(const std::string& chat, const std::string& id, int status);
  void markDeleted(const std::string& chat, const std::string& id);
  void editMessage(const std::string& chat, const std::string& id, const std::string& kind, const std::string& text);
  void setReaction(const std::string& chat, const std::string& id, const std::string& sender, const std::string& emoji);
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

  void upsertContact(const ContactPatch& patch);
  std::string displayName(const std::string& jid);

  void setGroup(const std::string& jid, const std::string& subject, const std::string& json);
  std::optional<std::pair<std::string, int64_t>> groupJson(const std::string& jid);  // json, fetched at

  std::string kvGet(const std::string& key);
  void kvSet(const std::string& key, const std::string& value);

  // JSON for the app.
  std::string chatsJson(bool archived, int offset, int limit, const std::string& search);
  std::string chatJson(const std::string& jid);
  std::string messagesJson(const std::string& chat, int64_t beforeTs, const std::string& beforeId, int limit);
  std::string messageJson(const std::string& chat, const std::string& id);
  std::string contactJson(const std::string& jid);
  // People with a phone number: those the phone's address book names first,
  // then everyone else we know a WhatsApp name of.
  std::string contactsJson(const std::string& search);

  void wipe();

 private:
  void exec(const char* sql);
  void migrate();
  void writeChat(Stmt& st, Json& j);
  void writeMessage(Stmt& st, Json& j);
  void refreshLast(const std::string& chat);
  void repairLastMessages();

  std::recursive_mutex mtx_;
  sqlite3* db_ = nullptr;
};

}  // namespace wacore
