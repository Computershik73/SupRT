// Sup's tst_ingest (sup/tests/tst_ingest.cpp) on googletest: baileys events ->
// store records, LID -> phone number, and the messenger's media files (names,
// link expiry, stale downloads, previews). SupRT: $SUP_HOME is paths::init();
// utime() is std::filesystem::last_write_time; QTest::qWait is a sleep.

#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <future>
#include <optional>
#include <thread>

#include <gtest/gtest.h>

#include "testutil.h"

#include "chat/files.h"
#include "chat/messenger.h"
#include "config.h"
#include "db/db.h"
#include "ops/lane.h"
#include "paths.h"
#include "store/schema.h"
#include "store/writer.h"
#include "db/types.h"
#include "ingest/ingest.h"
#include "types/events.h"
#include "utils/event_buffer.h"

using namespace sup;

namespace {

wa::WAMessage text(const std::string &chat, const std::string &id, const std::string &body)
{
    wa::WAMessage m;
    m.key.remoteJid = chat;
    m.key.id = id;
    m.info.mutable_message()->set_conversation(body);
    m.info.set_messagetimestamp(1700000000);
    return m;
}

// An empty file at a UTF-8 path.
bool touch(const std::string &path)
{
    std::ofstream f(paths::fsPath(path), std::ios::binary);
    return bool(f);
}

} // namespace

TEST(Ingest, textMessage)
{
    wa::WAMessage m = text("79001234567:5@s.whatsapp.net", "A1", "hi");
    m.info.set_pushname("Bob");
    m.info.set_status(proto::WebMessageInfo_Status_DELIVERY_ACK);
    ingest::Canon canon;
    std::optional<store::MsgRec> r = ingest::message(m, canon);
    ASSERT_TRUE(r.has_value());
    ASSERT_EQ(r->chat, std::string("79001234567@s.whatsapp.net"));  // device dropped
    ASSERT_EQ(r->sender, r->chat);
    ASSERT_EQ(r->waId, std::string("A1"));
    ASSERT_EQ(r->text, std::string("hi"));
    ASSERT_EQ(r->type, int(db::MsgType::Text));
    ASSERT_EQ(r->ts, int64_t(1700000000000));
    ASSERT_EQ(r->status, int(db::MsgStatus::Delivered));
    ASSERT_EQ(*r->pushName, std::string("Bob"));
    ASSERT_TRUE(!r->proto.empty());
}

// A person addressed by LID lands in the phone-number chat.
TEST(Ingest, lidResolved)
{
    wa::WAMessage m = text("555@lid", "A2", "x");
    m.key.remoteJidAlt = "79990000000@s.whatsapp.net";
    ingest::Canon canon;
    ASSERT_EQ(ingest::message(m, canon)->chat, std::string("79990000000@s.whatsapp.net"));
    // Learned: the same LID resolves later without an alt.
    ASSERT_EQ(canon.jid("555@lid"), std::string("79990000000@s.whatsapp.net"));

    wa::WAMessage g = text("123-456@g.us", "G1", "hello group");
    g.key.participant = "777@lid";
    ingest::Canon mapped([](const std::string &lid) -> std::optional<std::string> {
        if (lid == "777@lid") return std::string("79005550000:3@s.whatsapp.net");
        return std::nullopt;
    });
    std::optional<store::MsgRec> r = ingest::message(g, mapped);
    ASSERT_EQ(r->chat, std::string("123-456@g.us"));
    ASSERT_EQ(r->sender, std::string("79005550000@s.whatsapp.net"));

    ingest::Canon unknown;
    ASSERT_EQ(unknown.jid("888@lid"), std::string("888@lid"));  // kept until a mapping arrives
}

TEST(Ingest, mediaAndCaptions)
{
    wa::WAMessage m = text("7900@s.whatsapp.net", "M1", "");
    m.info.mutable_message()->clear_conversation();
    m.info.mutable_message()->mutable_imagemessage()->set_caption("cat");
    ingest::Canon canon;
    std::optional<store::MsgRec> r = ingest::message(m, canon);
    ASSERT_EQ(r->type, int(db::MsgType::Image));
    ASSERT_EQ(r->text, std::string("cat"));

    m.info.mutable_message()->Clear();
    m.info.mutable_message()->mutable_audiomessage()->set_ptt(true);
    ASSERT_EQ(ingest::message(m, canon)->type, int(db::MsgType::Voice));

    m.info.mutable_message()->Clear();
    auto *t = m.info.mutable_message()->mutable_extendedtextmessage();
    t->set_text("reply");
    t->mutable_contextinfo()->set_stanzaid("Q1");
    r = ingest::message(m, canon);
    ASSERT_EQ(r->text, std::string("reply"));
    ASSERT_EQ(r->quotedId, std::string("Q1"));
}

