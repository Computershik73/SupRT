#pragma once

// Which kind of time a chat row shows - WhatsApp 2.18's rule for the chat list
// (DateTimeUtils.Format with SameDayOnly, spec §8.7): within 10 hours, or the
// same local day and within 24, the time; within 6 days the weekday; within 31
// days a short date; otherwise the full date. More than a day ahead (a phone
// clock gone wrong) is the full date. The words are DateTimeFormatter's, on
// the UI (Services/Format): only the choice is here, testable.
//
// Plain C++11, no WinRT.

#include <stdint.h>

namespace sup { namespace data {

enum class ChatTimeStyle { None, Time, Weekday, ShortDate, FullDate };

// tsMs, nowMs: ms since the epoch, UTC; utcOffsetMs: the local zone's offset
// now (positive east of Greenwich), which says where local days begin.
ChatTimeStyle chatTimeStyle(int64_t tsMs, int64_t nowMs, int64_t utcOffsetMs);

// A bubble's time - DateTimeUtils.FormatCompact(t, TimeDisplay.Always) of
// its footer (2.16 has no day separators, spec UI §6.2): the same choice as
// the list's, and the time after any date ("Mon 12:34").
struct BubbleTimeStyle
{
    ChatTimeStyle date;
    bool withTime;  // a time after the date
};
BubbleTimeStyle bubbleTimeStyle(int64_t tsMs, int64_t nowMs, int64_t utcOffsetMs);

// "last seen ..." - DateTimeUtils.FormatLastSeen: today / yesterday at a time
// (within two days, by local day), else the list's choice with the time up
// to a month back (TimeDisplay.SameMonthOnly).
enum class LastSeenDay { Other, Today, Yesterday };
struct LastSeenStyle
{
    LastSeenDay day;
    ChatTimeStyle date;  // LastSeenDay::Other
    bool withTime;
};
LastSeenStyle lastSeenStyle(int64_t tsMs, int64_t nowMs, int64_t utcOffsetMs);

// "muted until ..." - DateTimeUtils.FormatMuteEndTime 2.16: today's or
// tomorrow's time within two days, else the full date and time. Sup mutes for
// ever too (muted_until -1), which 2.16 could not.
enum class MuteEnd { Forever, Today, Tomorrow, Full };
MuteEnd muteEndStyle(int64_t endMs, int64_t nowMs, int64_t utcOffsetMs);

// The local day of ms: days since 1970-01-01 in the zone (floor), and its
// calendar date - what the feed's day titles and the media tab group by.
int64_t localDay(int64_t ms, int64_t utcOffsetMs);
struct CivilDate
{
    int year, month, day;
};
CivilDate localDate(int64_t ms, int64_t utcOffsetMs);

// A day's title over its first message (modern Metro M3, the artifact's
// ".day": "today", "yesterday", "12 november"): the weekday within a week, the
// date without its year in this year, with it before.
enum class DayTitleStyle { Today, Yesterday, Weekday, Date, DateYear };
DayTitleStyle dayTitleStyle(int64_t tsMs, int64_t nowMs, int64_t utcOffsetMs);

// ms from nowMs to the next local midnight (a full day when it is midnight):
// when "today" ends and the list's times must be made again.
int64_t untilNextLocalDay(int64_t nowMs, int64_t utcOffsetMs);

}} // namespace sup::data
