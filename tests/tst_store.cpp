// Sup's tst_store (sup/tests/tst_store.cpp) on googletest: the schema, the
// writer's group commits, seq, full disk and dead writer.

#include <gtest/gtest.h>

#include "testutil.h"

#include <atomic>
#include <mutex>

#include "db/db.h"
#include "store/records.h"
#include "store/schema.h"
#include "store/writer.h"

using namespace sup;

namespace {

void migrated(const std::string &path)
{
    db::Db db(path, db::Mode::Writer);
    store::migrate(db);
}

int64_t count(db::Db &db, const char *sql)
{
    db::Stmt s = db.prepare(sql);
    return s.step() ? s.i64(0) : -1;
}

// Collects writer commits (delivered on the writer thread).
struct Commits {
    std::mutex m;
    std::vector<store::Committed> list;
    store::Writer::CommitFn fn()
    {
        return [this](store::Committed c) {
            std::lock_guard<std::mutex> lk(m);
            list.push_back(std::move(c));
        };
    }
    size_t size()
    {
        std::lock_guard<std::mutex> lk(m);
        return list.size();
    }
};

store::Writer::Op insertChat(int64_t id, const char *jid)
{
    return [id, jid](store::Txn &t) {
        t.db().prepare("INSERT INTO chats (id, jid, seq) VALUES (?1, ?2, ?3)").bind(1, id).bind(2, jid).bind(3, t.seq()).exec();
        t.touchChat(id);
    };
}

} // namespace

TEST(Store, migratesFreshDatabase)
{
    TempDir dir;
    const std::string path = dir.file("sup.db");
    migrated(path);
    db::Db db(path, db::Mode::Writer);
    ASSERT_EQ(db.userVersion(), db::kSchemaVersion);
    ASSERT_EQ(count(db, "SELECT count(*) FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'messages_fts%'"),
             int64_t(11));  // 7 + reactions, receipts (v4) + stickers (v8) + calls (SupRT v2)
    ASSERT_EQ(count(db, "SELECT value FROM meta WHERE key = 'seq'"), int64_t(0));
    db::Stmt mode = db.prepare("PRAGMA journal_mode");
    ASSERT_TRUE(mode.step());
    ASSERT_EQ(std::string(mode.text(0)), std::string("wal"));
    store::migrate(db);  // already current: a no-op
    ASSERT_EQ(db.userVersion(), db::kSchemaVersion);
}

TEST(Store, ftsFollowsEditAndDelete)
{
    TempDir dir;
    const std::string path = dir.file("sup.db");
    migrated(path);
    db::Db db(path, db::Mode::Writer);
    db.exec("INSERT INTO chats (id, jid) VALUES (1, 'a@s.whatsapp.net')");
    db.exec("INSERT INTO messages (id, chat, wa_id, ts, text) VALUES (1, 1, 'X', 0, 'meet at the station')");
    ASSERT_EQ(count(db, "SELECT count(*) FROM messages_fts WHERE messages_fts MATCH 'station'"), int64_t(1));
    db.exec("UPDATE messages SET text = 'meet at the airport' WHERE id = 1");
    ASSERT_EQ(count(db, "SELECT count(*) FROM messages_fts WHERE messages_fts MATCH 'station'"), int64_t(0));
    ASSERT_EQ(count(db, "SELECT count(*) FROM messages_fts WHERE messages_fts MATCH 'airport'"), int64_t(1));
    db.exec("DELETE FROM messages WHERE id = 1");
    ASSERT_EQ(count(db, "SELECT count(*) FROM messages_fts WHERE messages_fts MATCH 'airport'"), int64_t(0));
}

