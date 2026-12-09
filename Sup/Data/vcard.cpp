#include "Data/vcard.h"

namespace sup { namespace data {

namespace {

std::string escaped(const std::string &s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); ++i)
    {
        const char c = s[i];
        if (c == '\\' || c == ',' || c == ';')
            out += '\\';
        if (c == '\r')
            continue;
        if (c == '\n')
            out += "\\n";
        else
            out += c;
    }
    return out;
}

} // namespace

std::string makeVcard(const std::string &name, const std::vector<std::string> &phones,
                      const std::vector<std::string> &digits, const std::vector<std::string> &emails)
{
    const std::string n = escaped(name);
    std::string card = "BEGIN:VCARD\nVERSION:3.0\nN:" + n + ";;;;\nFN:" + n + "\n";
    for (size_t i = 0; i < phones.size(); ++i)
    {
        const std::string wa = i < digits.size() && !digits[i].empty() ? ";waid=" + digits[i] : std::string();
        card += "TEL;type=CELL;type=VOICE" + wa + ":" + escaped(phones[i]) + "\n";
    }
    for (size_t i = 0; i < emails.size(); ++i)
        card += "EMAIL;type=INTERNET:" + escaped(emails[i]) + "\n";
    return card + "END:VCARD";
}

}} // namespace sup::data
