// The rules behind what the app asks the account to do (Sup's Messenger,
// ported): which key an action names a stored message by, what a pending row
// of ours holds before it goes, what a send failure leaves (queued or
// failed), what a favorite-sticker action does to the store, a WebP's size
// and animation, a media link's expiry, the progress throttle, stale partial
// files, the owed-wipe marker. Pure functions and small types, so that they
// are tested without a socket (native/tests/wacore_actions_rules_tests.cpp);
// Client (actions.cpp, outbox.cpp, media.cpp) applies them.
#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "WAProto.pb.h"
#include "message_view.h"
#include "store.h"
#include "types/events.h"
#include "types/message.h"
#include "util.h"

namespace wacore::act {

// ------------------------------------------------------------ stored keys

// The key a stored message is addressed by in a reaction, an edit, a revoke,
// "delete for me" or a read receipt: its own WebMessageInfo key, LID or phone
// number as WhatsApp used it (Sup messenger.cpp targetOf / markRead, from
// message_raw) - the key the other side matches the action to. A group
// author from history is only in WebMessageInfo.participant: put in the key.
// `fallback` (made from the store's normalized ids) when there is no proto -
// ours, not echoed yet - or it does not parse; its participant also fills a
// group key that names nobody.
wa::WAMessageKey storedKey(const std::optional<std::string>& proto, const wa::WAMessageKey& fallback);

// The key an action of ours (a reaction, an edit, a revoke, "delete for me",
// the app state's last message) names a stored message by, and so the chat
// it goes to: the stored key - except for a message someone sent us through
// their broadcast list, whose key names the list (<list>@broadcast, the
// sender as participant). The list is not a chat anyone answers in: the
// action goes to the chat it is stored in, the sender's (ingest chatIdOf),
// as it did before stored keys - and as the phone keeps it.
wa::WAMessageKey actionKey(wa::WAMessageKey stored, const std::string& chat);

// ----------------------------------------------------------- pending rows

// Our text before it goes: status 1 (the clock), stamped `ts` (the server's
// clock, seconds), the quote and mentions as asked. `quotedFromMe`: the
// quoted message is ours.
MessageRow pendingText(const std::string& chat, const std::string& id, int64_t ts, const std::string& text,
                       const std::vector<std::string>& mentions, const std::string& quotedId, bool quotedFromMe);

// What the app gives about a file it sends (wa_send_media).
struct MediaAsk {
  std::string kind;  // image | video | ptv | audio | ptt | document | sticker
  std::string path, caption, mime, fileName, thumbPath;
  uint32_t width = 0, height = 0, seconds = 0;
  bool gif = false, animated = false;
  wa::Bytes waveform;
  wa::Bytes thumb;  // the caller reads thumbPath
};
MediaAsk mediaAsk(const JsonIn& req);
// The kind the store shows for it (a GIF video is "gif", a round one "ptv").
std::string mediaKind(const MediaAsk& m);
// What WhatsApp is told the file is when the app did not say (Sup mimeFor:
// by the extension, else by the kind).
std::string mimeFor(const std::string& path, const std::string& kind);
// Our file before it goes: status 1, the local file's size, the preview the
// app made (a video's) or none.
MessageRow pendingMedia(const std::string& chat, const std::string& id, int64_t ts, const MediaAsk& m,
                        uint64_t fileSize, const std::string& quotedId, bool quotedFromMe);

// ------------------------------------------------------------ the outbox

// What the outbox keeps of a send (Store::OutboxRow::request): enough to
// send it again - a text with its quote and mentions, a file as mediaAsk
// reads it back (the preview read again from thumbPath).
std::string textRequest(const std::string& chat, const std::string& text, const std::string& quotedId,
                        const std::vector<std::string>& mentions);
std::string mediaRequest(const std::string& chat, const MediaAsk& m, const std::string& quotedId);
// The request of an entry of `kind` ("text", or a media kind) with a new
// text (a file's caption), all else as it was: an edit of a message that
// has not gone out yet changes what goes.
std::string revisedRequest(const std::string& kind, const std::string& request, const std::string& text);

// An outbox entry whose last send was cut off once the message had begun
// to go out (a text in its relay, a file whose upload was done) and that
// stays queued: it may have reached them. Kept in the entry's error.
inline constexpr const char* kMaybeSent = "maybe-sent";
bool maybeSent(const Store::OutboxRow& row);

// --------------------------------------------------------- send failures

// What a failed send leaves (Sup messenger.cpp connectionError and fail):
//   Keep    - the connection went (428, 408, not connected, or it is not
//             open any more): queued, sent again at the next open;
//   Fail    - anything else while connected: failed (status 0), resent only
//             when the person asks (wa_resend);
//   Cancel  - the person stopped it (499 from their cancel): failed, never
//             sent again by itself.
// A stop of the client itself (499 then) keeps it queued.
enum class SendOutcome { Keep, Fail, Cancel };
SendOutcome sendOutcome(int waStatus, bool stillOpen, bool cancelledByPerson, bool stopping);

// -------------------------------------------------------------- stickers

// A favorite-sticker app-state action (BaileysCPP StickerActionUpdate): what
// the store does with it. The key is the mutation's index (the file's hash),
// else the hex of fileEncSha256. A REMOVE mutation (`removed`, its action
// still the sticker it removes), a mutation without a value or a SET with
// isFavorite false takes it out; a SET that is a favorite (isFavorite, or
// under the "favoriteSticker" index without the flag) keeps it; anything
// else is not ours to change.
struct StickerChange {
  enum Op { Ignore, Put, Remove } op = Ignore;
  Store::StickerRow row;  // key always; the rest for Put
};
StickerChange stickerChange(const wa::StickerActionUpdate& u, int64_t nowMs);

// ------------------------------------------------------------------ WebP

// A WebP's canvas and whether it moves, from its header (RIFF/WEBP, then
// VP8X, VP8 or VP8L); nullopt when it is not one.
struct WebpInfo {
  uint32_t width = 0, height = 0;
  bool animated = false;
};
std::optional<WebpInfo> webpInfo(const uint8_t* data, size_t n);

// ------------------------------------------------------------ media links

// When the link of a message's media expires (its `oe`, by the media's
// directPath or url): nullopt when it has none to judge by.
std::optional<int64_t> mediaLinkExpiry(const proto::Message& message);
// Sup's expired(): the link's `oe` has passed by `nowSeconds` (the server's
// clock). A link without `oe` is not judged expired here.
bool mediaLinkExpired(const proto::Message& message, int64_t nowSeconds);

// --------------------------------------------------------------- progress

// About four reports a second for a transfer (Sup: 250 ms), the first a
// whole interval after the start; never the same `done` twice.
class ProgressThrottle {
 public:
  using Clock = std::chrono::steady_clock;
  explicit ProgressThrottle(Clock::time_point start, std::chrono::milliseconds every = std::chrono::milliseconds(250))
      : last_(start), every_(every) {}
  bool due(Clock::time_point now, uint64_t done);
  bool any() const { return any_; }

