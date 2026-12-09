#pragma once

// A message's text as a bubble draws it (main spec §8.7): WhatsApp's markers
// - *bold*, _italic_, ~strikethrough~, ```monospace``` - taken out of the
// text and turned into formats, and its links found.
//
// The markers: WhatsApp 2.18's WaRichText detects them in native code (the
// decompiled GetRichTextChunks is empty), so its rules are taken from how it
// behaves: a marker opens where the character before it is not a letter or
// digit and the one after it is not a space; it closes where the character
// before it is not a space and the one after it is not a letter or digit;
// the formatted part is not empty and stays on one line (``` may span lines);
// markers nest (*_both_*). Formats keep WaRichText.Formats' values.
//
// The links: LinkDetector 2.16 (WhatsAppCommon/WhatsApp/LinkDetector.cs) -
//   http(s)://<uri chars>+ | mailto:<uri chars>+ | <local>@<host>.<tld>
//   | <uri chars>{1,255}.<tld>(/<uri chars>{0,1024})?
// with <tld> one of the ISO country codes or com, net, org, edu, biz, info,
// uk (its TldRegex), and the match bounded by a non-URI character or
// punctuation (ValidateOutsideLinkBounds). Here: a run of URI characters,
// its punctuation trimmed at both ends (".,;:!?'\"()[]*_~", a closing ")"
// kept when the run opened one) - so "example.com/a?b=1," leaves the comma,
// which WhatsApp's greedy path took. Markers inside a link are its text.
// No scheme: "http://" is put before it (mailto: for an e-mail), as
// InferUriScheme.
//
// A hand scanner, not std::regex: MSVC 2013's is slow and recursive (stack
// overflow on a long text). Where a marker may close is known before the scan
// (it depends on its neighbours only), so each opening costs a binary search:
// a text of a thousand unclosed markers stays fast.
//
// Plain C++11, no WinRT.

#include <stddef.h>

#include <string>
#include <vector>

namespace sup { namespace data {

// WaRichText.Formats.
enum RichFormat { kLink = 1, kBold = 4, kItalic = 8, kMono = 16, kStrike = 32 };

struct RichSpan
{
    size_t begin;      // UTF-16 offsets into RichText.text
    size_t end;
    int formats;       // RichFormat bits
    std::wstring uri;  // kLink: what opening it opens
};

struct RichText
{
    std::wstring text;            // the markers taken out
    std::vector<RichSpan> spans;  // cover the text, in order, adjacent spans differ
};

RichText parseRichText(const std::wstring &source);

}} // namespace sup::data
