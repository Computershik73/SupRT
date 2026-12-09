#include "store/writer.h"

#include "db/db.h"
#include "log/log.h"
#include "threading/thread.h"

namespace sup::store {

namespace {
int64_t loadSeq(db::Db &db)
{
    db::Stmt s = db.prepare("SELECT value FROM meta WHERE key = 'seq'");
    return s.step() ? s.i64(0) : 0;
}
} // namespace

Writer::Writer(std::string path, CommitFn onCommit, Options opts)
    : path_(std::move(path))
    , onCommit_(std::move(onCommit))
    , opts_(opts)
{
    thread_ = std::thread([this] { run(); });
}

Writer::~Writer() { stop(); }

void Writer::post(Op op)
{
    if (!queue_.push(std::move(op))) SUP_WARN("db") << "writer stopped: operation dropped";
}

void Writer::stop()
{
    queue_.close();
    if (thread_.joinable()) thread_.join();
}

namespace {
constexpr int kFull = 13;  // SQLITE_FULL
bool isFull(const std::exception &e)
{
    const db::Error *d = dynamic_cast<const db::Error *>(&e);
    return d && d->code == kFull;
}
// SQLITE_CORRUPT / SQLITE_NOTADB: no later write can succeed; the writer stops.
bool isCorrupt(const std::exception &e)
{
    const db::Error *d = dynamic_cast<const db::Error *>(&e);
    return d && (d->code == 11 || d->code == 26);
}
} // namespace

// One transaction over `batch`. On failure every operation is retried in a
// transaction of its own, so one bad operation costs only itself. A full disk
// is not the operation's fault: `full` is set and `batch` keeps what has not
// been written, to be retried later.
bool Writer::apply(db::Db &db, std::vector<Op> &batch, int64_t seq, std::set<int64_t> &chats,
                   std::vector<std::function<void()>> &after, bool &full)
{
    full = false;
    db::Stmt setSeq = db.prepare("UPDATE meta SET value = ?1 WHERE key = 'seq'");
    try {
        db::Transaction t(db);
        Txn txn(db, seq);
        for (Op &op : batch) op(txn);
        setSeq.bind(1, seq).exec();
        t.commit();
        chats = std::move(txn.chats_);
        after = std::move(txn.after_);
        batch.clear();
        return true;
    } catch (const std::exception &e) {
        if (isCorrupt(e)) throw;
        if (isFull(e)) {
            full = true;
            return false;
        }
        SUP_WARN("db") << "batch of" << batch.size() << "failed, retrying one by one:" << e.what();
    }

    bool any = false;
    size_t done = 0;
    for (; done < batch.size(); ++done) {
        try {
            db::Transaction t(db);
            Txn txn(db, seq);
            batch[done](txn);
            setSeq.bind(1, seq).exec();
            t.commit();
            chats.insert(txn.chats_.begin(), txn.chats_.end());
            for (auto &fn : txn.after_) after.push_back(std::move(fn));
            any = true;
        } catch (const std::exception &e) {
            if (isCorrupt(e)) throw;
            if (isFull(e)) {
                full = true;
                break;
            }
            SUP_WARN("db") << "write operation dropped:" << e.what();
        }
    }
    batch.erase(batch.begin(), batch.begin() + done);
    return any;
}

void Writer::fail(int code, const std::string &message)
{
    if (opts_.failed) opts_.failed(code, message);
}

void Writer::run()
{
    setThreadName("sup-writer");
    try {
        // SupRT: 32 MB of mmap, not Sup's 64 - a 32-bit process under WP8.1's
        // app memory limit (spec §6).
        db::Db db(path_, db::Mode::Writer, {.cacheKiB = 4096, .mmapBytes = 32 << 20});
        int64_t seq = loadSeq(db);
        bool dirty = false;
        bool full = false;          // the last attempt found the disk full
        std::vector<Op> batch;      // non-empty between attempts only while full

        for (;;) {
            if (batch.empty()) {
                std::optional<Op> first = queue_.pop(opts_.idleCheckpoint);
                if (!first) {
                    if (queue_.closed()) break;
                    if (dirty) {  // idle: fold the WAL back without blocking readers
                        db.exec("PRAGMA wal_checkpoint(PASSIVE)");
                        dirty = false;
                    }
                    continue;
                }
                batch.push_back(std::move(*first));
            }

            // Group commit: take what is already queued, up to the per-transaction
            // budget. Never waits for more, so a lone write commits at once.
            const auto deadline = std::chrono::steady_clock::now() + opts_.maxTxn;
            while (batch.size() < opts_.maxOps && std::chrono::steady_clock::now() < deadline) {
                std::optional<Op> op = queue_.tryPop();
                if (!op) break;
                batch.push_back(std::move(*op));
            }

            std::set<int64_t> chats;
            std::vector<std::function<void()>> after;
            const size_t ops = batch.size();
            bool nowFull = false;
            if (apply(db, batch, seq + 1, chats, after, nowFull)) {
                ++seq;
                dirty = true;
                SUP_LOG("db") << "commit seq" << seq << "ops" << ops - batch.size();
                if (onCommit_) onCommit_(Committed{seq, std::vector<int64_t>(chats.begin(), chats.end())});
                for (auto &fn : after) {
                    try {
                        fn();
                    } catch (const std::exception &e) {
                        SUP_WARN("db") << "after commit:" << e.what();
                    }
                }
            }
            if (nowFull) {
                if (!full) {
                    SUP_WARN("db") << "disk full:" << batch.size() << "writes wait";
                    fail(kFull, "database or disk is full");
                }
                full = true;
                // ponytail: the queue grows while the disk is full; live traffic is small.
                if (queue_.waitClosed(opts_.fullRetry)) {
                    SUP_WARN("db") << "stopped while the disk is full:" << batch.size() << "writes lost";
                    break;
                }
                continue;
            }
            batch.clear();
            if (full) {
                full = false;
                SUP_LOG("db") << "writing again";
                fail(0, std::string());
            }
        }
    } catch (const std::exception &e) {
        SUP_WARN("db") << "writer failed:" << e.what();
        queue_.close();
        const db::Error *d = dynamic_cast<const db::Error *>(&e);
        fail(d ? d->code : 1, e.what());  // 1 = SQLITE_ERROR
    }
}

} // namespace sup::store
