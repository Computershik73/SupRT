// The live tile's state (design 2026-11-12 §3): which chats it shows, the
// count, a card's text and media; and the pictures drawn from it.

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>

#include "testutil.h"

#include "db/db.h"
#include "db/types.h"
#include "store/records.h"
#include "store/schema.h"
#include "store/writer.h"
#include "tile/render.h"
#include "tile/tiles.h"
#include "tile/tilestate.h"

using namespace sup;

namespace {

const char *const A = "79001111111@s.whatsapp.net";
const char *const B = "79002222222@s.whatsapp.net";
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

store::MsgRec msg(const std::string &chat, const std::string &id, int64_t ts, int type, const std::string &text,
                  const std::string &sender)
{
    store::MsgRec m;
    m.chat = chat;
    m.waId = id;
    m.sender = sender;
    m.ts = ts;
    m.type = type;
    m.text = text;
    return m;
}

store::ChatRec chat(const std::string &jid, int64_t unread, int64_t lastTs)
{
    store::ChatRec c;
    c.jid = jid;
    c.unread = unread;
    c.lastTs = lastTs;
    return c;
}

const int kText = int(db::MsgType::Text), kPhoto = int(db::MsgType::Image), kVoice = int(db::MsgType::Voice);

} // namespace

TEST(Tiles, cardsNewestFirstWithTextAndMedia)
{
    Db d;
    store::Batch b;
    store::ContactRec masha;
    masha.jid = A;
    masha.name = std::string("Masha");
    b.contacts = {masha};
    b.chats = {chat(A, 4, 2000), chat(B, 1, 3000)};
    b.messages = {msg(A, "0", 900, kText, "read already", A), msg(A, "1", 1000, kText, "going tonight?", A),
                  msg(A, "2", 1100, kPhoto, "", A), msg(A, "3", 1200, kPhoto, "", A),
                  msg(A, "4", 1300, kVoice, "", A), msg(B, "5", 3000, kPhoto, "", B)};
    d.apply(b);
    tile::State s = tile::collect(d.db, 5000);
    ASSERT_EQ(s.unread, 5);
    ASSERT_EQ(s.cards.size(), size_t(2));
    EXPECT_EQ(s.cards[0].jid, B);                // the newest chat first
    EXPECT_EQ(s.cards[0].title, "+79002222222"); // no name: the number
    EXPECT_EQ(s.cards[0].text, "");              // only a photo: no text line
    EXPECT_EQ(s.cards[0].media[size_t(tile::Media::Photo)], 1);
    EXPECT_EQ(s.cards[1].title, "Masha");
    EXPECT_EQ(s.cards[1].text, "going tonight?");  // not the one read before
    EXPECT_EQ(s.cards[1].media[size_t(tile::Media::Photo)], 2);
    EXPECT_EQ(s.cards[1].media[size_t(tile::Media::Voice)], 1);
}

TEST(Tiles, captionAndGroupAuthor)
{
    Db d;
    store::Batch b;
    store::ChatRec g = chat(G, 2, 1000);
    g.kind = int(db::ChatKind::Group);
    g.name = std::string("Work");
    b.chats = {g};
    b.messages = {msg(G, "1", 900, kText, "older", B), msg(G, "2", 1000, kPhoto, "the report", B)};
    d.apply(b);
    tile::State s = tile::collect(d.db, 5000);
    ASSERT_EQ(s.cards.size(), size_t(1));
    EXPECT_TRUE(s.cards[0].group);
    EXPECT_EQ(s.cards[0].text, "+79002222222: the report");  // the newest words, a caption too
    EXPECT_EQ(s.cards[0].media[size_t(tile::Media::Photo)], 1);
}

TEST(Tiles, silentChatsDoNotCount)
{
    Db d;
    store::Batch b;
    store::ChatRec muted = chat("1@s.whatsapp.net", 3, 1000), forever = chat("2@s.whatsapp.net", 3, 1000),
                   archived = chat("3@s.whatsapp.net", 3, 1000), marked = chat("4@s.whatsapp.net", -1, 1000);
    muted.mutedUntil = 9000;
    forever.mutedUntil = -1;
    archived.archived = true;
    b.chats = {muted, forever, archived, marked};
    d.apply(b);
    EXPECT_EQ(tile::collect(d.db, 5000), tile::State());
    EXPECT_EQ(tile::collect(d.db, 10000).unread, 3);  // a mute that ran out counts again
}

