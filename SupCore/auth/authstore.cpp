#include "auth/authstore.h"

#include "auth/creds.h"
#include "db/db.h"

namespace sup::auth {

struct Connection {
    explicit Connection(const std::string &path) : db(path, db::Mode::Writer, {.cacheKiB = 1024}), tables(db) {}
    std::mutex m;
    db::Db db;
    // Created before the statements below are prepared (members initialise in order).
    struct Tables {
        explicit Tables(db::Db &db)
        {
            db.exec("CREATE TABLE IF NOT EXISTS auth (key TEXT PRIMARY KEY, value BLOB NOT NULL) WITHOUT ROWID;"
                    "CREATE TABLE IF NOT EXISTS signal_keys (type TEXT NOT NULL, id TEXT NOT NULL,"
                    " value BLOB NOT NULL, PRIMARY KEY (type, id)) WITHOUT ROWID;");
        }
    } tables;
    // Prepared once: get() runs for every decrypted message.
    db::Stmt getKey = db.prepare("SELECT value FROM signal_keys WHERE type = ?1 AND id = ?2");
    db::Stmt putKey = db.prepare("INSERT OR REPLACE INTO signal_keys (type, id, value) VALUES (?1, ?2, ?3)");
    db::Stmt delKey = db.prepare("DELETE FROM signal_keys WHERE type = ?1 AND id = ?2");
};

wa::auth::KeyValues SqliteKeyStore::get(const std::string &type, const std::vector<std::string> &ids)
{
    wa::auth::KeyValues out;
    std::lock_guard<std::mutex> lk(conn_->m);
    db::Stmt &s = conn_->getKey;
    for (const std::string &id : ids) {
        s.bind(1, type).bind(2, id);
        if (s.step()) out.emplace(id, std::string(s.blob(0)));
        s.reset();
    }
    return out;
}

void SqliteKeyStore::set(const wa::auth::KeyDataSet &data)
{
    std::lock_guard<std::mutex> lk(conn_->m);
    db::Transaction t(conn_->db);
    db::Stmt &put = conn_->putKey;
    db::Stmt &del = conn_->delKey;
    for (const auto &[type, values] : data) {
        for (const auto &[id, value] : values) {
            if (value) put.bind(1, type).bind(2, id).bindBlob(3, *value).exec();
            else del.bind(1, type).bind(2, id).exec();
        }
    }
    t.commit();
}

void SqliteKeyStore::clear()
{
    std::lock_guard<std::mutex> lk(conn_->m);
    conn_->db.exec("DELETE FROM signal_keys");
}

AuthStore::AuthStore(const std::string &path)
    : conn_(std::make_shared<Connection>(path))
{
    {
        std::lock_guard<std::mutex> lk(conn_->m);
        db::Stmt s = conn_->db.prepare("SELECT value FROM auth WHERE key = 'creds'");
        state_.creds = s.step() ? wa::auth::credsFromJson(s.blob(0)) : wa::auth::initAuthCreds();
    }
    state_.keys = std::make_shared<wa::auth::CacheableKeyStore>(std::make_shared<SqliteKeyStore>(conn_));
    saveCreds(state_.creds);  // fresh creds must survive a crash before the first CredsUpdate
}

AuthStore::~AuthStore() = default;

void AuthStore::saveCreds(const wa::auth::AuthCreds &creds)
{
    const std::string json = wa::auth::credsToJson(creds);
    std::lock_guard<std::mutex> lk(conn_->m);
    conn_->db.prepare("INSERT OR REPLACE INTO auth (key, value) VALUES ('creds', ?1)").bindBlob(1, json).exec();
}

void AuthStore::reset()
{
    state_.keys->clear();  // the cache and the table
    {
        std::lock_guard<std::mutex> lk(conn_->m);
        conn_->db.exec("DELETE FROM auth");
    }
    state_.creds = wa::auth::initAuthCreds();
    saveCreds(state_.creds);
}

} // namespace sup::auth
