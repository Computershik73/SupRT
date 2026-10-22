#include "Data/rows.h"

namespace sup { namespace data {

std::string phoneTitle(const std::string &jid)
{
    const size_t at = jid.find('@');
    if (at == std::string::npos)
        return jid;
    if (jid.compare(at, std::string::npos, "@s.whatsapp.net") == 0)
        return "+" + jid.substr(0, at);
    return jid.substr(0, at);
}

}} // namespace sup::data
