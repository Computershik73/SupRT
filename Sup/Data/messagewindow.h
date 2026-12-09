#pragma once

// One chat's messages as the UI holds them - Sup's MessageModel window
// (sup/src/client/messagemodel.cpp): the latest 50 on open, 50 older at a
// time from the list's far end, changes by seq; when nothing older is
// stored, the phone is asked (FetchHistory, at most every 10 s) and what it
// sends lands on top as a change. Only new messages bound it: past 500, the
// oldest fall out (and "at start" is no longer true) - not while the list is
// away from its bottom (holdOldest, modern Metro M3).
//
// Sup emitted Qt signals; here each apply* returns the operations it made, in
// the window's own order (oldest first, as Sup's, so a diff with MeeGo stays
// readable): the UI model maps them onto its newest-first list for the
// inverted ListView. Downloads, thumbnails and progress are not here - they
// are the UI model's (ViewModels/MessageModel), as they hold no rows.
//
// Plain C++11, no WinRT.

#include <stdint.h>

#include <vector>

#include "Data/rows.h"

namespace sup { namespace data {

struct WindowOp
{
    enum Kind { Reset, Insert, Remove, Update };
    Kind kind;
    int index;  // into rows(), oldest first
    int count;
};

class MessageWindow
{
public:
    static const int kPage = 50;
    static const int kMaxRows = 500;
    static const int64_t kPhoneAskEveryMs = 10000;

    MessageWindow();

    const std::vector<MessageRow> &rows() const { return _rows; }
    int64_t seq() const { return _seq; }
    int64_t epoch() const { return _epoch; }
    int64_t chatId() const { return _chatId; }
    bool atStart() const { return _atStart; }
    int indexOf(int64_t id) const;  // -1: not in the window

    // A new window: one Reset.
    void applyLatest(const MessagesResult &r, std::vector<WindowOp> *ops);
    // false: another epoch or chat (a logout, a chat recreated) - the caller
    // starts again with a query for the latest.
    bool applyOlder(const MessagesResult &r, std::vector<WindowOp> *ops);
    bool applyChanged(const MessagesResult &r, std::vector<WindowOp> *ops);

    // Modern Metro M3: while the list is away from its bottom (a quote or a
    // search read far back), new messages do not push the oldest out - the
    // one being read stayed there; the bound comes back with the next change
    // after the list is at its bottom again.
    void holdOldest(bool on) { _holdOldest = on; }

    // What the list's far end should do now: read the next page, ask the
    // phone for older ones (and remember when), or nothing.
    enum class Older { Query, AskPhone, Nothing };
    Older nextOlder(int64_t nowMs);

private:
    std::vector<MessageRow> _rows;  // oldest first
    int64_t _seq;
    int64_t _epoch;
    int64_t _chatId;
    int64_t _phoneAskedAt;          // ms, the last AskPhone
    bool _atStart;
    bool _holdOldest;
};

}} // namespace sup::data
