// Sup's tst_ingest (sup/tests/tst_ingest.cpp) on googletest: baileys events ->
// store records, LID -> phone number. Its media file tests (names, link expiry,
// stale downloads, previews) need chat/: they come with the messenger.

#include <optional>

#include <gtest/gtest.h>

#include "testutil.h"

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

    ASSERT_TRUE(!ingest::message(text("status@broadcast", "S1", "story"), canon));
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


