// Sup's tst_records (sup/tests/tst_records.cpp) on googletest: records ->
// sup.db - upserts, unread counts, merges, wipe.

#include <gtest/gtest.h>

#include "testutil.h"

#include "db/db.h"
#include "db/types.h"
#include "store/records.h"
#include "store/schema.h"
#include "store/writer.h"
#include "types/events.h"

using namespace sup;

namespace {

// A migrated sup.db and one transaction per apply, stamped with rising seqs.
struct Fixture {
    TempDir dir;
    db::Db db{dir.file("sup.db"), db::Mode::Writer};
    int64_t seq = 0;
    Fixture() { store::migrate(db); }

    template <class F>
    void tx(F f)
    {
        db::Transaction t(db);
        store::Txn txn(db, ++seq);
        f(txn);
        t.commit();
    }
    void apply(const store::Batch &b)
    {
        tx([&](store::Txn &t) { store::apply(t, b); });
    }
    int64_t one(const char *sql)
    {
        db::Stmt s = db.prepare(sql);
        return s.step() ? s.i64(0) : -99;
    }
    std::string text(const char *sql)
    {
        db::Stmt s = db.prepare(sql);
        return s.step() ? std::string(s.text(0)) : std::string("<none>");
    }
};

store::MsgRec msg(const std::string &chat, const std::string &id, int64_t ts, const std::string &text = "hi",
                  int status = 3)
{
    store::MsgRec m;
    m.chat = chat;
    m.waId = id;
    m.sender = chat;
    m.ts = ts;
    m.text = text;
    m.status = status;
    m.proto = "raw";
    return m;
}

const char *const A = "79001111111@s.whatsapp.net";
const char *const B = "79002222222@s.whatsapp.net";

} // namespace

TEST(Records, messagesFollowIntoChats)
{
    Fixture f;
    store::Batch b;
    b.messages = {msg(A, "1", 1000), msg(A, "2", 2000, "later")};
    b.messages[1].pushName = std::string("Bob");
    f.apply(b);
    ASSERT_EQ(f.one("SELECT count(*) FROM messages"), int64_t(2));
    ASSERT_EQ(f.one("SELECT count(*) FROM message_raw"), int64_t(2));
    ASSERT_EQ(f.one("SELECT last_ts FROM chats"), int64_t(2000));
    ASSERT_EQ(f.text("SELECT m.text FROM chats c JOIN messages m ON m.id = c.last_msg"), std::string("later"));
    ASSERT_EQ(f.text("SELECT notify FROM contacts"), std::string("Bob"));
    ASSERT_EQ(f.one("SELECT seq FROM chats"), int64_t(1));

    // An older message arriving later does not become the chat's last.
    store::Batch old;
    old.messages = {msg(A, "0", 500, "earliest")};
    f.apply(old);
    ASSERT_EQ(f.one("SELECT last_ts FROM chats"), int64_t(2000));
}

// Re-delivered history and our own echoes upsert; status only rises.
TEST(Records, upsertIsIdempotent)
{
    Fixture f;
    store::Batch b;
    b.messages = {msg(A, "1", 1000, "hi", 4)};
    f.apply(b);
    b.messages[0].status = 2;
    f.apply(b);
    ASSERT_EQ(f.one("SELECT count(*) FROM messages"), int64_t(1));
    ASSERT_EQ(f.one("SELECT status FROM messages"), int64_t(4));

    // A GIF stays one when it comes again without the mark (an echo).
    b.messages[0].gif = true;
    f.apply(b);
    b.messages[0].gif = false;
    f.apply(b);
    ASSERT_EQ(f.one("SELECT flags FROM messages"), int64_t(db::Gif));
}

TEST(Records, outgoingLifecycle)
{
    Fixture f;
    f.tx([](store::Txn &t) { store::insertOutgoing(t, A, "OUT1", "hello", 5000); });
    ASSERT_EQ(f.one("SELECT status FROM messages"), int64_t(db::MsgStatus::Pending));
    ASSERT_EQ(f.one("SELECT from_me FROM messages"), int64_t(1));
    ASSERT_EQ(f.one("SELECT sender IS NULL FROM messages"), int64_t(1));

    store::Batch echo;  // baileys' own-event upsert of the same id
    echo.messages = {msg(A, "OUT1", 5000, "hello", 1)};
    echo.messages[0].fromMe = true;
    echo.messages[0].sender.clear();
    f.apply(echo);
    ASSERT_EQ(f.one("SELECT count(*) FROM messages"), int64_t(1));

    f.tx([](store::Txn &t) { store::setStatus(t, A, "OUT1", int(db::MsgStatus::Error)); });
    ASSERT_EQ(f.one("SELECT status FROM messages"), int64_t(db::MsgStatus::Error));
}