TEST(Ingest, mediaDetails)
{
    ingest::Canon canon;
    wa::WAMessage m = text("7900@s.whatsapp.net", "I1", "");
    m.info.mutable_message()->Clear();
    auto *img = m.info.mutable_message()->mutable_imagemessage();
    img->set_mimetype("image/jpeg");
    img->set_filelength(12345);
    img->set_width(640);
    img->set_height(480);
    img->set_jpegthumbnail(std::string("\xff\xd8thumb", 7));  // not stored: previews are asked on demand
    std::optional<store::MsgRec> r = ingest::message(m, canon);
    ASSERT_TRUE(r->media.has_value());
    ASSERT_EQ(r->media->mime, std::string("image/jpeg"));
    ASSERT_EQ(r->media->size, int64_t(12345));
    ASSERT_EQ(r->media->width, int64_t(640));

    m.info.mutable_message()->Clear();
    auto *a = m.info.mutable_message()->mutable_audiomessage();
    a->set_ptt(true);
    a->set_seconds(42);
    a->set_mimetype("audio/ogg; codecs=opus");
    r = ingest::message(m, canon);
    ASSERT_EQ(r->media->duration, int64_t(42));
    ASSERT_TRUE(!ingest::message(text("7900@s.whatsapp.net", "T", "plain"), canon)->media);
}

// WhatsApp's broadcasts (templates) and placeholders are not "unsupported";
// a reply keeps its quote: id, author, text as a preview shows it.
TEST(Ingest, templatesAndQuotes)
{
    ingest::Canon canon;
    wa::WAMessage t = text("0@s.whatsapp.net", "T1", "");
    t.info.mutable_message()->Clear();
    auto *h = t.info.mutable_message()->mutable_templatemessage()->mutable_hydratedtemplate();
    h->set_hydratedcontenttext("Protect your account");
    h->mutable_videomessage()->set_mimetype("video/mp4");
    h->mutable_videomessage()->set_seconds(19);
    std::optional<store::MsgRec> r = ingest::message(t, canon);
    ASSERT_EQ(r->type, int(db::MsgType::Video));
    ASSERT_EQ(r->text, std::string("Protect your account"));
    ASSERT_EQ(r->media->duration, int64_t(19));

    wa::WAMessage p = text("0@s.whatsapp.net", "P1", "");
    p.info.mutable_message()->Clear();
    p.info.mutable_message()->mutable_placeholdermessage();
    ASSERT_EQ(ingest::message(p, canon)->type, int(db::MsgType::Text));

    wa::WAMessage reply = text("123@g.us", "R1", "");
    reply.info.mutable_message()->Clear();
    auto *e = reply.info.mutable_message()->mutable_extendedtextmessage();
    e->set_text("yes");
    e->mutable_contextinfo()->set_stanzaid("Q1");
    e->mutable_contextinfo()->set_participant("79001234567@s.whatsapp.net");
    e->mutable_contextinfo()->mutable_quotedmessage()->mutable_imagemessage()->set_caption("cat");
    r = ingest::message(reply, canon);
    ASSERT_EQ(r->quotedId, std::string("Q1"));
    ASSERT_EQ(r->quotedSender, std::string("79001234567@s.whatsapp.net"));
    ASSERT_EQ(r->quotedText, std::string("Photo: cat"));
}

// A group message's author: in the key when live, in WebMessageInfo.participant from history.
TEST(Ingest, groupAuthorFromHistory)
{
    ingest::Canon canon;
    wa::WAMessage m = text("123@g.us", "G1", "hi");
    m.info.set_participant("79001234567@s.whatsapp.net");
    std::optional<store::MsgRec> r = ingest::message(m, canon);
    ASSERT_EQ(r->sender, std::string("79001234567@s.whatsapp.net"));
    m.key.participant = "79007654321@s.whatsapp.net";
    ASSERT_EQ(ingest::message(m, canon)->sender, std::string("79007654321@s.whatsapp.net"));
}

// An album: its message is not shown (not stored); its photos point at it.
// Voice messages keep WhatsApp's levels.
TEST(Ingest, albumAndVoiceLevels)
{
    ingest::Canon canon;
    wa::WAMessage parent = text("7900@s.whatsapp.net", "ALB", "");
    parent.info.mutable_message()->Clear();
    parent.info.mutable_message()->mutable_albummessage()->set_expectedimagecount(2);
    ASSERT_TRUE(!ingest::message(parent, canon));

    wa::WAMessage photo = text("7900@s.whatsapp.net", "P1", "");
    photo.info.mutable_message()->Clear();
    photo.info.mutable_message()->mutable_imagemessage()->set_mimetype("image/jpeg");
    auto *a = photo.info.mutable_message()->mutable_messagecontextinfo()->mutable_messageassociation();
    a->set_associationtype(proto::MessageAssociation::MEDIA_ALBUM);
    a->mutable_parentmessagekey()->set_id("ALB");
    std::optional<store::MsgRec> r = ingest::message(photo, canon);
    ASSERT_TRUE(r.has_value());
    ASSERT_EQ(r->album, std::string("ALB"));
    ASSERT_TRUE(ingest::message(text("7900@s.whatsapp.net", "T", "plain"), canon)->album.empty());

    wa::WAMessage voice = text("7900@s.whatsapp.net", "V1", "");
    voice.info.mutable_message()->Clear();
    auto *v = voice.info.mutable_message()->mutable_audiomessage();
    v->set_ptt(true);
    v->set_waveform(std::string("\x00\x32\x64", 3));
    r = ingest::message(voice, canon);
    ASSERT_EQ(r->media->waveform, std::string("\x00\x32\x64", 3));

    wa::WAMessage gif = text("7900@s.whatsapp.net", "G1", "");
    gif.info.mutable_message()->Clear();
    gif.info.mutable_message()->mutable_videomessage()->set_gifplayback(true);
    ASSERT_TRUE(ingest::message(gif, canon)->gif);
    gif.info.mutable_message()->mutable_videomessage()->set_gifplayback(false);
    ASSERT_TRUE(!ingest::message(gif, canon)->gif);
}

