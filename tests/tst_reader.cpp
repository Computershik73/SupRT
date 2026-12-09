// Sup/Data/reader on the host: the app's database thread. toUi here is a
// queue the test drains on its own thread, as the app's CoreDispatcher would
// on the UI thread.

#include <gtest/gtest.h>

#include "testutil.h"

#include <deque>
#include <functional>
#include <mutex>

#include "Data/queries.h"
#include "Data/reader.h"
#include "db/db.h"
#include "store/schema.h"

namespace data = sup::data;

namespace {

// The "UI thread": what the Reader posts, run when the test drains it.
class UiQueue {
public:
    data::Reader::ToUi poster()
    {
        return [this](std::function<void()> fn) {
            std::lock_guard<std::mutex> lk(m_);
            q_.push_back(fn);
        };
    }
    size_t size()
    {
        std::lock_guard<std::mutex> lk(m_);
        return q_.size();
    }
    void drain()
    {
        for (;;) {
            std::function<void()> fn;
            {
                std::lock_guard<std::mutex> lk(m_);
                if (q_.empty()) return;
                fn = q_.front();
                q_.pop_front();
            }
            fn();
        }
    }

private:
    std::mutex m_;
    std::deque<std::function<void()>> q_;
};

void coreCreates(const std::string &path)
{
    sup::db::Db db(path, sup::db::Mode::Writer);
    sup::store::migrate(db);
}

} // namespace

TEST(Reader, RunsInOrder)
{
    TempDir dir;
    coreCreates(dir.file("sup.db"));
    UiQueue ui;
    data::Reader reader(dir.file("sup.db"), ui.poster());
    reader.start();
    const data::JobToken token = data::newJobToken();
    std::vector<int> got;
    int failures = 0;
    for (int i = 0; i < 50; ++i) {
        reader.run(token, [i, &got](sqlite3 *db) -> std::function<void()> {
            EXPECT_NE(db, nullptr);
            return [i, &got] { got.push_back(i); };
        }, [&failures] { ++failures; });
    }
    SUP_TRY_EXPECT(ui.size() == 50, 5000);
    ui.drain();
    ASSERT_EQ(got.size(), 50u);
    for (int i = 0; i < 50; ++i)
        EXPECT_EQ(got[i], i);
    EXPECT_EQ(failures, 0);
}

TEST(Reader, CancelledDropsBoth)
{
    TempDir dir;  // no sup.db: the job fails
    UiQueue ui;
    data::Reader reader(dir.file("sup.db"), ui.poster());
    reader.start();
    const data::JobToken ok = data::newJobToken();
    const data::JobToken cancelled = data::newJobToken();
    int results = 0, failures = 0;
    reader.run(cancelled, [&results](sqlite3 *) -> std::function<void()> { return [&results] { ++results; }; },
               [&failures] { ++failures; });
    reader.run(ok, [&results](sqlite3 *) -> std::function<void()> { return [&results] { ++results; }; },
               [&failures] { ++failures; });
    SUP_TRY_EXPECT(ui.size() == 2, 5000);
    data::cancelJob(cancelled);  // after the reader answered, before the UI ran it
    ui.drain();
    EXPECT_EQ(results, 0);
    EXPECT_EQ(failures, 1);  // ok's
}

TEST(Reader, MissingDbFailsThenOpens)
{
    TempDir dir;
    const std::string path = dir.file("sup.db");
    UiQueue ui;
    data::Reader reader(path, ui.poster());
    reader.start();
    const data::JobToken token = data::newJobToken();

    bool full = false;
    int failures = 0;
    auto readAll = [&full](sqlite3 *db) -> std::function<void()> {
        data::ChatsResult r;
        std::string error;
        if (!data::readChats(db, -1, std::vector<int64_t>(), &r, &error)) return std::function<void()>();
        return [&full, r] { full = r.full; };
    };
    reader.run(token, readAll, [&failures] { ++failures; });
    SUP_TRY_EXPECT(ui.size() == 1, 5000);
    ui.drain();
    EXPECT_EQ(failures, 1);
    EXPECT_FALSE(full);

    coreCreates(path);
    reader.run(token, readAll, [&failures] { ++failures; });
    SUP_TRY_EXPECT(ui.size() == 1, 5000);
    ui.drain();
    EXPECT_EQ(failures, 1);
    EXPECT_TRUE(full);
}

TEST(Reader, FailedQueryReopens)
{
    TempDir dir;
    coreCreates(dir.file("sup.db"));
    UiQueue ui;
    data::Reader reader(dir.file("sup.db"), ui.poster());
    reader.start();
    const data::JobToken token = data::newJobToken();
    std::vector<sqlite3 *> conns;
    int failures = 0;
    reader.run(token, [&conns](sqlite3 *db) -> std::function<void()> {
        conns.push_back(db);
        return std::function<void()>();  // a failed read
    }, [&failures] { ++failures; });
    reader.run(token, [&conns](sqlite3 *db) -> std::function<void()> {
        conns.push_back(db);
        return [] {};
    }, [&failures] { ++failures; });
    SUP_TRY_EXPECT(ui.size() == 2, 5000);
    ui.drain();
    EXPECT_EQ(failures, 1);
    ASSERT_EQ(conns.size(), 2u);
    EXPECT_NE(conns[1], nullptr);
}
