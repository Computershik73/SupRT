// A chat's toast tag and group, shared by supd, which shows the toast, and the
// app, which removes it when the chat is opened - supd cannot: the toast
// history refuses a process without package identity (0x80070490 on the
// phone). Both must compute the same tag, hence one definition here.
//
// WP8.1 refuses a tag over 16 characters and a JID is longer, so the tag is a
// 64-bit FNV-1a of the JID in hex. Header-only C++11: MSVC 2013 builds the app.
#pragma once

#include <stdint.h>

#include <string>

namespace sup {
namespace toast {

static const wchar_t *const kGroup = L"chats";

inline std::wstring tagFor(const std::string &jid)
{
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < jid.size(); ++i) {
        h ^= static_cast<unsigned char>(jid[i]);
        h *= 1099511628211ull;
    }
    static const wchar_t hex[] = L"0123456789abcdef";
    std::wstring tag(16, L'0');
    for (int i = 15; i >= 0; --i, h >>= 4) tag[i] = hex[h & 15];
    return tag;
}

} // namespace toast
} // namespace sup
