// WaCore's actions (desktop x64, part of wacore_tests): the rules ported
// from Sup's Messenger (actions_rules.h) and the store's schema v6 - the
// outbox, the read receipts owed, the favorite stickers, groups in common,
// the replacement of a store.db that cannot be wiped.
//
//   ActionsRules  stored keys (LID kept, a history group author put in),
//                 the action key of a broadcast-list message, pending rows,
//                 the outbox requests rewritten by an edit, what a send
//                 failure leaves, sticker actions, WebP headers, media-link
//                 expiry, the progress throttle, stale partial files, the
//                 owed-wipe marker.
//   ActionsStore  a v5 store (as stage 1 wrote it) migrated to v6 in place;
//                 the pending row and its outbox entry through echo, sent,
//                 failed, resend and prune; "resendable" only with an outbox
//                 entry (not an earlier core's 463, not "file"); receipts
//                 owed until sent (counts
//                 from history, "marked unread", a read on the phone); the
//                 stickers table and the sticker panel, failed favorites
//                 tried a few times; groups in common by number and by LID;
//                 deletes taking their outbox entries; an unsent message's
//                 edit in the outbox; recreate(), and never the old file
//                 again.
#include <gtest/gtest.h>
#include <sqlite3.h>
#include <yyjson.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "actions_rules.h"
#include "ingest.h"
#include "message_view.h"
#include "store.h"
#include "util.h"

#include <windows.h>  // after WAProto.pb.h (store.h): winnt.h's DELETE

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

using wacore::ChatPatch;
using wacore::ContactPatch;
using wacore::MessageRow;
using wacore::Store;
namespace act = wacore::act;

fs::path testDir() {
  const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
  fs::path d = fs::temp_directory_path() /
               ("wacore-actions-tests-" + std::to_string(GetCurrentProcessId())) /
               (std::string(info->test_suite_name()) + "." + info->name());
  std::error_code ec;
  fs::remove_all(d, ec);
  fs::create_directories(d);
  return d;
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

const std::string kA = "79001111111@s.whatsapp.net";
const std::string kB = "79002222222@s.whatsapp.net";
const std::string kG = "120363000000000001@g.us";
const std::string kG2 = "120363000000000002@g.us";
const std::string kLidA = "111111111111111@lid";

// A stored incoming message, its WebMessageInfo key as WhatsApp addressed it.
MessageRow incoming(const std::string& chat, const std::string& id, int64_t ts, const std::string& keyJid,
                    const std::string& participant = {}, const std::string& kindName = "text") {
  MessageRow r;
  r.chat = chat;
  r.id = id;
  r.ts = ts;
  r.kind = kindName;
  r.text = "hi " + id;
  r.sender = participant.empty() ? chat : participant;
  proto::WebMessageInfo info;
  info.mutable_key()->set_remotejid(keyJid);
  info.mutable_key()->set_id(id);
  info.mutable_key()->set_fromme(false);
  if (!participant.empty()) info.mutable_key()->set_participant(participant);
  info.mutable_message()->set_conversation(r.text);
  info.set_messagetimestamp(static_cast<uint64_t>(ts));
  r.proto = info.SerializeAsString();
  return r;
}

int64_t one(const fs::path& file, const std::string& sql) {
  sqlite3* db = nullptr;
  sqlite3_open_v2(wacore::pathToUtf8(file).c_str(), &db, SQLITE_OPEN_READONLY, nullptr);
  sqlite3_stmt* st = nullptr;
  int64_t v = INT64_MIN;
  if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW)
    v = sqlite3_column_int64(st, 0);
  sqlite3_finalize(st);
  sqlite3_close(db);
  return v;
}

void writeBytes(const fs::path& p, const std::string& data) {
  std::ofstream out(p, std::ios::binary);
  out.write(data.data(), static_cast<std::streamsize>(data.size()));
}

// The smallest headers webpInfo reads.
std::string webpVp8x(uint32_t w, uint32_t h, bool animated) {
  std::string chunk = "VP8X";
  chunk += std::string("\x0a\x00\x00\x00", 4);
  std::string payload(10, '\0');
  payload[0] = animated ? 0x02 : 0x00;
  const uint32_t wm = w - 1, hm = h - 1;
  payload[4] = static_cast<char>(wm & 0xff);
  payload[5] = static_cast<char>((wm >> 8) & 0xff);
  payload[6] = static_cast<char>((wm >> 16) & 0xff);
  payload[7] = static_cast<char>(hm & 0xff);
  payload[8] = static_cast<char>((hm >> 8) & 0xff);
  payload[9] = static_cast<char>((hm >> 16) & 0xff);
  const std::string body = "WEBP" + chunk + payload;
  std::string riff = "RIFF";
  const uint32_t n = static_cast<uint32_t>(body.size());
  riff += static_cast<char>(n & 0xff);
  riff += static_cast<char>((n >> 8) & 0xff);
  riff += static_cast<char>((n >> 16) & 0xff);
  riff += static_cast<char>((n >> 24) & 0xff);
  return riff + body;
}

std::string hexOf(int64_t v) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "%llx", static_cast<long long>(v));
  return buf;
}

}  // namespace

// ============================================================ ActionsRules

// The key a message came with is the one an action names it by: a LID chat
// stays a LID (the store keys it by the number), and the participant of a
// group message too.
TEST(ActionsRules, StoredKeyKeepsTheAddressingItCameWith) {
  wa::WAMessageKey fallback;
  fallback.remoteJid = kA;
  fallback.id = "M1";
  const MessageRow r = incoming(kA, "M1", 1700000000, kLidA);
  const wa::WAMessageKey k = act::storedKey(r.proto, fallback);
  EXPECT_EQ(k.remoteJid, kLidA);
  EXPECT_EQ(k.id, "M1");
  EXPECT_FALSE(k.fromMe);

  wa::WAMessageKey gf;
  gf.remoteJid = kG;
  gf.id = "G1";
  gf.participant = kA;
  const MessageRow g = incoming(kG, "G1", 1700000000, kG, "222222222222222@lid");
  EXPECT_EQ(act::storedKey(g.proto, gf).participant, "222222222222222@lid");  // not the stored number
}

// History puts a group author outside the key (WebMessageInfo.participant):
// the key gets it - else the action would name nobody's message.
TEST(ActionsRules, StoredKeyPutsInAHistoryGroupAuthor) {
  proto::WebMessageInfo info;
  info.mutable_key()->set_remotejid(kG);
  info.mutable_key()->set_id("H1");
  info.set_participant("333333333333333@lid");
  wa::WAMessageKey fallback;
  fallback.remoteJid = kG;
  fallback.id = "H1";
  fallback.participant = kB;
  EXPECT_EQ(act::storedKey(info.SerializeAsString(), fallback).participant, "333333333333333@lid");
  info.clear_participant();
  EXPECT_EQ(act::storedKey(info.SerializeAsString(), fallback).participant, kB);  // nobody named: the stored sender
  // Ours names no participant.
  info.mutable_key()->set_fromme(true);
  EXPECT_EQ(act::storedKey(info.SerializeAsString(), fallback).participant, "");
}