TEST(Store, ftsMatchesCyrillicCaseInsensitive)
{
    TempDir dir;
    const std::string path = dir.file("sup.db");
    migrated(path);
    db::Db db(path, db::Mode::Writer);
    db.exec("INSERT INTO chats (id, jid) VALUES (1, 'a@s.whatsapp.net')");
    db.exec("INSERT INTO messages (id, chat, wa_id, ts, text) VALUES (1, 1, 'X', 0, 'Привет, Ёжик!')");
    ASSERT_EQ(count(db, "SELECT count(*) FROM messages_fts WHERE messages_fts MATCH 'привет'"), int64_t(1));
    ASSERT_EQ(count(db, "SELECT count(*) FROM messages_fts WHERE messages_fts MATCH 'ежик'"), int64_t(1));  // ё = е
}

// The favorite stickers: kept, replaced, removed.
TEST(Store, stickers)
{
    TempDir dir;
    const std::string path = dir.file("sup.db");
    migrated(path);
    db::Db db(path, db::Mode::Writer);
    {
        db::Transaction t(db);
        store::Txn txn(db, 1);
        store::StickerRec r;
        r.key = "H";
        r.mediaKey = "k1";
        store::putSticker(txn, r);
        store::setStickerFile(txn, "H", 2, "/s/H.webp");
        store::putSticker(txn, r);  // the same media: the file stays
        t.commit();
    }
    ASSERT_EQ(count(db, "SELECT state FROM stickers WHERE key = 'H'"), int64_t(2));
    {
        db::Transaction t(db);
        store::Txn txn(db, 2);
        store::StickerRec r;
        r.key = "H";
        r.mediaKey = "k2";  // another file under the hash: fetched again
        store::putSticker(txn, r);
        t.commit();
    }
    ASSERT_EQ(count(db, "SELECT state FROM stickers WHERE key = 'H'"), int64_t(0));
    {
        db::Transaction t(db);
        store::Txn txn(db, 3);
        store::removeSticker(txn, "H");
        t.commit();
    }
    ASSERT_EQ(count(db, "SELECT count(*) FROM stickers"), int64_t(0));
}

// Older development databases are refused. SupRT: version 1 is the first, so
// no older number but a fresh 0 exists; what is left to refuse is a database
// numbered the other way - Sup's own v9 sup.db, copied from an N9.
// SupRT v1 -> v2 adds the call log and keeps what is there: phones and the
// emulator's saved sign-in carry v1 databases.
TEST(Store, migratesV1ToV2KeepingData)
{
    TempDir dir;
    const std::string path = dir.file("sup.db");
    migrated(path);
    {
        db::Db db(path, db::Mode::Writer);  // made back into a v1 database
        db.exec("DROP TABLE calls; INSERT INTO chats (jid) VALUES ('79001111111@s.whatsapp.net');");
        db.setUserVersion(1);
    }
    migrated(path);
    db::Db db(path, db::Mode::Writer);
    ASSERT_EQ(db.userVersion(), 2);
    ASSERT_EQ(count(db, "SELECT count(*) FROM sqlite_master WHERE type = 'table' AND name = 'calls'"), int64_t(1));
    ASSERT_EQ(count(db, "SELECT count(*) FROM chats"), int64_t(1));
}

TEST(Store, freshHasCalls)
{
    TempDir dir;
    const std::string path = dir.file("sup.db");
    migrated(path);
    db::Db db(path, db::Mode::Writer);
    ASSERT_EQ(db.userVersion(), 2);
    ASSERT_EQ(count(db, "SELECT count(*) FROM calls"), int64_t(0));
}

// A call's row reaches the UI as its chat in Changed, like a message's.
TEST(Store, recordCallTouchesItsChat)
{
    TempDir dir;
    const std::string path = dir.file("sup.db");
    migrated(path);
    Commits commits;
    {
        store::Writer w(path, commits.fn());
        w.post([](store::Txn &t) {
            store::CallRecord r;
            r.waId = "C1";
            r.peerJid = "79001111111@s.whatsapp.net";
            r.ts = 1000;
            store::recordCall(t, r);
        });
    }
    ASSERT_EQ(commits.size(), size_t(1));
    db::Db db(path, db::Mode::Writer);
    ASSERT_EQ(commits.list[0].chats, std::vector<int64_t>{count(db, "SELECT chat FROM calls")});
}

