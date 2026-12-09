#pragma once

// Who types in which chat, for the chat list's "typing..." (modern Metro
// §6.1). The core broadcasts every Presence it gets (CoreHost hooks), not
// only the open chat's, so the list hears them all. "paused" or
// "available" may never come - the peer's phone left the network - so a
// state lapses by itself after 25 s without news, as ChatPage's own timer
// (kTypingTicks) has it.
//
// Plain C++11, no WinRT.

#include <stdint.h>

#include <map>
#include <string>
#include <vector>

namespace sup { namespace data {

struct TypingState
{
    std::string participant;  // a group's typist; "" in a 1:1 chat
    bool recording;           // a voice note, not text
    TypingState() : recording(false) {}
};

class TypingBook
{
public:
    static const int64_t kLapseMs = 25000;

    // true when what stateOf(jid) gives changed.
    bool onPresence(const std::string &jid, const std::string &participant, const std::string &state, int64_t nowMs);
    // false: nobody types in jid (or it lapsed).
    bool stateOf(const std::string &jid, int64_t nowMs, TypingState *out) const;
    // The chats whose state lapsed by nowMs, forgotten.
    std::vector<std::string> expire(int64_t nowMs);
    bool empty() const { return _chats.empty(); }

private:
    struct Entry
    {
        TypingState state;
        int64_t since;
    };
    std::map<std::string, Entry> _chats;
};

}} // namespace sup::data