TEST(ActionsRules, StoredKeyFallsBackWithoutAProto) {
  wa::WAMessageKey fallback;
  fallback.remoteJid = kA;
  fallback.id = "X";
  fallback.fromMe = true;
  EXPECT_EQ(act::storedKey(std::nullopt, fallback).remoteJid, kA);
  EXPECT_EQ(act::storedKey(std::string("\xff\xff garbage", 10), fallback).id, "X");
  proto::WebMessageInfo noId;
  noId.mutable_key()->set_remotejid(kLidA);
  EXPECT_EQ(act::storedKey(noId.SerializeAsString(), fallback).remoteJid, kA);
}

// Review: a message someone sent us through their broadcast list is stored
// in the chat with them, but its key names the list. A reaction, "delete for
// me" or the app state's last message go to the chat it is in (the list is
// no chat anyone answers in) - not to <list>@broadcast. Ours to a list, the
// status broadcast, groups and LIDs keep their stored key.
TEST(ActionsRules, ActionKeyOfABroadcastListMessage) {
  wa::WAMessageKey fallback;
  fallback.remoteJid = kA;
  fallback.id = "B1";
  const MessageRow r = incoming(kA, "B1", 1700000000, "1696871234@broadcast", kA);
  const wa::WAMessageKey stored = act::storedKey(r.proto, fallback);
  ASSERT_EQ(stored.remoteJid, "1696871234@broadcast");
  const wa::WAMessageKey k = act::actionKey(stored, kA);
  EXPECT_EQ(k.remoteJid, kA);
  EXPECT_EQ(k.participant, "");
  EXPECT_EQ(k.id, "B1");
  EXPECT_FALSE(k.fromMe);

  wa::WAMessageKey ours = stored;
  ours.fromMe = true;
  EXPECT_EQ(act::actionKey(ours, "1696871234@broadcast").remoteJid, "1696871234@broadcast");
  wa::WAMessageKey status = stored;
  status.remoteJid = "status@broadcast";
  EXPECT_EQ(act::actionKey(status, kA).remoteJid, "status@broadcast");
  EXPECT_EQ(act::actionKey(act::storedKey(incoming(kA, "L1", 1, kLidA).proto, fallback), kA).remoteJid, kLidA);
  wa::WAMessageKey g;
  g.remoteJid = kG;
  g.participant = kB;
  EXPECT_EQ(act::actionKey(g, kG).participant, kB);
}

// Review: an edit of ours before it went out changes what goes - the
// outbox request with the new text (a file's caption), all else kept.
TEST(ActionsRules, RevisedRequestKeepsAllButTheText) {
  const std::string text = act::textRequest(kA, "typo", "Q1", {kB});
  wacore::JsonIn t(text.c_str());
  const std::string revised = act::revisedRequest("text", text, "fixed");
  wacore::JsonIn r(revised.c_str());
  EXPECT_EQ(r.str("text"), "fixed");
  EXPECT_EQ(r.str("chat"), kA);
  EXPECT_EQ(r.str("quotedId"), "Q1");
  EXPECT_EQ(r.strings("mentions"), std::vector<std::string>{kB});

  wacore::JsonIn in(R"({"kind":"video","path":"C:\\f.mp4","caption":"old","mime":"video/mp4","thumbPath":"C:\\t.jpg",)"
                    R"("width":640,"height":360,"seconds":7,"gif":true,"waveform":"AQID"})");
  const std::string media = act::mediaRequest(kA, act::mediaAsk(in), "Q2");
  const std::string revisedMedia = act::revisedRequest("video", media, "new caption");
  const act::MediaAsk before = act::mediaAsk(wacore::JsonIn(media.c_str()));
  const wacore::JsonIn after(revisedMedia.c_str());
  const act::MediaAsk m = act::mediaAsk(after);
  EXPECT_EQ(m.caption, "new caption");
  EXPECT_EQ(m.path, before.path);
  EXPECT_EQ(m.kind, "video");
  EXPECT_EQ(m.mime, "video/mp4");
  EXPECT_EQ(m.thumbPath, "C:\\t.jpg");
  EXPECT_EQ(m.width, 640u);
  EXPECT_EQ(m.height, 360u);
  EXPECT_EQ(m.seconds, 7u);
  EXPECT_TRUE(m.gif);
  EXPECT_EQ(m.waveform, (wa::Bytes{1, 2, 3}));
  EXPECT_EQ(after.str("quotedId"), "Q2");
  EXPECT_EQ(after.str("chat"), kA);
}

TEST(ActionsRules, PendingRows) {
  const MessageRow t = act::pendingText(kA, "OUT1", 1800000000, "привет", {kB}, "Q1", true);
  EXPECT_TRUE(t.fromMe);
  EXPECT_EQ(t.status, 1);  // the clock
  EXPECT_EQ(t.ts, 1800000000);
  EXPECT_EQ(t.kind, "text");
  EXPECT_EQ(t.mentionsJson, "[\"" + kB + "\"]");
  EXPECT_EQ(t.quotedId, "Q1");
  EXPECT_TRUE(t.quotedFromMe);
  EXPECT_FALSE(act::pendingText(kA, "OUT2", 1, "x", {}, "", true).quotedFromMe);  // no quote: nobody's

  wacore::JsonIn req(R"({"kind":"video","path":"C:\\o\\a.MP4","caption":"c","gif":true,"width":320,"height":240,
                         "seconds":7,"waveform":"AQID"})");
  act::MediaAsk m = act::mediaAsk(req);
  m.thumb = {1, 2};
  const MessageRow v = act::pendingMedia(kA, "OUT3", 5, m, 12345, "", false);
  EXPECT_EQ(v.kind, "gif");
  EXPECT_EQ(v.mime, "video/mp4");
  EXPECT_EQ(v.size, 12345u);
  EXPECT_EQ(v.width, 320u);
  EXPECT_EQ(v.seconds, 7u);
  EXPECT_EQ(v.text, "c");
  EXPECT_EQ(v.thumb, (wa::Bytes{1, 2}));
  EXPECT_EQ(v.waveform, (wa::Bytes{1, 2, 3}));
  EXPECT_EQ(v.status, 1);

  wacore::JsonIn doc(R"({"kind":"document","path":"C:\\o\\report.PDF"})");
  const MessageRow d = act::pendingMedia(kA, "OUT4", 5, act::mediaAsk(doc), 1, "", false);
  EXPECT_EQ(d.kind, "document");
  EXPECT_EQ(d.mime, "application/pdf");
  EXPECT_EQ(d.fileName, "report.PDF");
  wacore::JsonIn st(R"({"kind":"sticker","path":"x.webp","animated":true})");
  const MessageRow s = act::pendingMedia(kA, "OUT5", 5, act::mediaAsk(st), 1, "", false);
  EXPECT_EQ(s.kind, "sticker");
  EXPECT_TRUE(s.animated);
  EXPECT_EQ(s.mime, "image/webp");
}

