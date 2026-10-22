#include "Data/queries.h"

#include <algorithm>

#include <sqlite3.h>

namespace sup { namespace data {

namespace {

struct Failure
{
    std::string what;
};

void check(sqlite3 *db, int rc)
{
    if (rc != SQLITE_OK && rc != SQLITE_ROW && rc != SQLITE_DONE)
    {
        Failure f;
        f.what = sqlite3_errmsg(db);
        throw f;
    }
}

// One prepared statement, finalized on every path out.
class Stmt
{
public:
    Stmt(sqlite3 *db, const std::string &sql) : _db(db), _s(nullptr)
    {
        check(db, sqlite3_prepare_v2(db, sql.c_str(), static_cast<int>(sql.size()), &_s, nullptr));
    }
    ~Stmt() { sqlite3_finalize(_s); }

    void bind(int i, int64_t v) { check(_db, sqlite3_bind_int64(_s, i, v)); }
    bool step()
    {
        const int rc = sqlite3_step(_s);
        check(_db, rc);
        return rc == SQLITE_ROW;
    }
    int64_t i64(int col) const { return sqlite3_column_int64(_s, col); }
    bool isNull(int col) const { return sqlite3_column_type(_s, col) == SQLITE_NULL; }
    std::string text(int col) const
    {
        const unsigned char *t = sqlite3_column_text(_s, col);
        return t ? std::string(reinterpret_cast<const char *>(t), sqlite3_column_bytes(_s, col)) : std::string();
    }

private:
    Stmt(const Stmt &);
    Stmt &operator=(const Stmt &);

    sqlite3 *_db;
    sqlite3_stmt *_s;
};

void exec(sqlite3 *db, const char *sql)
{
    check(db, sqlite3_exec(db, sql, nullptr, nullptr, nullptr));
}

// Sup's Snapshot: BEGIN ... COMMIT around a read, meta read first.
class Snapshot
{
public:
    explicit Snapshot(sqlite3 *db) : seq(0), epoch(0), _db(db)
    {
        exec(db, "BEGIN");
        try
        {
            Stmt s(db, "SELECT (SELECT value FROM meta WHERE key = 'seq'), (SELECT value FROM meta WHERE key = 'epoch')");
            if (s.step())
            {
                seq = s.i64(0);
                epoch = s.i64(1);
            }
        }
        catch (...)
        {
            end();  // no destructor for a constructor that throws
            throw;
        }
    }
    ~Snapshot() { end(); }

    int64_t seq;
    int64_t epoch;

private:
    Snapshot(const Snapshot &);
    Snapshot &operator=(const Snapshot &);

    void end() { sqlite3_exec(_db, "COMMIT", nullptr, nullptr, nullptr); }  // ends a read: nothing to undo