TEST(Store, refusesOlderSchema)
{
    TempDir dir;
    db::Db db(dir.file("sup.db"), db::Mode::Writer);
    db.setUserVersion(9);
    EXPECT_THROW(store::migrate(db), std::runtime_error);
}

TEST(Store, refusesNewerSchema)
{
    TempDir dir;
    db::Db db(dir.file("sup.db"), db::Mode::Writer);
    db.setUserVersion(db::kSchemaVersion + 1);
    EXPECT_THROW(store::migrate(db), std::runtime_error);
}

// Everything queued before the writer drains goes into one transaction: one seq.
TEST(Store, groupCommitsQueuedOps)
{
    TempDir dir;
    const std::string path = dir.file("sup.db");
    migrated(path);
    Commits commits;
    std::atomic<int> ran(0), lost(0);
    {
        // Hold the writer inside a first transaction while the rest queue up:
        // they then drain into the next transaction together.
        std::atomic<bool> running(false), go(false);
        store::Writer w(path, commits.fn());
        w.post([&](store::Txn &) {
            running = true;
            while (!go) std::this_thread::yield();
        });
        while (!running) std::this_thread::yield();
        w.post(insertChat(1, "a@s.whatsapp.net"));
        w.post(insertChat(2, "b@s.whatsapp.net"));
        w.post([&](store::Txn &t) { t.afterCommit([&] { ++ran; }); });
        w.post([&](store::Txn &t) {
            t.afterCommit([&] { ++lost; });
            throw std::runtime_error("rolled back");
        });
        w.post(insertChat(1, "dup@s.whatsapp.net"));  // fails: id taken
        go = true;
    }  // stop(): drains and joins

    // Side effects follow the commit: once despite the retry, never for a rollback.
    ASSERT_EQ(ran.load(), 1);
    ASSERT_EQ(lost.load(), 0);

    ASSERT_EQ(commits.list.size(), size_t(2));
    ASSERT_EQ(commits.list[0].seq, int64_t(1));
    ASSERT_TRUE(commits.list[0].chats.empty());
    // The failing op made the batch retry one by one: its siblings still landed, same seq.
    ASSERT_EQ(commits.list[1].seq, int64_t(2));
    ASSERT_TRUE(commits.list[1].chats == std::vector<int64_t>({1, 2}));

    db::Db db(path, db::Mode::Reader);
    ASSERT_EQ(count(db, "SELECT count(*) FROM chats"), int64_t(2));
    ASSERT_EQ(count(db, "SELECT count(*) FROM chats WHERE seq = 2"), int64_t(2));
    ASSERT_EQ(count(db, "SELECT value FROM meta WHERE key = 'seq'"), int64_t(2));
}

TEST(Store, seqPersistsAcrossWriters)
{
    TempDir dir;
    const std::string path = dir.file("sup.db");
    migrated(path);
    Commits commits;
    {
        store::Writer w(path, commits.fn());
        w.post(insertChat(1, "a@s.whatsapp.net"));
    }
    {
        store::Writer w(path, commits.fn());
        w.post(insertChat(2, "b@s.whatsapp.net"));
    }
    ASSERT_EQ(commits.list.size(), size_t(2));
    ASSERT_EQ(commits.list[1].seq, int64_t(2));
}