TEST(ActionsRules, MimeForTheFilesSent) {
  EXPECT_EQ(act::mimeFor("a.jpg", "image"), "image/jpeg");
  EXPECT_EQ(act::mimeFor("a.PNG", "image"), "image/png");
  EXPECT_EQ(act::mimeFor("a.bin", "image"), "image/jpeg");
  EXPECT_EQ(act::mimeFor("a", "sticker"), "image/webp");
  EXPECT_EQ(act::mimeFor("v.3gp", "video"), "video/3gpp");
  EXPECT_EQ(act::mimeFor("n.ogg", "ptt"), "audio/ogg; codecs=opus");
  EXPECT_EQ(act::mimeFor("n.m4a", "ptt"), "audio/mp4");
  EXPECT_EQ(act::mimeFor("s.mp3", "audio"), "audio/mpeg");
  EXPECT_EQ(act::mimeFor("x.docx", "document"), "application/octet-stream");
}

// Sup's connectionError: a send that lost its connection stays queued; any
// other failure is final until the person resends; their cancel never
// comes back by itself, the client's stop does.
TEST(ActionsRules, WhatAFailedSendLeaves) {
  using O = act::SendOutcome;
  EXPECT_EQ(act::sendOutcome(428, true, false, false), O::Keep);
  EXPECT_EQ(act::sendOutcome(408, true, false, false), O::Keep);
  EXPECT_EQ(act::sendOutcome(500, false, false, false), O::Keep);  // the connection is gone meanwhile
  EXPECT_EQ(act::sendOutcome(0, false, false, false), O::Keep);    // "not connected"
  EXPECT_EQ(act::sendOutcome(500, true, false, false), O::Fail);   // an upload that failed while connected
  EXPECT_EQ(act::sendOutcome(463, true, false, false), O::Fail);
  EXPECT_EQ(act::sendOutcome(499, true, true, false), O::Cancel);
  EXPECT_EQ(act::sendOutcome(499, true, false, true), O::Keep);  // stopping: again at the next start
}

// Favorite stickers: a SET that is a favorite keeps it, a REMOVE (still
// carrying its sticker), a SET unfavoriting it or a value-less mutation
// takes it out; another sticker action is not a favorite's.
TEST(ActionsRules, StickerActions) {
  wa::StickerActionUpdate u;
  u.index = {"favoriteSticker", "AAA"};
  proto::SyncActionValue_StickerAction a;
  a.set_directpath("/v/t62.15575-24/AAA.enc");
  a.set_mediakey(std::string(32, 'k'));
  a.set_mimetype("image/webp");
  a.set_width(512);
  a.set_height(512);
  a.set_filelength(4321);
  u.action = a;  // isFavorite not set: the index says it
  act::StickerChange c = act::stickerChange(u, 99);
  ASSERT_EQ(c.op, act::StickerChange::Put);
  EXPECT_EQ(c.row.key, "AAA");
  EXPECT_EQ(c.row.directPath, "/v/t62.15575-24/AAA.enc");
  EXPECT_EQ(c.row.mediaKey.size(), 32u);
  EXPECT_EQ(c.row.size, 4321u);
  EXPECT_EQ(c.row.ts, 99);

  u.removed = true;  // a REMOVE: the action is still there
  EXPECT_EQ(act::stickerChange(u, 1).op, act::StickerChange::Remove);
  u.removed = false;
  u.action->set_isfavorite(false);
  EXPECT_EQ(act::stickerChange(u, 1).op, act::StickerChange::Remove);
  u.action.reset();
  EXPECT_EQ(act::stickerChange(u, 1).op, act::StickerChange::Remove);

  // No key in the index: the file's hash, in hex.
  wa::StickerActionUpdate h;
  h.index = {"favoriteSticker"};
  proto::SyncActionValue_StickerAction b;
  b.set_fileencsha256(std::string("\x01\xab", 2));
  b.set_isfavorite(true);
  h.action = b;
  EXPECT_EQ(act::stickerChange(h, 1).row.key, "01ab");
  // Another index, not marked favorite: left alone.
  wa::StickerActionUpdate other;
  other.index = {"recentSticker", "ZZZ"};
  proto::SyncActionValue_StickerAction o;
  other.action = o;
  EXPECT_EQ(act::stickerChange(other, 1).op, act::StickerChange::Ignore);
  wa::StickerActionUpdate none;
  EXPECT_EQ(act::stickerChange(none, 1).op, act::StickerChange::Ignore);
}

TEST(ActionsRules, WebpHeaders) {
  const std::string anim = webpVp8x(512, 300, true);
  auto info = act::webpInfo(reinterpret_cast<const uint8_t*>(anim.data()), anim.size());
  ASSERT_TRUE(info);
  EXPECT_EQ(info->width, 512u);
  EXPECT_EQ(info->height, 300u);
  EXPECT_TRUE(info->animated);
  const std::string still = webpVp8x(96, 96, false);
  info = act::webpInfo(reinterpret_cast<const uint8_t*>(still.data()), still.size());
  ASSERT_TRUE(info);
  EXPECT_FALSE(info->animated);

  // VP8L: 14-bit sizes minus one after the signature.
  std::string vp8l("RIFF\x15\0\0\0WEBPVP8L\x05\0\0\0\x2f", 21);
  const uint32_t bits = (100 - 1) | ((50 - 1) << 14);
  for (int i = 0; i < 4; ++i) vp8l += static_cast<char>((bits >> (8 * i)) & 0xff);
  info = act::webpInfo(reinterpret_cast<const uint8_t*>(vp8l.data()), vp8l.size());
  ASSERT_TRUE(info);
  EXPECT_EQ(info->width, 100u);
  EXPECT_EQ(info->height, 50u);

  // VP8 (lossy): the key frame's start code, then 14-bit sizes.
  std::string vp8("RIFF\x18\0\0\0WEBPVP8 \x0a\0\0\0\0\0\0\x9d\x01\x2a", 26);
  vp8 += std::string("\x40\x01\xf0\x00", 4);  // 320 x 240
  info = act::webpInfo(reinterpret_cast<const uint8_t*>(vp8.data()), vp8.size());
  ASSERT_TRUE(info);
  EXPECT_EQ(info->width, 320u);
  EXPECT_EQ(info->height, 240u);

  const std::string notWebp = "PK\x03\x04 a .was archive";
  EXPECT_FALSE(act::webpInfo(reinterpret_cast<const uint8_t*>(notWebp.data()), notWebp.size()));
  EXPECT_FALSE(act::webpInfo(reinterpret_cast<const uint8_t*>(anim.data()), 20));  // cut short
  EXPECT_FALSE(act::webpInfo(nullptr, 0));
}

