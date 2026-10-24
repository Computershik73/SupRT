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

BubbleTimeStyle bubbleTimeStyle(int64_t tsMs, int64_t nowMs, int64_t utcOffsetMs)
{
    BubbleTimeStyle s;
    s.date = chatTimeStyle(tsMs, nowMs, utcOffsetMs);
    s.withTime = s.date != ChatTimeStyle::None && s.date != ChatTimeStyle::Time;
    return s;
}

LastSeenStyle lastSeenStyle(int64_t tsMs, int64_t nowMs, int64_t utcOffsetMs)
{
    LastSeenStyle s;
    s.day = LastSeenDay::Other;
    s.date = chatTimeStyle(tsMs, nowMs, utcOffsetMs);
    s.withTime = s.date == ChatTimeStyle::Weekday || s.date == ChatTimeStyle::ShortDate;
    const int64_t span = nowMs > tsMs ? nowMs - tsMs : tsMs - nowMs;
    if (tsMs > 0 && span < 2 * kDay)
    {
        // WhatsApp compared DayOfYear (wrong across New Year); local days here.
        const int64_t days = localDay(nowMs, utcOffsetMs) - localDay(tsMs, utcOffsetMs);
        if (days == 0)
            s.day = LastSeenDay::Today;
        else if (days == 1)
            s.day = LastSeenDay::Yesterday;
    }
    return s;
}

MuteEnd muteEndStyle(int64_t endMs, int64_t nowMs, int64_t utcOffsetMs)
{
    if (endMs < 0)
        return MuteEnd::Forever;
    const int64_t span = endMs > nowMs ? endMs - nowMs : nowMs - endMs;
    const int64_t days = localDay(endMs, utcOffsetMs) - localDay(nowMs, utcOffsetMs);
    if (span < 2 * kDay && days == 0)
        return MuteEnd::Today;
    if (span < 2 * kDay && days == 1)
        return MuteEnd::Tomorrow;
    return MuteEnd::Full;
}

int64_t untilNextLocalDay(int64_t nowMs, int64_t utcOffsetMs)
{
    return (localDay(nowMs, utcOffsetMs) + 1) * kDay - utcOffsetMs - nowMs;
}

}} // namespace sup::data
