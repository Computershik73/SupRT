#pragma once

// The second line of a chat row: the last message as WhatsApp 2.18 put it in
// its chat list - MessageExtensions.GetPreviewText(oneLine: true) and
// ChatItemViewModel's media icon (spec §8.7), on Sup's message types:
// - the whole text, cut at 128 UTF-16 units (never between the halves of a
//   surrogate pair) and its line breaks made spaces - not its first line;
// - media: the caption or the name when there is one, else the type's word,
//   and a small icon before it; a voice message is its duration alone beside
//   a microphone (blue once ours was played, green when someone else's);
// - what 2.18 could not show (polls came later, unknown types): "Unsupported
//   message", no icon.
// A key, not a text, for the words: they come from the Localizer on the UI
// thread, in the language of the moment, so a language switch redraws the
// list without a query.
//
// Plain C++11, no WinRT.

#include <string>

#include "Data/rows.h"

namespace sup { namespace data {

// ChatItemViewModel.MediaIconSource: which icon stands before the preview.
enum class PreviewIcon { None, Picture, Mic, Audio, Video, Contact, Location, Document, Gif, Sticker, Revoked, Call };

// The microphone's colour (InlineMicBlue / InlineMicGreen / InlineMicSubtle).
enum class MicColor { Subtle, Green, Blue };

// Shown as key ? Get(key) : text - one or the other, never both.
struct Preview
{
    const char *key;   // a string resource key of WhatsApp's, or nullptr
    std::string text;
    PreviewIcon icon;
    MicColor mic;      // PreviewIcon::Mic only
};

// A call (ChatRow.lastIsCall): the call log's word (Data/calllog), the phone
// or the camera before it.
Preview previewOf(const ChatRow &r);

// The word for a message that has no text of its own to stand for it - a reply's
// line over the input, a quote in a bubble ("Image", "Audio"; WhatsApp has no
// word for a voice message: Sup's own); nullptr for a text.
const char *mediaWordKey(MsgType type);

// A quote's line as the core stores it (Sup's display::preview: English, for
// MeeGo's one language) is "Photo", "Voice message", or "Photo: its caption":
// true, the word's key and what follows the colon, when text is one of
// those - the app says the word in its own language. A text message that
// reads just so is taken for one too.
bool corePreviewWord(const std::string &text, const char **key, std::string *rest);

// "m:ss", "h:mm:ss" from an hour on (DateTimeUtils.FormatDuration); "" when < 0.
std::string formatDuration(int seconds);

// Utils.FileSizeFormatter 2.16: "512 bytes", "1.5 KB" (one decimal below 10,
// two below 1), "12 MB", "1.5 GB"; "" for none. decimalPoint: the language's.
std::string formatFileSize(int64_t bytes, char decimalPoint = '.');

}} // namespace sup::data
