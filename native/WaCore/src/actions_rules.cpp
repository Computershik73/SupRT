#include "actions_rules.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <iterator>

#include "binary/jid.h"
#include "logger.h"
#include "utils/media.h"

namespace wacore::act {

namespace fs = std::filesystem;

// ------------------------------------------------------------ stored keys

wa::WAMessageKey storedKey(const std::optional<std::string>& proto, const wa::WAMessageKey& fallback) {
  if (!proto) return fallback;
  proto::WebMessageInfo info;
  if (!info.ParseFromString(*proto) || !info.has_key() || info.key().id().empty()) return fallback;
  wa::WAMessageKey k = wa::WAMessageKey::fromProto(info.key());
  if (k.remoteJid.empty()) k.remoteJid = fallback.remoteJid;
  // A group message from history names its author outside the key
  // (WebMessageInfo.participant, Sup ingest.cpp): a key without it would
  // point at nobody's message.
  if (!k.fromMe && k.participant.empty() && wa::binary::isJidGroup(k.remoteJid))
    k.participant = !info.participant().empty() ? info.participant() : fallback.participant;
  return k;
}

wa::WAMessageKey actionKey(wa::WAMessageKey k, const std::string& chat) {
  if (k.fromMe || chat.empty() || !wa::binary::isJidBroadcast(k.remoteJid) ||
      wa::binary::isJidStatusBroadcast(k.remoteJid))
    return k;
  k.remoteJid = chat;
  k.remoteJidAlt.clear();
  k.participant.clear();  // a chat with one person names nobody inside it
  k.participantAlt.clear();
  return k;
}

// ----------------------------------------------------------- pending rows

namespace {

std::string mentionsJson(const std::vector<std::string>& mentions) {
  if (mentions.empty()) return {};
  Json j;
  j.arr();
  for (const std::string& m : mentions) j.str(m);
  j.end();
  return j.take();
}

std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

}  // namespace

MessageRow pendingText(const std::string& chat, const std::string& id, int64_t ts, const std::string& text,
                       const std::vector<std::string>& mentions, const std::string& quotedId, bool quotedFromMe) {
  MessageRow r;
  r.chat = chat;
  r.id = id;
  r.fromMe = true;
  r.ts = ts;
  r.kind = kind::Text;
  r.text = text;
  r.status = proto::WebMessageInfo_Status_PENDING;
  r.mentionsJson = mentionsJson(mentions);
  r.quotedId = quotedId;
  r.quotedFromMe = !quotedId.empty() && quotedFromMe;
  return r;
}

MediaAsk mediaAsk(const JsonIn& req) {
  MediaAsk m;
  m.kind = req.str("kind");
  m.path = req.str("path");
  m.caption = req.str("caption");
  m.mime = req.str("mime");
  m.fileName = req.str("fileName");
  m.thumbPath = req.str("thumbPath");
  m.width = static_cast<uint32_t>(std::max<int64_t>(0, req.num("width")));
  m.height = static_cast<uint32_t>(std::max<int64_t>(0, req.num("height")));
  m.seconds = static_cast<uint32_t>(std::max<int64_t>(0, req.num("seconds")));
  m.gif = req.boolean("gif");
  m.animated = req.boolean("animated");
  if (const std::string w = req.str("waveform"); !w.empty()) m.waveform = wa::base64Decode(w);
  return m;
}

std::string mediaKind(const MediaAsk& m) {
  if (m.kind == "image") return kind::Image;
  if (m.kind == "video") return m.gif ? kind::Gif : kind::Video;
  if (m.kind == "ptv") return kind::RoundVideo;
  if (m.kind == "audio") return kind::Audio;
  if (m.kind == "ptt") return kind::Voice;
  if (m.kind == "sticker") return kind::Sticker;
  return kind::Document;
}

std::string mimeFor(const std::string& path, const std::string& kindName) {
  const std::string name = pathToUtf8(pathFromUtf8(path).filename());
  const size_t dot = name.rfind('.');
  const std::string ext = dot == std::string::npos ? std::string() : lower(name.substr(dot + 1));
  // Sup messenger.cpp mimeFor: what the receiving phone opens the file by.
  static const std::pair<const char*, const char*> kTypes[] = {
      {"jpg", "image/jpeg"}, {"jpeg", "image/jpeg"}, {"png", "image/png"},  {"gif", "image/gif"},
      {"mp4", "video/mp4"},  {"3gp", "video/3gpp"},  {"ogg", "audio/ogg"},  {"opus", "audio/ogg"},
      {"mp3", "audio/mpeg"}, {"m4a", "audio/mp4"},   {"aac", "audio/aac"},  {"pdf", "application/pdf"},
      {"webp", "image/webp"},
  };
  if (kindName == kind::Voice && (ext == "ogg" || ext == "opus" || ext.empty())) return "audio/ogg; codecs=opus";
  for (const auto& [e, mime] : kTypes)
    if (ext == e) return mime;
  if (kindName == kind::Image) return "image/jpeg";
  if (kindName == kind::Sticker) return "image/webp";
  if (kindName == kind::Video || kindName == kind::Gif || kindName == kind::RoundVideo) return "video/mp4";
  if (kindName == kind::Voice) return "audio/ogg; codecs=opus";
  return "application/octet-stream";
}

MessageRow pendingMedia(const std::string& chat, const std::string& id, int64_t ts, const MediaAsk& m,
                        uint64_t fileSize, const std::string& quotedId, bool quotedFromMe) {
  MessageRow r;
  r.chat = chat;
  r.id = id;
  r.fromMe = true;
  r.ts = ts;
  r.kind = mediaKind(m);
  r.text = m.caption;
  r.status = proto::WebMessageInfo_Status_PENDING;
  r.mime = m.mime.empty() ? mimeFor(m.path, r.kind) : m.mime;
  r.width = m.width;
  r.height = m.height;
  r.seconds = m.seconds;
  r.size = fileSize;
  r.fileName = m.fileName;
  if (r.kind == kind::Document && r.fileName.empty()) r.fileName = pathToUtf8(pathFromUtf8(m.path).filename());
  r.animated = r.kind == kind::Sticker && m.animated;
  r.thumb = m.thumb;
  r.waveform = m.waveform;
  r.quotedId = quotedId;
  r.quotedFromMe = !quotedId.empty() && quotedFromMe;
  return r;
}

// ------------------------------------------------------------ the outbox

std::string textRequest(const std::string& chat, const std::string& text, const std::string& quotedId,
                        const std::vector<std::string>& mentions) {
  Json j;
  j.obj().kv("chat", chat).kv("text", text).opt("quotedId", quotedId);
  if (!mentions.empty()) {
    j.key("mentions").arr();
    for (const std::string& m : mentions) j.str(m);
    j.end();
  }
  j.end();
  return j.take();
}

std::string mediaRequest(const std::string& chat, const MediaAsk& m, const std::string& quotedId) {
  Json j;
  j.obj().kv("chat", chat).kv("kind", m.kind).kv("path", m.path).opt("caption", m.caption).opt("mime", m.mime);
  j.opt("fileName", m.fileName).opt("thumbPath", m.thumbPath).opt("width", static_cast<int64_t>(m.width));
  j.opt("height", static_cast<int64_t>(m.height)).opt("seconds", static_cast<int64_t>(m.seconds));
  j.optb("gif", m.gif).optb("animated", m.animated).opt("quotedId", quotedId);
  if (!m.waveform.empty()) j.kv("waveform", wa::base64Encode(m.waveform));
  j.end();
  return j.take();
}

std::string revisedRequest(const std::string& kindName, const std::string& request, const std::string& text) {
  const JsonIn req(request.c_str());
  if (kindName == "text") return textRequest(req.str("chat"), text, req.str("quotedId"), req.strings("mentions"));
  MediaAsk m = mediaAsk(req);
  m.caption = text;
  return mediaRequest(req.str("chat"), m, req.str("quotedId"));
}

bool maybeSent(const Store::OutboxRow& row) { return row.state == Store::OutboxQueued && row.error == kMaybeSent; }

// --------------------------------------------------------- send failures

SendOutcome sendOutcome(int waStatus, bool stillOpen, bool cancelledByPerson, bool stopping) {
  if (cancelledByPerson) return SendOutcome::Cancel;
  if (stopping) return SendOutcome::Keep;
  if (waStatus == 428 || waStatus == 408 || !stillOpen) return SendOutcome::Keep;
  return SendOutcome::Fail;
}

// -------------------------------------------------------------- stickers

namespace {

std::string hexOf(const std::string& bytes) {
  static const char kHex[] = "0123456789abcdef";
  std::string out;
  for (unsigned char c : bytes) {
    out += kHex[c >> 4];
    out += kHex[c & 15];
  }
  return out;
}

}  // namespace

StickerChange stickerChange(const wa::StickerActionUpdate& u, int64_t nowMs) {
  StickerChange out;
  const auto& a = u.action;
  std::string key = u.index.size() > 1 ? u.index[1] : std::string();
  if (key.empty() && a && !a->fileencsha256().empty()) key = hexOf(a->fileencsha256());
  if (key.empty()) return out;
  out.row.key = key;
  const bool favoriteIndex = !u.index.empty() && u.index[0] == "favoriteSticker";
  // A REMOVE still carries the sticker it removes: the flag says it (Sup's
  // own handler stored it again).
  if (u.removed || !a || (a->has_isfavorite() && !a->isfavorite())) {
    out.op = StickerChange::Remove;
    return out;
  }
  if (!(a->isfavorite() || favoriteIndex)) return out;  // another kind of sticker action: not a favorite's
  out.op = StickerChange::Put;
  Store::StickerRow& r = out.row;
  r.directPath = a->directpath();
  r.url = a->url();
  r.mediaKey = wa::Bytes(a->mediakey().begin(), a->mediakey().end());
  r.mime = a->mimetype();
  r.width = a->width();
  r.height = a->height();
  r.size = a->filelength();
  r.lottie = a->islottie();
  r.ts = nowMs;
  return out;
}

// ------------------------------------------------------------------ WebP

namespace {

uint32_t le16(const uint8_t* p) { return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8; }
uint32_t le24(const uint8_t* p) { return le16(p) | static_cast<uint32_t>(p[2]) << 16; }
uint32_t le32(const uint8_t* p) { return le24(p) | static_cast<uint32_t>(p[3]) << 24; }

}  // namespace

std::optional<WebpInfo> webpInfo(const uint8_t* d, size_t n) {
  if (!d || n < 12 || std::memcmp(d, "RIFF", 4) != 0 || std::memcmp(d + 8, "WEBP", 4) != 0) return std::nullopt;
  size_t pos = 12;
  while (pos + 8 <= n) {
    const uint8_t* fourcc = d + pos;
    const uint32_t size = le32(d + pos + 4);
    const size_t payload = pos + 8;
    if (std::memcmp(fourcc, "VP8X", 4) == 0) {
      if (size < 10 || payload + 10 > n) return std::nullopt;
      WebpInfo w;
      w.animated = (d[payload] & 0x02) != 0;
      w.width = 1 + le24(d + payload + 4);
      w.height = 1 + le24(d + payload + 7);
      return w;
    }
    if (std::memcmp(fourcc, "VP8 ", 4) == 0) {
      // A key frame: 3 bytes of frame tag, the start code, 14-bit sizes.
      if (payload + 10 > n || d[payload + 3] != 0x9d || d[payload + 4] != 0x01 || d[payload + 5] != 0x2a)
        return std::nullopt;
      WebpInfo w;
      w.width = le16(d + payload + 6) & 0x3fff;
      w.height = le16(d + payload + 8) & 0x3fff;
      return w;
    }
    if (std::memcmp(fourcc, "VP8L", 4) == 0) {
      if (payload + 5 > n || d[payload] != 0x2f) return std::nullopt;
      const uint32_t bits = le32(d + payload + 1);
      WebpInfo w;
      w.width = (bits & 0x3fff) + 1;
      w.height = ((bits >> 14) & 0x3fff) + 1;
      return w;
    }
    const size_t next = payload + static_cast<size_t>(size) + (size & 1);
    if (next <= pos) return std::nullopt;
    pos = next;
  }
  return std::nullopt;
}

// ------------------------------------------------------------ media links

std::optional<int64_t> mediaLinkExpiry(const proto::Message& message) {
  const std::optional<wa::utils::MediaContent> media = wa::utils::getMediaContent(message);
  if (!media) return std::nullopt;
  if (auto oe = wa::utils::mediaUrlExpiry(media->downloadable.directPath)) return oe;
  return wa::utils::mediaUrlExpiry(media->downloadable.url);
}

bool mediaLinkExpired(const proto::Message& message, int64_t nowSeconds) {
  const std::optional<int64_t> oe = mediaLinkExpiry(message);
  return oe && *oe < nowSeconds;
}

// --------------------------------------------------------------- progress

bool ProgressThrottle::due(Clock::time_point now, uint64_t done) {
  if (any_ && done == lastDone_) return false;
  if (now - last_ < every_) return false;
  last_ = now;
  lastDone_ = done;
  any_ = true;
  return true;
}

// ------------------------------------------------------------ partial files

size_t removeStaleParts(const fs::path& dir, std::chrono::seconds age, fs::file_time_type now) {
  size_t removed = 0;
  std::error_code ec;
  if (!fs::is_directory(dir, ec)) return 0;
  std::vector<fs::path> stale;
  for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
       !ec && it != end; it.increment(ec)) {
    std::error_code fe;
    if (!it->is_regular_file(fe) || it->path().extension() != L".part") continue;
    const fs::file_time_type t = fs::last_write_time(it->path(), fe);
    if (!fe && now - t > age) stale.push_back(it->path());
  }
  for (const fs::path& p : stale) {
    std::error_code re;
    if (fs::remove(p, re)) ++removed;
  }
  return removed;
}

