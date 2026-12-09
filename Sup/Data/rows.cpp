#include "Data/rows.h"

namespace sup { namespace data {

namespace {

const char kHex[] = "0123456789ABCDEF";

} // namespace

std::string phoneTitle(const std::string &jid)
{
    const size_t at = jid.find('@');
    if (at == std::string::npos)
        return jid;
    if (jid.compare(at, std::string::npos, "@s.whatsapp.net") == 0)
        return "+" + jid.substr(0, at);
    return jid.substr(0, at);
}

std::string localFileUri(const std::string &localFolder, const std::string &path)
{
    if (path.empty() || localFolder.empty() || path.size() <= localFolder.size())
        return std::string();
    for (size_t i = 0; i < localFolder.size(); ++i)
    {
        char a = path[i], b = localFolder[i];
        if (a == '\\')
            a = '/';
        if (b == '\\')
            b = '/';
        if (a >= 'A' && a <= 'Z')
            a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z')
            b = static_cast<char>(b - 'A' + 'a');
        if (a != b)
            return std::string();
    }
    size_t i = localFolder.size();
    if (path[i] != '\\' && path[i] != '/')
        return std::string();
    std::string out = "ms-appdata:///local";
    for (; i < path.size(); ++i)
    {
        const unsigned char c = static_cast<unsigned char>(path[i]);
        if (c == '\\' || c == '/')
            out += '/';
        else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                 c == '-' || c == '.' || c == '_' || c == '~' || c == '@' || c == '+' || c == ',' || c == '=')
            out += static_cast<char>(c);
        else
        {
            out += '%';
            out += kHex[c >> 4];
            out += kHex[c & 15];
        }
    }
    return out;
}

}} // namespace sup::data
