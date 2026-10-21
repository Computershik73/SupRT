// sup.db's schema (spec §3). Only the daemon creates it, at start-up, before it
// accepts clients.
#pragma once

namespace sup::db {
class Db;
}

namespace sup::store {

// Creates the schema in a new (empty) database; an existing one must be at
// db::kSchemaVersion. Throws db::Error; std::runtime_error for any other version.
void migrate(db::Db &db);

} // namespace sup::store