TEST(Ingest, mediaFileNames)
{
    EXPECT_EQ(chat::mediaFileName(int(db::MsgType::Image), "ABC", "cat", "image/jpeg"), std::string("ABC.jpg"));
    EXPECT_EQ(chat::mediaFileName(int(db::MsgType::Voice), "V", "", "audio/ogg; codecs=opus"), std::string("V.ogg"));
    EXPECT_EQ(chat::mediaFileName(int(db::MsgType::Document), "D", "a/b:c.pdf", "application/pdf"),
              std::string("D_a_b_c.pdf"));
    EXPECT_EQ(chat::mediaFileName(int(db::MsgType::Video), "X", "", "video/x-weird+stuff"), std::string("X.x_weird_"));
    EXPECT_EQ(chat::mediaSubdir(int(db::MsgType::Voice)), std::string("Audio"));
    // Ids and names come from the sender: nothing may climb out of the folder.
    const std::string evil = chat::mediaFileName(int(db::MsgType::Image), "../../../etc/x", "", "image/jpeg");
    ASSERT_TRUE(evil.find('/') == std::string::npos);
    EXPECT_EQ(evil, std::string(".._.._.._etc_x.jpg"));
    EXPECT_EQ(chat::mediaFileName(int(db::MsgType::Document), "..", "..", "a/b"), std::string("_..__.."));
    EXPECT_EQ(chat::safeName(".."), std::string("_.."));
}

TEST(Ingest, pictureChangeResetsAvatar)
{
    wa::EventBatch b;
    wa::Contact c;
    c.id = "7900@s.whatsapp.net";
    c.imgUrl = "changed";
    b.contactsUpdate = wa::ContactsUpdate{{c}};
    ingest::Canon canon;
    ASSERT_TRUE(ingest::batch(b, canon).contacts[0].avatarChanged);
}

TEST(Ingest, notStored)
{
    ingest::Canon canon;
    wa::WAMessage reaction = text("7900@s.whatsapp.net", "R1", "");
    reaction.info.mutable_message()->Clear();
    reaction.info.mutable_message()->mutable_reactionmessage()->set_text("+");
    ASSERT_TRUE(!ingest::message(reaction, canon));

    wa::WAMessage protocol = text("7900@s.whatsapp.net", "P1", "");
    protocol.info.mutable_message()->Clear();
    protocol.info.mutable_message()->mutable_protocolmessage()->set_type(
        proto::Message_ProtocolMessage_Type_REVOKE);
    ASSERT_TRUE(!ingest::message(protocol, canon));

    // SupRT keeps statuses, in their own chat (the app's status page).
    ASSERT_TRUE(ingest::message(text("status@broadcast", "S1", "story"), canon).has_value());
}

// chats.update: a positive count is an increment, 0 read, -1 marked unread.
TEST(Ingest, unreadSemantics)
{
    wa::EventBatch b;
    b.chatsUpdate = wa::ChatsUpdate();
    wa::Chat inc, read, marked;
    inc.set_id("1@s.whatsapp.net");
    inc.set_unreadcount(2);
    read.set_id("2@s.whatsapp.net");
    read.set_unreadcount(0);
    marked.set_id("3@s.whatsapp.net");
    marked.set_unreadcount(0xFFFFFFFFu);
    b.chatsUpdate->updates = {inc, read, marked};
    ingest::Canon canon;
    store::Batch out = ingest::batch(b, canon);
    ASSERT_EQ(out.chats.size(), size_t(3));
    ASSERT_EQ(out.chats[0].unreadAdd, int64_t(2));
    ASSERT_TRUE(!out.chats[0].unread);
    ASSERT_EQ(*out.chats[1].unread, int64_t(0));
    ASSERT_EQ(*out.chats[2].unread, int64_t(-1));

    // History / upserts carry absolute counts.
    wa::EventBatch h;
    h.chatsUpsert = wa::ChatsUpsert{{inc}};
    ASSERT_EQ(*ingest::batch(h, canon).chats[0].unread, int64_t(2));
}

