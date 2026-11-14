#include "Data/mediagroup.h"

#include <map>

#include "Data/chattime.h"

namespace sup { namespace data {

namespace {

const int64_t kDayMs = 24 * 3600 * 1000LL;

bool sameData(const MediaRow &a, const MediaRow &b)
{
    return a.ts == b.ts && a.type == b.type && a.path == b.path && a.caption == b.caption && a.state == b.state
        && a.width == b.width && a.height == b.height && a.duration == b.duration && a.size == b.size
        && a.senderName == b.senderName;
}

} // namespace

MediaGroupKey mediaGroupKey(int64_t tsMs, int64_t nowMs, int64_t utcOffsetMs)
{
    const CivilDate t = localDate(tsMs, utcOffsetMs);
    const CivilDate now = localDate(nowMs, utcOffsetMs);
    const int64_t span = nowMs - tsMs;
    MediaGroupKey k;
    k.month = t.month;
    k.year = t.year;
    const bool sameMonth = t.month == now.month;
    if (span < 2 * kDayMs)
        k.group = MediaGroup::Recent;
    else if (span < 7 * kDayMs)
        k.group = MediaGroup::ThisWeek;
    else if (sameMonth && span < 31 * kDayMs)
        k.group = MediaGroup::ThisMonth;
    else if (!sameMonth && span < 365 * kDayMs)
        k.group = MediaGroup::Month;
    else
        k.group = MediaGroup::Year;
    return k;
}

MediaDiff diffMedia(const std::vector<MediaRow> &before, const std::vector<MediaRow> &after)
{
    std::map<int64_t, const MediaRow *> old;
    for (size_t i = 0; i < before.size(); ++i)
        old[before[i].id] = &before[i];
    MediaDiff d;
    for (size_t i = 0; i < after.size(); ++i)
    {
        std::map<int64_t, const MediaRow *>::iterator it = old.find(after[i].id);
        if (it == old.end())
        {
            d.added.push_back(after[i].id);
            continue;
        }
        if (!sameData(*it->second, after[i]))
            d.changed.push_back(after[i].id);
        old.erase(it);
    }
    for (size_t i = 0; i < before.size(); ++i)
    {
        if (old.count(before[i].id) != 0)
            d.removed.push_back(before[i].id);
    }
    return d;
}

}} // namespace sup::data
