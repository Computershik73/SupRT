#include "store.h"

#include <mutex>

#include <sqlite3.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>
#include <vector>

#include "binary/jid.h"
#include "logger.h"

namespace wacore {

// ------------------------------------------------------------- statements

class Stmt {
 public:
  Stmt(sqlite3* db, const char* sql) : db_(db) {
    const int rc = sqlite3_prepare_v2(db, sql, -1, &st_, nullptr);
    if (rc != SQLITE_OK) {
      std::string err = std::string("sqlite prepare: ") + sqlite3_errmsg(db) + " in " + sql;
      sqlite3_finalize(st_);
      st_ = nullptr;
      throw StoreError(rc, err);
    }
  }
  ~Stmt() { sqlite3_finalize(st_); }
  Stmt(const Stmt&) = delete;
  Stmt& operator=(const Stmt&) = delete;

  Stmt& bind(int i, const std::string& v) {
    sqlite3_bind_text(st_, i, v.data(), static_cast<int>(v.size()), SQLITE_TRANSIENT);
    return *this;
  }
  Stmt& bind(int i, const char* v) {
    sqlite3_bind_text(st_, i, v, -1, SQLITE_TRANSIENT);
    return *this;
  }
  Stmt& bind(int i, int64_t v) {
    sqlite3_bind_int64(st_, i, v);
    return *this;
  }
  Stmt& bind(int i, int v) { return bind(i, static_cast<int64_t>(v)); }
  Stmt& bind(int i, bool v) { return bind(i, static_cast<int64_t>(v ? 1 : 0)); }
  Stmt& bindBlob(int i, const void* data, size_t n) {
    if (n == 0) sqlite3_bind_null(st_, i);
    else sqlite3_bind_blob(st_, i, data, static_cast<int>(n), SQLITE_TRANSIENT);
    return *this;
  }
  Stmt& bindNull(int i) {
    sqlite3_bind_null(st_, i);
    return *this;
  }
  // "" as NULL
  Stmt& bindText(int i, const std::string& v) { return v.empty() ? bindNull(i) : bind(i, v); }
  template <class T>
  Stmt& bindOpt(int i, const std::optional<T>& v) {
    if (!v) return bindNull(i);
    return bind(i, *v);
  }

  bool step() {
    const int rc = sqlite3_step(st_);
    if (rc == SQLITE_ROW) return true;
    if (rc == SQLITE_DONE) return false;
    throw StoreError(rc, std::string("sqlite step: ") + sqlite3_errmsg(db_));
  }
  void run() {
    while (step()) {
    }
  }
  void reset() {
    sqlite3_reset(st_);
    sqlite3_clear_bindings(st_);
  }

  std::string text(int c) const {
    const auto* p = reinterpret_cast<const char*>(sqlite3_column_text(st_, c));
    return p ? std::string(p, sqlite3_column_bytes(st_, c)) : std::string();
  }
  int64_t num(int c) const { return sqlite3_column_int64(st_, c); }
  bool isNull(int c) const { return sqlite3_column_type(st_, c) == SQLITE_NULL; }
  wa::Bytes blob(int c) const {
    const auto* p = static_cast<const uint8_t*>(sqlite3_column_blob(st_, c));
    return p ? wa::Bytes(p, p + sqlite3_column_bytes(st_, c)) : wa::Bytes();
  }

 private:
  sqlite3* db_;
  sqlite3_stmt* st_ = nullptr;
};

// The connection a read runs on: the read-only one (WAL), unless this thread
// is inside a write transaction, whose uncommitted rows it must see.
class Store::Read {
 public:
  explicit Read(Store& s) {
    if (s.rdb_ && s.txnOwner_.load() != std::this_thread::get_id()) {
      r_ = std::unique_lock<std::mutex>(s.rmtx_);
      db_ = s.rdb_;
    } else {
      w_ = std::unique_lock<std::recursive_mutex>(s.mtx_);
      db_ = s.db_;
    }
  }
  sqlite3* db() const { return db_; }

 private:
  std::unique_lock<std::recursive_mutex> w_;
  std::unique_lock<std::mutex> r_;
  sqlite3* db_ = nullptr;
};

namespace {

void execOn(sqlite3* db, const char* sql) {
  char* err = nullptr;
  const int rc = sqlite3_exec(db, sql, nullptr, nullptr, &err);
  if (rc != SQLITE_OK) {
    std::string m = err ? err : sqlite3_errmsg(db);
    sqlite3_free(err);
    throw StoreError(rc, "sqlite: " + m);
  }
}

// ---------------------------------------------------------------- folding

void putUtf8(std::string& out, uint32_t cp) {
  if (cp < 0x80) {
    out += static_cast<char>(cp);
  } else if (cp < 0x800) {
    out += static_cast<char>(0xC0 | (cp >> 6));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    out += static_cast<char>(0xE0 | (cp >> 12));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else {
    out += static_cast<char>(0xF0 | (cp >> 18));
    out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  }
}

// Not towlower: the core never calls setlocale, and in the "C" locale the
// CRT lowers nothing past U+00FF.
uint32_t foldCodePoint(uint32_t cp) {
  if (cp >= 'A' && cp <= 'Z') return cp + 0x20;
  if (cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) return cp + 0x20;  // Latin-1, not ×
  if (cp >= 0x410 && cp <= 0x42F) return cp + 0x20;              // А-Я
  if (cp >= 0x400 && cp <= 0x40F) cp += 0x50;                    // Ѐ-Џ (Ё, Є, І, Ї, Ў...)
  if (cp == 0x451) return 0x435;                                 // ё -> е
  return cp;
}

void foldFunction(sqlite3_context* ctx, int, sqlite3_value** argv) {
  if (sqlite3_value_type(argv[0]) == SQLITE_NULL) {
    sqlite3_result_null(ctx);
    return;
  }
  const auto* p = reinterpret_cast<const char*>(sqlite3_value_text(argv[0]));
  const int n = sqlite3_value_bytes(argv[0]);
  const std::string out = foldText(std::string_view(p ? p : "", p ? static_cast<size_t>(n) : 0));
  sqlite3_result_text(ctx, out.data(), static_cast<int>(out.size()), SQLITE_TRANSIENT);
}

void registerFunctions(sqlite3* db) {
  sqlite3_create_function_v2(db, "wa_fold", 1, SQLITE_UTF8 | SQLITE_DETERMINISTIC, nullptr, foldFunction, nullptr,
                             nullptr, nullptr);
}

// %, _ and \ taken literally in a LIKE ... ESCAPE '\' pattern.
std::string likeEscaped(const std::string& s) {
  std::string out;
  for (char c : s) {
    if (c == '%' || c == '_' || c == '\\') out += '\\';
    out += c;
  }
  return out;
}

std::string containsPattern(const std::string& search) { return "%" + likeEscaped(foldText(search)) + "%"; }

static std::string phoneOf(const std::string& jid) {
  const size_t at = jid.find('@');
  const std::string user = jid.substr(0, at);
  if (jid.find("@s.whatsapp.net") == std::string::npos) return user;
  return "+" + user.substr(0, user.find(':'));
}

std::string displayNameOn(sqlite3* db, const std::string& jid) {
  Stmt q(db, R"sql(
SELECT COALESCE(NULLIF(c.name,''), NULLIF(ct.name,''), NULLIF(ct.notify,''), NULLIF(ct.verified,''))
FROM (SELECT ?1 AS jid) k LEFT JOIN chats c ON c.jid=k.jid LEFT JOIN contacts ct ON ct.jid=k.jid
)sql");
  q.bind(1, jid);
  if (q.step() && !q.isNull(0)) return q.text(0);
  return phoneOf(jid);
}

bool isGroupJid(const std::string& jid) { return jid.find("@g.us") != std::string::npos; }

// ё / Ё read as е / Е by the full-text index (unicode61 folds case, not this).
#define WA_FOLD_YO(x) "replace(replace(" x ", '\xD1\x91', '\xD0\xB5'), '\xD0\x81', '\xD0\x95')"

// A row the full-text index follows: everything but what backfillIndex has
// still to index (rowids in (cursor, upto]). No markers: everything.
#define WA_FTS_FOLLOWS(r)                                                                         \
  "(" r " <= COALESCE((SELECT CAST(v AS INTEGER) FROM kv WHERE k='store.fts.cursor'), 9223372036854775807)" \
  " OR " r " > COALESCE((SELECT CAST(v AS INTEGER) FROM kv WHERE k='store.fts.upto'), -1))"

}  // namespace

std::string foldText(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  size_t i = 0;
  while (i < s.size()) {
    const auto c = static_cast<unsigned char>(s[i]);
    uint32_t cp = 0;
    int n = 0;
    if (c < 0x80) {
      cp = c, n = 0;
    } else if (c >= 0xC2 && c <= 0xDF) {
      cp = c & 0x1F, n = 1;
    } else if (c >= 0xE0 && c <= 0xEF) {
      cp = c & 0x0F, n = 2;
    } else if (c >= 0xF0 && c <= 0xF4) {
      cp = c & 0x07, n = 3;
    } else {
      out += static_cast<char>(c);  // not UTF-8: as it is
      ++i;
      continue;
    }
    if (n > 0 && i + static_cast<size_t>(n) >= s.size()) {
      out.append(s.substr(i));  // cut short
      break;
    }
    bool ok = true;
    for (int k = 1; k <= n; ++k) {
      const auto d = static_cast<unsigned char>(s[i + static_cast<size_t>(k)]);
      if ((d & 0xC0) != 0x80) {
        ok = false;
        break;
      }
      cp = (cp << 6) | (d & 0x3F);
    }
    if (!ok) {
      out += static_cast<char>(c);
      ++i;
      continue;
    }
    putUtf8(out, foldCodePoint(cp));
    i += static_cast<size_t>(n) + 1;
  }
  return out;
}

// ------------------------------------------------------------------ setup

// v1: the schema of the releases before the store kept a version.
static const char* kSchemaV1 = R"sql(
CREATE TABLE IF NOT EXISTS chats(
  jid TEXT PRIMARY KEY, name TEXT, is_group INTEGER NOT NULL DEFAULT 0,
  unread INTEGER NOT NULL DEFAULT 0, last_ts INTEGER NOT NULL DEFAULT 0, last_id TEXT,
  last_from_me INTEGER NOT NULL DEFAULT 0, last_sender TEXT, last_preview TEXT, last_kind TEXT,
  last_status INTEGER NOT NULL DEFAULT 0, archived INTEGER NOT NULL DEFAULT 0,
  pinned INTEGER NOT NULL DEFAULT 0, muted_until INTEGER NOT NULL DEFAULT 0,
  ephemeral INTEGER NOT NULL DEFAULT 0, read_only INTEGER NOT NULL DEFAULT 0);
CREATE INDEX IF NOT EXISTS chats_by_ts ON chats(archived, pinned DESC, last_ts DESC);
CREATE TABLE IF NOT EXISTS contacts(
  jid TEXT PRIMARY KEY, lid TEXT, phone TEXT, name TEXT, notify TEXT, verified TEXT, status TEXT);
CREATE TABLE IF NOT EXISTS messages(
  chat TEXT NOT NULL, id TEXT NOT NULL, from_me INTEGER NOT NULL, sender TEXT, push_name TEXT,
  ts INTEGER NOT NULL, kind TEXT, text TEXT, status INTEGER NOT NULL DEFAULT 0,
  forwarded INTEGER NOT NULL DEFAULT 0, edited INTEGER NOT NULL DEFAULT 0,
  starred INTEGER NOT NULL DEFAULT 0, view_once INTEGER NOT NULL DEFAULT 0,
  quoted_id TEXT, quoted_sender TEXT, quoted_text TEXT, quoted_kind TEXT,
  mime TEXT, width INTEGER, height INTEGER, seconds INTEGER, size INTEGER, file_name TEXT,
  animated INTEGER NOT NULL DEFAULT 0, lottie INTEGER NOT NULL DEFAULT 0,
  thumb BLOB, waveform BLOB, extra TEXT, mentions TEXT, media_path TEXT,
  unread INTEGER NOT NULL DEFAULT 0, proto BLOB,
  PRIMARY KEY(chat, id));
CREATE INDEX IF NOT EXISTS messages_by_ts ON messages(chat, ts DESC, id DESC);
CREATE INDEX IF NOT EXISTS messages_by_id ON messages(id);
CREATE TABLE IF NOT EXISTS reactions(
  chat TEXT NOT NULL, id TEXT NOT NULL, sender TEXT NOT NULL, emoji TEXT NOT NULL,
  PRIMARY KEY(chat, id, sender));
CREATE TABLE IF NOT EXISTS groups_meta(jid TEXT PRIMARY KEY, subject TEXT, json TEXT, fetched INTEGER);
CREATE TABLE IF NOT EXISTS kv(k TEXT PRIMARY KEY, v TEXT);
)sql";

Store::Store(const std::filesystem::path& file, int64_t maxPages) : maxPages_(maxPages) {
  file_ = file;  // actions: recreate() opens a new one here
  std::filesystem::create_directories(file.parent_path());
  // The Win32 VFS (SQLite 3.53 has no WinRT one) asks GetTempPathW for its
  // temporary files, and an app container has no business writing there:
  // they go next to the store. Process-wide, so set once.
  static std::once_flag tempOnce;
  std::call_once(tempOnce, [&] {
    sqlite3_win32_set_directory8(SQLITE_WIN32_TEMP_DIRECTORY_TYPE, pathToUtf8(file.parent_path()).c_str());
  });
  try {
    try {
      open(file, true);
    } catch (const StoreError& e) {
      if (e.corrupt()) throw;
      // WAL could not be had here (its shared-memory file, say): the
      // rollback journal the store always had, one connection.
      wa::log::warn(std::string("store.db with WAL: ") + e.what() + "; without it");
      close();
      open(file, false);
    }
  } catch (const StoreError& e) {
    if (!e.corrupt()) throw;
    // Its header or schema cannot be read - not a database any more (a torn
    // write, a bad flash block): the app could never start again. open()
    // lets nothing else through as corrupt: a damaged page further in keeps
    // the store (openProblem). The file is kept aside, not deleted, and a new
    // store begins; the session (auth\) is not touched.
    close();
    const std::string stamp = std::to_string(nowSeconds());
    wa::log::warn(std::string("store.db cannot be read (") + e.what() + "): moved aside as store.db.corrupt-" + stamp);
    for (const char* suffix : {"", "-wal", "-shm", "-journal"}) {
      std::filesystem::path from = file;
      from += suffix;
      std::filesystem::path to = file;
      to += std::string(".corrupt-") + stamp + suffix;
      std::error_code ec;
      if (std::filesystem::exists(from, ec)) std::filesystem::rename(from, to, ec);
    }
    open(file, true);
  }
}

void Store::open(const std::filesystem::path& file, bool walWanted, bool repair) {
  if (sqlite3_open_v2(pathToUtf8(file).c_str(), &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX,
                      nullptr) != SQLITE_OK) {
    std::string err = db_ ? sqlite3_errmsg(db_) : "out of memory";
    sqlite3_close(db_);
    db_ = nullptr;
    throw std::runtime_error("cannot open the store: " + err);
  }
  try {
    sqlite3_busy_timeout(db_, 5000);
    registerFunctions(db_);
    probe();
    // WAL: the app's reads (a connection of their own) do not wait for a
    // history chunk being written. It works on WP8.1 with the Win32 VFS
    // (EchoHelper shares one WAL database between a service and the app on
    // the device). Where it cannot be had, the old rollback journal and one
    // connection for everything.
    bool wal = false;
    if (walWanted) {
      {
        Stmt m(db_, "PRAGMA journal_mode=WAL");
        if (m.step()) wal = foldText(m.text(0)) == "wal";
      }
      if (wal) probe();  // read through the WAL and its shared memory
    }
    if (!wal) {
      try {
        exec("PRAGMA journal_mode=TRUNCATE");
      } catch (const StoreError& e) {
        // A full disk while a WAL is emptied: the store stays in the mode it has.
        wa::log::warn(std::string("store.db journal: ") + e.what());
      }
    }
    exec("PRAGMA synchronous=NORMAL");
    exec("PRAGMA temp_store=MEMORY");
    exec("PRAGMA cache_size=-2000");  // 2 MB: the phone is short of memory
    if (maxPages_ > 0) exec(("PRAGMA max_page_count=" + std::to_string(maxPages_)).c_str());
    migrate();  // a step that fails leaves the store at its version (openProblem)
    if (wal) {
      if (sqlite3_open_v2(pathToUtf8(file).c_str(), &rdb_, SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, nullptr) !=
          SQLITE_OK) {
        sqlite3_close(rdb_);
        rdb_ = nullptr;  // reads share the writer's connection
      } else {
        sqlite3_busy_timeout(rdb_, 5000);
        registerFunctions(rdb_);
        sqlite3_exec(rdb_, "PRAGMA cache_size=-1000", nullptr, nullptr, nullptr);
      }
    }
  } catch (...) {
    close();
    throw;
  }
  if (repair) repairLastMessages();
}

void Store::close() {
  if (rdb_) sqlite3_close(rdb_);
  rdb_ = nullptr;
  if (db_) sqlite3_close(db_);
  db_ = nullptr;
}

// Stores from before the rule in refreshLast showed a service line as a
// chat's last message where a real one exists: those chats get their last
// real message. Once per store (kv), in one transaction, and best effort: a
// full disk must not keep the store from opening over a preview.
void Store::repairLastMessages() {
  try {
    if (kvGet("lastRule") == "1") return;
    Batch tx(*this);
    std::vector<std::string> stale;
    {
      Stmt q(db_,
             "SELECT jid FROM chats c WHERE c.last_kind = 'system' AND EXISTS "
             "(SELECT 1 FROM messages m WHERE m.chat = c.jid AND m.kind IS NOT 'system')");
      while (q.step()) stale.push_back(q.text(0));
    }
    for (const std::string& jid : stale) refreshLast(jid);
    kvSet("lastRule", "1");
    tx.commit();
  } catch (const std::exception&) {
  }
}

Store::~Store() {
  stopBackfill();
  close();
}

void Store::exec(const char* sql) { execOn(db_, sql); }

void Store::probe() {
  // The header (NOTADB when it is not a database) and the schema (parsed by
  // the first statement: CORRUPT when sqlite_master is damaged).
  Stmt v(db_, "PRAGMA user_version");
  v.step();
  Stmt s(db_, "SELECT COUNT(*) FROM sqlite_master");
  s.step();
}

bool Store::hasTable(const char* name) {
  Stmt q(db_, "SELECT 1 FROM sqlite_master WHERE type='table' AND name=?");
  q.bind(1, name);
  return q.step();
}

bool Store::hasV1Tables() {
  for (const char* t : {"chats", "contacts", "messages", "reactions", "groups_meta", "kv"})
    if (!hasTable(t)) return false;
  return true;
}

std::string Store::openProblem() {
  if (version_ >= kSchemaVersion || problem_ == 0) return std::string();
  return (problem_ & 0xff) == SQLITE_FULL ? "full" : "corrupt";
}

bool Store::upgrade() {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  if (version_ < kSchemaVersion) migrate();
  return version_ >= kSchemaVersion;
}

void Store::ensureSchema() {
  if (migrating_ || anySchema_ || version_ >= kSchemaVersion) return;
  const auto now = std::chrono::steady_clock::now();
  if (now >= nextMigrate_) {
    nextMigrate_ = now + std::chrono::seconds(5);
    migrate();
    if (version_ >= kSchemaVersion) return;
  }
  const int code = problem_ != 0 ? problem_.load() : SQLITE_ERROR;
  throw StoreError(code, "store.db is at schema v" + std::to_string(version_.load()) + " of v" +
                             std::to_string(kSchemaVersion) + ": writes wait for its steps");
}

int Store::schemaVersion() {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt q(db_, "PRAGMA user_version");
  return q.step() ? static_cast<int>(q.num(0)) : 0;
}

void Store::limitPages(int64_t pages) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt q(db_, ("PRAGMA max_page_count=" + std::to_string(pages)).c_str());
  q.run();
}