// A photo sent from the N9: pending at once, its bubble shows the local
// file (Done); our own echo later fills the details, the file stays.
TEST(Records, outgoingMediaPendingRow)
{
    Fixture f;
    store::MediaRec media;
    media.mime = "image/jpeg";
    media.size = 1234;
    media.width = 640;
    media.height = 480;
    f.tx([&](store::Txn &t) {
        store::insertOutgoingMedia(t, A, "OUT1", int(db::MsgType::Image), "кот", media, "/home/user/MyDocs/cat.jpg", 5000);
    });
    ASSERT_EQ(f.one("SELECT from_me FROM messages WHERE wa_id = 'OUT1'"), int64_t(1));
    ASSERT_EQ(f.one("SELECT status FROM messages WHERE wa_id = 'OUT1'"), int64_t(db::MsgStatus::Pending));
    ASSERT_EQ(f.one("SELECT type FROM messages WHERE wa_id = 'OUT1'"), int64_t(db::MsgType::Image));
    ASSERT_EQ(f.text("SELECT text FROM messages WHERE wa_id = 'OUT1'"), std::string("кот"));
    ASSERT_EQ(f.one("SELECT md.state FROM media md JOIN messages m ON m.id = md.msg WHERE m.wa_id = 'OUT1'"),
             int64_t(db::MediaState::Done));
    ASSERT_EQ(f.text("SELECT md.path FROM media md JOIN messages m ON m.id = md.msg WHERE m.wa_id = 'OUT1'"),
             std::string("/home/user/MyDocs/cat.jpg"));
    ASSERT_EQ(f.one("SELECT md.width FROM media md JOIN messages m ON m.id = md.msg WHERE m.wa_id = 'OUT1'"), int64_t(640));

    store::MsgRec echo = msg(A, "OUT1", 5000, "кот", int(db::MsgStatus::ServerAck));
    echo.fromMe = true;
    echo.type = int(db::MsgType::Image);
    echo.media = media;
    echo.media->size = 1300;
    store::Batch b;
    b.messages = {echo};
    f.apply(b);
    ASSERT_EQ(f.one("SELECT md.state FROM media md JOIN messages m ON m.id = md.msg WHERE m.wa_id = 'OUT1'"),
             int64_t(db::MediaState::Done));
    ASSERT_EQ(f.text("SELECT md.path FROM media md JOIN messages m ON m.id = md.msg WHERE m.wa_id = 'OUT1'"),
             std::string("/home/user/MyDocs/cat.jpg"));
    ASSERT_EQ(f.one("SELECT md.size FROM media md JOIN messages m ON m.id = md.msg WHERE m.wa_id = 'OUT1'"), int64_t(1300));
}

TEST(Records, reactionAddReplaceRemove)
{
    Fixture f;
    store::Batch b;
    b.messages = {msg(A, "M", 1)};
    f.apply(b);
    auto react = [&](const std::string &sender, const std::string &emoji, int64_t ts) {
        store::ReactionRec r;
        r.chat = A;
        r.waId = "M";
        r.sender = sender;
        r.emoji = emoji;
        r.ts = ts;
        store::Batch rb;
        rb.reactions = {r};
        f.apply(rb);
    };
    react(B, "👍", 10);
    react("", "❤", 11);  // ours
    ASSERT_EQ(f.one("SELECT count(*) FROM reactions"), int64_t(2));
    react(B, "😂", 12);  // replaces
    ASSERT_EQ(f.text("SELECT r.emoji FROM reactions r JOIN contacts c ON c.id = r.sender WHERE c.jid = '79002222222@s.whatsapp.net'"),
             std::string("😂"));
    react(B, "👍", 5);   // older than what is stored: ignored
    ASSERT_EQ(f.text("SELECT r.emoji FROM reactions r JOIN contacts c ON c.id = r.sender WHERE c.jid = '79002222222@s.whatsapp.net'"),
             std::string("😂"));
    react(B, "", 13);    // removed
    ASSERT_EQ(f.one("SELECT count(*) FROM reactions"), int64_t(1));
    ASSERT_EQ(f.one("SELECT sender FROM reactions"), int64_t(0));
    // The message changes with its reactions (the open chat catches up by seq).
    ASSERT_EQ(f.one("SELECT seq FROM messages WHERE wa_id = 'M'"), f.seq);
}