// Sup's expired(): the link's `oe` (directPath, else url) has passed by the
// server's clock; a link without one is not judged here.
TEST(ActionsRules, MediaLinkExpiry) {
  const int64_t now = 1800000000;
  proto::Message m;
  m.mutable_imagemessage()->set_directpath("/v/t62.7118-24/x.enc?ccb=11-4&oh=1&oe=" + hexOf(now - 60));
  m.mutable_imagemessage()->set_mediakey(std::string(32, 'k'));
  EXPECT_EQ(act::mediaLinkExpiry(m), now - 60);
  EXPECT_TRUE(act::mediaLinkExpired(m, now));
  EXPECT_FALSE(act::mediaLinkExpired(m, now - 120));
  m.mutable_imagemessage()->set_directpath("/v/t62.7118-24/x.enc?ccb=11-4");
  m.mutable_imagemessage()->set_url("https://mmg.whatsapp.net/v/x.enc?oe=" + hexOf(now + 60));
  EXPECT_FALSE(act::mediaLinkExpired(m, now));
  m.mutable_imagemessage()->clear_url();
  EXPECT_FALSE(act::mediaLinkExpiry(m));  // no oe: not judged
  EXPECT_FALSE(act::mediaLinkExpired(m, now));
  // Inside an envelope (disappearing messages).
  proto::Message e;
  *e.mutable_ephemeralmessage()->mutable_message()->mutable_stickermessage()->mutable_directpath() =
      "/v/t62.15575-24/s.enc?oe=" + hexOf(now - 1);
  e.mutable_ephemeralmessage()->mutable_message()->mutable_stickermessage()->set_mediakey(std::string(32, 'k'));
  EXPECT_TRUE(act::mediaLinkExpired(e, now));
  proto::Message text;
  text.set_conversation("no media");
  EXPECT_FALSE(act::mediaLinkExpired(text, now));
}

TEST(ActionsRules, ProgressAboutFourTimesASecond) {
  using Clock = std::chrono::steady_clock;
  const Clock::time_point t0 = Clock::now();
  act::ProgressThrottle p(t0);
  EXPECT_FALSE(p.due(t0 + 100ms, 10));  // not before a whole interval
  EXPECT_FALSE(p.any());
  EXPECT_TRUE(p.due(t0 + 250ms, 20));
  EXPECT_FALSE(p.due(t0 + 400ms, 30));
  EXPECT_TRUE(p.due(t0 + 500ms, 40));
  EXPECT_FALSE(p.due(t0 + 900ms, 40));  // the same again: nothing new
  EXPECT_TRUE(p.any());
  act::ProgressThrottle every(t0, 0ms);
  EXPECT_TRUE(every.due(t0, 1));
  EXPECT_TRUE(every.due(t0, 2));
}

// Partial files a killed app left: older ones go, a fresh one may be a
// download running now, real files stay.
TEST(ActionsRules, StalePartialFilesRemoved) {
  const fs::path dir = testDir();
  fs::create_directories(dir / "chat");
  writeBytes(dir / "chat" / "old.jpg.part", "x");
  writeBytes(dir / "chat" / "fresh.mp4.part", "x");
  writeBytes(dir / "chat" / "whole.jpg", "x");
  writeBytes(dir / "old.part", "x");
  const auto now = fs::file_time_type::clock::now();
  fs::last_write_time(dir / "chat" / "old.jpg.part", now - 5min);
  fs::last_write_time(dir / "old.part", now - 5min);
  EXPECT_EQ(act::removeStaleParts(dir, 60s, now), 2u);
  EXPECT_FALSE(fs::exists(dir / "chat" / "old.jpg.part"));
  EXPECT_FALSE(fs::exists(dir / "old.part"));
  EXPECT_TRUE(fs::exists(dir / "chat" / "fresh.mp4.part"));
  EXPECT_TRUE(fs::exists(dir / "chat" / "whole.jpg"));
  EXPECT_EQ(act::removeStaleParts(dir / "missing", 60s, now), 0u);
}

// The owed-wipe marker: written whole, read back; one that does not parse
// as written (torn) is no reason to wipe anything.
TEST(ActionsRules, OwedWipeMarker) {
  const fs::path dir = testDir();
  act::WipeMarker w;
  w.logout = true;
  w.told = true;
  w.reason = 401;
  w.error = "logout";
  ASSERT_TRUE(act::writeWipeMarker(dir / "wipe.owed", w));
  EXPECT_FALSE(fs::exists(dir / "wipe.owed.part"));
  const auto back = act::readWipeMarker(dir / "wipe.owed");
  ASSERT_TRUE(back);
  EXPECT_TRUE(back->logout);
  EXPECT_TRUE(back->told);
  EXPECT_EQ(back->reason, 401);
  EXPECT_EQ(back->error, "logout");
  EXPECT_FALSE(act::readWipeMarker(dir / "none"));
  writeBytes(dir / "torn", "{\"v\":1,\"logo");
  EXPECT_FALSE(act::readWipeMarker(dir / "torn"));
  writeBytes(dir / "other", "{\"logout\":true}");
  EXPECT_FALSE(act::readWipeMarker(dir / "other"));
}

// Stage 1's re-upload rule, for the envelope the review named first: a
// Lottie sticker's wrapper stays (else it is stored as a .webp).
TEST(ActionsRules, ReuploadKeepsTheLottieEnvelope) {
  proto::Message stored;
  auto* sticker = stored.mutable_lottiestickermessage()->mutable_message()->mutable_stickermessage();
  sticker->set_directpath("/v/old");
  sticker->set_islottie(true);
  stored.mutable_messagecontextinfo()->set_messagesecret(std::string(32, 's'));
  proto::Message fresh;
  fresh.mutable_stickermessage()->set_directpath("/v/new");
  fresh.mutable_stickermessage()->set_islottie(true);
  ASSERT_TRUE(wacore::ingest::replaceMedia(stored, fresh));
  ASSERT_TRUE(stored.has_lottiestickermessage());
  EXPECT_EQ(stored.lottiestickermessage().message().stickermessage().directpath(), "/v/new");
  EXPECT_TRUE(stored.has_messagecontextinfo());
  wa::WAMessage m;
  m.key.remoteJid = kA;
  m.key.id = "L1";
  *m.info.mutable_message() = stored;
  EXPECT_TRUE(wacore::makeRow(m, kA, kA).lottie);
}

// ============================================================ ActionsStore

// The user's store after stage 1 is at v5: v6 only adds its three tables
// (and the stickers' index over an empty table), in place, data kept; done
// again it changes nothing.
TEST(ActionsStore, AV5StoreMigratesToV6InPlace) {
  const fs::path file = testDir() / "store.db";
  {
    Store s(file);
    s.putMessage(incoming(kA, "M1", 1700000000, kA), true);
    s.kvSet("waVersion", "2.3000.1");
  }
  {
    // As stage 1 left it: no v6 tables, user_version 5.
    sqlite3* db = nullptr;
    ASSERT_EQ(sqlite3_open(wacore::pathToUtf8(file).c_str(), &db), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(db,
                           "DROP TABLE outbox; DROP TABLE read_owed; DROP TABLE stickers;"
                           " DROP INDEX IF EXISTS messages_stickers; PRAGMA user_version=5;",
                           nullptr, nullptr, nullptr),
              SQLITE_OK);
    sqlite3_close(db);
  }
  EXPECT_EQ(one(file, "PRAGMA user_version"), 5);
  {
    Store s(file);
    EXPECT_EQ(s.openProblem(), "");
    EXPECT_EQ(s.schemaVersion(), 6);
    EXPECT_EQ(s.kvGet("waVersion"), "2.3000.1");
    Doc chats(s.chatsJson(false, 0, 10, ""));
    ASSERT_EQ(count(chats.root()), 1u);
    EXPECT_EQ(num(at(chats.root(), 0), "unread"), 1);
    EXPECT_TRUE(s.outboxQueued(false, 10).empty());
    EXPECT_TRUE(s.owedChats().empty());
    EXPECT_EQ(s.stickersJson(10), "[]");
  }
  for (const char* t : {"outbox", "read_owed", "stickers"})
    EXPECT_EQ(one(file, std::string("SELECT COUNT(*) FROM sqlite_master WHERE name='") + t + "'"), 1) << t;
  {
    Store again(file);  // nothing to do a second time
    EXPECT_EQ(again.schemaVersion(), 6);
    Doc m(again.messageJson(kA, "M1"));
    EXPECT_EQ(str(m.root(), "text"), "hi M1");
  }
}