void Store::addColumn(const char* table, const char* column, const char* decl) {
  {
    Stmt q(db_, (std::string("PRAGMA table_info(") + table + ")").c_str());
    while (q.step())
      if (q.text(1) == column) return;  // added already (a store written by a later build)
  }
  exec((std::string("ALTER TABLE ") + table + " ADD COLUMN " + column + " " + decl).c_str());
}

// Append-only steps from the version a store has to kSchemaVersion, each in
// one transaction with its PRAGMA user_version: a step that fails leaves the
// store as it was. Every step is idempotent (IF NOT EXISTS, columns looked up
// first), so a store that has some of it already is not harmed either. A
// step only changes the schema and sets markers: whatever reads the rows is
// the backfill's (the store opens on the app's window thread at launch).
//
// A step that fails is not the end of the store: it stays at the version it
// has (reads leave out what needs more, writes wait: ensureSchema), the
// failure is kept for openProblem(), and the steps are tried again.
void Store::migrate() {
  struct Migrating {
    bool& flag;
    explicit Migrating(bool& f) : flag(f) { flag = true; }
    ~Migrating() { flag = false; }
  } migrating{migrating_};
  int v = 0;
  {
    Stmt q(db_, "PRAGMA user_version");
    if (q.step()) v = static_cast<int>(q.num(0));
  }
  version_ = v;
  if (v > kSchemaVersion) {
    // A later build wrote it (and the app was then downgraded): the steps
    // only ever add, so this build reads it as it is.
    wa::log::warn("store.db schema v" + std::to_string(v) + " is newer than this build's v" +
                  std::to_string(kSchemaVersion) + ": used as it is");
    problem_ = 0;
    return;
  }
  struct Step {
    int to;
    void (Store::*run)();
  };
  static const Step kSteps[] = {{2, &Store::toV2}, {3, &Store::toV3}, {4, &Store::toV4}, {5, &Store::toV5},
                                {6, &Store::toV6}};
  int failedAt = 0;
  try {
    failedAt = 1;
    {
      // A new store gets the tables, all of them or none (one transaction);
      // an existing one is left as it is.
      Batch tx(*this);
      exec(kSchemaV1);
      tx.commit();
    }
    for (const Step& s : kSteps) {
      if (v >= s.to) continue;
      failedAt = s.to;
      Batch tx(*this);
      (this->*s.run)();
      exec(("PRAGMA user_version=" + std::to_string(s.to)).c_str());
      tx.commit();
      v = s.to;
      version_ = v;
    }
    problem_ = 0;
    return;
  } catch (const StoreError& e) {
    // A new (or moved-aside) store whose tables could not be made - a full
    // disk at the first start: there is nothing to use, not even to read. As
    // before the steps could wait: the store does not open (wa_client_create
    // fails and says why), rather than a client that fails every read.
    if (failedAt == 1 && !hasV1Tables()) throw;
    const int code = e.code != 0 ? e.code : SQLITE_ERROR;
    const std::string text = "store.db schema step v" + std::to_string(failedAt) + ": " + e.what() + "; used at v" +
                             std::to_string(v) + " until it can be done";
    // Tried again every few seconds while the disk is full: said once.
    if (problem_.exchange(code) == code) wa::log::debug(text);
    else wa::log::warn(text);
  } catch (const std::exception& e) {
    if (failedAt == 1 && !hasV1Tables()) throw;
    const std::string text = "store.db schema step v" + std::to_string(failedAt) + ": " + e.what() + "; used at v" +
                             std::to_string(v) + " until it can be done";
    if (problem_.exchange(SQLITE_ERROR) == SQLITE_ERROR) wa::log::debug(text);
    else wa::log::warn(text);
  }
  version_ = v;
  nextMigrate_ = std::chrono::steady_clock::now() + std::chrono::seconds(5);  // ensureSchema: not at once again
}

// v2: per-participant receipts, reactions with their time, albums, "deleted
// for me" tombstones, refused sends, group sizes, LID lookups. The groups'
// sizes and the LID indexes over messages and reactions read every row:
// backfillGroupSizes, backfillLidIndexes.
void Store::toV2() {
  addColumn("messages", "album", "TEXT");
  addColumn("messages", "send_error", "TEXT");
  addColumn("reactions", "ts", "INTEGER NOT NULL DEFAULT 0");
  addColumn("groups_meta", "members", "INTEGER NOT NULL DEFAULT 0");
  exec(R"sql(
CREATE TABLE IF NOT EXISTS receipts(
  chat TEXT NOT NULL, id TEXT NOT NULL, participant TEXT NOT NULL, status INTEGER NOT NULL,
  ts INTEGER NOT NULL DEFAULT 0, PRIMARY KEY(chat, id, participant)) WITHOUT ROWID;
CREATE TABLE IF NOT EXISTS gone(chat TEXT NOT NULL, id TEXT NOT NULL, PRIMARY KEY(chat, id)) WITHOUT ROWID;
CREATE INDEX IF NOT EXISTS receipts_lid ON receipts(participant) WHERE participant LIKE '%@lid';
)sql");
  // Over empty tables (a new store) the LID indexes cost nothing: made now.
  auto empty = [this](const char* table) {
    Stmt q(db_, (std::string("SELECT 1 FROM ") + table + " LIMIT 1").c_str());
    return !q.step();
  };
  if (empty("messages"))
    exec("CREATE INDEX IF NOT EXISTS messages_lid_sender ON messages(sender) WHERE sender LIKE '%@lid';"
         "CREATE INDEX IF NOT EXISTS messages_lid_quoted ON messages(quoted_sender) WHERE quoted_sender LIKE '%@lid';");
  if (empty("reactions"))
    exec("CREATE INDEX IF NOT EXISTS reactions_lid ON reactions(sender) WHERE sender LIKE '%@lid'");
  kvSet("store.groupsizes", "1");
}

// v3: full-text search over message text (Sup schema.cpp: contentless FTS5,
// unicode61 without diacritics, ё indexed as е), kept by triggers. Rows
// stored before are indexed by backfillIndex, a chunk at a time.
void Store::toV3() {
  exec("CREATE VIRTUAL TABLE IF NOT EXISTS messages_fts USING fts5(text, content='', contentless_delete=1,"
       " tokenize='unicode61 remove_diacritics 2')");
  int64_t upto = 0;
  {
    Stmt q(db_, "SELECT COALESCE(MAX(rowid), 0) FROM messages");
    if (q.step()) upto = q.num(0);
  }
  kvSet("store.fts.upto", std::to_string(upto));
  kvSet("store.fts.cursor", "0");
  exec("DROP TRIGGER IF EXISTS messages_fts_ai; DROP TRIGGER IF EXISTS messages_fts_ad;"
       " DROP TRIGGER IF EXISTS messages_fts_au;");
  exec("CREATE TRIGGER messages_fts_ai AFTER INSERT ON messages WHEN new.text <> '' AND " WA_FTS_FOLLOWS(
      "new.rowid") " BEGIN INSERT INTO messages_fts(rowid, text) VALUES (new.rowid, " WA_FOLD_YO("new.text") "); END");
  exec("CREATE TRIGGER messages_fts_ad AFTER DELETE ON messages WHEN old.text <> '' AND " WA_FTS_FOLLOWS(
      "old.rowid") " BEGIN DELETE FROM messages_fts WHERE rowid = old.rowid; END");
  exec("CREATE TRIGGER messages_fts_au AFTER UPDATE OF text ON messages WHEN old.text IS NOT new.text AND "
       WA_FTS_FOLLOWS("old.rowid") " BEGIN"
       " DELETE FROM messages_fts WHERE rowid = old.rowid AND old.text <> '';"
       " INSERT INTO messages_fts(rowid, text) SELECT new.rowid, " WA_FOLD_YO("new.text") " WHERE new.text <> '';"
       " END");
}

// v4: messages of other people's broadcast lists, stored under the list, go
// to the sender's chat (as WhatsApp shows them: backfillBroadcasts); the
// stored WebMessageInfo of earlier messages is read again (backfillMessages).
void Store::toV4() {
  int64_t upto = 0;
  {
    Stmt q(db_, "SELECT COALESCE(MAX(rowid), 0) FROM messages");
    if (q.step()) upto = q.num(0);
  }
  kvSet("store.bcast.upto", std::to_string(upto));
  kvSet("store.bcast.cursor", "0");
  kvSet("store.reparse.upto", std::to_string(upto));
  kvSet("store.reparse.cursor", "0");
}

// v5: the size of the group each message of ours went to (its read ticks do
// not depend on who joined later), and whether a quote is of our message
// (said, not guessed from an empty author). store.embed.upto is the last
// message stored before: those get no group size from the group as it is
// now (setReceipt), the quote marks of all of them are read again by
// backfillEmbedded, and so are the reactions and receipts WhatsApp kept
// inside the ones stored before cores wrote those as a message came (up to
// store.reparse.upto, the schema v4 step's mark).
void Store::toV5() {
  addColumn("messages", "members", "INTEGER");
  addColumn("messages", "quoted_from_me", "INTEGER");
  int64_t upto = 0;
  {
    Stmt q(db_, "SELECT COALESCE(MAX(rowid), 0) FROM messages");
    if (q.step()) upto = q.num(0);
  }
  kvSet("store.embed.upto", std::to_string(upto));
  kvSet("store.embed.cursor", "0");
}

// ----------------------------------------------------------- transactions

Store::Batch::Batch(Store& s) : s_(s), uncaught_(std::uncaught_exceptions()) {
  s_.mtx_.lock();
  depth_ = s_.depth_;
  try {
    if (depth_ == 0) {
      s_.ensureSchema();  // a store behind its schema takes no writes yet
      s_.exec("BEGIN IMMEDIATE");
      s_.txnOwner_ = std::this_thread::get_id();
    } else if (!sqlite3_get_autocommit(s_.db_)) {
      s_.exec(("SAVEPOINT b" + std::to_string(depth_)).c_str());
    }
  } catch (...) {
    s_.mtx_.unlock();
    throw;
  }
  s_.depth_++;
}

void Store::Batch::finish(bool ok) {
  done_ = true;
  s_.depth_--;
  // A statement that failed with SQLITE_FULL (or IOERR, NOMEM) may have
  // rolled the whole transaction back already.
  const bool open = !sqlite3_get_autocommit(s_.db_);
  if (depth_ > 0) {
    if (!open) return;
    const std::string sp = "b" + std::to_string(depth_);
    if (ok) {
      s_.exec(("RELEASE " + sp).c_str());
    } else {
      sqlite3_exec(s_.db_, ("ROLLBACK TO " + sp + "; RELEASE " + sp).c_str(), nullptr, nullptr, nullptr);
    }
    return;
  }
  s_.txnOwner_ = std::thread::id();
  if (!open) {
    if (ok) throw StoreError(SQLITE_ABORT, "the transaction was rolled back");
    return;
  }
  if (!ok) {
    sqlite3_exec(s_.db_, "ROLLBACK", nullptr, nullptr, nullptr);
    return;
  }
  // A failed COMMIT (disk full) must not leave the transaction open: every
  // later BEGIN would fail, and nothing would be stored any more.
  char* err = nullptr;
  const int rc = sqlite3_exec(s_.db_, "COMMIT", nullptr, nullptr, &err);
  if (rc != SQLITE_OK) {
    std::string m = err ? err : sqlite3_errmsg(s_.db_);
    sqlite3_free(err);
    sqlite3_exec(s_.db_, "ROLLBACK", nullptr, nullptr, nullptr);
    throw StoreError(rc, "sqlite commit: " + m);
  }
}

void Store::Batch::commit() {
  if (done_) return;
  struct Unlock {
    Store& s;
    ~Unlock() { s.mtx_.unlock(); }
  } unlock{s_};
  finish(true);
}

Store::Batch::~Batch() {
  if (done_) return;
  try {
    finish(std::uncaught_exceptions() <= uncaught_);
  } catch (const std::exception& e) {
    wa::log::warn(std::string("store: ") + e.what());
  }
  s_.mtx_.unlock();
}

void Store::wipe() {
  // actions: a replacement that could not be done (recreate: the old file
  // held by another program) - the store in use is a stand-in in memory,
  // the old file still there: the wipe is that replacement, tried again.
  if (replaceOwed_) {
    recreate();
    return;
  }
  // The account's data goes whatever version the schema has reached (a
  // store behind its steps takes no other writes): only the tables it has.
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  struct AnySchema {
    bool& flag;
    explicit AnySchema(bool& f) : flag(f) { flag = true; }
    ~AnySchema() { flag = false; }
  } any{anySchema_};
  const bool receipts = hasTable("receipts"), gone = hasTable("gone"), fts = hasTable("messages_fts");
  // actions (v6): what was to be sent, receipts owed, favorite stickers.
  const bool outbox = hasTable("outbox"), owed = hasTable("read_owed"), stickers = hasTable("stickers");
  Batch tx(*this);
  int64_t top = 0;
  {
    Stmt q(db_, "SELECT COALESCE(MAX(rowid), 0) FROM messages");
    if (q.step()) top = q.num(0);
  }
  if (fts) {
    // The index is emptied at once, not a row at a time by its trigger: for
    // the length of this transaction no row counts as indexed.
    kvSet("store.fts.upto", std::to_string(top));
    kvSet("store.fts.cursor", "-1");
  }
  std::string sql = "DELETE FROM chats; DELETE FROM contacts; DELETE FROM messages; DELETE FROM reactions;"
                    "DELETE FROM groups_meta;";
  if (receipts) sql += "DELETE FROM receipts;";
  if (gone) sql += "DELETE FROM gone;";
  if (fts) sql += "INSERT INTO messages_fts(messages_fts) VALUES('delete-all');";
  if (outbox) sql += "DELETE FROM outbox;";
  if (owed) sql += "DELETE FROM read_owed;";
  if (stickers) sql += "DELETE FROM stickers;";
  // The account's things go; the WA Web version and the store's own markers
  // (repairs, schema steps) are not the account's.
  sql += "DELETE FROM kv WHERE k NOT IN ('waVersion', 'waVersionAt', 'lastRule') AND k NOT LIKE 'store.%';";
  exec(sql.c_str());
  // Nothing is left to backfill; new rows are indexed as they come. The
  // backfills' bounds go to 0, not to the old top: rowids start again at 1
  // in the emptied table, and a bound left at the old top would count the
  // next account's first rows as "stored before the step" (setReceipt would
  // never fix their group size, the replays would take them for old ones).
  if (fts) kvSet("store.fts.cursor", std::to_string(top));
  exec("UPDATE kv SET v='0' WHERE k IN ('store.reparse.upto', 'store.reparse.cursor', 'store.bcast.upto',"
       " 'store.bcast.cursor', 'store.embed.upto', 'store.embed.cursor')");
  tx.commit();
}

// --------------------------------------------------------------- messages

bool Store::upsertMessage(const MessageRow& r, bool unread) { return putMessage(r, unread).isNew; }