TEST(Records, reactionsGoWithTheirChat)
{
    Fixture f;
    store::Batch b;
    b.messages = {msg(A, "M", 1), msg(B, "N", 2)};
    b.reactions = {{A, "M", B, "👍", 1}, {B, "N", A, "👍", 1}};
    b.receipts = {{A, "M", B, int(db::MsgStatus::Read), 1}};
    f.apply(b);
    ASSERT_EQ(f.one("SELECT count(*) FROM reactions"), int64_t(2));
    store::Batch del;
    del.deletedChats = {A};
    f.apply(del);
    ASSERT_EQ(f.one("SELECT count(*) FROM reactions"), int64_t(1));
    ASSERT_EQ(f.one("SELECT count(*) FROM receipts"), int64_t(0));
    f.tx([](store::Txn &t) { store::wipe(t); });
    ASSERT_EQ(f.one("SELECT count(*) FROM reactions"), int64_t(0));
}

TEST(Records, receiptOnlyRises)
{
    Fixture f;
    store::Batch b;
    b.messages = {msg(A, "M", 1)};
    f.apply(b);
    auto receipt = [&](int status, int64_t ts) {
        store::ReceiptRec r;
        r.chat = A;
        r.waId = "M";
        r.contact = B;
        r.status = status;
        r.ts = ts;
        store::Batch rb;
        rb.receipts = {r};
        f.apply(rb);
    };
    receipt(int(db::MsgStatus::Read), 20);
    receipt(int(db::MsgStatus::Delivered), 10);  // late delivery receipt
    ASSERT_EQ(f.one("SELECT status FROM receipts"), int64_t(db::MsgStatus::Read));
    ASSERT_EQ(f.one("SELECT ts FROM receipts"), int64_t(20));
    ASSERT_EQ(f.one("SELECT seq FROM messages WHERE wa_id = 'M'"), f.seq - 1);  // no change: no stamp
}

TEST(Records, unreadCounts)
{
    Fixture f;
    store::ChatRec c;
    c.jid = A;
    c.unread = 3;
    store::Batch b;
    b.chats = {c};
    f.apply(b);
    b.chats[0].unread.reset();
    b.chats[0].unreadAdd = 2;
    f.apply(b);
    ASSERT_EQ(f.one("SELECT unread FROM chats"), int64_t(5));

    b.chats[0].unreadAdd = 0;
    b.chats[0].unread = -1;  // marked unread
    f.apply(b);
    b.chats[0].unread.reset();
    b.chats[0].unreadAdd = 1;  // a new message: "marked" becomes a real count
    f.apply(b);
    ASSERT_EQ(f.one("SELECT unread FROM chats"), int64_t(1));

    f.tx([](store::Txn &t) { store::clearUnread(t, A); });
    ASSERT_EQ(f.one("SELECT unread FROM chats"), int64_t(0));
}

TEST(Records, editsRevokesHides)
{
    Fixture f;
    store::Batch b;
    b.messages = {msg(A, "E", 1), msg(A, "R", 2), msg(A, "H", 3)};
    f.apply(b);
    store::Batch u;
    store::MsgUpdate e, r, h;
    e.chat = r.chat = h.chat = A;
    e.waId = "E";
    e.editedText = std::string("fixed");
    r.waId = "R";
    r.revoked = true;
    h.waId = "H";
    h.hidden = true;
    u.updates = {e, r, h};
    f.apply(u);
    ASSERT_EQ(f.text("SELECT text FROM messages WHERE wa_id = 'E'"), std::string("fixed"));
    ASSERT_EQ(f.one("SELECT flags FROM messages WHERE wa_id = 'E'"), int64_t(db::Edited));
    ASSERT_EQ(f.text("SELECT text FROM messages WHERE wa_id = 'R'"), std::string(""));
    ASSERT_EQ(f.one("SELECT flags FROM messages WHERE wa_id = 'R'"), int64_t(db::Revoked));
    ASSERT_EQ(f.one("SELECT flags FROM messages WHERE wa_id = 'H'"), int64_t(db::Hidden));

    // A re-delivered revoked message keeps its text gone; an edited one its new text.
    f.apply(store::Batch{{}, {}, {msg(A, "R", 2, "back?"), msg(A, "E", 1, "original")}, {}, {}, {}});
    ASSERT_EQ(f.text("SELECT text FROM messages WHERE wa_id = 'R'"), std::string(""));
    ASSERT_EQ(f.text("SELECT text FROM messages WHERE wa_id = 'E'"), std::string("fixed"));

    // A reply quoting an edited message quotes the new text.
    store::MsgRec q = msg(A, "Q", 4, "answer");
    q.quotedId = "E";
    q.quotedText = "fixed";
    f.apply(store::Batch{{}, {}, {q}, {}, {}, {}});
    store::MsgUpdate again;
    again.chat = A;
    again.waId = "E";
    again.editedText = std::string("fixed twice");
    store::Batch u2;
    u2.updates = {again};
    f.apply(u2);
    ASSERT_EQ(f.text("SELECT quoted_text FROM messages WHERE wa_id = 'Q'"), std::string("fixed twice"));
}