TEST(Tiles, fiveCardsButEveryMessageCounts)
{
    Db d;
    store::Batch b;
    for (int i = 0; i < 7; ++i) b.chats.push_back(chat(std::to_string(i) + "@s.whatsapp.net", 2, 1000 + i));
    d.apply(b);
    tile::State s = tile::collect(d.db, 5000);
    EXPECT_EQ(s.unread, 14);
    ASSERT_EQ(s.cards.size(), tile::kMaxCards);
    EXPECT_EQ(s.cards[0].jid, "6@s.whatsapp.net");
}

// The refresher: one frame per change, drawn files beside it, nothing again
// while nothing changed.
TEST(Tiles, refreshSendsOnlyChanges)
{
    Db d;
    store::Batch b;
    b.chats = {chat(A, 1, 1000)};
    b.messages = {msg(A, "1", 1000, kText, "hi", A)};
    d.apply(b);
    std::mutex m;
    std::vector<wire::TileState> sent;
    std::vector<std::string> asked;
    tile::Tiles::Hooks h;
    h.emit = [&](wire::TileState s) {
        std::lock_guard<std::mutex> lk(m);
        sent.push_back(std::move(s));
    };
    h.fetchAvatar = [&](const std::string &jid) {
        std::lock_guard<std::mutex> lk(m);
        asked.push_back(jid);
    };
    auto count = [&] {
        std::lock_guard<std::mutex> lk(m);
        return sent.size();
    };
    {
        tile::Tiles t(d.dir.file("sup.db"), d.dir.file("tiles"), h);
        t.refresh();
        SUP_TRY_EXPECT(count() == 1, 5000);
        t.refresh();
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        EXPECT_EQ(count(), size_t(1));  // the same state: not sent again
    }
    ASSERT_EQ(sent[0].unread, 1);
    ASSERT_EQ(sent[0].chats, std::vector<std::string>{A});
    EXPECT_TRUE(std::filesystem::exists(sent[0].wide[0]));
    EXPECT_TRUE(std::filesystem::exists(sent[0].mediumTile));
    ASSERT_FALSE(asked.empty());  // no picture known yet: asked for (each look; the messenger asks once)
    EXPECT_EQ(asked[0], A);
}

// The pictures: PNGs of the tile's sizes, white where drawn, with holes.
TEST(Tiles, drawsPictures)
{
    TempDir dir;
    tile::Renderer r;
    ASSERT_TRUE(r.ok()) << r.error();
    tile::Card c;
    c.title = "Маша";
    c.text = "ну что, идём сегодня? я уже почти собралась, а ты? 🙂";
    c.media[size_t(tile::Media::Photo)] = 2;
    c.media[size_t(tile::Media::Voice)] = 1;
    const std::string wide = dir.file("w.png"), medium = dir.file("m.png"), small = dir.file("s.png");
    ASSERT_TRUE(r.drawCard(c, "", wide)) << r.error();
    ASSERT_TRUE(r.drawCount(10, tile::Renderer::kMedium, medium)) << r.error();
    ASSERT_TRUE(r.drawCount(123, tile::Renderer::kSmall, small)) << r.error();

    tile::Pixels w = tile::readPng(wide);
    ASSERT_EQ(w.width, 744);
    ASSERT_EQ(w.height, 360);
    EXPECT_EQ(w.alpha(5, 5), 0);       // the corner: the tile shows through
    EXPECT_EQ(w.alpha(700, 180), 255); // inside the bubble, right of the text: white
    tile::Pixels m = tile::readPng(medium);
    ASSERT_EQ(m.width, 360);
    EXPECT_EQ(m.alpha(180, 2), 0);
    tile::Pixels s = tile::readPng(small);
    ASSERT_EQ(s.width, 170);

    // SUP_TILE_DUMP=<folder>: the pictures kept there, for a look.
    if (const char *keep = std::getenv("SUP_TILE_DUMP")) {
        tile::Card group = c;
        group.group = true;
        group.title = "Работа";
        group.text = "Олег: отчёт в 15:00";
        group.media = {};
        group.media[size_t(tile::Media::Document)] = 1;
        tile::Card photos;
        photos.title = "Мама";
        photos.media[size_t(tile::Media::Photo)] = 4;
        r.drawCard(group, "", std::string(keep) + "/w1.png");
        r.drawCard(photos, "", std::string(keep) + "/w2.png");
        std::filesystem::copy_file(wide, std::string(keep) + "/w0.png", std::filesystem::copy_options::overwrite_existing);
        std::filesystem::copy_file(medium, std::string(keep) + "/m.png", std::filesystem::copy_options::overwrite_existing);
        std::filesystem::copy_file(small, std::string(keep) + "/s.png", std::filesystem::copy_options::overwrite_existing);
    }
}