 private:
  Clock::time_point last_;
  std::chrono::milliseconds every_;
  uint64_t lastDone_ = 0;
  bool any_ = false;
};

// ------------------------------------------------------------ partial files

// "<file>.part" left by a download a killed app never finished (Sup
// removeStaleMediaFiles): those under `dir` (any depth) older than `age` by
// `now` are removed; a fresh one may be a download running now. Returns how
// many went.
size_t removeStaleParts(const std::filesystem::path& dir, std::chrono::seconds age,
                        std::filesystem::file_time_type now = std::filesystem::file_time_type::clock::now());

// ---------------------------------------------------------- the owed wipe

// A wipe of the account that began (logout, 401/403...) is owed until it is
// done - across restarts too: a marker file in the data folder says so, and
// what the app is told once it is done.
struct WipeMarker {
  bool logout = false;  // finish a logout (logged_out "logout" / "logout-local")
  bool told = false;
  int reason = 0;
  std::string error;
};
std::string wipeMarkerJson(const WipeMarker& w);
std::optional<WipeMarker> parseWipeMarker(const std::string& json);
// The marker's file (written whole: .part then renamed); false when it
// could not be written.
bool writeWipeMarker(const std::filesystem::path& file, const WipeMarker& w);
std::optional<WipeMarker> readWipeMarker(const std::filesystem::path& file);

}  // namespace wacore::act
