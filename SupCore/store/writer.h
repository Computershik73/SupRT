// The only writer of sup.db (spec §2): a plain thread draining a queue of write
// operations into group-committed transactions, each stamped with one `seq`.
#pragma once
#include <chrono>
#include <functional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "threading/blockingqueue.h"

namespace sup::db {
class Db;
}

namespace sup::store {

// What one write operation sees: the connection, the transaction's seq (stamp
// it on every row you touch) and a place to report touched chats.
class Txn {
public:
    Txn(db::Db &db, int64_t seq) : db_(db), seq_(seq) {}
    db::Db &db() { return db_; }
    int64_t seq() const { return seq_; }
    void touchChat(int64_t chatId) { chats_.insert(chatId); }
    // Runs on the writer thread once this transaction has committed; dropped
    // with a rollback. Side effects (notifications) never see a write that did
    // not happen, and never twice when a failed batch is retried op by op.
    void afterCommit(std::function<void()> fn) { after_.push_back(std::move(fn)); }

private:
    friend class Writer;
    db::Db &db_;
    int64_t seq_;
    std::set<int64_t> chats_;
    std::vector<std::function<void()>> after_;
};

struct Committed {
    int64_t seq;
    std::vector<int64_t> chats;  // sorted, unique
};

class Writer {
public:
    using Op = std::function<void(Txn &)>;
    using CommitFn = std::function<void(Committed)>;  // runs on the writer thread

    struct Options {
        size_t maxOps = 500;                                // per transaction
        std::chrono::milliseconds maxTxn{50};               // time budget per transaction
        std::chrono::milliseconds idleCheckpoint{5000};     // PASSIVE checkpoint after this idle time
        std::chrono::milliseconds fullRetry{30000};         // SQLITE_FULL: writes wait, retried this often
        // sup.db cannot be opened (the writer is dead), or the disk is full;
        // code 0 = writing again. Runs on the writer thread.
        std::function<void(int sqliteCode, std::string message)> failed;
    };

    // Opens `path` (already migrated) on its own thread. `onCommit` follows every commit.
    Writer(std::string path, CommitFn onCommit, Options opts);
    Writer(std::string path, CommitFn onCommit) : Writer(std::move(path), std::move(onCommit), Options()) {}
    ~Writer();  // stop()

    // Queues an operation. Operations run in order; an operation that throws is
    // dropped (logged) without taking its batch down.
    void post(Op op);
    // Applies everything already queued, then joins the thread. Idempotent.
    void stop();

private:
    void run();
    bool apply(db::Db &db, std::vector<Op> &batch, int64_t seq, std::set<int64_t> &chats,
               std::vector<std::function<void()>> &after, bool &full);
    void fail(int code, const std::string &message);

    std::string path_;
    CommitFn onCommit_;
    Options opts_;
    BlockingQueue<Op> queue_;
    std::thread thread_;
};

} // namespace sup::store