    sqlite3 *_db;
};

} // namespace

sqlite3 *openReadOnly(const std::string &utf8Path, std::string *error)
{
    sqlite3 *db = nullptr;
    int rc = sqlite3_open_v2(utf8Path.c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOMUTEX, nullptr);
    if (rc == SQLITE_OK)
        rc = sqlite3_exec(db, "PRAGMA query_only=ON; PRAGMA cache_size=-2048; PRAGMA busy_timeout=2000;",
                          nullptr, nullptr, nullptr);
    if (rc != SQLITE_OK)
    {
        *error = db ? sqlite3_errmsg(db) : sqlite3_errstr(rc);
        sqlite3_close(db);
        return nullptr;
    }
    return db;
}

bool readChats(sqlite3 *db, int64_t sinceSeq, const std::vector<int64_t> &hints, ChatsResult *out, std::string *error)
{
    try
    {
        Snapshot snap(db);
        ChatsResult r;
        r.seq = snap.seq;
        r.epoch = snap.epoch;
        r.full = sinceSeq < 0;

        // Sup's chats() and its columns, plus the last message's author and
        // duration for WhatsApp's preview (Data/preview). SupRT: an empty name
        // counts as none (NULLIF): a row titled "" would show nothing at all.
        std::string sql =
            "SELECT c.id, c.jid, c.kind, COALESCE(NULLIF(ct.name, ''), NULLIF(c.name, ''), NULLIF(ct.notify, ''), ''),"
            " COALESCE(c.last_ts, 0), c.unread, c.pinned, c.archived, COALESCE(c.muted_until, 0),"
            " m.id, m.type, m.text, m.from_me, m.status, m.flags, COALESCE(md.duration, 0),"
            " COALESCE(NULLIF(s.name, ''), NULLIF(s.notify, ''), ''), s.jid,"
            " COALESCE(ct.avatar_path, ''), ct.avatar_id IS NOT NULL"
            " FROM chats c LEFT JOIN contacts ct ON ct.jid = c.jid LEFT JOIN messages m ON m.id = c.last_msg"
            " LEFT JOIN contacts s ON s.id = m.sender LEFT JOIN media md ON md.msg = m.id";
        if (!r.full)
        {
            sql += " WHERE c.seq > ?1";
            if (!hints.empty())
            {
                sql += " OR c.id IN (";
                for (size_t i = 0; i < hints.size(); ++i)
                    sql += (i ? "," : "") + std::to_string(hints[i]);  // integers: safe inline (Sup)
                sql += ")";
            }
        }
        Stmt s(db, sql);
        if (!r.full)
            s.bind(1, sinceSeq);

        std::vector<int64_t> seen;
        while (s.step())
        {
            ChatRow c;
            c.id = s.i64(0);
            c.jid = s.text(1);
            c.kind = static_cast<ChatKind>(s.i64(2));
            c.title = s.text(3);
            if (c.title.empty())
                c.title = phoneTitle(c.jid);
            c.lastTs = s.i64(4);
            c.unread = static_cast<int>(s.i64(5));
            c.pinned = s.i64(6) != 0;
            c.archived = s.i64(7) != 0;
            c.mutedUntil = s.i64(8);
            c.hasLast = !s.isNull(9);
            if (c.hasLast)
            {
                c.lastType = static_cast<MsgType>(s.i64(10));
                c.lastText = s.text(11);
                c.lastFromMe = s.i64(12) != 0;
                c.lastStatus = static_cast<MsgStatus>(s.i64(13));
                c.lastFlags = static_cast<int>(s.i64(14));
                c.lastDuration = static_cast<int>(s.i64(15));
                if (c.kind == ChatKind::Group && !c.lastFromMe && !s.isNull(17))
                {
                    c.lastSender = s.text(16);
                    if (c.lastSender.empty())
                        c.lastSender = phoneTitle(s.text(17));
                }
            }
            c.avatarPath = s.text(18);
            c.avatarKnown = s.i64(19) != 0;
            seen.push_back(c.id);
            r.rows.push_back(c);
        }
        if (!r.full)
        {
            for (size_t i = 0; i < hints.size(); ++i)
            {
                if (std::find(seen.begin(), seen.end(), hints[i]) == seen.end())
                    r.gone.push_back(hints[i]);
            }
        }
        *out = r;
        return true;
    }
    catch (const Failure &f)
    {
        *error = f.what;
        return false;
    }
}

bool readContacts(sqlite3 *db, int64_t knownEpoch, int64_t knownSeq, ContactsResult *out, std::string *error)
{
    try
    {
        Snapshot snap(db);
        ContactsResult r;
        r.epoch = snap.epoch;
        Stmt m(db, "SELECT COALESCE(MAX(seq), 0) FROM contacts");
        r.seq = m.step() ? m.i64(0) : 0;
        r.changed = r.epoch != knownEpoch || r.seq != knownSeq;
        if (r.changed)
        {
            Stmt s(db, "SELECT id, jid, name FROM contacts WHERE jid LIKE '%@s.whatsapp.net' AND name <> ''"
                       " ORDER BY name COLLATE NOCASE, id");
            while (s.step())
            {
                ContactRow c;
                c.id = s.i64(0);
                c.jid = s.text(1);
                c.name = s.text(2);
                r.rows.push_back(c);
            }
        }
        out->rows.swap(r.rows);
        out->epoch = r.epoch;
        out->seq = r.seq;
        out->changed = r.changed;
        return true;
    }
    catch (const Failure &f)
    {
        *error = f.what;
        return false;
    }
}

}} // namespace sup::data
