//
// mediabutton.h
// Which round button a media message shows (bubble parts design §4): one
// rule for every view that has one - a photo, a video, an album's tile, a
// document, an audio file - so the views do not each decide it again (they
// did: the photo hid it while moving, the document only showed "download",
// the audio file kept its room). Plain C++11 here so the host tests pin it.
//
// A download under way shows "cancel" (protocol 23, CancelDownload); one
// cancelled shows "download" again, one that failed "retry". Ours while it
// is sent shows nothing: there is no command to stop or redo a send. A voice
// note has the same button as an audio file (the user, 2026-11-17: its parts
// too); a sticker none.
//

#pragma once

#include "Data/rows.h"

namespace sup
{
    namespace data
    {
        enum class MediaButton { None, Download, Cancel, Retry, Play };

        // The file is on the phone: downloaded, or ours.
        bool mediaHere(const MessageRow &row);

        // moving: a transfer runs (MediaState::Loading, or the item's progress >= 0).
        MediaButton mediaButton(const MessageRow &row, bool moving);
    }
}
