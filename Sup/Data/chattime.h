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

// ms from nowMs to the next local midnight (a full day when it is midnight):
// when "today" ends and the list's times must be made again.
int64_t untilNextLocalDay(int64_t nowMs, int64_t utcOffsetMs);

}} // namespace sup::data
