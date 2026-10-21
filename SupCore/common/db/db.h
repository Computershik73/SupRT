// Thin RAII over SQLite (spec §3). A Db is used by one thread at a time
// (SQLITE_THREADSAFE=2); errors throw db::Error.
#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

struct sqlite3;
struct sqlite3_stmt;

namespace sup::db {

// The sup.db schema version this build reads and writes (store/schema).
// SupRT: Sup's v9 tables, numbered 1 here (spec §6) - the same number as
// wire::kSchemaVersion, which the UI's Hello carries (store/schema asserts it).
inline constexpr int kSchemaVersion = 1;

struct Error : std::runtime_error {
    Error(int code, const std::string &what) : std::runtime_error(what), code(code) {}
    int code;  // SQLite primary result code
};

class Stmt {
public:
    Stmt(sqlite3 *db, std::string_view sql);
    ~Stmt();
    Stmt(Stmt &&o) noexcept : s_(o.s_) { o.s_ = nullptr; }
    Stmt(const Stmt &) = delete;
    Stmt &operator=(const Stmt &) = delete;

    // Parameters are 1-based, as in SQLite. Text and blobs are copied (SQLITE_TRANSIENT).
    Stmt &bind(int i, int64_t v);
    Stmt &bind(int i, std::string_view text);
    Stmt &bindBlob(int i, std::string_view bytes);
    Stmt &bindNull(int i);

    bool step();  // true: a row is ready
    void exec();  // step to completion, then reset()
    void reset(); // rewind + clear bindings, ready for reuse

    // Columns are 0-based. Views stay valid until the next step()/reset().
    int64_t i64(int col) const;
    std::string_view text(int col) const;
    std::string_view blob(int col) const;
    bool isNull(int col) const;

private:
    void check(int rc) const;
    sqlite3_stmt *s_;
};

enum class Mode {
    Writer,  // creates the file, sets WAL
    Reader,  // existing file only, PRAGMA query_only (read-write open: WAL needs -shm)
};

struct Options {
    int cacheKiB = 2048;
    int64_t mmapBytes = 0;
};

class Db {
public:
    Db(const std::string &path, Mode mode, Options opts = {});
    ~Db();
    Db(const Db &) = delete;
    Db &operator=(const Db &) = delete;

    void exec(const char *sql);  // one or more statements, no results
    Stmt prepare(std::string_view sql) { return Stmt(db_, sql); }
    int64_t lastInsertId() const;
    int changes() const;
    int userVersion();
    void setUserVersion(int v);
    sqlite3 *handle() { return db_; }

private:
    sqlite3 *db_ = nullptr;
};

// BEGIN IMMEDIATE (takes the write lock up front: no deadlock-prone upgrade);
// rolls back unless commit() ran.
class Transaction {
public:
    explicit Transaction(Db &db);
    ~Transaction();
    void commit();

private:
    Db &db_;
    bool done_ = false;
};

} // namespace sup::db