Store::Put Store::putMessage(const MessageRow& r, bool unread) {
  Batch tx(*this);
  Put out;
  bool gone = false;
  {
    // Deleted "for me": a copy WhatsApp delivers again (history, a resend)
    // stays gone (Sup: the Hidden flag only accumulates).
    Stmt g(db_, "SELECT 1 FROM gone WHERE chat=? AND id=?");
    g.bind(1, r.chat).bind(2, r.id);
    gone = g.step();
  }
  if (gone) {
    tx.commit();
    return out;
  }
  out.stored = true;
  bool existed = false;
  {
    Stmt q(db_, "SELECT 1 FROM messages WHERE chat=? AND id=?");
    q.bind(1, r.chat).bind(2, r.id);
    existed = q.step();
  }
  // Our message to a group, being sent: the group it goes to is the one now
  // (people who join later never get it, and do not take its read back).
  // Only a new row: a copy of one stored long ago (a re-upload's, history's)
  // says nothing of who was in the group when it was sent.
  std::optional<int64_t> members;
  if (!existed && r.fromMe && isGroupJid(r.chat) && r.status <= proto::WebMessageInfo_Status_SERVER_ACK) {
    Stmt g(db_, "SELECT members FROM groups_meta WHERE jid=? AND members > 1");
    g.bind(1, r.chat);
    if (g.step()) members = g.num(0);
  }
  {
    // A message seen again (history after a live copy, our own echo, a
    // resend) keeps what we learned since: status only goes up - a send the
    // server refused stays failed against a copy that only says "pending"
    // or "on the server", and a real ack, receipt or later state clears the
    // failure -, the cached media file and the unread mark stay, a group
    // author known stays (a copy may name only the group), an edit stays,
    // and a revoked message keeps nothing of its original, whether the
    // revoke came first or comes now as a copy of the same id (as
    // markDeleted: no text, quote, forward mark, media, mentions, album).
#define WA_REVOKED "(kind='deleted' OR excluded.kind='deleted')"
#define WA_FAILED "(send_error IS NOT NULL AND status=0 AND excluded.status<=2)"
    Stmt st(db_, R"sql(
INSERT INTO messages(chat,id,from_me,sender,push_name,ts,kind,text,status,forwarded,edited,starred,view_once,
  quoted_id,quoted_sender,quoted_text,quoted_kind,mime,width,height,seconds,size,file_name,animated,lottie,
  thumb,waveform,extra,mentions,unread,proto,album,members,quoted_from_me)
VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)
ON CONFLICT(chat,id) DO UPDATE SET
  sender=CASE WHEN from_me=0 AND COALESCE(excluded.sender,'') IN ('', excluded.chat)
              AND COALESCE(sender,'') NOT IN ('', chat) THEN sender ELSE excluded.sender END,
  push_name=COALESCE(NULLIF(excluded.push_name,''),push_name),
  kind=CASE WHEN kind IN ('deleted') THEN kind ELSE excluded.kind END,
  text=CASE WHEN )sql" WA_REVOKED R"sql( THEN '' WHEN edited=1 THEN text ELSE excluded.text END,
  status=CASE WHEN )sql" WA_FAILED R"sql( THEN 0 ELSE MAX(status, excluded.status) END,
  send_error=CASE WHEN )sql" WA_FAILED R"sql( THEN send_error ELSE NULL END,
  starred=excluded.starred,
  forwarded=CASE WHEN )sql" WA_REVOKED R"sql( THEN 0 ELSE excluded.forwarded END,
  quoted_id=CASE WHEN )sql" WA_REVOKED R"sql( THEN NULL ELSE excluded.quoted_id END,
  quoted_sender=CASE WHEN )sql" WA_REVOKED R"sql( THEN NULL ELSE excluded.quoted_sender END,
  quoted_text=CASE WHEN )sql" WA_REVOKED R"sql( THEN NULL ELSE excluded.quoted_text END,
  quoted_kind=CASE WHEN )sql" WA_REVOKED R"sql( THEN NULL ELSE excluded.quoted_kind END,
  quoted_from_me=CASE WHEN )sql" WA_REVOKED R"sql( THEN NULL ELSE excluded.quoted_from_me END,
  mime=CASE WHEN )sql" WA_REVOKED R"sql( THEN NULL ELSE excluded.mime END,
  width=CASE WHEN )sql" WA_REVOKED R"sql( THEN NULL ELSE excluded.width END,
  height=CASE WHEN )sql" WA_REVOKED R"sql( THEN NULL ELSE excluded.height END,
  seconds=CASE WHEN )sql" WA_REVOKED R"sql( THEN NULL ELSE excluded.seconds END,
  size=CASE WHEN )sql" WA_REVOKED R"sql( THEN NULL ELSE excluded.size END,
  file_name=CASE WHEN )sql" WA_REVOKED R"sql( THEN NULL ELSE excluded.file_name END,
  animated=CASE WHEN )sql" WA_REVOKED R"sql( THEN 0 ELSE excluded.animated END,
  lottie=CASE WHEN )sql" WA_REVOKED R"sql( THEN 0 ELSE excluded.lottie END,
  thumb=CASE WHEN )sql" WA_REVOKED R"sql( THEN NULL ELSE COALESCE(excluded.thumb, thumb) END,
  waveform=CASE WHEN )sql" WA_REVOKED R"sql( THEN NULL ELSE COALESCE(excluded.waveform, waveform) END,
  extra=CASE WHEN )sql" WA_REVOKED R"sql( THEN NULL ELSE excluded.extra END,
  mentions=CASE WHEN )sql" WA_REVOKED R"sql( THEN NULL ELSE excluded.mentions END,
  proto=CASE WHEN kind='deleted' THEN proto ELSE excluded.proto END,
  album=CASE WHEN )sql" WA_REVOKED R"sql( THEN NULL ELSE COALESCE(excluded.album, album) END,
  media_path=CASE WHEN )sql" WA_REVOKED R"sql( THEN NULL ELSE media_path END,
  members=COALESCE(members, excluded.members)
)sql");
#undef WA_FAILED
#undef WA_REVOKED
    int i = 1;
    st.bind(i++, r.chat).bind(i++, r.id).bind(i++, r.fromMe).bind(i++, r.sender).bind(i++, r.pushName);
    st.bind(i++, r.ts).bind(i++, r.kind).bind(i++, r.text).bind(i++, r.status).bind(i++, r.forwarded);
    st.bind(i++, r.edited).bind(i++, r.starred).bind(i++, r.viewOnce);
    st.bind(i++, r.quotedId).bind(i++, r.quotedSender).bind(i++, r.quotedText).bind(i++, r.quotedKind);
    st.bind(i++, r.mime).bind(i++, static_cast<int64_t>(r.width)).bind(i++, static_cast<int64_t>(r.height));
    st.bind(i++, static_cast<int64_t>(r.seconds)).bind(i++, static_cast<int64_t>(r.size)).bind(i++, r.fileName);
    st.bind(i++, r.animated).bind(i++, r.lottie);
    st.bindBlob(i++, r.thumb.data(), r.thumb.size()).bindBlob(i++, r.waveform.data(), r.waveform.size());
    st.bind(i++, r.extraJson).bind(i++, r.mentionsJson).bind(i++, unread && !existed);
    st.bindBlob(i++, r.proto.data(), r.proto.size());
    st.bindText(i++, r.album);
    st.bindOpt(i++, members);
    // Ours only when said so (Client::fixRow): an author nobody named is not us.
    if (r.quotedId.empty()) st.bindNull(i++);
    else st.bind(i++, r.quotedFromMe);
    st.run();
  }

  {
    Stmt c(db_, "INSERT OR IGNORE INTO chats(jid,is_group) VALUES(?,?)");
    c.bind(1, r.chat).bind(2, isGroupJid(r.chat));
    c.run();
  }
  if (unread && !existed) {
    // "Marked unread" (-1) and then a message: a real count of one.
    Stmt u(db_, "UPDATE chats SET unread=MAX(unread,0)+1 WHERE jid=?");
    u.bind(1, r.chat).run();
  }
  {
    // The chat row follows the message as stored, not the incoming copy: a
    // re-delivered message may be deleted, edited or further along already.
    MessageRow stored = r;
    {
      Stmt q(db_, "SELECT kind, text, status, file_name, seconds, sender FROM messages WHERE chat=? AND id=?");
      q.bind(1, r.chat).bind(2, r.id);
      if (q.step()) {
        stored.kind = q.text(0);
        stored.text = q.text(1);
        stored.status = static_cast<int>(q.num(2));
        stored.fileName = q.text(3);
        stored.seconds = static_cast<uint32_t>(q.num(4));
        stored.sender = q.text(5);
      }
    }
    // A real message displaces a service line as the chat's last one, and
    // then its own time is the chat's time; a service line never displaces
    // a real one (refreshLast says why).
    Stmt last(db_, R"sql(
UPDATE chats SET
  last_ts=CASE WHEN ?7 <> 'system' AND last_kind = 'system' AND last_id <> ?3 THEN ?2 ELSE MAX(last_ts, ?2) END,
  last_id=?3, last_from_me=?4, last_sender=?5, last_preview=?6, last_kind=?7, last_status=?8
WHERE jid=?1 AND (last_id IS NULL OR last_id = ?3 OR
  (?7 <> 'system' AND last_kind = 'system') OR
  (NOT (?7 = 'system' AND last_kind <> 'system') AND
   NOT EXISTS (SELECT 1 FROM messages m WHERE m.chat=?1 AND m.id=chats.last_id AND
               (m.ts > ?2 OR (m.ts = ?2 AND m.rowid > (SELECT n.rowid FROM messages n
                                                      WHERE n.chat=?1 AND n.id=?3))))))
)sql");
    last.bind(1, r.chat).bind(2, r.ts).bind(3, r.id).bind(4, r.fromMe).bind(5, stored.sender);
    last.bind(6, previewOf(stored)).bind(7, stored.kind).bind(8, stored.status).run();
  }
  tx.commit();
  out.isNew = !existed;
  return out;
}

// The chat list shows a chat's last real message, as WhatsApp does: a service
// line ("messages are end-to-end encrypted", "security code changed") only
// when there is nothing else. History brings such lines stamped as ours and
// still "pending", which showed as an empty preview with a clock.
void Store::refreshLast(const std::string& chat) {
  // Two queries, each walking messages_by_ts from the newest message: an
  // ORDER BY on kind first would sort the whole chat.
  Stmt q(db_, "SELECT id, ts, from_me, sender, kind, text, status, file_name, seconds FROM messages "
              "WHERE chat=? AND kind IS NOT 'system' ORDER BY ts DESC, rowid DESC LIMIT 1");
  q.bind(1, chat);
  bool found = q.step();
  Stmt any(db_, "SELECT id, ts, from_me, sender, kind, text, status, file_name, seconds FROM messages "
                "WHERE chat=? ORDER BY ts DESC, rowid DESC LIMIT 1");
  Stmt* row = &q;
  if (!found) {
    any.bind(1, chat);
    found = any.step();
    row = &any;
  }
  if (!found) {
    Stmt u(db_, "UPDATE chats SET last_id=NULL, last_preview='', last_kind='' WHERE jid=?");
    u.bind(1, chat).run();
    return;
  }
  MessageRow r;
  r.id = row->text(0);
  r.ts = row->num(1);
  r.fromMe = row->num(2) != 0;
  r.sender = row->text(3);
  r.kind = row->text(4);
  r.text = row->text(5);
  r.status = static_cast<int>(row->num(6));
  r.fileName = row->text(7);
  r.seconds = static_cast<uint32_t>(row->num(8));
  Stmt u(db_, "UPDATE chats SET last_ts=?2, last_id=?3, last_from_me=?4, last_sender=?5, last_preview=?6, "
              "last_kind=?7, last_status=?8 WHERE jid=?1");
  u.bind(1, chat).bind(2, r.ts).bind(3, r.id).bind(4, r.fromMe).bind(5, r.sender).bind(6, previewOf(r));
  u.bind(7, r.kind).bind(8, r.status).run();
}

bool Store::raiseStatus(const std::string& chat, const std::string& id, int status) {
  // A send the server refused stays failed against "pending" (a stale copy);
  // the server's ack or a receipt (2 and up) is real news: no longer failed.
  Stmt st(db_, "UPDATE messages SET status=?3, send_error=NULL WHERE chat=?1 AND id=?2 AND status < ?3 AND"
               " (send_error IS NULL OR ?3 >= 2)");
  st.bind(1, chat).bind(2, id).bind(3, status).run();
  const bool changed = sqlite3_changes(db_) > 0;
  Stmt c(db_, "UPDATE chats SET last_status=MAX(last_status,?3) WHERE jid=?1 AND last_id=?2 AND NOT EXISTS"
              " (SELECT 1 FROM messages m WHERE m.chat=?1 AND m.id=?2 AND m.send_error IS NOT NULL)");
  c.bind(1, chat).bind(2, id).bind(3, status).run();
  return changed;
}

bool Store::updateStatus(const std::string& chat, const std::string& id, int status) {
  Batch tx(*this);
  const bool changed = raiseStatus(chat, id, status);
  tx.commit();
  return changed;
}

std::optional<std::string> Store::ownChat(const std::string& chat, const std::string& id) {
  {
    Stmt q(db_, "SELECT 1 FROM messages WHERE chat=? AND id=? AND from_me=1");
    q.bind(1, chat).bind(2, id);
    if (q.step()) return chat;
  }
  Stmt byId(db_, "SELECT chat FROM messages WHERE id=? AND from_me=1 LIMIT 1");
  byId.bind(1, id);
  if (byId.step()) return byId.text(0);
  return std::nullopt;
}

std::optional<std::string> Store::ackOwn(const std::string& chat, const std::string& id) {
  Batch tx(*this);
  const std::optional<std::string> where = ownChat(chat, id);
  const bool changed = where && raiseStatus(*where, id, proto::WebMessageInfo_Status_SERVER_ACK);
  tx.commit();
  if (!changed) return std::nullopt;
  return where;
}

std::optional<std::string> Store::failOwn(const std::string& chat, const std::string& id, const std::string& error) {
  Batch tx(*this);
  const std::optional<std::string> where = ownChat(chat, id);
  bool changed = false;
  if (where) {
    // Only a message nobody got yet fails: a late nack for something
    // delivered changes nothing (Sup: status only rises, except an explicit
    // send failure).
    Stmt st(db_, "UPDATE messages SET status=0, send_error=?3 WHERE chat=?1 AND id=?2 AND from_me=1 AND status<=2");
    st.bind(1, *where).bind(2, id).bindText(3, error.empty() ? std::string("error") : error).run();
    changed = sqlite3_changes(db_) > 0;
    if (changed) {
      Stmt c(db_, "UPDATE chats SET last_status=0 WHERE jid=?1 AND last_id=?2");
      c.bind(1, *where).bind(2, id).run();
    }
  }
  tx.commit();
  if (!changed) return std::nullopt;
  return where;
}

void Store::markDeleted(const std::string& chat, const std::string& id) {
  Batch tx(*this);
  // Revoked: nothing of the original stays to be shown (quote, forward
  // mark, media, mentions, album).
  Stmt st(db_, "UPDATE messages SET kind='deleted', text='', thumb=NULL, quoted_id=NULL, quoted_sender=NULL, "
               "quoted_text=NULL, quoted_kind=NULL, quoted_from_me=NULL, forwarded=0, mentions=NULL, extra=NULL, "
               "mime=NULL, width=NULL, height=NULL, seconds=NULL, size=NULL, file_name=NULL, animated=0, lottie=0, "
               "waveform=NULL, album=NULL, media_path=NULL WHERE chat=? AND id=?");
  st.bind(1, chat).bind(2, id).run();
  Stmt c(db_, "UPDATE chats SET last_kind='deleted', last_preview='' WHERE jid=? AND last_id=?");
  c.bind(1, chat).bind(2, id).run();
  tx.commit();
}

bool Store::editMessage(const std::string& chat, const std::string& id, const std::string& kind,
                        const std::string& text, std::vector<std::string>* replies, bool markEdited) {
  Batch tx(*this);
  Stmt st(db_, "UPDATE messages SET text=?3, edited=CASE WHEN ?5 THEN 1 ELSE edited END,"
               " kind=CASE WHEN ?4='' THEN kind ELSE kind END WHERE chat=?1 AND id=?2 AND kind<>'deleted'");
  st.bind(1, chat).bind(2, id).bind(3, text).bind(4, kind).bind(5, markEdited).run();
  const bool changed = sqlite3_changes(db_) > 0;
  if (changed) {
    // Replies quoting it show the new text (Sup records.cpp requote).
    {
      Stmt q(db_, "SELECT id FROM messages WHERE chat=?1 AND quoted_id=?2 AND kind<>'deleted'");
      q.bind(1, chat).bind(2, id);
      while (q.step())
        if (replies) replies->push_back(q.text(0));
    }
    Stmt rq(db_, "UPDATE messages SET quoted_text=?3 WHERE chat=?1 AND quoted_id=?2 AND kind<>'deleted'");
    rq.bind(1, chat).bind(2, id).bind(3, text).run();
    // The chat list's line, for a caption as for a text.
    Stmt m(db_, "SELECT kind, text, file_name, seconds FROM messages WHERE chat=? AND id=?");
    m.bind(1, chat).bind(2, id);
    if (m.step()) {
      MessageRow r;
      r.kind = m.text(0);
      r.text = m.text(1);
      r.fileName = m.text(2);
      r.seconds = static_cast<uint32_t>(m.num(3));
      Stmt c(db_, "UPDATE chats SET last_preview=?3 WHERE jid=?1 AND last_id=?2");
      c.bind(1, chat).bind(2, id).bind(3, previewOf(r)).run();
    }
  }
  tx.commit();
  return changed;
}

bool Store::setReaction(const std::string& chat, const std::string& id, const std::string& sender,
                        const std::string& emoji, int64_t tsMs) {
  Batch tx(*this);
  bool have = false;
  {
    // Only for messages we have: one we do not comes again with its history.
    Stmt q(db_, "SELECT 1 FROM messages WHERE chat=? AND id=?");
    q.bind(1, chat).bind(2, id);
    have = q.step();
  }
  if (!have) {
    tx.commit();
    return false;
  }
  if (emoji.empty()) {
    // Taken back, unless what is stored is newer than the removal.
    Stmt st(db_, "DELETE FROM reactions WHERE chat=? AND id=? AND sender=? AND ts<=?");
    st.bind(1, chat).bind(2, id).bind(3, sender).bind(4, tsMs).run();
  } else {
    // A late or replayed reaction never replaces a newer one (Sup records.cpp).
    Stmt st(db_, "INSERT INTO reactions(chat,id,sender,emoji,ts) VALUES(?,?,?,?,?) ON CONFLICT(chat,id,sender) "
                 "DO UPDATE SET emoji=excluded.emoji, ts=excluded.ts WHERE excluded.ts >= reactions.ts");
    st.bind(1, chat).bind(2, id).bind(3, sender).bind(4, emoji).bind(5, tsMs).run();
  }
  const bool changed = sqlite3_changes(db_) > 0;
  tx.commit();
  return changed;
}

