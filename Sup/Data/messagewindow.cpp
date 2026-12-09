#include "Data/messagewindow.h"

namespace sup { namespace data {

namespace {

// Sup's order of a chat: by time, then by id.
bool before(const MessageRow &a, const MessageRow &b)
{
    return a.ts < b.ts || (a.ts == b.ts && a.id < b.id);
}

WindowOp op(WindowOp::Kind kind, int index, int count)
{
    WindowOp o;
    o.kind = kind;
    o.index = index;
    o.count = count;
    return o;
}

} // namespace

MessageWindow::MessageWindow() : _seq(0), _epoch(-1), _chatId(0), _phoneAskedAt(-kPhoneAskEveryMs), _atStart(false), _holdOldest(false)
{
}

int MessageWindow::indexOf(int64_t id) const
{
    for (int i = static_cast<int>(_rows.size()) - 1; i >= 0; --i)  // changes are mostly recent
    {
        if (_rows[i].id == id)
            return i;
    }
    return -1;
}

void MessageWindow::applyLatest(const MessagesResult &r, std::vector<WindowOp> *ops)
{
    _rows = r.rows;
    _chatId = r.chatId;
    _seq = r.seq;
    _epoch = r.epoch;
    _atStart = r.reachedStart;
    ops->push_back(op(WindowOp::Reset, 0, static_cast<int>(_rows.size())));
}

bool MessageWindow::applyOlder(const MessagesResult &r, std::vector<WindowOp> *ops)
{
    if (r.epoch != _epoch || r.chatId != _chatId)
        return false;
    if (!r.rows.empty())
    {
        _rows.insert(_rows.begin(), r.rows.begin(), r.rows.end());
        ops->push_back(op(WindowOp::Insert, 0, static_cast<int>(r.rows.size())));
    }
    _atStart = r.reachedStart;
    return true;
}

bool MessageWindow::applyChanged(const MessagesResult &r, std::vector<WindowOp> *ops)
{
    if (r.epoch != _epoch || r.chatId != _chatId)
        return false;
    for (size_t i = 0; i < r.rows.size(); ++i)
    {
        const MessageRow &row = r.rows[i];
        const int at = indexOf(row.id);
        if (row.flags & kHidden)  // deleted for me
        {
            if (at >= 0)
            {
                _rows.erase(_rows.begin() + at);
                ops->push_back(op(WindowOp::Remove, at, 1));
            }
            continue;
        }
        if (at >= 0)
        {
            _rows[at] = row;
            ops->push_back(op(WindowOp::Update, at, 1));
            continue;
        }
        // Older than the window: it shows up when scrolled to.
        if (!_rows.empty() && before(row, _rows.front()) && !_atStart)
            continue;
        int pos = static_cast<int>(_rows.size());
        while (pos > 0 && before(row, _rows[pos - 1]))
            --pos;
        _rows.insert(_rows.begin() + pos, row);
        ops->push_back(op(WindowOp::Insert, pos, 1));
    }
    // Keep the window bounded: new messages push the oldest out.
    if (static_cast<int>(_rows.size()) > kMaxRows && !_holdOldest)
    {
        const int drop = static_cast<int>(_rows.size()) - kMaxRows;
        _rows.erase(_rows.begin(), _rows.begin() + drop);
        ops->push_back(op(WindowOp::Remove, 0, drop));
        _atStart = false;
    }
    if (r.seq > _seq)
        _seq = r.seq;
    return true;
}

MessageWindow::Older MessageWindow::nextOlder(int64_t nowMs)
{
    if (_rows.empty())
        return Older::Nothing;
    if (!_atStart)
        return Older::Query;
    // Everything stored is shown: the phone has the older ones.
    if (nowMs - _phoneAskedAt < kPhoneAskEveryMs)
        return Older::Nothing;
    _phoneAskedAt = nowMs;
    return Older::AskPhone;
}

}} // namespace sup::data
