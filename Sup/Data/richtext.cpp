#include "Data/richtext.h"

#include <string.h>

#include <algorithm>

namespace sup { namespace data {

namespace {

// LinkDetector's TldRegex: the ISO 3166 country codes of its CountryInfo and
// seven generic ones. Sorted, for a binary search (no lazily built set: MSVC
// 2013's local statics are not thread-safe, and this runs on the Reader too).
const char *const kTlds[] = {
    "ac", "ad", "ae", "af", "ag", "ai", "al", "am", "ao", "aq", "ar", "as", "at", "au", "aw", "ax", "az", "ba", "bb",
    "bd", "be", "bf", "bg", "bh", "bi", "biz", "bj", "bl", "bm", "bn", "bo", "bq", "br", "bs", "bt", "bv", "bw", "by",
    "bz", "ca", "cc", "cd", "cf", "cg", "ch", "ci", "ck", "cl", "cm", "cn", "co", "com", "cr", "cu", "cv", "cw", "cx",
    "cy", "cz", "de", "dj", "dk", "dm", "do", "dz", "ec", "edu", "ee", "eg", "eh", "er", "es", "et", "fi", "fj", "fk",
    "fm", "fo", "fr", "ga", "gb", "gd", "ge", "gf", "gg", "gh", "gi", "gl", "gm", "gn", "gp", "gq", "gr", "gs", "gt",
    "gu", "gw", "gy", "hk", "hm", "hn", "hr", "ht", "hu", "id", "ie", "il", "im", "in", "info", "io", "iq", "ir", "is",
    "it", "je", "jm", "jo", "jp", "ke", "kg", "kh", "ki", "km", "kn", "kp", "kr", "kw", "ky", "kz", "la", "lb", "lc",
    "li", "lk", "lr", "ls", "lt", "lu", "lv", "ly", "ma", "mc", "md", "me", "mf", "mg", "mh", "mk", "ml", "mm", "mn",
    "mo", "mp", "mq", "mr", "ms", "mt", "mu", "mv", "mw", "mx", "my", "mz", "na", "nc", "ne", "net", "nf", "ng", "ni",
    "nl", "no", "np", "nr", "nu", "nz", "om", "org", "pa", "pe", "pf", "pg", "ph", "pk", "pl", "pm", "pn", "pr", "ps",
    "pt", "pw", "py", "qa", "re", "ro", "rs", "ru", "rw", "sa", "sb", "sc", "sd", "se", "sg", "sh", "si", "sj", "sk",
    "sl", "sm", "sn", "so", "sr", "ss", "st", "sv", "sx", "sy", "sz", "tc", "td", "tf", "tg", "th", "tj", "tk", "tl",
    "tm", "tn", "to", "tr", "tt", "tv", "tw", "tz", "ua", "ug", "uk", "um", "us", "uy", "uz", "va", "vc", "ve", "vg",
    "vi", "vn", "vu", "wf", "ws", "xk", "ye", "yt", "za", "zm", "zw"};

bool tld(const std::string &lower)
{
    const char *const *end = kTlds + sizeof(kTlds) / sizeof(kTlds[0]);
    const char *const *at = std::lower_bound(kTlds, end, lower.c_str(),
                                             [](const char *a, const char *b) { return strcmp(a, b) < 0; });
    return at != end && lower == *at;
}

bool asciiAlnum(wchar_t c)
{
    return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9');
}

// char.IsLetterOrDigit, near enough: ASCII letters and digits, and the rest
// of the BMP but spaces, general and CJK punctuation, joiners, variation
// selectors and surrogates (emoji are not letters).
bool alnum(wchar_t c)
{
    if (c < 0x80)
        return asciiAlnum(c);
    return c != 0xA0 && !(c >= 0x2000 && c <= 0x206F) && !(c >= 0x3000 && c <= 0x303F) &&
           !(c >= 0xD800 && c <= 0xDFFF) && !(c >= 0xFE00 && c <= 0xFE0F) && c != 0xFEFF;
}

bool space(wchar_t c)
{
    return c == L' ' || c == L'\t' || c == L'\n' || c == L'\r' || c == 0xA0 || (c >= 0x2000 && c <= 0x200B) ||
           c == 0x3000;
}

// LinkDetector.ValidUriCharacter (and '%' of its escapes).
bool uriChar(wchar_t c)
{
    return alnum(c) || (c < 0x80 && c != 0 && strchr("-._~:/?#[]@!$&'()*+,;=%", static_cast<char>(c)) != nullptr);
}

bool in(wchar_t c, const char *set)
{
    return c < 0x80 && c != 0 && strchr(set, static_cast<char>(c)) != nullptr;
}

std::string lowerAscii(const std::wstring &s)
{
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i)
    {
        const wchar_t c = s[i];
        out += c < 0x80 ? static_cast<char>(c >= L'A' && c <= L'Z' ? c - L'A' + L'a' : c) : '\x7f';
    }
    return out;
}

// A host as LinkDetector wants it: letters, digits, dots and dashes, ending
// in ".<tld>" with something before.
bool host(const std::wstring &h)
{
    if (h.empty() || h[0] == L'.' || h[0] == L'-')
        return false;
    for (size_t i = 0; i < h.size(); ++i)
    {
        if (!alnum(h[i]) && h[i] != L'.' && h[i] != L'-')
            return false;
    }
    const size_t dot = h.rfind(L'.');
    return dot != std::wstring::npos && dot > 0 && tld(lowerAscii(h.substr(dot + 1)));
}

struct Link
{
    size_t begin;
    size_t end;
    std::wstring uri;
};

bool startsWith(const std::string &s, const char *prefix)
{
    return s.compare(0, strlen(prefix), prefix) == 0;
}

// What a trimmed run of URI characters opens; "" when it is no link.
std::wstring linkUri(const std::wstring &t)
{
    const std::string lower = lowerAscii(t);
    if ((startsWith(lower, "http://") && t.size() > 7) || (startsWith(lower, "https://") && t.size() > 8) ||
        (startsWith(lower, "mailto:") && t.size() > 7))
        return t;
    const size_t at = t.find(L'@');
    if (at != std::wstring::npos)
    {
        if (at == 0 || at > 64 || t.find(L'@', at + 1) != std::wstring::npos || !host(t.substr(at + 1)))
            return std::wstring();
        return L"mailto:" + t;
    }
    if (!host(t.substr(0, t.find(L'/'))))
        return std::wstring();
    return L"http://" + t;
}

std::vector<Link> findLinks(const std::wstring &s)
{
    std::vector<Link> links;
    size_t i = 0;
    while (i < s.size())
    {
        if (!uriChar(s[i]))
        {
            ++i;
            continue;
        }
        size_t j = i;
        while (j < s.size() && uriChar(s[j]))
            ++j;
        size_t b = i, e = j;
        while (b < e && in(s[b], "([\"'*_~"))
            ++b;
        while (e > b && in(s[e - 1], ".,;:!?'\")]*_~"))
        {
            if (s[e - 1] == L')' && std::find(s.begin() + b, s.begin() + e - 1, L'(') != s.begin() + e - 1)
                break;  // "wiki/Foo_(bar)" keeps its ")"
            --e;
        }
        if (e > b)
        {
            Link link;
            link.uri = linkUri(s.substr(b, e - b));
            if (!link.uri.empty())
            {
                link.begin = b;
                link.end = e;
                links.push_back(link);
            }
        }
        i = j;
    }
    return links;
}

int markerFormat(wchar_t c)
{
    return c == L'*' ? kBold : c == L'_' ? kItalic : c == L'~' ? kStrike : 0;
}

class Parser
{
public:
    Parser(const std::wstring &s) : _s(s), _links(findLinks(s)), _linkStart(s.size(), -1), _line(s.size(), 0)
    {
        std::vector<bool> inLink(s.size(), false);
        for (size_t k = 0; k < _links.size(); ++k)
        {
            _linkStart[_links[k].begin] = static_cast<int>(k);
            for (size_t i = _links[k].begin; i < _links[k].end; ++i)
                inLink[i] = true;
        }
        // Where each marker may close - that depends only on its neighbours,
        // not on where it opened: one sorted list per marker, so an opening
        // that never closes costs a binary search, not a scan to the line's end.
        int line = 0;
        for (size_t j = 0; j < s.size(); ++j)
        {
            if (s[j] == L'\n')
                ++line;
            _line[j] = line;
            const int format = markerFormat(s[j]);
            if (format != 0 && j > 0 && !inLink[j] && !space(s[j - 1]) && (j + 1 >= s.size() || !alnum(s[j + 1])))
                _closings[slot(format)].push_back(j);
        }
    }