bool Store::addReaction(const std::string& chat, const std::string& id, const std::string& sender,
                        const std::string& emoji, int64_t tsMs) {
  if (emoji.empty()) return false;  // a snapshot lists reactions, not removals
  Batch tx(*this);
  Stmt st(db_, "INSERT OR IGNORE INTO reactions(chat,id,sender,emoji,ts) SELECT ?1,?2,?3,?4,?5"
               " WHERE EXISTS (SELECT 1 FROM messages WHERE chat=?1 AND id=?2)");
  st.bind(1, chat).bind(2, id).bind(3, sender).bind(4, emoji).bind(5, tsMs).run();
  const bool added = sqlite3_changes(db_) > 0;
  tx.commit();
  return added;
}

bool Store::setReceipt(const std::string& chat, const std::string& id, const std::string& participant, int status,
                       int64_t tsMs) {
  if (participant.empty() || status < proto::WebMessageInfo_Status_DELIVERY_ACK) return false;
  Batch tx(*this);
  bool have = false, fromMe = false;
  int64_t members = 0;
  if (isGroupJid(chat)) {
    // The group the message went to: as when it was sent, else as now, at
    // its first receipt - fixed from then on. Not for a message stored
    // before schema v5 (rowid up to store.embed.upto): its first receipt
    // now may come long after people joined (or left), so it gets none and
    // is never capped; its status rises by the group as it is now, as it
    // did before (WaCore before v5).
    Stmt f(db_, "UPDATE messages SET members=(SELECT members FROM groups_meta WHERE jid=?1 AND members > 1)"
                " WHERE chat=?1 AND id=?2 AND from_me=1 AND members IS NULL AND rowid >"
                " COALESCE((SELECT CAST(v AS INTEGER) FROM kv WHERE k='store.embed.upto'), -1)");
    f.bind(1, chat).bind(2, id).run();
  }
  {
    Stmt q(db_, "SELECT from_me, COALESCE(members, (SELECT members FROM groups_meta WHERE jid=?1), 0)"
                " FROM messages WHERE chat=?1 AND id=?2");
    q.bind(1, chat).bind(2, id);
    if (q.step()) {
      have = true;
      fromMe = q.num(0) != 0;
      members = q.num(1);
    }
  }
  if (!have) {
    tx.commit();
    return false;
  }
  // Raised only: a late delivery receipt after the read one changes nothing.
  Stmt st(db_, "INSERT INTO receipts(chat,id,participant,status,ts) VALUES(?,?,?,?,?) "
               "ON CONFLICT(chat,id,participant) DO UPDATE SET status=excluded.status, ts=excluded.ts "
               "WHERE excluded.status > receipts.status");
  st.bind(1, chat).bind(2, id).bind(3, participant).bind(4, status).bind(5, tsMs).run();
  bool changed = sqlite3_changes(db_) > 0;
  if (fromMe) {
    // Any receipt: the server has the message. In a group, the state every
    // other member it went to reached; with one person, theirs.
    int target = proto::WebMessageInfo_Status_SERVER_ACK;
    if (isGroupJid(chat)) {
      const int64_t others = members - 1;
      Stmt r(db_, "SELECT COUNT(*), MIN(status) FROM receipts WHERE chat=? AND id=?");
      r.bind(1, chat).bind(2, id);
      if (others > 0 && r.step() && r.num(0) >= others) target = std::max(target, static_cast<int>(r.num(1)));
    } else {
      target = std::max(target, status);
    }
    if (raiseStatus(chat, id, target)) changed = true;
  }
  tx.commit();
  return changed;
}

void Store::setRecipients(const std::string& chat, const std::string& id, int members) {
  if (members <= 1) return;
  Batch tx(*this);
  Stmt st(db_, "UPDATE messages SET members=?3 WHERE chat=?1 AND id=?2 AND from_me=1 AND members IS NULL");
  st.bind(1, chat).bind(2, id).bind(3, members).run();
  tx.commit();
}

void Store::deleteMessage(const std::string& chat, const std::string& id) {
  Batch tx(*this);
  for (const char* sql : {"DELETE FROM messages WHERE chat=? AND id=?", "DELETE FROM reactions WHERE chat=? AND id=?",
                          "DELETE FROM receipts WHERE chat=? AND id=?",
                          "INSERT OR IGNORE INTO gone(chat,id) VALUES(?,?)"}) {
    Stmt st(db_, sql);
    st.bind(1, chat).bind(2, id).run();
  }
  if (hasActionTables()) {
    // actions: a message deleted before it went out is not sent any more.
    Stmt o(db_, "DELETE FROM outbox WHERE chat=? AND id=?");
    o.bind(1, chat).bind(2, id).run();
  }
  refreshLast(chat);
  tx.commit();
}

void Store::clearChat(const std::string& chat) {
  Batch tx(*this);
  for (const char* sql : {"DELETE FROM messages WHERE chat=?", "DELETE FROM reactions WHERE chat=?",
                          "DELETE FROM receipts WHERE chat=?"}) {
    Stmt st(db_, sql);
    st.bind(1, chat).run();
  }
  if (hasActionTables()) {
    // actions: nothing of the chat is sent (or owed) any more.
    for (const char* sql : {"DELETE FROM outbox WHERE chat=?", "DELETE FROM read_owed WHERE chat=?"}) {
      Stmt st(db_, sql);
      st.bind(1, chat).run();
    }
  }
  refreshLast(chat);
  tx.commit();
}

void Store::setMediaPath(const std::string& chat, const std::string& id, const std::string& path) {
  Batch tx(*this);
  Stmt st(db_, "UPDATE messages SET media_path=? WHERE chat=? AND id=?");
  st.bind(1, path).bind(2, chat).bind(3, id).run();
  tx.commit();
}

std::string Store::mediaPath(const std::string& chat, const std::string& id) {
  Read rd(*this);
  Stmt q(rd.db(), "SELECT media_path FROM messages WHERE chat=? AND id=?");
  q.bind(1, chat).bind(2, id);
  return q.step() ? q.text(0) : std::string();
}

std::optional<std::string> Store::messageProto(const std::string& chat, const std::string& id) {
  Read rd(*this);
  Stmt q(rd.db(), "SELECT proto FROM messages WHERE chat=? AND id=?");
  q.bind(1, chat).bind(2, id);
  if (!q.step() || q.isNull(0)) return std::nullopt;
  wa::Bytes b = q.blob(0);
  return std::string(b.begin(), b.end());
}

std::optional<std::string> Store::messageProtoById(const std::string& id) {
  Read rd(*this);
  Stmt q(rd.db(), "SELECT proto FROM messages WHERE id=? LIMIT 1");
  q.bind(1, id);
  if (!q.step() || q.isNull(0)) return std::nullopt;
  wa::Bytes b = q.blob(0);
  return std::string(b.begin(), b.end());
}

std::optional<std::pair<std::string, int64_t>> Store::oldestProto(const std::string& chat) {
  Read rd(*this);
  Stmt q(rd.db(), "SELECT proto, ts FROM messages WHERE chat=? AND proto IS NOT NULL ORDER BY ts, id LIMIT 1");
  q.bind(1, chat);
  if (!q.step()) return std::nullopt;
  wa::Bytes b = q.blob(0);
  return std::make_pair(std::string(b.begin(), b.end()), q.num(1));
}

std::optional<MessageRef> Store::lastMessage(const std::string& chat) {
  Read rd(*this);
  Stmt q(rd.db(), "SELECT id, sender, from_me, ts FROM messages WHERE chat=? ORDER BY ts DESC, rowid DESC LIMIT 1");
  q.bind(1, chat);
  if (!q.step()) return std::nullopt;
  return MessageRef{q.text(0), q.text(1), q.num(2) != 0, q.num(3)};
}

// ------------------------------------------------------------------ chats

void Store::upsertChat(const ChatPatch& p) {
  Batch tx(*this);
  {
    Stmt c(db_, "INSERT OR IGNORE INTO chats(jid,is_group) VALUES(?,?)");
    c.bind(1, p.jid).bind(2, isGroupJid(p.jid)).run();
  }
  Stmt st(db_, R"sql(
UPDATE chats SET
  name=COALESCE(?2, name), unread=COALESCE(?3, unread), archived=COALESCE(?4, archived),
  pinned=COALESCE(?5, pinned), muted_until=COALESCE(?6, muted_until), ephemeral=COALESCE(?7, ephemeral),
  last_ts=CASE WHEN last_id IS NULL THEN MAX(last_ts, COALESCE(?8, 0)) ELSE last_ts END,
  read_only=COALESCE(?9, read_only)
WHERE jid=?1
)sql");
  st.bind(1, p.jid).bindOpt(2, p.name).bindOpt(3, p.unread).bindOpt(4, p.archived).bindOpt(5, p.pinned);
  st.bindOpt(6, p.mutedUntil).bindOpt(7, p.ephemeral).bindOpt(8, p.ts).bindOpt(9, p.readOnly).run();
  if (p.unread && *p.unread == 0) {
    // Read on the phone: it sent the receipts - ours owed (2, actions)
    // are owed no more either.
    Stmt m(db_, "UPDATE messages SET unread=0 WHERE chat=? AND unread IN (1, 2)");
    m.bind(1, p.jid).run();
    if (hasActionTables()) {
      Stmt o(db_, "DELETE FROM read_owed WHERE chat=?");
      o.bind(1, p.jid).run();
    }
  }
  if (p.markedUnread) {
    // -1 = "marked unread" (no number): the next message makes it a real
    // count of one, not two (Sup: >0 count, 0 read, -1 marked).
    Stmt m(db_, "UPDATE chats SET unread=CASE WHEN unread > 0 THEN unread ELSE -1 END WHERE jid=?");
    m.bind(1, p.jid).run();
  }
  tx.commit();
}

void Store::deleteChat(const std::string& jid) {
  Batch tx(*this);
  for (const char* sql : {"DELETE FROM chats WHERE jid=?", "DELETE FROM messages WHERE chat=?",
                          "DELETE FROM reactions WHERE chat=?", "DELETE FROM receipts WHERE chat=?",
                          "DELETE FROM gone WHERE chat=?"}) {
    Stmt st(db_, sql);
    st.bind(1, jid).run();
  }
  if (hasActionTables()) {
    for (const char* sql : {"DELETE FROM outbox WHERE chat=?", "DELETE FROM read_owed WHERE chat=?"}) {
      Stmt st(db_, sql);
      st.bind(1, jid).run();
    }
  }
  tx.commit();
}

bool Store::chatExists(const std::string& jid) {
  Read rd(*this);
  Stmt q(rd.db(), "SELECT 1 FROM chats WHERE jid=?");
  q.bind(1, jid);
  return q.step();
}

std::vector<MessageRef> Store::takeUnread(const std::string& chat, int limit) {
  Batch tx(*this);
  std::vector<MessageRef> out;
  {
    Stmt q(db_, "SELECT id, sender, ts FROM messages WHERE chat=? AND unread=1 AND from_me=0 "
                "ORDER BY ts DESC LIMIT ?");
    q.bind(1, chat).bind(2, limit);
    while (q.step()) out.push_back(MessageRef{q.text(0), q.text(1), false, q.num(2)});
  }
  Stmt m(db_, "UPDATE messages SET unread=0 WHERE chat=? AND unread=1");
  m.bind(1, chat).run();
  Stmt c(db_, "UPDATE chats SET unread=0 WHERE jid=?");
  c.bind(1, chat).run();
  tx.commit();
  return out;
}

int Store::unreadCount(const std::string& chat) {
  Read rd(*this);
  Stmt q(rd.db(), "SELECT unread FROM chats WHERE jid=?");
  q.bind(1, chat);
  return q.step() ? static_cast<int>(q.num(0)) : 0;
}

// --------------------------------------------------------------- contacts

bool Store::upsertContact(const ContactPatch& p) {
  Batch tx(*this);
  std::string name, notify, verified;
  bool existed = false;
  {
    Stmt q(db_, "SELECT name, notify, verified FROM contacts WHERE jid=?");
    q.bind(1, p.jid);
    if (q.step()) {
      existed = true;
      name = q.text(0);
      notify = q.text(1);
      verified = q.text(2);
    }
  }
  if (!existed) {
    Stmt c(db_, "INSERT OR IGNORE INTO contacts(jid) VALUES(?)");
    c.bind(1, p.jid).run();
  }
  // Unchanged values are not written again (a push name comes with every message).
  Stmt st(db_, R"sql(
UPDATE contacts SET lid=COALESCE(?2,lid), phone=COALESCE(?3,phone), name=COALESCE(?4,name),
  notify=COALESCE(?5,notify), verified=COALESCE(?6,verified), status=COALESCE(?7,status) WHERE jid=?1 AND
  (lid IS NOT COALESCE(?2,lid) OR phone IS NOT COALESCE(?3,phone) OR name IS NOT COALESCE(?4,name) OR
   notify IS NOT COALESCE(?5,notify) OR verified IS NOT COALESCE(?6,verified) OR status IS NOT COALESCE(?7,status))
)sql");
  st.bind(1, p.jid).bindOpt(2, p.lid).bindOpt(3, p.phone).bindOpt(4, p.name).bindOpt(5, p.notify);
  st.bindOpt(6, p.verified).bindOpt(7, p.status).run();
  tx.commit();
  return (p.name && *p.name != name) || (p.notify && *p.notify != notify) || (p.verified && *p.verified != verified);
}

bool Store::fillNotify(const std::string& jid, const std::string& notify) {
  if (jid.empty() || notify.empty()) return false;
  Batch tx(*this);
  {
    Stmt c(db_, "INSERT OR IGNORE INTO contacts(jid) VALUES(?)");
    c.bind(1, jid).run();
  }
  Stmt st(db_, "UPDATE contacts SET notify=?2 WHERE jid=?1 AND COALESCE(notify,'') = ''");
  st.bind(1, jid).bind(2, notify).run();
  const bool changed = sqlite3_changes(db_) > 0;
  tx.commit();
  return changed;
}

std::string Store::displayName(const std::string& jid) {
  Read rd(*this);
  return displayNameOn(rd.db(), jid);
}

// ------------------------------------------------------------- LID merges

std::vector<std::string> Store::lidJids() {
  Read rd(*this);
  std::string sql = "SELECT jid FROM contacts WHERE jid LIKE '%@lid' UNION SELECT jid FROM chats WHERE jid LIKE '%@lid'"
                    " UNION SELECT sender FROM messages WHERE sender LIKE '%@lid'"
                    " UNION SELECT quoted_sender FROM messages WHERE quoted_sender LIKE '%@lid'"
                    " UNION SELECT sender FROM reactions WHERE sender LIKE '%@lid'";
  if (version_ >= 2) sql += " UNION SELECT participant FROM receipts WHERE participant LIKE '%@lid'";
  Stmt q(rd.db(), sql.c_str());
  std::vector<std::string> out;
  while (q.step()) out.push_back(q.text(0));
  return out;
}

std::map<std::string, std::string> Store::lidNumbers(const std::vector<std::string>& lids) {
  Read rd(*this);
  std::map<std::string, std::string> out;
  Stmt q(rd.db(), "SELECT jid FROM contacts WHERE lid=?1 AND jid LIKE '%@s.whatsapp.net' LIMIT 1");
  for (const std::string& lid : lids) {
    if (lid.empty() || out.count(lid)) continue;
    q.reset();
    q.bind(1, lid);
    if (q.step()) out[lid] = q.text(0);
  }
  return out;
}

