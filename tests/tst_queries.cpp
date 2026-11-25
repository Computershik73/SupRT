// Sup/Data/queries on the host: the app's read-only queries of sup.db, run on
// a database the core itself made (store::migrate), so the SQL is checked
// against the real schema, not a copy of it. The app's side is C++11
// (app_data); the core's, C++20 (supcore).

#include <gtest/gtest.h>

#include "testutil.h"

#include <filesystem>

#include <sqlite3.h>

#include "Data/queries.h"
#include "db/db.h"
#include "db/types.h"
#include "store/schema.h"

namespace data = sup::data;
namespace db = sup::db;

// The app mirrors the core's stored values (Data/rows.h): the same numbers.
static_assert(int(data::ChatKind::Group) == int(db::ChatKind::Group) &&
              int(data::ChatKind::Newsletter) == int(db::ChatKind::Newsletter), "ChatKind");
static_assert(int(data::MsgType::Image) == int(db::MsgType::Image) && int(data::MsgType::Voice) == int(db::MsgType::Voice) &&
              int(data::MsgType::Poll) == int(db::MsgType::Poll) && int(data::MsgType::Other) == int(db::MsgType::Other),
              "MsgType");
static_assert(int(data::CallResult::Answered) == int(db::CallResult::Answered) &&
              int(data::CallResult::Failed) == int(db::CallResult::Failed), "CallResult");
static_assert(int(data::MsgStatus::Pending) == int(db::MsgStatus::Pending) &&
              int(data::MsgStatus::Played) == int(db::MsgStatus::Played), "MsgStatus");
static_assert(int(data::kHidden) == int(db::Hidden) && int(data::kEdited) == int(db::Edited) &&
              int(data::kRevoked) == int(db::Revoked) && int(data::kGif) == int(db::Gif), "MsgFlag");

namespace {

// sup.db as the core makes it, with rows written straight in SQL.
class CoreDb {
public:
    explicit CoreDb(const std::string &path) : db_(path, db::Mode::Writer) { sup::store::migrate(db_); }
    void exec(const char *sql) { db_.exec(sql); }

private:
    db::Db db_;
};

struct Conn {
    explicit Conn(const std::string &path) { db = data::openReadOnly(path, &error); }
    ~Conn() { sqlite3_close(db); }
    sqlite3 *db = nullptr;
    std::string error;
};

data::ChatsResult chats(sqlite3 *conn, int64_t since = -1, const std::vector<int64_t> &hints = {})
{
    data::ChatsResult r;
    std::string error;
    EXPECT_TRUE(data::readChats(conn, since, hints, &r, &error)) << error;
    return r;
}

const data::ChatRow *find(const data::ChatsResult &r, int64_t id)
{
    for (const auto &row : r.rows)
        if (row.id == id) return &row;
    return nullptr;
}

} // namespace

TEST(Queries, OpenMissingDoesNotCreate)
{
    TempDir dir;
    const std::string path = dir.file("sup.db");
    std::string error;
    EXPECT_EQ(data::openReadOnly(path, &error), nullptr);
    EXPECT_FALSE(error.empty());
    EXPECT_FALSE(std::filesystem::exists(path));
}

TEST(Queries, FullRead)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("UPDATE meta SET value = 42 WHERE key = 'seq'; UPDATE meta SET value = 3 WHERE key = 'epoch';"
              "INSERT INTO contacts (id, jid, name) VALUES (1, '79001112233@s.whatsapp.net', 'Ann');"
              "INSERT INTO chats (id, jid, kind, name, last_msg, last_ts, unread, pinned, muted_until, seq)"
              " VALUES (10, '120363@g.us', 1, 'Team', 100, 5000, 2, 1, -1, 7);"
              "INSERT INTO messages (id, chat, wa_id, from_me, sender, ts, type, text, status, flags)"
              " VALUES (100, 10, 'A', 0, 1, 5000, 4, '', 3, 0);"
              "INSERT INTO media (msg, duration) VALUES (100, 75);"
              "INSERT INTO chats (id, jid, last_msg, last_ts, seq) VALUES (11, '79001112233@s.whatsapp.net', 101, 4000, 8);"
              "INSERT INTO messages (id, chat, wa_id, from_me, ts, type, text, status, flags)"
              " VALUES (101, 11, 'B', 1, 4000, 0, 'hi', 4, 6);");
    Conn conn(dir.file("sup.db"));
    ASSERT_NE(conn.db, nullptr) << conn.error;

    const data::ChatsResult r = chats(conn.db);
    EXPECT_TRUE(r.full);
    EXPECT_EQ(r.seq, 42);
    EXPECT_EQ(r.epoch, 3);
    ASSERT_EQ(r.rows.size(), 2u);

    const data::ChatRow *g = find(r, 10);
    ASSERT_NE(g, nullptr);
    EXPECT_EQ(g->jid, "120363@g.us");
    EXPECT_EQ(g->kind, data::ChatKind::Group);
    EXPECT_EQ(g->title, "Team");
    EXPECT_EQ(g->lastTs, 5000);
    EXPECT_EQ(g->unread, 2);
    EXPECT_TRUE(g->pinned);
    EXPECT_FALSE(g->archived);
    EXPECT_EQ(g->mutedUntil, -1);
    EXPECT_TRUE(g->hasLast);
    EXPECT_EQ(g->lastType, data::MsgType::Voice);
    EXPECT_FALSE(g->lastFromMe);
    EXPECT_EQ(g->lastStatus, data::MsgStatus::Delivered);
    EXPECT_EQ(g->lastDuration, 75);
    EXPECT_EQ(g->lastSender, "Ann");

    const data::ChatRow *p = find(r, 11);
    ASSERT_NE(p, nullptr);
    EXPECT_EQ(p->title, "Ann");  // the contact's name
    EXPECT_EQ(p->lastText, "hi");
    EXPECT_TRUE(p->lastFromMe);
    EXPECT_EQ(p->lastStatus, data::MsgStatus::Read);
    EXPECT_EQ(p->lastFlags, data::kEdited | data::kRevoked);
    EXPECT_EQ(p->lastSender, "");  // 1:1: no author line
    EXPECT_EQ(p->mutedUntil, 0);
}

// A call later than the last message is the chat's latest event; an older one is not.
TEST(Queries, LastCall)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO chats (id, jid, last_msg, last_ts) VALUES (1, '1@s.whatsapp.net', 100, 5000);"
              "INSERT INTO messages (id, chat, wa_id, from_me, ts, type, text, status) VALUES (100, 1, 'A', 1, 5000, 0, 'hi', 4);"
              "INSERT INTO calls (wa_id, chat, from_me, video, ts, result) VALUES ('c1', 1, 0, 1, 4000, 1), ('c2', 1, 0, 0, 7000, 0);"
              "INSERT INTO chats (id, jid, last_msg, last_ts) VALUES (2, '2@s.whatsapp.net', 101, 9000);"
              "INSERT INTO messages (id, chat, wa_id, from_me, ts, type, text, status) VALUES (101, 2, 'B', 0, 9000, 0, 'yo', 3);"
              "INSERT INTO calls (wa_id, chat, from_me, ts, result) VALUES ('c3', 2, 1, 8000, 3);"
              "INSERT INTO chats (id, jid) VALUES (3, '3@s.whatsapp.net');"
              "INSERT INTO calls (wa_id, chat, from_me, ts, result) VALUES ('c4', 3, 1, 6000, 3);");
    Conn conn(dir.file("sup.db"));
    const data::ChatsResult r = chats(conn.db);
    const data::ChatRow *a = find(r, 1);
    ASSERT_NE(a, nullptr);
    EXPECT_TRUE(a->lastIsCall);
    EXPECT_EQ(a->lastTs, 7000);
    EXPECT_FALSE(a->lastFromMe);
    EXPECT_FALSE(a->callVideo);
    EXPECT_EQ(a->callResult, data::CallResult::Missed);
    const data::ChatRow *b = find(r, 2);
    ASSERT_NE(b, nullptr);
    EXPECT_FALSE(b->lastIsCall);
    EXPECT_EQ(b->lastText, "yo");
    const data::ChatRow *c = find(r, 3);  // only a call: listed by it
    ASSERT_NE(c, nullptr);
    EXPECT_TRUE(c->lastIsCall);
    EXPECT_EQ(c->lastTs, 6000);
    EXPECT_EQ(c->callResult, data::CallResult::Cancelled);
}

