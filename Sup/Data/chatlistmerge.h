#pragma once

// The chat list catching up with sup.db (spec §7.3) - Sup's ChatListModel
// (pump/apply/upsert) without the model: what to ask the Reader for, and how
// an answer changes the list, as plain data the host tests replay.
//
// Two things broke before and shape this:
// - A query per Changed: a history sync sends ten a second, and Sup re-read
//   and re-merged the same chats over and over until the list stuttered. So
//   one query at a time (RefreshGate); Changed meanwhile only mark it dirty
//   and add hints, and the next query takes them all.
// - A Reset per change: the list lost its scroll position and rebuilt every
//   container. So a partial answer becomes ListOps - insert, remove, move,
//   update in place - applied one by one to the same items; only the first
//   load and a new epoch (logout, a recreated sup.db) replace the list.
//
// Plain C++11, no WinRT.

#include <stdint.h>

#include <set>
#include <vector>

#include "Data/rows.h"

namespace sup { namespace data {

// Shown in the list: not archived, with some activity (Sup's listed()).
bool chatListed(const ChatRow &r);
// The list's order: pinned first, then the latest activity, then the newer id.
bool chatBefore(const ChatRow &a, const ChatRow &b);
// A full answer as the list shows it.
std::vector<ChatRow> listedSorted(const std::vector<ChatRow> &rows);

// One change of the list. Insert, Remove, Update: at index; Move: the item at
// index taken out and put back at `to` (an index in the list without it, as
// RemoveAt + InsertAt see it). id: the chat's, to find its row after the merge.
struct ListOp
{
    enum Kind { Insert, Remove, Move, Update };
    Kind kind;
    int index;
    int to;
    int64_t id;
};

// Merges a partial answer (!r.full) into rows, kept sorted by chatBefore.
// Applied in order to a parallel list, the ops give the same order of ids. A
// row that stays where it was gets only an Update.
std::vector<ListOp> mergeChats(std::vector<ChatRow> *rows, const ChatsResult &r);

// The chats of a partial answer with news for WhatsApp 2.16's in-app banner
// (App's new-message alert -> InAppToast.ShowForMessage), checked against the
// rows listed before the merge: a later last message, not ours, more unread
// than before (a chat new to the list: any), not muted at nowMs. Channels
// and archived chats stay quiet (2.16 had neither to alert for). The
// answer's order.
std::vector<int64_t> newIncoming(const std::vector<ChatRow> &listed, const std::vector<ChatRow> &answer, int64_t nowMs);

struct RefreshRequest
{
    bool full;                    // every chat: since is -1, no hints
    int64_t since;                // chats with seq > since ...
    std::vector<int64_t> hints;   // ... and these ids (a hint not found comes back in gone)
};

// When the chat list asks the Reader, and what an answer means. UI thread only.
class RefreshGate
{
public:
    enum Outcome { Replace, Merge, Discard };

    RefreshGate();

    // The next query reads everything.
    void reload();
    // A Changed frame (or a nudge: seq() + 1, no chats).
    void onChanged(int64_t seq, const std::vector<int64_t> &chats);
    // The query to run now; false while one runs or when nothing is new.
    bool take(RefreshRequest *out);
    // The running query answered. Replace: a full list, take it as it is;
    // Merge: mergeChats; Discard: another epoch's ids - a full reload follows.
    Outcome finished(const ChatsResult &r);
    // The running query failed (no sup.db yet, a read error): the gate is free
    // again, its hints kept; the next Changed asks again.
    void failed();

    int64_t seq() const { return _seq; }
    int64_t epoch() const { return _epoch; }

private:
    int64_t _seq;
    int64_t _epoch;               // -1: nothing loaded yet
    bool _busy;
    bool _dirty;
    bool _full;
    std::set<int64_t> _hints;
    std::vector<int64_t> _asked;  // the running query's hints, back to _hints if it fails
};

}} // namespace sup::data
