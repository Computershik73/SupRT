#pragma once

// The second line of a chat row: the last message as WhatsApp 2.18 put it
// (MessageExtensions.GetPreviewText, spec §8.7), on Sup's message types. A
// key, not a text: the words come from the Localizer on the UI thread, in the
// language of the moment, so a language switch redraws the list without a
// query. The rest - a caption, a duration - is data and stays as it is.
//
// Plain C++11, no WinRT.

#include <string>

#include "Data/rows.h"

namespace sup { namespace data {

// Shown as key ? Get(key) + (text.empty() ? "" : " " + text) : text.
struct Preview
{
    const char *key;   // a string resource key (WhatsApp's or Sup*), or nullptr
    std::string text;
};

Preview previewOf(const ChatRow &r);

}} // namespace sup::data