TEST(Search, FtsQueryQuotesPrefixesAndFoldsYo)
{
    EXPECT_EQ(data::ftsQuery("  hello   wor "), "\"hello\"* \"wor\"*");
    EXPECT_EQ(data::ftsQuery("say \"hi\""), "\"say\"* \"\"\"hi\"\"\"*");
    EXPECT_EQ(data::ftsQuery("\xD0\x81\xD1\x91"), "\"\xD0\x95\xD0\xB5\"*");
    EXPECT_EQ(data::ftsQuery(" "), "");
}

TEST(Search, FindsEveryWordNewestFirst)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO contacts (id, jid, name) VALUES (1, '1@s.whatsapp.net', 'Ann');"
              "INSERT INTO chats (id, jid, kind, name) VALUES (1, 'g@g.us', 1, 'Team');"
              "INSERT INTO chats (id, jid) VALUES (2, '1@s.whatsapp.net');"
              "INSERT INTO messages (id, chat, wa_id, from_me, sender, ts, type, text) VALUES"
              " (10, 1, 'a', 0, 1, 1000, 0, 'Meeting tomorrow at noon'),"
              " (11, 2, 'b', 1, NULL, 3000, 0, 'see you at the meeting'),"
              " (12, 2, 'c', 0, NULL, 2000, 0, 'nothing here');"
              "INSERT INTO messages (id, chat, wa_id, from_me, ts, type, text, flags) VALUES"
              " (13, 2, 'd', 0, 4000, 0, 'meeting deleted', 4);");
    Conn conn(dir.file("sup.db"));
    std::vector<data::FoundMessage> found;
    std::string error;
    ASSERT_TRUE(data::searchMessages(conn.db, "meet", "", 10, &found, &error)) << error;
    ASSERT_EQ(found.size(), 2u);
    EXPECT_EQ(found[0].msgId, 11);
    EXPECT_EQ(found[0].chatTitle, "Ann");
    EXPECT_TRUE(found[0].fromMe);
    EXPECT_EQ(found[1].msgId, 10);
    EXPECT_EQ(found[1].chatTitle, "Team");
    EXPECT_EQ(found[1].senderName, "Ann");
    ASSERT_TRUE(data::searchMessages(conn.db, "meeting noon", "", 10, &found, &error)) << error;
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].msgId, 10);
    ASSERT_TRUE(data::searchMessages(conn.db, "", "", 10, &found, &error)) << error;
    EXPECT_TRUE(found.empty());
}

// Modern Metro M3: the chat's own search (its app bar's button).
TEST(Search, WithinAChat)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO chats (id, jid) VALUES (1, '1@s.whatsapp.net'), (2, '2@s.whatsapp.net');"
              "INSERT INTO messages (id, chat, wa_id, ts, type, text) VALUES"
              " (10, 1, 'a', 1000, 0, 'lunch today'), (11, 2, 'b', 2000, 0, 'lunch tomorrow');");
    Conn conn(dir.file("sup.db"));
    std::vector<data::FoundMessage> found;
    std::string error;
    ASSERT_TRUE(data::searchMessages(conn.db, "lunch", "1@s.whatsapp.net", 10, &found, &error)) << error;
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].msgId, 10);
    ASSERT_TRUE(data::searchMessages(conn.db, "lunch", "", 10, &found, &error)) << error;
    EXPECT_EQ(found.size(), 2u);
}

TEST(Stickers, FavoritesFirstThenNewestEachOnce)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO stickers (key, state, path, ts) VALUES ('f', 2, 'C:/fav.webp', 1), ('n', 0, NULL, 2);"
              "INSERT INTO stickers (key, state, path, lottie) VALUES ('l', 2, 'C:/lottie.was', 1);"
              "INSERT INTO chats (id, jid) VALUES (1, '1@s.whatsapp.net');"
              "INSERT INTO messages (id, chat, wa_id, ts, type) VALUES (1, 1, 'a', 100, 6), (2, 1, 'b', 300, 6),"
              " (3, 1, 'c', 200, 6), (4, 1, 'd', 400, 1);"
              "INSERT INTO media (msg, state, path) VALUES (1, 2, 'C:/a.webp'), (2, 2, 'C:/b.webp'), (3, 0, NULL),"
              " (4, 2, 'C:/photo.jpg');"
              "INSERT INTO messages (id, chat, wa_id, ts, type) VALUES (5, 1, 'e', 500, 6);"
              "INSERT INTO media (msg, state, path) VALUES (5, 2, 'C:/fav.webp');");
    Conn conn(dir.file("sup.db"));
    std::vector<std::string> paths;
    std::string error;
    ASSERT_TRUE(data::readStickers(conn.db, 10, &paths, &error)) << error;
    ASSERT_EQ(paths.size(), 3u);
    EXPECT_EQ(paths[0], "C:/fav.webp");
    EXPECT_EQ(paths[1], "C:/b.webp");
    EXPECT_EQ(paths[2], "C:/a.webp");
    ASSERT_TRUE(data::readStickers(conn.db, 1, &paths, &error)) << error;
    EXPECT_EQ(paths.size(), 1u);
}

TEST(Statuses, OwnChatNotListedNewestFirstSinceADay)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO contacts (id, jid, name) VALUES (1, '1@s.whatsapp.net', 'Ann');"
              "INSERT INTO chats (id, jid, kind, last_msg, last_ts) VALUES (1, 'status@broadcast', 2, 12, 3000);"
              "INSERT INTO messages (id, chat, wa_id, from_me, sender, ts, type, text) VALUES"
              " (10, 1, 'a', 0, 1, 500, 0, 'old'), (11, 1, 'b', 0, 1, 2000, 0, 'hello'), (12, 1, 'c', 1, NULL, 3000, 1, 'me');"
              "INSERT INTO media (msg, state, path) VALUES (12, 2, 'C:/p.jpg');");
    Conn conn(dir.file("sup.db"));
    EXPECT_TRUE(chats(conn.db).rows.empty());
    std::vector<data::StatusRow> rows;
    std::string error;
    ASSERT_TRUE(data::readStatuses(conn.db, 1000, &rows, &error)) << error;
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows[0].msgId, 12);
    EXPECT_TRUE(rows[0].senderJid.empty());  // ours
    EXPECT_EQ(rows[0].type, data::MsgType::Image);
    EXPECT_EQ(rows[0].mediaPath, "C:/p.jpg");
    EXPECT_EQ(rows[1].senderName, "Ann");
    EXPECT_EQ(rows[1].text, "hello");
}