// Sup insertOutgoing -> sendNow -> echo: one row all along; the outbox entry
// goes from queued to sent; a failure is status 0 with its code, a resend
// pending again; what went out and the server took leaves the outbox.
TEST(ActionsStore, PendingRowAndItsOutboxEntry) {
  Store s(testDir() / "store.db");
  Store::OutboxRow out;
  out.chat = kA;
  out.id = "OUT1";
  out.kind = "text";
  out.ts = 1800000000;
  out.request = R"({"chat":"x","text":"t"})";
  s.putPending(act::pendingText(kA, "OUT1", 1800000000, "привет", {}, "", false), "", out);
  {
    Doc m(s.messageJson(kA, "OUT1"));
    EXPECT_EQ(num(m.root(), "status"), 1);
    EXPECT_TRUE(flag(m.root(), "fromMe"));
    EXPECT_EQ(num(m.root(), "ts"), 1800000000);
    Doc c(s.chatJson(kA));
    EXPECT_EQ(str(c.root(), "lastId"), "OUT1");
    EXPECT_EQ(num(c.root(), "lastStatus"), 1);
    EXPECT_EQ(num(c.root(), "unread"), 0);
  }
  EXPECT_THROW(s.putPending(act::pendingText(kA, "OUT1", 1, "again", {}, "", false), "", out), wacore::StoreError);
  ASSERT_EQ(s.outboxQueued(false, 10).size(), 1u);
  EXPECT_TRUE(s.outboxQueued(true, 10).empty());  // texts and files apart
  EXPECT_EQ(s.outboxRow(kA, "OUT1")->request, out.request);

  // The echo (BaileysCPP's own upsert, the same id): the same row.
  MessageRow echo = act::pendingText(kA, "OUT1", 1800000000, "привет", {}, "", false);
  echo.proto = "proto";
  EXPECT_FALSE(s.putMessage(echo, false).isNew);
  s.setOutboxState(kA, "OUT1", Store::OutboxSent);
  EXPECT_TRUE(s.outboxQueued(false, 10).empty());

  // Refused by the server after it went: failed, kept for a resend.
  ASSERT_TRUE(s.failOwn(kA, "OUT1", "463"));
  {
    Doc m(s.messageJson(kA, "OUT1"));
    EXPECT_EQ(num(m.root(), "status"), 0);
    EXPECT_EQ(str(m.root(), "sendError"), "463");
  }
  s.pruneOutbox(1800000000);
  ASSERT_TRUE(s.outboxRow(kA, "OUT1"));  // status 0: kept
  EXPECT_TRUE(s.retryOwn(kA, "OUT1"));
  EXPECT_FALSE(s.retryOwn(kA, "OUT1"));  // pending already
  {
    Doc m(s.messageJson(kA, "OUT1"));
    EXPECT_EQ(num(m.root(), "status"), 1);
    EXPECT_EQ(str(m.root(), "sendError"), "<missing>");
  }
  // Sent and on the server: out of the outbox.
  s.updateStatus(kA, "OUT1", 2);
  s.pruneOutbox(1800000000);
  EXPECT_FALSE(s.outboxRow(kA, "OUT1"));

  // A sent one the server never acked goes after a week.
  out.id = "OUT2";
  s.putPending(act::pendingText(kA, "OUT2", 1800000000, "x", {}, "", false), "", out);
  s.setOutboxState(kA, "OUT2", Store::OutboxSent);
  s.pruneOutbox(1800000000 + 6 * 86400);
  EXPECT_TRUE(s.outboxRow(kA, "OUT2"));
  s.pruneOutbox(1800000000 + 8 * 86400);
  EXPECT_FALSE(s.outboxRow(kA, "OUT2"));
}

// Review (stage 2): "resendable" says wa_resend can send it again - our
// failed message with an outbox entry (failed while sent, or refused by the
// server after it went), not one whose file is gone ("file"). A failure an
// earlier core stored (a 463 before the outbox) and our history message
// with WhatsApp's ERROR status have no entry: not resendable.
TEST(ActionsStore, ResendableOnlyWithAnOutboxEntry) {
  Store s(testDir() / "store.db");
  auto resendable = [&](const std::string& id) {
    Doc m(s.messageJson(kA, id));
    return flag(m.root(), "resendable");
  };
  Store::OutboxRow out;
  out.chat = kA;
  out.id = "R1";
  out.kind = "text";
  out.ts = 1800000000;
  out.request = R"({"chat":"x","text":"t"})";
  s.putPending(act::pendingText(kA, "R1", 1800000000, "t", {}, "", false), "", out);
  EXPECT_FALSE(resendable("R1"));  // pending: going out
  s.setOutboxState(kA, "R1", Store::OutboxFailed, "406");
  ASSERT_TRUE(s.failOwn(kA, "R1", "406"));
  EXPECT_TRUE(resendable("R1"));
  {
    Doc page(s.messagesJson(kA, 0, "", 10));  // pages say it too
    ASSERT_EQ(count(page.root()), 1u);
    EXPECT_TRUE(flag(at(page.root(), 0), "resendable"));
  }
  ASSERT_TRUE(s.retryOwn(kA, "R1"));
  EXPECT_FALSE(resendable("R1"));
  // Refused by the server after it went (the entry stays, state sent).
  s.setOutboxState(kA, "R1", Store::OutboxSent);
  ASSERT_TRUE(s.failOwn(kA, "R1", "463"));
  EXPECT_TRUE(resendable("R1"));
  // The file gone: it would fail the same way.
  ASSERT_TRUE(s.retryOwn(kA, "R1"));
  ASSERT_TRUE(s.failOwn(kA, "R1", "file"));
  EXPECT_FALSE(resendable("R1"));

  // An earlier core's 463: status 0, no outbox entry.
  MessageRow old = act::pendingText(kA, "OLD463", 1700000000, "old", {}, "", false);
  s.putMessage(old, false);
  ASSERT_TRUE(s.failOwn(kA, "OLD463", "463"));
  {
    Doc m(s.messageJson(kA, "OLD463"));
    EXPECT_EQ(num(m.root(), "status"), 0);
    EXPECT_EQ(str(m.root(), "sendError"), "463");
    EXPECT_FALSE(flag(m.root(), "resendable"));
  }
  // Ours from history with WhatsApp's ERROR status (0): no entry either.
  MessageRow hist = act::pendingText(kA, "HIST", 1700000001, "from the phone", {}, "", false);
  hist.status = 0;
  s.putMessage(hist, false);
  EXPECT_FALSE(resendable("HIST"));
  // Someone else's: never.
  s.putMessage(incoming(kA, "IN1", 1700000002, kA), false);
  EXPECT_FALSE(resendable("IN1"));
}

