// WaCore's store and event-ingest rules (desktop x64, part of wacore_tests):
// the cases of Sup's tst_ingest, tst_records and tst_store, on our code.
//
//   MessageView  makeRow / isDisplayable: albums, templates and their header
//                media, placeholders, quotes, what is not a message.
//   Ingest       ingest.h, Client's rules as pure functions: chat ids
//                (broadcast lists), group authors from history, unread
//                semantics (offline "append"), reactions and receipts
//                (live and embedded in history), contacts and their LIDs,
//                re-uploaded media inside its envelope, the write guard
//                (a full disk keeps the event, reports, recovers).
//   StoreV2      the schema steps on a store.db written by the released
//                core (v1, kept in place), the backfills, newer and corrupt
//                files; LID merges, receipts and group ticks, acks and
//                nacks, edits reaching their quotes, revokes, tombstones,
//                reactions with time, quotes from the stored message,
//                Cyrillic search, full-text search, windows around a
//                message, a chat's media, the wipe, reads during a batch.
#include <gtest/gtest.h>
#include <sqlite3.h>
#include <yyjson.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "ingest.h"
#include "message_view.h"
#include "store.h"
#include "util.h"

#include <windows.h>  // after WAProto.pb.h (store.h): winnt.h's DELETE

namespace fs = std::filesystem;

namespace {

using wacore::ChatPatch;
using wacore::ContactPatch;
using wacore::MessageRow;
using wacore::Store;
namespace ingest = wacore::ingest;

// ------------------------------------------------------------------ helpers

fs::path gStoreRoot;

class StoreRoot : public ::testing::Environment {
 public:
  void SetUp() override {
    gStoreRoot = fs::temp_directory_path() / ("wacore-store-tests-" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(gStoreRoot, ec);
    fs::create_directories(gStoreRoot);
  }
  void TearDown() override {
    std::error_code ec;
    fs::remove_all(gStoreRoot, ec);
  }
};
::testing::Environment* const kStoreRoot = ::testing::AddGlobalTestEnvironment(new StoreRoot);

fs::path dbFile() {
  const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
  fs::path d = gStoreRoot / (std::string(info->test_suite_name()) + "." + info->name());
  fs::create_directories(d);
  return d / "store.db";
}

class Doc {
 public:
  explicit Doc(const std::string& text) : doc_(yyjson_read(text.data(), text.size(), 0)) {}
  ~Doc() { yyjson_doc_free(doc_); }
  Doc(const Doc&) = delete;
  Doc& operator=(const Doc&) = delete;
  yyjson_val* root() const { return doc_ ? yyjson_doc_get_root(doc_) : nullptr; }