TEST(Queries, TitleFallback)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO contacts (id, jid, name, notify) VALUES (1, '1@s.whatsapp.net', 'Contact', 'Push');"
              "INSERT INTO contacts (id, jid, notify) VALUES (2, '2@s.whatsapp.net', 'Push');"
              "INSERT INTO contacts (id, jid, name) VALUES (3, '3@s.whatsapp.net', '');"
              "INSERT INTO chats (id, jid, name) VALUES (1, '1@s.whatsapp.net', 'Chat');"
              "INSERT INTO chats (id, jid, name) VALUES (2, '2@s.whatsapp.net', 'Chat');"
              "INSERT INTO chats (id, jid) VALUES (3, '3@s.whatsapp.net');"
              "INSERT INTO chats (id, jid) VALUES (4, '79001234567@s.whatsapp.net');"
              "INSERT INTO chats (id, jid) VALUES (5, '12345@lid');"
              "INSERT INTO chats (id, jid, kind) VALUES (6, '120363@g.us', 1);"
              "INSERT INTO chats (id, jid, kind, name) VALUES (7, '120364@g.us', 1, 'Subject');"
              // a group message from a sender with no name: the number
              "INSERT INTO contacts (id, jid) VALUES (8, '79007654321@s.whatsapp.net');"
              "INSERT INTO messages (id, chat, wa_id, sender, ts, text) VALUES (1, 7, 'A', 8, 1, 'x');"
              "UPDATE chats SET last_msg = 1, last_ts = 1 WHERE id = 7;");
    Conn conn(dir.file("sup.db"));
    const data::ChatsResult r = chats(conn.db);
    EXPECT_EQ(find(r, 1)->title, "Contact");  // the contact's name over the chat's
    EXPECT_EQ(find(r, 2)->title, "Chat");     // then the chat's
    EXPECT_EQ(find(r, 3)->title, "+3");       // an empty name is none
    EXPECT_EQ(find(r, 4)->title, "+79001234567");
    EXPECT_EQ(find(r, 5)->title, "12345");
    EXPECT_EQ(find(r, 6)->title, "120363");   // a group without a subject
    EXPECT_EQ(find(r, 7)->title, "Subject");
    EXPECT_EQ(find(r, 7)->lastSender, "+79007654321");
    EXPECT_FALSE(find(r, 6)->hasLast);
}

TEST(Queries, NotifyWhenNoNames)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO contacts (id, jid, notify) VALUES (1, '1@s.whatsapp.net', 'Push');"
              "INSERT INTO chats (id, jid) VALUES (1, '1@s.whatsapp.net');");
    Conn conn(dir.file("sup.db"));
    EXPECT_EQ(find(chats(conn.db), 1)->title, "Push");
}

TEST(Queries, SinceSeqAndGone)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO chats (id, jid, seq) VALUES (1, 'a@s.whatsapp.net', 3);"
              "INSERT INTO chats (id, jid, seq) VALUES (2, 'b@s.whatsapp.net', 6);"
              "INSERT INTO chats (id, jid, seq) VALUES (3, 'c@s.whatsapp.net', 2);");
    Conn conn(dir.file("sup.db"));
    data::ChatsResult r = chats(conn.db, 5);
    EXPECT_FALSE(r.full);
    ASSERT_EQ(r.rows.size(), 1u);
    EXPECT_EQ(r.rows[0].id, 2);

    r = chats(conn.db, 5, {3, 99});  // 3 hinted, 99 deleted meanwhile
    ASSERT_EQ(r.rows.size(), 2u);
    EXPECT_NE(find(r, 2), nullptr);
    EXPECT_NE(find(r, 3), nullptr);
    EXPECT_EQ(r.gone, std::vector<int64_t>(1, 99));
}

TEST(Queries, ReadOnly)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("UPDATE meta SET value = 1 WHERE key = 'epoch';"
              "INSERT INTO contacts (id, jid, name, seq) VALUES (1, '1@s.whatsapp.net', 'bob', 4);"
              "INSERT INTO contacts (id, jid, name, seq) VALUES (2, '2@s.whatsapp.net', 'Alice', 9);"
              "INSERT INTO contacts (id, jid, name, seq) VALUES (3, '3@s.whatsapp.net', '', 2);"
              "INSERT INTO contacts (id, jid, seq) VALUES (4, '4@s.whatsapp.net', 3);"
              "INSERT INTO contacts (id, jid, name, seq) VALUES (5, '120363@g.us', 'Group', 5);"
              "INSERT INTO contacts (id, jid, name, seq) VALUES (6, '12345@lid', 'Lid', 6);");
    Conn conn(dir.file("sup.db"));
    char *err = nullptr;
    EXPECT_NE(sqlite3_exec(conn.db, "INSERT INTO chats (jid) VALUES ('x')", nullptr, nullptr, &err), SQLITE_OK);
    sqlite3_free(err);

    data::ContactsResult contacts;
    std::string error;
    ASSERT_TRUE(data::readContacts(conn.db, -1, -1, &contacts, &error)) << error;
    EXPECT_TRUE(contacts.changed);
    ASSERT_EQ(contacts.rows.size(), 2u);  // named people only
    EXPECT_EQ(contacts.rows[0].name, "Alice");
    EXPECT_EQ(contacts.rows[0].jid, "2@s.whatsapp.net");
    EXPECT_EQ(contacts.rows[1].name, "bob");
    EXPECT_EQ(contacts.seq, 9);
    EXPECT_EQ(contacts.epoch, 1);
}

TEST(Queries, ContactsUnchangedReadsNoRows)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("UPDATE meta SET value = 1 WHERE key = 'epoch';"
              "INSERT INTO contacts (id, jid, name, seq) VALUES (1, '1@s.whatsapp.net', 'Ann', 4);");
    Conn conn(dir.file("sup.db"));
    data::ContactsResult contacts;
    std::string error;
    ASSERT_TRUE(data::readContacts(conn.db, 1, 4, &contacts, &error)) << error;
    EXPECT_FALSE(contacts.changed);  // a history sync's Changed: no contact moved
    EXPECT_TRUE(contacts.rows.empty());

    ASSERT_TRUE(data::readContacts(conn.db, 0, 4, &contacts, &error)) << error;
    EXPECT_TRUE(contacts.changed);  // another epoch: a logout wiped them meanwhile
    EXPECT_EQ(contacts.rows.size(), 1u);
}

TEST(Queries, Avatar)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO contacts (id, jid, avatar_id, avatar_path) VALUES (1, 'a@s.whatsapp.net', '42', '/x/a.jpg');"
              "INSERT INTO contacts (id, jid, avatar_id) VALUES (2, '120363@g.us', '');"  // asked: no picture
              "INSERT INTO chats (id, jid) VALUES (1, 'a@s.whatsapp.net');"
              "INSERT INTO chats (id, jid, kind) VALUES (2, '120363@g.us', 1);"
              "INSERT INTO chats (id, jid) VALUES (3, 'b@s.whatsapp.net');");  // never asked
    Conn conn(dir.file("sup.db"));
    const data::ChatsResult r = chats(conn.db);
    EXPECT_EQ(find(r, 1)->avatarPath, "/x/a.jpg");
    EXPECT_TRUE(find(r, 1)->avatarKnown);
    EXPECT_EQ(find(r, 2)->avatarPath, "");
    EXPECT_TRUE(find(r, 2)->avatarKnown);
    EXPECT_EQ(find(r, 3)->avatarPath, "");
    EXPECT_FALSE(find(r, 3)->avatarKnown);
}

