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

// The people with a name in the address book, by name - read only when
// meta.epoch or the latest contacts.seq differ from the ones known (-1: none):
// a history sync sends Changed ten times a second and rarely touches contacts.
bool readContacts(sqlite3 *db, int64_t knownEpoch, int64_t knownSeq, ContactsResult *out, std::string *error);

// A page of a chat's messages, not hidden ones, oldest first (Sup's latest()
// and older()): beforeTs < 0 the newest `limit`, else the `limit` before
// (beforeTs, beforeId). out->reachedStart: fewer than asked came. SupRT: the
// chat's calls of the page's span come with them (MessageRow.call), sorted in;
// `limit` counts messages only.
bool readMessages(sqlite3 *db, const std::string &jid, int64_t beforeTs, int64_t beforeId, int limit,
                  MessagesResult *out, std::string *error);

// Modern Metro M3: a chat's messages from targetId (included) down to
// (beforeTs, beforeId) (excluded) - a quote's or a found message's way to the
// window's oldest in one read instead of page after page - oldest first, with
// the calls between, as readMessages. *within false and no rows when more than
// maxCount lie between, or targetId is not a shown message of this chat.
bool readMessagesDownTo(sqlite3 *db, const std::string &jid, int64_t targetId, int64_t beforeTs, int64_t beforeId,
                        int maxCount, MessagesResult *out, bool *within, std::string *error);

// The local days of a chat that have shown messages, oldest first (the day
// picker of the chat's day title): days begin at utcOffsetMs's midnights, as
// the feed's titles do (Data/bubblelayout dayStarts). None for no such chat.
bool readMessageDays(sqlite3 *db, const std::string &jid, int64_t utcOffsetMs, std::vector<MessageDay> *out,
                     std::string *error);

// Messages of a chat written after sinceSeq, hidden ones too (the window drops
// them), oldest first (Sup's changed()); and its calls written since.
bool readChangedMessages(sqlite3 *db, const std::string &jid, int64_t sinceSeq, MessagesResult *out,
                         std::string *error);

// The chat's title, picture and - a group's - members other than `me` (our
// JID, State.me): who is in it for the subtitle, and whether we still are.
bool readChatHeader(sqlite3 *db, const std::string &jid, const std::string &me, ChatHeader *out,
                    std::string *error);

// The info pages (plan U4), Sup's groupInfo. A person: their contact row and
// chat, if any (none: only jid set). A group: subject, picture, and every
// known member with us marked.
// The FTS5 query for what the user typed: each word a quoted prefix ("word"*),
// all of them required; ё as е, as the core indexes it. "" for no word.
std::string ftsQuery(const std::string &words);

// Messages whose text has every word of `words` (as typed: Data/search makes
// the FTS5 query), newest first, at most `limit`. Hidden and deleted ones not.
// jid: only that chat's (the chat's own search, modern Metro M3); "" all.
bool searchMessages(sqlite3 *db, const std::string &words, const std::string &jid, int limit, std::vector<FoundMessage> *out,
                    std::string *error);

// The sticker keyboard's: the favorites set on the phone (downloaded), then
// the stickers of every chat, newest first - their WebP files, each once, at
// most `limit`. Lottie (animated vector) favorites are left out: no PNG of them.
bool readStickers(sqlite3 *db, int limit, std::vector<std::string> *paths, std::string *error);

// Statuses later than sinceMs (WhatsApp keeps them a day), newest first.
// The chat they live in, status@broadcast, is never one of readChats' rows.
bool readStatuses(sqlite3 *db, int64_t sinceMs, std::vector<StatusRow> *out, std::string *error);

bool readContactInfo(sqlite3 *db, const std::string &jid, ContactInfo *out, std::string *error);
bool readGroupInfo(sqlite3 *db, const std::string &jid, const std::string &me, GroupInfo *out, std::string *error);
// The groups a person is in with us, latest first (their rows: readChats with these as hints).
bool readCommonGroupIds(sqlite3 *db, const std::string &jid, std::vector<int64_t> *out, std::string *error);
// A chat's photos, videos, audio and voice notes - not hidden, not deleted -
// newest first, at most limit (Sup's chatMedia; its ChatMediaModel kLimit 150).
bool readChatMedia(sqlite3 *db, const std::string &jid, int limit, std::vector<MediaRow> *out, std::string *error);
// The call log (voip spec §3.5), newest first, at most limit: everyone's
// (jid "") or one person's. Read only when meta.epoch or the latest seq of
// calls and contacts differ from the ones known (-1: none), as readContacts.
bool readCalls(sqlite3 *db, const std::string &jid, int64_t knownEpoch, int64_t knownSeq, int limit,
               CallsResult *out, std::string *error);
// Which of jids sup.db knows (a contact or a chat), in their order: an
// address-book number that is someone on WhatsApp.
bool readWaJids(sqlite3 *db, const std::vector<std::string> &jids, std::vector<std::string> *known,
                std::string *error);

}} // namespace sup::data
