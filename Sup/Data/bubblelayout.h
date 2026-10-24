#pragma once

// Where a message bubble sits and what it carries - WhatsApp 2.16's
// MessageViewModel (WhatsApp/WhatsApp/MessageViewModel.cs):
// ProcessIndividualChatMessagesGrouping / ProcessGroupChatMessagesGrouping
// join a run of messages from one side (1:1) or one author (group) - the first
// is Top, the last Bottom, the rest Middle, a lone one None; and from that
// position BubbleMargin, ShouldShowTail, ShouldShowHeader and
// ViewPanelMargin.Top, its numbers x 0.8 (spec UI §3.1, §6.2).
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
    bool header;         // the author's line (a group's incoming message, first of its run)
    double marginTop;    // BubbleMargin
    double marginBottom;
    double contentTop;   // ViewPanelMargin.Top: 0 under a header, else 9.6
};

BubbleLayout bubbleLayout(const MessageRow &r, Grouped g, bool group);

}} // namespace sup::data
