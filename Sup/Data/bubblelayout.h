#pragma once

// Where a message bubble sits and what it carries - WhatsApp 2.16's
// MessageViewModel (WhatsApp/WhatsApp/MessageViewModel.cs):
// ProcessIndividualChatMessagesGrouping / ProcessGroupChatMessagesGrouping
// join a run of messages from one side (1:1) or one author (group) - the first
// is Top, the last Bottom, the rest Middle, a lone one None; and from that
// position BubbleMargin, ShouldShowTail, ShouldShowHeader and
// ViewPanelMargin.Top, its numbers x 0.8 (spec UI §3.1, §6.2).
//
// SupRT (2026-11-11): in a group, someone else's run keeps its tail at the
// bottom - on its last bubble, beside the author's picture (avatar) - as
// messengers do; 2.16 put it on the first, at the top. Its margins are then
// ours mirrored.
//
// Against WhatsApp: no MergedPosition - its LongMessageSplitter cut a long
// text into several bubbles for Silverlight's 2048 px texture limit, which
// WinRT does not have (plan U3); no starred-messages view (U5). Our own
// messages in a group carry no author (Sup stores none for them): they join
// as one author, as WhatsApp's own JID did; an incoming message without a
// known author never joins.
//
// Plain C++11, no WinRT.

#include <vector>

#include "Data/rows.h"

namespace sup { namespace data {

enum class Grouped { None, Top, Middle, Bottom };  // MessageViewModel.GroupingPosition

// One position per row; rows oldest first.
std::vector<Grouped> groupPositions(const std::vector<MessageRow> &rows, bool group);

struct BubbleLayout
{
    bool outgoing;       // on the right, WaDarkAccentBrush
    bool tail;           // the corner triangle: incoming at the top, ours at the bottom
    bool tailBelow;      // it is at the bottom (ours; a group's incoming, SupRT)
    bool avatar;         // the author's picture beside it (a group's incoming, the last of its run)
    bool header;         // the author's line (a group's incoming message, first of its run)
    double marginTop;    // BubbleMargin
    double marginBottom;
    double contentTop;   // ViewPanelMargin.Top: 0 under a header, else 9.6
};

BubbleLayout bubbleLayout(const MessageRow &r, Grouped g, bool group);

// The view inside a bubble (spec UI §6.2, MessageViewPanel.GetViewType 2.16
// with 2.18's revoked and stickers): by type, "deleted for everyone" first,
// and a text of one to three emoji alone is LargeEmoji (Data/emoji). Divider
// is the "N unread" line - no row has it, the UI model makes it.
enum class MessageKind
{
    Text, LargeEmoji, Image, Video, Audio, Voice, Document, Contact, Location, Sticker, Revoked, Unsupported, Divider,
    Call  // SupRT: a call among the messages (MessageRow.call), a band as the divider
};
MessageKind messageKind(const MessageRow &r);

// The menu's "delete for everyone" (Sup's MessageModel::actions, WhatsApp 2.18's
// CanRevoke): ours, on the server (sent at least), not deleted already, and
// younger than Sup's 60 hours (WhatsApp's own limit since 2018).
const int64_t kRevokeMs = 60 * 3600 * 1000LL;
bool canRevoke(const MessageRow &r, int64_t nowMs);

// Forwarding (2.16's ChooseRecipientAndForwardExisting / ForwardMessages_Click).
// What one forwarded message becomes: a text (SendText) or a file the core
// has (SendMedia, with an image's or a video's caption). Against 2.16: a
// voice note goes as audio (Sup's SendMedia sends no voice notes); places and
// contacts cannot go (no command sends them yet).
struct ForwardItem
{
    bool media;
    MsgType type;        // media: what SendMedia is told
    std::string path;    // media: the core's file
    std::string text;    // the text, or a media's caption
};
// The menu's "forward": a message of a kind that can go (downloaded or not).
bool canForward(const MessageRow &r);
// All of them in order (time, then id), or false and nothing when one cannot
// go - not that kind, or its file not downloaded: 2.16 refused them all with
// BadForward.
bool forwardPlan(const std::vector<MessageRow> &rows, std::vector<ForwardItem> *out);

}} // namespace sup::data