// A star sets and clears its bit alone (protocol 21); a starred message from
// history comes with it.
TEST(Records, starredFlipsOnlyItsBit)
{
    Fixture f;
    store::Batch b;
    b.messages = {msg(A, "S", 1)};
    f.apply(b);
    store::MsgUpdate e;
    e.chat = A;
    e.waId = "S";
    e.editedText = std::string("fixed");
    store::Batch u;
    u.updates = {e};
    f.apply(u);
    const int64_t before = f.one("SELECT seq FROM messages WHERE wa_id = 'S'");
    store::MsgUpdate s;
    s.chat = A;
    s.waId = "S";
    s.starred = true;
    u.updates = {s};
    f.apply(u);
    ASSERT_EQ(f.one("SELECT flags FROM messages WHERE wa_id = 'S'"), int64_t(db::Edited | db::Starred));
    ASSERT_GT(f.one("SELECT seq FROM messages WHERE wa_id = 'S'"), before);
    s.starred = false;
    u.updates = {s};
    f.apply(u);
    ASSERT_EQ(f.one("SELECT flags FROM messages WHERE wa_id = 'S'"), int64_t(db::Edited));

    store::MsgRec h = msg(A, "H", 2);
    h.starred = true;
    f.apply(store::Batch{{}, {}, {h}, {}, {}, {}});
    ASSERT_EQ(f.one("SELECT flags FROM messages WHERE wa_id = 'H'"), int64_t(db::Starred));
}

// Re-uploaded media: message_raw gets the new message, the rest of the
// stored WebMessageInfo (key, timestamp) stays.
TEST(Records, reuploadedMediaUpdatesRaw)
{
    Fixture f;
    proto::WebMessageInfo info;
    info.set_messagetimestamp(1700000000);
    info.mutable_message()->mutable_imagemessage()->set_directpath("/v/old");
    store::MsgRec m = msg(A, "P", 1, "");
    m.type = int(db::MsgType::Image);
    m.proto = info.SerializeAsString();
    store::Batch b;
    b.messages = {m};
    f.apply(b);

    proto::Message fresh;
    fresh.mutable_imagemessage()->set_directpath("/v/new");
    store::MsgUpdate u;
    u.chat = A;
    u.waId = "P";
    u.message = fresh.SerializeAsString();
    store::Batch ub;
    ub.updates = {u};
    f.apply(ub);

    db::Stmt s = f.db.prepare("SELECT r.proto FROM message_raw r JOIN messages m ON m.id = r.msg WHERE m.wa_id = 'P'");
    ASSERT_TRUE(s.step());
    proto::WebMessageInfo got;
    const std::string_view raw = s.blob(0);
    ASSERT_TRUE(got.ParseFromArray(raw.data(), int(raw.size())));
    ASSERT_EQ(got.message().imagemessage().directpath(), std::string("/v/new"));
    ASSERT_EQ(int64_t(got.messagetimestamp()), int64_t(1700000000));
}