// ---- a chat's messages (plan U3, task 1) ------------------------------------

namespace {

data::MessagesResult msgs(sqlite3 *conn, const std::string &jid, int64_t beforeTs = -1, int64_t beforeId = -1,
                          int limit = 50)
{
    data::MessagesResult r;
    std::string error;
    EXPECT_TRUE(data::readMessages(conn, jid, beforeTs, beforeId, limit, &r, &error)) << error;
    return r;
}

const data::MessageRow *findMsg(const data::MessagesResult &r, int64_t id)
{
    for (const auto &row : r.rows)
        if (row.id == id) return &row;
    return nullptr;
}

} // namespace

// SupRT: the chat's calls among its messages - in the page's span, sorted in,
// ids negative; a page full of messages leaves older calls to the next page;
// a call written since a seq comes as a change.
TEST(Messages, CallsAmongMessages)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("UPDATE meta SET value = 9 WHERE key = 'seq';"
              "INSERT INTO chats (id, jid) VALUES (1, 'a@s.whatsapp.net');"
              "INSERT INTO messages (id, chat, wa_id, from_me, ts, text) VALUES (1, 1, 'A', 0, 1000, 'one');"
              "INSERT INTO messages (id, chat, wa_id, from_me, ts, text) VALUES (2, 1, 'B', 1, 3000, 'two');"
              "INSERT INTO messages (id, chat, wa_id, from_me, ts, text) VALUES (3, 1, 'C', 0, 5000, 'three');"
              "INSERT INTO calls (id, wa_id, chat, from_me, video, ts, duration, result, seq) VALUES"
              " (7, 'k0', 1, 1, 0, 500, 0, 3, 1), (8, 'k1', 1, 0, 1, 4000, 95, 1, 2), (9, 'k2', 1, 0, 0, 6000, 0, 0, 9);"
              "INSERT INTO chats (id, jid) VALUES (2, 'b@s.whatsapp.net');"
              "INSERT INTO calls (id, wa_id, chat, ts, seq) VALUES (10, 'k3', 2, 4500, 3);");
    Conn conn(dir.file("sup.db"));

    data::MessagesResult all = msgs(conn.db, "a@s.whatsapp.net");
    ASSERT_EQ(all.rows.size(), 6u);  // everything: the start is reached, so the oldest call too
    const int64_t order[] = {-7, 1, 2, -8, 3, -9};
    for (size_t i = 0; i < 6; ++i)
        EXPECT_EQ(all.rows[i].id, order[i]) << i;
    const data::MessageRow &answered = all.rows[3];
    EXPECT_TRUE(answered.call);
    EXPECT_TRUE(answered.callVideo);
    EXPECT_FALSE(answered.fromMe);
    EXPECT_EQ(answered.callResult, data::CallResult::Answered);
    EXPECT_EQ(answered.duration, 95);

    // The two newest messages: the calls from the older of them on, no further.
    data::MessagesResult page = msgs(conn.db, "a@s.whatsapp.net", -1, -1, 2);
    EXPECT_FALSE(page.reachedStart);
    ASSERT_EQ(page.rows.size(), 4u);
    EXPECT_EQ(page.rows[0].id, 2);
    EXPECT_EQ(page.rows[1].id, -8);
    EXPECT_EQ(page.rows[3].id, -9);
    // The page before it: its message and the call older than everything.
    data::MessagesResult older = msgs(conn.db, "a@s.whatsapp.net", 3000, 2, 2);
    EXPECT_TRUE(older.reachedStart);
    ASSERT_EQ(older.rows.size(), 2u);
    EXPECT_EQ(older.rows[0].id, -7);
    EXPECT_EQ(older.rows[1].id, 1);

    data::MessagesResult changed;
    std::string error;
    ASSERT_TRUE(data::readChangedMessages(conn.db, "a@s.whatsapp.net", 5, &changed, &error)) << error;
    ASSERT_EQ(changed.rows.size(), 1u);  // the missed call only: no message has a seq past 5
    EXPECT_EQ(changed.rows[0].id, -9);
    EXPECT_EQ(changed.rows[0].callResult, data::CallResult::Missed);
}

TEST(Messages, LatestOldestFirstWithoutHidden)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("UPDATE meta SET value = 9 WHERE key = 'seq';"
              "INSERT INTO chats (id, jid) VALUES (1, 'a@s.whatsapp.net');"
              "INSERT INTO messages (id, chat, wa_id, from_me, ts, text) VALUES (1, 1, 'A', 1, 3000, 'third');"
              "INSERT INTO messages (id, chat, wa_id, from_me, ts, text, flags) VALUES (2, 1, 'B', 1, 2000, 'hidden', 1);"
              "INSERT INTO messages (id, chat, wa_id, from_me, ts, text) VALUES (3, 1, 'C', 0, 1000, 'first');");
    Conn conn(dir.file("sup.db"));
    const data::MessagesResult r = msgs(conn.db, "a@s.whatsapp.net");
    EXPECT_EQ(r.chatId, 1);
    EXPECT_EQ(r.seq, 9);
    EXPECT_EQ(r.kind, data::ChatKind::User);
    EXPECT_TRUE(r.reachedStart);
    ASSERT_EQ(r.rows.size(), 2u);
    EXPECT_EQ(r.rows[0].id, 3);
    EXPECT_EQ(r.rows[0].text, "first");
    EXPECT_FALSE(r.rows[0].fromMe);
    EXPECT_EQ(r.rows[1].id, 1);
    EXPECT_EQ(r.rows[1].ts, 3000);

    const data::MessagesResult none = msgs(conn.db, "nobody@s.whatsapp.net");
    EXPECT_EQ(none.chatId, 0);
    EXPECT_TRUE(none.rows.empty());
}

TEST(Messages, OlderPagesByTsAndId)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO chats (id, jid) VALUES (1, 'a@s.whatsapp.net');");
    for (int i = 1; i <= 60; ++i)
        core.exec(("INSERT INTO messages (id, chat, wa_id, ts) VALUES (" + std::to_string(i) + ", 1, 'W" +
                   std::to_string(i) + "', 5000);").c_str());
    Conn conn(dir.file("sup.db"));
    const data::MessagesResult page = msgs(conn.db, "a@s.whatsapp.net");
    ASSERT_EQ(page.rows.size(), 50u);
    EXPECT_FALSE(page.reachedStart);
    EXPECT_EQ(page.rows.front().id, 11);
    EXPECT_EQ(page.rows.back().id, 60);
    const data::MessagesResult older = msgs(conn.db, "a@s.whatsapp.net", page.rows[0].ts, page.rows[0].id);
    ASSERT_EQ(older.rows.size(), 10u);
    EXPECT_TRUE(older.reachedStart);
    EXPECT_EQ(older.rows.front().id, 1);
    EXPECT_EQ(older.rows.back().id, 10);
}

