#pragma once

// A chat's media tab (plan U4, design §4.4): WhatsApp 2.16's groups of the
// grid by time - MediaTabView.Item.GetGroupingKey: within two days "recent",
// within a week "this week", the same month within 31 days "this month", a
// month name within a year, else the year. 2.16 compared only the month,
// not the year: October a year ago falls to its year, and so it does here.
// The words are the UI's (GroupingRecent... and DateTimeFormatter); only the
// choice is here, testable.
//
// And the list's changes by id (Sup's ChatMediaModel re-reads the whole list
// while sup.db changes; the WinRT grid keeps its scroll and containers only
// when the items change in place - the chat list's lesson, spec §7.3).
//
// Plain C++11, no WinRT.

#include <stdint.h>

#include <vector>

#include "Data/rows.h"

namespace sup { namespace data {

enum class MediaGroup { Recent, ThisWeek, ThisMonth, Month, Year };

struct MediaGroupKey
{
    MediaGroup group;
    int month;  // 1..12, the media's (Month)
    int year;   // the media's (Month, Year)
};

// tsMs, nowMs: UTC ms; utcOffsetMs: the local zone's offset now.
MediaGroupKey mediaGroupKey(int64_t tsMs, int64_t nowMs, int64_t utcOffsetMs);

// Which ids of after are new, which of before are gone, and which stayed
// with other data (state, path, size...: a download finished).
struct MediaDiff
{
    std::vector<int64_t> added, removed, changed;
};
MediaDiff diffMedia(const std::vector<MediaRow> &before, const std::vector<MediaRow> &after);

}} // namespace sup::data
