// What the daemon tells the person about new messages (spec §8, phase 3): one
// notification per chat, built on the writer thread right after the batch that
// brought the messages is applied, so title, unread count and text agree.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace sup::db {
class Db;
}

namespace sup::notify {

struct Alert {
    std::string jid;
    std::string title;    // the chat's name
    std::string body;     // the latest message; "Sender: text" in groups
    std::string avatar;   // the chat's picture (a file), "" none: the app's icon
    int64_t unread = 0;
    bool clear = false;   // the chat was read: its notification goes
};

// Alerts for chats with new incoming messages (muted and archived ones stay
// silent) and clears for chats read elsewhere.
std::vector<Alert> collect(db::Db &db, const std::vector<std::string> &notifyChats,
                           const std::vector<std::string> &readChats, int64_t nowMs);

// The chat on screen needs no notification while the UI is in front.
bool shouldShow(const Alert &a, bool uiForeground, const std::string &activeChat);

} // namespace sup::notify