// Modern Metro M3: a quote's tap or a search reads everything from the message
// down to the window's oldest in one go, the calls between sorted in.
namespace {

struct DownTo {
    bool ok = false;
    bool within = false;
    data::MessagesResult r;
};

DownTo downTo(sqlite3 *conn, int64_t target, int64_t beforeTs, int64_t beforeId, int maxCount)
{
    DownTo d;
    std::string error;
    d.ok = data::readMessagesDownTo(conn, "a@s.whatsapp.net", target, beforeTs, beforeId, maxCount, &d.r, &d.within,
                                    &error);
    EXPECT_TRUE(d.ok) << error;
    return d;
}

void tenMessages(CoreDb &core)
{
    core.exec("INSERT INTO chats (id, jid) VALUES (1, 'a@s.whatsapp.net'), (2, 'b@s.whatsapp.net');"
              "INSERT INTO messages (id, chat, wa_id, ts) VALUES (99, 2, 'X', 500);"
              "INSERT INTO calls (id, wa_id, chat, ts, seq) VALUES (5, 'k', 1, 4500, 1);");
    for (int i = 1; i <= 10; ++i)
        core.exec(("INSERT INTO messages (id, chat, wa_id, ts) VALUES (" + std::to_string(i) + ", 1, 'M" +
                   std::to_string(i) + "', " + std::to_string(i * 1000) + ");").c_str());
}

} // namespace

TEST(Messages, DownToTheTarget)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    tenMessages(core);
    Conn conn(dir.file("sup.db"));
    const DownTo d = downTo(conn.db, 3, 8000, 8, 100);
    ASSERT_TRUE(d.within);
    EXPECT_FALSE(d.r.reachedStart);
    const int64_t order[] = {3, 4, -5, 5, 6, 7};
    ASSERT_EQ(d.r.rows.size(), 6u);
    for (size_t i = 0; i < 6; ++i)
        EXPECT_EQ(d.r.rows[i].id, order[i]) << i;
    EXPECT_TRUE(downTo(conn.db, 1, 8000, 8, 100).r.reachedStart);
}

TEST(Messages, DownToTooFarOrElsewhere)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    tenMessages(core);
    Conn conn(dir.file("sup.db"));
    DownTo d = downTo(conn.db, 3, 8000, 8, 3);
    EXPECT_FALSE(d.within);
    EXPECT_TRUE(d.r.rows.empty());
    d = downTo(conn.db, 99, 8000, 8, 100);  // another chat's message
    EXPECT_FALSE(d.within);
    EXPECT_TRUE(d.r.rows.empty());
}

TEST(Messages, DaysOfAChat)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    const int64_t day = 86400000;
    core.exec("INSERT INTO chats (id, jid) VALUES (1, 'a@s.whatsapp.net'), (2, 'b@s.whatsapp.net');");
    // Day 10: two messages, the first by ts; day 11: one, and a hidden one on day 12.
    // In UTC+3 the one at 22:00 UTC of day 11 is day 12's.
    const std::string at[] = {
        "(5, 1, 'A', " + std::to_string(10 * day + 7200000) + ", 0)",
        "(4, 1, 'B', " + std::to_string(10 * day + 3600000) + ", 0)",
        "(6, 1, 'C', " + std::to_string(11 * day + 22 * 3600000LL) + ", 0)",
        "(7, 1, 'D', " + std::to_string(12 * day + 3600000) + ", 1)",
        "(8, 2, 'E', " + std::to_string(13 * day) + ", 0)"};
    for (const std::string &v : at)
        core.exec(("INSERT INTO messages (id, chat, wa_id, ts, flags) VALUES " + v + ";").c_str());
    Conn conn(dir.file("sup.db"));
    std::vector<data::MessageDay> days;
    std::string error;
    ASSERT_TRUE(data::readMessageDays(conn.db, "a@s.whatsapp.net", 0, &days, &error)) << error;
    ASSERT_EQ(days.size(), 2u);
    EXPECT_EQ(days[0].day, 10);
    EXPECT_EQ(days[0].firstId, 4);
    EXPECT_EQ(days[0].count, 2);
    EXPECT_EQ(days[1].day, 11);
    EXPECT_EQ(days[1].firstId, 6);
    ASSERT_TRUE(data::readMessageDays(conn.db, "a@s.whatsapp.net", 3 * 3600000, &days, &error)) << error;
    ASSERT_EQ(days.size(), 2u);
    EXPECT_EQ(days[1].day, 12);
    ASSERT_TRUE(data::readMessageDays(conn.db, "nobody@s.whatsapp.net", 0, &days, &error)) << error;
    EXPECT_TRUE(days.empty());
}

TEST(Messages, AlbumIsRead)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO chats (id, jid) VALUES (1, 'a@s.whatsapp.net');"
              "INSERT INTO messages (id, chat, wa_id, ts, type, album) VALUES (1, 1, 'P', 1000, 1, 'ALB');"
              "INSERT INTO messages (id, chat, wa_id, ts, type) VALUES (2, 1, 'Q', 2000, 1);");
    Conn conn(dir.file("sup.db"));
    const data::MessagesResult r = msgs(conn.db, "a@s.whatsapp.net");
    ASSERT_EQ(r.rows.size(), 2u);
    EXPECT_EQ(r.rows[0].album, "ALB");
    EXPECT_EQ(r.rows[1].album, "");
}

TEST(Messages, GroupSenderAndRead)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO contacts (id, jid, name) VALUES (1, '1@s.whatsapp.net', 'Ann');"
              "INSERT INTO contacts (id, jid, notify) VALUES (2, '2@s.whatsapp.net', 'Bob');"
              "INSERT INTO contacts (id, jid) VALUES (3, '79001234567@s.whatsapp.net');"
              "INSERT INTO chats (id, jid, kind) VALUES (1, 'g@g.us', 1);"
              "INSERT INTO members (chat, contact) VALUES (1, 1), (1, 2), (1, 3);"
              "INSERT INTO messages (id, chat, wa_id, from_me, ts, status) VALUES (1, 1, 'A', 1, 1000, 4);"
              "INSERT INTO receipts (msg, contact, status, ts) VALUES (1, 1, 4, 1100);"
              "INSERT INTO messages (id, chat, wa_id, sender, ts) VALUES (2, 1, 'B', 1, 2000);"
              "INSERT INTO messages (id, chat, wa_id, sender, ts) VALUES (3, 1, 'C', 2, 3000);"
              "INSERT INTO messages (id, chat, wa_id, sender, ts) VALUES (4, 1, 'D', 3, 4000);");
    Conn conn(dir.file("sup.db"));
    const data::MessagesResult r = msgs(conn.db, "g@g.us");
    EXPECT_EQ(r.kind, data::ChatKind::Group);
    ASSERT_EQ(r.rows.size(), 4u);
    EXPECT_EQ(findMsg(r, 1)->status, data::MsgStatus::Delivered);  // one of two others read it
    EXPECT_EQ(findMsg(r, 1)->senderJid, "");
    EXPECT_EQ(findMsg(r, 2)->senderName, "Ann");
    EXPECT_EQ(findMsg(r, 2)->senderJid, "1@s.whatsapp.net");
    EXPECT_EQ(findMsg(r, 3)->senderName, "Bob");
    EXPECT_EQ(findMsg(r, 4)->senderName, "");
    EXPECT_EQ(findMsg(r, 4)->senderJid, "79001234567@s.whatsapp.net");
}

