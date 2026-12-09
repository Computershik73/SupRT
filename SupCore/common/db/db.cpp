#include "db/db.h"

#include <sqlite3.h>

namespace sup::db {

namespace {
[[noreturn]] void fail(sqlite3 *db, int rc)
{
    throw Error(rc & 0xff, std::string("sqlite: ") + (db ? sqlite3_errmsg(db) : sqlite3_errstr(rc)));
}
} // namespace

Stmt::Stmt(sqlite3 *db, std::string_view sql)
{
    const int rc = sqlite3_prepare_v3(db, sql.data(), static_cast<int>(sql.size()),
                                      SQLITE_PREPARE_PERSISTENT, &s_, nullptr);
    if (rc != SQLITE_OK) fail(db, rc);
}

Stmt::~Stmt() { sqlite3_finalize(s_); }

void Stmt::check(int rc) const
{
    if (rc != SQLITE_OK) fail(sqlite3_db_handle(s_), rc);
}

Stmt &Stmt::bind(int i, int64_t v)
{
    check(sqlite3_bind_int64(s_, i, v));
    return *this;
}

Stmt &Stmt::bind(int i, std::string_view text)
{
    check(sqlite3_bind_text(s_, i, text.data(), static_cast<int>(text.size()), SQLITE_TRANSIENT));
    return *this;
}

Stmt &Stmt::bindBlob(int i, std::string_view bytes)
{
    check(sqlite3_bind_blob(s_, i, bytes.data(), static_cast<int>(bytes.size()), SQLITE_TRANSIENT));
    return *this;
}

Stmt &Stmt::bindNull(int i)
{
    check(sqlite3_bind_null(s_, i));
    return *this;
}

bool Stmt::step()
{
    const int rc = sqlite3_step(s_);
    if (rc == SQLITE_ROW) return true;
    if (rc == SQLITE_DONE) return false;
    sqlite3 *db = sqlite3_db_handle(s_);
    sqlite3_reset(s_);  // leave the statement reusable
    fail(db, rc);
}

void Stmt::exec()
{
    while (step()) {
    }
    reset();
}

void Stmt::reset()
{
    sqlite3_reset(s_);
    sqlite3_clear_bindings(s_);
}

int64_t Stmt::i64(int col) const { return sqlite3_column_int64(s_, col); }

std::string_view Stmt::text(int col) const
{
    const auto *p = reinterpret_cast<const char *>(sqlite3_column_text(s_, col));
    return p ? std::string_view(p, static_cast<size_t>(sqlite3_column_bytes(s_, col))) : std::string_view();
}

std::string_view Stmt::blob(int col) const
{
    const auto *p = static_cast<const char *>(sqlite3_column_blob(s_, col));
    return p ? std::string_view(p, static_cast<size_t>(sqlite3_column_bytes(s_, col))) : std::string_view();
}

bool Stmt::isNull(int col) const { return sqlite3_column_type(s_, col) == SQLITE_NULL; }

Db::Db(const std::string &path, Mode mode, Options opts)
{
    const int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOMUTEX | (mode == Mode::Writer ? SQLITE_OPEN_CREATE : 0);
    const int rc = sqlite3_open_v2(path.c_str(), &db_, flags, nullptr);
    if (rc != SQLITE_OK) {
        const std::string msg = std::string("sqlite: ") + path + ": " + sqlite3_errstr(rc);
        sqlite3_close(db_);
        db_ = nullptr;
        throw Error(rc & 0xff, msg);
    }
    sqlite3_busy_timeout(db_, 2000);
    if (mode == Mode::Writer) exec("PRAGMA journal_mode=WAL");  // persistent in the file
    exec("PRAGMA synchronous=NORMAL; PRAGMA temp_store=MEMORY");
    exec(("PRAGMA cache_size=-" + std::to_string(opts.cacheKiB)).c_str());
    if (opts.mmapBytes > 0) exec(("PRAGMA mmap_size=" + std::to_string(opts.mmapBytes)).c_str());
    if (mode == Mode::Reader) exec("PRAGMA query_only=ON");
}

Db::~Db() { sqlite3_close(db_); }

void Db::exec(const char *sql)
{
    const int rc = sqlite3_exec(db_, sql, nullptr, nullptr, nullptr);
    if (rc != SQLITE_OK) fail(db_, rc);
}

int64_t Db::lastInsertId() const { return sqlite3_last_insert_rowid(db_); }
int Db::changes() const { return sqlite3_changes(db_); }

int Db::userVersion()
{
    Stmt s(db_, "PRAGMA user_version");
    return s.step() ? static_cast<int>(s.i64(0)) : 0;
}

void Db::setUserVersion(int v) { exec(("PRAGMA user_version=" + std::to_string(v)).c_str()); }

Transaction::Transaction(Db &db) : db_(db) { db_.exec("BEGIN IMMEDIATE"); }

Transaction::~Transaction()
{
    if (!done_) sqlite3_exec(db_.handle(), "ROLLBACK", nullptr, nullptr, nullptr);
}

void Transaction::commit()
{
    db_.exec("COMMIT");
    done_ = true;
}

} // namespace sup::db