Store::Merge Store::mergeLid(const std::string& lid, const std::string& pn) {
  Merge out;
  // Only a LID into a phone number: a pair the other way round (BaileysCPP
  // forwards some so) would turn the person's chat into a LID chat and drop
  // their contact.
  if (!wa::binary::isLidUser(lid) || !wa::binary::isPnUser(pn)) return out;
  Batch tx(*this);
  {
    // The number's contact learns its LID (the backfills map authors by it).
    Stmt l(db_, "UPDATE contacts SET lid=?2 WHERE jid=?1 AND COALESCE(lid,'') = ''");
    l.bind(1, pn).bind(2, lid).run();
  }
  // Most mappings name nobody stored under the LID: nothing more to do. Each
  // look-up is an index one (the partial indexes of schema v2).
  bool named = false;
  {
    Stmt any(db_, R"sql(
SELECT 1 FROM chats WHERE jid=?1 UNION ALL SELECT 1 FROM contacts WHERE jid=?1
UNION ALL SELECT 1 FROM messages WHERE sender=?1 AND sender LIKE '%@lid'
UNION ALL SELECT 1 FROM messages WHERE quoted_sender=?1 AND quoted_sender LIKE '%@lid'
UNION ALL SELECT 1 FROM reactions WHERE sender=?1 AND sender LIKE '%@lid'
UNION ALL SELECT 1 FROM receipts WHERE participant=?1 AND participant LIKE '%@lid' LIMIT 1
)sql");
    any.bind(1, lid);
    named = any.step();
  }
  if (!named) {
    tx.commit();
    return out;
  }
  {
    Stmt q(db_, "SELECT chat FROM messages WHERE sender=?1 AND sender LIKE '%@lid' UNION "
                "SELECT chat FROM messages WHERE quoted_sender=?1 AND quoted_sender LIKE '%@lid'");
    q.bind(1, lid);
    while (q.step()) out.touched.push_back(q.text(0));
  }

  // The contact: the number keeps the names it has (Sup mergeLidContact).
  {
    Stmt c(db_, "SELECT name, notify, verified, status, phone FROM contacts WHERE jid=?");
    c.bind(1, lid);
    if (c.step()) {
      const std::string name = c.text(0), notify = c.text(1), verified = c.text(2), status = c.text(3),
                        phone = c.text(4);
      {
        Stmt ins(db_, "INSERT OR IGNORE INTO contacts(jid) VALUES(?)");
        ins.bind(1, pn).run();
      }
      Stmt up(db_, "UPDATE contacts SET name=COALESCE(NULLIF(name,''), NULLIF(?2,'')), "
                   "notify=COALESCE(NULLIF(notify,''), NULLIF(?3,'')), verified=COALESCE(NULLIF(verified,''), NULLIF(?4,'')), "
                   "status=COALESCE(NULLIF(status,''), NULLIF(?5,'')), phone=COALESCE(NULLIF(phone,''), NULLIF(?6,'')), "
                   "lid=COALESCE(NULLIF(lid,''), ?7) WHERE jid=?1");
      up.bind(1, pn).bind(2, name).bind(3, notify).bind(4, verified).bind(5, status).bind(6, phone).bind(7, lid).run();
      Stmt del(db_, "DELETE FROM contacts WHERE jid=?");
      del.bind(1, lid).run();
    }
  }
  // Group authors, quotes of theirs, reactions and receipts.
  for (const char* sql : {"UPDATE messages SET sender=?2 WHERE sender=?1 AND sender LIKE '%@lid'",
                          "UPDATE messages SET quoted_sender=?2 WHERE quoted_sender=?1 AND quoted_sender LIKE '%@lid'",
                          "UPDATE OR IGNORE reactions SET sender=?2 WHERE sender=?1 AND sender LIKE '%@lid'",
                          "DELETE FROM reactions WHERE sender=?1 AND sender LIKE '%@lid'",
                          "UPDATE OR IGNORE receipts SET participant=?2 WHERE participant=?1 AND participant LIKE '%@lid'",
                          "DELETE FROM receipts WHERE participant=?1 AND participant LIKE '%@lid'",
                          "UPDATE chats SET last_sender=?2 WHERE last_sender=?1"}) {
    Stmt st(db_, sql);
    st.bind(1, lid).bind(2, pn).run();
  }

  // The chat (Sup records.cpp mergeLid): its messages move over, a message
  // the number's chat has already (same id) stays once; the unread counts
  // add up; the last message is found again.
  std::optional<int64_t> lidUnread;
  {
    Stmt c(db_, "SELECT unread FROM chats WHERE jid=?");
    c.bind(1, lid);
    if (c.step()) lidUnread = c.num(0);
  }
  if (!lidUnread) {
    tx.commit();
    return out;
  }
  bool pnExisted = false;
  {
    Stmt q(db_, "SELECT 1 FROM chats WHERE jid=?");
    q.bind(1, pn);
    pnExisted = q.step();
  }
  if (!pnExisted) {
    // The LID's chat becomes the number's as it is (archive, pin, mute, name).
    Stmt mv(db_, "UPDATE chats SET jid=?2, is_group=0 WHERE jid=?1");
    mv.bind(1, lid).bind(2, pn).run();
  } else {
    Stmt up(db_, "UPDATE chats SET unread=CASE WHEN ?2 > 0 THEN MAX(unread,0)+?2 "
                 "WHEN ?2 < 0 AND unread = 0 THEN -1 ELSE unread END, "
                 "name=COALESCE(name, (SELECT name FROM chats WHERE jid=?3)) WHERE jid=?1");
    up.bind(1, pn).bind(2, *lidUnread).bind(3, lid).run();
  }
  for (const char* sql : {"UPDATE OR IGNORE messages SET chat=?2 WHERE chat=?1", "DELETE FROM messages WHERE chat=?1",
                          "UPDATE OR IGNORE reactions SET chat=?2 WHERE chat=?1", "DELETE FROM reactions WHERE chat=?1",
                          "UPDATE OR IGNORE receipts SET chat=?2 WHERE chat=?1", "DELETE FROM receipts WHERE chat=?1",
                          "UPDATE OR IGNORE gone SET chat=?2 WHERE chat=?1", "DELETE FROM gone WHERE chat=?1",
                          "DELETE FROM chats WHERE jid=?1"}) {
    Stmt st(db_, sql);
    st.bind(1, lid).bind(2, pn).run();
  }
  if (hasActionTables()) {
    // actions: what the LID chat had to send, or owed, goes with its messages.
    for (const char* sql : {"UPDATE OR IGNORE outbox SET chat=?2 WHERE chat=?1", "DELETE FROM outbox WHERE chat=?1",
                            "UPDATE OR IGNORE read_owed SET chat=?2 WHERE chat=?1",
                            "DELETE FROM read_owed WHERE chat=?1"}) {
      Stmt st(db_, sql);
      st.bind(1, lid).bind(2, pn).run();
    }
  }
  refreshLast(pn);
  out.chatMerged = true;
  out.touched.push_back(pn);
  tx.commit();
  return out;
}

// ----------------------------------------------------------------- groups

void Store::setGroup(const std::string& jid, const std::string& subject, const std::string& json) {
  Batch tx(*this);
  Stmt st(db_, "INSERT OR REPLACE INTO groups_meta(jid,subject,json,fetched,members) VALUES(?1,?2,?3,?4,"
               "CASE WHEN json_valid(?3) THEN COALESCE(json_array_length(?3, '$.participants'), 0) ELSE 0 END)");
  st.bind(1, jid).bind(2, subject).bind(3, json).bind(4, nowSeconds()).run();
  if (!subject.empty()) {
    ChatPatch p;
    p.jid = jid;
    p.name = subject;
    upsertChat(p);
  }
  tx.commit();
}

std::optional<std::pair<std::string, int64_t>> Store::groupJson(const std::string& jid) {
  Read rd(*this);
  Stmt q(rd.db(), "SELECT json, fetched FROM groups_meta WHERE jid=?");
  q.bind(1, jid);
  if (!q.step()) return std::nullopt;
  return std::make_pair(q.text(0), q.num(1));
}

// --------------------------------------------------------------------- kv

std::string Store::kvGet(const std::string& key) {
  Read rd(*this);
  Stmt q(rd.db(), "SELECT v FROM kv WHERE k=?");
  q.bind(1, key);
  return q.step() ? q.text(0) : std::string();
}

void Store::kvSet(const std::string& key, const std::string& value) {
  Batch tx(*this);
  Stmt st(db_, "INSERT OR REPLACE INTO kv(k,v) VALUES(?,?)");
  st.bind(1, key).bind(2, value).run();
  tx.commit();
}

// ------------------------------------------------------------------- JSON

// A group's "read" from history (the server's: someone read it) is shown as
// read only when every member the message went to did (Sup queries.cpp),
// counted from the receipts it has: the members fixed when it was sent or
// when its first receipt came (`m`.members), so people who join later take
// no read back. A message with no receipts (stored before schema v5, or
// history that listed none), or one the backfill has still to read the
// receipts of (backfillEmbedded), keeps what is stored.
#define WA_EMBEDDED_READ(r)                                                                                      \
  "(" r " <= COALESCE((SELECT CAST(v AS INTEGER) FROM kv WHERE k='store.embed.cursor'), 9223372036854775807)" \
  " OR " r " > COALESCE((SELECT CAST(v AS INTEGER) FROM kv WHERE k='store.embed.upto'), -1))"
#define WA_GROUP_STATUS(m, status)                                                                             \
  "CASE WHEN " m ".from_me=1 AND " status ">=4 AND " m ".members>1 AND " WA_EMBEDDED_READ(m ".rowid")          \
  " AND (SELECT COUNT(*) > 0 AND TOTAL(r.status >= 4) < " m ".members - 1 FROM receipts r WHERE r.chat=" m \
  ".chat AND r.id=" m ".id) THEN 3 ELSE " status " END"

// Column 17 is the last message's status as shown.
std::string Store::chatSelect() const {
  std::string s = R"sql(
SELECT c.jid,
  COALESCE(NULLIF(c.name,''), NULLIF(ct.name,''), NULLIF(ct.notify,''), NULLIF(ct.verified,'')) AS title,
  c.is_group, c.unread, c.last_ts, c.last_id, c.last_from_me, c.last_sender, c.last_preview, c.last_kind,
  c.last_status, c.archived, c.pinned, c.muted_until, c.ephemeral, c.read_only,
  (SELECT COALESCE(NULLIF(s.name,''), NULLIF(s.notify,'')) FROM contacts s WHERE s.jid=c.last_sender),
)sql";
  // A store behind its schema (openProblem): plain statuses.
  if (version_ >= 5)
    s += WA_GROUP_STATUS("lm", "c.last_status")
        " FROM chats c LEFT JOIN contacts ct ON ct.jid = c.jid LEFT JOIN messages lm ON lm.chat = c.jid AND lm.id = c.last_id";
  else
    s += "c.last_status FROM chats c LEFT JOIN contacts ct ON ct.jid = c.jid";
  return s + "\n";
}

void Store::writeChat(Stmt& q, Json& j) {
  const std::string jid = q.text(0);
  j.obj().kv("jid", jid);
  j.kv("title", q.isNull(1) ? phoneOf(jid) : q.text(1));
  j.kvb("group", q.num(2) != 0).kv("unread", q.num(3)).kv("ts", q.num(4));
  j.opt("lastId", q.text(5)).kvb("lastFromMe", q.num(6) != 0);
  const std::string sender = q.text(7);
  if (!sender.empty()) j.kv("lastSender", q.isNull(16) ? phoneOf(sender) : q.text(16));
  j.kv("preview", q.text(8)).opt("lastKind", q.text(9)).kv("lastStatus", q.num(17));
  j.kvb("archived", q.num(11) != 0).kvb("pinned", q.num(12) != 0).opt("mutedUntil", q.num(13));
  j.opt("ephemeral", q.num(14)).optb("readOnly", q.num(15) != 0);
  j.end();
}

std::string Store::chatsJson(bool archived, int offset, int limit, const std::string& search) {
  Read rd(*this);
  std::string sql = chatSelect() + " WHERE c.archived=?1 AND (c.last_ts > 0 OR c.is_group=1)";
  // Any case, Cyrillic too, ё = е; what is typed is taken literally (% _).
  if (!search.empty()) sql += " AND (wa_fold(title) LIKE ?4 ESCAPE '\\' OR c.jid LIKE ?4 ESCAPE '\\')";
  sql += " ORDER BY c.pinned DESC, c.last_ts DESC LIMIT ?2 OFFSET ?3";
  Stmt q(rd.db(), sql.c_str());
  q.bind(1, archived).bind(2, limit > 0 ? limit : 500).bind(3, offset);
  if (!search.empty()) q.bind(4, containsPattern(search));
  Json j;
  j.arr();
  while (q.step()) writeChat(q, j);
  j.end();
  return j.take();
}

std::string Store::chatJson(const std::string& jid) {
  Read rd(*this);
  Stmt q(rd.db(), (chatSelect() + " WHERE c.jid=?").c_str());
  q.bind(1, jid);
  Json j;
  if (q.step()) writeChat(q, j);
  else j.obj().kv("jid", jid).kv("title", displayNameOn(rd.db(), jid)).kvb("group", isGroupJid(jid)).end();
  return j.take();
}

// Columns 38-42: album, sendError, the status as shown, the quoted message's
// edit mark, the quote marked ours. A store behind its schema (openProblem)
// has NULL for what it does not have yet, and plain statuses. Column 43: the
// rowid - the order messages of one second arrived in ("seq", see edgeSeq).
// Column 44: wa_resend can send it again ("resendable"): our failed message
// (status 0) with an outbox entry to send it from - not one whose file is
// gone ("file": it would fail the same way). A failure an earlier core
// stored (a 463 before the outbox) or history's own ERROR status has none.
std::string Store::messageSelect() const {
  const int v = version_;
  std::string s = R"sql(
SELECT m.chat, m.id, m.from_me, m.sender, m.push_name, m.ts, m.kind, m.text, m.status, m.forwarded, m.edited,
  m.starred, m.view_once, m.quoted_id, m.quoted_sender, m.quoted_text, m.quoted_kind, m.mime, m.width,
  m.height, m.seconds, m.size, m.file_name, m.animated, m.lottie, m.thumb, m.waveform, m.extra, m.mentions,
  m.media_path,
  (SELECT COALESCE(NULLIF(s.name,''), NULLIF(s.notify,''), NULLIF(s.verified,'')) FROM contacts s WHERE s.jid=m.sender),
  (SELECT COALESCE(NULLIF(q.name,''), NULLIF(q.notify,'')) FROM contacts q WHERE q.jid=m.quoted_sender),
  qm.from_me, qm.sender, qm.text, qm.kind,
  (SELECT COALESCE(NULLIF(s.name,''), NULLIF(s.notify,''), NULLIF(s.verified,'')) FROM contacts s WHERE s.jid=qm.sender),
  qm.push_name, )sql";
  s += v >= 2 ? "m.album, m.send_error, " : "NULL, NULL, ";
  s += v >= 5 ? WA_GROUP_STATUS("m", "m.status") : "m.status";
  s += ", qm.edited, ";
  s += v >= 5 ? "m.quoted_from_me" : "NULL";
  s += ", m.rowid, ";
  s += v >= 6 ? "(m.from_me = 1 AND m.status = 0 AND COALESCE(m.send_error, '') <> 'file' AND"
                " EXISTS (SELECT 1 FROM outbox o WHERE o.chat = m.chat AND o.id = m.id))"
              : "0";
  s += R"sql(
FROM messages m
LEFT JOIN messages qm ON qm.chat = m.chat AND qm.id = m.quoted_id
)sql";
  return s;
}

void Store::writeMessage(sqlite3* db, Stmt& q, Json& j) {
  const std::string chat = q.text(0), id = q.text(1);
  j.obj().kv("chat", chat).kv("id", id).kvb("fromMe", q.num(2) != 0);
  const std::string sender = q.text(3);
  if (!sender.empty()) {
    j.kv("sender", sender);
    std::string name = q.text(30);
    if (name.empty()) name = q.text(4);  // push name
    if (name.empty()) name = phoneOf(sender);
    j.kv("senderName", name);
  }
  j.kv("ts", q.num(5)).kv("seq", q.num(43)).kv("kind", q.text(6)).opt("text", q.text(7)).kv("status", q.num(40));
  j.optb("forwarded", q.num(9) != 0).optb("edited", q.num(10) != 0).optb("starred", q.num(11) != 0);
  j.optb("viewOnce", q.num(12) != 0);
  const std::string quotedId = q.text(13);
  if (!quotedId.empty()) {
    // The quoted message as stored when we have it (its author, its edits),
    // else what the reply carried (Sup queries.cpp).
    const bool stored = !q.isNull(32);
    bool fromMe = false;
    std::string qs, name;
    if (stored) {
      fromMe = q.num(32) != 0;
      if (!fromMe) {
        qs = q.text(33);
        name = q.text(36);
        if (name.empty()) name = q.text(37);
      }
    } else {
      qs = q.text(14);
      // Ours only when the reply said so (Client::fixRow marks it): an empty
      // author is someone nobody named, not us (Sup: COALESCE(q.from_me, 0)).
      fromMe = q.num(42) == 1;
      name = q.text(31);
    }
    if (!qs.empty() && name.empty()) name = phoneOf(qs);
    std::string text = q.text(15), kindName = q.text(16);
    if (stored && (text.empty() || q.num(41) != 0)) text = q.text(34);
    if (stored && kindName.empty()) kindName = q.text(35);
    j.key("quoted").obj().kv("id", quotedId).optb("fromMe", fromMe).opt("sender", qs);
    if (!qs.empty()) j.kv("senderName", name);
    j.opt("text", text).opt("kind", kindName).end();
  }
  const std::string mime = q.text(17);
  const wa::Bytes thumb = q.blob(25);
  if (!mime.empty() || !thumb.empty() || q.num(20) != 0) {
    j.key("media").obj().opt("mime", mime).opt("width", q.num(18)).opt("height", q.num(19));
    j.opt("seconds", q.num(20)).opt("size", q.num(21)).opt("fileName", q.text(22));
    j.optb("animated", q.num(23) != 0).optb("lottie", q.num(24) != 0);
    if (!thumb.empty()) j.kv("thumb", wa::base64Encode(thumb));
    const wa::Bytes wave = q.blob(26);
    if (!wave.empty()) j.kv("waveform", wa::base64Encode(wave));
    // A path with a ".." part was written by an older core from a hostile
    // mimetype: never hand it out, so the app asks again and downloadMedia
    // stores the file under a checked name.
    const std::string path = q.text(29);
    if (!path.empty() && !hasParentRef(pathFromUtf8(path))) j.kv("path", path);
    j.end();
  }
  const std::string extra = q.text(27);
  if (!extra.empty()) j.key("extra").raw(extra);
  const std::string mentions = q.text(28);
  if (!mentions.empty()) j.key("mentions").raw(mentions);
  j.opt("album", q.text(38)).opt("sendError", q.text(39)).optb("resendable", q.num(44) != 0);

  // reactions: emoji -> count, and ours
  Stmt r(db, "SELECT emoji, COUNT(*), MAX(sender='') FROM reactions WHERE chat=? AND id=? GROUP BY emoji "
             "ORDER BY COUNT(*) DESC");
  r.bind(1, chat).bind(2, id);
  bool any = false;
  while (r.step()) {
    if (!any) {
      j.key("reactions").arr();
      any = true;
    }
    j.obj().kv("emoji", r.text(0)).kv("count", r.num(1)).optb("mine", r.num(2) != 0).end();
  }
  if (any) j.end();
  j.end();
}

namespace {

// A chat's messages are in the order of their time and, within one second,
// of their arrival - the rowid (Sup: ORDER BY m.ts, m.id, its id an INTEGER
// PRIMARY KEY), handed out as "seq": an upsert keeps it, so the echo of our
// send, a status or an edit leave a message where it was. The random
// WhatsApp id would shuffle messages of one second. A page's edge is named
// by its id: its rowid is looked up; an edge deleted meanwhile takes in all
// of its second (the app drops the rows it already shows).
int64_t edgeSeq(sqlite3* db, const std::string& chat, const std::string& id, bool older) {
  Stmt q(db, "SELECT rowid FROM messages WHERE chat=? AND id=?");
  q.bind(1, chat).bind(2, id);
  if (q.step()) return q.num(0);
  return older ? INT64_MAX : -1;
}

}  // namespace

std::string Store::messagesJson(const std::string& chat, int64_t beforeTs, const std::string& beforeId, int limit) {
  Read rd(*this);
  std::string sql = messageSelect() + " WHERE m.chat=?1";
  if (beforeTs > 0) sql += " AND (m.ts < ?2 OR (m.ts = ?2 AND m.rowid < ?3))";
  sql += " ORDER BY m.ts DESC, m.rowid DESC LIMIT ?4";
  Stmt q(rd.db(), sql.c_str());
  q.bind(1, chat).bind(4, limit > 0 ? limit : 40);
  if (beforeTs > 0) q.bind(2, beforeTs).bind(3, edgeSeq(rd.db(), chat, beforeId, true));
  Json j;
  j.arr();
  while (q.step()) writeMessage(rd.db(), q, j);
  j.end();
  return j.take();
}

