#include "store/schema.h"

#include <stdexcept>
#include <string>

#include "db/db.h"
#include "wire/protocol.h"

namespace sup::store {

namespace {

// The whole schema, created in one transaction. Nothing has been released:
// there are no older databases to migrate. After the first release a change
// becomes a step from this version to the next (and kSchemaVersion + 1).
const char *const kSchema =
    "CREATE TABLE meta (key TEXT PRIMARY KEY, value) WITHOUT ROWID;"
    // seq: the last writer transaction; epoch bumps on a wipe (logout) so
    // readers reload instead of catching up by seq.
    "INSERT INTO meta (key, value) VALUES ('seq', 0), ('epoch', 0);"
    "CREATE TABLE chats (id INTEGER PRIMARY KEY, jid TEXT UNIQUE NOT NULL, kind INTEGER NOT NULL DEFAULT 0,"
    " name TEXT, last_msg INTEGER, last_ts INTEGER, unread INTEGER NOT NULL DEFAULT 0,"
    " pinned INTEGER NOT NULL DEFAULT 0, archived INTEGER NOT NULL DEFAULT 0, muted_until INTEGER,"
    " seq INTEGER NOT NULL DEFAULT 0, read_ts INTEGER NOT NULL DEFAULT 0);"  // read receipts sent up to read_ts
    "CREATE TABLE contacts (id INTEGER PRIMARY KEY, jid TEXT UNIQUE NOT NULL, lid TEXT, name TEXT, notify TEXT,"
    " avatar_id TEXT, avatar_path TEXT, seq INTEGER NOT NULL DEFAULT 0);"
    "CREATE TABLE members (chat INTEGER NOT NULL, contact INTEGER NOT NULL, role INTEGER NOT NULL DEFAULT 0,"
    " PRIMARY KEY (chat, contact)) WITHOUT ROWID;"
    "CREATE TABLE messages (id INTEGER PRIMARY KEY, chat INTEGER NOT NULL, wa_id TEXT NOT NULL,"
    " from_me INTEGER NOT NULL DEFAULT 0, sender INTEGER, ts INTEGER NOT NULL, type INTEGER NOT NULL DEFAULT 0,"
    " text TEXT, status INTEGER NOT NULL DEFAULT 0, quoted_wa_id TEXT, flags INTEGER NOT NULL DEFAULT 0,"
    " seq INTEGER NOT NULL DEFAULT 0, album TEXT, quoted_text TEXT, quoted_sender TEXT, UNIQUE (chat, wa_id));"
    "CREATE INDEX messages_chat_ts ON messages (chat, ts);"
    "CREATE INDEX messages_chat_seq ON messages (chat, seq);"
    "CREATE INDEX messages_outbox ON messages (ts) WHERE from_me = 1 AND status = 1;"
    "CREATE TABLE message_raw (msg INTEGER PRIMARY KEY, proto BLOB NOT NULL);"
    // Previews are not stored (fetched on demand, kept in memory).
    "CREATE TABLE media (msg INTEGER PRIMARY KEY, mime TEXT, size INTEGER, width INTEGER, height INTEGER,"
    " duration INTEGER, state INTEGER NOT NULL DEFAULT 0, path TEXT, waveform BLOB);"
    "CREATE TABLE reactions (msg INTEGER NOT NULL, sender INTEGER NOT NULL, emoji TEXT NOT NULL,"
    " ts INTEGER NOT NULL, PRIMARY KEY (msg, sender)) WITHOUT ROWID;"
    "CREATE TABLE receipts (msg INTEGER NOT NULL, contact INTEGER NOT NULL, status INTEGER NOT NULL,"
    " ts INTEGER NOT NULL, PRIMARY KEY (msg, contact)) WITHOUT ROWID;"
    // Full-text search, kept by triggers. Contentless-delete: results read the
    // text from messages. unicode61 folds case but not Cyrillic ё: indexed (and
    // searched) as е.
    // Favorite stickers set on the phone (app state): what fetches them, and
    // the file once here. key: the sticker's hash.
    "CREATE TABLE stickers (key TEXT PRIMARY KEY, direct_path TEXT, url TEXT, media_key BLOB, mime TEXT,"
    " width INTEGER, height INTEGER, size INTEGER, lottie INTEGER NOT NULL DEFAULT 0, ts INTEGER NOT NULL DEFAULT 0,"
    " state INTEGER NOT NULL DEFAULT 0, path TEXT) WITHOUT ROWID;"
    "CREATE VIRTUAL TABLE messages_fts USING fts5(text, content='', contentless_delete=1,"
    " tokenize='unicode61 remove_diacritics 2');"
    "CREATE TRIGGER messages_fts_ai AFTER INSERT ON messages WHEN new.text != '' BEGIN"
    " INSERT INTO messages_fts (rowid, text) VALUES (new.id, replace(replace(new.text, 'ё', 'е'), 'Ё', 'Е')); END;"
    "CREATE TRIGGER messages_fts_ad AFTER DELETE ON messages BEGIN"
    " DELETE FROM messages_fts WHERE rowid = old.id; END;"
    "CREATE TRIGGER messages_fts_au AFTER UPDATE OF text ON messages BEGIN"
    " DELETE FROM messages_fts WHERE rowid = old.id;"
    " INSERT INTO messages_fts (rowid, text) SELECT new.id, replace(replace(new.text, 'ё', 'е'), 'Ё', 'Е')"
    " WHERE new.text != ''; END;";

// SupRT: the UI's Hello carries wire::kSchemaVersion; the core must write the
// same number it accepts there (Sup took both from db::kSchemaVersion).
static_assert(db::kSchemaVersion == sup::wire::kSchemaVersion, "sup.db and the protocol disagree on the schema");

} // namespace

void migrate(db::Db &db)
{
    const int v = db.userVersion();
    if (v == db::kSchemaVersion) return;
    if (v > db::kSchemaVersion)
        throw std::runtime_error("sup.db schema v" + std::to_string(v) + " is newer than this build (v" +
                                 std::to_string(db::kSchemaVersion) + ")");
    if (v != 0)
        throw std::runtime_error("sup.db schema v" + std::to_string(v) +
                                 " is from a development build: remove sup.db (the session in auth.db stays)");
    db::Transaction t(db);
    db.exec(kSchema);
    db.setUserVersion(db::kSchemaVersion);
    t.commit();
}

} // namespace sup::store
