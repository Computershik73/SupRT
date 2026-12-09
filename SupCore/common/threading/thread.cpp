#include "threading/thread.h"

#include <windows.h>

#include <cstring>

namespace sup {

namespace {
thread_local char t_name[16] = "?";
} // namespace

void setThreadNice(int nice)
{
    const int priority = nice > 0 ? THREAD_PRIORITY_BELOW_NORMAL : nice < 0 ? THREAD_PRIORITY_ABOVE_NORMAL
                                                                            : THREAD_PRIORITY_NORMAL;
    SetThreadPriority(GetCurrentThread(), priority);
}

void setThreadName(const char *name)
{
    std::strncpy(t_name, name, sizeof t_name - 1);
    t_name[sizeof t_name - 1] = '\0';
}

const char *threadName() { return t_name; }

} // namespace sup
