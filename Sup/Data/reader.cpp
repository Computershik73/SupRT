#include "Data/reader.h"

#include <sqlite3.h>

#include "Data/queries.h"

namespace sup { namespace data {

JobToken newJobToken()
{
    return std::make_shared<std::atomic<bool> >(false);
}

void cancelJob(const JobToken &token)
{
    if (token)
        token->store(true);
}

Reader::Reader(const std::string &utf8DbPath, ToUi toUi)
    : _path(utf8DbPath), _toUi(toUi), _stop(false), _db(nullptr)
{
    InitializeSRWLock(&_lock);
    InitializeConditionVariable(&_wake);
}

Reader::~Reader()
{
    AcquireSRWLockExclusive(&_lock);
    _stop = true;
    ReleaseSRWLockExclusive(&_lock);
    WakeConditionVariable(&_wake);
    if (_thread.joinable())
        _thread.join();
}

void Reader::start()
{
    if (!_thread.joinable())
        _thread = std::thread([this] { loop(); });
}

void Reader::run(const JobToken &token, Job job, std::function<void()> failed)
{
    Task t;
    t.token = token;
    t.job = job;
    t.failed = failed;
    AcquireSRWLockExclusive(&_lock);
    _queue.push_back(t);
    ReleaseSRWLockExclusive(&_lock);
    WakeConditionVariable(&_wake);
}

void Reader::loop()
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;)
    {
        Task t;
        AcquireSRWLockExclusive(&_lock);
        while (!_stop && _queue.empty())
            SleepConditionVariableSRW(&_wake, &_lock, INFINITE, 0);
        const bool stop = _stop;
        if (!stop)
        {
            t = _queue.front();
            _queue.pop_front();
        }
        ReleaseSRWLockExclusive(&_lock);
        if (stop)
            break;
        if (t.token->load())
            continue;  // cancelled while queued

        std::function<void()> done;
        if (!_db)
        {
            std::string error;
            _db = openReadOnly(_path, &error);
        }
        if (_db)
        {
            try
            {
                done = t.job(_db);
            }
            catch (...)
            {
                done = nullptr;  // as a failed read: nothing escapes the thread
            }
            if (!done)
            {
                sqlite3_close(_db);
                _db = nullptr;
            }
        }

        const JobToken token = t.token;
        const std::function<void()> failed = t.failed;
        try
        {
            if (done)
                _toUi([token, done] { if (!token->load()) done(); });
            else
                _toUi([token, failed] { if (!token->load() && failed) failed(); });
        }
        catch (...)
        {
            // No UI to post to (the window is closing): nobody waits for it.
        }
    }
    sqlite3_close(_db);
    _db = nullptr;
}

}} // namespace sup::data