namespace {

// Rows written one by one, joined in the order wanted.
std::string joinedArray(const std::vector<std::string>& parts) {
  Json j;
  j.arr();
  for (const std::string& p : parts) j.raw(p);
  j.end();
  return j.take();
}

}  // namespace

std::string Store::messagesAfterJson(const std::string& chat, int64_t afterTs, const std::string& afterId, int limit) {
  Read rd(*this);
  Stmt q(rd.db(), (messageSelect() +
                   " WHERE m.chat=?1 AND (m.ts > ?2 OR (m.ts = ?2 AND m.rowid > ?3)) ORDER BY m.ts, m.rowid LIMIT ?4")
                      .c_str());
  q.bind(1, chat).bind(2, afterTs).bind(3, edgeSeq(rd.db(), chat, afterId, false)).bind(4, limit > 0 ? limit : 40);
  std::vector<std::string> rows;
  while (q.step()) {
    Json one;
    writeMessage(rd.db(), q, one);
    rows.push_back(one.take());
  }
  std::reverse(rows.begin(), rows.end());
  return joinedArray(rows);
}

std::string Store::messagesAroundJson(const std::string& chat, const std::string& id, int before, int after) {
  Read rd(*this);
  int64_t ts = 0, seq = 0;
  {
    Stmt at(rd.db(), "SELECT ts, rowid FROM messages WHERE chat=? AND id=?");
    at.bind(1, chat).bind(2, id);
    if (!at.step()) return "[]";
    ts = at.num(0);
    seq = at.num(1);
  }
  std::vector<std::string> rows;
  {
    Stmt newer(rd.db(), (messageSelect() +
                         " WHERE m.chat=?1 AND (m.ts > ?2 OR (m.ts = ?2 AND m.rowid > ?3)) ORDER BY m.ts, m.rowid"
                         " LIMIT ?4")
                            .c_str());
    newer.bind(1, chat).bind(2, ts).bind(3, seq).bind(4, std::max(after, 0));
    while (newer.step()) {
      Json one;
      writeMessage(rd.db(), newer, one);
      rows.push_back(one.take());
    }
    std::reverse(rows.begin(), rows.end());
  }
  Stmt older(rd.db(), (messageSelect() +
                       " WHERE m.chat=?1 AND (m.ts < ?2 OR (m.ts = ?2 AND m.rowid <= ?3))"
                       " ORDER BY m.ts DESC, m.rowid DESC LIMIT ?4")
                          .c_str());
  older.bind(1, chat).bind(2, ts).bind(3, seq).bind(4, std::max(before, 0) + 1);
  while (older.step()) {
    Json one;
    writeMessage(rd.db(), older, one);
    rows.push_back(one.take());
  }
  return joinedArray(rows);
}

std::string Store::messageJson(const std::string& chat, const std::string& id) {
  Read rd(*this);
  Stmt q(rd.db(), (messageSelect() + " WHERE m.chat=? AND m.id=?").c_str());
  q.bind(1, chat).bind(2, id);
  Json j;
  if (q.step()) writeMessage(rd.db(), q, j);
  else j.null();
  return j.take();
}

std::string Store::contactsJson(const std::string& search) {
  Read rd(*this);
  std::string sql =
      "SELECT jid, name, notify, verified, status FROM contacts WHERE jid LIKE '%@s.whatsapp.net'"
      " AND (COALESCE(name,'') <> '' OR COALESCE(notify,'') <> '' OR COALESCE(verified,'') <> '')";
  if (!search.empty())
    sql += " AND (wa_fold(name) LIKE ?1 ESCAPE '\\' OR wa_fold(notify) LIKE ?1 ESCAPE '\\' OR"
           " wa_fold(verified) LIKE ?1 ESCAPE '\\' OR jid LIKE ?1 ESCAPE '\\')";
  sql += " ORDER BY COALESCE(name,'') = '', COALESCE(NULLIF(name,''), NULLIF(verified,''), notify) COLLATE NOCASE";
  Stmt q(rd.db(), sql.c_str());
  if (!search.empty()) q.bind(1, containsPattern(search));
  Json j;
  j.arr();
  while (q.step()) {
    const std::string jid = q.text(0);
    j.obj().kv("jid", jid).kv("title", displayNameOn(rd.db(), jid)).kv("phoneNumber", phoneOf(jid));
    j.opt("name", q.text(1)).opt("notify", q.text(2)).opt("verifiedName", q.text(3)).opt("status", q.text(4));
    j.end();
  }
  j.end();
  return j.take();
}

std::string Store::contactJson(const std::string& jid) {
  Read rd(*this);
  Stmt q(rd.db(), "SELECT lid, phone, name, notify, verified, status FROM contacts WHERE jid=?");
  q.bind(1, jid);
  Json j;
  j.obj().kv("jid", jid).kv("title", displayNameOn(rd.db(), jid));
  if (q.step()) {
    j.opt("lid", q.text(0)).opt("phone", q.text(1)).opt("name", q.text(2)).opt("notify", q.text(3));
    j.opt("verifiedName", q.text(4)).opt("status", q.text(5));
  }
  if (jid.find("@s.whatsapp.net") != std::string::npos) j.kv("phoneNumber", phoneOf(jid));
  j.end();
  return j.take();
}

// --------------------------------------------------------------- searches

namespace {

// Each word a quoted prefix ("word"*): what was typed is never FTS syntax
// (Sup queries.cpp search); ё as е, as the index has it. "" = nothing to look for.
std::string ftsQuery(const std::string& query) {
  std::string out, word;
  auto flush = [&] {
    std::string w;
    bool letters = false;
    for (char c : word) {
      if (c == '"') continue;
      if (static_cast<unsigned char>(c) >= 0x80 || std::isalnum(static_cast<unsigned char>(c))) letters = true;
      w += c;
    }
    word.clear();
    if (!letters) return;
    // ё/Ё -> е/Е
    std::string folded;
    for (size_t i = 0; i < w.size(); ++i) {
      if (i + 1 < w.size() && w[i] == '\xD1' && w[i + 1] == '\x91') folded += "\xD0\xB5", ++i;
      else if (i + 1 < w.size() && w[i] == '\xD0' && w[i + 1] == '\x81') folded += "\xD0\x95", ++i;
      else folded += w[i];
    }
    if (!out.empty()) out += ' ';
    out += '"' + folded + "\"*";
  };
  for (char c : query) {
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') flush();
    else word += c;
  }
  flush();
  return out;
}

}  // namespace

std::string Store::searchMessagesJson(const std::string& query, const std::string& chat, int limit, int64_t beforeTs,
                                      const std::string& beforeId) {
  const std::string fts = ftsQuery(query);
  if (fts.empty() || version_ < 3) return "[]";  // no index before schema v3 (openProblem)
  Read rd(*this);
  std::string sql = R"sql(
SELECT m.chat, m.id, m.ts, m.from_me, m.sender, m.kind, m.text, m.push_name,
  COALESCE(NULLIF(c.name,''), NULLIF(ct.name,''), NULLIF(ct.notify,''), NULLIF(ct.verified,'')),
  (SELECT COALESCE(NULLIF(s.name,''), NULLIF(s.notify,''), NULLIF(s.verified,'')) FROM contacts s WHERE s.jid=m.sender)
FROM messages_fts f JOIN messages m ON m.rowid = f.rowid
LEFT JOIN chats c ON c.jid = m.chat LEFT JOIN contacts ct ON ct.jid = m.chat
WHERE messages_fts MATCH ?1 AND m.kind <> 'deleted'
)sql";
  if (!chat.empty()) sql += " AND m.chat = ?3";
  if (beforeTs > 0) sql += " AND (m.ts < ?4 OR (m.ts = ?4 AND m.id < ?5))";
  sql += " ORDER BY m.ts DESC, m.id DESC LIMIT ?2";
  Stmt q(rd.db(), sql.c_str());
  q.bind(1, fts).bind(2, limit > 0 ? limit : 50);
  if (!chat.empty()) q.bind(3, chat);
  if (beforeTs > 0) q.bind(4, beforeTs).bind(5, beforeId);
  Json j;
  j.arr();
  while (q.step()) {
    const std::string jid = q.text(0), sender = q.text(4);
    j.obj().kv("chat", jid).kv("title", q.isNull(8) ? phoneOf(jid) : q.text(8)).kvb("group", isGroupJid(jid));
    j.kv("id", q.text(1)).kv("ts", q.num(2)).kvb("fromMe", q.num(3) != 0);
    if (!sender.empty()) {
      std::string name = q.text(9);
      if (name.empty()) name = q.text(7);
      if (name.empty()) name = phoneOf(sender);
      j.kv("sender", sender).kv("senderName", name);
    }
    j.kv("kind", q.text(5)).kv("text", q.text(6)).end();
  }
  j.end();
  return j.take();
}

std::string Store::chatMediaJson(const std::string& chat, const std::string& kind, int64_t beforeTs,
                                 const std::string& beforeId, int limit) {
  // Sup queries.cpp chatMedia: photos, videos, files, audio, links; photos
  // and videos together for the viewer's arrows.
  std::string where;
  if (kind == "photos") where = "m.kind = 'image'";
  else if (kind == "videos") where = "m.kind IN ('video', 'gif', 'ptv')";
  else if (kind == "files") where = "m.kind = 'document'";
  else if (kind == "audio") where = "m.kind IN ('audio', 'ptt')";
  else if (kind == "links")
    where = "m.kind = 'text' AND (m.text LIKE '%http://%' OR m.text LIKE '%https://%' OR m.text LIKE '%www.%')";
  else where = "m.kind IN ('image', 'video', 'gif')";
  Read rd(*this);
  std::string sql = messageSelect() + " WHERE m.chat=?1 AND " + where;
  // Same-second order as the chat's own (edgeSeq): an album in the order sent.
  if (beforeTs > 0) sql += " AND (m.ts < ?2 OR (m.ts = ?2 AND m.rowid < ?3))";
  sql += " ORDER BY m.ts DESC, m.rowid DESC LIMIT ?4";
  Stmt q(rd.db(), sql.c_str());
  q.bind(1, chat).bind(4, limit > 0 ? limit : 60);
  if (beforeTs > 0) q.bind(2, beforeTs).bind(3, edgeSeq(rd.db(), chat, beforeId, true));
  Json j;
  j.arr();
  while (q.step()) writeMessage(rd.db(), q, j);
  j.end();
  return j.take();
}

std::string Store::receiptsJson(const std::string& chat, const std::string& id) {
  if (version_ < 2) return "[]";  // no receipts before schema v2 (openProblem)
  Read rd(*this);
  Stmt q(rd.db(), "SELECT participant, status, ts FROM receipts WHERE chat=? AND id=? ORDER BY status DESC, ts");
  q.bind(1, chat).bind(2, id);
  Json j;
  j.arr();
  while (q.step()) {
    const std::string jid = q.text(0);
    j.obj().kv("jid", jid).kv("name", displayNameOn(rd.db(), jid)).kv("status", q.num(1)).kv("ts", q.num(2)).end();
  }
  j.end();
  return j.take();
}

// -------------------------------------------------------------- backfills

namespace {

int64_t kvNum(sqlite3* db, const char* key, int64_t fallback) {
  Stmt q(db, "SELECT v FROM kv WHERE k=?");
  q.bind(1, key);
  if (!q.step() || q.isNull(0)) return fallback;
  return std::atoll(q.text(0).c_str());
}

// A quote whose author an earlier core kept as "" (ours, and an author nobody
// named, alike): the reply's own contextInfo says which - it named someone,
// and the core blanked only us (Client::fixRow).
bool quotesNamedAuthor(const proto::WebMessageInfo& info) {
  if (!info.has_message()) return false;
  proto::Message storage;
  const proto::Message* c = unwrapContent(&info.message(), storage);
  if (!c) return false;
  const proto::ContextInfo* ci = contextInfoOf(*c);
  return ci && !ci->participant().empty();
}

}  // namespace

// Indexes over every message (or reaction) for the LID merges: built here
// rather than in the schema step (a scan of the whole table), one a chunk.
bool Store::backfillLidIndexes(std::vector<std::string>&) {
  static const struct {
    const char* name;
    const char* sql;
  } kIndexes[] = {
      {"messages_lid_sender",
       "CREATE INDEX IF NOT EXISTS messages_lid_sender ON messages(sender) WHERE sender LIKE '%@lid'"},
      {"messages_lid_quoted",
       "CREATE INDEX IF NOT EXISTS messages_lid_quoted ON messages(quoted_sender) WHERE quoted_sender LIKE '%@lid'"},
      {"reactions_lid", "CREATE INDEX IF NOT EXISTS reactions_lid ON reactions(sender) WHERE sender LIKE '%@lid'"},
      // actions (v6): the stickers of the chats for the sticker panel (stickersJson).
      {"messages_stickers", "CREATE INDEX IF NOT EXISTS messages_stickers ON messages(ts) WHERE kind='sticker'"},
  };
  for (const auto& ix : kIndexes) {
    {
      Read rd(*this);
      Stmt q(rd.db(), "SELECT 1 FROM sqlite_master WHERE type='index' AND name=?");
      q.bind(1, ix.name);
      if (q.step()) continue;
    }
    Batch tx(*this);
    exec(ix.sql);
    tx.commit();
    return true;
  }
  return false;
}

// The members of the groups fetched before schema v2.
bool Store::backfillGroupSizes(std::vector<std::string>&) {
  if (kvGet("store.groupsizes").empty()) return false;
  Batch tx(*this);
  exec("UPDATE groups_meta SET members = CASE WHEN json_valid(json)"
       " THEN COALESCE(json_array_length(json, '$.participants'), 0) ELSE 0 END WHERE members = 0;"
       "DELETE FROM kv WHERE k='store.groupsizes';");
  tx.commit();
  return false;
}

// Messages of other people's broadcast lists stored under the list before
// schema v4 go to the sender's chat; a list chat left empty goes, in the
// chunk that empties it (any other empty list chat with the last chunk), and
// is reported among `changed` (startBackfill sends a chat_delete for a chat
// that no longer exists). 2000 rowids a chunk.
bool Store::backfillBroadcasts(std::vector<std::string>& changed) {
  Batch tx(*this);
  const int64_t upto = kvNum(db_, "store.bcast.upto", 0);
  const int64_t cursor = kvNum(db_, "store.bcast.cursor", upto);
  if (cursor >= upto) {
    tx.commit();
    return false;
  }
  const int64_t to = std::min(upto, cursor + 2000);
  std::vector<std::tuple<std::string, std::string, std::string>> rows;  // list, id, sender
  {
    Stmt q(db_,
           "SELECT chat, id, sender FROM messages WHERE rowid > ?1 AND rowid <= ?2 AND chat LIKE '%@broadcast'"
           " AND chat <> 'status@broadcast' AND from_me = 0 AND COALESCE(sender, '') <> ''"
           " AND sender NOT LIKE '%@broadcast'");
    q.bind(1, cursor).bind(2, to);
    while (q.step()) rows.emplace_back(q.text(0), q.text(1), q.text(2));
  }
  std::set<std::string> touched;
  for (const auto& [list, id, sender] : rows) {
    {
      Stmt c(db_, "INSERT OR IGNORE INTO chats(jid,is_group) VALUES(?,0)");
      c.bind(1, sender).run();
    }
    Stmt mv(db_, "UPDATE OR IGNORE messages SET chat=?3 WHERE chat=?1 AND id=?2");
    mv.bind(1, list).bind(2, id).bind(3, sender).run();
    if (sqlite3_changes(db_) > 0) {
      for (const char* sql : {"UPDATE OR IGNORE reactions SET chat=?3 WHERE chat=?1 AND id=?2",
                              "UPDATE OR IGNORE receipts SET chat=?3 WHERE chat=?1 AND id=?2"}) {
        Stmt u(db_, sql);
        u.bind(1, list).bind(2, id).bind(3, sender).run();
      }
    }
    for (const char* sql : {"DELETE FROM messages WHERE chat=?1 AND id=?2", "DELETE FROM reactions WHERE chat=?1 AND id=?2",
                            "DELETE FROM receipts WHERE chat=?1 AND id=?2"}) {
      Stmt d(db_, sql);  // what is left: the sender's chat had it already
      d.bind(1, list).bind(2, id).run();
    }
    touched.insert(list);
    touched.insert(sender);
  }
  std::set<std::string> emptied;
  {
    // A list this chunk took the last message of, or (the last chunk) any
    // list chat with none.
    Stmt q(db_, "SELECT jid FROM chats WHERE jid LIKE '%@broadcast' AND jid <> 'status@broadcast' AND"
                " NOT EXISTS (SELECT 1 FROM messages m WHERE m.chat = chats.jid)");
    while (q.step()) {
      const std::string jid = q.text(0);
      if (to >= upto || touched.count(jid)) emptied.insert(jid);
    }
  }
  for (const std::string& jid : touched)
    if (!emptied.count(jid)) refreshLast(jid);
  for (const std::string& jid : emptied) {
    Stmt d(db_, "DELETE FROM chats WHERE jid=?");
    d.bind(1, jid).run();
  }
  Stmt k(db_, "UPDATE kv SET v=? WHERE k='store.bcast.cursor'");
  k.bind(1, std::to_string(to)).run();
  tx.commit();
  changed.insert(changed.end(), touched.begin(), touched.end());
  changed.insert(changed.end(), emptied.begin(), emptied.end());
  return to < upto;
}

