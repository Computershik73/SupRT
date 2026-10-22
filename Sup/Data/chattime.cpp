#include "Data/chattime.h"

namespace sup { namespace data {

namespace {

const int64_t kHour = 3600 * 1000;
const int64_t kDay = 24 * kHour;

// floor, not truncation: days before 1970 stay apart from those after it.
int64_t localDay(int64_t ms, int64_t utcOffsetMs)
{
    const int64_t t = ms + utcOffsetMs;
    return t >= 0 ? t / kDay : -((-t + kDay - 1) / kDay);
}

} // namespace

ChatTimeStyle chatTimeStyle(int64_t tsMs, int64_t nowMs, int64_t utcOffsetMs)
{
    if (tsMs <= 0)
        return ChatTimeStyle::None;
    const int64_t ago = nowMs - tsMs;
    if (ago < -kDay)
        return ChatTimeStyle::FullDate;
    const int64_t span = ago < 0 ? -ago : ago;
    if (span < 10 * kHour || (span < kDay && localDay(tsMs, utcOffsetMs) == localDay(nowMs, utcOffsetMs)))
        return ChatTimeStyle::Time;
    if (span < 6 * kDay)
        return ChatTimeStyle::Weekday;
    if (span < 31 * kDay)
        return ChatTimeStyle::ShortDate;
    return ChatTimeStyle::FullDate;
}

int64_t untilNextLocalDay(int64_t nowMs, int64_t utcOffsetMs)
{
    return (localDay(nowMs, utcOffsetMs) + 1) * kDay - utcOffsetMs - nowMs;
}

}} // namespace sup::data
