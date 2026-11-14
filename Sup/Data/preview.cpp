#include "Data/preview.h"

#include "Data/calllog.h"

#include <iomanip>
#include <sstream>

namespace sup { namespace data {

namespace {

const size_t kMaxPreviewUnits = 128;  // MessageExtensions.MaxPreviewLength (UTF-16 units)

// Utils.TruncateAtIndex + NotificationString.ReplaceNewlines on UTF-8: count
// UTF-16 units by lead bytes (a 4-byte sequence is a surrogate pair, two
// units, kept whole or dropped whole), then '\n' and '\r' become spaces.
std::string oneLine(const std::string &s)
{
    size_t units = 0, i = 0;
    while (i < s.size())
    {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const size_t len = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        const size_t width = len == 4 ? 2 : 1;
        if (units + width > kMaxPreviewUnits)
            break;
        units += width;
        i += len;
    }
    std::string out = s.substr(0, i);
    for (size_t k = 0; k < out.size(); ++k)
    {
        if (out[k] == '\n' || out[k] == '\r')
            out[k] = ' ';
    }
    return out;
}

Preview make(const char *key, const std::string &text, PreviewIcon icon)
{
    Preview p;
    p.key = key;
    p.text = text;
    p.icon = icon;
    p.mic = MicColor::Subtle;
    return p;
}

// The caption or name when there is one (MediaCaption, MediaName), else the type's word.
Preview textOr(const std::string &text, const char *key, PreviewIcon icon)
{
    return text.empty() ? make(key, std::string(), icon) : make(nullptr, oneLine(text), icon);
}

std::string two(int n)
{
    return (n < 10 ? "0" : "") + std::to_string(n);
}

} // namespace

std::string formatDuration(int seconds)
{
    if (seconds < 0)
        return std::string();
    const int hours = seconds / 3600;
    seconds %= 3600;
    const int minutes = seconds / 60;
    seconds %= 60;
    if (hours > 0)
        return std::to_string(hours) + ":" + two(minutes) + ":" + two(seconds);
    return std::to_string(minutes) + ":" + two(seconds);
}

Preview previewOf(const ChatRow &r)
{
    if (r.lastIsCall)
    {
        CallRow call;
        call.fromMe = r.lastFromMe;
        call.result = r.callResult;
        return make(callLogKindKey(call), std::string(), r.callVideo ? PreviewIcon::Video : PreviewIcon::Call);
    }
    if (!r.hasLast)
        return make(nullptr, std::string(), PreviewIcon::None);
    if (r.lastFlags & kRevoked)
        return make(r.lastFromMe ? "SentDeleted" : "ReceivedDeleted", std::string(), PreviewIcon::Revoked);
    switch (r.lastType)
    {
    case MsgType::Text: return make(nullptr, oneLine(r.lastText), PreviewIcon::None);
    case MsgType::Image: return textOr(r.lastText, "MediaImage", PreviewIcon::Picture);
    case MsgType::Video:
        return (r.lastFlags & kGif) ? textOr(r.lastText, "MediaGif", PreviewIcon::Gif)
                                    : textOr(r.lastText, "MediaVideo", PreviewIcon::Video);
    case MsgType::Sticker: return textOr(r.lastText, "MediaSticker", PreviewIcon::Sticker);
    case MsgType::Voice:
        {
            Preview p = make(nullptr, formatDuration(r.lastDuration), PreviewIcon::Mic);
            if (!r.lastFromMe)
                p.mic = MicColor::Green;
            else if (r.lastStatus == MsgStatus::Played)
                p.mic = MicColor::Blue;  // IsPlayedByTarget
            return p;
        }
    case MsgType::Audio: return make("MediaAudio", std::string(), PreviewIcon::Audio);
    case MsgType::Contact: return textOr(r.lastText, "MediaContact", PreviewIcon::Contact);
    case MsgType::Location: return textOr(r.lastText, "MediaLocation", PreviewIcon::Location);
    case MsgType::Document: return textOr(r.lastText, "AttachButtonDocument", PreviewIcon::Document);
    case MsgType::Poll:
    case MsgType::Other: break;
    }
    return make("UnsupportedMessage", std::string(), PreviewIcon::None);
}

const char *mediaWordKey(MsgType type)
{
    switch (type)
    {
    case MsgType::Text: return nullptr;
    case MsgType::Image: return "MediaImage";
    case MsgType::Video: return "MediaVideo";
    case MsgType::Audio: return "MediaAudio";
    case MsgType::Voice: return "SupVoiceMessage";
    case MsgType::Document: return "AttachButtonDocument";
    case MsgType::Sticker: return "MediaSticker";
    case MsgType::Location: return "MediaLocation";
    case MsgType::Contact: return "MediaContact";
    case MsgType::Poll:
    case MsgType::Other: break;
    }
    return "UnsupportedMessage";
}

bool corePreviewWord(const std::string &text, const char **key, std::string *rest)
{
    static const char *const words[][2] = {
        {"Photo", "MediaImage"}, {"Video", "MediaVideo"}, {"GIF", "MediaGif"}, {"Audio", "MediaAudio"},
        {"Voice message", "SupVoiceMessage"}, {"Document", "AttachButtonDocument"}, {"Sticker", "MediaSticker"},
        {"Location", "MediaLocation"}, {"Contact", "MediaContact"}};
    for (size_t i = 0; i < sizeof words / sizeof words[0]; ++i)
    {
        const std::string label = words[i][0];
        if (text.compare(0, label.size(), label) != 0)
            continue;
        if (text.size() == label.size())
            rest->clear();
        else if (text.compare(label.size(), 2, ": ") == 0)
            *rest = text.substr(label.size() + 2);
        else
            continue;
        *key = words[i][1];
        return true;
    }
    return false;
}

std::string formatFileSize(int64_t bytes, char decimalPoint)
{
    if (bytes <= 0)
        return std::string();
    if (bytes < 1024)
        return std::to_string(bytes) + " bytes";
    const char *const units[] = {"KB", "MB", "GB"};
    double amount = bytes / 1024.0;
    int unit = 0;
    while (amount >= 1024.0 && unit < 2)
    {
        amount /= 1024.0;
        ++unit;
    }
    // A stream in the classic locale (MSVC 2013 has no snprintf): "1.5".
    std::ostringstream text;
    text << std::fixed << std::setprecision(amount < 1.0 ? 2 : amount < 10.0 ? 1 : 0) << amount << ' ' << units[unit];
    std::string out = text.str();
    const size_t dot = out.find('.');
    if (dot != std::string::npos)
        out[dot] = decimalPoint;
    return out;
}

}} // namespace sup::data