// Files picked together (and quick texts) queued in one second go out in the
// order they were queued, not in the order of their random ids.
TEST(ActionsStore, OutboxGoesInTheOrderQueued) {
  const fs::path dir = testDir();
  Store s(dir / "store.db");
  const fs::path file = dir / "photo.jpg";
  writeBytes(file, "jpeg");
  wacore::JsonIn req(R"({"kind":"image"})");
  act::MediaAsk ask = act::mediaAsk(req);
  ask.path = wacore::pathToUtf8(file);
  auto queue = [&](const std::string& id, bool text) {
    Store::OutboxRow out;
    out.chat = kA;
    out.id = id;
    out.kind = text ? "text" : "image";
    out.ts = 1800000000;
    out.request = "{}";
    if (text) s.putPending(act::pendingText(kA, id, 1800000000, "t", {}, "", false), "", out);
    else s.putPending(act::pendingMedia(kA, id, 1800000000, ask, 4, "", false), ask.path, out);
  };
  for (const char* id : {"3EB0FF", "3EB000", "3EB0AA", "BAE500"}) queue(id, false);
  queue("TZZ", true);
  queue("TAA", true);
  auto ids = [&](bool media) {
    std::vector<std::string> out;
    for (const Store::OutboxRow& r : s.outboxQueued(media, 10)) out.push_back(r.id);
    return out;
  };
  EXPECT_EQ(ids(true), (std::vector<std::string>{"3EB0FF", "3EB000", "3EB0AA", "BAE500"}));
  EXPECT_EQ(ids(false), (std::vector<std::string>{"TZZ", "TAA"}));
  // Older seconds still first.
  Store::OutboxRow early;
  early.chat = kA;
  early.id = "ZZZOLD";
  early.kind = "image";
  early.ts = 1700000000;
  early.request = "{}";
  s.putPending(act::pendingMedia(kA, "ZZZOLD", 1700000000, ask, 4, "", false), ask.path, early);
  EXPECT_EQ(ids(true).front(), "ZZZOLD");
}

// A file of ours shows at once with its local file, which the echo does not
// take away.
TEST(ActionsStore, PendingMediaKeepsItsLocalFile) {
  const fs::path dir = testDir();
  Store s(dir / "store.db");
  const fs::path file = dir / "photo.jpg";
  writeBytes(file, "jpeg");
  wacore::JsonIn req(R"({"kind":"image","caption":"look"})");
  act::MediaAsk ask = act::mediaAsk(req);
  ask.path = wacore::pathToUtf8(file);
  Store::OutboxRow out;
  out.chat = kA;
  out.id = "IMG1";
  out.kind = "image";
  out.ts = 1800000000;
  out.request = "{}";
  s.putPending(act::pendingMedia(kA, "IMG1", 1800000000, ask, 4, "", false), ask.path, out);
  EXPECT_TRUE(s.outboxQueued(false, 10).empty());
  ASSERT_EQ(s.outboxQueued(true, 10).size(), 1u);
  {
    Doc m(s.messageJson(kA, "IMG1"));
    EXPECT_EQ(str(m.root(), "kind"), "image");
    EXPECT_EQ(str(get(m.root(), "media"), "path"), ask.path);
    EXPECT_EQ(num(get(m.root(), "media"), "size"), 4);
  }
  MessageRow echo = act::pendingMedia(kA, "IMG1", 1800000000, ask, 4, "", false);
  echo.proto = "proto";
  s.putMessage(echo, false);
  EXPECT_EQ(s.mediaPath(kA, "IMG1"), ask.path);
}

// Deleted before it went, the chat cleared or deleted: nothing of it is sent.
TEST(ActionsStore, DeletesTakeTheirOutboxEntries) {
  Store s(testDir() / "store.db");
  auto queue = [&](const std::string& chat, const std::string& id) {
    Store::OutboxRow out;
    out.chat = chat;
    out.id = id;
    out.kind = "text";
    out.ts = 1;
    out.request = "{}";
    s.putPending(act::pendingText(chat, id, 1, "x", {}, "", false), "", out);
  };
  queue(kA, "D1");
  queue(kA, "D2");
  queue(kB, "D3");
  queue(kG, "D4");
  s.deleteMessage(kA, "D1");
  EXPECT_FALSE(s.outboxRow(kA, "D1"));
  EXPECT_TRUE(s.outboxRow(kA, "D2"));
  s.clearChat(kA);
  EXPECT_FALSE(s.outboxRow(kA, "D2"));
  s.deleteChat(kB);
  EXPECT_FALSE(s.outboxRow(kB, "D3"));
  EXPECT_TRUE(s.outboxRow(kG, "D4"));
  s.wipe();
  EXPECT_FALSE(s.outboxRow(kG, "D4"));
}

// Read here: no count at once, the receipts owed until they went (Sup:
// read_ts advances only once readMessages worked), with the stored proto -
// the key the message came with.
TEST(ActionsStore, ReceiptsOwedUntilSent) {
  Store s(testDir() / "store.db");
  s.putMessage(incoming(kA, "U1", 100, kLidA), true);
  s.putMessage(incoming(kA, "U2", 200, kLidA), true);
  s.putMessage(incoming(kA, "R0", 50, kLidA), false);  // read before
  ASSERT_EQ(s.unreadCount(kA), 2);
  EXPECT_TRUE(s.clearUnread(kA));
  EXPECT_EQ(s.unreadCount(kA), 0);
  auto owed = s.owedReceipts(kA, 10);
  ASSERT_EQ(owed.size(), 2u);
  EXPECT_EQ(owed[0].id, "U2");  // newest first
  ASSERT_TRUE(owed[0].proto);
  wa::WAMessageKey f;
  EXPECT_EQ(act::storedKey(owed[0].proto, f).remoteJid, kLidA);
  ASSERT_EQ(s.owedChats().size(), 1u);
  EXPECT_FALSE(s.owedChats()[0].appState);

  // Read again before they went (offline): nothing more, nothing lost.
  EXPECT_FALSE(s.clearUnread(kA));
  EXPECT_EQ(s.owedReceipts(kA, 10).size(), 2u);
  s.receiptsSent(kA, {"U2"});
  EXPECT_EQ(s.owedReceipts(kA, 10).size(), 1u);
  EXPECT_EQ(s.owedChats().size(), 1u);
  s.receiptsSent(kA, {"U1"});
  EXPECT_TRUE(s.owedReceipts(kA, 10).empty());
  EXPECT_TRUE(s.owedChats().empty());
}

