//
// mediabutton.cpp
//

#include "Data/mediabutton.h"

namespace sup
{
    namespace data
    {
        bool mediaHere(const MessageRow &row)
        {
            return !row.mediaPath.empty() && (row.mediaState == MediaState::Done || row.fromMe);
        }

        MediaButton mediaButton(const MessageRow &row, bool moving)
        {
            if (row.type == MsgType::Sticker)
            {
                return MediaButton::None;
            }
            if (row.fromMe && row.status == MsgStatus::Pending)
            {
                return MediaButton::None;  // being sent: nothing to stop or redo
            }
            if (moving)
            {
                return MediaButton::Cancel;
            }
            if (mediaHere(row))
            {
                return row.type == MsgType::Video || row.type == MsgType::Audio || row.type == MsgType::Voice
                    ? MediaButton::Play : MediaButton::None;
            }
            return row.mediaState == MediaState::Failed ? MediaButton::Retry : MediaButton::Download;
        }
    }
}
