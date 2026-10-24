#pragma once

// Emoji in a text - the sequences of UTS #51 (an Emoji_Presentation
// character, any Extended_Pictographic one with U+FE0F or a skin tone, ZWJ
// chains, keycaps, flag pairs, tag sequences); characters that are text by
// default (©, ♂ alone, digits) stay text.
//
// Why pieces (spec UI §6.8): a bubble gives its emoji a Run of the packaged
// emoji font alone. Under the font list "Segoe WP, Twemoji" a character of a
// sequence that Segoe WP has (the "1" of 1️⃣) is taken from Segoe WP and the
// ligature breaks - seen on the 8.1 emulators (probe S2, spec UI §12.1).
// And WhatsApp's LargeEmojiMessageViewModel: one to three emoji alone are
// drawn large, without a bubble.
//
// The tables are Unicode's (Data/emojitables.inc, tools/gen-emoji-tables.py);
// a hand scanner, not std::regex (main spec §8.7: MSVC 2013's is slow and
// recursive). UTF-16, as XAML takes it; broken surrogates are text.
//
// Plain C++11, no WinRT.

#include <stddef.h>

#include <string>
#include <vector>

namespace sup { namespace data {

struct TextPiece
{
    size_t begin;  // UTF-16 offsets into the text
    size_t end;
    bool emoji;
};

// The whole text as alternating pieces (adjacent emoji are one piece).
std::vector<TextPiece> splitEmoji(const std::wstring &text);

// 1..3 when the text is that many emoji and nothing else but spaces; else 0.
int largeEmojiCount(const std::wstring &text);

}} // namespace sup::data