 private:
  yyjson_doc* doc_;
};

yyjson_val* at(yyjson_val* arr, size_t i) { return yyjson_arr_get(arr, i); }
yyjson_val* get(yyjson_val* obj, const char* key) { return yyjson_obj_get(obj, key); }
bool has(yyjson_val* obj, const char* key) { return get(obj, key) != nullptr; }
std::string str(yyjson_val* obj, const char* key) {
  yyjson_val* v = get(obj, key);
  return yyjson_is_str(v) ? std::string(yyjson_get_str(v), yyjson_get_len(v)) : std::string("<missing>");
}
int64_t num(yyjson_val* obj, const char* key) {
  yyjson_val* v = get(obj, key);
  return yyjson_is_int(v) ? yyjson_get_sint(v) : INT64_MIN;
}
bool flag(yyjson_val* obj, const char* key) { return yyjson_is_true(get(obj, key)); }
size_t count(yyjson_val* arr) { return yyjson_arr_size(arr); }
using Strings = std::vector<std::string>;
Strings column(yyjson_val* arr, const char* key) {
  Strings out;
  for (size_t i = 0; i < count(arr); ++i) out.push_back(str(at(arr, i), key));
  return out;
}

const std::string kA = "79001111111@s.whatsapp.net";
const std::string kB = "79002222222@s.whatsapp.net";
const std::string kC = "79003333333@s.whatsapp.net";
const std::string kG = "120363000000000001@g.us";
const std::string kMe = "79009999999@s.whatsapp.net";

MessageRow row(const std::string& chat, const std::string& id, int64_t ts, const std::string& text = "hi",
               bool fromMe = false, const std::string& sender = "") {
  MessageRow r;
  r.chat = chat;
  r.id = id;
  r.ts = ts;
  r.kind = "text";
  r.text = text;
  r.fromMe = fromMe;
  r.sender = fromMe ? std::string() : (sender.empty() ? chat : sender);
  r.status = fromMe ? 1 : 0;
  return r;
}

wa::WAMessage text(const std::string& chat, const std::string& id, const std::string& body) {
  wa::WAMessage m;
  m.key.remoteJid = chat;
  m.key.id = id;
  m.info.mutable_message()->set_conversation(body);
  m.info.set_messagetimestamp(1700000000);
  return m;
}

wa::WAMessage withContent(const std::string& chat, const std::string& id) {
  wa::WAMessage m = text(chat, id, "");
  m.info.mutable_message()->Clear();
  return m;
}

// A resolver that knows the mappings it is told (Sup's Canon).
struct TestCanon {
  ingest::Canon canon;
  ingest::Resolve r = canon.resolver();
};

std::string chatJsonOf(Store& s, const std::string& jid) { return s.chatJson(jid); }

int64_t one(const fs::path& db, const std::string& sql) {
  sqlite3* raw = nullptr;
  sqlite3_open_v2(wacore::pathToUtf8(db).c_str(), &raw, SQLITE_OPEN_READONLY, nullptr);
  sqlite3_stmt* st = nullptr;
  int64_t v = -99;
  if (sqlite3_prepare_v2(raw, sql.c_str(), -1, &st, nullptr) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW)
    v = sqlite3_column_int64(st, 0);
  sqlite3_finalize(st);
  sqlite3_close(raw);
  return v;
}

std::string oneText(const fs::path& db, const std::string& sql) {
  sqlite3* raw = nullptr;
  sqlite3_open_v2(wacore::pathToUtf8(db).c_str(), &raw, SQLITE_OPEN_READONLY, nullptr);
  sqlite3_stmt* st = nullptr;
  std::string v = "<none>";
  if (sqlite3_prepare_v2(raw, sql.c_str(), -1, &st, nullptr) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) {
    const auto* p = reinterpret_cast<const char*>(sqlite3_column_text(st, 0));
    v = p ? std::string(p, size_t(sqlite3_column_bytes(st, 0))) : std::string("<null>");
  }
  sqlite3_finalize(st);
  sqlite3_close(raw);
  return v;
}

void drain(Store& s) {
  for (int i = 0; i < 1000 && s.backfillChunk(); ++i) {
  }
}

// ============================================================ message view

TEST(MessageView, TextQuoteAndDevice) {
  wa::WAMessage m = text("79001234567:5@s.whatsapp.net", "A1", "hi");
  m.info.set_pushname("Bob");
  m.info.set_status(proto::WebMessageInfo_Status_DELIVERY_ACK);
  TestCanon c;
  const std::string chat = ingest::chatIdOf(m.key, c.r);
  EXPECT_EQ(chat, "79001234567@s.whatsapp.net");  // device dropped
  const MessageRow r = wacore::makeRow(m, chat, ingest::authorOf(m, chat, c.r));
  EXPECT_EQ(r.sender, chat);
  EXPECT_EQ(r.kind, "text");
  EXPECT_EQ(r.text, "hi");
  EXPECT_EQ(r.status, 3);
  EXPECT_EQ(r.pushName, "Bob");
  EXPECT_FALSE(r.proto.empty());

  // A reply keeps its quote: id, author as sent, text and kind.
  wa::WAMessage reply = withContent(kG, "R1");
  auto* e = reply.info.mutable_message()->mutable_extendedtextmessage();
  e->set_text("yes");
  e->mutable_contextinfo()->set_stanzaid("Q1");
  e->mutable_contextinfo()->set_participant(kA);
  e->mutable_contextinfo()->mutable_quotedmessage()->mutable_imagemessage()->set_caption("cat");
  const MessageRow q = wacore::makeRow(reply, kG, kB);
  EXPECT_EQ(q.quotedId, "Q1");
  EXPECT_EQ(q.quotedSender, kA);
  EXPECT_EQ(q.quotedText, "cat");
  EXPECT_EQ(q.quotedKind, "image");
}

// Sup tst_ingest albumAndVoiceLevels: the album message is not shown; its
// photos point at it, the association also inside an envelope.
TEST(MessageView, AlbumParentHiddenAndMembersKeepTheirAlbum) {
  wa::WAMessage parent = withContent(kA, "ALB");
  parent.info.mutable_message()->mutable_albummessage()->set_expectedimagecount(2);
  EXPECT_FALSE(wacore::isDisplayable(parent));
  wa::WAMessage wrapped = withContent(kA, "ALB2");
  wrapped.info.mutable_message()->mutable_ephemeralmessage()->mutable_message()->mutable_albummessage();
  EXPECT_FALSE(wacore::isDisplayable(wrapped));

  wa::WAMessage photo = withContent(kA, "P1");
  photo.info.mutable_message()->mutable_imagemessage()->set_mimetype("image/jpeg");
  auto* a = photo.info.mutable_message()->mutable_messagecontextinfo()->mutable_messageassociation();
  a->set_associationtype(proto::MessageAssociation_AssociationType_MEDIA_ALBUM);
  a->mutable_parentmessagekey()->set_id("ALB");
  EXPECT_TRUE(wacore::isDisplayable(photo));
  EXPECT_EQ(wacore::makeRow(photo, kA, kA).album, "ALB");
  EXPECT_EQ(wacore::makeRow(text(kA, "T", "plain"), kA, kA).album, "");

  // Inside a view-once wrapper.
  wa::WAMessage once = withContent(kA, "P2");
  auto* inner = once.info.mutable_message()->mutable_viewoncemessagev2()->mutable_message();
  inner->mutable_videomessage()->set_seconds(3);
  auto* ia = inner->mutable_messagecontextinfo()->mutable_messageassociation();
  ia->set_associationtype(proto::MessageAssociation_AssociationType_MEDIA_ALBUM);
  ia->mutable_parentmessagekey()->set_id("ALB");
  const MessageRow o = wacore::makeRow(once, kA, kA);
  EXPECT_EQ(o.album, "ALB");
  EXPECT_TRUE(o.viewOnce);

  // Another association is not an album.
  wa::WAMessage other = withContent(kA, "P3");
  other.info.mutable_message()->mutable_imagemessage();
  auto* oa = other.info.mutable_message()->mutable_messagecontextinfo()->mutable_messageassociation();
  oa->set_associationtype(proto::MessageAssociation_AssociationType_MOTION_PHOTO);
  oa->mutable_parentmessagekey()->set_id("X");
  EXPECT_EQ(wacore::makeRow(other, kA, kA).album, "");

  // Voice levels and GIFs (present already, Sup's same test).
  wa::WAMessage voice = withContent(kA, "V1");
  auto* v = voice.info.mutable_message()->mutable_audiomessage();
  v->set_ptt(true);
  v->set_waveform(std::string("\x00\x32\x64", 3));
  const MessageRow vr = wacore::makeRow(voice, kA, kA);
  EXPECT_EQ(vr.kind, "ptt");
  EXPECT_EQ(std::string(vr.waveform.begin(), vr.waveform.end()), std::string("\x00\x32\x64", 3));
  wa::WAMessage gif = withContent(kA, "G1");
  gif.info.mutable_message()->mutable_videomessage()->set_gifplayback(true);
  EXPECT_EQ(wacore::makeRow(gif, kA, kA).kind, "gif");
}

// Sup tst_ingest templatesAndQuotes: WhatsApp's broadcasts, businesses and
// bots are not "unsupported": title, body and footer, a media header makes
// them a photo, video or document; their answers are text.
TEST(MessageView, TemplatesButtonsListsAndInteractive) {
  wa::WAMessage t = withContent("0@s.whatsapp.net", "T1");
  auto* h = t.info.mutable_message()->mutable_templatemessage()->mutable_hydratedtemplate();
  h->set_hydratedcontenttext("Protect your account");
  h->mutable_videomessage()->set_mimetype("video/mp4");
  h->mutable_videomessage()->set_seconds(19);
  h->mutable_videomessage()->set_filelength(1234);
  EXPECT_TRUE(wacore::isDisplayable(t));
  MessageRow r = wacore::makeRow(t, "0@s.whatsapp.net", "0@s.whatsapp.net");
  EXPECT_EQ(r.kind, "video");
  EXPECT_EQ(r.text, "Protect your account");
  EXPECT_EQ(r.seconds, 19u);
  EXPECT_EQ(r.size, 1234u);
  EXPECT_EQ(r.mime, "video/mp4");

  wa::WAMessage four = withContent(kA, "T2");
  auto* f = four.info.mutable_message()->mutable_templatemessage()->mutable_hydratedfourrowtemplate();
  f->set_hydratedtitletext("Title");
  f->set_hydratedcontenttext("Body");
  f->set_hydratedfootertext("Footer");
  r = wacore::makeRow(four, kA, kA);
  EXPECT_EQ(r.kind, "text");
  EXPECT_EQ(r.text, "Title\nBody\nFooter");

  wa::WAMessage it = withContent(kA, "T3");
  auto* im = it.info.mutable_message()->mutable_templatemessage()->mutable_interactivemessagetemplate();
  im->mutable_header()->set_title("Head");
  im->mutable_header()->mutable_imagemessage()->set_mimetype("image/jpeg");
  im->mutable_header()->mutable_imagemessage()->set_width(640);
  im->mutable_body()->set_text("Text");
  r = wacore::makeRow(it, kA, kA);
  EXPECT_EQ(r.kind, "image");
  EXPECT_EQ(r.text, "Head\nText");
  EXPECT_EQ(r.width, 640u);

  wa::WAMessage inter = withContent(kA, "T4");
  inter.info.mutable_message()->mutable_interactivemessage()->mutable_header()->set_title("Only a title");
  EXPECT_TRUE(wacore::isDisplayable(inter));
  EXPECT_EQ(wacore::makeRow(inter, kA, kA).text, "Only a title");

  wa::WAMessage doc = withContent(kA, "T5");
  auto* idoc = doc.info.mutable_message()->mutable_interactivemessage()->mutable_header()->mutable_documentmessage();
  idoc->set_filename("terms.pdf");
  idoc->set_mimetype("application/pdf");
  r = wacore::makeRow(doc, kA, kA);
  EXPECT_EQ(r.kind, "document");
  EXPECT_EQ(r.text, "terms.pdf");
  EXPECT_EQ(r.fileName, "terms.pdf");

  wa::WAMessage b = withContent(kA, "T6");
  auto* bm = b.info.mutable_message()->mutable_buttonsmessage();
  bm->set_text("Header");
  bm->set_contenttext("Content");
  bm->set_footertext("Foot");
  EXPECT_EQ(wacore::makeRow(b, kA, kA).text, "Header\nContent\nFoot");

  wa::WAMessage l = withContent(kA, "T7");
  l.info.mutable_message()->mutable_listmessage()->set_title("Menu");
  l.info.mutable_message()->mutable_listmessage()->set_description("Pick one");
  EXPECT_EQ(wacore::makeRow(l, kA, kA).text, "Menu\nPick one");

  wa::WAMessage resp = withContent(kA, "T8");
  resp.info.mutable_message()->mutable_interactiveresponsemessage()->mutable_body()->set_text("Done");
  EXPECT_TRUE(wacore::isDisplayable(resp));
  r = wacore::makeRow(resp, kA, kA);
  EXPECT_EQ(r.kind, "text");
  EXPECT_EQ(r.text, "Done");

  // The header's media is what a download gets.
  proto::Message storage;
  const proto::Message* hm = wacore::headerMediaOf(it.message(), storage);
  ASSERT_NE(hm, nullptr);
  EXPECT_TRUE(hm->has_imagemessage());
  EXPECT_EQ(wacore::headerMediaOf(four.message(), storage), nullptr);
}

// Sup tst_ingest:153: kept from linked devices by the sender - shown, not dropped.
TEST(MessageView, PlaceholderShown) {
  wa::WAMessage p = withContent(kA, "P1");
  p.info.mutable_message()->mutable_placeholdermessage();
  EXPECT_TRUE(wacore::isDisplayable(p));
  const MessageRow r = wacore::makeRow(p, kA, kA);
  EXPECT_EQ(r.kind, "placeholder");
  EXPECT_EQ(wacore::previewOf(r), "");  // the app writes the text
}

// Sup tst_ingest notStored.
TEST(MessageView, NotMessages) {
  wa::WAMessage reaction = withContent(kA, "R1");
  reaction.info.mutable_message()->mutable_reactionmessage()->set_text("+");
  EXPECT_FALSE(wacore::isDisplayable(reaction));
  wa::WAMessage protocol = withContent(kA, "P1");
  protocol.info.mutable_message()->mutable_protocolmessage()->set_type(proto::Message_ProtocolMessage_Type_REVOKE);
  EXPECT_FALSE(wacore::isDisplayable(protocol));
  wa::WAMessage transport = withContent(kA, "S1");
  transport.info.mutable_message()->mutable_senderkeydistributionmessage()->set_groupid(kG);
  EXPECT_FALSE(wacore::isDisplayable(transport));
  wa::WAMessage unknown = withContent(kA, "U1");
  unknown.info.mutable_message()->mutable_requestphonenumbermessage();
  EXPECT_TRUE(wacore::isDisplayable(unknown));  // something we cannot draw: "unsupported"
}

// ================================================================== ingest

// Sup tst_ingest lidResolved.
TEST(Ingest, LidResolvedByAltAndLearned) {
  TestCanon c;
  wa::WAMessage m = text("555@lid", "A2", "x");
  m.key.remoteJidAlt = "79990000000@s.whatsapp.net";
  EXPECT_EQ(ingest::chatIdOf(m.key, c.r), "79990000000@s.whatsapp.net");
  EXPECT_EQ(c.canon.jid("555@lid"), "79990000000@s.whatsapp.net");  // learned

  ingest::Canon mapped([](const std::string& lid) -> std::optional<std::string> {
    if (lid == "777@lid") return std::string("79005550000:3@s.whatsapp.net");
    return std::nullopt;
  });
  wa::WAMessage g = text(kG, "G1", "hello group");
  g.key.participant = "777@lid";
  EXPECT_EQ(ingest::authorOf(g, kG, mapped.resolver()), "79005550000@s.whatsapp.net");
  ingest::Canon unknown;
  EXPECT_EQ(unknown.jid("888@lid"), "888@lid");  // kept until a mapping arrives
}

// Sup tst_ingest groupAuthorFromHistory: live in the key, history in
// WebMessageInfo.participant.
TEST(Ingest, GroupAuthorFromHistory) {
  TestCanon c;
  c.canon.learn("555@lid", kB);
  wa::WAMessage m = text(kG, "G1", "hi");
  m.info.set_participant(kA);
  EXPECT_EQ(ingest::authorOf(m, kG, c.r), kA);
  m.info.set_participant("555:2@lid");
  EXPECT_EQ(ingest::authorOf(m, kG, c.r), kB);  // device dropped, LID mapped
  m.key.participant = kC;
  EXPECT_EQ(ingest::authorOf(m, kG, c.r), kC);  // the key wins
  wa::WAMessage one = text(kA, "O1", "hi");
  EXPECT_EQ(ingest::authorOf(one, kA, c.r), kA);
  one.key.fromMe = true;
  EXPECT_EQ(ingest::authorOf(one, kA, c.r), "");
}

// Sup ingest.cpp getChatId: someone's broadcast list goes to the chat with them.
TEST(Ingest, BroadcastListGoesToSender) {
  TestCanon c;
  wa::WAMessageKey k;
  k.remoteJid = "1600000000@broadcast";
  k.participant = kA;
  k.id = "B1";
  EXPECT_EQ(ingest::chatIdOf(k, c.r), kA);
  k.fromMe = true;  // ours to a list stays under it
  EXPECT_EQ(ingest::chatIdOf(k, c.r), "1600000000@broadcast");
  k.fromMe = false;
  k.participant.clear();
  EXPECT_EQ(ingest::chatIdOf(k, c.r), "");  // no author: no chat
  k.remoteJid = "status@broadcast";
  k.participant = kA;
  EXPECT_EQ(ingest::chatIdOf(k, c.r), "status@broadcast");  // statuses: the callers skip them
  k.remoteJid.clear();
  EXPECT_EQ(ingest::chatIdOf(k, c.r), "");
}

// The P0: what the server's offline queue delivers ("append") is unread too.
TEST(Ingest, OfflineAppendCountsUnread) {
  wa::WAMessage m = text(kA, "N1", "a");
  EXPECT_TRUE(ingest::countsUnread(m, "notify"));
  EXPECT_TRUE(ingest::countsUnread(m, "append"));
  EXPECT_FALSE(ingest::countsUnread(m, "history"));
  m.key.fromMe = true;  // our own echo
  EXPECT_FALSE(ingest::countsUnread(m, "append"));
  wa::WAMessage stub = text(kG, "S1", "");
  stub.info.set_messagestubtype(proto::WebMessageInfo_StubType_GROUP_PARTICIPANT_ADD);
  EXPECT_FALSE(ingest::countsUnread(stub, "append"));

  // In the store: counted once, receipts go out for it (takeUnread).
  Store s(dbFile());
  const wa::WAMessage offline = text(kA, "N1", "a");
  EXPECT_TRUE(s.upsertMessage(row(kA, "N1", 10), ingest::countsUnread(offline, "append")));
  EXPECT_FALSE(s.upsertMessage(row(kA, "N1", 10), ingest::countsUnread(offline, "append")));  // once
  EXPECT_EQ(s.unreadCount(kA), 1);
  ASSERT_EQ(s.takeUnread(kA, 10).size(), 1u);
}

// Sup tst_ingest unreadSemantics + the history fields item.
TEST(Ingest, UnreadSemantics) {
  TestCanon c;
  wa::Chat inc, read, marked, flagged;
  inc.set_id(kA);
  inc.set_unreadcount(2);
  read.set_id(kB);
  read.set_unreadcount(0);
  marked.set_id(kC);
  marked.set_unreadcount(0xFFFFFFFFu);
  flagged.set_id(kG);
  flagged.set_markedasunread(true);
  const ChatPatch pi = ingest::liveChatPatch(inc, false, c.r);
  EXPECT_FALSE(pi.unread.has_value());  // an increment: the store counts messages itself
  EXPECT_FALSE(pi.markedUnread);
  EXPECT_EQ(ingest::liveChatPatch(read, false, c.r).unread, 0);
  EXPECT_TRUE(ingest::liveChatPatch(marked, false, c.r).markedUnread);
  EXPECT_TRUE(ingest::liveChatPatch(flagged, false, c.r).markedUnread);
  EXPECT_EQ(ingest::liveChatPatch(inc, true, c.r).unread, 0);  // unreadCount: null

  // History: absolute; -1 and markedAsUnread are "marked".
  EXPECT_EQ(ingest::historyChatPatch(inc, 0, c.r).unread, 2);
  EXPECT_TRUE(ingest::historyChatPatch(marked, 0, c.r).markedUnread);
  EXPECT_FALSE(ingest::historyChatPatch(marked, 0, c.r).unread.has_value());
  EXPECT_TRUE(ingest::historyChatPatch(flagged, 0, c.r).markedUnread);
}

// Sup ingest.cpp chat(): a chunk changes only what it carries.
TEST(Ingest, HistoryChunkKeepsAbsentFields) {
  TestCanon c;
  wa::Chat bare;
  bare.set_id(kA);
  bare.set_conversationtimestamp(100);
  const ChatPatch p = ingest::historyChatPatch(bare, 150, c.r);
  EXPECT_FALSE(p.unread.has_value());
  EXPECT_FALSE(p.archived.has_value());
  EXPECT_FALSE(p.pinned.has_value());
  EXPECT_FALSE(p.markedUnread);
  EXPECT_EQ(p.ts, 150);

  Store s(dbFile());
  ChatPatch first;
  first.jid = kA;
  first.archived = true;
  first.pinned = true;
  first.unread = 3;
  s.upsertChat(first);
  s.upsertChat(p);
  Doc d(s.chatJson(kA));
  EXPECT_TRUE(flag(d.root(), "archived"));
  EXPECT_TRUE(flag(d.root(), "pinned"));
  EXPECT_EQ(num(d.root(), "unread"), 3);

  wa::Chat full = bare;
  full.set_archived(false);
  full.set_pinned(0);
  s.upsertChat(ingest::historyChatPatch(full, 0, c.r));
  Doc e(s.chatJson(kA));
  EXPECT_FALSE(flag(e.root(), "archived"));
  EXPECT_FALSE(flag(e.root(), "pinned"));
}

// Sup tst_ingest reactionFromLidSenderMapsToPn.
TEST(Ingest, ReactionsLiveAndEmbedded) {
  TestCanon c;
  c.canon.learn("111@lid", "79005555555@s.whatsapp.net");
  proto::MessageKey live;
  live.set_remotejid(kG);
  live.set_participant("111@lid");
  EXPECT_EQ(ingest::reactorOf(live, kG, c.r), "79005555555@s.whatsapp.net");
  proto::MessageKey ours;
  ours.set_fromme(true);
  EXPECT_EQ(ingest::reactorOf(ours, kA, c.r), "");
  proto::MessageKey theirs;
  theirs.set_remotejid(kA);
  EXPECT_EQ(ingest::reactorOf(theirs, kA, c.r), kA);

  wa::WAMessage hist = text(kA, "H1", "old");
  proto::Reaction* r = hist.info.add_reactions();
  r->mutable_key()->set_fromme(true);
  r->set_text("\xE2\x9D\xA4");
  r->set_sendertimestampms(1600000000000);
  proto::UserReceipt* u = hist.info.add_userreceipt();
  u->set_userjid("79006666666:4@s.whatsapp.net");
  u->set_receipttimestamp(1600000001);
  std::vector<ingest::Reaction> reactions;
  std::vector<ingest::Receipt> receipts;
  ingest::embedded(hist, kA, c.r, reactions, receipts);
  ASSERT_EQ(reactions.size(), 1u);
  EXPECT_EQ(reactions[0].chat, kA);
  EXPECT_EQ(reactions[0].id, "H1");
  EXPECT_EQ(reactions[0].sender, "");
  EXPECT_EQ(reactions[0].ts, 1600000000000);
  ASSERT_EQ(receipts.size(), 1u);
  EXPECT_EQ(receipts[0].participant, "79006666666@s.whatsapp.net");
  EXPECT_EQ(receipts[0].status, 3);
}

// Sup tst_ingest groupReceiptPerParticipant.
TEST(Ingest, GroupReceiptPerParticipant) {
  TestCanon c;
  proto::UserReceipt read;
  read.set_userjid("79006666666@s.whatsapp.net");
  read.set_receipttimestamp(1700000000);
  read.set_readtimestamp(1700000060);
  auto r = ingest::receiptOf(kG, "M1", read, c.r);
  ASSERT_TRUE(r.has_value());
  EXPECT_EQ(r->status, 4);
  EXPECT_EQ(r->ts, 1700000060000);
  proto::UserReceipt delivered;
  delivered.set_userjid("79007777777:3@s.whatsapp.net");
  delivered.set_receipttimestamp(1700000000);
  r = ingest::receiptOf(kG, "M1", delivered, c.r);
  ASSERT_TRUE(r.has_value());
  EXPECT_EQ(r->participant, "79007777777@s.whatsapp.net");  // device dropped
  EXPECT_EQ(r->status, 3);
  proto::UserReceipt played;
  played.set_userjid(kA);
  played.set_playedtimestamp(5);
  EXPECT_EQ(ingest::receiptOf(kG, "M1", played, c.r)->status, 5);
  proto::UserReceipt nothing;
  nothing.set_userjid(kA);
  EXPECT_FALSE(ingest::receiptOf(kG, "M1", nothing, c.r).has_value());
}

// Sup tst_ingest contactsBringMappings.
TEST(Ingest, ContactsBringMappings) {
  TestCanon c;
  wa::Contact lidOnly;
  lidOnly.id = "555@lid";
  lidOnly.phoneNumber = "79990000000@s.whatsapp.net";
  lidOnly.name = "Alice";
  ingest::ContactRecord r = ingest::contactOf(lidOnly, c.r);
  EXPECT_EQ(r.patch.jid, "79990000000@s.whatsapp.net");
  EXPECT_EQ(r.patch.lid, std::optional<std::string>("555@lid"));  // the LID kept with the number
  ASSERT_TRUE(r.mapping.has_value());
  EXPECT_EQ(r.mapping->second, "79990000000@s.whatsapp.net");

  wa::Contact pn;
  pn.id = "79990000001:2@s.whatsapp.net";
  pn.lid = "556@lid";
  pn.imgUrl = "changed";
  r = ingest::contactOf(pn, c.r);
  EXPECT_EQ(r.patch.jid, "79990000001@s.whatsapp.net");
  EXPECT_EQ(r.mapping->first, "556@lid");
  EXPECT_TRUE(r.avatarChanged);

  wa::Contact unknown;
  unknown.id = "557@lid";
  r = ingest::contactOf(unknown, c.r);
  EXPECT_EQ(r.patch.jid, "557@lid");
  EXPECT_FALSE(r.mapping.has_value());
}

// The re-upload of expired media keeps the stored message's envelope (the
// checker's correction of Sup's tst_records reuploadedMediaUpdatesRaw).
TEST(Ingest, ReuploadKeepsEnvelope) {
  proto::Message stored;
  auto* img = stored.mutable_ephemeralmessage()->mutable_message()->mutable_imagemessage();
  img->set_url("https://mmg.whatsapp.net/v/old");
  img->set_directpath("/v/old");
  img->set_caption("cat");
  auto* a = stored.mutable_messagecontextinfo()->mutable_messageassociation();
  a->set_associationtype(proto::MessageAssociation_AssociationType_MEDIA_ALBUM);
  a->mutable_parentmessagekey()->set_id("ALB");
  proto::Message fresh;
  fresh.mutable_imagemessage()->set_url("https://mmg.whatsapp.net/v/new");
  fresh.mutable_imagemessage()->set_directpath("/v/new");
  fresh.mutable_imagemessage()->set_caption("cat");
  ASSERT_TRUE(ingest::replaceMedia(stored, fresh));
  ASSERT_TRUE(stored.has_ephemeralmessage());
  EXPECT_EQ(stored.ephemeralmessage().message().imagemessage().directpath(), "/v/new");
  EXPECT_EQ(wacore::albumOf(stored), "ALB");

  proto::Message once;
  once.mutable_viewoncemessagev2()->mutable_message()->mutable_videomessage()->set_url("https://x/old");
  proto::Message freshVideo;
  freshVideo.mutable_videomessage()->set_url("https://x/new");
  ASSERT_TRUE(ingest::replaceMedia(once, freshVideo));
  EXPECT_EQ(once.viewoncemessagev2().message().videomessage().url(), "https://x/new");

  proto::Message tpl;
  tpl.mutable_templatemessage()->mutable_hydratedtemplate()->mutable_imagemessage()->set_url("https://x/old");
  tpl.mutable_templatemessage()->mutable_hydratedtemplate()->set_hydratedcontenttext("Body");
  ASSERT_TRUE(ingest::replaceMedia(tpl, fresh));
  EXPECT_EQ(tpl.templatemessage().hydratedtemplate().imagemessage().directpath(), "/v/new");
  EXPECT_EQ(tpl.templatemessage().hydratedtemplate().hydratedcontenttext(), "Body");

  proto::Message plain;
  plain.set_conversation("no media");
  EXPECT_FALSE(ingest::replaceMedia(plain, fresh));
  EXPECT_FALSE(ingest::replaceMedia(stored, plain));  // no media in the update: nothing to take
}

// A clock the tests move by hand (WriteGuard's retry time).
struct TestClock {
  ingest::WriteGuard::Clock::time_point t = ingest::WriteGuard::Clock::time_point(std::chrono::hours(1));
  std::function<ingest::WriteGuard::Clock::time_point()> fn() {
    return [this] { return t; };
  }
};

// Sup writer.cpp / tst_store diskFullState: a full disk keeps the events,
// says so once, writes them in order when there is room, says so again. The
// oldest is tried again only when the retry time has come: the events in
// between go behind it untried (not one failing write each).
TEST(Ingest, WriteGuardKeepsEventsWhileFull) {
  std::vector<std::string> reports;
  TestClock clock;
  ingest::WriteGuard::Limits limits;
  limits.events = 3;
  ingest::WriteGuard guard([&](const std::string& e) { reports.push_back(e); }, limits, clock.fn());
  bool full = true;
  int attempts = 0;
  std::vector<int> written;
  auto event = [&](int n) {
    return [&, n] {
      ++attempts;
      if (full) throw wacore::StoreError(13, "database or disk is full");
      written.push_back(n);
    };
  };
  auto copy = [&](int n) { return [&, n] { return ingest::WriteGuard::Copy{event(n), 100}; }; };
  for (int n = 1; n <= 4; ++n) guard.run("event", event(n), copy(n));
  EXPECT_EQ(reports, (Strings{"full"}));
  EXPECT_EQ(attempts, 1);          // the first failed; the rest went behind it untried
  EXPECT_EQ(guard.pending(), 3u);  // the oldest went: at most `events`
  EXPECT_EQ(guard.pendingBytes(), 300u);
  full = false;
  EXPECT_FALSE(guard.retry());  // not before the retry time
  EXPECT_EQ(attempts, 1);
  clock.t += limits.retry;
  guard.run("event", event(5), copy(5));
  EXPECT_EQ(written, (std::vector<int>{2, 3, 4, 5}));  // in order, kept ones first
  EXPECT_EQ(reports, (Strings{"full", ""}));
  EXPECT_EQ(guard.pending(), 0u);
  EXPECT_EQ(guard.pendingBytes(), 0u);

  // The client's timer: retry() when the time has come, retry(true) at once.
  full = true;
  guard.run("event", event(6), copy(6));
  full = false;
  EXPECT_FALSE(guard.retry());
  EXPECT_TRUE(guard.retry(true));
  EXPECT_EQ(written.back(), 6);
  EXPECT_EQ(reports, (Strings{"full", "", "full", ""}));

  // A history chunk that failed is not kept; the next event is not tried
  // before the retry time either (the disk is still full), but kept.
  full = true;
  attempts = 0;
  guard.run("history", event(7), [] { return ingest::WriteGuard::Copy{}; });
  EXPECT_EQ(attempts, 1);
  EXPECT_EQ(guard.pending(), 0u);
  guard.run("event", event(8), copy(8));
  EXPECT_EQ(attempts, 1);
  EXPECT_EQ(guard.pending(), 1u);
  full = false;
  clock.t += limits.retry;
  guard.run("event", event(9), copy(9));
  EXPECT_EQ(written, (std::vector<int>{2, 3, 4, 5, 6, 8, 9}));
  EXPECT_EQ(reports, (Strings{"full", "", "full", "", "full", ""}));

  // Anything else: that event is dropped, nothing kept, nothing escapes.
  guard.run("bad", [] { throw wacore::StoreError(19, "constraint failed"); }, {});
  guard.run("worse", [] { throw std::runtime_error("parse error"); }, {});
  EXPECT_EQ(guard.pending(), 0u);
  guard.run("corrupt", [] { throw wacore::StoreError(11, "database disk image is malformed"); }, {});
  EXPECT_EQ(reports, (Strings{"full", "", "full", "", "full", "", "corrupt"}));
}

// What is kept is bounded by its size: a copy too large is not kept, the
// oldest go to make room, an event without a copy (a history chunk) is not
// kept at all; clear() (logout) forgets everything.
TEST(Ingest, WriteGuardBoundsWhatItKeeps) {
  std::vector<std::string> reports;
  TestClock clock;
  ingest::WriteGuard::Limits limits;
  limits.bytes = 1000;
  limits.eventBytes = 600;
  ingest::WriteGuard guard([&](const std::string& e) { reports.push_back(e); }, limits, clock.fn());
  bool full = true;
  std::vector<int> written;
  auto event = [&](int n) {
    return [&, n] {
      if (full) throw wacore::StoreError(13, "database or disk is full");
      written.push_back(n);
    };
  };
  auto copy = [&](int n, size_t bytes) { return [&, n, bytes] { return ingest::WriteGuard::Copy{event(n), bytes}; }; };
  guard.run("e1", event(1), copy(1, 400));
  guard.run("e2", event(2), copy(2, 700));  // too large to keep
  guard.run("e3", event(3), copy(3, 500));
  EXPECT_EQ(guard.pending(), 2u);
  EXPECT_EQ(guard.pendingBytes(), 900u);
  guard.run("e4", event(4), copy(4, 300));  // 1200 > 1000: the oldest goes
  EXPECT_EQ(guard.pending(), 2u);
  EXPECT_EQ(guard.pendingBytes(), 800u);
  guard.run("history", event(99), [] { return ingest::WriteGuard::Copy{}; });  // never kept
  guard.run("ack", event(98), {});                                             // no copy: not kept
  EXPECT_EQ(guard.pending(), 2u);
  full = false;
  clock.t += limits.retry;
  EXPECT_TRUE(guard.retry());
  EXPECT_EQ(written, (std::vector<int>{3, 4}));

  full = true;
  guard.run("e5", event(5), copy(5, 10));
  EXPECT_EQ(guard.pending(), 1u);
  guard.clear();
  EXPECT_EQ(guard.pending(), 0u);
  EXPECT_EQ(guard.pendingBytes(), 0u);
  full = false;
  guard.run("e6", event(6), copy(6, 10));
  EXPECT_EQ(written, (std::vector<int>{3, 4, 6}));  // e5 belonged to the wiped store

  // The store said "full" itself (a schema step at open): not said again,
  // and the first write that works says "".
  reports.clear();
  guard.note("full");
  guard.run("e7", event(7), copy(7, 10));
  EXPECT_EQ(reports, (Strings{""}));
}

// The client's retry timer follows waiting(): it is armed whenever an event
// is kept - not only when "full" is first said (a history chunk dropped
// said it, and later events were kept with no timer) - and goes on while
// the disk is full with nothing kept, retry() then trying the probe (a
// small write): room again is the recovery, said as "". So is a "full" from
// a schema step at open (note).
TEST(Ingest, WriteGuardTimerFollowsWhatWaits) {
  std::vector<std::string> reports;
  TestClock clock;
  ingest::WriteGuard::Limits limits;
  ingest::WriteGuard guard([&](const std::string& e) { reports.push_back(e); }, limits, clock.fn());
  int armed = 0, probes = 0;
  bool full = true;
  guard.setKept([&] { ++armed; });
  guard.setProbe([&] {
    ++probes;
    if (full) throw wacore::StoreError(13, "database or disk is full");
  });
  std::vector<int> written;
  auto event = [&](int n) {
    return [&, n] {
      if (full) throw wacore::StoreError(13, "database or disk is full");
      written.push_back(n);
    };
  };
  auto copy = [&](int n) { return [&, n] { return ingest::WriteGuard::Copy{event(n), 100}; }; };

  // A history chunk: "full" said, nothing kept, nothing armed by a keep.
  guard.run("history", event(1), [] { return ingest::WriteGuard::Copy{}; });
  EXPECT_EQ(reports, (Strings{"full"}));
  EXPECT_EQ(armed, 0);
  EXPECT_TRUE(guard.waiting());
  // The timer ("full" armed it) with nothing kept: the probe - still full.
  EXPECT_FALSE(guard.retry(true));
  EXPECT_EQ(probes, 1);
  EXPECT_TRUE(guard.waiting());
  // Events kept now, "full" not said again: each keep arms the timer.
  guard.run("event", event(2), copy(2));
  guard.run("event", event(3), copy(3));
  EXPECT_EQ(reports, (Strings{"full"}));
  EXPECT_EQ(armed, 2);
  EXPECT_EQ(guard.pending(), 2u);
  // Room again: the timer writes them, oldest first, with no event to come.
  full = false;
  EXPECT_TRUE(guard.retry(true));
  EXPECT_EQ(written, (std::vector<int>{2, 3}));
  EXPECT_EQ(reports, (Strings{"full", ""}));
  EXPECT_EQ(probes, 1);  // kept events were the probe
  EXPECT_FALSE(guard.waiting());
  EXPECT_TRUE(guard.retry(true));  // nothing waits: done, no probe
  EXPECT_EQ(probes, 1);

  // "full" from a schema step at open: waiting with nothing kept; the probe
  // sees the room, and that is said.
  reports.clear();
  guard.note("full");
  EXPECT_TRUE(guard.waiting());
  full = true;
  EXPECT_FALSE(guard.retry(true));
  full = false;
  EXPECT_TRUE(guard.retry(true));
  EXPECT_EQ(reports, (Strings{""}));
  EXPECT_FALSE(guard.waiting());

  // Another failure of the probe (not a full disk) is no recovery either.
  guard.note("full");
  guard.setProbe([] { throw wacore::StoreError(11, "database disk image is malformed"); });
  EXPECT_FALSE(guard.retry(true));
  EXPECT_TRUE(guard.waiting());
  // Without a probe, a full disk with nothing kept waits for an event.
  ingest::WriteGuard bare([&](const std::string&) {}, limits, clock.fn());
  bare.note("full");
  EXPECT_FALSE(bare.retry(true));
  EXPECT_TRUE(bare.waiting());
}

// The LIDs a stored message's snapshot names (who reacted, whose receipts it
// lists), without a device: what the replay looks up first. Ours and phone
// numbers are not among them.
TEST(Ingest, EmbeddedLidsOfASnapshot) {
  proto::WebMessageInfo info;
  auto* r1 = info.add_reactions();
  r1->mutable_key()->set_participant("777:5@lid");
  auto* r2 = info.add_reactions();
  r2->mutable_key()->set_remotejid("778@lid");  // a 1:1 chat's other side
  auto* r3 = info.add_reactions();
  r3->mutable_key()->set_participant(kA);
  auto* r4 = info.add_reactions();
  r4->mutable_key()->set_fromme(true);
  r4->mutable_key()->set_participant("700@lid");
  info.add_userreceipt()->set_userjid("779:2@lid");
  info.add_userreceipt()->set_userjid("777@lid");
  info.add_userreceipt()->set_userjid(kB);
  EXPECT_EQ(ingest::embeddedLids(info), (Strings{"777@lid", "778@lid", "779@lid"}));
}

// A LID mapping is a LID and a phone number, either way round; anything else
// is none (BaileysCPP forwards LidMappingUpdate unchecked).
TEST(Ingest, LidPairsAreALidAndANumber) {
  using P = std::pair<std::string, std::string>;
  EXPECT_EQ(ingest::lidPair("555:3@lid", "79001111111:2@s.whatsapp.net"), std::optional<P>(P{"555@lid", kA}));
  EXPECT_EQ(ingest::lidPair(kA, "555@lid"), std::optional<P>(P{"555@lid", kA}));  // swapped
  EXPECT_FALSE(ingest::lidPair(kA, kB).has_value());
  EXPECT_FALSE(ingest::lidPair("555@lid", "556@lid").has_value());
  EXPECT_FALSE(ingest::lidPair("555@lid", kG).has_value());
  EXPECT_FALSE(ingest::lidPair("", kA).has_value());
  TestCanon c;
  c.canon.learn(kA, "555@lid");    // the other way round: still the mapping
  c.canon.learn("556@lid", "557@lid");  // two LIDs: no mapping
  EXPECT_EQ(c.r("555@lid", ""), kA);
  EXPECT_EQ(c.r("556@lid", ""), "556@lid");
}

// resolveLids: a LID the key store had no number for is not asked again at
// every open, only once a mapping for it has come.
TEST(Ingest, LidMissesAreAskedAgainOnlyWhenMapped) {
  ingest::LidMisses misses;
  EXPECT_EQ(misses.toAsk({"1@lid", "2@lid"}), (Strings{"1@lid", "2@lid"}));
  misses.missed("1@lid");
  misses.missed("2@lid");
  EXPECT_TRUE(misses.toAsk({"1@lid", "2@lid"}).empty());
  EXPECT_EQ(misses.toAsk({"1@lid", "3@lid"}), (Strings{"3@lid"}));
  misses.mapped("2@lid");
  EXPECT_EQ(misses.toAsk({"1@lid", "2@lid"}), (Strings{"2@lid"}));
  misses.clear();
  EXPECT_EQ(misses.size(), 0u);
}

// ================================================================= store v2

// The schema of the released core (store.cpp kSchemaV1 as of ac13ab5).
const char* kReleasedSchema = R"sql(
CREATE TABLE IF NOT EXISTS chats(
  jid TEXT PRIMARY KEY, name TEXT, is_group INTEGER NOT NULL DEFAULT 0,
  unread INTEGER NOT NULL DEFAULT 0, last_ts INTEGER NOT NULL DEFAULT 0, last_id TEXT,
  last_from_me INTEGER NOT NULL DEFAULT 0, last_sender TEXT, last_preview TEXT, last_kind TEXT,
  last_status INTEGER NOT NULL DEFAULT 0, archived INTEGER NOT NULL DEFAULT 0,
  pinned INTEGER NOT NULL DEFAULT 0, muted_until INTEGER NOT NULL DEFAULT 0,
  ephemeral INTEGER NOT NULL DEFAULT 0, read_only INTEGER NOT NULL DEFAULT 0);
CREATE INDEX IF NOT EXISTS chats_by_ts ON chats(archived, pinned DESC, last_ts DESC);
CREATE TABLE IF NOT EXISTS contacts(
  jid TEXT PRIMARY KEY, lid TEXT, phone TEXT, name TEXT, notify TEXT, verified TEXT, status TEXT);
CREATE TABLE IF NOT EXISTS messages(
  chat TEXT NOT NULL, id TEXT NOT NULL, from_me INTEGER NOT NULL, sender TEXT, push_name TEXT,
  ts INTEGER NOT NULL, kind TEXT, text TEXT, status INTEGER NOT NULL DEFAULT 0,
  forwarded INTEGER NOT NULL DEFAULT 0, edited INTEGER NOT NULL DEFAULT 0,
  starred INTEGER NOT NULL DEFAULT 0, view_once INTEGER NOT NULL DEFAULT 0,
  quoted_id TEXT, quoted_sender TEXT, quoted_text TEXT, quoted_kind TEXT,
  mime TEXT, width INTEGER, height INTEGER, seconds INTEGER, size INTEGER, file_name TEXT,
  animated INTEGER NOT NULL DEFAULT 0, lottie INTEGER NOT NULL DEFAULT 0,
  thumb BLOB, waveform BLOB, extra TEXT, mentions TEXT, media_path TEXT,
  unread INTEGER NOT NULL DEFAULT 0, proto BLOB,
  PRIMARY KEY(chat, id));
CREATE INDEX IF NOT EXISTS messages_by_ts ON messages(chat, ts DESC, id DESC);
CREATE INDEX IF NOT EXISTS messages_by_id ON messages(id);
CREATE TABLE IF NOT EXISTS reactions(
  chat TEXT NOT NULL, id TEXT NOT NULL, sender TEXT NOT NULL, emoji TEXT NOT NULL,
  PRIMARY KEY(chat, id, sender));
CREATE TABLE IF NOT EXISTS groups_meta(jid TEXT PRIMARY KEY, subject TEXT, json TEXT, fetched INTEGER);
CREATE TABLE IF NOT EXISTS kv(k TEXT PRIMARY KEY, v TEXT);
)sql";

void rawMessage(sqlite3* db, const std::string& chat, const std::string& id, int fromMe, const std::string& sender,
                int64_t ts, const std::string& kind, const std::string& textValue, const proto::WebMessageInfo& info) {
  sqlite3_stmt* st = nullptr;
  ASSERT_EQ(sqlite3_prepare_v2(db,
                               "INSERT INTO messages(chat,id,from_me,sender,ts,kind,text,proto) VALUES(?,?,?,?,?,?,?,?)",
                               -1, &st, nullptr),
            SQLITE_OK);
  const std::string blob = info.SerializeAsString();
  sqlite3_bind_text(st, 1, chat.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(st, 2, id.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int(st, 3, fromMe);
  sqlite3_bind_text(st, 4, sender.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int64(st, 5, ts);
  sqlite3_bind_text(st, 6, kind.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(st, 7, textValue.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_blob(st, 8, blob.data(), int(blob.size()), SQLITE_TRANSIENT);
  ASSERT_EQ(sqlite3_step(st), SQLITE_DONE);
  sqlite3_finalize(st);
}

// A store.db as the released core wrote it (user_version 0), with what the
// steps and backfills read again; migrated in place, nothing lost.
TEST(StoreV2, MigratesTheReleasedSchemaInPlace) {
  const fs::path db = dbFile();
  {
    sqlite3* raw = nullptr;
    ASSERT_EQ(sqlite3_open(wacore::pathToUtf8(db).c_str(), &raw), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(raw, kReleasedSchema, nullptr, nullptr, nullptr), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(raw, ("INSERT INTO chats(jid,is_group,name,last_ts,unread,archived) VALUES"
                                 "('" + kG + "',1,'Family',50,2,0),('" + kA + "',0,NULL,40,1,1),"
                                 "('1600000000@broadcast',0,NULL,30,0,0);"
                                 "INSERT INTO contacts(jid,lid,name) VALUES('" + kB + "','555@lid','Bob B.');"
                                 "INSERT INTO contacts(jid,notify) VALUES('" + kA + "','Alice');"
                                 "INSERT INTO groups_meta(jid,subject,json,fetched) VALUES('" + kG +
                                 "','Family','{\"participants\":[{\"jid\":\"a\"},{\"jid\":\"b\"},{\"jid\":\"c\"}]}',1);"
                                 "INSERT INTO kv(k,v) VALUES('waVersion','2.3000.1'),('lastRule','1');")
                                    .c_str(),
                           nullptr, nullptr, nullptr),
              SQLITE_OK);
    // A group message from history: the group as its author (the old bug).
    proto::WebMessageInfo g1;
    g1.mutable_key()->set_remotejid(kG);
    g1.mutable_key()->set_id("G1");
    g1.set_participant("555:3@lid");
    g1.set_pushname("Bobby");
    g1.mutable_message()->set_conversation("hello from history");
    rawMessage(raw, kG, "G1", 0, kG, 50, "text", "hello from history", g1);
    // An album message shown as unsupported, and its photo.
    proto::WebMessageInfo alb;
    alb.mutable_message()->mutable_albummessage()->set_expectedimagecount(2);
    rawMessage(raw, kA, "ALB", 0, kA, 40, "unsupported", "", alb);
    proto::WebMessageInfo p1;
    p1.mutable_message()->mutable_imagemessage()->set_mimetype("image/jpeg");
    auto* as = p1.mutable_message()->mutable_messagecontextinfo()->mutable_messageassociation();
    as->set_associationtype(proto::MessageAssociation_AssociationType_MEDIA_ALBUM);
    as->mutable_parentmessagekey()->set_id("ALB");
    rawMessage(raw, kA, "P1", 0, kA, 39, "image", "", p1);
    // A four-row template stored as unsupported.
    proto::WebMessageInfo t1;
    auto* f = t1.mutable_message()->mutable_templatemessage()->mutable_hydratedfourrowtemplate();
    f->set_hydratedtitletext("Title");
    f->set_hydratedcontenttext("Body");
    f->mutable_videomessage()->set_seconds(19);
    f->mutable_videomessage()->set_mimetype("video/mp4");
    rawMessage(raw, kA, "T1", 0, kA, 38, "unsupported", "", t1);
    // Old text, for the full-text index.
    proto::WebMessageInfo x1;
    x1.mutable_message()->set_conversation("\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82, \xD0\x81\xD0\xB6\xD0\xB8\xD0\xBA");
    rawMessage(raw, kA, "X1", 0, kA, 37, "text", x1.message().conversation(), x1);
    // Someone's broadcast-list message, kept under the list.
    proto::WebMessageInfo b1;
    b1.mutable_message()->set_conversation("to my list");
    rawMessage(raw, "1600000000@broadcast", "B1", 0, kA, 30, "text", "to my list", b1);
    ASSERT_EQ(sqlite3_exec(raw, ("INSERT INTO reactions(chat,id,sender,emoji) VALUES('" + kA + "','X1','" + kB +
                                 "','+')").c_str(),
                           nullptr, nullptr, nullptr),
              SQLITE_OK);
    sqlite3_close(raw);
  }
  {
    Store s(db);
    EXPECT_EQ(s.schemaVersion(), Store::kSchemaVersion);
    // Kept: the chats, their flags, names, kv.
    Doc g(s.chatJson(kG));
    EXPECT_EQ(str(g.root(), "title"), "Family");
    EXPECT_EQ(num(g.root(), "unread"), 2);
    Doc a(s.chatJson(kA));
    EXPECT_TRUE(flag(a.root(), "archived"));
    EXPECT_EQ(s.kvGet("waVersion"), "2.3000.1");
    // The step's columns, their defaults; the old reaction kept.
    EXPECT_EQ(one(db, "SELECT COUNT(*) FROM pragma_table_info('messages') WHERE name IN ('album','send_error',"
                      "'members','quoted_from_me')"),
              4);
    EXPECT_EQ(one(db, "SELECT ts FROM reactions WHERE id='X1'"), 0);
    // What reads every row is not done while the store opens (the app's
    // window thread at launch): the LID indexes, the groups' sizes, the
    // broadcast-list move wait for the backfill.
    EXPECT_EQ(one(db, "SELECT COUNT(*) FROM sqlite_master WHERE type='index' AND name IN"
                      " ('messages_lid_sender','messages_lid_quoted','reactions_lid')"),
              0);
    EXPECT_EQ(one(db, "SELECT members FROM groups_meta"), 0);
    EXPECT_EQ(oneText(db, "SELECT chat FROM messages WHERE id='B1'"), "1600000000@broadcast");
    // Not indexed yet (the backfill does it); new rows are at once.
    EXPECT_EQ(s.searchMessagesJson("\xD0\xB5\xD0\xB6\xD0\xB8\xD0\xBA", "", 10, 0, ""), "[]");
    s.upsertMessage(row(kB, "NEW", 60, "station"), false);
    Doc fresh(s.searchMessagesJson("stat", "", 10, 0, ""));
    EXPECT_EQ(column(fresh.root(), "id"), (Strings{"NEW"}));

    std::vector<std::string> changed;
    while (s.backfillChunk(&changed)) {
    }
    EXPECT_FALSE(changed.empty());
    EXPECT_NE(std::find(changed.begin(), changed.end(), "1600000000@broadcast"), changed.end());  // gone: reported
    // Done by the backfill: the indexes, the sizes, the broadcast-list
    // message in the sender's chat and the list's chat gone.
    EXPECT_EQ(one(db, "SELECT COUNT(*) FROM sqlite_master WHERE type='index' AND name IN"
                      " ('messages_lid_sender','messages_lid_quoted','reactions_lid')"),
              3);
    EXPECT_EQ(one(db, "SELECT members FROM groups_meta"), 3);
    EXPECT_EQ(oneText(db, "SELECT chat FROM messages WHERE id='B1'"), kA);
    EXPECT_FALSE(s.chatExists("1600000000@broadcast"));
    // Found now, any case, ё as е.
    Doc found(s.searchMessagesJson("\xD0\xB5\xD0\xB6\xD0\xB8\xD0\xBA", "", 10, 0, ""));
    EXPECT_EQ(column(found.root(), "id"), (Strings{"X1"}));
    // The album message is gone; its photo knows its album.
    EXPECT_EQ(one(db, "SELECT COUNT(*) FROM messages WHERE id='ALB'"), 0);
    Doc p(s.messageJson(kA, "P1"));
    EXPECT_EQ(str(p.root(), "album"), "ALB");
    // The template is a video with its text (a media header has no title
    // text: one oneof).
    Doc t(s.messageJson(kA, "T1"));
    EXPECT_EQ(str(t.root(), "kind"), "video");
    EXPECT_EQ(str(t.root(), "text"), "Body");
    EXPECT_EQ(num(get(t.root(), "media"), "seconds"), 19);
    // The group message has its author: the LID mapped by the contact's lid.
    Doc gm(s.messageJson(kG, "G1"));
    EXPECT_EQ(str(gm.root(), "sender"), kB);
    EXPECT_EQ(str(gm.root(), "senderName"), "Bob B.");
    Doc gc(s.chatJson(kG));
    EXPECT_EQ(str(gc.root(), "lastSender"), "Bob B.");
  }
  {
    // Opened again: nothing to do, nothing changes.
    Store s(db);
    EXPECT_EQ(s.schemaVersion(), Store::kSchemaVersion);
    EXPECT_FALSE(s.backfillChunk());
    EXPECT_EQ(one(db, "SELECT COUNT(*) FROM messages"), 6);
    Doc found(s.searchMessagesJson("\xD0\x9F\xD0\xA0\xD0\x98\xD0\x92\xD0\x95\xD0\xA2", "", 10, 0, ""));  // ПРИВЕТ
    EXPECT_EQ(column(found.root(), "id"), (Strings{"X1"}));
  }
}

// A step that fails (here: a table of that name that is not ours) changes
// nothing: the store stays as the released core left it, and is used so -
// read as it is, written once its steps can run (at the next open).
TEST(StoreV2, AFailedStepKeepsTheStoreAtItsVersion) {
  const fs::path db = dbFile();
  {
    sqlite3* raw = nullptr;
    ASSERT_EQ(sqlite3_open(wacore::pathToUtf8(db).c_str(), &raw), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(raw, kReleasedSchema, nullptr, nullptr, nullptr), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(raw, "CREATE TABLE receipts(x); INSERT INTO messages(chat,id,from_me,ts,kind,text)"
                                " VALUES('a','M1',0,1,'text','kept'); INSERT INTO chats(jid,last_ts,last_id)"
                                " VALUES('a',1,'M1')",
                           nullptr, nullptr, nullptr),
              SQLITE_OK);
    sqlite3_close(raw);
  }
  {
    Store s(db);
    EXPECT_EQ(s.openProblem(), "corrupt");
    EXPECT_EQ(s.schemaVersion(), 0);
    EXPECT_EQ(one(db, "SELECT COUNT(*) FROM pragma_table_info('messages') WHERE name='album'"), 0);
    // Read as it is: what needs the newer schema is left out.
    Doc page(s.messagesJson("a", 0, "", 10));
    EXPECT_EQ(column(page.root(), "text"), (Strings{"kept"}));
    Doc chats(s.chatsJson(false, 0, 0, ""));
    EXPECT_EQ(column(chats.root(), "jid"), (Strings{"a"}));
    EXPECT_EQ(s.searchMessagesJson("kept", "", 10, 0, ""), "[]");
    EXPECT_EQ(s.receiptsJson("a", "M1"), "[]");
    // Writes wait for the steps.
    EXPECT_THROW(s.upsertMessage(row(kA, "N1", 2), false), wacore::StoreError);
    EXPECT_FALSE(s.upgrade());
    EXPECT_FALSE(s.backfillChunk());
  }
  EXPECT_EQ(one(db, "PRAGMA user_version"), 0);
  EXPECT_EQ(oneText(db, "SELECT text FROM messages WHERE id='M1'"), "kept");
  {
    sqlite3* raw = nullptr;
    ASSERT_EQ(sqlite3_open(wacore::pathToUtf8(db).c_str(), &raw), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(raw, "DROP TABLE receipts", nullptr, nullptr, nullptr), SQLITE_OK);
    sqlite3_close(raw);
  }
  Store s(db);
  EXPECT_EQ(s.openProblem(), "");
  EXPECT_EQ(s.schemaVersion(), Store::kSchemaVersion);
  EXPECT_EQ(oneText(db, "SELECT text FROM messages WHERE id='M1'"), "kept");
  EXPECT_TRUE(s.upsertMessage(row(kA, "N1", 2), false));
}

// A damaged page that only a schema step reads (here: the kv table's) is not
// an unreadable store: it is kept where it is - not moved aside, its chats
// and messages shown - at its version, and reported.
TEST(StoreV2, ADamagedPageInAStepKeepsTheStore) {
  const fs::path db = dbFile();
  int64_t root = 0, pageSize = 0;
  {
    sqlite3* raw = nullptr;
    ASSERT_EQ(sqlite3_open(wacore::pathToUtf8(db).c_str(), &raw), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(raw, kReleasedSchema, nullptr, nullptr, nullptr), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(raw, ("INSERT INTO chats(jid,last_ts,last_id,last_preview) VALUES('" + kA +
                                 "',5,'M1','hello');INSERT INTO kv(k,v) VALUES('lastRule','1'),('waVersion','2.1.1')")
                                    .c_str(),
                           nullptr, nullptr, nullptr),
              SQLITE_OK);
    proto::WebMessageInfo info;
    info.mutable_message()->set_conversation("hello");
    rawMessage(raw, kA, "M1", 0, kA, 5, "text", "hello", info);
    sqlite3_close(raw);
  }
  root = one(db, "SELECT rootpage FROM sqlite_master WHERE name='kv'");
  pageSize = one(db, "PRAGMA page_size");
  ASSERT_GT(root, 1);
  {
    std::fstream f(db, std::ios::in | std::ios::out | std::ios::binary);
    f.seekp(static_cast<std::streamoff>((root - 1) * pageSize));
    const std::string garbage(static_cast<size_t>(pageSize), '\x7f');
    f.write(garbage.data(), static_cast<std::streamsize>(garbage.size()));
  }
  {
    Store s(db);
    EXPECT_EQ(s.openProblem(), "corrupt");
    EXPECT_LT(s.schemaVersion(), Store::kSchemaVersion);
    Doc chats(s.chatsJson(false, 0, 0, ""));
    EXPECT_EQ(column(chats.root(), "preview"), (Strings{"hello"}));
    Doc page(s.messagesJson(kA, 0, "", 10));
    EXPECT_EQ(column(page.root(), "id"), (Strings{"M1"}));
    try {
      s.upsertMessage(row(kA, "N1", 6), false);
      ADD_FAILURE() << "a write went through a store behind its schema";
    } catch (const wacore::StoreError& e) {
      EXPECT_TRUE(e.corrupt());  // what the guard reports
    }
  }
  for (const auto& e : fs::directory_iterator(db.parent_path()))
    EXPECT_EQ(e.path().filename().string().find("corrupt"), std::string::npos) << e.path();
}

// A full disk at the first open after an update: the store opens at its
// version (reads work), says "full", and its writes wait for the steps,
// which run once there is room (or at the next open).
TEST(StoreV2, AFullDiskAtOpenKeepsTheOldVersion) {
  const fs::path db = dbFile();
  {
    sqlite3* raw = nullptr;
    ASSERT_EQ(sqlite3_open(wacore::pathToUtf8(db).c_str(), &raw), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(raw, kReleasedSchema, nullptr, nullptr, nullptr), SQLITE_OK);
    proto::WebMessageInfo info;
    info.mutable_message()->set_conversation("old");
    rawMessage(raw, kA, "M1", 0, kA, 5, "text", "old", info);
    sqlite3_close(raw);
  }
  const fs::path db2 = db.parent_path() / "second.db";
  fs::copy_file(db, db2);
  {
    Store s(db, one(db, "PRAGMA page_count"));
    EXPECT_EQ(s.openProblem(), "full");
    EXPECT_EQ(s.schemaVersion(), 0);
    Doc page(s.messagesJson(kA, 0, "", 10));
    EXPECT_EQ(column(page.root(), "text"), (Strings{"old"}));
    // A write: the steps are tried again first, the disk is still full.
    std::vector<std::string> reports;
    ingest::WriteGuard guard([&](const std::string& e) { reports.push_back(e); });
    guard.note(s.openProblem());
    guard.run("upsert", [&] { s.upsertMessage(row(kA, "N1", 6, "new"), false); },
              [&] { return ingest::WriteGuard::Copy{[&] { s.upsertMessage(row(kA, "N1", 6, "new"), false); }, 64}; });
    EXPECT_EQ(guard.pending(), 1u);  // kept as on any full disk
    EXPECT_TRUE(reports.empty());    // "full" was said by the store already
    // Room again: the steps run, the kept event is written.
    s.limitPages(1 << 30);
    EXPECT_TRUE(s.upgrade());
    EXPECT_EQ(s.openProblem(), "");
    EXPECT_EQ(s.schemaVersion(), Store::kSchemaVersion);
    EXPECT_TRUE(guard.retry(true));
    EXPECT_EQ(reports, (Strings{""}));
    Doc after(s.messagesJson(kA, 0, "", 10));
    EXPECT_EQ(column(after.root(), "id"), (Strings{"N1", "M1"}));
  }
  // Or at the next open.
  {
    Store s(db2, one(db2, "PRAGMA page_count"));
    EXPECT_EQ(s.openProblem(), "full");
    EXPECT_EQ(s.schemaVersion(), 0);
  }
  Store s(db2);
  EXPECT_EQ(s.openProblem(), "");
  EXPECT_EQ(s.schemaVersion(), Store::kSchemaVersion);
  Doc page(s.messagesJson(kA, 0, "", 10));
  EXPECT_EQ(column(page.root(), "text"), (Strings{"old"}));
}

// A store written by a later build (the app downgraded): used as it is.
TEST(StoreV2, NewerSchemaIsUsedAsItIs) {
  const fs::path db = dbFile();
  { Store s(db); }
  {
    sqlite3* raw = nullptr;
    ASSERT_EQ(sqlite3_open(wacore::pathToUtf8(db).c_str(), &raw), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(raw, "PRAGMA user_version=99", nullptr, nullptr, nullptr), SQLITE_OK);
    sqlite3_close(raw);
  }
  Store s(db);
  EXPECT_EQ(s.schemaVersion(), 99);
  EXPECT_TRUE(s.upsertMessage(row(kA, "M1", 1), true));
  EXPECT_EQ(s.unreadCount(kA), 1);
}

// Sup roadmap Task 1.1: a store.db that is not a database is moved aside
// (kept), and a new one begins: the app can start.
TEST(StoreV2, UnreadableFileIsMovedAside) {
  const fs::path db = dbFile();
  {
    std::ofstream f(db, std::ios::binary);
    f << std::string(8192, 'x');
  }
  Store s(db);
  EXPECT_TRUE(s.upsertMessage(row(kA, "M1", 1), false));
  bool kept = false;
  for (const auto& e : fs::directory_iterator(db.parent_path()))
    if (e.path().filename().string().rfind("store.db.corrupt-", 0) == 0 && fs::file_size(e.path()) == 8192) kept = true;
  EXPECT_TRUE(kept);
}

// SQLITE_FULL is recognizable (the guard keeps the event); the batch is
// rolled back, the store goes on afterwards.
TEST(StoreV2, FullDiskIsRecognizable) {
  Store s(dbFile());
  s.upsertMessage(row(kA, "M0", 1), false);
  s.limitPages(one(dbFile(), "PRAGMA page_count") + 2);
  bool full = false;
  try {
    Store::Batch b(s);
    for (int i = 0; i < 5000; ++i) s.upsertMessage(row(kA, "F" + std::to_string(i), 10 + i, std::string(200, 'x')), false);
    b.commit();
  } catch (const wacore::StoreError& e) {
    full = e.full();
  }
  EXPECT_TRUE(full);
  s.limitPages(1 << 30);
  EXPECT_TRUE(s.upsertMessage(row(kA, "M1", 2), false));  // writes again
  Doc d(s.messagesJson(kA, 0, "", 100));
  EXPECT_EQ(column(d.root(), "id"), (Strings{"M1", "M0"}));  // nothing of the failed batch
}

// Sup tst_records lidChatMerges.
TEST(StoreV2, LidChatMerges) {
  Store s(dbFile());
  s.upsertMessage(row("555@lid", "L1", 100), true);
  s.upsertMessage(row("555@lid", "SAME", 300), true);
  s.upsertMessage(row(kB, "SAME", 300), false);
  s.upsertMessage(row(kB, "P1", 200), false);
  s.setReaction("555@lid", "L1", "", "+", 5);
  const Store::Merge m = s.mergeLid("555@lid", kB);
  EXPECT_TRUE(m.chatMerged);
  EXPECT_FALSE(s.chatExists("555@lid"));
  Doc page(s.messagesJson(kB, 0, "", 10));
  EXPECT_EQ(column(page.root(), "id"), (Strings{"SAME", "P1", "L1"}));  // SAME kept once
  Doc c(s.chatJson(kB));
  EXPECT_EQ(num(c.root(), "unread"), 2);  // the LID chat's unread came along
  EXPECT_EQ(str(c.root(), "lastId"), "SAME");
  Doc l1(s.messageJson(kB, "L1"));
  EXPECT_EQ(str(l1.root(), "sender"), kB);
  EXPECT_EQ(count(get(l1.root(), "reactions")), 1u);
  EXPECT_FALSE(s.mergeLid("555@lid", kB).chatMerged);  // again: nothing

  // Into a number with no chat yet: the chat as it was (marked unread too).
  ChatPatch lc;
  lc.jid = "600@lid";
  lc.archived = true;
  lc.markedUnread = true;
  s.upsertChat(lc);
  s.upsertMessage(row("600@lid", "Z1", 10), false);
  EXPECT_TRUE(s.mergeLid("600@lid", kC).chatMerged);
  Doc z(s.chatJson(kC));
  EXPECT_TRUE(flag(z.root(), "archived"));
  EXPECT_EQ(num(z.root(), "unread"), -1);
  EXPECT_FALSE(flag(z.root(), "group"));
}

// Sup tst_records lidAuthorMerges: a group author known by LID becomes the
// number: messages, quotes, reactions, receipts; the number keeps its names.
TEST(StoreV2, LidAuthorMerges) {
  Store s(dbFile());
  ContactPatch lid;
  lid.jid = "555@lid";
  lid.notify = "Anna";
  s.upsertContact(lid);
  ContactPatch pn;
  pn.jid = kB;
  pn.name = "Anna from the book";
  s.upsertContact(pn);
  s.upsertMessage(row(kG, "G1", 100, "hi", false, "555@lid"), false);
  MessageRow q = row(kG, "G2", 101, "reply", true);
  q.quotedId = "G1";
  q.quotedSender = "555@lid";
  s.upsertMessage(q, false);
  s.upsertMessage(row(kG, "G3", 102, "mine", true), false);
  s.setReaction(kG, "G3", "555@lid", "+", 1);
  s.setReceipt(kG, "G3", "555@lid", 4, 1);
  EXPECT_EQ(s.lidJids(), (Strings{"555@lid"}));
  const Store::Merge m = s.mergeLid("555@lid", kB);
  EXPECT_FALSE(m.chatMerged);
  EXPECT_EQ(m.touched, (Strings{kG}));
  EXPECT_TRUE(s.lidJids().empty());
  Doc g1(s.messageJson(kG, "G1"));
  EXPECT_EQ(str(g1.root(), "sender"), kB);
  EXPECT_EQ(str(g1.root(), "senderName"), "Anna from the book");
  Doc g3(s.receiptsJson(kG, "G3"));
  EXPECT_EQ(column(g3.root(), "jid"), (Strings{kB}));
  Doc c(s.contactJson(kB));
  EXPECT_EQ(str(c.root(), "lid"), "555@lid");
  EXPECT_EQ(str(c.root(), "notify"), "Anna");  // the LID's name, where the number had none
  EXPECT_EQ(str(c.root(), "name"), "Anna from the book");
}

// Sup tst_records unreadCounts + our own "mark unread".
TEST(StoreV2, MarkedUnreadArithmetic) {
  Store s(dbFile());
  ChatPatch marked;
  marked.jid = kA;
  marked.markedUnread = true;
  s.upsertChat(marked);
  EXPECT_EQ(s.unreadCount(kA), -1);  // marked: no number
  s.upsertMessage(row(kA, "M1", 10), true);
  EXPECT_EQ(s.unreadCount(kA), 1);  // a real count of one, not two
  s.upsertChat(marked);  // marked again with a real count: the count stays
  EXPECT_EQ(s.unreadCount(kA), 1);

  // History's -1 (absolute) and then a message.
  ChatPatch hist;
  hist.jid = kB;
  hist.unread = -1;
  s.upsertChat(hist);
  s.upsertMessage(row(kB, "N1", 10), true);
  EXPECT_EQ(s.unreadCount(kB), 1);
  EXPECT_EQ(s.takeUnread(kB, 10).size(), 1u);
  EXPECT_EQ(s.unreadCount(kB), 0);
}

// Sup tst_records receiptOnlyRises + tst_models groupTickNeedsAllReceipts.
TEST(StoreV2, ReceiptsRiseAndGroupTicks) {
  Store s(dbFile());
  s.setGroup(kG, "Family", "{\"participants\":[{\"jid\":\"" + kMe + "\"},{\"jid\":\"" + kA + "\"},{\"jid\":\"" + kB +
                               "\"}]}");
  s.upsertMessage(row(kG, "M1", 10, "to the group", true), false);  // pending (1)
  auto status = [&](const std::string& id) {
    Doc d(s.messageJson(kG, id));
    return num(d.root(), "status");
  };
  EXPECT_EQ(status("M1"), 1);
  EXPECT_TRUE(s.setReceipt(kG, "M1", kA, 3, 1000));
  EXPECT_EQ(status("M1"), 2);  // someone has it: the server does
  EXPECT_TRUE(s.setReceipt(kG, "M1", kB, 4, 2000));
  EXPECT_EQ(status("M1"), 3);  // everyone got it
  EXPECT_FALSE(s.setReceipt(kG, "M1", kB, 3, 3000));  // a late delivery receipt: no change
  EXPECT_TRUE(s.setReceipt(kG, "M1", kA, 4, 4000));
  EXPECT_EQ(status("M1"), 4);  // everyone read it
  {
    Doc c(s.chatJson(kG));
    EXPECT_EQ(num(c.root(), "lastStatus"), 4);
    Doc r(s.receiptsJson(kG, "M1"));
    EXPECT_EQ(column(r.root(), "jid"), (Strings{kB, kA}));  // the furthest first, then by time
    EXPECT_EQ(num(at(r.root(), 0), "status"), 4);
    EXPECT_EQ(num(at(r.root(), 0), "ts"), 2000);
    EXPECT_EQ(num(at(r.root(), 1), "ts"), 4000);
  }
  // A stored "read" (the server's aggregate, from history) with no receipts
  // is shown as it is (nothing says otherwise: the stores of earlier cores
  // have none); with fewer readers among its receipts than members, it
  // shows delivered.
  MessageRow h = row(kG, "H1", 20, "from history", true);
  h.status = 4;
  s.upsertMessage(h, false);
  EXPECT_EQ(status("H1"), 4);
  s.setReceipt(kG, "H1", kA, 4, 1);
  EXPECT_EQ(status("H1"), 3);
  {
    Doc c(s.chatJson(kG));
    EXPECT_EQ(num(c.root(), "lastStatus"), 3);
  }
  s.setReceipt(kG, "H1", kB, 4, 1);
  EXPECT_EQ(status("H1"), 4);
  {
    Doc c(s.chatJson(kG));
    EXPECT_EQ(num(c.root(), "lastStatus"), 4);
  }
  // One person: their receipt is the status. No message: nothing.
  s.upsertMessage(row(kA, "O1", 10, "hi", true), false);
  EXPECT_TRUE(s.setReceipt(kA, "O1", kA, 4, 1));
  Doc o(s.messageJson(kA, "O1"));
  EXPECT_EQ(num(o.root(), "status"), 4);
  EXPECT_FALSE(s.setReceipt(kA, "nope", kA, 4, 1));
  // Gone with their chat.
  s.deleteChat(kG);
  EXPECT_EQ(s.receiptsJson(kG, "M1"), "[]");
}

// The server's ack and nack (the added item: a send never keeps the clock forever).
TEST(StoreV2, AckAndNack) {
  Store s(dbFile());
  s.upsertMessage(row(kA, "S1", 10, "sent", true), false);
  EXPECT_EQ(s.ackOwn(kA, "S1"), std::optional<std::string>(kA));
  EXPECT_FALSE(s.ackOwn(kA, "S1").has_value());  // once
  {
    Doc d(s.messageJson(kA, "S1"));
    EXPECT_EQ(num(d.root(), "status"), 2);
  }
  s.updateStatus(kA, "S1", 4);
  EXPECT_FALSE(s.ackOwn(kA, "S1").has_value());  // never lower
  EXPECT_FALSE(s.failOwn(kA, "S1", "463").has_value());  // read already: not failed
  // Looked up by id when the ack names the chat differently (its LID).
  s.upsertMessage(row(kB, "S2", 11, "sent", true), false);
  EXPECT_EQ(s.ackOwn("123@lid", "S2"), std::optional<std::string>(kB));
  // A nack: failed, with the code; the chat list shows it.
  s.upsertMessage(row(kC, "S3", 12, "refused", true), false);
  EXPECT_EQ(s.failOwn(kC, "S3", "463"), std::optional<std::string>(kC));
  Doc f(s.messageJson(kC, "S3"));
  EXPECT_EQ(num(f.root(), "status"), 0);
  EXPECT_EQ(str(f.root(), "sendError"), "463");
  Doc c(s.chatJson(kC));
  EXPECT_EQ(num(c.root(), "lastStatus"), 0);
  // Incoming messages are not ours to fail.
  s.upsertMessage(row(kC, "I1", 13), false);
  EXPECT_FALSE(s.failOwn(kC, "I1", "463").has_value());
  EXPECT_FALSE(s.ackOwn(kC, "I1").has_value());
}

// Sup tst_records editsRevokesHides: a reply quoting an edited message quotes
// the new text; a caption edit reaches the chat list.
TEST(StoreV2, EditReachesRepliesAndPreview) {
  Store s(dbFile());
  s.upsertMessage(row(kA, "E1", 10, "original"), false);
  MessageRow reply = row(kA, "R1", 11, "answer", true);
  reply.quotedId = "E1";
  reply.quotedText = "original";
  reply.quotedSender = kA;
  s.upsertMessage(reply, false);
  std::vector<std::string> replies;
  EXPECT_TRUE(s.editMessage(kA, "E1", "text", "fixed", &replies));
  EXPECT_EQ(replies, (Strings{"R1"}));
  Doc r(s.messageJson(kA, "R1"));
  EXPECT_EQ(str(get(r.root(), "quoted"), "text"), "fixed");
  s.upsertMessage(reply, false);  // the reply again (history): it quotes the edited message
  Doc r2(s.messageJson(kA, "R1"));
  EXPECT_EQ(str(get(r2.root(), "quoted"), "text"), "fixed");

  MessageRow photo = row(kA, "P1", 20, "old caption");
  photo.kind = "image";
  s.upsertMessage(photo, false);
  EXPECT_TRUE(s.editMessage(kA, "P1", "image", "new caption"));
  Doc c(s.chatJson(kA));
  EXPECT_EQ(str(c.root(), "preview"), "\xF0\x9F\x93\xB7 new caption");
  EXPECT_FALSE(s.editMessage(kA, "unknown", "text", "x"));
}

// A revoked message stays fully revoked when its original comes again.
TEST(StoreV2, RevokedStaysRevoked) {
  Store s(dbFile());
  MessageRow m = row(kA, "D1", 10, "secret");
  m.kind = "image";
  m.mime = "image/jpeg";
  m.thumb = {1, 2, 3};
  m.forwarded = true;
  m.quotedId = "Q";
  m.quotedText = "quoted";
  m.album = "ALB";
  m.mentionsJson = "[\"" + kB + "\"]";
  s.upsertMessage(m, false);
  s.markDeleted(kA, "D1");
  s.upsertMessage(m, false);  // the original again (history)
  Doc d(s.messageJson(kA, "D1"));
  EXPECT_EQ(str(d.root(), "kind"), "deleted");
  EXPECT_FALSE(has(d.root(), "text"));
  EXPECT_FALSE(has(d.root(), "quoted"));
  EXPECT_FALSE(has(d.root(), "forwarded"));
  EXPECT_FALSE(has(d.root(), "media"));
  EXPECT_FALSE(has(d.root(), "album"));
  EXPECT_FALSE(has(d.root(), "mentions"));
}

// "Delete for me": a re-delivered copy stays gone (Sup: the Hidden flag).
TEST(StoreV2, DeletedForMeStaysGone) {
  Store s(dbFile());
  s.upsertMessage(row(kA, "M1", 10, "first"), false);
  s.upsertMessage(row(kA, "M2", 20, "second"), false);
  s.deleteMessage(kA, "M2");
  const Store::Put again = s.putMessage(row(kA, "M2", 20, "second"), true);
  EXPECT_FALSE(again.stored);
  EXPECT_EQ(s.messageJson(kA, "M2"), "null");
  Doc c(s.chatJson(kA));
  EXPECT_EQ(str(c.root(), "lastId"), "M1");  // nor the chat's last message
  EXPECT_EQ(s.unreadCount(kA), 0);
  EXPECT_FALSE(s.setReaction(kA, "M2", kB, "+", 1));
  // A deleted chat forgets its tombstones: the same id may come back.
  s.deleteChat(kA);
  EXPECT_TRUE(s.putMessage(row(kA, "M2", 20, "second"), false).stored);
}

// Sup tst_records reactionAddReplaceRemove: the newest wins.
TEST(StoreV2, ReactionsNewestWins) {
  Store s(dbFile());
  s.upsertMessage(row(kA, "M", 1), false);
  auto emojiOf = [&]() {
    Doc d(s.messageJson(kA, "M"));
    yyjson_val* rs = get(d.root(), "reactions");
    return count(rs) ? str(at(rs, 0), "emoji") : std::string();
  };
  EXPECT_TRUE(s.setReaction(kA, "M", kB, "a", 10));
  EXPECT_TRUE(s.setReaction(kA, "M", kB, "b", 12));
  EXPECT_EQ(emojiOf(), "b");
  EXPECT_FALSE(s.setReaction(kA, "M", kB, "a", 5));  // older than what is stored: ignored
  EXPECT_EQ(emojiOf(), "b");
  EXPECT_FALSE(s.setReaction(kA, "M", kB, "", 11));  // an older removal: ignored
  EXPECT_EQ(emojiOf(), "b");
  EXPECT_TRUE(s.setReaction(kA, "M", kB, "", 13));  // removed
  EXPECT_EQ(emojiOf(), "");
  EXPECT_FALSE(s.setReaction(kA, "nope", kB, "a", 1));  // not stored: comes with its history
}

// Sup queries.cpp: the quote's author from the stored quoted message.
TEST(StoreV2, QuoteFromTheStoredMessage) {
  Store s(dbFile());
  ContactPatch b;
  b.jid = kB;
  b.name = "Bob";
  s.upsertContact(b);
  s.upsertMessage(row(kG, "Q1", 10, "question", false, kB), false);
  MessageRow reply = row(kG, "R1", 11, "answer", false, kA);
  reply.quotedId = "Q1";
  reply.quotedSender = "";  // a client that did not say (shown as ours before)
  s.upsertMessage(reply, false);
  Doc d(s.messageJson(kG, "R1"));
  yyjson_val* q = get(d.root(), "quoted");
  EXPECT_FALSE(flag(q, "fromMe"));
  EXPECT_EQ(str(q, "sender"), kB);
  EXPECT_EQ(str(q, "senderName"), "Bob");
  EXPECT_EQ(str(q, "text"), "question");  // the reply carried none
  EXPECT_EQ(str(q, "kind"), "text");
  // Our own quoted message.
  s.upsertMessage(row(kG, "Q2", 12, "mine", true), false);
  reply.id = "R2";
  reply.quotedId = "Q2";
  reply.quotedSender = "555@lid";  // a LID with no number known
  s.upsertMessage(reply, false);
  Doc d2(s.messageJson(kG, "R2"));
  EXPECT_TRUE(flag(get(d2.root(), "quoted"), "fromMe"));
  EXPECT_FALSE(has(get(d2.root(), "quoted"), "sender"));
  // Not stored: what the reply carried.
  reply.id = "R3";
  reply.quotedId = "QX";
  reply.quotedSender = kC;
  reply.quotedText = "elsewhere";
  s.upsertMessage(reply, false);
  Doc d3(s.messageJson(kG, "R3"));
  EXPECT_EQ(str(get(d3.root(), "quoted"), "sender"), kC);
  EXPECT_EQ(str(get(d3.root(), "quoted"), "text"), "elsewhere");
}

// Chat and contact search ignore case for Cyrillic too, ё = е, and take
// what is typed literally.
TEST(StoreV2, SearchFoldsCyrillicCase) {
  EXPECT_EQ(wacore::foldText("\xD0\x98\xD0\xB2\xD0\xB0\xD0\xBD"), "\xD0\xB8\xD0\xB2\xD0\xB0\xD0\xBD");  // Иван
  EXPECT_EQ(wacore::foldText("\xD0\x81\xD0\xBB\xD0\xBA\xD0\xB0"), "\xD0\xB5\xD0\xBB\xD0\xBA\xD0\xB0");  // Ёлка
  EXPECT_EQ(wacore::foldText("ABC \xC3\x89t\xC3\xA9"), "abc \xC3\xA9t\xC3\xA9");                        // Été
  EXPECT_EQ(wacore::foldText(std::string("bad \xFF\xD0", 6)), std::string("bad \xFF\xD0", 6));
  Store s(dbFile());
  auto named = [&](const std::string& jid, const std::string& name) {
    ChatPatch p;
    p.jid = jid;
    p.name = name;
    p.ts = 10;
    s.upsertChat(p);
    ContactPatch c;
    c.jid = jid;
    c.name = name;
    s.upsertContact(c);
  };
  named(kA, "\xD0\x98\xD0\xB2\xD0\xB0\xD0\xBD");                  // Иван
  named(kB, "\xD0\xA1\xD0\xB5\xD0\xBC\xD1\x91\xD0\xBD");          // Семён
  named(kC, "Ivan 50%");
  auto chats = [&](const std::string& q) {
    Doc d(s.chatsJson(false, 0, 0, q));
    return column(d.root(), "jid");
  };
  auto contacts = [&](const std::string& q) {
    Doc d(s.contactsJson(q));
    return column(d.root(), "jid");
  };
  EXPECT_EQ(chats("\xD0\xB8\xD0\xB2\xD0\xB0\xD0\xBD"), (Strings{kA}));                  // иван
  EXPECT_EQ(chats("\xD1\x81\xD0\xB5\xD0\xBC\xD0\xB5\xD0\xBD"), (Strings{kB}));          // семен
  EXPECT_EQ(chats("\xD0\xA1\xD0\x95\xD0\x9C\xD0\x81\xD0\x9D"), (Strings{kB}));          // СЕМЁН
  EXPECT_EQ(chats("IVAN"), (Strings{kC}));
  EXPECT_EQ(chats("50%"), (Strings{kC}));
  EXPECT_TRUE(chats("5_%").empty());  // _ and % are letters here
  EXPECT_EQ(contacts("\xD0\xB8\xD0\xB2\xD0\xB0\xD0\xBD"), (Strings{kA}));
  EXPECT_EQ(contacts("\xD1\x81\xD0\xB5\xD0\xBC\xD0\xB5\xD0\xBD"), (Strings{kB}));
}

// Sup tst_store ftsFollowsEditAndDelete, ftsMatchesCyrillicCaseInsensitive.
TEST(StoreV2, FullTextSearch) {
  Store s(dbFile());
  ContactPatch a;
  a.jid = kA;
  a.notify = "Alice";
  s.upsertContact(a);
  s.upsertMessage(row(kA, "X1", 10, "meet at the station"), false);
  s.upsertMessage(row(kA, "X2", 20, "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82, \xD0\x81\xD0\xB6\xD0\xB8\xD0\xBA!"),
                  false);  // Привет, Ёжик!
  s.upsertMessage(row(kG, "X3", 30, "station again", false, kB), false);
  auto ids = [&](const std::string& q, const std::string& chat = "") {
    Doc d(s.searchMessagesJson(q, chat, 10, 0, ""));
    return column(d.root(), "id");
  };
  EXPECT_EQ(ids("stat"), (Strings{"X3", "X1"}));  // a prefix, newest first
  EXPECT_EQ(ids("stat", kA), (Strings{"X1"}));
  EXPECT_EQ(ids("meet station"), (Strings{"X1"}));  // every word
  EXPECT_EQ(ids("\xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82"), (Strings{"X2"}));  // привет
  EXPECT_EQ(ids("\xD0\xB5\xD0\xB6\xD0\xB8\xD0\xBA"), (Strings{"X2"}));                  // ежик
  EXPECT_EQ(ids("\xD1\x91\xD0\xB6"), (Strings{"X2"}));                                  // ёж
  EXPECT_TRUE(ids("\" OR * NEAR(").empty());  // syntax typed is just text
  EXPECT_TRUE(ids("   ").empty());
  {
    Doc d(s.searchMessagesJson("station", "", 10, 0, ""));
    yyjson_val* hit = at(d.root(), 1);
    EXPECT_EQ(str(hit, "chat"), kA);
    EXPECT_EQ(str(hit, "title"), "Alice");
    EXPECT_EQ(str(hit, "text"), "meet at the station");
    EXPECT_EQ(num(hit, "ts"), 10);
    Doc older(s.searchMessagesJson("station", "", 10, 30, "X3"));  // paging
    EXPECT_EQ(column(older.root(), "id"), (Strings{"X1"}));
  }
  s.editMessage(kA, "X1", "text", "meet at the airport");
  EXPECT_EQ(ids("station"), (Strings{"X3"}));
  EXPECT_EQ(ids("airport"), (Strings{"X1"}));
  s.markDeleted(kG, "X3");
  EXPECT_TRUE(ids("station").empty());
  s.deleteMessage(kA, "X1");
  EXPECT_TRUE(ids("airport").empty());
}

// Sup queries.cpp around(): opening a chat at a found message.
TEST(StoreV2, MessagesAroundAndAfter) {
  Store s(dbFile());
  for (int i = 1; i <= 9; ++i) s.upsertMessage(row(kA, "M" + std::to_string(i), i * 10), false);
  Doc d(s.messagesAroundJson(kA, "M5", 2, 3));
  EXPECT_EQ(column(d.root(), "id"), (Strings{"M8", "M7", "M6", "M5", "M4", "M3"}));
  Doc edge(s.messagesAroundJson(kA, "M9", 1, 5));
  EXPECT_EQ(column(edge.root(), "id"), (Strings{"M9", "M8"}));
  EXPECT_EQ(s.messagesAroundJson(kA, "nope", 2, 2), "[]");
  Doc after(s.messagesAfterJson(kA, 60, "M6", 2));
  EXPECT_EQ(column(after.root(), "id"), (Strings{"M8", "M7"}));
}

// Messages of one second in the order they arrived (Sup: ORDER BY m.ts, m.id
// with an INTEGER id), not by the random WhatsApp id: pages, their edges,
// windows, the chat's media, the chat's last message and the outbox's order
// all agree, and "seq" says it to the app.
TEST(StoreV2, SameSecondInArrivalOrder) {
  Store s(dbFile());
  s.upsertMessage(row(kA, "A0", 90), false);
  // Arrival order BAE5, 3EB0F1, 3EB01A - every one "smaller" than the last.
  s.upsertMessage(row(kA, "BAE5", 100, "first"), false);
  s.upsertMessage(row(kA, "3EB0F1", 100, "second"), false);
  s.upsertMessage(row(kA, "3EB01A", 100, "third"), false);
  {
    Doc c(s.chatJson(kA));
    EXPECT_EQ(str(c.root(), "lastId"), "3EB01A");  // the last to arrive
  }
  s.upsertMessage(row(kA, "Z9", 110), false);
  auto page = [&](int64_t beforeTs, const std::string& beforeId) {
    Doc d(s.messagesJson(kA, beforeTs, beforeId, 10));
    return column(d.root(), "id");
  };
  EXPECT_EQ(page(0, ""), (Strings{"Z9", "3EB01A", "3EB0F1", "BAE5", "A0"}));
  EXPECT_EQ(page(100, "3EB0F1"), (Strings{"BAE5", "A0"}));
  {
    Doc d(s.messagesJson(kA, 0, "", 10));
    int64_t prev = INT64_MAX;
    for (size_t i = 0; i < count(d.root()); ++i) {  // seq falls from newest to oldest
      const int64_t seq = num(at(d.root(), i), "seq");
      EXPECT_GT(seq, 0);
      EXPECT_LT(seq, prev);
      prev = seq;
    }
  }
  // An edge deleted meanwhile takes in its whole second (the app drops the
  // rows it shows already).
  EXPECT_EQ(page(100, "gone"), (Strings{"3EB01A", "3EB0F1", "BAE5", "A0"}));
  {
    Doc after(s.messagesAfterJson(kA, 100, "BAE5", 10));
    EXPECT_EQ(column(after.root(), "id"), (Strings{"Z9", "3EB01A", "3EB0F1"}));
    Doc around(s.messagesAroundJson(kA, "3EB0F1", 1, 1));
    EXPECT_EQ(column(around.root(), "id"), (Strings{"3EB01A", "3EB0F1", "BAE5"}));
  }
  // The echo, a status, an edit: the message stays where it arrived.
  MessageRow again = row(kA, "BAE5", 100, "first, edited");
  again.status = 3;
  s.upsertMessage(again, false);
  EXPECT_EQ(page(0, ""), (Strings{"Z9", "3EB01A", "3EB0F1", "BAE5", "A0"}));
  // The last one deleted: the chat's last is the one that arrived before it.
  s.deleteMessage(kA, "Z9");
  s.deleteMessage(kA, "3EB01A");
  {
    Doc c(s.chatJson(kA));
    EXPECT_EQ(str(c.root(), "lastId"), "3EB0F1");
  }
  // A chat's media too: an album of one second in the order sent.
  auto photo = [&](const std::string& id) {
    MessageRow r = row(kA, id, 200, "");
    r.kind = "image";
    r.mime = "image/jpeg";
    s.upsertMessage(r, false);
  };
  photo("P_C");
  photo("P_A");
  photo("P_B");
  Doc media(s.chatMediaJson(kA, "photos", 0, "", 10));
  EXPECT_EQ(column(media.root(), "id"), (Strings{"P_B", "P_A", "P_C"}));
  Doc older(s.chatMediaJson(kA, "photos", 200, "P_A", 10));
  EXPECT_EQ(column(older.root(), "id"), (Strings{"P_C"}));
}

// Sup tst_models chatMediaByKind.
TEST(StoreV2, ChatMediaByKind) {
  Store s(dbFile());
  auto media = [&](const std::string& id, int64_t ts, const char* kind, const std::string& txt = "") {
    MessageRow r = row(kA, id, ts, txt);
    r.kind = kind;
    r.mime = "x/y";
    s.upsertMessage(r, false);
  };
  media("P1", 10, "image");
  media("P2", 20, "image");
  media("V1", 30, "video");
  media("D1", 40, "document", "file.pdf");
  media("A1", 50, "ptt");
  s.upsertMessage(row(kA, "L1", 60, "look at https://example.com"), false);
  s.upsertMessage(row(kA, "T1", 70, "no link here"), false);
  media("P3", 80, "image");
  s.markDeleted(kA, "P3");
  auto ids = [&](const char* kind) {
    Doc d(s.chatMediaJson(kA, kind, 0, "", 10));
    return column(d.root(), "id");
  };
  EXPECT_EQ(ids("media"), (Strings{"V1", "P2", "P1"}));
  EXPECT_EQ(ids("photos"), (Strings{"P2", "P1"}));
  EXPECT_EQ(ids("videos"), (Strings{"V1"}));
  EXPECT_EQ(ids("files"), (Strings{"D1"}));
  EXPECT_EQ(ids("audio"), (Strings{"A1"}));
  EXPECT_EQ(ids("links"), (Strings{"L1"}));
  Doc page(s.chatMediaJson(kA, "media", 20, "P2", 10));
  EXPECT_EQ(column(page.root(), "id"), (Strings{"P1"}));
}

// Sup tst_records chatDeleteAndWipe, reactionsGoWithTheirChat: one
// transaction; the WA Web version and the store's markers stay.
TEST(StoreV2, WipeKeepsSettings) {
  const fs::path db = dbFile();
  Store s(db);
  s.upsertMessage(row(kA, "M1", 10, "hello wipe"), false);
  s.setReaction(kA, "M1", kB, "+", 1);
  s.setReceipt(kA, "M1", kB, 3, 1);
  s.deleteMessage(kA, "M1");
  s.upsertMessage(row(kB, "M2", 10, "second"), false);
  s.kvSet("waVersion", "2.1.1");
  s.kvSet("me", "x");
  s.wipe();
  EXPECT_EQ(s.kvGet("waVersion"), "2.1.1");
  EXPECT_EQ(s.kvGet("me"), "");
  EXPECT_EQ(s.kvGet("lastRule"), "1");
  for (const char* t : {"chats", "contacts", "messages", "reactions", "receipts", "gone", "groups_meta"})
    EXPECT_EQ(one(db, std::string("SELECT COUNT(*) FROM ") + t), 0) << t;
  EXPECT_EQ(s.searchMessagesJson("second", "", 10, 0, ""), "[]");
  s.upsertMessage(row(kA, "M3", 10, "after the wipe"), false);  // indexed again at once
  Doc d(s.searchMessagesJson("wipe", "", 10, 0, ""));
  EXPECT_EQ(column(d.root(), "id"), (Strings{"M3"}));
  EXPECT_FALSE(s.backfillChunk());
  // The backfills' bounds are 0 after a wipe: rowids start again at 1, and a
  // bound left at the old top would take the next account's first messages
  // for rows stored before the steps.
  for (const char* k : {"store.reparse.upto", "store.reparse.cursor", "store.bcast.upto", "store.bcast.cursor",
                        "store.embed.upto", "store.embed.cursor"})
    EXPECT_EQ(s.kvGet(k), "0") << k;
}

// Behaviours we had without tests (the store tests item).
TEST(StoreV2, DeleteChatDropsReactionsAndEmptySubjectKeepsName) {
  Store s(dbFile());
  s.upsertMessage(row(kA, "M", 1), false);
  s.upsertMessage(row(kB, "N", 2), false);
  s.setReaction(kA, "M", kB, "+", 1);
  s.setReaction(kB, "N", kA, "+", 1);
  s.deleteChat(kA);
  s.upsertMessage(row(kA, "M", 1), false);  // the same id again: its reaction did not wait
  Doc m(s.messageJson(kA, "M"));
  EXPECT_FALSE(has(m.root(), "reactions"));
  Doc n(s.messageJson(kB, "N"));
  EXPECT_EQ(count(get(n.root(), "reactions")), 1u);

  s.setGroup(kG, "Family", "{\"subject\":\"Family\"}");
  s.setGroup(kG, "", "{\"participants\":[]}");
  EXPECT_EQ(s.displayName(kG), "Family");
  EXPECT_EQ(s.groupJson(kG)->first, "{\"participants\":[]}");
}

// A contact's new name re-lists its chat: upsertContact says when it changed.
TEST(StoreV2, ContactRenameIsReported) {
  Store s(dbFile());
  ContactPatch c;
  c.jid = kA;
  c.notify = "Alice";
  EXPECT_TRUE(s.upsertContact(c));
  EXPECT_FALSE(s.upsertContact(c));  // the same name again
  c.status = "busy";
  EXPECT_FALSE(s.upsertContact(c));  // not a name
  c.name = "Alice B.";
  EXPECT_TRUE(s.upsertContact(c));
  EXPECT_TRUE(s.fillNotify(kB, "Bob"));
  EXPECT_FALSE(s.fillNotify(kB, "Bobby"));  // history does not replace a name
  EXPECT_EQ(s.displayName(kB), "Bob");
}

// Sup roadmap Task 1.2: a history chunk being written does not hold up the
// app's reads (WAL, a read connection of their own).
TEST(StoreV2, ReadsDoNotWaitForABatch) {
  Store s(dbFile());
  ChatPatch p;
  p.jid = kA;
  p.ts = 1;
  s.upsertChat(p);
  std::atomic<bool> inBatch{false}, release{false}, ownRowsSeen{false};
  std::thread writer([&] {
    Store::Batch b(s);
    for (int i = 0; i < 2000; ++i) s.upsertMessage(row(kB, "H" + std::to_string(i), 100 + i), false);
    // The writing thread reads what it has not committed yet.
    ownRowsSeen = s.messageJson(kB, "H0") != "null";
    inBatch = true;
    while (!release) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    b.commit();
  });
  while (!inBatch) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  auto read = std::async(std::launch::async, [&] { return s.chatsJson(false, 0, 0, ""); });
  const bool quick = read.wait_for(std::chrono::seconds(5)) == std::future_status::ready;
  release = true;
  writer.join();
  ASSERT_TRUE(quick);
  EXPECT_TRUE(ownRowsSeen);
  Doc d(read.get());
  EXPECT_EQ(column(d.root(), "jid"), (Strings{kA}));  // the batch's rows not before its commit
  Doc after(s.chatsJson(false, 0, 0, ""));
  EXPECT_EQ(count(after.root()), 2u);
}

// ============================================================ review fixes

// A send the server refused stays failed against weaker copies: the echo,
// the nack, then the action thread's delayed storeOwn (pending) or a stale
// re-upload copy (on the server). A real ack, a receipt or a copy that got
// further (history: delivered) clears it.
TEST(StoreV2, AFailedSendStaysFailed) {
  Store s(dbFile());
  auto status = [&](const std::string& id) {
    Doc d(s.messageJson(kA, id));
    return std::make_pair(num(d.root(), "status"), str(d.root(), "sendError"));
  };
  const MessageRow echo = row(kA, "S1", 10, "hi", true);  // pending (1)
  s.putMessage(echo, false);
  ASSERT_TRUE(s.failOwn(kA, "S1", "463").has_value());
  s.putMessage(echo, false);  // storeOwn, held up behind a history batch
  EXPECT_EQ(status("S1"), std::make_pair(int64_t(0), std::string("463")));
  MessageRow onServer = echo;
  onServer.status = 2;
  s.putMessage(onServer, false);  // a re-upload's stale copy
  EXPECT_EQ(status("S1"), std::make_pair(int64_t(0), std::string("463")));
  EXPECT_FALSE(s.updateStatus(kA, "S1", 1));
  EXPECT_EQ(status("S1"), std::make_pair(int64_t(0), std::string("463")));
  {
    Doc c(s.chatJson(kA));
    EXPECT_EQ(num(c.root(), "lastStatus"), 0);
  }
  // The server took it after all (a resend of the same id, acked).
  EXPECT_EQ(s.ackOwn(kA, "S1"), std::optional<std::string>(kA));
  EXPECT_EQ(status("S1"), std::make_pair(int64_t(2), std::string("<missing>")));
  {
    Doc c(s.chatJson(kA));
    EXPECT_EQ(num(c.root(), "lastStatus"), 2);
  }
  // A copy that got further (history: delivered) clears it.
  s.putMessage(row(kA, "S2", 11, "two", true), false);
  ASSERT_TRUE(s.failOwn(kA, "S2", "479").has_value());
  MessageRow delivered = row(kA, "S2", 11, "two", true);
  delivered.status = 3;
  s.putMessage(delivered, false);
  EXPECT_EQ(status("S2"), std::make_pair(int64_t(3), std::string("<missing>")));
  // So does a receipt.
  s.putMessage(row(kA, "S3", 12, "three", true), false);
  ASSERT_TRUE(s.failOwn(kA, "S3", "463").has_value());
  EXPECT_TRUE(s.setReceipt(kA, "S3", kA, 4, 1000));
  EXPECT_EQ(status("S3"), std::make_pair(int64_t(4), std::string("<missing>")));
}

// A group message keeps the members it went to: people who join later do
// not take its read back (its "read" stays blue), and a message sent after
// they joined needs them too.
TEST(StoreV2, GroupTicksKeepTheMembersOfTheirTime) {
  Store s(dbFile());
  auto group = [&](const Strings& people) {
    std::string json = "{\"participants\":[";
    for (size_t i = 0; i < people.size(); ++i) json += (i ? ",{\"jid\":\"" : "{\"jid\":\"") + people[i] + "\"}";
    s.setGroup(kG, "Family", json + "]}");
  };
  auto status = [&](const std::string& id) {
    Doc d(s.messageJson(kG, id));
    return num(d.root(), "status");
  };
  group({kMe, kA, kB});
  s.upsertMessage(row(kG, "M1", 10, "before", true), false);
  s.setReceipt(kG, "M1", kA, 4, 1);
  s.setReceipt(kG, "M1", kB, 4, 2);
  EXPECT_EQ(status("M1"), 4);
  group({kMe, kA, kB, kC});  // C joins
  EXPECT_EQ(status("M1"), 4);
  {
    Doc c(s.chatJson(kG));
    EXPECT_EQ(num(c.root(), "lastStatus"), 4);
  }
  s.upsertMessage(row(kG, "M2", 20, "after", true), false);
  s.setReceipt(kG, "M2", kA, 4, 3);
  s.setReceipt(kG, "M2", kB, 4, 4);
  EXPECT_EQ(status("M2"), 2);  // C has not got it yet
  s.setReceipt(kG, "M2", kC, 4, 5);
  EXPECT_EQ(status("M2"), 4);
  // A history "read" whose first receipt comes now: the members as now.
  MessageRow h = row(kG, "H1", 5, "history", true);
  h.status = 4;
  s.upsertMessage(h, false);
  EXPECT_EQ(status("H1"), 4);
  s.setReceipt(kG, "H1", kA, 4, 6);
  EXPECT_EQ(status("H1"), 3);
}

// Embedded receipts and reactions, as the client writes them (Client's
// handler of Store::setEmbeddedHandler: a replay).
Store::EmbeddedFn embeddedWriter(Store& s, TestCanon& c) {
  return [&s, &c](const std::string& chat, const std::string& id, const proto::WebMessageInfo& info) {
    wa::WAMessage m = wa::WAMessage::fromProto(info);
    m.key.id = id;
    return ingest::storeEmbedded(s, m, chat, c.r, [](const std::string& jid) { return jid == kMe; }, true);
  };
}

proto::UserReceipt* receiptIn(proto::WebMessageInfo& info, const std::string& who, int64_t delivered, int64_t read) {
  proto::UserReceipt* u = info.add_userreceipt();
  u->set_userjid(who);
  if (delivered) u->set_receipttimestamp(delivered);
  if (read) u->set_readtimestamp(read);
  return u;
}

// The upgrade keeps the read ticks of group messages from history: a store
// written by the released core has no receipts, so nothing caps what is
// stored; the backfill then stores the receipts and reactions kept inside
// the messages, the group they went to being the people listed.
TEST(StoreV2, OldGroupTicksAndReactionsSurviveTheUpgrade) {
  const fs::path db = dbFile();
  {
    sqlite3* raw = nullptr;
    ASSERT_EQ(sqlite3_open(wacore::pathToUtf8(db).c_str(), &raw), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(raw, kReleasedSchema, nullptr, nullptr, nullptr), SQLITE_OK);
    // The group has grown since: six members now.
    std::string participants;
    for (const std::string& p : Strings{kMe, kA, kB, kC, "79004444444@s.whatsapp.net", "79005555555@s.whatsapp.net"})
      participants += (participants.empty() ? "{\"jid\":\"" : ",{\"jid\":\"") + p + "\"}";
    ASSERT_EQ(sqlite3_exec(raw, ("INSERT INTO groups_meta(jid,subject,json,fetched) VALUES('" + kG + "','Family','" +
                                 "{\"participants\":[" + participants + "]}',1);"
                                 "INSERT INTO chats(jid,is_group,name,last_ts,last_id,last_from_me,last_status,"
                                 "last_kind,last_preview) VALUES('" + kG + "',1,'Family',40,'G1',1,4,'text','all read')")
                                    .c_str(),
                           nullptr, nullptr, nullptr),
              SQLITE_OK);
    auto own = [&](const std::string& id, int64_t ts, const std::function<void(proto::WebMessageInfo&)>& fill) {
      proto::WebMessageInfo info;
      info.mutable_key()->set_remotejid(kG);
      info.mutable_key()->set_fromme(true);
      info.mutable_key()->set_id(id);
      info.set_status(proto::WebMessageInfo_Status_READ);
      info.mutable_message()->set_conversation(id);
      fill(info);
      rawMessage(raw, kG, id, 1, "", ts, "text", id, info);
      sqlite3_stmt* st = nullptr;
      sqlite3_prepare_v2(raw, "UPDATE messages SET status=4 WHERE id=?", -1, &st, nullptr);
      sqlite3_bind_text(st, 1, id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_step(st);
      sqlite3_finalize(st);
    };
    // Read by all three it went to (and our own phone, which is no reader).
    own("G1", 40, [](proto::WebMessageInfo& i) {
      receiptIn(i, kA, 1, 2);
      receiptIn(i, "555@lid", 1, 3);  // B, by LID
      receiptIn(i, kC, 1, 4);
      receiptIn(i, kMe, 1, 5);
    });
    // Read by one, delivered to the other: delivered.
    own("G2", 30, [](proto::WebMessageInfo& i) {
      receiptIn(i, kA, 1, 2);
      receiptIn(i, kB, 1, 0);
    });
    // Nothing listed: as stored.
    own("G3", 20, [](proto::WebMessageInfo&) {});
    // Someone else's message with a reaction of ours kept inside.
    proto::WebMessageInfo r1;
    r1.mutable_key()->set_remotejid(kG);
    r1.mutable_key()->set_id("R1");
    r1.mutable_key()->set_participant(kA);
    r1.mutable_message()->set_conversation("react to me");
    proto::Reaction* re = r1.add_reactions();
    re->mutable_key()->set_fromme(true);
    re->set_text("+");
    re->set_sendertimestampms(1000);
    rawMessage(raw, kG, "R1", 0, kA, 10, "text", "react to me", r1);
    // Replies to messages not stored: one to ours (the core kept "" for us),
    // one whose author nobody named.
    auto reply = [&](const std::string& id, const std::string& participant) {
      proto::WebMessageInfo q;
      q.mutable_key()->set_remotejid(kA);
      q.mutable_key()->set_id(id);
      auto* ext = q.mutable_message()->mutable_extendedtextmessage();
      ext->set_text("answer");
      ext->mutable_contextinfo()->set_stanzaid("GONE-" + id);
      ext->mutable_contextinfo()->set_participant(participant);
      ext->mutable_contextinfo()->mutable_quotedmessage()->set_conversation("question");
      rawMessage(raw, kA, id, 0, kA, 50, "text", "answer", q);
      sqlite3_stmt* st = nullptr;
      sqlite3_prepare_v2(raw, "UPDATE messages SET quoted_id=?2, quoted_sender='', quoted_text='question' WHERE id=?1",
                         -1, &st, nullptr);
      sqlite3_bind_text(st, 1, id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(st, 2, ("GONE-" + id).c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_step(st);
      sqlite3_finalize(st);
    };
    reply("Q1", kMe);
    reply("Q2", "");
    sqlite3_close(raw);
  }
  Store s(db);
  TestCanon c;
  c.canon.learn("555@lid", kB);
  s.setEmbeddedHandler(embeddedWriter(s, c));
  auto shown = [&](const std::string& id) {
    Doc d(s.messageJson(kG, id));
    return num(d.root(), "status");
  };
  auto quotedFromMe = [&](const std::string& id) {
    Doc d(s.messageJson(kA, id));
    return flag(get(d.root(), "quoted"), "fromMe");
  };
  // Right after the upgrade: as stored (no receipts: nothing caps them).
  EXPECT_EQ(shown("G1"), 4);
  EXPECT_EQ(shown("G2"), 4);
  EXPECT_EQ(shown("G3"), 4);
  {
    Doc g(s.chatJson(kG));
    EXPECT_EQ(num(g.root(), "lastStatus"), 4);
  }
  EXPECT_FALSE(quotedFromMe("Q1"));  // not known yet: not ours
  EXPECT_FALSE(quotedFromMe("Q2"));
  drain(s);
  // The receipts kept inside: all three read G1 (the group it went to, not
  // the six members of now; our phone not counted), G2 one of two.
  EXPECT_EQ(shown("G1"), 4);
  EXPECT_EQ(shown("G2"), 3);
  EXPECT_EQ(shown("G3"), 4);
  Doc g1(s.receiptsJson(kG, "G1"));
  EXPECT_EQ(count(g1.root()), 3u);
  EXPECT_EQ(column(g1.root(), "jid"), (Strings{kA, kB, kC}));  // the LID as its number
  {
    Doc g(s.chatJson(kG));
    EXPECT_EQ(num(g.root(), "lastStatus"), 4);
  }
  Doc r(s.messageJson(kG, "R1"));
  ASSERT_EQ(count(get(r.root(), "reactions")), 1u);
  EXPECT_TRUE(flag(at(get(r.root(), "reactions"), 0), "mine"));
  // The quote of ours, said by the reply's own contextInfo.
  EXPECT_TRUE(quotedFromMe("Q1"));
  EXPECT_FALSE(quotedFromMe("Q2"));
  // A later receipt does not undo it, nor does a member joining.
  EXPECT_FALSE(s.setReceipt(kG, "G1", kA, 4, 9));
  EXPECT_EQ(shown("G1"), 4);
}

// LID merges only for a LID and a phone number: a swapped or a LID-to-LID
// pair changes nothing (the person's chat and contact stay).
TEST(StoreV2, LidMergeNeedsALidAndANumber) {
  Store s(dbFile());
  ContactPatch b;
  b.jid = kB;
  b.name = "Bob";
  s.upsertContact(b);
  s.upsertMessage(row(kB, "P1", 10), true);
  s.upsertMessage(row("555@lid", "L1", 11), true);
  for (const auto& [lid, pn] : std::vector<std::pair<std::string, std::string>>{
           {kB, "555@lid"}, {"555@lid", "556@lid"}, {"555@lid", kG}, {kB, kA}, {"", kB}}) {
    const Store::Merge m = s.mergeLid(lid, pn);
    EXPECT_FALSE(m.chatMerged) << lid << " " << pn;
    EXPECT_TRUE(m.touched.empty()) << lid << " " << pn;
  }
  EXPECT_TRUE(s.chatExists(kB));
  EXPECT_TRUE(s.chatExists("555@lid"));
  EXPECT_EQ(s.displayName(kB), "Bob");
  Doc p(s.messagesJson(kB, 0, "", 10));
  EXPECT_EQ(column(p.root(), "id"), (Strings{"P1"}));
  // Receipts and reactions under a LID are what resolveLids asks for too.
  s.upsertMessage(row(kG, "G1", 12, "mine", true), false);
  s.setReaction(kG, "G1", "777@lid", "+", 1);
  s.setReceipt(kG, "G1", "778@lid", 3, 1);
  Strings lids = s.lidJids();
  std::sort(lids.begin(), lids.end());
  EXPECT_EQ(lids, (Strings{"555@lid", "777@lid", "778@lid"}));
}

// A revoke that comes as a copy of the same id (history, ON_DEMAND: a
// REVOKE stub) keeps nothing of the original, as markDeleted.
TEST(StoreV2, ARevokeByUpsertKeepsNothing) {
  Store s(dbFile());
  MessageRow m = row(kA, "P1", 10, "secret caption");
  m.kind = "image";
  m.mime = "image/jpeg";
  m.width = 640;
  m.thumb = {1, 2, 3};
  m.waveform = {4, 5};
  m.album = "ALB";
  m.forwarded = true;
  m.quotedId = "Q";
  m.quotedText = "quoted";
  m.quotedSender = kB;
  m.mentionsJson = "[\"" + kB + "\"]";
  m.extraJson = "{\"x\":1}";
  s.upsertMessage(m, false);
  s.setMediaPath(kA, "P1", "C:\\media\\p1.jpg");
  s.editMessage(kA, "P1", "image", "edited caption");
  MessageRow stub = row(kA, "P1", 10, "");
  stub.kind = "deleted";
  stub.extraJson = "{\"stub\":1,\"params\":[]}";
  s.putMessage(stub, false);
  Doc d(s.messageJson(kA, "P1"));
  EXPECT_EQ(str(d.root(), "kind"), "deleted");
  for (const char* key : {"text", "quoted", "forwarded", "media", "album", "mentions", "extra"})
    EXPECT_FALSE(has(d.root(), key)) << key;
  EXPECT_EQ(s.mediaPath(kA, "P1"), "");
  EXPECT_EQ(s.searchMessagesJson("caption", "", 10, 0, ""), "[]");
  Doc c(s.chatJson(kA));
  EXPECT_EQ(str(c.root(), "lastKind"), "deleted");
  EXPECT_EQ(str(c.root(), "preview"), "");
  // And the original again afterwards: still nothing.
  s.putMessage(m, false);
  Doc again(s.messageJson(kA, "P1"));
  EXPECT_EQ(str(again.root(), "kind"), "deleted");
  EXPECT_FALSE(has(again.root(), "media"));
  EXPECT_FALSE(has(again.root(), "album"));
}

// quoted.fromMe only when the quoted message is ours as stored, or the reply
// was marked so (Client::fixRow) - never for an author nobody named.
TEST(StoreV2, QuoteIsOursOnlyWhenSaidSo) {
  Store s(dbFile());
  MessageRow unknown = row(kA, "R1", 10, "answer");
  unknown.quotedId = "NOT-STORED-1";
  unknown.quotedText = "a bot's old message";  // its participant was empty
  s.upsertMessage(unknown, false);
  Doc u(s.messageJson(kA, "R1"));
  EXPECT_FALSE(flag(get(u.root(), "quoted"), "fromMe"));
  EXPECT_FALSE(has(get(u.root(), "quoted"), "sender"));
  MessageRow ours = row(kA, "R2", 11, "answer");
  ours.quotedId = "NOT-STORED-2";
  ours.quotedText = "mine, long ago";
  ours.quotedFromMe = true;
  s.upsertMessage(ours, false);
  Doc o(s.messageJson(kA, "R2"));
  EXPECT_TRUE(flag(get(o.root(), "quoted"), "fromMe"));
  // The quoted message stored: it says (ours here), whatever the reply carried.
  s.upsertMessage(row(kA, "Q3", 5, "stored and mine", true), false);
  MessageRow toStored = row(kA, "R3", 12, "answer");
  toStored.quotedId = "Q3";
  s.upsertMessage(toStored, false);
  Doc t(s.messageJson(kA, "R3"));
  EXPECT_TRUE(flag(get(t.root(), "quoted"), "fromMe"));
}

// ============================================================ stage 1 review 2

// Drops what schema v5 added: a store as stage 1 (schema v4) left it.
void backToV4(const fs::path& db) {
  sqlite3* raw = nullptr;
  ASSERT_EQ(sqlite3_open(wacore::pathToUtf8(db).c_str(), &raw), SQLITE_OK);
  ASSERT_EQ(sqlite3_exec(raw,
                         "ALTER TABLE messages DROP COLUMN members; ALTER TABLE messages DROP COLUMN quoted_from_me;"
                         "DELETE FROM kv WHERE k LIKE 'store.embed.%'; PRAGMA user_version=4;",
                         nullptr, nullptr, nullptr),
            SQLITE_OK);
  sqlite3_close(raw);
}

proto::Reaction* reactionIn(proto::WebMessageInfo& info, const std::string& participant, const std::string& emoji,
                            int64_t tsMs) {
  proto::Reaction* r = info.add_reactions();
  r->mutable_key()->set_participant(participant);
  r->set_text(emoji);
  r->set_sendertimestampms(tsMs);
  return r;
}

// The replay of what WhatsApp kept inside stored messages (their reaction
// and receipt snapshots) is only for the released core's messages: stage 1
// (schema v4) wrote those as each message came, and later took back or
// changed some live - a snapshot read again would undo that. A replayed
// reaction is only added where the message has none from that sender (a
// live one, stored with time 0 before schema v2, stays), and the LIDs it
// names are looked up first (no copy of a person's reaction under the LID).
// The replay waits for the client's handler; the quote marks of every
// message stored before v5 are read all the same.
TEST(StoreV2, EmbeddedReplayOnlyForTheReleasedCoresMessages) {
  const fs::path db = dbFile();
  const std::string kHeart = "\xE2\x9D\xA4", kThumb = "\xF0\x9F\x91\x8D", kWow = "\xF0\x9F\x98\xAE",
                    kPray = "\xF0\x9F\x99\x8F";
  {
    sqlite3* raw = nullptr;
    ASSERT_EQ(sqlite3_open(wacore::pathToUtf8(db).c_str(), &raw), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(raw, kReleasedSchema, nullptr, nullptr, nullptr), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(raw, ("INSERT INTO chats(jid,is_group,last_ts) VALUES('" + kG + "',1,20),('" + kA + "',0,10);"
                                 "INSERT INTO contacts(jid,lid,name) VALUES('" + kB + "','777@lid','Bob');")
                                    .c_str(),
                           nullptr, nullptr, nullptr),
              SQLITE_OK);
    // R1 (rowid 1): A's thumbs-up in its snapshot; A changed it to a heart
    // live since (the released core kept that, time 0 after v2).
    proto::WebMessageInfo r1;
    r1.mutable_key()->set_remotejid(kA);
    r1.mutable_key()->set_id("R1");
    r1.mutable_message()->set_conversation("one");
    proto::Reaction* a = r1.add_reactions();
    a->mutable_key()->set_remotejid(kA);
    a->set_text(kThumb);
    a->set_sendertimestampms(1000);
    rawMessage(raw, kA, "R1", 0, kA, 10, "text", "one", r1);
    // R2 (rowid 2): B's thumbs-up by LID (B's live one is stored by number),
    // C's one.
    proto::WebMessageInfo r2;
    r2.mutable_key()->set_remotejid(kG);
    r2.mutable_key()->set_id("R2");
    r2.mutable_key()->set_participant(kA);
    r2.mutable_message()->set_conversation("two");
    reactionIn(r2, "777:5@lid", kThumb, 2000);
    reactionIn(r2, kC, kWow, 2001);
    rawMessage(raw, kG, "R2", 0, kA, 20, "text", "two", r2);
    ASSERT_EQ(sqlite3_exec(raw, ("INSERT INTO reactions(chat,id,sender,emoji) VALUES('" + kA + "','R1','" + kA + "','" +
                                 kHeart + "'),('" + kG + "','R2','" + kB + "','" + kPray + "')")
                                    .c_str(),
                           nullptr, nullptr, nullptr),
              SQLITE_OK);
    sqlite3_close(raw);
  }
  { Store s(db); }  // up to v5, as this build would: then back to what stage 1 left (v4)
  backToV4(db);
  {
    // Stage 1's messages (rowids 3, 4), their snapshots written as they came.
    sqlite3* raw = nullptr;
    ASSERT_EQ(sqlite3_open(wacore::pathToUtf8(db).c_str(), &raw), SQLITE_OK);
    // S1: C's thumbs-up, taken back live since (stage 1 deleted the row).
    proto::WebMessageInfo s1;
    s1.mutable_key()->set_remotejid(kG);
    s1.mutable_key()->set_id("S1");
    s1.mutable_key()->set_participant(kA);
    s1.mutable_message()->set_conversation("three");
    reactionIn(s1, kC, kThumb, 3000);
    rawMessage(raw, kG, "S1", 0, kA, 30, "text", "three", s1);
    // S2: a reply to a message of ours not stored (the core kept "" for us).
    proto::WebMessageInfo q;
    q.mutable_key()->set_remotejid(kA);
    q.mutable_key()->set_id("S2");
    auto* ext = q.mutable_message()->mutable_extendedtextmessage();
    ext->set_text("answer");
    ext->mutable_contextinfo()->set_stanzaid("GONE");
    ext->mutable_contextinfo()->set_participant(kMe);
    ext->mutable_contextinfo()->mutable_quotedmessage()->set_conversation("question");
    rawMessage(raw, kA, "S2", 0, kA, 40, "text", "answer", q);
    ASSERT_EQ(sqlite3_exec(raw,
                           "UPDATE messages SET quoted_id='GONE', quoted_sender='', quoted_text='question' WHERE id='S2'",
                           nullptr, nullptr, nullptr),
              SQLITE_OK);
    sqlite3_close(raw);
  }
  ASSERT_EQ(one(db, "SELECT rowid FROM messages WHERE id='S2'"), 4);
  Store s(db);
  ASSERT_EQ(s.schemaVersion(), Store::kSchemaVersion);
  EXPECT_EQ(s.kvGet("store.reparse.upto"), "2");  // the released core's messages
  EXPECT_EQ(s.kvGet("store.embed.upto"), "4");    // everything before v5
  auto quotedFromMe = [&](const std::string& id) {
    Doc d(s.messageJson(kA, id));
    return flag(get(d.root(), "quoted"), "fromMe");
  };
  auto reactions = [&](const std::string& id) {
    return one(db, "SELECT COUNT(*) FROM reactions WHERE id='" + id + "'");
  };

  // No handler yet (the client sets it after its first LID resolution): the
  // replay waits, and the pass with it; the other jobs are done.
  drain(s);
  EXPECT_EQ(s.kvGet("store.embed.cursor"), "0");
  EXPECT_EQ(s.kvGet("store.reparse.cursor"), "2");
  EXPECT_EQ(reactions("R2"), 1);
  EXPECT_FALSE(quotedFromMe("S2"));

  TestCanon c;  // knows no LID: the prepare step teaches it what the contacts know
  Strings asked;
  s.setEmbeddedHandler(embeddedWriter(s, c), [&](const std::vector<const proto::WebMessageInfo*>& infos) {
    Strings lids;
    for (const proto::WebMessageInfo* info : infos)
      for (const std::string& lid : ingest::embeddedLids(*info)) lids.push_back(lid);
    asked.insert(asked.end(), lids.begin(), lids.end());
    for (const auto& [lid, pn] : s.lidNumbers(lids)) c.canon.learn(lid, pn);
  });
  drain(s);
  EXPECT_EQ(s.kvGet("store.embed.cursor"), "4");
  EXPECT_EQ(asked, (Strings{"777@lid"}));  // only the replayed messages' LIDs
  // R1: A's live heart stays; the older snapshot's thumbs-up replaces nothing.
  EXPECT_EQ(reactions("R1"), 1);
  EXPECT_EQ(oneText(db, "SELECT emoji FROM reactions WHERE id='R1'"), kHeart);
  // R2: B's stays, under B's number - no second one under the LID; C's (none
  // stored) is added from the snapshot.
  EXPECT_EQ(reactions("R2"), 2);
  EXPECT_EQ(oneText(db, "SELECT emoji FROM reactions WHERE id='R2' AND sender='" + kB + "'"), kPray);
  EXPECT_EQ(oneText(db, "SELECT emoji FROM reactions WHERE id='R2' AND sender='" + kC + "'"), kWow);
  EXPECT_EQ(one(db, "SELECT COUNT(*) FROM reactions WHERE sender LIKE '%@lid'"), 0);
  // S1 (stage 1's): C's thumbs-up taken back stays taken back.
  EXPECT_EQ(reactions("S1"), 0);
  // S2 (stage 1's): its quote mark is read all the same.
  EXPECT_TRUE(quotedFromMe("S2"));
  // Done: nothing replayed again.
  EXPECT_FALSE(s.backfillChunk());
}

// Our group messages stored before schema v5 get no group size from the
// group as it is now: a receipt that comes after people joined does not
// turn their read grey. Their status still rises by the group as it is now
// (as before v5); a copy of one stored again (a re-upload's) sets nothing.
TEST(StoreV2, OldGroupMessagesAreNotCappedByTheGroupOfNow) {
  const fs::path db = dbFile();
  {
    sqlite3* raw = nullptr;
    ASSERT_EQ(sqlite3_open(wacore::pathToUtf8(db).c_str(), &raw), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(raw, kReleasedSchema, nullptr, nullptr, nullptr), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(raw, ("INSERT INTO chats(jid,is_group,last_ts) VALUES('" + kG + "',1,20)").c_str(), nullptr,
                           nullptr, nullptr),
              SQLITE_OK);
    proto::WebMessageInfo info;
    info.mutable_message()->set_conversation("voice");
    rawMessage(raw, kG, "M1", 1, "", 10, "text", "read by A and B", info);
    rawMessage(raw, kG, "M2", 1, "", 20, "text", "on the server", info);
    ASSERT_EQ(sqlite3_exec(raw, "UPDATE messages SET status=4 WHERE id='M1'; UPDATE messages SET status=2 WHERE id='M2'",
                           nullptr, nullptr, nullptr),
              SQLITE_OK);
    sqlite3_close(raw);
  }
  Store s(db);
  auto shown = [&](const std::string& id) {
    Doc d(s.messageJson(kG, id));
    return num(d.root(), "status");
  };
  auto members = [&](const std::string& id) {
    return oneText(db, "SELECT members FROM messages WHERE id='" + id + "'");
  };
  // C has joined since: four of us now.
  s.setGroup(kG, "Family", "{\"participants\":[{\"jid\":\"" + kMe + "\"},{\"jid\":\"" + kA + "\"},{\"jid\":\"" + kB +
                               "\"},{\"jid\":\"" + kC + "\"}]}");
  EXPECT_EQ(shown("M1"), 4);
  EXPECT_TRUE(s.setReceipt(kG, "M1", kB, 5, 1000));  // B plays it now
  EXPECT_EQ(shown("M1"), 4);                         // still read
  EXPECT_EQ(members("M1"), "<null>");
  // M2 rises by the group as it is now: all three others read it.
  s.setReceipt(kG, "M2", kA, 4, 1);
  s.setReceipt(kG, "M2", kB, 4, 2);
  EXPECT_EQ(shown("M2"), 2);
  s.setReceipt(kG, "M2", kC, 4, 3);
  EXPECT_EQ(shown("M2"), 4);
  EXPECT_EQ(members("M2"), "<null>");
  // A copy of M1 stored again ("on the server", a re-upload's): nothing set.
  MessageRow copy = row(kG, "M1", 10, "read by A and B", true);
  copy.status = 2;
  s.putMessage(copy, false);
  EXPECT_EQ(members("M1"), "<null>");
  EXPECT_EQ(shown("M1"), 4);
  // A message after the upgrade: its group is fixed at sending, as before.
  s.upsertMessage(row(kG, "N1", 30, "new", true), false);
  EXPECT_EQ(members("N1"), "4");
}

// Broadcast-list chats emptied by the move to the senders' chats go in the
// chunk that empties them, and are reported there (the app gets their
// chat_delete then, not a dead empty chat until a restart); empty ones never
// touched go with the last chunk, reported too. A list with our own message
// stays.
TEST(StoreV2, EmptiedBroadcastListsAreReportedInTheirChunk) {
  const fs::path db = dbFile();
  const std::string l1 = "1600000001@broadcast", l2 = "1600000002@broadcast", l3 = "1600000003@broadcast",
                    l4 = "1600000004@broadcast";
  {
    sqlite3* raw = nullptr;
    ASSERT_EQ(sqlite3_open(wacore::pathToUtf8(db).c_str(), &raw), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(raw, kReleasedSchema, nullptr, nullptr, nullptr), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(raw, ("INSERT INTO chats(jid,last_ts) VALUES('" + l1 + "',5),('" + l2 + "',6),('" + l3 +
                                 "',7),('" + l4 + "',8);")
                                    .c_str(),
                           nullptr, nullptr, nullptr),
              SQLITE_OK);
    proto::WebMessageInfo info;
    info.mutable_message()->set_conversation("to my list");
    rawMessage(raw, l1, "B1", 0, kA, 5, "text", "to my list", info);  // rowid 1: the first chunk
    rawMessage(raw, l4, "O1", 1, "", 8, "text", "ours", info);       // ours to our list: stays
    ASSERT_EQ(sqlite3_exec(raw, "BEGIN", nullptr, nullptr, nullptr), SQLITE_OK);
    for (int i = 0; i < 2100; ++i) rawMessage(raw, kC, "F" + std::to_string(i), 0, kC, 100 + i, "text", "filler", info);
    ASSERT_EQ(sqlite3_exec(raw, "COMMIT", nullptr, nullptr, nullptr), SQLITE_OK);
    rawMessage(raw, l2, "B2", 0, kB, 6, "text", "to my list", info);  // the last chunk
    sqlite3_close(raw);
  }
  Store s(db);
  std::map<std::string, int> goneAt;
  for (int call = 0; call < 1000; ++call) {
    std::map<std::string, bool> before;
    for (const std::string& l : {l1, l2, l3}) before[l] = s.chatExists(l);
    std::vector<std::string> changed;
    const bool more = s.backfillChunk(&changed);
    for (const std::string& l : {l1, l2, l3}) {
      if (!before[l] || s.chatExists(l)) continue;  // not gone in this call
      EXPECT_NE(std::find(changed.begin(), changed.end(), l), changed.end()) << l << " gone unreported";
      goneAt[l] = call;
    }
    if (!more) break;
  }
  EXPECT_EQ(goneAt.size(), 3u);
  EXPECT_LT(goneAt[l1], goneAt[l2]);  // in its own chunk, not with the last one
  EXPECT_TRUE(s.chatExists(l4));
  EXPECT_EQ(oneText(db, "SELECT chat FROM messages WHERE id='B1'"), kA);
  EXPECT_EQ(oneText(db, "SELECT chat FROM messages WHERE id='B2'"), kB);
}

// A new store (or one moved aside) whose tables cannot even be made - a full
// disk at the first start - does not open: there is nothing to read or to
// write into, and a client made on it failed every connection attempt for
// good. Nothing half made stays behind; with room it opens.
TEST(StoreV2, ANewStoreOnAFullDiskDoesNotOpen) {
  const fs::path db = dbFile();
  try {
    Store s(db, 1);
    ADD_FAILURE() << "a store without its tables opened";
  } catch (const wacore::StoreError& e) {
    EXPECT_TRUE(e.full()) << e.what();
  }
  EXPECT_EQ(one(db, "SELECT COUNT(*) FROM sqlite_master WHERE type='table'"), 0);
  // An unreadable store.db, moved aside, and no room for the new one either.
  const fs::path bad = db.parent_path() / "bad" / "store.db";
  fs::create_directories(bad.parent_path());
  {
    std::ofstream f(bad, std::ios::binary);
    f << std::string(8192, 'x');
  }
  EXPECT_THROW({ Store tmp(bad, 1); }, wacore::StoreError);
  Store s(db);
  EXPECT_EQ(s.schemaVersion(), Store::kSchemaVersion);
  EXPECT_TRUE(s.upsertMessage(row(kA, "M1", 1), false));
}

}  // namespace