// SQLITE_FULL: the batch is kept (not retried op by op and dropped), the
// failure is reported, retried later, and the recovery reported too.
TEST(Store, diskFullState)
{
    TempDir dir;
    const std::string path = dir.file("sup.db");
    migrated(path);
    Commits commits;
    std::mutex m;
    std::vector<int> reports;
    std::atomic<int> fullLeft(2), sibling(0);
    {
        store::Writer::Options opts;
        opts.fullRetry = std::chrono::milliseconds(20);
        opts.failed = [&](int code, std::string) {
            std::lock_guard<std::mutex> lk(m);
            reports.push_back(code);
        };
        store::Writer w(path, commits.fn(), opts);
        std::atomic<bool> running(false), go(false);
        w.post([&](store::Txn &) {
            running = true;
            while (!go) std::this_thread::yield();
        });
        while (!running) std::this_thread::yield();
        w.post([&](store::Txn &t) {
            if (fullLeft > 0) {
                --fullLeft;
                throw db::Error(13, "database or disk is full");  // SQLITE_FULL
            }
            insertChat(1, "a@s.whatsapp.net")(t);
        });
        w.post([&](store::Txn &t) { t.afterCommit([&] { ++sibling; }); });
        go = true;
        SUP_TRY_EXPECT(commits.size() == 2, 5000);
    }
    ASSERT_EQ(fullLeft.load(), 0);
    ASSERT_EQ(sibling.load(), 1);  // kept with its batch, committed once
    ASSERT_TRUE(reports == std::vector<int>({13, 0}));  // full, then recovered
    db::Db db(path, db::Mode::Reader);
    ASSERT_EQ(count(db, "SELECT count(*) FROM chats"), int64_t(1));
}

// Stopping while the disk is full does not wait for space.
TEST(Store, stopWhileFullDoesNotHang)
{
    TempDir dir;
    const std::string path = dir.file("sup.db");
    migrated(path);
    store::Writer::Options opts;
    opts.fullRetry = std::chrono::milliseconds(60000);
    store::Writer w(path, nullptr, opts);
    w.post([](store::Txn &) { throw db::Error(13, "database or disk is full"); });
    const auto start = std::chrono::steady_clock::now();
    w.stop();
    ASSERT_TRUE(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(2000));
}

// A writer that cannot open sup.db says so; nothing runs.
TEST(Store, openFailureReported)
{
    TempDir dir;
    std::atomic<int> code(-1), ran(0);
    store::Writer::Options opts;
    opts.failed = [&](int c, std::string) { code = c; };
    store::Writer w(dir.file("missing/sup.db"), nullptr, opts);
    w.post([&](store::Txn &) { ++ran; });
    SUP_TRY_EXPECT(code != -1, 5000);
    w.stop();
    ASSERT_EQ(code.load(), 14);  // SQLITE_CANTOPEN
    ASSERT_EQ(ran.load(), 0);
}

// A corrupt database is not one operation's fault: the writer stops and says so.
TEST(Store, corruptionIsFatal)
{
    TempDir dir;
    const std::string path = dir.file("sup.db");
    migrated(path);
    std::atomic<int> code(-1), ran(0);
    store::Writer::Options opts;
    opts.failed = [&](int c, std::string) { code = c; };
    store::Writer w(path, nullptr, opts);
    w.post([](store::Txn &) { throw db::Error(11, "database disk image is malformed"); });
    SUP_TRY_EXPECT(code != -1, 5000);
    w.post([&](store::Txn &) { ++ran; });
    w.stop();
    ASSERT_EQ(code.load(), 11);  // SQLITE_CORRUPT
    ASSERT_EQ(ran.load(), 0);
}

TEST(Store, opsAfterStopAreDropped)
{
    TempDir dir;
    const std::string path = dir.file("sup.db");
    migrated(path);
    Commits commits;
    store::Writer w(path, commits.fn());
    w.stop();
    w.post(insertChat(1, "a@s.whatsapp.net"));
    ASSERT_EQ(commits.list.size(), size_t(0));
}

// The UI's connection: sees commits, cannot write.
TEST(Store, readerIsReadOnly)
{
    TempDir dir;
    const std::string path = dir.file("sup.db");
    migrated(path);
    db::Db reader(path, db::Mode::Reader);
    {
        store::Writer w(path, nullptr);
        w.post(insertChat(1, "a@s.whatsapp.net"));
    }
    ASSERT_EQ(count(reader, "SELECT count(*) FROM chats"), int64_t(1));
    EXPECT_THROW(reader.exec("DELETE FROM chats"), db::Error);
}

TEST(Store, readerNeedsExistingFile)
{
    TempDir dir;
    EXPECT_THROW(db::Db(dir.file("missing.db"), db::Mode::Reader), db::Error);
}