    RichText run()
    {
        emit(0, _s.size(), 0, true);
        RichText r;
        r.text.swap(_out);
        for (size_t i = 0; i < r.text.size(); ++i)
        {
            if (!r.spans.empty() && r.spans.back().formats == _formats[i] && _linkOf[i] == _linkOf[i - 1])
            {
                r.spans.back().end = i + 1;
                continue;
            }
            RichSpan span;
            span.begin = i;
            span.end = i + 1;
            span.formats = _formats[i];
            if (_linkOf[i] >= 0)
                span.uri = _links[_linkOf[i]].uri;
            r.spans.push_back(span);
        }
        return r;
    }

private:
    static int slot(int format) { return format == kBold ? 0 : format == kItalic ? 1 : 2; }

    // The link starting at i, or -1.
    int linkAt(size_t i) const { return _linkStart[i]; }

    void put(wchar_t c, int formats, int link)
    {
        _out += c;
        _formats.push_back(formats);
        _linkOf.push_back(link);
    }

    // Where a single-character marker at i closes inside [i + 2, end) on its
    // line, or 0.
    size_t closing(size_t i, size_t end) const
    {
        const std::vector<size_t> &at = _closings[slot(markerFormat(_s[i]))];
        const std::vector<size_t>::const_iterator j = std::lower_bound(at.begin(), at.end(), i + 2);
        return j != at.end() && *j < end && _line[*j] == _line[i] ? *j : 0;
    }

