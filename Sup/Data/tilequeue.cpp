#include "Data/tilequeue.h"

namespace sup { namespace data {

void TileQueue::want(const std::vector<TileKey> &keys, int64_t nowMs)
{
    for (std::map<TileKey, int64_t>::iterator i = _failed.begin(); i != _failed.end();)
    {
        if (nowMs - i->second >= kRetryMs)
            _failed.erase(i++);
        else
            ++i;
    }
    _waiting.clear();
    for (size_t i = 0; i < keys.size(); ++i)
    {
        if (_flying.count(keys[i]) == 0 && _failed.count(keys[i]) == 0)
            _waiting.push_back(keys[i]);
    }
}

bool TileQueue::next(TileKey *key)
{
    if (_waiting.empty())
        return false;
    *key = _waiting.front();
    _waiting.erase(_waiting.begin());
    _flying.insert(*key);
    return true;
}

void TileQueue::done(const TileKey &key, bool ok, int64_t nowMs)
{
    _flying.erase(key);
    if (!ok)
        _failed[key] = nowMs;
}

}} // namespace sup::data