// The phone re-uploaded expired media: the update carries the whole new
// message (new directPath) for message_raw.
TEST(Ingest, mediaReuploadUpdateCarriesMessage)
{
    wa::EventBatch b;
    b.messagesUpdate = wa::MessagesUpdate();
    wa::WAMessageUpdate u;
    u.key.remoteJid = "7900@s.whatsapp.net";
    u.key.id = "P1";
    u.update.mutable_message()->mutable_imagemessage()->set_directpath("/v/new");
    b.messagesUpdate->updates = {u};
    ingest::Canon canon;
    store::Batch out = ingest::batch(b, canon);
    ASSERT_EQ(out.updates.size(), size_t(1));
    proto::Message m;
    ASSERT_TRUE(m.ParseFromString(out.updates[0].message));
    ASSERT_EQ(m.imagemessage().directpath(), std::string("/v/new"));
    ASSERT_TRUE(!out.updates[0].editedText);
}

// Reactions: live events and those WhatsApp embeds in history messages;
// the sender of a LID-addressed reaction is its phone-number JID.
TEST(Ingest, reactionFromLidSenderMapsToPn)
{
    wa::EventBatch b;
    b.messagesReaction = wa::MessagesReaction();
    wa::MessageReaction live;
    live.key.remoteJid = "120363000000000001@g.us";
    live.key.id = "M1";
    live.reaction.mutable_key()->set_remotejid("120363000000000001@g.us");
    live.reaction.mutable_key()->set_participant("111@lid");
    live.reaction.set_text("👍");
    live.reaction.set_sendertimestampms(1700000000123);
    b.messagesReaction->reactions = {live};

    wa::WAMessage hist = text("79001234567@s.whatsapp.net", "H1", "old");
    proto::Reaction *r = hist.info.add_reactions();
    r->mutable_key()->set_fromme(true);
    r->set_text("❤");
    r->set_sendertimestampms(1600000000000);
    b.messagesUpsert = wa::MessagesUpsert();
    b.messagesUpsert->messages = {hist};

    ingest::Canon canon;
    canon.learn("111@lid", "79005555555@s.whatsapp.net");
    store::Batch out = ingest::batch(b, canon);
    ASSERT_EQ(out.reactions.size(), size_t(2));
    const store::ReactionRec *lr = nullptr, *hr = nullptr;
    for (const store::ReactionRec &x : out.reactions) (x.waId == "M1" ? lr : hr) = &x;
    ASSERT_TRUE(lr && hr);
    ASSERT_EQ(lr->chat, std::string("120363000000000001@g.us"));
    ASSERT_EQ(lr->sender, std::string("79005555555@s.whatsapp.net"));
    ASSERT_EQ(lr->emoji, std::string("👍"));
    ASSERT_EQ(lr->ts, int64_t(1700000000123));
    ASSERT_EQ(hr->chat, std::string("79001234567@s.whatsapp.net"));
    ASSERT_EQ(hr->sender, std::string());  // ours
    ASSERT_EQ(hr->emoji, std::string("❤"));
}

// Per-participant receipts: the highest state each one reached.
TEST(Ingest, groupReceiptPerParticipant)
{
    wa::EventBatch b;
    b.messageReceiptUpdate = wa::MessageReceiptUpdate();
    wa::MessageUserReceiptUpdate read;
    read.key.remoteJid = "120363000000000001@g.us";
    read.key.id = "M1";
    read.key.fromMe = true;
    read.receipt.set_userjid("79006666666@s.whatsapp.net");
    read.receipt.set_receipttimestamp(1700000000);
    read.receipt.set_readtimestamp(1700000060);
    wa::MessageUserReceiptUpdate delivered = read;
    delivered.receipt.set_userjid("79007777777:3@s.whatsapp.net");
    delivered.receipt.clear_readtimestamp();
    b.messageReceiptUpdate->updates = {read, delivered};
    ingest::Canon canon;
    store::Batch out = ingest::batch(b, canon);
    ASSERT_EQ(out.receipts.size(), size_t(2));
    ASSERT_EQ(out.receipts[0].contact, std::string("79006666666@s.whatsapp.net"));
    ASSERT_EQ(out.receipts[0].status, int(db::MsgStatus::Read));
    ASSERT_EQ(out.receipts[0].ts, int64_t(1700000060000));
    ASSERT_EQ(out.receipts[1].contact, std::string("79007777777@s.whatsapp.net"));  // device dropped
    ASSERT_EQ(out.receipts[1].status, int(db::MsgStatus::Delivered));
    ASSERT_EQ(out.receipts[1].chat, std::string("120363000000000001@g.us"));
    ASSERT_EQ(out.receipts[1].waId, std::string("M1"));
}

