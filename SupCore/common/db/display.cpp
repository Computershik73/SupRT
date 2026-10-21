#include "db/display.h"

#include <cstdio>

#include "db/types.h"

namespace sup { namespace display {

namespace {

// The code point at s[i] and its length in bytes (a malformed byte: itself, 1).
char32_t decode(const std::string &s, size_t i, size_t *len)
{
    const unsigned char c = static_cast<unsigned char>(s[i]);
    const size_t n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xe ? 3 : (c >> 3) == 0x1e ? 4 : 1;
    if (n == 1 || i + n > s.size()) {
        *len = 1;
        return c;
    }
    char32_t cp = c & (0x7f >> n);
    for (size_t k = 1; k < n; ++k)
        cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3f);
    *len = n;
    return cp;
}

// The start of the code point that ends at s[end - 1].
size_t backStart(const std::string &s, size_t end)
{
    size_t i = end - 1;
    while (i > 0 && (static_cast<unsigned char>(s[i]) & 0xc0) == 0x80 && end - i < 4)
        --i;
    return i;
}

// Sup's test is per UTF-16 unit: QChar::isSpace, category Other_Format, and
// the Hangul / Braille fillers. SupRT: the same sets as code points, in the
// BMP only - Qt saw a character beyond it as two surrogates, neither blank.
bool blank(char32_t c)
{
    switch (c) {
    case 0x3164: case 0x2800: case 0x115F: case 0x1160: case 0xFFA0:  // Sup's fillers
    case 0x0020: case 0x0085: case 0x00A0: case 0x1680: case 0x2028: case 0x2029:  // White_Space
    case 0x202F: case 0x205F: case 0x3000:
    case 0x00AD: case 0x061C: case 0x06DD: case 0x070F: case 0x08E2: case 0x180E: case 0xFEFF:  // Cf
        return true;
    }
    return (c >= 0x09 && c <= 0x0D) || (c >= 0x2000 && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) ||
           (c >= 0x2060 && c <= 0x2064) || (c >= 0x2066 && c <= 0x206F) || (c >= 0x0600 && c <= 0x0605) ||
           (c >= 0xFFF9 && c <= 0xFFFB);
}

// The first `count` code points of s. SupRT: Sup's QString::left counted
// UTF-16 units; code points never cut a character in two.
std::string leftPoints(const std::string &s, size_t count)
{
    size_t i = 0;
    for (size_t n = 0; i < s.size() && n < count; ++n) {
        size_t len;
        decode(s, i, &len);
        i += len;
    }
    return s.substr(0, i);
}

} // namespace

std::string phoneTitle(const std::string &jid)
{
    const size_t at = jid.find('@');
    if (at == std::string::npos) return jid;
    if (jid.compare(at, std::string::npos, "@s.whatsapp.net") == 0) return "+" + jid.substr(0, at);
    return jid.substr(0, at);
}

std::string sizeText(int64_t bytes)
{
    if (bytes <= 0) return std::string();
    char buf[32];
    if (bytes < 1024 * 1024) {
        const int64_t kb = (bytes + 512) / 1024;
        std::snprintf(buf, sizeof buf, "%lld KB", static_cast<long long>(kb < 1 ? 1 : kb));
    } else {
        std::snprintf(buf, sizeof buf, "%.1f MB", bytes / 1024.0 / 1024.0);
    }
    return buf;
}

std::string durationText(int s)
{
    char buf[32];
    std::snprintf(buf, sizeof buf, "%d:%02d", s / 60, s % 60);
    return buf;
}

std::string visibleText(const std::string &text)
{
    size_t a = 0, b = text.size();
    while (a < b) {
        size_t len;
        if (!blank(decode(text, a, &len))) break;
        a += len;
    }
    while (b > a) {
        const size_t start = backStart(text, b);
        size_t len;
        if (!blank(decode(text, start, &len))) break;
        b = start;
    }
    return text.substr(a, b - a);
}

std::string preview(int type, const std::string &text, int flags)
{
    if (flags & db::Revoked) return "This message was deleted";
    auto with = [&](const char *label) { return text.empty() ? std::string(label) : std::string(label) + ": " + text; };
    switch (static_cast<db::MsgType>(type)) {
    case db::MsgType::Text: return leftPoints(text.substr(0, text.find('\n')), 120);
    case db::MsgType::Image: return with("Photo");
    case db::MsgType::Video: return with(flags & db::Gif ? "GIF" : "Video");
    case db::MsgType::Audio: return "Audio";
    case db::MsgType::Voice: return "Voice message";
    case db::MsgType::Document: return with("Document");
    case db::MsgType::Sticker: return "Sticker";
    case db::MsgType::Location: return with("Location");
    case db::MsgType::Contact: return with("Contact");
    case db::MsgType::Poll: return with("Poll");
    case db::MsgType::Other: break;
    }
    return "Unsupported message";
}

}} // namespace sup::display
