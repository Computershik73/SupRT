#include "Data/bubblelayout.h"

#include <string>

namespace sup { namespace data {

namespace {

// The run a message belongs to: a side in 1:1 chats, an author in groups; ""
// joins nothing.
std::string runKey(const MessageRow &r, bool group)
{
    if (r.fromMe)
        return "\x01me";
    if (!group)
        return "\x01peer";
    return r.senderJid;
}

} // namespace

std::vector<Grouped> groupPositions(const std::vector<MessageRow> &rows, bool group)
{
    std::vector<Grouped> g(rows.size(), Grouped::None);
    std::string last;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const std::string key = runKey(rows[i], group);
        if (i > 0 && !key.empty() && key == last)
        {
            if (g[i - 1] == Grouped::None)
                g[i - 1] = Grouped::Top;
            else if (g[i - 1] == Grouped::Bottom)
                g[i - 1] = Grouped::Middle;
            g[i] = Grouped::Bottom;
        }
        last = key;
    }
    return g;
}

BubbleLayout bubbleLayout(const MessageRow &r, Grouped g, bool group)
{
    // WhatsApp's 4 and 12 between bubbles, x 0.8.
    const double joined = 3.2, apart = 9.6;
    BubbleLayout l;
    l.outgoing = r.fromMe;
    if (r.fromMe)
    {
        l.tail = g == Grouped::None || g == Grouped::Bottom;
        l.marginTop = g == Grouped::Bottom || g == Grouped::Middle ? joined : apart;
        l.marginBottom = 0;
    }
    else
    {
        l.tail = g == Grouped::None || g == Grouped::Top;
        l.marginTop = 0;
        l.marginBottom = g == Grouped::Top || g == Grouped::Middle ? joined : apart;
    }
    l.header = group && !r.fromMe && (g == Grouped::None || g == Grouped::Top);
    l.contentTop = l.header ? 0 : 9.6;
    return l;
}

}} // namespace sup::data