TEST(Ingest, updatesAndDeletes)
{
    wa::EventBatch b;
    b.messagesUpdate = wa::MessagesUpdate();
    wa::WAMessageUpdate edit;
    edit.key.remoteJid = "7900@s.whatsapp.net";
    edit.key.id = "E1";
    edit.update.mutable_message()->mutable_editedmessage()->mutable_message()->set_conversation("fixed");
    wa::WAMessageUpdate revoke;
    revoke.key.remoteJid = "7900@s.whatsapp.net";
    revoke.key.id = "D1";
    revoke.messageDeleted = true;
    wa::WAMessageUpdate ack;
    ack.key.remoteJid = "7900@s.whatsapp.net";
    ack.key.id = "S1";
    ack.update.set_status(proto::WebMessageInfo_Status_READ);
    b.messagesUpdate->updates = {edit, revoke, ack};
    b.messagesDelete = wa::MessagesDelete{{}, std::string("7911@s.whatsapp.net"), true};
    ingest::Canon canon;
    store::Batch out = ingest::batch(b, canon);
    ASSERT_EQ(out.updates.size(), size_t(3));
    ASSERT_EQ(*out.updates[0].editedText, std::string("fixed"));
    ASSERT_TRUE(out.updates[1].revoked);
    ASSERT_EQ(*out.updates[2].status, int(db::MsgStatus::Read));
    ASSERT_EQ(out.deletedChats.size(), size_t(1));
}

// A star from app state (baileys' MessagesUpdate with starred) and one that
// comes with a history message.
TEST(Ingest, starFromAppStateAndHistory)
{
    wa::EventBatch b;
    b.messagesUpdate = wa::MessagesUpdate();
    wa::WAMessageUpdate star;
    star.key.remoteJid = "7900@s.whatsapp.net";
    star.key.id = "S1";
    star.update.set_starred(true);
    wa::WAMessageUpdate unstar = star;
    unstar.key.id = "S2";
    unstar.update.set_starred(false);
    b.messagesUpdate->updates = {star, unstar};
    ingest::Canon canon;
    store::Batch out = ingest::batch(b, canon);
    ASSERT_EQ(out.updates.size(), size_t(2));
    ASSERT_TRUE(*out.updates[0].starred);
    ASSERT_FALSE(*out.updates[1].starred);

    wa::WAMessage m = text("7900@s.whatsapp.net", "H1", "kept");
    ASSERT_FALSE(ingest::message(m, canon)->starred);
    m.info.set_starred(true);
    ASSERT_TRUE(ingest::message(m, canon)->starred);
}

// Live incoming messages notify (one entry per chat); history, our own and
// re-syncs ("append") do not. A chat read elsewhere clears.
TEST(Ingest, notifyAndReadChats)
{
    wa::EventBatch b;
    wa::WAMessage in1 = text("7900@s.whatsapp.net", "N1", "a");
    wa::WAMessage in2 = text("7900@s.whatsapp.net", "N2", "b");
    wa::WAMessage mine = text("7911@s.whatsapp.net", "N3", "c");
    mine.key.fromMe = true;
    b.messagesUpsert = wa::MessagesUpsert{{in1, in2, mine}, "notify", std::nullopt};
    wa::Chat read;
    read.set_id("7922@s.whatsapp.net");
    read.set_unreadcount(0);
    b.chatsUpdate = wa::ChatsUpdate();
    b.chatsUpdate->updates = {read};
    ingest::Canon canon;
    store::Batch out = ingest::batch(b, canon);
    ASSERT_EQ(out.notifyChats.size(), size_t(1));
    ASSERT_EQ(out.notifyChats[0], std::string("7900@s.whatsapp.net"));
    ASSERT_EQ(out.readChats.size(), size_t(1));

    b.messagesUpsert->type = "append";
    b.chatsUpdate.reset();
    ASSERT_EQ(ingest::batch(b, canon).notifyChats.size(), size_t(0));
}

TEST(Ingest, contactsBringMappings)
{
    wa::EventBatch b;
    wa::Contact c;
    c.id = "555@lid";
    c.phoneNumber = "79990000000@s.whatsapp.net";
    c.name = "Alice";
    b.contactsUpsert = wa::ContactsUpsert{{c}};
    ingest::Canon canon;
    store::Batch out = ingest::batch(b, canon);
    ASSERT_EQ(out.contacts.size(), size_t(1));
    ASSERT_EQ(out.contacts[0].jid, std::string("79990000000@s.whatsapp.net"));
    ASSERT_EQ(*out.contacts[0].lid, std::string("555@lid"));
    ASSERT_EQ(out.lidToPn.size(), size_t(1));
    ASSERT_EQ(out.lidToPn[0].second, std::string("79990000000@s.whatsapp.net"));
}

