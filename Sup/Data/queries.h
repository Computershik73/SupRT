#pragma once

// The app's queries of sup.db (spec §6, §7.3) - Sup's client queries
// (sup/src/client/queries.cpp) on the SQLite C API: the core's db::Db is
// C++20 and stays in the core.
//
// The app only reads: the core is the one writer. The connection is opened
// read-write without CREATE plus PRAGMA query_only, as the core's own
// db::Mode::Reader and Sup's reader: sup.db is in WAL mode, and a connection
// opened SQLITE_OPEN_READONLY cannot make the -wal/-shm files it needs when
// the core has not made them yet. Without CREATE a missing sup.db is an
// error, never an empty file - the core creates it, with its schema.
//
// Each read is one read transaction (Sup's Snapshot): meta.seq and the rows
// agree. Used by the Reader thread only, which owns the connection.
//
// Plain C++11, no WinRT.

#include <stdint.h>

#include <string>
#include <vector>

#include "Data/rows.h"

struct sqlite3;

namespace sup { namespace data {

// nullptr and *error when sup.db is missing or cannot be opened.
sqlite3 *openReadOnly(const std::string &utf8Path, std::string *error);

// The chats with their last message. sinceSeq < 0: all of them (out->full);
// else those written after sinceSeq plus the hinted ids, and the hints not
// found in out->gone. false and *error on a failed read.
bool readChats(sqlite3 *db, int64_t sinceSeq, const std::vector<int64_t> &hints, ChatsResult *out,
               std::string *error);

// The people with a name in the address book, by name; *contactsSeq: the
// latest contacts.seq, to tell whether anything changed.
bool readContacts(sqlite3 *db, std::vector<ContactRow> *out, int64_t *contactsSeq, std::string *error);

}} // namespace sup::data
