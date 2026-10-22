#include "Data/preview.h"

namespace sup { namespace data {

namespace {

// The first line, at most 120 code points (counted by UTF-8 lead bytes, so a
// character is never cut in two) - the core's display::preview limit.
std::string firstLine(const std::string &s)
{
    const size_t end = s.find('\n');
    const size_t n = end == std::string::npos ? s.size() : end;
    size_t points = 0, i = 0;
    for (; i < n; ++i)
    {
        if ((static_cast<unsigned char>(s[i]) & 0xc0) != 0x80 && ++points > 120)
            break;
    }
    return s.substr(0, i);
}

Preview keyed(const char *key, const std::string &text = std::string())
{
    Preview p;
    p.key = key;
    p.text = text;
    return p;
}

// A caption or a name when there is one, else the type's word.
Preview textOr(const std::string &text, const char *key)
{
    const std::string line = firstLine(text);
    return line.empty() ? keyed(key) : keyed(nullptr, line);
}

} // namespace

Preview previewOf(const ChatRow &r)
{
    if (!r.hasLast)
        return keyed(nullptr);
    if (r.lastFlags & kRevoked)
        return keyed(r.lastFromMe ? "SentDeleted" : "ReceivedDeleted");
    switch (r.lastType)
    {
    case MsgType::Text: return keyed(nullptr, firstLine(r.lastText));
    case MsgType::Image: return textOr(r.lastText, "MediaImage");
    case MsgType::Video: return textOr(r.lastText, (r.lastFlags & kGif) ? "MediaGif" : "MediaVideo");
    case MsgType::Sticker: return textOr(r.lastText, "MediaSticker");
    case MsgType::Voice:
        {
            if (r.lastDuration <= 0)
                return keyed("MediaVoiceMessage");
            // "m:ss" (DateTimeUtils.FormatDuration); not snprintf: MSVC 2013 has none.
            const int s = r.lastDuration % 60;
            return keyed("MediaVoiceMessage", std::to_string(r.lastDuration / 60) + (s < 10 ? ":0" : ":") + std::to_string(s));
        }
    case MsgType::Audio: return keyed("MediaAudio");
    case MsgType::Contact: return textOr(r.lastText, "MediaContact");
    case MsgType::Location: return textOr(r.lastText, "MediaLocation");
    case MsgType::Document: return textOr(r.lastText, "AttachButtonDocument");
    case MsgType::Poll: return textOr(r.lastText, "SupPreviewPoll");
    case MsgType::Other: break;
    }
    return keyed("UnsupportedMessage");
}

}} // namespace sup::data