// History's conversations carry the other jid of the pair (pnJid / lidJid):
// a LID-keyed one is the number's chat, its messages too; a number-keyed one
// teaches the LID its receipts will come from. Read past, they made a LID chat
// beside the number's (the phone, 2026-12-09).
TEST(Ingest, conversationsBringMappings)
{
    wa::EventBatch b;
    b.historySet = wa::MessagingHistorySet();
    wa::Chat byLid, byPn;
    byLid.set_id("555@lid");
    byLid.set_pnjid("79990000000@s.whatsapp.net");
    byPn.set_id("79991111111@s.whatsapp.net");
    byPn.set_lidjid("666@lid");
    b.historySet->chats = {byLid, byPn};
    b.historySet->messages = {text("555@lid", "H1", "from history")};
    ingest::Canon canon;
    store::Batch out = ingest::batch(b, canon);
    ASSERT_EQ(out.chats.size(), size_t(2));
    ASSERT_EQ(out.chats[0].jid, std::string("79990000000@s.whatsapp.net"));
    ASSERT_EQ(out.messages.size(), size_t(1));
    ASSERT_EQ(out.messages[0].chat, std::string("79990000000@s.whatsapp.net"));
    ASSERT_EQ(canon.jid("666@lid"), std::string("79991111111@s.whatsapp.net"));
    ASSERT_EQ(out.lidToPn.size(), size_t(2));  // LID chats already stored fold in
}

// A receipt from our own other device in our own chat names no chat (it has no
// recipient): ours, it still goes to the store, which finds the message by id.
TEST(Ingest, ourStatusWithoutAChatIsKept)
{
    wa::EventBatch b;
    b.messagesUpdate = wa::MessagesUpdate();
    wa::WAMessageUpdate ours, theirs;
    ours.key.fromMe = true;
    ours.key.id = "S1";
    ours.update.set_status(proto::WebMessageInfo_Status_DELIVERY_ACK);
    theirs = ours;
    theirs.key.fromMe = false;
    theirs.key.id = "S2";
    b.messagesUpdate->updates = {ours, theirs};
    ingest::Canon canon;
    store::Batch out = ingest::batch(b, canon);
    ASSERT_EQ(out.updates.size(), size_t(1));
    ASSERT_EQ(out.updates[0].waId, std::string("S1"));
    ASSERT_EQ(out.updates[0].chat, std::string());
    ASSERT_EQ(*out.updates[0].status, int(db::MsgStatus::Delivered));
}

TEST(Ingest, staleMediaFilesRemovedAtStart)
{
    TempDir dir;
    paths::init(paths::fsPath(dir.path()));
    const std::string path = dir.file("sup.db");
    {
        db::Db db(path, db::Mode::Writer);
        store::migrate(db);
    }
    std::filesystem::create_directories(paths::fsPath(dir.file("media/Images")));
    const char *const names[] = {"media/Images/a.jpg.part", "media/Images/c.jpg"};
    for (const char *n : names) {
        ASSERT_TRUE(touch(dir.file(n)));
        std::error_code ec;  // from an earlier run
        std::filesystem::last_write_time(paths::fsPath(dir.file(n)),
                                         std::filesystem::file_time_type::clock::now() - std::chrono::hours(1), ec);
        ASSERT_TRUE(!ec);
    }
    ASSERT_TRUE(touch(dir.file("media/Images/d.jpg.part")));  // a download running right now
    store::Writer writer(path, nullptr);
    ops::Lane interactive("t-i"), bulk("t-b"), media("t-m"), thumbs("t-t"), avatars("t-a");
    {
        chat::Messenger m(path, writer, chat::Messenger::Lanes{interactive, bulk, media, thumbs, avatars},
                          [] { return std::shared_ptr<chat::Messenger::Socket>(); });
        bulk.stop();  // runs what the messenger queued at start
    }
    ASSERT_TRUE(!std::filesystem::exists(paths::fsPath(dir.file("media/Images/a.jpg.part"))));
    ASSERT_TRUE(std::filesystem::exists(paths::fsPath(dir.file("media/Images/c.jpg"))));
    ASSERT_TRUE(std::filesystem::exists(paths::fsPath(dir.file("media/Images/d.jpg.part"))));
}

// A photo without an embedded preview is fetched once when first shown;
// after a failure (expired, the phone never re-uploads) only a tap retries -
// not every time the chat is opened.
TEST(Ingest, failedPhotoNotRefetchedForPreview)
{
    TempDir dir;
    paths::init(paths::fsPath(dir.path()));
    const std::string path = dir.file("sup.db");
    {
        db::Db db(path, db::Mode::Writer);
        store::migrate(db);
        db.exec("INSERT INTO chats (id, jid) VALUES (1, '79001234567@s.whatsapp.net')");
        db::Stmt msg = db.prepare("INSERT INTO messages (id, chat, wa_id, ts, type) VALUES (?1, 1, ?2, 0, 1)");
        db::Stmt raw = db.prepare("INSERT INTO message_raw (msg, proto) VALUES (?1, ?2)");
        for (int64_t i = 1; i <= 2; ++i) {
            wa::WAMessage m = text("79001234567@s.whatsapp.net", "P" + std::to_string(i), "");
            m.info.mutable_message()->mutable_imagemessage()->set_directpath("/v/x");  // no jpegThumbnail
            msg.bind(1, i).bind(2, "P" + std::to_string(i)).exec();
            raw.bind(1, i).bindBlob(2, m.toProto().SerializeAsString()).exec();
        }
        db.exec("INSERT INTO media (msg, state) VALUES (1, 3), (2, 0)");  // 1 failed before, 2 never tried
    }
    std::atomic<int> commits(0);
    store::Writer writer(path, [&](store::Committed) { ++commits; });
    ops::Lane interactive("t-i"), bulk("t-b"), media("t-m"), thumbs("t-t"), avatars("t-a");
    chat::Messenger m(path, writer, chat::Messenger::Lanes{interactive, bulk, media, thumbs, avatars},
                      [] { return std::shared_ptr<chat::Messenger::Socket>(); });
    bulk.stop();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const int before = commits;
    m.thumbnail(1);
    thumbs.stop();
    media.stop();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    EXPECT_EQ(commits.load(), before);  // failed: left alone
    writer.stop();
    db::Db db(path, db::Mode::Reader);
    db::Stmt s = db.prepare("SELECT state FROM media WHERE msg = 1");
    ASSERT_TRUE(s.step());
    EXPECT_EQ(s.i64(0), int64_t(db::MediaState::Failed));
}