// A receipt for our message from the person's LID, unmapped yet: the message
// lives in the phone-number chat. It was dropped (and an empty LID chat made),
// so our messages kept their clock until a read receipt came once the mapping
// was known (the phone, 2026-12-09).
TEST(Records, statusFromAnUnmappedLidFindsOurMessage)
{
    Fixture f;
    store::MsgRec ours = msg(B, "OURS", 100, "hi", int(db::MsgStatus::Pending));
    ours.fromMe = true;
    store::Batch b;
    b.messages = {ours};
    f.apply(b);

    store::MsgUpdate u;
    u.chat = "555@lid";
    u.waId = "OURS";
    u.status = int(db::MsgStatus::Delivered);
    store::Batch ub;
    ub.updates = {u};
    f.apply(ub);
    ASSERT_EQ(f.one("SELECT status FROM messages WHERE wa_id = 'OURS'"), int64_t(db::MsgStatus::Delivered));
    ASSERT_EQ(f.one("SELECT count(*) FROM chats WHERE jid = '555@lid'"), int64_t(0));  // no empty LID chat
}

// Only ours: an incoming message is never found by its id alone.
TEST(Records, statusElsewhereLeavesTheirsAlone)
{
    Fixture f;
    store::Batch b;
    b.messages = {msg(B, "THEIRS", 100, "hi", int(db::MsgStatus::Delivered))};
    f.apply(b);

    store::MsgUpdate u;
    u.chat = "555@lid";
    u.waId = "THEIRS";
    u.status = int(db::MsgStatus::Read);
    store::Batch ub;
    ub.updates = {u};
    f.apply(ub);
    ASSERT_EQ(f.one("SELECT status FROM messages WHERE wa_id = 'THEIRS'"), int64_t(db::MsgStatus::Delivered));
    ASSERT_EQ(f.one("SELECT count(*) FROM chats WHERE jid = '555@lid'"), int64_t(0));
}

// A LID chat folds into the phone-number chat once the mapping is known.
TEST(Records, lidChatMerges)
{
    Fixture f;
    store::Batch b;
    b.messages = {msg("555@lid", "L1", 100), msg("555@lid", "SAME", 300), msg(B, "SAME", 300), msg(B, "P1", 200)};
    store::ChatRec lidChat;
    lidChat.jid = "555@lid";
    lidChat.unread = 2;
    b.chats = {lidChat};
    f.apply(b);

    f.tx([](store::Txn &t) { store::mergeLid(t, "555@lid", B); });
    ASSERT_EQ(f.one("SELECT count(*) FROM chats"), int64_t(1));
    ASSERT_EQ(f.one("SELECT count(*) FROM messages"), int64_t(3));  // SAME kept once
    ASSERT_EQ(f.one("SELECT unread FROM chats"), int64_t(2));
    ASSERT_EQ(f.one("SELECT last_ts FROM chats"), int64_t(300));
    ASSERT_EQ(f.one("SELECT count(*) FROM message_raw WHERE msg NOT IN (SELECT id FROM messages)"), int64_t(0));
}

// A group author known by LID becomes their number: messages, name.
TEST(Records, lidAuthorMerges)
{
    Fixture f;
    store::Batch b;
    b.messages = {msg("123@g.us", "G1", 100)};
    b.messages[0].sender = "555@lid";
    b.messages[0].pushName = std::string("Anna");
    f.apply(b);
    f.tx([](store::Txn &t) { store::mergeLid(t, "555@lid", B); });
    ASSERT_EQ(f.one("SELECT count(*) FROM contacts WHERE jid = '555@lid'"), int64_t(0));
    ASSERT_EQ(f.one("SELECT count(*) FROM messages m JOIN contacts c ON c.id = m.sender"
                   " WHERE c.jid = '79002222222@s.whatsapp.net' AND c.notify = 'Anna' AND c.lid = '555@lid'"),
             int64_t(1));
}

// SupRT: a business's verified name fills a contact with none, never a saved one; the chat is re-listed.
TEST(Records, verifiedNameFillsOnlyTheNameless)
{
    Fixture f;
    store::Batch b;
    b.messages = {msg(A, "M1", 100)};
    f.apply(b);
    const int64_t before = f.one("SELECT seq FROM chats");
    f.tx([](store::Txn &t) { store::setVerifiedName(t, A, "Contoso Pizza"); });
    ASSERT_EQ(f.text("SELECT name FROM contacts WHERE jid = '79001111111@s.whatsapp.net'"), std::string("Contoso Pizza"));
    ASSERT_GT(f.one("SELECT seq FROM chats"), before);
    f.tx([](store::Txn &t) { store::setVerifiedName(t, A, "Another"); });
    ASSERT_EQ(f.text("SELECT name FROM contacts WHERE jid = '79001111111@s.whatsapp.net'"), std::string("Contoso Pizza"));
}

