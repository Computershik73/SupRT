#include "Data/plurals.h"

#include <sstream>

namespace sup { namespace data {

namespace {

bool in(int64_t v, int64_t low, int64_t high) { return v >= low && v <= high; }

// lang is one of the space-separated names in list.
bool among(const std::string &lang, const char *list)
{
    std::istringstream names(list);
    std::string name;
    while (names >> name) {
        if (name == lang)
            return true;
    }
    return false;
}

// The index of the first test that holds, or the number of tests: the shape
// of Plurals.GetPluralCategory over its Return(...) lists.
int first(const bool *tests, int count)
{
    for (int i = 0; i < count; ++i) {
        if (tests[i])
            return i;
    }
    return count;
}

} // namespace

int pluralCategory(const std::string &lang, int64_t n)
{
    const int64_t n10 = n % 10, n100 = n % 100;
    // Plurals.cs, its groups in its order.
    if (among(lang, "az bm fa ig hu ja kde kea ko my ses sg to tr vi wo yo zh bo dz id jv ka km kn ms th"))
        return 0;
    if (lang == "ar") {
        const bool t[] = { n == 0, n == 1, n == 2, in(n100, 3, 10), in(n100, 11, 99) };
        return first(t, 5);
    }
    if (among(lang, "bem brx da de el en eo es et fi fo gl he iw it nb nl nn no pt_PT sv af bg bn ca eu fur fy gu "
                    "ha is ku lb ml mr nah ne om or pa pap ps so sq sw ta te tk ur zu mn gsw chr rm pt")) {
        const bool t[] = { n == 1 };
        return first(t, 1);
    }
    if (among(lang, "ak am bh fil tl guw hi ln mg nso ti wa")) {
        const bool t[] = { n == 0 || n == 1 };
        return first(t, 1);
    }
    if (among(lang, "ff fr kab")) {
        const bool t[] = { n > 0 && n < 2 };
        return first(t, 1);
    }
    if (lang == "lv") {
        const bool t[] = { n == 0, n10 == 1 && n100 != 11 };
        return first(t, 2);
    }
    if (among(lang, "ga se sma smi smj smn sms")) {
        const bool t[] = { n == 1, n == 2 };
        return first(t, 2);
    }
    if (among(lang, "ro mo")) {
        const bool t[] = { n == 1, n == 0 || (n != 1 && in(n100, 1, 19)) };
        return first(t, 2);
    }
    if (lang == "lt") {
        const bool t[] = { n10 == 1 && !in(n100, 11, 19), in(n10, 2, 9) && !in(n100, 11, 19) };
        return first(t, 2);
    }
    if (among(lang, "hr ru sr uk be bs sh")) {
        const bool t[] = { n10 == 1 && n100 != 11, in(n10, 2, 4) && !in(n100, 12, 14),
                           n10 == 0 || in(n10, 5, 9) || in(n100, 11, 14) };
        return first(t, 3);
    }
    if (among(lang, "cs sk")) {
        const bool t[] = { n == 1, in(n, 2, 4) };
        return first(t, 2);
    }
    if (lang == "pl") {
        const bool t[] = { n == 1, in(n100, 2, 4) && !in(n100, 12, 14),
                           n != 1 && (in(n10, 0, 1) || in(n10, 5, 9) || in(n100, 12, 14)) };
        return first(t, 3);
    }
    if (lang == "sl") {
        const bool t[] = { n100 == 1, n100 == 2, in(n100, 3, 4) };
        return first(t, 3);
    }
    if (lang == "mt") {
        const bool t[] = { n == 1, n == 0 || in(n100, 2, 10), in(n100, 11, 19) };
        return first(t, 3);
    }
    if (lang == "mk") {
        const bool t[] = { n10 == 1 && n != 11 };
        return first(t, 1);
    }
    if (lang == "cy" || lang == "br") {
        const bool t[] = { n == 0, n == 1, n == 2, n == 3, n == 6 };
        return first(t, 5);
    }
    if (lang == "lag") {
        const bool t[] = { n == 0, n > 0 && n < 2 };
        return first(t, 2);
    }
    if (lang == "shi") {
        const bool t[] = { n > 0 && n < 1, in(n, 2, 10) };
        return first(t, 2);
    }
    return 0;
}

std::string pluralString(const std::string &locArray, const std::string &lang, int64_t n)
{
    if (locArray.empty())
        return std::string();
    // ParseLocArray: the first character separates the forms after it.
    const char separator = locArray[0];
    const int wanted = pluralCategory(lang, n);
    std::string form;
    size_t start = 1;
    for (int i = 0;; ++i) {
        const size_t end = locArray.find(separator, start);
        form = locArray.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (i == wanted || end == std::string::npos)
            break;
        start = end + 1;
    }
    std::ostringstream number;
    number << n;
    const std::string placeholder = "{0}";
    for (size_t at = form.find(placeholder); at != std::string::npos; at = form.find(placeholder, at)) {
        form.replace(at, placeholder.size(), number.str());
        at += number.str().size();
    }
    return form;
}

}} // namespace sup::data