// WhatsApp media links carry their expiry: oe=<hex Unix seconds>.
TEST(Ingest, mediaLinkExpiryFromUrl)
{
    EXPECT_EQ(chat::mediaLinkExpiry("/o1/v/t24/f2/m233/AQN?ccb=9-4&oh=01_Q5&oe=6AE353D2&_nc_sid=e6ed6c"),
              std::optional<int64_t>(0x6AE353D2));
    EXPECT_EQ(chat::mediaLinkExpiry("https://mmg.whatsapp.net/v/t62/x?oe=6A2C1B00"), std::optional<int64_t>(0x6A2C1B00));
    ASSERT_TRUE(!chat::mediaLinkExpiry("/v/t62/x?ccb=9-4").has_value());
    ASSERT_TRUE(!chat::mediaLinkExpiry("/v/t62/x?shoe=12345678").has_value());  // not the oe parameter
    ASSERT_TRUE(!chat::mediaLinkExpiry("").has_value());
}

// An expired link would only make the phone wait (re-upload request, 60 s):
// such a photo is not fetched for its preview; a live one is.
TEST(Ingest, expiredPhotoNotFetchedForPreview)
{
    TempDir dir;
    paths::init(paths::fsPath(dir.path()));
    const std::string path = dir.file("sup.db");
    const int64_t now = static_cast<int64_t>(std::time(nullptr));
    {
        db::Db db(path, db::Mode::Writer);
        store::migrate(db);
        db.exec("INSERT INTO chats (id, jid) VALUES (1, '79001234567@s.whatsapp.net')");
        db::Stmt msg = db.prepare("INSERT INTO messages (id, chat, wa_id, ts, type) VALUES (?1, 1, ?2, 0, 1)");
        db::Stmt raw = db.prepare("INSERT INTO message_raw (msg, proto) VALUES (?1, ?2)");
        const int64_t oe[] = {now - 86400, now + 86400};  // 1 expired, 2 still valid
        for (int64_t i = 1; i <= 2; ++i) {
            char hex[17];
            std::snprintf(hex, sizeof hex, "%llX", static_cast<unsigned long long>(oe[i - 1]));
            wa::WAMessage m = text("79001234567@s.whatsapp.net", "E" + std::to_string(i), "");
            m.info.mutable_message()->mutable_imagemessage()->set_directpath(std::string("/v/x?ccb=9-4&oe=") + hex);
            msg.bind(1, i).bind(2, "E" + std::to_string(i)).exec();
            raw.bind(1, i).bindBlob(2, m.toProto().SerializeAsString()).exec();
        }
        db.exec("INSERT INTO media (msg, state) VALUES (1, 0), (2, 0)");
    }
    std::atomic<int> commits(0);
    store::Writer writer(path, [&](store::Committed) { ++commits; });
    ops::Lane interactive("t-i"), bulk("t-b"), media("t-m"), thumbs("t-t"), avatars("t-a");
    chat::Messenger m(path, writer, chat::Messenger::Lanes{interactive, bulk, media, thumbs, avatars},
                      [] { return std::shared_ptr<chat::Messenger::Socket>(); });
    bulk.stop();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    int before = commits;
    m.thumbnail(1);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_EQ(commits.load(), before);  // expired: left alone
    m.thumbnail(2);
    SUP_TRY_EXPECT(commits.load() > before, 2000);  // valid: fetched (fails here: no socket)
    thumbs.stop();
    media.stop();
}


// ---- CancelDownload (protocol 23, bubble parts design §5) ------------------------

