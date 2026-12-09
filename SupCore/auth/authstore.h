// auth.db (spec §2–3): the WhatsApp session — creds and Signal keys — in its own
// SQLite file, so Signal decryption never waits for sup.db's writer and a
// damaged sup.db can be rebuilt without re-pairing.
//
// Connection K: one Db guarded by one mutex, used from baileys' threads (key
// get/set, creds on CredsUpdate) and the session thread.
#pragma once
#include <memory>
#include <mutex>
#include <string>

#include "auth/auth_state.h"  // baileys: AuthState, SignalKeyStore

namespace sup::db {
class Db;
}

namespace sup::auth {

struct Connection;  // Db + mutex, shared by AuthStore and SqliteKeyStore

// baileys' SignalKeyStore over the signal_keys table.
class SqliteKeyStore : public wa::auth::SignalKeyStore {
public:
    explicit SqliteKeyStore(std::shared_ptr<Connection> conn) : conn_(std::move(conn)) {}
    wa::auth::KeyValues get(const std::string &type, const std::vector<std::string> &ids) override;
    void set(const wa::auth::KeyDataSet &data) override;  // one transaction; nullopt deletes
    void clear() override;

private:
    std::shared_ptr<Connection> conn_;
};

class AuthStore {
public:
    // Opens (creates) auth.db and loads the creds — fresh ones when there are none.
    explicit AuthStore(const std::string &path);
    ~AuthStore();

    // Handed to every socket. Keys: SqliteKeyStore behind baileys' 5-minute read cache.
    wa::auth::AuthState &state() { return state_; }

    // Persists `creds` (on CredsUpdate, from the socket's worker thread).
    void saveCreds(const wa::auth::AuthCreds &creds);
    // Paired with a phone (pair-success seen; a pairing-code request alone sets
    // creds.me but not this). Reads state().creds: only while no socket is running.
    bool registered() const { return state_.creds.registered; }
    std::string me() const { return registered() && state_.creds.me ? state_.creds.me->id : std::string(); }
    // Logout / session removed: drops creds and keys, starts over with fresh creds.
    // Only while no socket is running.
    void reset();

private:
    std::shared_ptr<Connection> conn_;
    wa::auth::AuthState state_;
};

} // namespace sup::auth