// A re-delivered media message keeps its download; state changes re-list it.
TEST(Records, mediaRows)
{
    Fixture f;
    store::Batch b;
    b.messages = {msg(A, "P", 1, "")};
    b.messages[0].type = 1;
    b.messages[0].media = store::MediaRec{"image/jpeg", 100, 640, 480, 0};
    f.apply(b);
    const int64_t id = f.one("SELECT id FROM messages");
    ASSERT_EQ(f.one("SELECT width FROM media"), int64_t(640));
    f.tx([id](store::Txn &t) { store::setMediaState(t, id, int(db::MediaState::Done), "/x/P.jpg"); });
    ASSERT_EQ(f.one("SELECT seq FROM messages"), f.seq);

    f.apply(b);  // the history again
    ASSERT_EQ(f.one("SELECT state FROM media"), int64_t(db::MediaState::Done));
    ASSERT_EQ(f.text("SELECT path FROM media"), std::string("/x/P.jpg"));

    f.tx([id](store::Txn &t) { store::setMediaState(t, id, int(db::MediaState::Failed), ""); });
    ASSERT_EQ(f.text("SELECT path FROM media"), std::string("/x/P.jpg"));  // "" keeps the path
}

// A media message without a media row: a download still records its state.
TEST(Records, mediaStateWithoutRow)
{
    Fixture f;
    store::Batch b;
    b.messages = {msg(A, "OLD", 1, "")};
    b.messages[0].type = 1;  // a photo, but no media row
    f.apply(b);
    const int64_t id = f.one("SELECT id FROM messages");
    ASSERT_EQ(f.one("SELECT count(*) FROM media"), int64_t(0));
    f.tx([id](store::Txn &t) { store::setMediaState(t, id, int(db::MediaState::Done), "/x/OLD.jpg"); });
    ASSERT_EQ(f.one("SELECT state FROM media"), int64_t(db::MediaState::Done));
    ASSERT_EQ(f.text("SELECT path FROM media"), std::string("/x/OLD.jpg"));

}

// A download the previous daemon left "loading" goes back to "none", visibly (seq).
TEST(Records, staleDownloadsReset)
{
    Fixture f;
    store::Batch b;
    b.messages = {msg(A, "P", 1)};
    b.messages[0].type = int(db::MsgType::Image);
    f.apply(b);
    const int64_t id = f.one("SELECT id FROM messages");
    f.tx([id](store::Txn &t) { store::setMediaState(t, id, int(db::MediaState::Loading), ""); });
    f.tx([](store::Txn &t) { store::resetLoading(t); });
    ASSERT_EQ(f.one("SELECT state FROM media"), int64_t(db::MediaState::None));
    ASSERT_EQ(f.one("SELECT seq FROM messages"), f.seq);
    f.tx([](store::Txn &t) { store::setMediaState(t, 12345, int(db::MediaState::Done), "/x"); });  // no such message
    ASSERT_EQ(f.one("SELECT count(*) FROM media"), int64_t(1));
}

// CancelDownload (protocol 23): only a download under way becomes Cancelled,
// visibly (seq); one done keeps its state; a daemon start leaves Cancelled be.
TEST(Records, cancelMediaOnlyWhileLoading)
{
    Fixture f;
    store::Batch b;
    b.messages = {msg(A, "P", 1)};
    b.messages[0].type = int(db::MsgType::Image);
    f.apply(b);
    const int64_t id = f.one("SELECT id FROM messages");
    f.tx([id](store::Txn &t) { store::setMediaState(t, id, int(db::MediaState::Loading), ""); });
    f.tx([id](store::Txn &t) { store::cancelMedia(t, id); });
    ASSERT_EQ(f.one("SELECT state FROM media"), int64_t(db::MediaState::Cancelled));
    ASSERT_EQ(f.one("SELECT seq FROM messages"), f.seq);
    f.tx([](store::Txn &t) { store::resetLoading(t); });
    ASSERT_EQ(f.one("SELECT state FROM media"), int64_t(db::MediaState::Cancelled));
    f.tx([id](store::Txn &t) { store::setMediaState(t, id, int(db::MediaState::Done), "/x/a.jpg"); });
    f.tx([id](store::Txn &t) { store::cancelMedia(t, id); });
    ASSERT_EQ(f.one("SELECT state FROM media"), int64_t(db::MediaState::Done));
}

