#include "Data/emoji.h"

#include <stdint.h>
#include <wchar.h>

namespace sup { namespace data {

namespace {

struct EmojiRange
{
    uint32_t first;
    uint32_t last;
};

#include "Data/emojitables.inc"

template <size_t N> bool in(const EmojiRange (&table)[N], uint32_t c)
{
    size_t lo = 0, hi = N;
    while (lo < hi)
    {
        const size_t mid = (lo + hi) / 2;
        if (c < table[mid].first)
            hi = mid;
        else if (c > table[mid].last)
            lo = mid + 1;
        else
            return true;
    }
    return false;
}

const uint32_t kZwj = 0x200D, kTextStyle = 0xFE0E, kEmojiStyle = 0xFE0F, kKeycap = 0x20E3;

// The code point at i and its length in UTF-16 units; a broken surrogate is
// U+FFFD (text) of one unit; past the end, 0 of none.
uint32_t at(const std::wstring &s, size_t i, size_t *len)
{
    if (i >= s.size())
    {
        *len = 0;
        return 0;
    }
    const uint32_t hi = static_cast<uint16_t>(s[i]);
    if (hi >= 0xD800 && hi <= 0xDBFF && i + 1 < s.size())
    {
        const uint32_t lo = static_cast<uint16_t>(s[i + 1]);
        if (lo >= 0xDC00 && lo <= 0xDFFF)
        {
            *len = 2;
            return 0x10000 + ((hi - 0xD800) << 10) + (lo - 0xDC00);
        }
    }
    *len = 1;
    return hi >= 0xD800 && hi <= 0xDFFF ? 0xFFFD : hi;
}

bool regional(uint32_t c) { return c >= 0x1F1E6 && c <= 0x1F1FF; }
bool keycapBase(uint32_t c) { return (c >= '0' && c <= '9') || c == '#' || c == '*'; }
bool tag(uint32_t c) { return c >= 0xE0020 && c <= 0xE007E; }

// What may follow an element: VS15 (text after all), VS16, a skin tone, a
// tag sequence. Moves j past it; sets *emoji, or clears it on VS15.
size_t suffix(const std::wstring &s, size_t j, bool *emoji)
{
    size_t len;
    uint32_t c = at(s, j, &len);
    if (c == kTextStyle)
    {
        *emoji = false;
        return j + len;
    }
    if (c == kEmojiStyle || in(kModifier, c))
    {
        *emoji = true;
        j += len;
        c = at(s, j, &len);
    }
    if (tag(c))
    {
        while (tag(c))
        {
            j += len;
            c = at(s, j, &len);
        }
        if (c == 0xE007F)
        {
            *emoji = true;
            j += len;
        }
    }
    return j;
}

// The end of the emoji sequence at i, or i when none starts there.
size_t emojiAt(const std::wstring &s, size_t i)
{
    size_t len;
    const uint32_t c = at(s, i, &len);
    size_t j = i + len;
    if (regional(c))
    {
        size_t next;
        return regional(at(s, j, &next)) ? j + next : j;
    }
    if (keycapBase(c))
    {
        size_t k = j, l;
        if (at(s, k, &l) == kEmojiStyle)
            k += l;
        return at(s, k, &l) == kKeycap ? k + l : i;
    }
    if (!in(kPictographic, c) && !in(kEmojiPresentation, c))
        return i;
    bool emoji = in(kEmojiPresentation, c) || in(kModifier, c);
    j = suffix(s, j, &emoji);
    for (;;)
    {
        size_t zl, nl;
        if (at(s, j, &zl) != kZwj)
            break;
        const uint32_t next = at(s, j + zl, &nl);
        if (!in(kPictographic, next) && !in(kEmojiPresentation, next))
            break;
        j = suffix(s, j + zl + nl, &emoji);
        emoji = true;  // a ZWJ chain is an emoji, whatever its parts' styles
    }
    return emoji ? j : i;
}

bool space(wchar_t c)
{
    return c == L' ' || c == L'\n' || c == L'\r' || c == L'\t' || c == 0xA0;
}

} // namespace

std::vector<TextPiece> splitEmoji(const std::wstring &text)
{
    std::vector<TextPiece> pieces;
    size_t i = 0;
    while (i < text.size())
    {
        size_t end = emojiAt(text, i);
        const bool emoji = end > i;
        if (!emoji)
        {
            size_t len;
            at(text, i, &len);
            end = i + len;
        }
        if (!pieces.empty() && pieces.back().emoji == emoji)
        {
            pieces.back().end = end;
        }
        else
        {
            TextPiece p;
            p.begin = i;
            p.end = end;
            p.emoji = emoji;
            pieces.push_back(p);
        }
        i = end;
    }
    return pieces;
}

size_t previousCharacter(const std::wstring &text, size_t end)
{
    size_t last = 0;
    for (size_t i = 0; i < end;)
    {
        size_t next = emojiAt(text, i);
        if (next == i)
        {
            size_t len;
            at(text, i, &len);
            next = i + len;
        }
        if (next > end)
            return i;  // end falls inside a sequence: from its start
        last = i;
        i = next;
    }
    return last;
}

std::wstring emojiFontText(const std::wstring &piece)
{
    static const wchar_t kBases[] = L"0123456789#*";
    std::wstring out;
    for (size_t i = 0; i < piece.size();)
    {
        const wchar_t *base = keycapBase(piece[i]) ? wcschr(kBases, piece[i]) : nullptr;
        size_t k = i + 1;
        if (base != nullptr && k < piece.size() && piece[k] == kEmojiStyle)
            ++k;
        if (base != nullptr && k < piece.size() && piece[k] == kKeycap)
        {
            out += static_cast<wchar_t>(0xE100 + (base - kBases));
            i = k + 1;
            continue;
        }
        out += piece[i++];
    }
    return out;
}

int largeEmojiCount(const std::wstring &text)
{
    int count = 0;
    size_t i = 0;
    while (i < text.size())
    {
        if (space(text[i]))
        {
            ++i;
            continue;
        }
        const size_t end = emojiAt(text, i);
        if (end == i || ++count > 3)
            return 0;
        i = end;
    }
    return count;
}

}} // namespace sup::data
