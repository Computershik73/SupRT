#include "Data/phoneformat.h"

#include <string.h>

namespace sup { namespace data {

namespace {

struct Format
{
    const char *code;     // calling code, digits
    const char *region;   // its main region; "" for a non-geographic code
    const char *mask;     // the national part: X a digit, anything else as it stands
    const char *example;  // the example's national digits
};

const Format kFormats[] = {
#include "Data/phoneformats.inc"
};
const size_t kFormatCount = sizeof kFormats / sizeof kFormats[0];
const size_t kMaxDigits = 15;  // E.164

bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}

bool startsWith(const std::string &s, const char *prefix)
{
    return s.compare(0, strlen(prefix), prefix) == 0;
}

const Format *byCode(const std::string &digits)
{
    for (size_t i = 0; i < kFormatCount; ++i)
    {
        if (startsWith(digits, kFormats[i].code))
            return &kFormats[i];
    }
    return nullptr;
}

const Format *byRegion(const std::string &region)
{
    if (region.empty())
        return nullptr;
    for (size_t i = 0; i < kFormatCount; ++i)
    {
        if (region == kFormats[i].region)
            return &kFormats[i];
    }
    return nullptr;
}

// The national digits through the mask: a separator only before a digit
// that follows it, the digits past the mask after the last group.
std::string group(const char *mask, const std::string &digits)
{
    std::string out;
    std::string pending;
    size_t d = 0;
    for (const char *m = mask; *m != '\0' && d < digits.size(); ++m)
    {
        if (*m == 'X')
        {
            out += pending;
            pending.clear();
            out += digits[d++];
        }
        else
        {
            pending += *m;
        }
    }
    out.append(digits, d, std::string::npos);
    return out;
}

// The example after its first `typed` national digits, in the mask's grouping.
std::string rest(const Format &f, size_t typed)
{
    const std::string whole = group(f.mask, f.example);
    if (typed == 0)
        return " " + whole;
    const size_t at = caretAfterDigits(whole, typed);
    if (at >= whole.size() || typed >= strlen(f.example))
        return std::string();
    return whole.substr(at);
}

} // namespace

std::string callingCodeOf(const std::string &digits)
{
    const Format *f = digits.empty() ? nullptr : byCode(digits);
    return f != nullptr ? std::string(f->code) : std::string();
}

std::string regionOfTag(const std::string &tag)
{
    const size_t dash = tag.find('-');
    return dash == std::string::npos ? std::string() : tag.substr(dash + 1);
}

std::string phoneExample(const std::string &region)
{
    const Format *f = byRegion(region);
    if (f == nullptr)
        return std::string();
    return std::string(f->code) + " " + group(f->mask, f->example);
}

PhoneEntry formatPhone(const std::string &typed, const std::string &defaultRegion)
{
    std::string digits;
    for (size_t i = 0; i < typed.size() && digits.size() < kMaxDigits; ++i)
    {
        if (isDigit(typed[i]))
            digits += typed[i];
    }
    PhoneEntry e;
    if (digits.empty())
        return e;
    const Format *f = byCode(digits);
    if (f == nullptr)
    {
        // No country yet: the digits as they are; the default's example if
        // they are the start of its code.
        e.text = digits;
        const Format *d = byRegion(defaultRegion);
        if (d != nullptr && strncmp(d->code, digits.c_str(), digits.size()) == 0)
            e.ghost = std::string(d->code + digits.size()) + " " + group(d->mask, d->example);
        return e;
    }
    const std::string national = digits.substr(strlen(f->code));
    e.text = f->code;
    if (!national.empty())
        e.text += " " + group(f->mask, national);
    e.ghost = rest(*f, national.size());
    return e;
}

std::string phoneDigitsAfterEdit(const std::string &before, const std::string &after, size_t *caret)
{
    std::string was, now;
    for (size_t i = 0; i < before.size(); ++i)
    {
        if (isDigit(before[i]))
            was += before[i];
    }
    for (size_t i = 0; i < after.size(); ++i)
    {
        if (isDigit(after[i]))
            now += after[i];
    }
    *caret = digitsBefore(after, *caret);
    if (now == was && after.size() < before.size() && *caret > 0)
    {
        now.erase(*caret - 1, 1);
        --*caret;
    }
    return now;
}

size_t digitsBefore(const std::string &text, size_t caret)
{
    size_t n = 0;
    for (size_t i = 0; i < text.size() && i < caret; ++i)
    {
        if (isDigit(text[i]))
            ++n;
    }
    return n;
}

size_t caretAfterDigits(const std::string &text, size_t digits)
{
    if (digits == 0)
        return 0;
    size_t n = 0;
    for (size_t i = 0; i < text.size(); ++i)
    {
        if (isDigit(text[i]) && ++n == digits)
            return i + 1;
    }
    return text.size();
}

}} // namespace sup::data
