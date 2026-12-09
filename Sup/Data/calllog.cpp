#include "Data/calllog.h"

namespace sup { namespace data {

namespace {

const int64_t kDay = 24LL * 3600 * 1000;

int64_t localDay(int64_t tsMs, int64_t utcOffsetMs)
{
    const int64_t t = tsMs + utcOffsetMs;
    return t >= 0 ? t / kDay : (t - kDay + 1) / kDay;
}

bool sameGroup(const CallRow &a, const CallRow &b, int64_t utcOffsetMs)
{
    return a.jid == b.jid && (a.result == CallResult::Missed) == (b.result == CallResult::Missed) &&
           localDay(a.ts, utcOffsetMs) == localDay(b.ts, utcOffsetMs);
}

} // namespace

std::vector<CallGroup> coalesceCalls(const std::vector<CallRow> &rows, int64_t utcOffsetMs)
{
    std::vector<CallGroup> groups;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (!groups.empty() && sameGroup(rows[i - 1], rows[i], utcOffsetMs))
        {
            ++groups.back().count;
            continue;
        }
        CallGroup g;
        g.first = i;
        g.count = 1;
        groups.push_back(g);
    }
    return groups;
}

const char *callLogKindKey(const CallRow &latest)
{
    if (latest.fromMe)
        return latest.result == CallResult::Cancelled ? "CallLogItemCanceled" : "CallLogItemOutgoing";
    return latest.result == CallResult::Missed ? "CallLogItemMissedCall" : "CallLogItemIncoming";
}

CallArrow callArrow(const CallRow &c)
{
    if (c.fromMe)
        return CallArrow::Out;
    return c.result == CallResult::Missed ? CallArrow::Missed : CallArrow::In;
}

int missedCallsSince(const std::vector<CallRow> &rows, int64_t sinceMs)
{
    int n = 0;
    for (size_t i = 0; i < rows.size(); ++i)
        if (!rows[i].fromMe && rows[i].result == CallResult::Missed && rows[i].ts > sinceMs)
            ++n;
    return n;
}

}} // namespace sup::data
