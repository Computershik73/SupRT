// A WAMessage flattened into what the store keeps and the app shows: the kind
// of message, its text, the quoted message, media attributes and a preview
// line for the chat list. The full WebMessageInfo is kept alongside (proto
// blob) for everything that needs the original: media download, replies,
// forwards, retries.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "WAProto.pb.h"
#include "types/message.h"
#include "util.h"

namespace wacore {

// Kinds of message the app knows how to show.
namespace kind {
inline constexpr const char* Text = "text";
inline constexpr const char* Image = "image";
inline constexpr const char* Video = "video";
inline constexpr const char* Gif = "gif";            // video played as a GIF
inline constexpr const char* RoundVideo = "ptv";     // round video note
inline constexpr const char* Audio = "audio";
inline constexpr const char* Voice = "ptt";          // voice note
inline constexpr const char* Document = "document";
inline constexpr const char* Sticker = "sticker";
inline constexpr const char* Location = "location";
inline constexpr const char* LiveLocation = "live_location";
inline constexpr const char* Contact = "contact";
inline constexpr const char* Poll = "poll";
inline constexpr const char* Event = "event";
inline constexpr const char* GroupInvite = "group_invite";
inline constexpr const char* CallLog = "call_log";
inline constexpr const char* System = "system";      // messageStubType
inline constexpr const char* Deleted = "deleted";    // revoked
inline constexpr const char* Unsupported = "unsupported";
// The sender kept it from linked devices (placeholderMessage): WhatsApp Web
// says "open WhatsApp on your phone"; the app writes that text itself.
inline constexpr const char* Placeholder = "placeholder";
}  // namespace kind

struct MessageRow {
  std::string chat;    // normalized chat jid
  std::string id;
  bool fromMe = false;
  std::string sender;  // author jid (normalized), "" for our own
  std::string pushName;
  int64_t ts = 0;      // seconds
  std::string kind;
  std::string text;    // text or caption
  int status = 0;      // proto::WebMessageInfo_Status (0 error .. 5 played)
  bool forwarded = false;
  bool edited = false;
  bool starred = false;
  bool viewOnce = false;

  // quoted message
  std::string quotedId;
  std::string quotedSender;  // "" for ours and for an author nobody named
  std::string quotedText;
  std::string quotedKind;
  // The quoted message is ours: said explicitly (Client::fixRow knows who we
  // are), never guessed from an empty author.
  bool quotedFromMe = false;

  // media
  std::string mime;
  uint32_t width = 0, height = 0, seconds = 0;
  uint64_t size = 0;
  std::string fileName;
  bool animated = false;   // animated sticker (WebP)
  bool lottie = false;     // Lottie sticker (.was)
  wa::Bytes thumb;         // jpegThumbnail / pngThumbnail
  wa::Bytes waveform;      // voice notes

  // extra (location, contact, poll, system stub) as JSON text
  std::string extraJson;

  std::string mentionsJson;  // ["jid", ...]
  std::string proto;         // WebMessageInfo, serialized

  // A photo or video of an album: the album message's id (its
  // messageContextInfo.messageAssociation, MEDIA_ALBUM). The album message
  // itself is not stored (isDisplayable).
  std::string album;
};

// The album a message belongs to ("" when none): the association sits on the
// outer message or on one inside its envelopes (view once, ephemeral, ...).
std::string albumOf(const proto::Message& raw);
// An album message: nothing to show of its own, its photos and videos come
// as messages of their own pointing at it.
bool isAlbumParent(const proto::Message& raw);

// Unwraps ephemeral / view-once / edited / document-with-caption / lottie
// sticker envelopes. `storage` keeps a synthesized message alive.
const proto::Message* unwrapContent(const proto::Message* content, proto::Message& storage);

// False for things that are not messages to show: protocol messages,
// reactions, poll votes, sender-key distribution only, keep-in-chat, ...
bool isDisplayable(const wa::WAMessage& msg);

// `chat` and `sender` are passed in already normalized (LID -> PN).
MessageRow makeRow(const wa::WAMessage& msg, const std::string& chat, const std::string& sender);

// The one-line preview for the chat list ("Photo", "🎤 0:12", the text, ...).
std::string previewOf(const MessageRow& row);

// Text of any content (for quoted messages and edits).
void describeContent(const proto::Message* content, std::string& kindOut, std::string& textOut);

// The ContextInfo of a message's content, if any.
const proto::ContextInfo* contextInfoOf(const proto::Message& content);

// The photo, video or document in the header of a template, buttons or
// interactive message (WhatsApp's own broadcasts, businesses, bots), put into
// `storage` as a message of its own; nullptr when the header has none.
const proto::Message* headerMediaOf(const proto::Message& content, proto::Message& storage);

// The extension (".jpg") a downloaded media file is stored under. Both the
// mimetype and the file name are the sender's, so only [a-z0-9]{1,10} after
// the dot ever comes out of them: the mimetype first (a table for the common
// ones, else its subtype cut at ';' and '+'), then the file name's
// extension, then one per kind, then ".bin". Extensions Windows runs or
// follows when the file is opened (.exe, .bat, .lnk, .url, .js...) are
// skipped like malformed ones.
std::string mediaExtension(std::string_view kind, bool lottie, std::string_view mimetype,
                           std::string_view fileName);

}  // namespace wacore