    // Where ``` at i closes inside [i + 4, end), or 0.
    size_t closingMono(size_t i, size_t end) const
    {
        const size_t j = _s.find(L"```", i + 4);
        return j != std::wstring::npos && j + 3 <= end ? j : 0;
    }

    void emit(size_t b, size_t e, int formats, bool markers)
    {
        size_t i = b;
        while (i < e)
        {
            const int link = linkAt(i);
            if (link >= 0 && _links[link].end <= e)
            {
                for (size_t k = i; k < _links[link].end; ++k)
                    put(_s[k], formats | kLink, link);
                i = _links[link].end;
                continue;
            }
            const wchar_t c = _s[i];
            const bool opens = markers && (i == 0 || !alnum(_s[i - 1]));
            if (opens && c == L'`' && _s.compare(i, 3, L"```") == 0)
            {
                const size_t j = closingMono(i, e);
                if (j != 0)
                {
                    emit(i + 3, j, formats | kMono, false);
                    i = j + 3;
                    continue;
                }
            }
            const int format = markerFormat(c);
            if (opens && format != 0 && i + 1 < e && !space(_s[i + 1]) && _s[i + 1] != c)
            {
                const size_t j = closing(i, e);
                if (j != 0)
                {
                    emit(i + 1, j, formats | format, true);
                    i = j + 1;
                    continue;
                }
            }
            put(c, formats, -1);
            ++i;
        }
    }

    const std::wstring &_s;
    const std::vector<Link> _links;  // by begin
    std::vector<int> _linkStart;     // per source character: the link starting there, or -1
    std::vector<int> _line;          // per source character: its line
    std::vector<size_t> _closings[3];  // *, _, ~: where each may close, ascending
    std::wstring _out;
    std::vector<int> _formats;       // per character of _out
    std::vector<int> _linkOf;        // per character of _out: index into _links, or -1
};

} // namespace

RichText parseRichText(const std::wstring &source)
{
    Parser parser(source);
    return parser.run();
}

}} // namespace sup::data