// ---------------------------------------------------------- the owed wipe

std::string wipeMarkerJson(const WipeMarker& w) {
  Json j;
  j.obj().kv("v", 1).kvb("logout", w.logout).kvb("told", w.told).kv("reason", w.reason).kv("error", w.error).end();
  return j.take();
}

std::optional<WipeMarker> parseWipeMarker(const std::string& json) {
  JsonIn in(json.c_str());
  // Only a marker written whole (v 1): a torn one is no reason to wipe.
  if (!in.ok() || in.num("v") != 1) return std::nullopt;
  WipeMarker w;
  w.logout = in.boolean("logout");
  w.told = in.boolean("told");
  w.reason = static_cast<int>(in.num("reason"));
  w.error = in.str("error");
  return w;
}

bool writeWipeMarker(const fs::path& file, const WipeMarker& w) {
  fs::path tmp = file;
  tmp += ".part";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    const std::string text = wipeMarkerJson(w);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.close();
    if (!out) {
      std::error_code ec;
      fs::remove(tmp, ec);
      return false;
    }
  }
  std::error_code ec;
  fs::rename(tmp, file, ec);
  if (ec) {
    fs::remove(tmp, ec);
    return false;
  }
  return true;
}

std::optional<WipeMarker> readWipeMarker(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  if (!in) return std::nullopt;
  const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  return parseWipeMarker(text);
}

}  // namespace wacore::act
