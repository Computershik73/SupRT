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