// What WhatsApp kept inside messages stored before schema v5: whether a
// quote whose author was kept as "" is of our message (every message up to
// store.embed.upto), and the reactions and receipts kept inside the ones
// stored before cores wrote those as a message came (up to
// store.reparse.upto: the released core's; later ones had theirs written
// already, and a snapshot read again would bring back what was taken back
// since). Those are replayed by the client (ingest::storeEmbedded through
// embedded_): reactions only added where the message has none from that
// sender, receipts only raised. Without the client's handler that part
// waits, and with it the pass. Read and parsed outside the write lock, the
// LIDs the snapshots name learned there too (embeddedPrepare_), 200 rows a
// chunk.
bool Store::backfillEmbedded(std::vector<std::string>& changed) {
  struct Row {
    int64_t rowid = 0;
    std::string chat, id;
    bool quote = false;
    wa::Bytes proto;
  };
  EmbeddedFn fn;
  EmbeddedPrepareFn prepare;
  {
    std::lock_guard<std::recursive_mutex> lk(mtx_);
    fn = embedded_;
    prepare = embeddedPrepare_;
  }
  int64_t upto = 0, replayUpto = 0, cursor = 0, to = 0;
  std::vector<Row> rows;
  {
    Read rd(*this);
    upto = kvNum(rd.db(), "store.embed.upto", 0);
    cursor = kvNum(rd.db(), "store.embed.cursor", upto);
    if (cursor >= upto) return false;
    replayUpto = std::min(upto, kvNum(rd.db(), "store.reparse.upto", upto));
    if (cursor < replayUpto && !fn) {
      embeddedWaits_ = true;  // startBackfill's thread waits for setEmbeddedHandler
      return false;
    }
    to = std::min(upto, cursor + 200);
    Stmt q(rd.db(), "SELECT rowid, chat, id, COALESCE(quoted_id,'') <> '' AND COALESCE(quoted_sender,'') = '' AND"
                    " quoted_from_me IS NULL, proto FROM messages WHERE rowid > ?1 AND rowid <= ?2 AND"
                    " proto IS NOT NULL");
    q.bind(1, cursor).bind(2, to);
    while (q.step()) rows.push_back(Row{q.num(0), q.text(1), q.text(2), q.num(3) != 0, q.blob(4)});
  }
  struct Work {
    const Row* row;
    proto::WebMessageInfo info;
    std::optional<bool> ours;
    bool replay = false;
  };
  std::vector<Work> work;
  for (const Row& r : rows) {
    Work w{&r, {}, std::nullopt, false};
    if (!w.info.ParseFromArray(r.proto.data(), static_cast<int>(r.proto.size()))) continue;
    if (r.quote) w.ours = quotesNamedAuthor(w.info);
    w.replay = r.rowid <= replayUpto && (w.info.reactions_size() > 0 || w.info.userreceipt_size() > 0);
    if (w.ours || w.replay) work.push_back(std::move(w));
  }
  if (prepare) {
    std::vector<const proto::WebMessageInfo*> infos;
    for (const Work& w : work)
      if (w.replay) infos.push_back(&w.info);
    if (!infos.empty()) {
      try {
        prepare(infos);
      } catch (const std::exception& e) {
        wa::log::warn(std::string("store backfill: LIDs not looked up: ") + e.what());
      }
    }
  }
  Batch tx(*this);
  // Wiped meanwhile: the wipe puts both bounds to 0, so the cursor alone
  // would not tell when this chunk was the first.
  if (kvNum(db_, "store.embed.cursor", upto) != cursor || kvNum(db_, "store.embed.upto", 0) != upto) {
    tx.commit();
    return true;
  }
  std::set<std::string> touched;
  for (Work& w : work) {
    if (w.ours) {
      Stmt q(db_, "UPDATE messages SET quoted_from_me=?3 WHERE chat=?1 AND id=?2 AND quoted_from_me IS NULL");
      q.bind(1, w.row->chat).bind(2, w.row->id).bind(3, *w.ours).run();
    }
    if (!w.replay || !fn) continue;
    try {
      if (fn(w.row->chat, w.row->id, w.info)) touched.insert(w.row->chat);
    } catch (const StoreError&) {
      throw;  // the transaction may be gone: the chunk again later
    } catch (const std::exception& e) {
      wa::log::warn(std::string("store backfill: ") + w.row->id + ": " + e.what());
    }
  }
  Stmt k(db_, "UPDATE kv SET v=? WHERE k='store.embed.cursor'");
  k.bind(1, std::to_string(to)).run();
  tx.commit();
  changed.insert(changed.end(), touched.begin(), touched.end());
  return to < upto;
}

void Store::setEmbeddedHandler(EmbeddedFn fn, EmbeddedPrepareFn prepare) {
  const bool set = static_cast<bool>(fn);
  {
    std::lock_guard<std::recursive_mutex> lk(mtx_);
    embedded_ = std::move(fn);
    embeddedPrepare_ = std::move(prepare);
  }
  {
    std::lock_guard<std::mutex> lk(backfillMtx_);
    embeddedSet_ = set;
  }
  backfillCv_.notify_all();  // a backfill that waits for it goes on
}

// The full-text index of rows stored before schema v3: 2000 rowids a chunk
// (Sup roadmap Task 4.4), the triggers following the rest meanwhile.
bool Store::backfillIndex(std::vector<std::string>&) {
  Batch tx(*this);
  const int64_t upto = kvNum(db_, "store.fts.upto", 0);
  const int64_t cursor = kvNum(db_, "store.fts.cursor", upto);
  if (cursor >= upto) {
    tx.commit();
    return false;
  }
  const int64_t to = std::min(upto, cursor + 2000);
  Stmt st(db_, "INSERT INTO messages_fts(rowid, text) SELECT rowid, " WA_FOLD_YO("text")
               " FROM messages WHERE rowid > ?1 AND rowid <= ?2 AND text <> ''");
  st.bind(1, cursor).bind(2, to).run();
  Stmt k(db_, "UPDATE kv SET v=? WHERE k='store.fts.cursor'");
  k.bind(1, std::to_string(to)).run();
  tx.commit();
  return to < upto;
}

// Messages stored by earlier cores, read again from their WebMessageInfo
// (Sup schema.cpp toV5..toV7): album messages are dropped and album members
// get their album; templates, interactive messages and placeholders stored
// as unsupported get their content; group messages from history that have
// the group as their author get the participant (a LID mapped through the
// contacts' lid) and its push name. 500 rows a chunk.
bool Store::backfillMessages(std::vector<std::string>& changed) {
  Batch tx(*this);
  const int64_t upto = kvNum(db_, "store.reparse.upto", 0);
  const int64_t cursor = kvNum(db_, "store.reparse.cursor", upto);
  if (cursor >= upto) {
    tx.commit();
    return false;
  }
  const int64_t to = std::min(upto, cursor + 500);
  struct Row {
    std::string chat, id, kind, sender;
    bool fromMe = false;
    wa::Bytes proto;
  };
  std::vector<Row> rows;
  {
    Stmt q(db_, "SELECT chat, id, kind, COALESCE(sender,''), from_me, proto FROM messages WHERE rowid > ?1 AND"
                " rowid <= ?2 AND proto IS NOT NULL AND (kind IN ('unsupported', 'image', 'video', 'gif', 'ptv') OR"
                " (chat LIKE '%@g.us' AND from_me = 0 AND COALESCE(sender,'') IN ('', chat)))");
    q.bind(1, cursor).bind(2, to);
    while (q.step()) rows.push_back(Row{q.text(0), q.text(1), q.text(2), q.text(3), q.num(4) != 0, q.blob(5)});
  }
  std::set<std::string> touched;
  for (const Row& r : rows) {
    proto::WebMessageInfo info;
    if (!info.ParseFromArray(r.proto.data(), static_cast<int>(r.proto.size()))) continue;
    if (info.has_message() && isAlbumParent(info.message())) {
      for (const char* sql : {"DELETE FROM messages WHERE chat=? AND id=?", "DELETE FROM reactions WHERE chat=? AND id=?",
                              "DELETE FROM receipts WHERE chat=? AND id=?"}) {
        Stmt d(db_, sql);
        d.bind(1, r.chat).bind(2, r.id).run();
      }
      touched.insert(r.chat);
      continue;
    }
    if (info.has_message()) {
      const std::string album = albumOf(info.message());
      if (!album.empty()) {
        Stmt a(db_, "UPDATE messages SET album=?3 WHERE chat=?1 AND id=?2 AND album IS NULL");
        a.bind(1, r.chat).bind(2, r.id).bind(3, album).run();
      }
    }
    std::string sender = r.sender;
    if (isGroupJid(r.chat) && !r.fromMe && (sender.empty() || sender == r.chat)) {
      // Live messages carry the author in the key; history ones in
      // WebMessageInfo.participant.
      std::string who = !info.key().participant().empty() ? info.key().participant() : info.participant();
      if (!who.empty()) {
        who = wa::binary::jidNormalizedUser(who);
        if (wa::binary::isLidUser(who)) {
          Stmt c(db_, "SELECT jid FROM contacts WHERE lid=? LIMIT 1");
          c.bind(1, who);
          if (c.step()) who = c.text(0);
        }
        sender = who;
        Stmt s(db_, "UPDATE messages SET sender=?3, push_name=COALESCE(NULLIF(push_name,''), NULLIF(?4,'')) "
                    "WHERE chat=?1 AND id=?2");
        s.bind(1, r.chat).bind(2, r.id).bind(3, who).bind(4, info.pushname()).run();
        if (!info.pushname().empty()) {
          Stmt ins(db_, "INSERT OR IGNORE INTO contacts(jid) VALUES(?)");
          ins.bind(1, who).run();
          Stmt n(db_, "UPDATE contacts SET notify=?2 WHERE jid=?1 AND COALESCE(notify,'') = ''");
          n.bind(1, who).bind(2, info.pushname()).run();
        }
        Stmt l(db_, "UPDATE chats SET last_sender=?3 WHERE jid=?1 AND last_id=?2");
        l.bind(1, r.chat).bind(2, r.id).bind(3, who).run();
        touched.insert(r.chat);
      }
    }
    if (r.kind == kind::Unsupported) {
      const MessageRow n = makeRow(wa::WAMessage::fromProto(info), r.chat, sender);
      if (n.kind != kind::Unsupported) {
        Stmt u(db_, "UPDATE messages SET kind=?3, text=?4, mime=?5, width=?6, height=?7, seconds=?8, size=?9, "
                    "file_name=?10, animated=?11, lottie=?12, thumb=COALESCE(?13, thumb), waveform=COALESCE(?14, waveform), "
                    "extra=?15, mentions=?16, quoted_id=?17, quoted_sender=?18, quoted_text=?19, quoted_kind=?20, "
                    "album=COALESCE(?21, album) WHERE chat=?1 AND id=?2 AND kind='unsupported'");
        u.bind(1, r.chat).bind(2, r.id).bind(3, n.kind).bind(4, n.text).bind(5, n.mime);
        u.bind(6, static_cast<int64_t>(n.width)).bind(7, static_cast<int64_t>(n.height));
        u.bind(8, static_cast<int64_t>(n.seconds)).bind(9, static_cast<int64_t>(n.size)).bind(10, n.fileName);
        u.bind(11, n.animated).bind(12, n.lottie).bindBlob(13, n.thumb.data(), n.thumb.size());
        u.bindBlob(14, n.waveform.data(), n.waveform.size()).bind(15, n.extraJson).bind(16, n.mentionsJson);
        u.bind(17, n.quotedId).bind(18, n.quotedSender).bind(19, n.quotedText).bind(20, n.quotedKind);
        u.bindText(21, n.album).run();
        touched.insert(r.chat);
      }
    }
  }
  for (const std::string& chat : touched) refreshLast(chat);
  Stmt k(db_, "UPDATE kv SET v=? WHERE k='store.reparse.cursor'");
  k.bind(1, std::to_string(to)).run();
  tx.commit();
  changed.insert(changed.end(), touched.begin(), touched.end());
  return to < upto;
}

// The jobs in order: the LID indexes first (merges look up by them), the
// rows that move or change, then what only adds (receipts, the index).
bool Store::backfillChunk(std::vector<std::string>* changedChats) {
  using Job = bool (Store::*)(std::vector<std::string>&);
  static const Job kJobs[] = {&Store::backfillLidIndexes, &Store::backfillGroupSizes, &Store::backfillBroadcasts,
                              &Store::backfillMessages,   &Store::backfillEmbedded,   &Store::backfillIndex};
  // Behind its schema (openProblem) nothing is done: the jobs' tables and
  // markers come with the steps.
  if (version_ < kSchemaVersion) return false;
  embeddedWaits_ = false;  // said again by backfillEmbedded while it waits (not by a job skipped)
  std::vector<std::string> changed;
  bool more = false;
  for (int i = 0; i < static_cast<int>(std::size(kJobs)) && !more; ++i) {
    {
      std::lock_guard<std::recursive_mutex> lk(mtx_);
      if (skippedJobs_.count(i)) continue;
    }
    try {
      more = (this->*kJobs[i])(changed);
    } catch (const StoreError& e) {
      if (e.full()) throw;  // the whole backfill waits (the next start)
      // A damaged page in the rows this job reads: the others go on; this
      // one is tried again at the next start.
      wa::log::warn(std::string("store backfill: a job stopped: ") + e.what());
      std::lock_guard<std::recursive_mutex> lk(mtx_);
      skippedJobs_.insert(i);
    } catch (const std::exception& e) {
      wa::log::warn(std::string("store backfill: a job stopped: ") + e.what());
      std::lock_guard<std::recursive_mutex> lk(mtx_);
      skippedJobs_.insert(i);
    }
  }
  if (changedChats) changedChats->insert(changedChats->end(), changed.begin(), changed.end());
  return more;
}

void Store::startBackfill(
    std::function<void(const std::vector<std::string>& chatJson, const std::vector<std::string>& gone)> onChats) {
  stopBackfill();
  backfillChats_ = onChats;  // actions: recreate() starts it again on the new store
  {
    std::lock_guard<std::mutex> lk(backfillMtx_);
    backfillStop_ = false;
  }
  backfill_ = std::thread([this, onChats = std::move(onChats)] {
    try {
      for (;;) {
        {
          // Between chunks the app's own work goes first.
          std::unique_lock<std::mutex> lk(backfillMtx_);
          if (backfillCv_.wait_for(lk, std::chrono::milliseconds(30), [this] { return backfillStop_; })) return;
        }
        std::vector<std::string> chats;
        const bool more = backfillChunk(&chats);
        if (!chats.empty() && onChats) {
          std::sort(chats.begin(), chats.end());
          chats.erase(std::unique(chats.begin(), chats.end()), chats.end());
          std::vector<std::string> json, gone;
          for (const std::string& c : chats) {
            if (chatExists(c)) json.push_back(chatJson(c));
            else gone.push_back(c);  // a broadcast list's chat left empty
          }
          onChats(json, gone);
        }
        if (!more) {
          // Done - unless the replay of old messages' reactions and receipts
          // waits for the client's handler: until it comes (or the store
          // stops), then on with it.
          std::unique_lock<std::mutex> lk(backfillMtx_);
          if (!embeddedWaits_) return;
          backfillCv_.wait(lk, [this] { return backfillStop_ || embeddedSet_; });
          if (backfillStop_) return;
        }
      }
    } catch (const std::exception& e) {
      // A full disk: tried again at the next start.
      wa::log::warn(std::string("store backfill stopped: ") + e.what());
    }
  });
}

void Store::stopBackfill() {
  {
    std::lock_guard<std::mutex> lk(backfillMtx_);
    backfillStop_ = true;
  }
  backfillCv_.notify_all();
  if (backfill_.joinable()) backfill_.join();
}

// ======================================================== actions (v6)

// v6: the outbox (our messages until they went out), the read receipts owed
// (chats whose receipts did not go out yet), the phone's favorite stickers.
// New tables only (O(1)); the index of the chats' stickers over existing
// messages is the backfill's (backfillLidIndexes), over an empty table it is
// made now.
void Store::toV6() {
  exec(R"sql(
CREATE TABLE IF NOT EXISTS outbox(
  chat TEXT NOT NULL, id TEXT NOT NULL, kind TEXT NOT NULL, request TEXT NOT NULL,
  ts INTEGER NOT NULL DEFAULT 0, state INTEGER NOT NULL DEFAULT 0, error TEXT,
  PRIMARY KEY(chat, id)) WITHOUT ROWID;
CREATE INDEX IF NOT EXISTS outbox_queued ON outbox(state, ts);
CREATE TABLE IF NOT EXISTS read_owed(chat TEXT PRIMARY KEY, app_state INTEGER NOT NULL DEFAULT 0) WITHOUT ROWID;
CREATE TABLE IF NOT EXISTS stickers(
  key TEXT PRIMARY KEY, direct_path TEXT, url TEXT, media_key BLOB, mime TEXT,
  width INTEGER NOT NULL DEFAULT 0, height INTEGER NOT NULL DEFAULT 0, size INTEGER NOT NULL DEFAULT 0,
  lottie INTEGER NOT NULL DEFAULT 0, animated INTEGER NOT NULL DEFAULT 0, ts INTEGER NOT NULL DEFAULT 0,
  state INTEGER NOT NULL DEFAULT 0, path TEXT) WITHOUT ROWID;
)sql");
  Stmt q(db_, "SELECT 1 FROM messages LIMIT 1");
  if (!q.step()) exec("CREATE INDEX IF NOT EXISTS messages_stickers ON messages(ts) WHERE kind='sticker'");
}

// ---------------------------------------------------------------- outbox

void Store::putPending(const MessageRow& row, const std::string& mediaPath, const OutboxRow& out) {
  Batch tx(*this);
  {
    Stmt q(db_, "SELECT 1 FROM messages WHERE chat=? AND id=?");
    q.bind(1, row.chat).bind(2, row.id);
    if (q.step()) throw StoreError(SQLITE_CONSTRAINT, "the message " + row.id + " is stored already");
  }
  putMessage(row, false);
  if (!mediaPath.empty()) {
    Stmt m(db_, "UPDATE messages SET media_path=? WHERE chat=? AND id=?");
    m.bind(1, mediaPath).bind(2, row.chat).bind(3, row.id).run();
  }
  Stmt o(db_, "INSERT OR REPLACE INTO outbox(chat,id,kind,request,ts,state,error) VALUES(?,?,?,?,?,?,?)");
  o.bind(1, out.chat).bind(2, out.id).bind(3, out.kind).bind(4, out.request).bind(5, out.ts).bind(6, out.state);
  o.bindText(7, out.error).run();
  tx.commit();
}

