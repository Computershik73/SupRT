#include "Data/tileid.h"

namespace sup { namespace data {

std::string chatTileId(const std::string &jid)
{
    std::string id = jid.substr(0, 63);
    for (size_t i = 0; i < id.size(); ++i)
    {
        const char c = id[i];
        const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '_';
        if (!ok)
            id[i] = '_';
    }
    return id;
}

}} // namespace sup::data
