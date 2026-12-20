// supd's log line: printf's, after the time and the phone's uptime - a reset is
// read against the boot (issue #2).
// One printf per line: stdout is unbuffered, so lines from the core's, the
// toaster's and the fuse's threads stay whole.
#pragma once

#include <windows.h>

#include <cstdarg>
#include <cstdio>

namespace sup {
namespace supd {

inline void say(const char *fmt, ...)
{
    char body[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(body, sizeof body, fmt, ap);
    va_end(ap);
    SYSTEMTIME t;
    GetLocalTime(&t);
    printf("%02u:%02u:%02u.%03u +%llus %s", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds,
           GetTickCount64() / 1000, body);
}

} // namespace supd
} // namespace sup
