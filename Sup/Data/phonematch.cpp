#include "Data/phonematch.h"

#include "Data/phoneformat.h"

namespace sup { namespace data {

std::string internationalDigits(const std::string &number, const std::string &myJid)
{
    std::string digits;
    bool plus = false;
    for (size_t i = 0; i < number.size(); ++i)
    {
        const char c = number[i];
        if (c >= '0' && c <= '9')
            digits += c;
        else if (c == '+' && digits.empty())
            plus = true;
    }
    if (digits.size() < 6)
        return std::string();
    if (plus)
        return digits;
    if (digits.compare(0, 2, "00") == 0)
        return digits.substr(2);
    const std::string mine = myJid.substr(0, myJid.find('@'));
    const std::string code = callingCodeOf(mine);
    if (code.empty())
        return digits;
    if (digits[0] == '0' || (code == "7" && digits[0] == '8'))
        digits.erase(0, 1);
    return code + digits;
}

std::string userJid(const std::string &digits)
{
    return digits + "@s.whatsapp.net";
}

std::string bareJid(const std::string &jid)
{
    const size_t colon = jid.find(':'), at = jid.find('@');
    return colon < at && at != std::string::npos ? jid.substr(0, colon) + jid.substr(at) : jid;
}

bool onWhatsApp(const std::vector<std::string> &numbers, const std::string &myJid, const std::set<std::string> &knownJids)
{
    for (size_t i = 0; i < numbers.size(); ++i)
    {
        const std::string digits = internationalDigits(numbers[i], myJid);
        if (!digits.empty() && knownJids.count(userJid(digits)) != 0)
            return true;
    }
    return false;
}

}} // namespace sup::data
