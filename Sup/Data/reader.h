#pragma once

// The app's one sup.db connection and the thread that owns it (spec §7.2) -
// Sup's Reader (sup/src/client/reader.*) with WorkerHost's JobToken. The UI
// thread never runs SQL: it queues a job, the job runs here and returns its
// continuation with the results captured by value, and that continuation
// runs on the UI thread through toUi (CoreDispatcher::RunAsync in the app).
//
// - A job token per model: a model that closes or asks anew cancels it, and
//   what is still in flight is dropped - checked before the job runs and
//   again on the UI thread before its continuation (a page may be gone).
// - The connection opens lazily and is dropped after a failed job: on a
//   first run sup.db does not exist until the core makes it, and the next
//   job must try again rather than keep a dead handle.
// - Win32 SRW lock and condition variable, not std::mutex: MSVC 2013's sits
//   on ConcRT (spec §7.2). std::thread itself was checked on the phone in
//   phase 0. Below normal priority: the UI thread comes first.
// - What toUi posts holds the token and the closures, never the Reader.
//
// Plain C++11, no WinRT.

#include <windows.h>

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <thread>

struct sqlite3;

namespace sup { namespace data {

// true: cancelled. Lives as long as a job or a continuation holds it.
typedef std::shared_ptr<std::atomic<bool> > JobToken;
JobToken newJobToken();
void cancelJob(const JobToken &token);

class Reader
{
public:
    typedef std::function<void(std::function<void()>)> ToUi;
    // Runs on the Reader thread; returns the continuation for the UI thread,
    // or an empty function when the read failed.
    typedef std::function<std::function<void()>(sqlite3 *)> Job;

    Reader(const std::string &utf8DbPath, ToUi toUi);
    // Stops the thread and waits for it: in tests and at process exit only -
    // the app's Reader lives as long as AppHost, and the UI never waits.
    ~Reader();

    void start();
    // Any thread. failed (may be empty) runs on the UI thread when sup.db
    // could not be opened or the job failed; neither runs once cancelled.
    void run(const JobToken &token, Job job, std::function<void()> failed);

private:
    Reader(const Reader &);
    Reader &operator=(const Reader &);

    struct Task
    {
        JobToken token;
        Job job;
        std::function<void()> failed;
    };

    void loop();

    const std::string _path;
    const ToUi _toUi;
    SRWLOCK _lock;
    CONDITION_VARIABLE _wake;
    std::deque<Task> _queue;   // under _lock
    bool _stop;                // under _lock
    std::thread _thread;
    sqlite3 *_db;              // the Reader thread's alone
};

}} // namespace sup::data
