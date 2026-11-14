#include "Data/bubblelayout.h"

#include <algorithm>
#include <string>

#include "Data/chattime.h"
#include "Data/emoji.h"
#include "Data/utf.h"

namespace sup { namespace data {

namespace {

// The run a message belongs to: a side in 1:1 chats, an author in groups; ""
// joins nothing.
std::string runKey(const MessageRow &r, bool group)
{
    if (r.call)
        return std::string();  // a band: no run goes through it
    if (r.fromMe)
        return "\x01me";
    if (!group)
        return "\x01peer";
    return r.senderJid;
}

} // namespace

std::vector<Grouped> groupPositions(const std::vector<MessageRow> &rows, bool group, const std::vector<bool> *breaks)
{
    std::vector<Grouped> g(rows.size(), Grouped::None);
    std::string last;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const std::string key = runKey(rows[i], group);
        if (i > 0 && !key.empty() && key == last && !(breaks && i < breaks->size() && (*breaks)[i]))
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
    // Modern Metro: the artifact's 3 px within a run and 3 + 6 px after it, x 1.6.
    const double joined = 4.8, apart = 14.4;
    BubbleLayout l;
    l.outgoing = r.fromMe;
    l.tailBelow = r.fromMe || group;
    l.tail = l.tailBelow ? g == Grouped::None || g == Grouped::Bottom : g == Grouped::None || g == Grouped::Top;
    // The gap is above a bubble on both sides. 2.16 put an incoming one's under
    // it: ours followed by theirs then stood with no gap at all, theirs
    // followed by ours with two (the phone, 2026-11-14: photos of both sides
    // stuck together).
    l.marginTop = g == Grouped::Bottom || g == Grouped::Middle ? joined : apart;
    l.marginBottom = 0;
    l.avatar = group && !r.fromMe && l.tail;
    l.header = group && !r.fromMe && (g == Grouped::None || g == Grouped::Top);
    l.contentTop = l.header ? 0 : 8;
    return l;
}

std::vector<bool> dayStarts(const std::vector<MessageRow> &rows, int64_t utcOffsetMs)
{
    std::vector<bool> d(rows.size(), false);
    for (size_t i = 0; i < rows.size(); ++i)
        d[i] = i == 0 || localDay(rows[i].ts, utcOffsetMs) != localDay(rows[i - 1].ts, utcOffsetMs);
    return d;
}

namespace {

bool albumJoins(const MessageRow &a, const MessageRow &b)
{
    return a.album == b.album && a.fromMe == b.fromMe && a.senderJid == b.senderJid;
}

bool albumPiece(const MessageRow &r)
{
    return !r.call && !r.album.empty() && !(r.flags & kRevoked) && (r.type == MsgType::Image || r.type == MsgType::Video);
}

} // namespace

void foldAlbumPlaces(const std::vector<AlbumRole> &roles, std::vector<Grouped> *grouped, std::vector<bool> *days)
{
    size_t first = 0;
    for (size_t i = 0; i < roles.size() && i < grouped->size() && i < days->size(); ++i)
    {
        if (roles[i] == AlbumRole::None)
            continue;
        if (i == 0 || roles[i - 1] == AlbumRole::None || roles[i - 1] == AlbumRole::Head)
            first = i;  // an album begins here
        if (roles[i] != AlbumRole::Head)
            continue;
        const Grouped start = (*grouped)[first];
        const bool starts = start == Grouped::None || start == Grouped::Top;
        const bool ends = (*grouped)[i] == Grouped::None || (*grouped)[i] == Grouped::Bottom;
        (*grouped)[i] = starts ? (ends ? Grouped::None : Grouped::Top) : (ends ? Grouped::Bottom : Grouped::Middle);
        bool day = false;
        for (size_t k = first; k <= i; ++k)
            day = day || (*days)[k];
        (*days)[i] = day;
    }
}

std::vector<AlbumRole> albumRoles(const std::vector<MessageRow> &rows, size_t minCount)
{
    std::vector<AlbumRole> a(rows.size(), AlbumRole::None);
    size_t i = 0;
    while (i < rows.size())
    {
        size_t end = i + 1;
        if (albumPiece(rows[i]))
            while (end < rows.size() && albumPiece(rows[end]) && albumJoins(rows[i], rows[end]))
                ++end;
        if (end - i >= minCount)
        {
            for (size_t k = i; k + 1 < end; ++k)
                a[k] = AlbumRole::Member;
            a[end - 1] = AlbumRole::Head;
        }
        i = end;
    }
    return a;
}

MessageKind messageKind(const MessageRow &r)
{
    if (r.call)
        return MessageKind::Call;
    if (r.flags & kRevoked)
        return MessageKind::Revoked;
    switch (r.type)
    {
    case MsgType::Text: return largeEmojiCount(utf16(r.text)) > 0 ? MessageKind::LargeEmoji : MessageKind::Text;
    case MsgType::Image: return MessageKind::Image;
    case MsgType::Video: return MessageKind::Video;
    case MsgType::Audio: return MessageKind::Audio;
    case MsgType::Voice: return MessageKind::Voice;
    case MsgType::Document: return MessageKind::Document;
    case MsgType::Sticker: return MessageKind::Sticker;
    case MsgType::Location: return MessageKind::Location;
    case MsgType::Contact: return MessageKind::Contact;
    default: return MessageKind::Unsupported;  // polls, and what Sup does not know
    }
}

}} // namespace sup::data

namespace sup { namespace data {

bool canRevoke(const MessageRow &r, int64_t nowMs)
{
    return r.fromMe && r.status >= MsgStatus::ServerAck && !(r.flags & kRevoked) && nowMs - r.ts < kRevokeMs;
}

bool canForward(const MessageRow &r)
{
    if (r.flags & kRevoked)
        return false;
    switch (r.type) {
    case MsgType::Text:
        return true;
    case MsgType::Image: case MsgType::Video: case MsgType::Audio: case MsgType::Voice:
    case MsgType::Document: case MsgType::Sticker:
        return r.hasMedia;
    default:
        return false;  // places, contacts, polls, the unknown: nothing sends them
    }
}

bool forwardPlan(const std::vector<MessageRow> &rows, std::vector<ForwardItem> *out)
{
    out->clear();
    std::vector<const MessageRow *> sorted;
    for (size_t i = 0; i < rows.size(); ++i) {
        const MessageRow &r = rows[i];
        if (!canForward(r) || (r.type != MsgType::Text && (r.mediaState != MediaState::Done || r.mediaPath.empty())))
            return false;
        sorted.push_back(&r);
    }
    if (sorted.empty())
        return false;
    std::stable_sort(sorted.begin(), sorted.end(), [](const MessageRow *a, const MessageRow *b) {
        return a->ts != b->ts ? a->ts < b->ts : a->id < b->id;
    });
    for (size_t i = 0; i < sorted.size(); ++i) {
        const MessageRow &r = *sorted[i];
        ForwardItem item;
        item.media = r.type != MsgType::Text;
        item.type = r.type == MsgType::Voice ? MsgType::Audio : r.type;
        if (item.media)
            item.path = r.mediaPath;
        // A caption goes with a picture or a video; a document's text is its name.
        if (!item.media || r.type == MsgType::Image || r.type == MsgType::Video)
            item.text = r.text;
        out->push_back(item);
    }
    return true;
}

}} // namespace sup::data