TEST(Records, avatarsAndGroups)
{
    Fixture f;
    f.tx([](store::Txn &t) { store::setAvatar(t, A, "set", "/a/A.jpg"); });
    ASSERT_EQ(f.text("SELECT avatar_path FROM contacts WHERE jid = '79001111111@s.whatsapp.net'"), std::string("/a/A.jpg"));

    store::Batch changed;  // their picture changed: ask again
    store::ContactRec c;
    c.jid = A;
    c.avatarChanged = true;
    changed.contacts = {c};
    f.apply(changed);
    ASSERT_EQ(f.one("SELECT avatar_id IS NULL FROM contacts WHERE jid = '79001111111@s.whatsapp.net'"), int64_t(1));

    f.tx([](store::Txn &t) { store::setGroup(t, "1-2@g.us", "Family", {{A, 1}, {B, 0}}); });
    ASSERT_EQ(f.text("SELECT name FROM chats WHERE jid = '1-2@g.us'"), std::string("Family"));
    ASSERT_EQ(f.one("SELECT kind FROM chats WHERE jid = '1-2@g.us'"), int64_t(db::ChatKind::Group));
    ASSERT_EQ(f.one("SELECT count(*) FROM members"), int64_t(2));
    f.tx([](store::Txn &t) { store::setGroup(t, "1-2@g.us", "", {{A, 2}}); });  // someone left
    ASSERT_EQ(f.one("SELECT count(*) FROM members"), int64_t(1));
    ASSERT_EQ(f.one("SELECT role FROM members"), int64_t(2));
    ASSERT_EQ(f.text("SELECT name FROM chats WHERE jid = '1-2@g.us'"), std::string("Family"));

    // SupRT: made here (listed from its creation), and left.
    f.tx([](store::Txn &t) { store::markCreated(t, "1-2@g.us", 5000); });
    ASSERT_EQ(f.one("SELECT last_ts FROM chats WHERE jid = '1-2@g.us'"), int64_t(5000));
    f.tx([](store::Txn &t) { store::markCreated(t, "1-2@g.us", 9000); });  // a later message's time stays
    ASSERT_EQ(f.one("SELECT last_ts FROM chats WHERE jid = '1-2@g.us'"), int64_t(5000));
    f.tx([](store::Txn &t) { store::removeMember(t, "1-2@g.us", A); });
    ASSERT_EQ(f.one("SELECT count(*) FROM members"), int64_t(0));
}

TEST(Records, chatDeleteAndWipe)
{
    Fixture f;
    store::Batch b;
    b.messages = {msg(A, "1", 1), msg(B, "2", 2)};
    f.apply(b);
    store::Batch del;
    del.deletedChats = {A};
    f.apply(del);
    ASSERT_EQ(f.one("SELECT count(*) FROM chats"), int64_t(1));
    ASSERT_EQ(f.one("SELECT count(*) FROM messages"), int64_t(1));

    f.tx([](store::Txn &t) { store::wipe(t); });
    ASSERT_EQ(f.one("SELECT count(*) FROM chats"), int64_t(0));
    ASSERT_EQ(f.one("SELECT count(*) FROM contacts"), int64_t(0));
    ASSERT_EQ(f.one("SELECT count(*) FROM message_raw"), int64_t(0));
    ASSERT_EQ(f.one("SELECT value FROM meta WHERE key = 'epoch'"), int64_t(1));
}

// ChatAction Clear (protocol 20): the messages go with all they carry, the
// chat stays listed (WhatsApp keeps a cleared chat), read, and stamped.
TEST(Records, clearChatKeepsTheChat)
{
    Fixture f;
    store::Batch b;
    b.messages = {msg(A, "1", 1), msg(A, "2", 2), msg(B, "3", 3), msg(B, "4", 4)};
    b.messages[0].media = store::MediaRec{"image/jpeg", 100, 640, 480, 0};
    b.messages[2].media = store::MediaRec{"image/jpeg", 100, 640, 480, 0};
    b.reactions = {{A, "2", B, "x", 5}, {B, "4", A, "x", 5}};
    store::ChatRec unread;
    unread.jid = A;
    unread.unread = 2;
    b.chats = {unread};
    f.apply(b);
    const int64_t before = f.one(("SELECT seq FROM chats WHERE jid = '" + std::string(A) + "'").c_str());

    f.tx([](store::Txn &t) { store::clearChat(t, A); });

    EXPECT_EQ(f.one(("SELECT count(*) FROM messages m JOIN chats c ON c.id = m.chat WHERE c.jid = '" + std::string(A) + "'").c_str()), int64_t(0));
    EXPECT_EQ(f.one("SELECT count(*) FROM messages"), int64_t(2));
    EXPECT_EQ(f.one("SELECT count(*) FROM media"), int64_t(1));
    EXPECT_EQ(f.one("SELECT count(*) FROM reactions"), int64_t(1));
    EXPECT_EQ(f.one("SELECT count(*) FROM message_raw"), int64_t(2));
    EXPECT_EQ(f.one("SELECT count(*) FROM chats"), int64_t(2));
    EXPECT_EQ(f.one(("SELECT unread FROM chats WHERE jid = '" + std::string(A) + "'").c_str()), int64_t(0));
    EXPECT_GT(f.one(("SELECT seq FROM chats WHERE jid = '" + std::string(A) + "'").c_str()), before);
}


