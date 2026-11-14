#pragma once

// The call log's rows (voip spec §3.5, 2.16's CallHistoryList): calls one
// after another with the same person, all missed or none, on the same local
// day, are one row with their count - CallRecord.CoalesceRecords. Its
// subtitle's word is CallLogItemViewModel.GetSubtitle's for the latest call:
// an incoming one we declined reads "incoming" (2.16 had no word for it),
// ours never answered "outgoing" unless we hung it up ("cancelled"). The
// missed calls the main page's title counts are those after the call log was
// last looked at (2.16's Settings.LastSeenMissedCallTimeUtc).
//
// Plain C++11, no WinRT.

#include <stddef.h>
#include <stdint.h>

#include <vector>

#include "Data/rows.h"

namespace sup { namespace data {

struct CallGroup
{
    size_t first;  // rows[first], the latest of the group
    size_t count;
};

// rows newest first (readCalls); utcOffsetMs: where local days begin.
std::vector<CallGroup> coalesceCalls(const std::vector<CallRow> &rows, int64_t utcOffsetMs);

// The resw key of the subtitle's word.
const char *callLogKindKey(const CallRow &latest);

// The arrow of one call in an opened group (modern Metro §6.2): ours out,
// theirs in, theirs never answered missed (a declined one is in).
enum class CallArrow { In, Out, Missed };
CallArrow callArrow(const CallRow &c);

// Missed calls later than sinceMs.
int missedCallsSince(const std::vector<CallRow> &rows, int64_t sinceMs);

}} // namespace sup::data