TEST(Messages, MediaQuoteReactions)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO contacts (id, jid, name) VALUES (1, '1@s.whatsapp.net', 'Ann');"
              "INSERT INTO contacts (id, jid) VALUES (2, '2@s.whatsapp.net');"
              "INSERT INTO chats (id, jid) VALUES (1, '1@s.whatsapp.net');"
              "INSERT INTO messages (id, chat, wa_id, sender, ts, type, text) VALUES (1, 1, 'Q', 1, 1000, 0, 'question');"
              "INSERT INTO messages (id, chat, wa_id, from_me, ts, type, text, quoted_wa_id) VALUES"
              " (2, 1, 'R', 1, 2000, 1, 'look', 'Q');"
              "INSERT INTO media (msg, mime, size, width, height, duration, state, path) VALUES"
              " (2, 'image/jpeg', 12345, 640, 480, 12, 2, 'C:/x/p.jpg');"
              "INSERT INTO reactions (msg, sender, emoji, ts) VALUES"
              " (2, 1, '\xF0\x9F\x91\x8D', 1), (2, 2, '\xF0\x9F\x91\x8D', 2), (2, 0, '\xE2\x9D\xA4', 3);"
              "INSERT INTO messages (id, chat, wa_id, from_me, ts, text, quoted_wa_id, quoted_text, quoted_sender) VALUES"
              " (3, 1, 'S', 1, 3000, 'later', 'GONE', 'old one', '2@s.whatsapp.net');");
    Conn conn(dir.file("sup.db"));
    const data::MessagesResult r = msgs(conn.db, "1@s.whatsapp.net");
    const data::MessageRow *m = findMsg(r, 2);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->type, data::MsgType::Image);
    EXPECT_TRUE(m->hasMedia);
    EXPECT_EQ(m->mediaState, data::MediaState::Done);
    EXPECT_EQ(m->mediaPath, "C:/x/p.jpg");
    EXPECT_EQ(m->mime, "image/jpeg");
    EXPECT_EQ(m->width, 640);
    EXPECT_EQ(m->height, 480);
    EXPECT_EQ(m->duration, 12);
    EXPECT_EQ(m->size, 12345);
    EXPECT_TRUE(m->hasQuote);
    EXPECT_EQ(m->quotedId, 1);
    EXPECT_FALSE(m->quotedFromMe);
    EXPECT_EQ(m->quotedText, "question");
    EXPECT_EQ(m->quotedSenderName, "Ann");
    EXPECT_EQ(m->reactions, "\xF0\x9F\x91\x8D 2  \xE2\x9D\xA4");
    EXPECT_FALSE(findMsg(r, 1)->hasMedia);
    EXPECT_FALSE(findMsg(r, 1)->hasQuote);

    const data::MessageRow *later = findMsg(r, 3);  // its quote is not stored: what the reply carried
    ASSERT_NE(later, nullptr);
    EXPECT_TRUE(later->hasQuote);
    EXPECT_EQ(later->quotedId, 0);
    EXPECT_EQ(later->quotedText, "old one");
    EXPECT_EQ(later->quotedSenderJid, "2@s.whatsapp.net");
    EXPECT_EQ(later->quotedSenderName, "");
}

TEST(Messages, ChangedIncludesHidden)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("UPDATE meta SET value = 7 WHERE key = 'seq';"
              "INSERT INTO chats (id, jid) VALUES (1, 'a@s.whatsapp.net');"
              "INSERT INTO messages (id, chat, wa_id, ts, seq) VALUES (1, 1, 'A', 1000, 3);"
              "INSERT INTO messages (id, chat, wa_id, ts, seq, flags) VALUES (2, 1, 'B', 2000, 6, 1);"
              "INSERT INTO messages (id, chat, wa_id, ts, seq) VALUES (3, 1, 'C', 3000, 7);");
    Conn conn(dir.file("sup.db"));
    data::MessagesResult r;
    std::string error;
    ASSERT_TRUE(data::readChangedMessages(conn.db, "a@s.whatsapp.net", 5, &r, &error)) << error;
    EXPECT_EQ(r.seq, 7);
    EXPECT_EQ(r.chatId, 1);
    ASSERT_EQ(r.rows.size(), 2u);
    EXPECT_EQ(r.rows[0].id, 2);
    EXPECT_TRUE(r.rows[0].flags & data::kHidden);
    EXPECT_EQ(r.rows[1].id, 3);
}

TEST(ChatHeader, GroupMembersAndMe)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO contacts (id, jid, name) VALUES (1, '1@s.whatsapp.net', 'Anna');"
              "INSERT INTO contacts (id, jid) VALUES (2, '79001234567@s.whatsapp.net');"
              "INSERT INTO contacts (id, jid, name) VALUES (3, 'me@s.whatsapp.net', 'Me');"
              "INSERT INTO contacts (id, jid, avatar_id, avatar_path) VALUES (4, 'g@g.us', '1', 'C:/a.jpg');"
              "INSERT INTO chats (id, jid, kind, name) VALUES (1, 'g@g.us', 1, 'Team');"
              "INSERT INTO members (chat, contact) VALUES (1, 1), (1, 2), (1, 3);"
              "INSERT INTO chats (id, jid, kind, name) VALUES (2, 'h@g.us', 1, 'Left');"
              "INSERT INTO members (chat, contact) VALUES (2, 1);"
              "INSERT INTO chats (id, jid, kind, name) VALUES (3, 'u@g.us', 1, 'Unknown');");
    Conn conn(dir.file("sup.db"));
    data::ChatHeader h;
    std::string error;
    ASSERT_TRUE(data::readChatHeader(conn.db, "g@g.us", "me@s.whatsapp.net", &h, &error)) << error;
    EXPECT_EQ(h.chatId, 1);
    EXPECT_EQ(h.kind, data::ChatKind::Group);
    EXPECT_EQ(h.title, "Team");
    EXPECT_EQ(h.avatarPath, "C:/a.jpg");
    EXPECT_TRUE(h.avatarKnown);
    ASSERT_EQ(h.members.size(), 2u);
    EXPECT_EQ(h.members[0], "+79001234567");
    EXPECT_EQ(h.members[1], "Anna");
    EXPECT_TRUE(h.member);
    EXPECT_EQ(h.memberCount, 3);

    // State.me is our device's JID (creds.me.id); members are stored without the device.
    ASSERT_TRUE(data::readChatHeader(conn.db, "g@g.us", "me:29@s.whatsapp.net", &h, &error)) << error;
    EXPECT_TRUE(h.member);
    EXPECT_EQ(h.members.size(), 2u);

    ASSERT_TRUE(data::readChatHeader(conn.db, "h@g.us", "me@s.whatsapp.net", &h, &error)) << error;
    EXPECT_FALSE(h.member);
    ASSERT_TRUE(data::readChatHeader(conn.db, "u@g.us", "me@s.whatsapp.net", &h, &error)) << error;
    EXPECT_TRUE(h.member);  // no members known yet
    EXPECT_TRUE(h.members.empty());
    ASSERT_TRUE(data::readChatHeader(conn.db, "x@s.whatsapp.net", "me@s.whatsapp.net", &h, &error)) << error;
    EXPECT_EQ(h.chatId, 0);
}

// ---- the info pages (plan U4 task 1; Sup's groupInfo) ---------------------------

