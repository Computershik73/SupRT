#include "Data/typing.h"

namespace sup { namespace data {

bool TypingBook::onPresence(const std::string &jid, const std::string &participant, const std::string &state, int64_t nowMs)
{
    const bool composing = state == "composing", recording = state == "recording";
    std::map<std::string, Entry>::iterator it = _chats.find(jid);
    if (!composing && !recording)
    {
        if (it == _chats.end())
            return false;
        _chats.erase(it);
        return true;
    }
    Entry e;
    e.state.participant = participant;
    e.state.recording = recording;
    e.since = nowMs;
    const bool same = it != _chats.end() && it->second.state.participant == participant &&
                      it->second.state.recording == recording;
    _chats[jid] = e;
    return !same;
}

bool TypingBook::stateOf(const std::string &jid, int64_t nowMs, TypingState *out) const
{
    std::map<std::string, Entry>::const_iterator it = _chats.find(jid);
    if (it == _chats.end() || nowMs - it->second.since >= kLapseMs)
        return false;
    *out = it->second.state;
    return true;
}

std::vector<std::string> TypingBook::expire(int64_t nowMs)
{
    std::vector<std::string> gone;
    for (std::map<std::string, Entry>::iterator it = _chats.begin(); it != _chats.end();)
    {
        if (nowMs - it->second.since >= kLapseMs)
        {
            gone.push_back(it->first);
            _chats.erase(it++);
        }
        else
        {
            ++it;
        }
    }
    return gone;
}

}} // namespace sup::data