// A count from history (or the offline queue) above the messages marked:
// the newest incoming messages owe their receipts (Sup: every incoming
// message newer than the chat's read mark) - not ours, not service lines.
TEST(ActionsStore, ACountFromHistoryOwesTheNewestIncoming) {
  Store s(testDir() / "store.db");
  for (int i = 1; i <= 5; ++i) s.putMessage(incoming(kA, "H" + std::to_string(i), 100 * i, kA), false);
  MessageRow mine = act::pendingText(kA, "MINE", 1000, "x", {}, "", false);
  s.putMessage(mine, false);
  s.putMessage(incoming(kA, "SYS", 900, kA, {}, "system"), false);
  ChatPatch p;
  p.jid = kA;
  p.unread = 3;
  s.upsertChat(p);
  ASSERT_TRUE(s.clearUnread(kA));
  std::vector<std::string> ids;
  for (const auto& o : s.owedReceipts(kA, 10)) ids.push_back(o.id);
  EXPECT_EQ(ids, (std::vector<std::string>{"H5", "H4", "H3"}));
}

// "Marked unread" on the phone (-1) has no message to send a receipt for:
// the app-state read is owed instead; a count with no message too.
TEST(ActionsStore, MarkedUnreadOwesTheAppStateRead) {
  Store s(testDir() / "store.db");
  s.putMessage(incoming(kA, "R1", 100, kA), false);
  ChatPatch p;
  p.jid = kA;
  p.markedUnread = true;
  s.upsertChat(p);
  ASSERT_EQ(s.unreadCount(kA), -1);
  EXPECT_TRUE(s.clearUnread(kA));
  EXPECT_EQ(s.unreadCount(kA), 0);
  EXPECT_TRUE(s.owedReceipts(kA, 10).empty());
  ASSERT_EQ(s.owedChats().size(), 1u);
  EXPECT_TRUE(s.owedChats()[0].appState);
  s.appStateReadSent(kA);
  EXPECT_TRUE(s.owedChats().empty());
  // Nothing unread: nothing owed.
  EXPECT_FALSE(s.clearUnread(kB));
  EXPECT_TRUE(s.owedChats().empty());
}

// Read on the phone: it sent the receipts; ours are owed no more.
TEST(ActionsStore, AReadOnThePhoneTakesWhatWasOwed) {
  Store s(testDir() / "store.db");
  s.putMessage(incoming(kA, "U1", 100, kA), true);
  s.clearUnread(kA);
  ASSERT_EQ(s.owedReceipts(kA, 10).size(), 1u);
  ChatPatch p;
  p.jid = kA;
  p.unread = 0;
  s.upsertChat(p);
  EXPECT_TRUE(s.owedReceipts(kA, 10).empty());
  EXPECT_TRUE(s.owedChats().empty());
}

// Favorites: kept, fetched, listed first; the same media key keeps the
// file, a new one fetches it again; removed with its file name given back.
// The chats' stickers follow, one per file, no Lottie, none whose file is
// gone.
TEST(ActionsStore, FavoriteStickersAndThePanel) {
  const fs::path dir = testDir();
  Store s(dir / "store.db");
  Store::StickerRow f;
  f.key = "AAA";
  f.directPath = "/v/AAA";
  f.mediaKey = wa::Bytes(32, 1);
  f.width = 512;
  f.height = 512;
  f.size = 1000;
  f.ts = 10;
  s.putSticker(f);
  Store::StickerRow lottie = f;
  lottie.key = "LOT";
  lottie.lottie = true;
  s.putSticker(lottie);
  auto todo = s.stickersToFetch();
  ASSERT_EQ(todo.size(), 1u);  // not the Lottie one
  EXPECT_EQ(todo[0].key, "AAA");
  const fs::path fav = dir / "fav-AAA.webp";
  writeBytes(fav, "webp");
  s.setStickerFile("AAA", Store::StickerDone, wacore::pathToUtf8(fav), 1);
  EXPECT_TRUE(s.stickersToFetch().empty());

  // A chat's stickers: two of the same file (size, width, height), a Lottie
  // one, one whose file is gone, and the favorite's twin.
  auto chatSticker = [&](const std::string& id, int64_t ts, uint64_t size, bool isLottie, bool file) {
    MessageRow r = incoming(kB, id, ts, kB, {}, "sticker");
    r.width = 512;
    r.height = 512;
    r.size = size;
    r.lottie = isLottie;
    s.putMessage(r, false);
    const fs::path p = dir / (id + ".webp");
    if (file) writeBytes(p, "w");
    s.setMediaPath(kB, id, wacore::pathToUtf8(p));
  };
  chatSticker("S1", 100, 2000, false, true);
  chatSticker("S2", 200, 2000, false, true);  // the same file, newer
  chatSticker("S3", 300, 3000, true, true);   // Lottie
  chatSticker("S4", 400, 4000, false, false);  // the file is gone
  chatSticker("S5", 50, 1000, false, true);   // the favorite's twin
  {
    Doc p(s.stickersJson(10));
    ASSERT_EQ(count(p.root()), 2u);
    EXPECT_TRUE(flag(at(p.root(), 0), "favorite"));
    EXPECT_EQ(str(at(p.root(), 0), "key"), "AAA");
    EXPECT_TRUE(flag(at(p.root(), 0), "animated"));
    EXPECT_EQ(str(at(p.root(), 1), "id"), "S2");
    EXPECT_EQ(str(at(p.root(), 1), "chat"), kB);
    EXPECT_EQ(num(at(p.root(), 1), "width"), 512);
    Doc limited(s.stickersJson(1));
    EXPECT_EQ(count(limited.root()), 1u);
  }
  // Marked again with the same media key: the file stays; another key: fetched again.
  s.putSticker(f);
  EXPECT_TRUE(s.stickersToFetch().empty());
  f.mediaKey = wa::Bytes(32, 2);
  s.putSticker(f);
  ASSERT_EQ(s.stickersToFetch().size(), 1u);
  s.setStickerFile("AAA", Store::StickerFailed, "");
  EXPECT_TRUE(s.stickersToFetch().empty());
  EXPECT_EQ(s.stickersToFetch(true).size(), 1u);  // a failed one again at an open
  {
    Doc p(s.stickersJson(10));
    EXPECT_EQ(str(at(p.root(), 0), "key"), "AAA");  // the earlier file meanwhile
  }
  EXPECT_EQ(s.removeSticker("AAA"), wacore::pathToUtf8(fav));
  EXPECT_EQ(s.removeSticker("AAA"), "");
  {
    Doc p(s.stickersJson(10));
    ASSERT_EQ(count(p.root()), 2u);  // S2 and now S5
    EXPECT_EQ(str(at(p.root(), 0), "id"), "S2");
    EXPECT_EQ(str(at(p.root(), 1), "id"), "S5");
  }
  s.putSticker(f);
  s.wipe();
  EXPECT_TRUE(s.stickersToFetch(true).empty());
}