TEST(Info, ContactWithChat)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO contacts (id, jid, name, notify, avatar_path) VALUES (1, 'a@s.whatsapp.net', 'Anna', 'A', 'a.jpg');"
              "INSERT INTO chats (id, jid, muted_until) VALUES (7, 'a@s.whatsapp.net', 5);"
              "INSERT INTO messages (chat, wa_id, ts, text) VALUES (7, 'm1', 10, 'hi');");
    Conn conn(dir.file("sup.db"));
    data::ContactInfo c;
    std::string error;
    ASSERT_TRUE(data::readContactInfo(conn.db, "a@s.whatsapp.net", &c, &error)) << error;
    EXPECT_EQ(c.chatId, 7);
    EXPECT_EQ(c.jid, "a@s.whatsapp.net");
    EXPECT_EQ(c.name, "Anna");
    EXPECT_EQ(c.notify, "A");
    EXPECT_EQ(c.avatarPath, "a.jpg");
    EXPECT_EQ(c.mutedUntil, 5);
    EXPECT_TRUE(c.hasMessages);
}

TEST(Info, ContactWithoutChat)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO contacts (id, jid, name) VALUES (1, 'b@s.whatsapp.net', 'Boris');");
    Conn conn(dir.file("sup.db"));
    data::ContactInfo c;
    std::string error;
    ASSERT_TRUE(data::readContactInfo(conn.db, "b@s.whatsapp.net", &c, &error)) << error;
    EXPECT_EQ(c.chatId, 0);
    EXPECT_EQ(c.name, "Boris");
    EXPECT_FALSE(c.hasMessages);

    data::ContactInfo none;
    ASSERT_TRUE(data::readContactInfo(conn.db, "x@s.whatsapp.net", &none, &error)) << error;
    EXPECT_EQ(none.jid, "x@s.whatsapp.net");
    EXPECT_EQ(none.chatId, 0);
    EXPECT_TRUE(none.name.empty());
    EXPECT_TRUE(none.avatarPath.empty());
}

TEST(Info, GroupMembersOrderAndMe)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO contacts (id, jid, name) VALUES (1, '1@s.whatsapp.net', 'Zoe');"
              "INSERT INTO contacts (id, jid, name) VALUES (2, '2@s.whatsapp.net', 'Adam');"
              "INSERT INTO contacts (id, jid) VALUES (3, '3@s.whatsapp.net');"
              "INSERT INTO contacts (id, jid, notify) VALUES (7, '7@s.whatsapp.net', 'Pushy');"
              "INSERT INTO contacts (id, jid, name) VALUES (4, 'me@s.whatsapp.net', 'Me');"
              "INSERT INTO contacts (id, jid, name, avatar_path, avatar_id) VALUES (5, '5@s.whatsapp.net', 'Bob', 'b.jpg', 'x');"
              "INSERT INTO contacts (id, jid, avatar_path) VALUES (6, 'g@g.us', 'g.jpg');"
              "INSERT INTO chats (id, jid, kind, name, muted_until) VALUES (1, 'g@g.us', 1, 'Team', -1);"
              "INSERT INTO members (chat, contact, role) VALUES (1, 1, 0), (1, 2, 0), (1, 3, 0), (1, 4, 1), (1, 5, 2), (1, 7, 0);"
              "INSERT INTO chats (id, jid, kind, name) VALUES (2, 'h@g.us', 1, 'Left');"
              "INSERT INTO members (chat, contact) VALUES (2, 1);"
              "INSERT INTO chats (id, jid, kind, name) VALUES (3, 'u@g.us', 1, 'Unknown');");
    Conn conn(dir.file("sup.db"));
    data::GroupInfo g;
    std::string error;
    ASSERT_TRUE(data::readGroupInfo(conn.db, "g@g.us", "me@s.whatsapp.net", &g, &error)) << error;
    EXPECT_EQ(g.chatId, 1);
    EXPECT_EQ(g.subject, "Team");
    EXPECT_EQ(g.avatarPath, "g.jpg");
    EXPECT_EQ(g.mutedUntil, -1);
    ASSERT_EQ(g.members.size(), 6u);
    EXPECT_EQ(g.members[0].jid, "5@s.whatsapp.net");  // creator
    EXPECT_EQ(g.members[0].role, 2);
    EXPECT_EQ(g.members[0].avatarPath, "b.jpg");       // their picture, for the info page's rows
    EXPECT_TRUE(g.members[0].avatarKnown);
    EXPECT_FALSE(g.members[2].avatarKnown);
    EXPECT_EQ(g.members[1].jid, "me@s.whatsapp.net");  // admin
    EXPECT_TRUE(g.members[1].me);
    EXPECT_EQ(g.members[2].name, "Adam");              // named members by name
    EXPECT_EQ(g.members[3].name, "Pushy");             // the push name sorts with the names...
    EXPECT_TRUE(g.members[3].bookName.empty());        // ...but is not the address book's
    EXPECT_EQ(g.members[3].notify, "Pushy");
    EXPECT_EQ(g.members[4].name, "Zoe");
    data::GroupInfo d;
    ASSERT_TRUE(data::readGroupInfo(conn.db, "g@g.us", "me:7@s.whatsapp.net", &d, &error)) << error;
    EXPECT_TRUE(d.member);
    EXPECT_TRUE(d.members[1].me);
    EXPECT_EQ(g.members[4].bookName, "Zoe");
    EXPECT_EQ(g.members[5].jid, "3@s.whatsapp.net");   // unnamed last
    EXPECT_TRUE(g.members[5].name.empty());
    EXPECT_FALSE(g.members[2].me);
    EXPECT_TRUE(g.member);

    ASSERT_TRUE(data::readGroupInfo(conn.db, "h@g.us", "me@s.whatsapp.net", &g, &error)) << error;
    EXPECT_FALSE(g.member);
    ASSERT_TRUE(data::readGroupInfo(conn.db, "u@g.us", "me@s.whatsapp.net", &g, &error)) << error;
    EXPECT_TRUE(g.member);
    EXPECT_TRUE(g.members.empty());
}

TEST(Info, CommonGroups)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO contacts (id, jid) VALUES (1, 'a@s.whatsapp.net');"
              "INSERT INTO chats (id, jid, kind, last_ts) VALUES (1, 'g1@g.us', 1, 100), (2, 'g2@g.us', 1, 300),"
              " (3, 'g3@g.us', 1, 200);"
              "INSERT INTO members (chat, contact) VALUES (1, 1), (2, 1);");
    Conn conn(dir.file("sup.db"));
    std::vector<int64_t> ids;
    std::string error;
    ASSERT_TRUE(data::readCommonGroupIds(conn.db, "a@s.whatsapp.net", &ids, &error)) << error;
    ASSERT_EQ(ids.size(), 2u);
    EXPECT_EQ(ids[0], 2);
    EXPECT_EQ(ids[1], 1);
}

TEST(Info, WaJids)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO contacts (id, jid) VALUES (1, '1@s.whatsapp.net');"
              "INSERT INTO chats (id, jid) VALUES (1, '3@s.whatsapp.net');");
    Conn conn(dir.file("sup.db"));
    std::vector<std::string> in;
    in.push_back("3@s.whatsapp.net");
    in.push_back("2@s.whatsapp.net");
    in.push_back("1@s.whatsapp.net");
    std::vector<std::string> known;
    std::string error;
    ASSERT_TRUE(data::readWaJids(conn.db, in, &known, &error)) << error;
    ASSERT_EQ(known.size(), 2u);
    EXPECT_EQ(known[0], "3@s.whatsapp.net");
    EXPECT_EQ(known[1], "1@s.whatsapp.net");
}

