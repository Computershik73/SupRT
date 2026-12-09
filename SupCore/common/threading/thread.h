// Per-thread priority and naming. SupRT: Sup set the Linux nice value and the
// kernel's thread name; here the priority is SetThreadPriority's, and the name
// lives in the thread itself, for log lines - Windows names threads only from
// Windows 10 (SetThreadDescription, spec §5.2).
#ifndef SUP_THREAD_H
#define SUP_THREAD_H

namespace sup {

// nice > 0: below normal priority, < 0: above normal, 0: normal. The calling
// thread only (Windows threads do not inherit it).
void setThreadNice(int nice);
// Names the calling thread for log lines (15 chars kept, as on Linux).
void setThreadName(const char *name);
// The calling thread's name; "?" until it is given one.
const char *threadName();

} // namespace sup

#endif
