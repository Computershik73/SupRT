#include "Data/mediagroup.h"

#include <map>

namespace sup { namespace data {

namespace {

const int64_t kDayMs = 24 * 3600 * 1000LL;

struct Civil
{
    int year, month, day;
};

// Days since 1970-01-01 to the calendar date (H. Hinnant's civil_from_days).
Civil civilFromDays(int64_t z)
{
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const int64_t doe = z - era * 146097;
    const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int64_t mp = (5 * doy + 2) / 153;
    Civil c;
    c.day = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
    c.month = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
    c.year = static_cast<int>(yoe + era * 400 + (c.month <= 2 ? 1 : 0));
    return c;
}

Civil localDate(int64_t ms, int64_t utcOffsetMs)
{
    const int64_t local = ms + utcOffsetMs;
    const int64_t day = local >= 0 ? local / kDayMs : (local - kDayMs + 1) / kDayMs;
    return civilFromDays(day);
}

bool sameData(const MediaRow &a, const MediaRow &b)
{
    return a.ts == b.ts && a.type == b.type && a.path == b.path && a.caption == b.caption && a.state == b.state
        && a.width == b.width && a.height == b.height && a.duration == b.duration && a.size == b.size
        && a.senderName == b.senderName;
}

} // namespace

MediaGroupKey mediaGroupKey(int64_t tsMs, int64_t nowMs, int64_t utcOffsetMs)
{
    const Civil t = localDate(tsMs, utcOffsetMs);
    const Civil now = localDate(nowMs, utcOffsetMs);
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
