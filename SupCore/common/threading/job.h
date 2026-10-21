// Per-operation cancellation flag (from MeeTube). Pure C++: a JobToken is handed
// to every async continuation so a delivery can drop its work if the operation
// was canceled meanwhile. Set from the owning thread only, read anywhere;
// monotonic (never un-canceled), so a relaxed load is enough.
#ifndef SUP_JOB_H
#define SUP_JOB_H
#include <atomic>
#include <memory>

namespace sup {

struct JobState {
    std::atomic<bool> canceled;
    JobState() : canceled(false) {}
};
typedef std::shared_ptr<JobState> JobToken;

inline JobToken newJob() { return std::make_shared<JobState>(); }
inline bool live(const JobToken &t) { return t && !t->canceled.load(std::memory_order_relaxed); }
inline void cancel(const JobToken &t)
{
    if (t) t->canceled.store(true, std::memory_order_relaxed);
}

} // namespace sup

#endif