// ---- a chat's media (plan U4 task 2; Sup's chatMedia) ---------------------------

TEST(Media, TypesNewestFirstNoHidden)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO contacts (id, jid, notify) VALUES (1, 'a@s.whatsapp.net', 'Ann');"
              "INSERT INTO chats (id, jid, kind) VALUES (1, 'g@g.us', 1);"
              "INSERT INTO messages (id, chat, wa_id, ts, type, text, sender) VALUES"
              " (1, 1, 'w1', 10, 0, 'hello', 1), (2, 1, 'w2', 20, 1, 'a photo', 1), (3, 1, 'w3', 30, 2, '', NULL),"
              " (4, 1, 'w4', 40, 4, '', 1);"
              "INSERT INTO messages (id, chat, wa_id, ts, type, flags) VALUES (5, 1, 'w5', 50, 1, 1), (6, 1, 'w6', 60, 2, 4);"
              "UPDATE messages SET from_me = 1 WHERE id = 3;"
              "INSERT INTO media (msg, mime, size, width, height, duration, state, path) VALUES"
              " (2, 'image/jpeg', 1000, 640, 480, 0, 2, 'C:/p.jpg'), (3, 'video/mp4', 9000, 320, 240, 12, 0, NULL),"
              " (4, 'audio/ogg', 500, 0, 0, 3, 2, 'C:/v.opus'), (5, 'image/jpeg', 1, 1, 1, 0, 2, 'x'), (6, 'video/mp4', 1, 1, 1, 1, 2, 'y');");
    Conn conn(dir.file("sup.db"));
    std::vector<data::MediaRow> rows;
    std::string error;
    ASSERT_TRUE(data::readChatMedia(conn.db, "g@g.us", 150, &rows, &error)) << error;
    ASSERT_EQ(rows.size(), 3u);
    EXPECT_EQ(rows[0].id, 4);
    EXPECT_EQ(rows[0].type, data::MsgType::Voice);
    EXPECT_EQ(rows[0].duration, 3);
    EXPECT_EQ(rows[1].id, 3);
    EXPECT_TRUE(rows[1].fromMe);
    EXPECT_EQ(rows[1].state, data::MediaState::None);
    EXPECT_TRUE(rows[1].path.empty());
    EXPECT_EQ(rows[2].id, 2);
    EXPECT_EQ(rows[2].type, data::MsgType::Image);
    EXPECT_EQ(rows[2].path, "C:/p.jpg");
    EXPECT_EQ(rows[2].state, data::MediaState::Done);
    EXPECT_EQ(rows[2].width, 640);
    EXPECT_EQ(rows[2].height, 480);
    EXPECT_EQ(rows[2].size, 1000);
    EXPECT_EQ(rows[2].caption, "a photo");
    EXPECT_EQ(rows[2].senderJid, "a@s.whatsapp.net");
    EXPECT_EQ(rows[2].senderName, "Ann");
    EXPECT_EQ(rows[2].ts, 20);
}

TEST(Media, Limit)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO chats (id, jid) VALUES (1, 'a@s.whatsapp.net');"
              "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM n WHERE i < 200)"
              " INSERT INTO messages (id, chat, wa_id, ts, type) SELECT i, 1, 'w' || i, i, 1 FROM n;"
              "INSERT INTO media (msg, state) SELECT id, 0 FROM messages;");
    Conn conn(dir.file("sup.db"));
    std::vector<data::MediaRow> rows;
    std::string error;
    ASSERT_TRUE(data::readChatMedia(conn.db, "a@s.whatsapp.net", 150, &rows, &error)) << error;
    ASSERT_EQ(rows.size(), 150u);
    EXPECT_EQ(rows[0].id, 200);
    EXPECT_EQ(rows[149].id, 51);
}

TEST(Calls, ReadNewestFirstWithNames)
{
    TempDir dir;
    CoreDb core(dir.file("sup.db"));
    core.exec("INSERT INTO contacts (id, jid, name, avatar_path, seq) VALUES (1, 'a@s.whatsapp.net', 'Ann', 'C:/a.jpg', 1);"
              "INSERT INTO chats (id, jid) VALUES (1, 'a@s.whatsapp.net');"
              "INSERT INTO chats (id, jid) VALUES (2, '79001234567@s.whatsapp.net');"
              "INSERT INTO calls (wa_id, chat, from_me, video, ts, duration, result, seq)"
              " VALUES ('c1', 1, 1, 0, 1000, 65, 1, 5), ('c2', 2, 0, 1, 3000, 0, 0, 6), ('c3', 1, 0, 0, 2000, 0, 2, 7);");
    Conn conn(dir.file("sup.db"));
    data::CallsResult r;
    std::string error;
    ASSERT_TRUE(data::readCalls(conn.db, "", -1, -1, 10, &r, &error)) << error;
    EXPECT_TRUE(r.changed);
    EXPECT_EQ(r.seq, 7);
    ASSERT_EQ(r.rows.size(), 3u);
    EXPECT_EQ(r.rows[0].jid, "79001234567@s.whatsapp.net");
    EXPECT_EQ(r.rows[0].title, "+79001234567");
    EXPECT_TRUE(r.rows[0].video);
    EXPECT_EQ(r.rows[0].result, data::CallResult::Missed);
    EXPECT_EQ(r.rows[1].ts, 2000);
    EXPECT_EQ(r.rows[1].result, data::CallResult::Rejected);
    EXPECT_EQ(r.rows[2].title, "Ann");
    EXPECT_EQ(r.rows[2].avatarPath, "C:/a.jpg");
    EXPECT_TRUE(r.rows[2].fromMe);
    EXPECT_EQ(r.rows[2].duration, 65);

    data::CallsResult same;
    ASSERT_TRUE(data::readCalls(conn.db, "", r.epoch, r.seq, 10, &same, &error)) << error;
    EXPECT_FALSE(same.changed);
    EXPECT_TRUE(same.rows.empty());

    data::CallsResult ann;
    ASSERT_TRUE(data::readCalls(conn.db, "a@s.whatsapp.net", -1, -1, 1, &ann, &error)) << error;
    ASSERT_EQ(ann.rows.size(), 1u);
    EXPECT_EQ(ann.rows[0].ts, 2000);

    // The log deleted (ClearCalls) is a change too, though a contact's seq is now the latest.
    core.exec("UPDATE contacts SET seq = 9; DELETE FROM calls;");
    data::CallsResult live;
    ASSERT_TRUE(data::readCalls(conn.db, "", -1, -1, 10, &live, &error)) << error;
    core.exec("INSERT INTO calls (wa_id, chat, ts, seq) VALUES ('c9', 1, 9000, 8);");
    data::CallsResult one;
    ASSERT_TRUE(data::readCalls(conn.db, "", live.epoch, live.seq, 10, &one, &error)) << error;
    EXPECT_TRUE(one.changed);
    core.exec("DELETE FROM calls;");
    data::CallsResult gone;
    ASSERT_TRUE(data::readCalls(conn.db, "", one.epoch, one.seq, 10, &gone, &error)) << error;
    EXPECT_TRUE(gone.changed);
    EXPECT_TRUE(gone.rows.empty());
}
