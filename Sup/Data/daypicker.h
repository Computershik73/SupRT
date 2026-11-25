#pragma once

// The chat's day picker (the user, 2026-11-23): a tap on a day's title shows
// the chat's months as the phone's jump list does (Settings' wide tiles), and
// a month opens in place into its days as square tiles (Start's alphabet).
// Only months and days with messages, oldest at the top as in the feed.
//
// A day is reached the way a quote is (MessageModel::RevealOlder: everything
// from its first message down to the window, at most kRevealMost): one farther
// than that is shown but cannot be opened - the list makes every row it holds,
// and thousands of rows are more than a phone takes.
//
// Plain C++11, no WinRT, host-tested (tst_data).

#include <stddef.h>
#include <stdint.h>
#include <vector>

#include "Data/chattime.h"
#include "Data/rows.h"

namespace sup { namespace data {

// A month of the picker: its days are days[first, end).
struct PickerMonth
{
    int year;
    int month;  // 1..12
    size_t first;
    size_t end;
};

// days: oldest first (readMessageDays).
std::vector<PickerMonth> pickerMonths(const std::vector<MessageDay> &days);

// The calendar date of a local day.
CivilDate pickerDate(int64_t day);

// Which days can be opened: the messages from a day's first to the newest,
// less the windowCount the window holds (its newest ones), are within most.
std::vector<bool> pickerReach(const std::vector<MessageDay> &days, int windowCount, int most);

// The month holding day, else the last before it, else the first (0 for none).
size_t pickerMonthOf(const std::vector<PickerMonth> &months, const std::vector<MessageDay> &days, int64_t day);

}} // namespace sup::data
