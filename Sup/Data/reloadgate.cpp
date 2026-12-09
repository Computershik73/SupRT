#include "Data/reloadgate.h"

namespace sup { namespace data {

bool ReloadGate::shown()
{
    if (loaded_ && !stale_)
        return false;
    loaded_ = true;
    stale_ = false;
    return true;
}

bool ReloadGate::resumed(bool onScreen)
{
    if (!loaded_)
        return false;  // never read: the first showing reads anyway
    if (onScreen)
        return true;
    stale_ = true;
    return false;
}

}} // namespace sup::data