namespace {

// One photo (messages.id 1) with no embedded preview, media.state `state`.
std::string onePhoto(TempDir &dir, int state, const std::string &path)
{
    paths::init(paths::fsPath(dir.path()));
    const std::string db_ = dir.file("sup.db");
    db::Db db(db_, db::Mode::Writer);
    store::migrate(db);
    db.exec("INSERT INTO chats (id, jid) VALUES (1, '79001234567@s.whatsapp.net')");
    wa::WAMessage m = text("79001234567@s.whatsapp.net", "P1", "");
    m.info.mutable_message()->mutable_imagemessage()->set_directpath("/v/x");
    db.exec("INSERT INTO messages (id, chat, wa_id, ts, type) VALUES (1, 1, 'P1', 0, 1)");
    db.prepare("INSERT INTO message_raw (msg, proto) VALUES (1, ?1)").bindBlob(1, m.toProto().SerializeAsString()).exec();
    db.prepare("INSERT INTO media (msg, state, path) VALUES (1, ?1, NULLIF(?2, ''))").bind(1, int64_t(state)).bind(2, path).exec();
    return db_;
}

int64_t mediaState(const std::string &path)
{
    db::Db db(path, db::Mode::Reader);
    db::Stmt s = db.prepare("SELECT state FROM media WHERE msg = 1");
    return s.step() ? s.i64(0) : -1;
}

}  // namespace

// Cancelled while it waits for the media lane: it never runs, and the state
// is Cancelled - not Failed, though there is no socket here to fail on.
TEST(Ingest, cancelledDownloadStaysCancelled)
{
    TempDir dir;
    const std::string path = onePhoto(dir, int(db::MediaState::None), "");
    store::Writer writer(path, [](store::Committed) {});
    ops::Lane interactive("t-i"), bulk("t-b"), media("t-m"), thumbs("t-t"), avatars("t-a");
    chat::Messenger m(path, writer, chat::Messenger::Lanes{interactive, bulk, media, thumbs, avatars},
                      [] { return std::shared_ptr<chat::Messenger::Socket>(); });
    std::promise<void> gate;
    std::shared_future<void> open = gate.get_future().share();
    media.post([open] { open.wait(); });  // the lane busy with an earlier download
    m.downloadMedia(1);
    m.cancelDownload(1);
    gate.set_value();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    media.stop();
    thumbs.stop();
    bulk.stop();
    writer.stop();
    EXPECT_EQ(mediaState(path), int64_t(db::MediaState::Cancelled));
}

// A cancel that comes after the download finished leaves the file and Done.
TEST(Ingest, cancelAfterDoneKeepsTheFile)
{
    TempDir dir;
    const std::string path = onePhoto(dir, int(db::MediaState::Done), "/x/a.jpg");
    store::Writer writer(path, [](store::Committed) {});
    ops::Lane interactive("t-i"), bulk("t-b"), media("t-m"), thumbs("t-t"), avatars("t-a");
    chat::Messenger m(path, writer, chat::Messenger::Lanes{interactive, bulk, media, thumbs, avatars},
                      [] { return std::shared_ptr<chat::Messenger::Socket>(); });
    m.cancelDownload(1);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    media.stop();
    thumbs.stop();
    bulk.stop();
    writer.stop();
    EXPECT_EQ(mediaState(path), int64_t(db::MediaState::Done));
    db::Db db(path, db::Mode::Reader);
    db::Stmt s = db.prepare("SELECT path FROM media WHERE msg = 1");
    ASSERT_TRUE(s.step());
    EXPECT_EQ(std::string(s.text(0)), "/x/a.jpg");
}

// Asked again after a cancel, the download runs (here it fails: no socket),
// instead of being taken for the old cancel.
TEST(Ingest, downloadAfterCancelRuns)
{
    TempDir dir;
    const std::string path = onePhoto(dir, int(db::MediaState::None), "");
    store::Writer writer(path, [](store::Committed) {});
    ops::Lane interactive("t-i"), bulk("t-b"), media("t-m"), thumbs("t-t"), avatars("t-a");
    chat::Messenger m(path, writer, chat::Messenger::Lanes{interactive, bulk, media, thumbs, avatars},
                      [] { return std::shared_ptr<chat::Messenger::Socket>(); });
    m.cancelDownload(1);
    m.downloadMedia(1);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    media.stop();
    thumbs.stop();
    bulk.stop();
    writer.stop();
    EXPECT_EQ(mediaState(path), int64_t(db::MediaState::Failed));
}

// A cancelled photo with no preview is not fetched again for its preview.
TEST(Ingest, cancelledPhotoNotRefetchedForPreview)
{
    TempDir dir;
    const std::string path = onePhoto(dir, int(db::MediaState::Cancelled), "");
    std::atomic<int> commits(0);
    store::Writer writer(path, [&](store::Committed) { ++commits; });
    ops::Lane interactive("t-i"), bulk("t-b"), media("t-m"), thumbs("t-t"), avatars("t-a");
    chat::Messenger m(path, writer, chat::Messenger::Lanes{interactive, bulk, media, thumbs, avatars},
                      [] { return std::shared_ptr<chat::Messenger::Socket>(); });
    bulk.stop();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const int before = commits;
    m.thumbnail(1);
    thumbs.stop();
    media.stop();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    EXPECT_EQ(commits.load(), before);
    writer.stop();
    EXPECT_EQ(mediaState(path), int64_t(db::MediaState::Cancelled));
}
