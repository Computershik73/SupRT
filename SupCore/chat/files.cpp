#include "chat/files.h"

#include "db/types.h"

namespace sup::chat {

namespace {
std::string extension(const std::string &mime)
{
    const std::string base = mime.substr(0, mime.find(';'));
    struct Map {
        const char *mime, *ext;
    };
    static const Map known[] = {{"image/jpeg", "jpg"}, {"image/png", "png"},   {"image/webp", "webp"},
                                {"image/gif", "gif"},  {"video/mp4", "mp4"},   {"video/3gpp", "3gp"},
                                {"audio/ogg", "ogg"},  {"audio/mpeg", "mp3"},  {"audio/mp4", "m4a"},
                                {"audio/aac", "aac"},  {"application/pdf", "pdf"}};
    for (const Map &m : known)
        if (base == m.mime) return m.ext;
    const size_t slash = base.find('/');
    std::string sub = slash == std::string::npos ? std::string("bin") : base.substr(slash + 1);
    for (char &c : sub)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) c = '_';
    return sub.empty() ? std::string("bin") : sub.substr(0, 8);
}

// One path component: no separators, no NUL, never "." or "..". Message ids
// and file names come from the sender, so nothing here may leave the folder.
std::string safe(const std::string &name)
{
    std::string out;
    for (char c : name) out.push_back(c == '/' || c == '\\' || c == ':' || c == '\0' ? '_' : c);
    out = out.substr(0, 120);
    if (out.empty() || out == "." || out == "..") out = "_" + out;
    return out;
}
} // namespace

std::string safeName(const std::string &name) { return safe(name); }

std::string mediaSubdir(int type)
{
    switch (static_cast<db::MsgType>(type)) {
    case db::MsgType::Image: return "Images";
    case db::MsgType::Sticker: return ".stickers";  // hidden: not the gallery's
    case db::MsgType::Video: return "Video";
    case db::MsgType::Audio:
    case db::MsgType::Voice: return "Audio";
    default: return "Documents";
    }
}

std::string mediaFileName(int type, const std::string &waId, const std::string &text, const std::string &mime)
{
    if (static_cast<db::MsgType>(type) == db::MsgType::Document && !text.empty())
        return safe(waId) + "_" + safe(text);
    return safe(waId) + "." + extension(mime);
}

std::optional<int64_t> mediaLinkExpiry(const std::string &url)
{
    for (size_t at = url.find("oe="); at != std::string::npos; at = url.find("oe=", at + 1)) {
        if (at == 0 || (url[at - 1] != '?' && url[at - 1] != '&')) continue;  // "shoe=" is not it
        const size_t from = at + 3, to = url.find('&', from);
        const std::string hex = url.substr(from, to == std::string::npos ? std::string::npos : to - from);
        if (hex.empty() || hex.size() > 16 || hex.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
            return std::nullopt;
        return static_cast<int64_t>(std::stoull(hex, nullptr, 16));
    }
    return std::nullopt;
}

} // namespace sup::chat