namespace {

store::CallRecord call(const std::string &id, const std::string &peer, db::CallResult result, int64_t duration = 0)
{
    store::CallRecord r;
    r.waId = id;
    r.peerJid = peer;
    r.ts = 1000;
    r.duration = duration;
    r.result = result;
    return r;
}

} // namespace

// One row per WhatsApp call id: its end rewrites the result, not the start.
TEST(Records, recordCallUpserts)
{
    Fixture f;
    f.tx([](store::Txn &t) { store::recordCall(t, call("C1", A, db::CallResult::Missed)); });
    f.tx([](store::Txn &t) {
        store::CallRecord r = call("C1", A, db::CallResult::Answered, 42);
        r.ts = 5000;
        store::recordCall(t, r);
    });
    ASSERT_EQ(f.one("SELECT count(*) FROM calls"), int64_t(1));
    ASSERT_EQ(f.one("SELECT result FROM calls"), int64_t(1));
    ASSERT_EQ(f.one("SELECT duration FROM calls"), int64_t(42));
    ASSERT_EQ(f.one("SELECT ts FROM calls"), int64_t(1000));
    ASSERT_EQ(f.one("SELECT seq FROM calls"), f.seq);
    ASSERT_EQ(f.one("SELECT c.jid = '79001111111@s.whatsapp.net' FROM calls l JOIN chats c ON c.id = l.chat"), int64_t(1));
}

// A caller known only by LID, whose number sup.db already has, lands in the number's chat.
TEST(Records, recordCallResolvesKnownLid)
{
    Fixture f;
    f.tx([](store::Txn &t) {
        t.db().prepare("INSERT INTO contacts (jid, lid) VALUES (?1, '123@lid')").bind(1, std::string(A)).exec();
        store::recordCall(t, call("C1", "123@lid", db::CallResult::Missed));
    });
    ASSERT_EQ(f.one("SELECT count(*) FROM chats WHERE jid = '123@lid'"), int64_t(0));
    ASSERT_EQ(f.text("SELECT c.jid FROM calls l JOIN chats c ON c.id = l.chat"), std::string(A));
}

TEST(Records, mergeLidMovesCalls)
{
    Fixture f;
    f.tx([](store::Txn &t) { store::recordCall(t, call("C1", "555@lid", db::CallResult::Missed)); });
    f.tx([](store::Txn &t) { store::mergeLid(t, "555@lid", B); });
    ASSERT_EQ(f.text("SELECT c.jid FROM calls l JOIN chats c ON c.id = l.chat"), std::string(B));
}

// "Delete call history": every call goes, the chats and their messages stay.
TEST(Records, clearCallsDeletesTheLog)
{
    Fixture f;
    f.tx([](store::Txn &t) {
        store::recordCall(t, call("C1", A, db::CallResult::Missed));
        store::recordCall(t, call("C2", B, db::CallResult::Answered, 5));
    });
    f.tx([](store::Txn &t) { store::clearCalls(t); });
    ASSERT_EQ(f.one("SELECT count(*) FROM calls"), int64_t(0));
    ASSERT_EQ(f.one("SELECT count(*) FROM chats"), int64_t(2));
}

TEST(Records, wipeClearsCalls)
{
    Fixture f;
    f.tx([](store::Txn &t) { store::recordCall(t, call("C1", A, db::CallResult::Missed)); });
    f.tx([](store::Txn &t) { store::wipe(t); });
    ASSERT_EQ(f.one("SELECT count(*) FROM calls"), int64_t(0));
}