namespace {

Store::OutboxRow outboxFrom(Stmt& q) {
  Store::OutboxRow r;
  r.chat = q.text(0);
  r.id = q.text(1);
  r.kind = q.text(2);
  r.request = q.text(3);
  r.ts = q.num(4);
  r.state = static_cast<int>(q.num(5));
  r.error = q.text(6);
  return r;
}

}  // namespace

std::optional<Store::OutboxRow> Store::outboxRow(const std::string& chat, const std::string& id) {
  if (!hasActionTables()) return std::nullopt;
  Read rd(*this);
  Stmt q(rd.db(), "SELECT chat, id, kind, request, ts, state, error FROM outbox WHERE chat=? AND id=?");
  q.bind(1, chat).bind(2, id);
  if (!q.step()) return std::nullopt;
  return outboxFrom(q);
}

std::vector<Store::OutboxRow> Store::outboxQueued(bool media, int limit) {
  std::vector<OutboxRow> out;
  if (!hasActionTables()) return out;
  Read rd(*this);
  // Oldest first and, within one second, in the order they were queued -
  // the rowid of their pending row (the outbox itself has none): files
  // picked together go out in the order picked, quick texts in the order
  // typed. The random id would shuffle them.
  Stmt q(rd.db(), media ? "SELECT o.chat, o.id, o.kind, o.request, o.ts, o.state, o.error FROM outbox o"
                          " LEFT JOIN messages m ON m.chat = o.chat AND m.id = o.id"
                          " WHERE o.state=0 AND o.kind<>'text' ORDER BY o.ts, m.rowid, o.id LIMIT ?"
                        : "SELECT o.chat, o.id, o.kind, o.request, o.ts, o.state, o.error FROM outbox o"
                          " LEFT JOIN messages m ON m.chat = o.chat AND m.id = o.id"
                          " WHERE o.state=0 AND o.kind='text' ORDER BY o.ts, m.rowid, o.id LIMIT ?");
  q.bind(1, limit > 0 ? limit : 50);
  while (q.step()) out.push_back(outboxFrom(q));
  return out;
}

void Store::setOutboxState(const std::string& chat, const std::string& id, int state, const std::string& error) {
  Batch tx(*this);
  Stmt st(db_, "UPDATE outbox SET state=?3, error=?4 WHERE chat=?1 AND id=?2");
  st.bind(1, chat).bind(2, id).bind(3, state).bindText(4, error).run();
  tx.commit();
}

bool Store::reviseOutbox(const std::string& chat, const std::string& id, const std::string& request) {
  Batch tx(*this);
  Stmt st(db_, "UPDATE outbox SET request=?3 WHERE chat=?1 AND id=?2 AND state<>?4");
  st.bind(1, chat).bind(2, id).bind(3, request).bind(4, static_cast<int>(OutboxSent)).run();
  const bool changed = sqlite3_changes(db_) > 0;
  tx.commit();
  return changed;
}

void Store::removeOutbox(const std::string& chat, const std::string& id) {
  Batch tx(*this);
  Stmt st(db_, "DELETE FROM outbox WHERE chat=? AND id=?");
  st.bind(1, chat).bind(2, id).run();
  tx.commit();
}

void Store::pruneOutbox(int64_t nowSeconds) {
  Batch tx(*this);
  Stmt gone(db_, "DELETE FROM outbox WHERE NOT EXISTS"
                 " (SELECT 1 FROM messages m WHERE m.chat=outbox.chat AND m.id=outbox.id)");
  gone.run();
  // Sent and taken by the server (or a week old): nothing to send again. A
  // sent one the server then refused (status 0) stays for a resend.
  Stmt sent(db_, "DELETE FROM outbox WHERE state=1 AND (ts < ?1 OR EXISTS"
                 " (SELECT 1 FROM messages m WHERE m.chat=outbox.chat AND m.id=outbox.id AND m.status >= 2))");
  sent.bind(1, nowSeconds - 7 * 86400).run();
  tx.commit();
}

bool Store::retryOwn(const std::string& chat, const std::string& id) {
  Batch tx(*this);
  Stmt st(db_, "UPDATE messages SET status=1, send_error=NULL WHERE chat=? AND id=? AND from_me=1 AND status=0");
  st.bind(1, chat).bind(2, id).run();
  const bool changed = sqlite3_changes(db_) > 0;
  if (changed) {
    Stmt c(db_, "UPDATE chats SET last_status=1 WHERE jid=? AND last_id=?");
    c.bind(1, chat).bind(2, id).run();
  }
  tx.commit();
  return changed;
}

// ------------------------------------------------------- receipts owed

bool Store::clearUnread(const std::string& chat) {
  Batch tx(*this);
  int64_t count = 0;
  {
    Stmt c(db_, "SELECT unread FROM chats WHERE jid=?");
    c.bind(1, chat);
    if (c.step()) count = c.num(0);
  }
  int64_t flagged = 0;
  {
    Stmt f(db_, "SELECT COUNT(*) FROM messages WHERE chat=? AND unread IN (1, 2) AND from_me=0");
    f.bind(1, chat);
    if (f.step()) flagged = f.num(0);
  }
  Stmt mark(db_, "UPDATE messages SET unread=2 WHERE chat=? AND unread=1 AND from_me=0");
  mark.bind(1, chat).run();
  const int marked = sqlite3_changes(db_);
  int extra = 0;
  if (count > flagged) {
    // A count from history (or the phone) above the messages marked: the
    // newest incoming messages are the unread ones (Sup sends receipts for
    // every incoming message newer than the chat's read mark).
    Stmt more(db_, "UPDATE messages SET unread=2 WHERE rowid IN (SELECT rowid FROM messages WHERE chat=?1 AND"
                   " from_me=0 AND unread=0 AND kind NOT IN ('system', 'deleted') ORDER BY ts DESC, id DESC LIMIT ?2)");
    more.bind(1, chat).bind(2, std::min<int64_t>(count - flagged, 200)).run();
    extra = sqlite3_changes(db_);
  }
  // "Marked unread" (-1) is the phone's own mark: only the app-state read
  // takes it back. So is a count with no message here to send receipts for.
  const bool appState = count < 0 || (count > 0 && flagged + extra == 0);
  if (flagged + extra > 0 || appState) {
    Stmt o(db_, "INSERT INTO read_owed(chat, app_state) VALUES(?1, ?2) ON CONFLICT(chat) DO UPDATE SET"
                " app_state=MAX(app_state, excluded.app_state)");
    o.bind(1, chat).bind(2, appState).run();
  }
  Stmt z(db_, "UPDATE chats SET unread=0 WHERE jid=? AND unread<>0");
  z.bind(1, chat).run();
  tx.commit();
  return count != 0 || marked > 0 || extra > 0;
}

std::vector<Store::Owed> Store::owedReceipts(const std::string& chat, int limit) {
  std::vector<Owed> out;
  Read rd(*this);
  Stmt q(rd.db(), "SELECT id, sender, ts, proto FROM messages WHERE chat=? AND unread=2 AND from_me=0"
                  " ORDER BY ts DESC, id DESC LIMIT ?");
  q.bind(1, chat).bind(2, limit > 0 ? limit : 200);
  while (q.step()) {
    Owed o;
    o.id = q.text(0);
    o.sender = q.text(1);
    o.ts = q.num(2);
    if (!q.isNull(3)) {
      const wa::Bytes b = q.blob(3);
      o.proto = std::string(b.begin(), b.end());
    }
    out.push_back(std::move(o));
  }
  return out;
}

void Store::receiptsSent(const std::string& chat, const std::vector<std::string>& ids) {
  Batch tx(*this);
  {
    Stmt st(db_, "UPDATE messages SET unread=0 WHERE chat=? AND id=? AND unread=2");
    for (const std::string& id : ids) {
      st.reset();
      st.bind(1, chat).bind(2, id).run();
    }
  }
  Stmt left(db_, "SELECT 1 FROM messages WHERE chat=? AND unread=2 LIMIT 1");
  left.bind(1, chat);
  if (!left.step()) {
    Stmt d(db_, "DELETE FROM read_owed WHERE chat=? AND app_state=0");
    d.bind(1, chat).run();
  }
  tx.commit();
}

std::vector<Store::OwedChat> Store::owedChats() {
  std::vector<OwedChat> out;
  if (!hasActionTables()) return out;
  Read rd(*this);
  Stmt q(rd.db(), "SELECT chat, app_state FROM read_owed");
  while (q.step()) out.push_back(OwedChat{q.text(0), q.num(1) != 0});
  return out;
}

void Store::appStateReadSent(const std::string& chat) {
  Batch tx(*this);
  Stmt left(db_, "SELECT 1 FROM messages WHERE chat=? AND unread=2 LIMIT 1");
  left.bind(1, chat);
  if (left.step()) {
    Stmt u(db_, "UPDATE read_owed SET app_state=0 WHERE chat=?");
    u.bind(1, chat).run();
  } else {
    Stmt d(db_, "DELETE FROM read_owed WHERE chat=?");
    d.bind(1, chat).run();
  }
  tx.commit();
}

// -------------------------------------------------------------- stickers

void Store::putSticker(const StickerRow& s) {
  Batch tx(*this);
  Stmt st(db_, R"sql(
INSERT INTO stickers(key,direct_path,url,media_key,mime,width,height,size,lottie,animated,ts,state)
VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,0)
ON CONFLICT(key) DO UPDATE SET
  state=CASE WHEN media_key IS excluded.media_key THEN state ELSE 0 END,
  direct_path=excluded.direct_path, url=excluded.url, media_key=excluded.media_key, mime=excluded.mime,
  width=excluded.width, height=excluded.height, size=excluded.size, lottie=excluded.lottie,
  animated=excluded.animated, ts=excluded.ts
)sql");
  st.bind(1, s.key).bindText(2, s.directPath).bindText(3, s.url).bindBlob(4, s.mediaKey.data(), s.mediaKey.size());
  st.bindText(5, s.mime).bind(6, static_cast<int64_t>(s.width)).bind(7, static_cast<int64_t>(s.height));
  st.bind(8, static_cast<int64_t>(s.size)).bind(9, s.lottie).bind(10, s.animated).bind(11, s.ts).run();
  tx.commit();
}

std::string Store::removeSticker(const std::string& key) {
  Batch tx(*this);
  std::string path;
  {
    Stmt q(db_, "SELECT path FROM stickers WHERE key=?");
    q.bind(1, key);
    if (q.step()) path = q.text(0);
  }
  Stmt d(db_, "DELETE FROM stickers WHERE key=?");
  d.bind(1, key).run();
  tx.commit();
  return path;
}

std::vector<Store::StickerRow> Store::stickersToFetch(bool withFailed) {
  std::vector<StickerRow> out;
  if (!hasActionTables()) return out;
  Read rd(*this);
  Stmt q(rd.db(), "SELECT key, COALESCE(direct_path,''), COALESCE(url,''), media_key, COALESCE(mime,''), width,"
                  " height, size, animated, ts FROM stickers WHERE (state=0 OR (?1 AND state>=?2 AND state<?3)) AND"
                  " lottie=0 AND media_key IS NOT NULL ORDER BY ts DESC");
  q.bind(1, withFailed).bind(2, static_cast<int>(StickerFailed)).bind(3, static_cast<int>(StickerFailed) + kStickerTries);
  while (q.step()) {
    StickerRow s;
    s.key = q.text(0);
    s.directPath = q.text(1);
    s.url = q.text(2);
    s.mediaKey = q.blob(3);
    s.mime = q.text(4);
    s.width = static_cast<uint32_t>(q.num(5));
    s.height = static_cast<uint32_t>(q.num(6));
    s.size = static_cast<uint64_t>(q.num(7));
    s.animated = q.num(8) != 0;
    s.ts = q.num(9);
    out.push_back(std::move(s));
  }
  return out;
}

void Store::setStickerFile(const std::string& key, int state, const std::string& path, int animated) {
  Batch tx(*this);
  // A failed fetch keeps a file an earlier one left (a new media key), and
  // counts (2, 3, ...: stickersToFetch).
  Stmt st(db_, "UPDATE stickers SET state=CASE WHEN ?2 <> ?5 THEN ?2 WHEN state >= ?5 AND state < ?6 THEN state + 1"
               " ELSE ?5 END, path=CASE WHEN ?3 = '' THEN path ELSE ?3 END,"
               " animated=CASE WHEN ?4 < 0 THEN animated ELSE ?4 END WHERE key=?1");
  st.bind(1, key).bind(2, state).bind(3, path).bind(4, animated).bind(5, static_cast<int>(StickerFailed));
  st.bind(6, static_cast<int>(StickerGone)).run();
  tx.commit();
}

std::string Store::stickersJson(int limit) {
  if (limit <= 0) limit = 60;
  auto usable = [](const std::string& p) {
    if (p.empty()) return false;
    const std::filesystem::path f = pathFromUtf8(p);
    std::error_code ec;
    return !hasParentRef(f) && std::filesystem::is_regular_file(f, ec);
  };
  Json j;
  j.arr();
  int n = 0;
  std::set<std::tuple<int64_t, int64_t, int64_t>> seen;  // size, width, height
  Read rd(*this);
  if (hasActionTables()) {
    Stmt f(rd.db(), "SELECT key, path, width, height, animated, size FROM stickers WHERE path IS NOT NULL AND"
                    " lottie=0 ORDER BY ts DESC");
    while (n < limit && f.step()) {
      const std::string path = f.text(1);
      if (!usable(path)) continue;
      seen.emplace(f.num(5), f.num(2), f.num(3));
      j.obj().kv("path", path).kv("width", f.num(2)).kv("height", f.num(3)).optb("animated", f.num(4) != 0);
      j.kvb("favorite", true).kv("key", f.text(0)).end();
      ++n;
    }
  }
  // One per file (same size, width and height), newest first; Lottie ones
  // (.was archives) cannot be sent as a sticker of ours.
  Stmt r(rd.db(), "SELECT chat, id, media_path, COALESCE(width,0), COALESCE(height,0), animated, COALESCE(size,0)"
                  " FROM messages WHERE kind='sticker' AND lottie=0 AND media_path IS NOT NULL ORDER BY ts DESC");
  while (n < limit && r.step()) {
    const std::string path = r.text(2);
    if (!seen.emplace(r.num(6), r.num(3), r.num(4)).second || !usable(path)) continue;
    j.obj().kv("path", path).kv("width", r.num(3)).kv("height", r.num(4)).optb("animated", r.num(5) != 0);
    j.kv("chat", r.text(0)).kv("id", r.text(1)).end();
    ++n;
  }
  j.end();
  return j.take();
}

// ------------------------------------------------------- groups in common

std::string Store::commonGroupsJson(const std::string& jid) {
  Read rd(*this);
  std::string lid;
  if (wa::binary::isLidUser(jid)) {
    lid = jid;
  } else {
    Stmt l(rd.db(), "SELECT COALESCE(lid,'') FROM contacts WHERE jid=?");
    l.bind(1, jid);
    if (l.step()) lid = l.text(0);
  }
  // Members are kept as the group fetch named them (Client::groupToJson): a
  // phone number when known, else the LID - looked for both ways.
  Stmt q(rd.db(), R"sql(
SELECT g.jid, COALESCE(NULLIF(c.name,''), NULLIF(g.subject,''), g.jid) FROM groups_meta g
LEFT JOIN chats c ON c.jid = g.jid
WHERE json_valid(g.json) AND EXISTS (SELECT 1 FROM json_each(g.json, '$.participants') p
  WHERE json_extract(p.value, '$.jid') IN (?1, ?2))
ORDER BY COALESCE(c.last_ts, 0) DESC, g.jid
)sql");
  q.bind(1, jid).bind(2, lid.empty() ? jid : lid);
  Json j;
  j.arr();
  while (q.step()) j.obj().kv("jid", q.text(0)).kv("title", q.text(1)).end();
  j.end();
  return j.take();
}

// --------------------------------------------------------------- recreate

void Store::recreate() {
  stopBackfill();
  {
    std::lock_guard<std::recursive_mutex> lk(mtx_);
    // Readers of the read-only connection wait too, through the whole swap:
    // none may find it closed.
    std::lock_guard<std::mutex> rl(rmtx_);
    if (depth_ != 0) throw StoreError(SQLITE_MISUSE, "store: recreate() inside a transaction");
    close();
    // Owed until the new file is open: a wipe meanwhile tries this again.
    replaceOwed_ = true;
    const std::string stamp = std::to_string(nowSeconds());
    bool cleared = true;
    for (const char* suffix : {"", "-wal", "-shm", "-journal"}) {
      std::filesystem::path f = file_;
      f += suffix;
      std::error_code ec;
      if (!std::filesystem::exists(f, ec)) continue;
      std::filesystem::remove(f, ec);
      if (!ec) continue;
      // Not removed (held open elsewhere?): out of the way at least, under the
      // name the wipe paths remove.
      std::filesystem::path aside = file_;
      aside += std::string(".corrupt-") + stamp + suffix;
      std::filesystem::rename(f, aside, ec);
      // Still there: the old data (or, for its WAL or journal, pages SQLite
      // would play into the new file). The shared-memory index alone is
      // rebuilt by SQLite, not read as data.
      if (std::strcmp(suffix, "-shm") != 0 && std::filesystem::exists(f, ec)) cleared = false;
    }
    skippedJobs_.clear();
    version_ = 0;
    problem_ = 0;
    try {
      // The old file is never opened again as the new store: it holds the
      // account that goes, and the wipe would report it gone.
      if (!cleared) throw StoreError(SQLITE_CANTOPEN, "store.db could not be removed nor moved aside");
      try {
        open(file_, true, false);
      } catch (const StoreError& e) {
        if (e.corrupt()) throw;
        close();
        open(file_, false, false);
      }
    } catch (const std::exception& e) {
      // No new file: an empty store in memory for this session, so that
      // nothing uses a closed connection (nor sees the old data); the next
      // wipe() - the owed wipe, again - and the next start try the file.
      close();
      wa::log::warn(std::string("store.db could not be made again: ") + e.what() + "; in memory for now");
      open(":memory:", false, false);
      throw;
    }
    replaceOwed_ = false;
    wa::log::warn("store.db replaced by a new, empty one");
  }
  repairLastMessages();
  if (backfillChats_) startBackfill(backfillChats_);
}

}  // namespace wacore
