#include "Data/queries.h"

#include "Data/phonematch.h"

#include <algorithm>
#include <limits>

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
    void bind(int i, const std::string &v)
    {
        check(_db, sqlite3_bind_text(_s, i, v.data(), static_cast<int>(v.size()), SQLITE_TRANSIENT));
    }
    bool step()
    {
        const int rc = sqlite3_step(_s);
        check(_db, rc);
        return rc == SQLITE_ROW;
    }
    // Ready to run again with new bindings.
    void reset() { sqlite3_reset(_s); sqlite3_clear_bindings(_s); }
    int64_t i64(int col) const { return sqlite3_column_int64(_s, col); }
    bool isNull(int col) const { return sqlite3_column_type(_s, col) == SQLITE_NULL; }
    std::string text(int col) const
    {
        const unsigned char *t = sqlite3_column_text(_s, col);
        return t ? std::string(reinterpret_cast<const char *>(t), sqlite3_column_bytes(_s, col)) : std::string();
    }
    std::string blob(int col) const
    {
        const void *b = sqlite3_column_blob(_s, col);
        return b ? std::string(static_cast<const char *>(b), sqlite3_column_bytes(_s, col)) : std::string();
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

// Sup's kMsgColumns (sup/src/client/queries.cpp), on the same joins; SupRT
// adds media.mime (a document's type) and makes no texts here.
const char *const kMsgColumns =
    "SELECT m.id, m.text, m.ts, m.from_me, m.status, m.type, m.flags,"
    " COALESCE(NULLIF(ct.name, ''), NULLIF(ct.notify, ''), ''), ct.jid,"
    " COALESCE(md.state, 0), COALESCE(md.path, ''), COALESCE(md.width, 0), COALESCE(md.height, 0),"
    " COALESCE(md.duration, 0), COALESCE(md.size, 0), md.msg IS NOT NULL, COALESCE(md.mime, ''),"
    // 17: reactions, grouped, most used first; 18/19: members who read it / members (groups)
    " (SELECT group_concat(e, '  ') FROM (SELECT CASE WHEN count(*) > 1 THEN emoji || ' ' || count(*) ELSE emoji END e"
    "  FROM reactions WHERE msg = m.id GROUP BY emoji ORDER BY count(*) DESC, emoji)),"
    " (SELECT count(*) FROM receipts WHERE msg = m.id AND status >= 4),"
    " (SELECT count(*) FROM members WHERE chat = m.chat),"
    " md.waveform,"  // 20
    // 21..26: the quote of a reply - the quoted message when stored, else what the reply carried
    " m.quoted_wa_id IS NOT NULL, COALESCE(q.id, 0), COALESCE(q.from_me, 0), COALESCE(m.quoted_text, q.text, ''),"
    " COALESCE(NULLIF(qc.name, ''), NULLIF(qc.notify, ''), NULLIF(qs.name, ''), NULLIF(qs.notify, ''), ''),"
    " COALESCE(qc.jid, m.quoted_sender, ''),"
    " COALESCE(ct.avatar_path, ''), ct.avatar_id IS NOT NULL,"  // 27, 28: the author's picture (SupRT)
    " COALESCE(m.album, '')"  // 29: a photo's album (modern Metro M3: the mosaic)
    " FROM messages m LEFT JOIN contacts ct ON ct.id = m.sender LEFT JOIN media md ON md.msg = m.id"
    " LEFT JOIN messages q ON q.chat = m.chat AND q.wa_id = m.quoted_wa_id LEFT JOIN contacts qc ON qc.id = q.sender"
    " LEFT JOIN contacts qs ON qs.jid = m.quoted_sender ";

// SupRT: a chat's calls as rows among its messages (id -calls.id), those with
// fromTs <= ts < toTs written after sinceSeq, sorted in by (ts, id) - the
// window's order.
void addCalls(sqlite3 *db, int64_t chatId, int64_t fromTs, int64_t toTs, int64_t sinceSeq, std::vector<MessageRow> *rows)
{
    Stmt s(db, "SELECT id, ts, from_me, video, result, duration FROM calls"
               " WHERE chat = ?1 AND ts >= ?2 AND ts < ?3 AND seq > ?4");
    s.bind(1, chatId);
    s.bind(2, fromTs);
    s.bind(3, toTs);
    s.bind(4, sinceSeq);
    bool any = false;
    while (s.step())
    {
        MessageRow r;
        r.id = -s.i64(0);
        r.ts = s.i64(1);
        r.fromMe = s.i64(2) != 0;
        r.call = true;
        r.callVideo = s.i64(3) != 0;
        r.callResult = static_cast<CallResult>(s.i64(4));
        r.duration = static_cast<int>(s.i64(5));
        rows->push_back(r);
        any = true;
    }
    if (any)
        std::stable_sort(rows->begin(), rows->end(), [](const MessageRow &a, const MessageRow &b) {
            return a.ts < b.ts || (a.ts == b.ts && a.id < b.id);
        });
}

MessageRow msgRow(const Stmt &s, bool group)
{
    MessageRow r;
    r.id = s.i64(0);
    r.text = s.text(1);
    r.ts = s.i64(2);
    r.fromMe = s.i64(3) != 0;
    r.status = static_cast<MsgStatus>(s.i64(4));
    r.type = static_cast<MsgType>(s.i64(5));
    r.flags = static_cast<int>(s.i64(6));
    if (group && !r.fromMe && !s.isNull(8))
    {
        r.senderName = s.text(7);
        r.senderJid = s.text(8);
    }
    r.hasMedia = s.i64(15) != 0;
    if (r.hasMedia)
    {
        r.mediaState = static_cast<MediaState>(s.i64(9));
        r.mediaPath = s.text(10);
        r.width = static_cast<int>(s.i64(11));
        r.height = static_cast<int>(s.i64(12));
        r.duration = static_cast<int>(s.i64(13));
        r.size = s.i64(14);
        r.mime = s.text(16);
        r.waveform = s.blob(20);
    }
    r.reactions = s.text(17);
    // A group's "read" (the server's) means someone read it: shown when all did (Sup).
    const int64_t readers = s.i64(18), members = s.i64(19);
    if (group && r.fromMe && r.status >= MsgStatus::Read && members > 1 && readers < members - 1)
        r.status = MsgStatus::Delivered;
    r.hasQuote = s.i64(21) != 0;
    if (r.hasQuote)
    {
        r.quotedId = s.i64(22);
        r.quotedFromMe = s.i64(23) != 0;
        r.quotedText = s.text(24);
        r.quotedSenderName = s.text(25);
        r.quotedSenderJid = s.text(26);
    }
    r.senderAvatar = s.text(27);
    r.senderAvatarKnown = s.i64(28) != 0;
    r.album = s.text(29);
    return r;
}

// The chat's id and kind into r; false when there is none.
bool chatOf(sqlite3 *db, const std::string &jid, MessagesResult *r)
{
    Stmt s(db, "SELECT id, kind FROM chats WHERE jid = ?1");
    s.bind(1, jid);
    if (!s.step())
        return false;
    r->chatId = s.i64(0);
    r->kind = static_cast<ChatKind>(s.i64(1));
    return true;
}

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
            " COALESCE(ct.avatar_path, ''), ct.avatar_id IS NOT NULL,"
            " k.ts, k.from_me, k.video, k.result"
            " FROM chats c LEFT JOIN contacts ct ON ct.jid = c.jid LEFT JOIN messages m ON m.id = c.last_msg"
            " LEFT JOIN contacts s ON s.id = m.sender LEFT JOIN media md ON md.msg = m.id"
            " LEFT JOIN calls k ON k.id = (SELECT id FROM calls WHERE chat = c.id ORDER BY ts DESC LIMIT 1)";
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
            if (c.jid == "status@broadcast")
                continue;  // statuses: the statuses tab's (readStatuses), never a chat row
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
            if (!s.isNull(20) && s.i64(20) > c.lastTs)
            {
                c.lastIsCall = true;
                c.lastTs = s.i64(20);
                c.lastFromMe = s.i64(21) != 0;
                c.callVideo = s.i64(22) != 0;
                c.callResult = static_cast<CallResult>(s.i64(23));
                c.lastSender.clear();
            }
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

bool readMessages(sqlite3 *db, const std::string &jid, int64_t beforeTs, int64_t beforeId, int limit,
                  MessagesResult *out, std::string *error)
{
    try
    {
        Snapshot snap(db);
        MessagesResult r;
        r.seq = snap.seq;
        r.epoch = snap.epoch;
        if (chatOf(db, jid, &r))
        {
            std::string sql = std::string(kMsgColumns) + "WHERE m.chat = ?1 AND (m.flags & 1) = 0";
            if (beforeTs >= 0)
                sql += " AND (m.ts < ?3 OR (m.ts = ?3 AND m.id < ?4))";
            sql += " ORDER BY m.ts DESC, m.id DESC LIMIT ?2";
            Stmt s(db, sql);
            s.bind(1, r.chatId);
            s.bind(2, static_cast<int64_t>(limit));
            if (beforeTs >= 0)
            {
                s.bind(3, beforeTs);
                s.bind(4, beforeId);
            }
            const bool group = r.kind == ChatKind::Group;
            while (s.step())
                r.rows.push_back(msgRow(s, group));
            std::reverse(r.rows.begin(), r.rows.end());
            r.reachedStart = static_cast<int>(r.rows.size()) < limit;
            // The calls of this page's span: back to the first message, or to
            // the chat's start when it is reached; up to where the page ends.
            const int64_t lo = r.reachedStart || r.rows.empty() ? std::numeric_limits<int64_t>::min() : r.rows.front().ts;
            const int64_t hi = beforeTs >= 0 ? beforeTs : std::numeric_limits<int64_t>::max();
            addCalls(db, r.chatId, lo, hi, -1, &r.rows);
        }
        else
        {
            r.reachedStart = true;
        }
        out->rows.swap(r.rows);
        out->seq = r.seq;
        out->epoch = r.epoch;
        out->chatId = r.chatId;
        out->kind = r.kind;
        out->reachedStart = r.reachedStart;
        return true;
    }
    catch (const Failure &f)
    {
        *error = f.what;
        return false;
    }
}

bool readMessagesDownTo(sqlite3 *db, const std::string &jid, int64_t targetId, int64_t beforeTs, int64_t beforeId,
                        int maxCount, MessagesResult *out, bool *within, std::string *error)
{
    try
    {
        Snapshot snap(db);
        MessagesResult r;
        r.seq = snap.seq;
        r.epoch = snap.epoch;
        *within = false;
        if (chatOf(db, jid, &r))
        {
            Stmt t(db, "SELECT ts FROM messages WHERE id = ?1 AND chat = ?2 AND (flags & 1) = 0");
            t.bind(1, targetId);
            t.bind(2, r.chatId);
            if (t.step())
            {
                const int64_t targetTs = t.i64(0);
                const char *const span = " m.chat = ?1 AND (m.flags & 1) = 0 AND (m.ts > ?2 OR (m.ts = ?2 AND m.id >= ?3))"
                                         " AND (m.ts < ?4 OR (m.ts = ?4 AND m.id < ?5))";
                Stmt n(db, std::string("SELECT count(*) FROM messages m WHERE") + span);
                Stmt s(db, std::string(kMsgColumns) + "WHERE" + span + " ORDER BY m.ts, m.id");
                Stmt* both[] = {&n, &s};
                for (Stmt *x : both)
                {
                    x->bind(1, r.chatId);
                    x->bind(2, targetTs);
                    x->bind(3, targetId);
                    x->bind(4, beforeTs);
                    x->bind(5, beforeId);
                }
                if (n.step() && n.i64(0) <= maxCount)
                {
                    *within = true;
                    const bool group = r.kind == ChatKind::Group;
                    while (s.step())
                        r.rows.push_back(msgRow(s, group));
                    Stmt older(db, "SELECT 1 FROM messages WHERE chat = ?1 AND (flags & 1) = 0"
                                   " AND (ts < ?2 OR (ts = ?2 AND id < ?3)) LIMIT 1");
                    older.bind(1, r.chatId);
                    older.bind(2, targetTs);
                    older.bind(3, targetId);
                    r.reachedStart = !older.step();
                    // The calls of the span, as readMessages: to the chat's start when it is reached.
                    addCalls(db, r.chatId, r.reachedStart ? std::numeric_limits<int64_t>::min() : targetTs, beforeTs, -1,
                             &r.rows);
                }
            }
        }
        out->rows.swap(r.rows);
        out->seq = r.seq;
        out->epoch = r.epoch;
        out->chatId = r.chatId;
        out->kind = r.kind;
        out->reachedStart = r.reachedStart;
        return true;
    }
    catch (const Failure &f)
    {
        *error = f.what;
        return false;
    }
}

bool readMessageDays(sqlite3 *db, const std::string &jid, int64_t utcOffsetMs, std::vector<MessageDay> *out,
                     std::string *error)
{
    try
    {
        std::vector<MessageDay> days;
        MessagesResult r;
        if (chatOf(db, jid, &r))
        {
            // SQLite's min(): the bare id is the row's of that min. A tie in ts is
            // broken by the inner order (the feed's: ts, then id).
            Stmt s(db, "SELECT d, min(ts), id, count(*) FROM (SELECT (ts + ?2) / 86400000 AS d, ts, id FROM messages"
                       " WHERE chat = ?1 AND (flags & 1) = 0 AND ts + ?2 >= 0 ORDER BY ts, id) GROUP BY d ORDER BY d");
            s.bind(1, r.chatId);
            s.bind(2, utcOffsetMs);
            while (s.step())
            {
                MessageDay d;
                d.day = s.i64(0);
                d.firstId = s.i64(2);
                d.count = static_cast<int>(s.i64(3));
                days.push_back(d);
            }
        }
        out->swap(days);
        return true;
    }
    catch (const Failure &f)
    {
        *error = f.what;
        return false;
    }
}

bool readChangedMessages(sqlite3 *db, const std::string &jid, int64_t sinceSeq, MessagesResult *out,
                         std::string *error)
{
    try
    {
        Snapshot snap(db);
        MessagesResult r;
        r.seq = snap.seq;
        r.epoch = snap.epoch;
        if (chatOf(db, jid, &r))
        {
            Stmt s(db, std::string(kMsgColumns) + "WHERE m.chat = ?1 AND m.seq > ?2 ORDER BY m.ts, m.id");
            s.bind(1, r.chatId);
            s.bind(2, sinceSeq);
            const bool group = r.kind == ChatKind::Group;
            while (s.step())
                r.rows.push_back(msgRow(s, group));
            addCalls(db, r.chatId, std::numeric_limits<int64_t>::min(), std::numeric_limits<int64_t>::max(), sinceSeq,
                     &r.rows);
        }
        out->rows.swap(r.rows);
        out->seq = r.seq;
        out->epoch = r.epoch;
        out->chatId = r.chatId;
        out->kind = r.kind;
        out->reachedStart = false;
        return true;
    }
    catch (const Failure &f)
    {
        *error = f.what;
        return false;
    }
}

bool readChatHeader(sqlite3 *db, const std::string &jid, const std::string &me, ChatHeader *out,
                    std::string *error)
{
    try
    {
        Snapshot snap(db);
        ChatHeader h;
        Stmt c(db, "SELECT c.id, c.kind,"
                   " COALESCE(NULLIF(ct.name, ''), NULLIF(c.name, ''), NULLIF(ct.notify, ''), ''),"
                   " COALESCE(ct.avatar_path, ''), ct.avatar_id IS NOT NULL"
                   " FROM chats c LEFT JOIN contacts ct ON ct.jid = c.jid WHERE c.jid = ?1");
        c.bind(1, jid);
        if (c.step())
        {
            h.chatId = c.i64(0);
            h.kind = static_cast<ChatKind>(c.i64(1));
            h.title = c.text(2);
            if (h.title.empty())
                h.title = phoneTitle(jid);
            h.avatarPath = c.text(3);
            h.avatarKnown = c.i64(4) != 0;
        }
        if (h.chatId != 0 && h.kind == ChatKind::Group)
        {
            Stmt m(db, "SELECT COALESCE(NULLIF(ct.name, ''), NULLIF(ct.notify, ''), ''), ct.jid"
                       " FROM members mb JOIN contacts ct ON ct.id = mb.contact WHERE mb.chat = ?1");
            m.bind(1, h.chatId);
            bool any = false, us = false;
            while (m.step())
            {
                any = true;
                ++h.memberCount;
                const std::string memberJid = m.text(1);
                if (!me.empty() && memberJid == bareJid(me))
                {
                    us = true;
                    continue;
                }
                const std::string name = m.text(0);
                h.members.push_back(name.empty() ? phoneTitle(memberJid) : name);
            }
            // Unknown members (none stored yet) or an unknown `me`: not read-only.
            h.member = !any || me.empty() || us;
            std::sort(h.members.begin(), h.members.end());
            if (h.members.size() > 8)
                h.members.resize(8);
        }
        *out = h;
        return true;
    }
    catch (const Failure &f)
    {
        *error = f.what;
        return false;
    }
}

std::string ftsQuery(const std::string &words)
{
    std::string text = words;
    // The core's trigger indexes the letter yo as ye (store/schema.cpp).
    for (size_t at; (at = text.find("\xD1\x91")) != std::string::npos;)
        text.replace(at, 2, "\xD0\xB5");
    for (size_t at; (at = text.find("\xD0\x81")) != std::string::npos;)
        text.replace(at, 2, "\xD0\x95");
    std::string query, word;
    for (size_t i = 0; i <= text.size(); ++i)
    {
        const char c = i < text.size() ? text[i] : ' ';
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
        {
            if (!word.empty())
                query += (query.empty() ? "\"" : " \"") + word + "\"*";
            word.clear();
        }
        else
        {
            word += c == '"' ? "\"\"" : std::string(1, c);
        }
    }
    return query;
}

bool searchMessages(sqlite3 *db, const std::string &words, const std::string &jid, int limit, std::vector<FoundMessage> *out,
                    std::string *error)
{
    try
    {
        out->clear();
        const std::string match = ftsQuery(words);
        if (match.empty())
            return true;
        Snapshot snap(db);
        Stmt s(db, "SELECT m.id, c.jid, c.kind,"
                   " COALESCE(NULLIF(ct.name, ''), NULLIF(c.name, ''), NULLIF(ct.notify, ''), ''),"
                   " m.ts, m.text, m.from_me, COALESCE(NULLIF(sn.name, ''), NULLIF(sn.notify, ''), ''), sn.jid"
                   " FROM messages_fts f JOIN messages m ON m.id = f.rowid JOIN chats c ON c.id = m.chat"
                   " LEFT JOIN contacts ct ON ct.jid = c.jid LEFT JOIN contacts sn ON sn.id = m.sender"
                   " WHERE messages_fts MATCH ?1 AND m.flags & ?2 = 0 AND (?4 = '' OR c.jid = ?4) ORDER BY m.ts DESC LIMIT ?3");
        s.bind(1, match);
        s.bind(2, static_cast<int64_t>(kHidden | kRevoked));
        s.bind(3, static_cast<int64_t>(limit));
        s.bind(4, jid);
        while (s.step())
        {
            FoundMessage f;
            f.msgId = s.i64(0);
            f.jid = s.text(1);
            f.kind = static_cast<ChatKind>(s.i64(2));
            f.chatTitle = s.text(3);
            if (f.chatTitle.empty())
                f.chatTitle = phoneTitle(f.jid);
            f.ts = s.i64(4);
            f.text = s.text(5);
            f.fromMe = s.i64(6) != 0;
            if (f.kind == ChatKind::Group && !f.fromMe && !s.isNull(8))
            {
                f.senderName = s.text(7);
                if (f.senderName.empty())
                    f.senderName = phoneTitle(s.text(8));
            }
            out->push_back(f);
        }
        return true;
    }
    catch (const Failure &f)
    {
        if (error)
            *error = f.what;
        return false;
    }
}

bool readStickers(sqlite3 *db, int limit, std::vector<std::string> *paths, std::string *error)
{
    try
    {
        Snapshot snap(db);
        paths->clear();
        Stmt s(db, "SELECT path FROM (SELECT path, 1 AS fav, ts FROM stickers WHERE state = 2 AND lottie = 0 AND path != ''"
                   " UNION ALL SELECT md.path, 0, m.ts FROM messages m JOIN media md ON md.msg = m.id"
                   " WHERE m.type = 6 AND md.state = 2 AND md.path != '' AND m.flags & ?1 = 0)"
                   " ORDER BY fav DESC, ts DESC");
        s.bind(1, static_cast<int64_t>(kHidden | kRevoked));
        while (s.step() && static_cast<int>(paths->size()) < limit)
        {
            const std::string path = s.text(0);
            if (std::find(paths->begin(), paths->end(), path) == paths->end())
                paths->push_back(path);
        }
        return true;
    }
    catch (const Failure &f)
    {
        *error = f.what;
        return false;
    }
}

bool readStatuses(sqlite3 *db, int64_t sinceMs, std::vector<StatusRow> *out, std::string *error)
{
    try
    {
        Snapshot snap(db);
        out->clear();
        Stmt s(db, "SELECT m.id, m.from_me, COALESCE(sn.jid, ''), COALESCE(NULLIF(sn.name, ''), NULLIF(sn.notify, ''), ''),"
                   " m.ts, m.type, COALESCE(m.text, ''), COALESCE(md.path, ''), COALESCE(md.state, 0)"
                   " FROM messages m JOIN chats c ON c.id = m.chat LEFT JOIN contacts sn ON sn.id = m.sender"
                   " LEFT JOIN media md ON md.msg = m.id"
                   " WHERE c.jid = 'status@broadcast' AND m.ts > ?1 AND m.flags & ?2 = 0 ORDER BY m.ts DESC");
        s.bind(1, sinceMs);
        s.bind(2, static_cast<int64_t>(kHidden | kRevoked));
        while (s.step())
        {
            StatusRow r;
            r.msgId = s.i64(0);
            if (s.i64(1) == 0)
            {
                r.senderJid = s.text(2);
                r.senderName = s.text(3);
                if (r.senderName.empty())
                    r.senderName = phoneTitle(r.senderJid);
            }
            r.ts = s.i64(4);
            r.type = static_cast<MsgType>(s.i64(5));
            r.text = s.text(6);
            r.mediaPath = s.text(7);
            r.mediaState = static_cast<MediaState>(s.i64(8));
            out->push_back(r);
        }
        return true;
    }
    catch (const Failure &f)
    {
        *error = f.what;
        return false;
    }
}

bool readContactInfo(sqlite3 *db, const std::string &jid, ContactInfo *out, std::string *error)
{
    try
    {
        Snapshot snap(db);
        ContactInfo c;
        c.jid = jid;
        Stmt ct(db, "SELECT COALESCE(name, ''), COALESCE(notify, ''), COALESCE(avatar_path, '') FROM contacts"
                    " WHERE jid = ?1");
        ct.bind(1, jid);
        if (ct.step())
        {
            c.name = ct.text(0);
            c.notify = ct.text(1);
            c.avatarPath = ct.text(2);
        }
        Stmt ch(db, "SELECT c.id, COALESCE(c.muted_until, 0),"
                    " EXISTS (SELECT 1 FROM messages m WHERE m.chat = c.id) FROM chats c WHERE c.jid = ?1");
        ch.bind(1, jid);
        if (ch.step())
        {
            c.chatId = ch.i64(0);
            c.mutedUntil = ch.i64(1);
            c.hasMessages = ch.i64(2) != 0;
        }
        *out = c;
        return true;
    }
    catch (const Failure &f)
    {
        *error = f.what;
        return false;
    }
}

bool readGroupInfo(sqlite3 *db, const std::string &jid, const std::string &me, GroupInfo *out, std::string *error)
{
    try
    {
        Snapshot snap(db);
        GroupInfo g;
        g.jid = jid;
        Stmt c(db, "SELECT c.id, COALESCE(c.name, ''), COALESCE(ct.avatar_path, ''), COALESCE(c.muted_until, 0)"
                   " FROM chats c LEFT JOIN contacts ct ON ct.jid = c.jid WHERE c.jid = ?1");
        c.bind(1, jid);
        if (c.step())
        {
            g.chatId = c.i64(0);
            g.subject = c.text(1);
            g.avatarPath = c.text(2);
            g.mutedUntil = c.i64(3);
        }
        if (g.chatId != 0)
        {
            // Sup's order: the creator and admins first, then the named, by name.
            Stmt m(db, "SELECT ct.jid, COALESCE(NULLIF(ct.name, ''), NULLIF(ct.notify, ''), ''), mb.role,"
                       " COALESCE(ct.name, ''), COALESCE(ct.notify, ''),"
                       " COALESCE(ct.avatar_path, ''), ct.avatar_id IS NOT NULL"
                       " FROM members mb JOIN contacts ct ON ct.id = mb.contact WHERE mb.chat = ?1"
                       " ORDER BY mb.role DESC, COALESCE(NULLIF(ct.name, ''), NULLIF(ct.notify, '')) IS NULL,"
                       " COALESCE(NULLIF(ct.name, ''), NULLIF(ct.notify, ''), ct.jid)");
            m.bind(1, g.chatId);
            bool us = false;
            while (m.step())
            {
                MemberRow r;
                r.jid = m.text(0);
                r.name = m.text(1);
                r.role = static_cast<int>(m.i64(2));
                r.bookName = m.text(3);
                r.notify = m.text(4);
                r.avatarPath = m.text(5);
                r.avatarKnown = m.i64(6) != 0;
                r.me = !me.empty() && r.jid == bareJid(me);
                us = us || r.me;
                g.members.push_back(r);
            }
            g.member = g.members.empty() || me.empty() || us;
        }
        *out = g;
        return true;
    }
    catch (const Failure &f)
    {
        *error = f.what;
        return false;
    }
}

bool readCommonGroupIds(sqlite3 *db, const std::string &jid, std::vector<int64_t> *out, std::string *error)
{
    try
    {
        Snapshot snap(db);
        std::vector<int64_t> ids;
        Stmt s(db, "SELECT c.id FROM members mb JOIN contacts ct ON ct.id = mb.contact JOIN chats c ON c.id = mb.chat"
                   " WHERE ct.jid = ?1 ORDER BY c.last_ts DESC");
        s.bind(1, jid);
        while (s.step())
            ids.push_back(s.i64(0));
        out->swap(ids);
        return true;
    }
    catch (const Failure &f)
    {
        *error = f.what;
        return false;
    }
}

bool readChatMedia(sqlite3 *db, const std::string &jid, int limit, std::vector<MediaRow> *out, std::string *error)
{
    try
    {
        Snapshot snap(db);
        std::vector<MediaRow> rows;
        Stmt s(db, "SELECT m.id, m.ts, m.type, m.from_me, COALESCE(ct.jid, ''),"
                   " COALESCE(NULLIF(ct.name, ''), NULLIF(ct.notify, ''), ''), COALESCE(md.path, ''),"
                   " COALESCE(m.text, ''), md.state, COALESCE(md.width, 0), COALESCE(md.height, 0),"
                   " COALESCE(md.duration, 0), COALESCE(md.size, 0)"
                   " FROM messages m JOIN chats c ON c.id = m.chat JOIN media md ON md.msg = m.id"
                   " LEFT JOIN contacts ct ON ct.id = m.sender"
                   " WHERE c.jid = ?1 AND m.type IN (1, 2, 3, 4) AND (m.flags & 5) = 0"
                   " ORDER BY m.ts DESC, m.id DESC LIMIT ?2");
        s.bind(1, jid);
        s.bind(2, static_cast<int64_t>(limit));
        while (s.step())
        {
            MediaRow r;
            r.id = s.i64(0);
            r.ts = s.i64(1);
            r.type = static_cast<MsgType>(s.i64(2));
            r.fromMe = s.i64(3) != 0;
            r.senderJid = r.fromMe ? std::string() : s.text(4);
            r.senderName = r.fromMe ? std::string() : s.text(5);
            r.path = s.text(6);
            r.caption = s.text(7);
            r.state = static_cast<MediaState>(s.i64(8));
            r.width = static_cast<int>(s.i64(9));
            r.height = static_cast<int>(s.i64(10));
            r.duration = static_cast<int>(s.i64(11));
            r.size = s.i64(12);
            rows.push_back(r);
        }
        out->swap(rows);
        return true;
    }
    catch (const Failure &f)
    {
        *error = f.what;
        return false;
    }
}

bool readCalls(sqlite3 *db, const std::string &jid, int64_t knownEpoch, int64_t knownSeq, int limit,
               CallsResult *out, std::string *error)
{
    try
    {
        Snapshot snap(db);
        CallsResult r;
        r.epoch = snap.epoch;
        // Negative with no calls: the log deleted (ClearCalls) must read as a
        // change even when a contact's seq was the latest before and after.
        Stmt m(db, "SELECT MAX((SELECT COALESCE(MAX(seq), 0) FROM calls), (SELECT COALESCE(MAX(seq), 0) FROM contacts))"
                   " * (CASE WHEN EXISTS (SELECT 1 FROM calls) THEN 1 ELSE -1 END)");
        r.seq = m.step() ? m.i64(0) : 0;
        r.changed = r.epoch != knownEpoch || r.seq != knownSeq;
        if (r.changed)
        {
            std::string sql =
                "SELECT k.id, c.jid, COALESCE(NULLIF(ct.name, ''), NULLIF(c.name, ''), NULLIF(ct.notify, ''), ''),"
                " COALESCE(ct.avatar_path, ''), k.from_me, k.video, k.ts, k.duration, k.result"
                " FROM calls k JOIN chats c ON c.id = k.chat LEFT JOIN contacts ct ON ct.jid = c.jid";
            if (!jid.empty())
                sql += " WHERE c.jid = ?2";
            sql += " ORDER BY k.ts DESC, k.id DESC LIMIT ?1";
            Stmt s(db, sql);
            s.bind(1, static_cast<int64_t>(limit));
            if (!jid.empty())
                s.bind(2, jid);
            while (s.step())
            {
                CallRow c;
                c.id = s.i64(0);
                c.jid = s.text(1);
                c.title = s.text(2);
                if (c.title.empty())
                    c.title = phoneTitle(c.jid);
                c.avatarPath = s.text(3);
                c.fromMe = s.i64(4) != 0;
                c.video = s.i64(5) != 0;
                c.ts = s.i64(6);
                c.duration = static_cast<int>(s.i64(7));
                c.result = static_cast<CallResult>(s.i64(8));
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

bool readWaJids(sqlite3 *db, const std::vector<std::string> &jids, std::vector<std::string> *known,
                std::string *error)
{
    try
    {
        Snapshot snap(db);
        std::vector<std::string> found;
        Stmt s(db, "SELECT EXISTS (SELECT 1 FROM contacts WHERE jid = ?1) OR EXISTS (SELECT 1 FROM chats WHERE jid = ?1)");
        for (size_t i = 0; i < jids.size(); ++i)
        {
            s.reset();
            s.bind(1, jids[i]);
            if (s.step() && s.i64(0) != 0)
                found.push_back(jids[i]);
        }
        known->swap(found);
        return true;
    }
    catch (const Failure &f)
    {
        *error = f.what;
        return false;
    }
}

}} // namespace sup::data
