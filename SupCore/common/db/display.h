// How stored values read to a person - Sup's display (sup/src/common/db), in
// the core for its notification texts and quote previews. SupRT: UTF-8
// std::string instead of QString; the UI has its own texts (Data/Preview,
// spec §8.7) in its own language.
#pragma once
#include <cstdint>
#include <string>

namespace sup { namespace display {

// One line for a message: its text, or "Photo: caption", "Voice message" …
std::string preview(int type, const std::string &text, int flags);
// "79001234567@s.whatsapp.net" -> "+79001234567"; other JIDs: the part before '@'.
std::string phoneTitle(const std::string &jid);
// "12 KB", "3.4 MB"; "" for 0.
std::string sizeText(int64_t bytes);
// "1:05"
std::string durationText(int seconds);
// A text with nothing to read in it — spaces, zero-width or "blank" filler
// characters (an about set to look empty) — as ""; any other text as it is,
// trimmed.
std::string visibleText(const std::string &text);

}} // namespace sup::display
