// Sup's tst_alerts (sup/tests/tst_alerts.cpp) on googletest: which chats
// notify, and with what title, body and picture. Its visibleText test went to
// tst_common with display (phase 1, task 2).

#include <gtest/gtest.h>

#include "testutil.h"

#include "db/db.h"
#include "db/display.h"
#include "notify/alerts.h"
#include "store/records.h"
#include "store/schema.h"
#include "store/writer.h"

using namespace sup;

namespace {

const char *const A = "79001111111@s.whatsapp.net";
const char *const G = "123-456@g.us";

struct Db {
    TempDir dir;
    db::Db db{dir.file("sup.db"), db::Mode::Writer};
    int64_t seq = 0;
    Db() { store::migrate(db); }
    void apply(const store::Batch &b)
    {
        db::Transaction t(db);
        store::Txn txn(db, ++seq);
        store::apply(txn, b);
        t.commit();
    }
};

store::MsgRec msg(const std::string &chat, const std::string &id, const std::string &text,
                  const std::string &sender)
{
    store::MsgRec m;
    m.chat = chat;
    m.waId = id;
    m.sender = sender;
    m.ts = 1000;
    m.text = text;
    return m;
}

} // namespace

TEST(Alerts, oneToOne)
{
    Db d;
    store::Batch b;
    store::ContactRec c;
    c.jid = A;
    c.name = std::string("Alice");
    store::ChatRec chat;
    chat.jid = A;
    chat.unreadAdd = 2;
    b.contacts = {c};
    b.chats = {chat};
    b.messages = {msg(A, "1", "hello", A)};
    d.apply(b);
    std::vector<notify::Alert> a = notify::collect(d.db, {A}, {}, 5000);
    ASSERT_EQ(a.size(), size_t(1));
    ASSERT_EQ(a[0].title, std::string("Alice"));
    ASSERT_EQ(a[0].body, std::string("hello"));
    ASSERT_EQ(a[0].unread, int64_t(2));
    ASSERT_TRUE(!a[0].clear);
    ASSERT_EQ(a[0].avatar, std::string());  // none yet: the app's icon

    {  // the chat's picture comes with it
        db::Transaction t(d.db);
        store::Txn txn(d.db, ++d.seq);
        store::setAvatar(txn, A, "1", "/home/user/.sup/avatars/a.jpg");
        t.commit();
    }
    a = notify::collect(d.db, {A}, {}, 5000);
    ASSERT_EQ(a[0].avatar, std::string("/home/user/.sup/avatars/a.jpg"));
}

TEST(Alerts, groupShowsSender)
{
    Db d;
    store::Batch b;
    store::ChatRec chat;
    chat.jid = G;
    chat.name = std::string("Family");
    b.chats = {chat};
    b.messages = {msg(G, "1", "", "79002222222@s.whatsapp.net")};
    b.messages[0].type = 1;  // photo, no caption
    d.apply(b);
    std::vector<notify::Alert> a = notify::collect(d.db, {G}, {}, 5000);
    ASSERT_EQ(a.size(), size_t(1));  // SupRT: before a[0], which QtTest did not guard
    ASSERT_EQ(a[0].title, std::string("Family"));
    ASSERT_EQ(a[0].body, std::string("+79002222222: Photo"));
    ASSERT_EQ(a[0].unread, int64_t(1));  // no count yet: at least one
}

// Muted (until later, or forever = -1) and archived chats stay silent; so
// does a chat whose latest message is ours.
TEST(Alerts, silentChats)
{
    Db d;
    store::Batch b;
    store::ChatRec muted, forever, archived;
    muted.jid = "1@s.whatsapp.net";
    muted.mutedUntil = 9000;
    forever.jid = "2@s.whatsapp.net";
    forever.mutedUntil = -1;
    archived.jid = "3@s.whatsapp.net";
    archived.archived = true;
    b.chats = {muted, forever, archived};
    b.messages = {msg(muted.jid, "1", "x", muted.jid), msg(forever.jid, "2", "x", forever.jid),
                  msg(archived.jid, "3", "x", archived.jid), msg(A, "4", "mine", "")};
    b.messages[3].fromMe = true;
    d.apply(b);
    ASSERT_EQ(notify::collect(d.db, {muted.jid, forever.jid, archived.jid, A}, {}, 5000).size(), size_t(0));
    // A mute that ran out notifies again.
    ASSERT_EQ(notify::collect(d.db, {muted.jid}, {}, 10000).size(), size_t(1));
}

TEST(Alerts, readClears)
{
    Db d;
    std::vector<notify::Alert> a = notify::collect(d.db, {}, {A}, 0);
    ASSERT_EQ(a.size(), size_t(1));
    ASSERT_TRUE(a[0].clear);
}

TEST(Alerts, onScreenChatIsQuiet)
{
    notify::Alert a;
    a.jid = A;
    ASSERT_TRUE(!notify::shouldShow(a, true, A));  // open and in front
    ASSERT_TRUE(notify::shouldShow(a, false, A));  // open, but Sup is in the background
    ASSERT_TRUE(notify::shouldShow(a, true, G));   // another chat open
    a.clear = true;
    ASSERT_TRUE(notify::shouldShow(a, true, A));   // clears always go through
}