// Review: a favorite whose fetch keeps failing is not fetched at every open
// for ever - three tries at the opens after the first failure; one gone
// from the CDN never again by itself; a new media key starts over.
TEST(ActionsStore, FailedFavoritesAreTriedAFewTimes) {
  Store s(testDir() / "store.db");
  Store::StickerRow f;
  f.key = "OLD";
  f.directPath = "/v/OLD";
  f.mediaKey = wa::Bytes(32, 1);
  f.ts = 10;
  s.putSticker(f);
  Store::StickerRow g = f;
  g.key = "GONE";
  s.putSticker(g);
  s.setStickerFile("OLD", Store::StickerFailed, "");  // the first try (as it came)
  s.setStickerFile("GONE", Store::StickerGone, "");
  for (int open = 1; open <= Store::kStickerTries; ++open) {
    const auto todo = s.stickersToFetch(true);
    ASSERT_EQ(todo.size(), 1u) << "open " << open;
    EXPECT_EQ(todo[0].key, "OLD");
    s.setStickerFile("OLD", Store::StickerFailed, "");
  }
  EXPECT_TRUE(s.stickersToFetch(true).empty());
  EXPECT_TRUE(s.stickersToFetch(false).empty());
  // Marked again with another key (a new link): both start over.
  f.mediaKey = wa::Bytes(32, 2);
  s.putSticker(f);
  g.mediaKey = wa::Bytes(32, 3);
  s.putSticker(g);
  EXPECT_EQ(s.stickersToFetch(false).size(), 2u);
  s.setStickerFile("OLD", Store::StickerDone, "C:\\fav-OLD.webp");
  EXPECT_EQ(s.stickersToFetch(true).size(), 1u);
}

// Review: an edit of ours before it went out rewrites what goes (not a
// sent one), and the row is not shown as edited - it goes out as it is.
TEST(ActionsStore, AnUnsentMessageTakesItsEditInTheOutbox) {
  Store s(testDir() / "store.db");
  Store::OutboxRow out;
  out.chat = kA;
  out.id = "E1";
  out.kind = "text";
  out.ts = 1800000000;
  out.request = act::textRequest(kA, "typo", "", {});
  s.putPending(act::pendingText(kA, "E1", 1800000000, "typo", {}, "", false), "", out);
  const std::string fixed = act::revisedRequest("text", out.request, "fixed");
  EXPECT_TRUE(s.reviseOutbox(kA, "E1", fixed));
  EXPECT_EQ(s.outboxRow(kA, "E1")->request, fixed);
  ASSERT_TRUE(s.editMessage(kA, "E1", "text", "fixed", nullptr, false));
  {
    Doc m(s.messageJson(kA, "E1"));
    EXPECT_EQ(str(m.root(), "text"), "fixed");
    EXPECT_FALSE(flag(m.root(), "edited"));
  }
  s.setOutboxState(kA, "E1", Store::OutboxSent);
  EXPECT_FALSE(s.reviseOutbox(kA, "E1", out.request));  // gone out: edited by an edit
  EXPECT_EQ(s.outboxRow(kA, "E1")->request, fixed);
  ASSERT_TRUE(s.editMessage(kA, "E1", "text", "again"));
  Doc m(s.messageJson(kA, "E1"));
  EXPECT_TRUE(flag(m.root(), "edited"));
  EXPECT_FALSE(s.reviseOutbox(kA, "NONE", fixed));
}

// Review: recreate() never opens the old store.db again as the new store.
// Held by another program (no FILE_SHARE_DELETE: neither removed nor moved
// aside), the store in use is an empty one in memory - not the old account
// - and recreate throws (the wipe stays owed); the next wipe() is the
// replacement again, and works once the file is let go.
TEST(ActionsStore, RecreateNeverReopensTheOldFile) {
  const fs::path dir = testDir();
  const fs::path file = dir / "store.db";
  Store s(file);
  s.putMessage(incoming(kA, "OLD", 100, kA), true);
  HANDLE held = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
  ASSERT_NE(held, INVALID_HANDLE_VALUE);
  EXPECT_THROW(s.recreate(), wacore::StoreError);
  EXPECT_EQ(s.chatsJson(false, 0, 10, ""), "[]");  // not the old rows
  EXPECT_EQ(s.messageJson(kA, "OLD"), "null");
  EXPECT_THROW(s.wipe(), wacore::StoreError);  // still held: still owed
  EXPECT_TRUE(fs::exists(file));
  CloseHandle(held);
  s.wipe();  // the replacement now
  EXPECT_EQ(one(file, "SELECT COUNT(*) FROM messages"), 0);
  s.putMessage(incoming(kA, "NEW", 200, kA), true);
  Doc m(s.messageJson(kA, "NEW"));
  EXPECT_EQ(str(m.root(), "id"), "NEW");
  EXPECT_EQ(one(file, "SELECT COUNT(*) FROM messages WHERE id='NEW'"), 1);  // in the file, not in memory
  s.wipe();  // and an ordinary wipe again
  EXPECT_EQ(one(file, "SELECT COUNT(*) FROM messages"), 0);
}

// Groups in common: the members as the group fetch named them - a number,
// or a LID the contact is known by - the most recently active first.
TEST(ActionsStore, GroupsInCommonByNumberAndByLid) {
  Store s(testDir() / "store.db");
  s.setGroup(kG, "Работа", R"({"jid":")" + kG + R"(","participants":[{"jid":")" + kA + R"("},{"jid":")" + kB + R"("}]})");
  s.setGroup(kG2, "Дом", R"({"jid":")" + kG2 + R"(","participants":[{"jid":")" + kLidA + R"("}]})");
  s.setGroup("120363000000000003@g.us", "Чужая", R"({"participants":[{"jid":")" + kB + R"("}]})");
  ContactPatch c;
  c.jid = kA;
  c.lid = kLidA;
  s.upsertContact(c);
  s.putMessage(incoming(kG2, "G2M", 500, kG2, kB), false);  // Дом is the newer
  {
    Doc g(s.commonGroupsJson(kA));
    ASSERT_EQ(count(g.root()), 2u);
    EXPECT_EQ(str(at(g.root(), 0), "jid"), kG2);
    EXPECT_EQ(str(at(g.root(), 0), "title"), "Дом");
    EXPECT_EQ(str(at(g.root(), 1), "jid"), kG);
  }
  Doc byLid(s.commonGroupsJson(kLidA));
  EXPECT_EQ(count(byLid.root()), 1u);
  Doc none(s.commonGroupsJson("79005555555@s.whatsapp.net"));
  EXPECT_EQ(count(none.root()), 0u);
}

// A store.db that cannot be emptied in place (a damaged page): replaced by
// a new, empty one under the same object - usable at once.
TEST(ActionsStore, RecreateReplacesTheFile) {
  const fs::path dir = testDir();
  Store s(dir / "store.db");
  s.putMessage(incoming(kA, "M1", 100, kA), true);
  s.kvSet("waVersion", "1.2.3");
  s.recreate();
  EXPECT_EQ(s.schemaVersion(), Store::kSchemaVersion);
  EXPECT_EQ(s.chatsJson(false, 0, 10, ""), "[]");
  EXPECT_EQ(s.kvGet("waVersion"), "");
  s.putMessage(incoming(kA, "M2", 200, kA), true);
  Doc m(s.messageJson(kA, "M2"));
  EXPECT_EQ(str(m.root(), "id"), "M2");
  for (const auto& e : fs::directory_iterator(dir))
    EXPECT_EQ(e.path().filename().string().find(".corrupt-"), std::string::npos) << e.path();
}
