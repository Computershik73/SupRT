#pragma once

// WhatsApp's plurals (WhatsAppCommon/WhatsApp/Plurals.cs, 2.16). Its strings
// with a count (keys ending in Plural, e.g. NumOfFavsPlural) hold every form
// in one value, separator first: "|{0} favorite|{0} favorites". The form is
// picked by WhatsApp's own rules per language - a list of tests, the first
// that holds gives the form's index, none gives the next one - not by CLDR:
// the strings were written to these rules (ru: one, few, many; tr: one form).
// A category past the forms there are takes the last (GetStringWithIndex).
//
// Plain C++11, no WinRT: host-tested (tests/tst_data.cpp).

#include <stdint.h>

#include <string>

namespace sup { namespace data {

// The form's index for n in the language (two letters, "ru").
int pluralCategory(const std::string &lang, int64_t n);

// The form of locArray (separator-first) for n, its "{0}" replaced by n; ""
// for an empty locArray.
std::string pluralString(const std::string &locArray, const std::string &lang, int64_t n);

}} // namespace sup::data
