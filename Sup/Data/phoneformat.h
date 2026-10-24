#pragma once

// The phone number of the setup wizard's "by number" step, written as its
// country writes it (spec §8.3): libphonenumber's international format of
// each country's example mobile number, made into a table at build time
// (tools/gen-phoneformats.py -> phoneformats.inc) - the phone carries no
// libphonenumber. The country is the one whose calling code the digits begin
// with (the codes are a prefix code: at most one matches); until one does,
// the language's country (regionOfTag) gives the placeholder and the ghost.
//
// The field shows text, and after it, greyed, ghost: the rest of that
// country's example in its grouping - what there is still to type. Only
// digits count in what was typed ("+", spaces and dashes are the field's).
//
// Plain C++11, no WinRT.

#include <stddef.h>

#include <string>

namespace sup { namespace data {

// "ru-RU" -> "RU"; "" when the tag names no region.
std::string regionOfTag(const std::string &tag);

// The calling code the international digits begin with ("7", "49"); "" none.
std::string callingCodeOf(const std::string &digits);

// The placeholder: the region's example, code and all ("7 912 345-67-89");
// "" for a region not in the table.
std::string phoneExample(const std::string &region);

struct PhoneEntry
{
    std::string text;   // the digits typed, grouped: "7 900 123-45-67"
    std::string ghost;  // the rest of the example after them: " 345-67-89"
};

// At most 15 digits (E.164); past the example's length they join its last group.
PhoneEntry formatPhone(const std::string &typed, const std::string &defaultRegion);

// The digits after an edit of the field, from its text before and after.
// caret: in, the caret's index in `after`; out, the digits before it. A
// separator deleted takes the digit before it with it - the reformat would
// put the separator back, and backspace would stand still.
std::string phoneDigitsAfterEdit(const std::string &before, const std::string &after, size_t *caret);

// The caret kept on the same digit across a reformat.
size_t digitsBefore(const std::string &text, size_t caret);
size_t caretAfterDigits(const std::string &text, size_t digits);

}} // namespace sup::data
