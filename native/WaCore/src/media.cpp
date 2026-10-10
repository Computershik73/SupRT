// Media: downloads into the cache, profile pictures, and ranged reads for
// video playback. Every request goes through BaileysCPP's HTTP client
// (wa::net::connect), and so through LovitTls (or mbedTLS) and the proxy,
// like the WebSocket itself.
#include "client.h"

#include "net_config.h"
#include "utils/http.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>

namespace wacore {

bool voiceToWav(const std::string& oggPath, const std::string& wavPath);  // audio.cpp

namespace fs = std::filesystem;

namespace {

// Lottie stickers come wrapped (lottieStickerMessage{message{stickerMessage}}),
// which BaileysCPP's media helpers do not unwrap: hand them the sticker.
wa::WAMessage forDownload(const wa::WAMessage& msg) {
  if (!msg.hasMessage()) return msg;
  proto::Message storage;
  const proto::Message* c = unwrapContent(&msg.message(), storage);
  if (!c) return msg;
  if (!c->has_stickermessage() && !c->has_imagemessage() && !c->has_videomessage() && !c->has_audiomessage() &&
      !c->has_documentmessage() && !c->has_ptvmessage()) {
    // The photo, video or document in a template / interactive message's
    // header (BaileysCPP finds buttons' and hydrated templates' itself, not
    // an interactive message's).
    proto::Message header;
    if (const proto::Message* h = headerMediaOf(*c, header)) {
      wa::WAMessage out = msg;
      *out.info.mutable_message() = *h;
      return out;
    }
    return msg;
  }
  if (c == &msg.message()) return msg;
  wa::WAMessage out = msg;
  *out.info.mutable_message() = *c;
  return out;
}

// The mimetype and the file name are the sender's: mediaExtension keeps only
// a strict [a-z0-9] extension of them (message_view.h).
std::string extensionFor(const MessageRow& row) {
  return mediaExtension(row.kind, row.lottie, row.mime, row.fileName);
}

// A cached path the store gave back, if it is still one to hand out: an
// existing file, and no ".." in it (a path stored before names were checked
// could point anywhere).
bool usableCached(const std::string& cached) {
  if (cached.empty()) return false;
  const fs::path p = pathFromUtf8(cached);
  std::error_code ec;
  return !hasParentRef(p) && fs::is_regular_file(p, ec);
}

bool writeFile(const fs::path& path, const std::string& data) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(data.data(), static_cast<std::streamsize>(data.size()));
  return static_cast<bool>(out);
}

}  // namespace

std::string Client::downloadMedia(const std::string& chat, const std::string& id) { return downloadMedia(chat, id, 0); }

// actions: `flags` kNoReupload (an automatic download: no re-upload asked of
// the phone), progress events while it runs, a cancel (cancelTransfer).
std::string Client::downloadMedia(const std::string& chat, const std::string& id, int flags) {
  {
    const std::string cached = store_->mediaPath(chat, id);
    if (usableCached(cached)) return cached;
  }
  // One download per message at a time: the chat page asks again while the
  // first request is still running.
  const std::string key = chat + "/" + id;
  {
    std::unique_lock<std::mutex> lk(downloadMtx_);
    downloadCv_.wait(lk, [&] { return !downloading_.count(key); });
    downloading_.insert(key);
  }
  struct Release {
    Client* c;
    std::string key;
    ~Release() {
      {
        std::lock_guard<std::mutex> lk(c->downloadMtx_);
        c->downloading_.erase(key);
      }
      c->downloadCv_.notify_all();
    }
  } release{this, key};

  {
    const std::string cached = store_->mediaPath(chat, id);
    if (usableCached(cached)) return cached;
  }

  auto msg = loadMessage(chat, id);
  if (!msg) throw std::runtime_error("no such message");
  const MessageRow row = makeRow(*msg, chat, {});
  const wa::WAMessage target = forDownload(*msg);

  // Every part of the name is remote data (chat JID, message id, the
  // sender's mimetype): fileIn refuses anything that would land outside
  // media\<chat>\.
  const fs::path dir = fileIn(dataDir_ / "media", safeFileName(chat));
  fs::create_directories(dir);
  const fs::path file = fileIn(dir, safeFileName(id) + extensionFor(row));
  fs::path tmp = file;
  tmp += ".part";
  // A download that fails (not connected, a dropped connection, a bad MAC, a
  // full disk) leaves no "<file>.part" behind in media\; after the rename
  // there is nothing left to remove. Declared before the stream below, so the
  // file is closed first.
  struct DropPart {
    fs::path path;
    ~DropPart() {
      std::error_code ec;
      fs::remove(path, ec);
    }
  } dropPart{tmp};

  auto s = socket();
  const bool automatic = (flags & kNoReupload) != 0;
  // An automatic download (a photo or a sticker shown in the chat) never asks
  // the phone to upload expired media again: history photos mostly never
  // are, and each request held a worker for the 60 s wait (Sup thumbnail():
  // only a tap asks the phone). An expired link fails at once.
  if (automatic && target.hasMessage() && act::mediaLinkExpired(target.message(), s->serverNowSeconds()))
    throw wa::WaError("media link expired: only a download asked for asks the phone for it again", 410);

  // Progress about four times a second (Sup downloadMedia: the bytes off the
  // network), and the cancel: thrown from here, it stops the download.
  const std::shared_ptr<Transfer> transfer = beginTransfer(chat, id);
  struct EndTransfer {
    Client& c;
    const std::string& chat;
    const std::string& id;
    const std::shared_ptr<Transfer>& t;
    ~EndTransfer() { c.endTransfer(chat, id, t); }
  } endTransfer{*this, chat, id, transfer};
  act::ProgressThrottle throttle(std::chrono::steady_clock::now(), std::chrono::milliseconds(options_.progressEveryMs));
  const int64_t total = static_cast<int64_t>(row.size);
  wa::utils::MediaDownloadOptions o;
  o.onReceived = [&](uint64_t received) {
    if (transfer->cancel.load()) throw wa::WaError("download cancelled", 499);
    const int64_t done = total > 0 ? std::min<int64_t>(static_cast<int64_t>(received), total) : static_cast<int64_t>(received);
    if (throttle.due(std::chrono::steady_clock::now(), static_cast<uint64_t>(done))) progressEvent(chat, id, done, total);
  };
  try {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("cannot write " + pathToUtf8(tmp));
    auto sink = [&](const uint8_t* d, size_t n) {
      out.write(reinterpret_cast<const char*>(d), static_cast<std::streamsize>(n));
    };
    if (automatic) {
      // As downloadMediaMessage does it, without its re-upload on a link
      // gone from the CDN.
      const wa::utils::MediaContent media = wa::utils::assertMediaContent(target.message());
      const wa::auth::Config& cfg = s->config();
      o.tlsCaFile = cfg.tlsCaFile;
      o.proxy = cfg.fetchAgent;
      o.headers = cfg.options.headers;
      o.scheme = cfg.mediaUrlScheme;
      wa::utils::downloadContentFromMessage(media.downloadable, media.mediaType, sink, o);
    } else {
      s->downloadMediaMessage(target, sink, o);
    }
    out.close();
    if (!out) throw std::runtime_error("cannot write " + pathToUtf8(tmp));
  } catch (...) {
    if (throttle.any()) progressEvent(chat, id, -1, total);
    throw;
  }
  if (throttle.any()) progressEvent(chat, id, total, total);
  std::error_code ec;
  fs::rename(tmp, file, ec);
  if (ec) {
    fs::remove(tmp, ec);
    throw std::runtime_error("cannot store the download");
  }
  const std::string path = pathToUtf8(file);
  store_->setMediaPath(chat, id, path);
  return path;
}

std::string Client::voiceWav(const std::string& chat, const std::string& id) {
  const fs::path ogg = pathFromUtf8(downloadMedia(chat, id));
  // Next to the note, under its name: "<id>.ogg" -> "<id>.wav" (our own notes
  // are where the app put them). fileIn checks it stays in that folder.
  const fs::path wav = fileIn(ogg.parent_path(), pathToUtf8(ogg.stem()) + ".wav");
  const std::string out = pathToUtf8(wav);
  std::error_code ec;
  if (fs::is_regular_file(wav, ec)) return out;
  if (!voiceToWav(pathToUtf8(ogg), out)) throw std::runtime_error("not an Ogg/Opus voice note");
  return out;
}

std::string Client::profilePicture(const std::string& jid, bool full) { return profilePicture(jid, full ? kPicFull : 0); }

// actions: kPicCached - only the kept picture, at once (Sup fetchProfile
// shows it first); the query waits 10 s at most (an unanswered one held an
// avatar worker for the 60 s default), and on no answer (408/428) the kept
// picture stays the face; a body cut short is not kept (it was cached for
// 24 h, half gray).
std::string Client::profilePicture(const std::string& jid, int flags) {
  const bool full = (flags & kPicFull) != 0;
  const fs::path dir = dataDir_ / "avatars";
  fs::create_directories(dir);
  const std::string base = safeFileName(jid) + (full ? "_full" : "");
  const fs::path file = fileIn(dir, base + ".jpg");
  const fs::path none = fileIn(dir, safeFileName(jid) + ".none");

  auto ageHours = [](const fs::path& p) -> double {
    std::error_code ec;
    auto t = fs::last_write_time(p, ec);
    if (ec) return 1e9;
    return std::chrono::duration<double, std::ratio<3600>>(fs::file_time_type::clock::now() - t).count();
  };
  std::error_code ec;
  if (flags & kPicCached) return fs::exists(file, ec) ? pathToUtf8(file) : std::string();
  if (fs::exists(file, ec) && ageHours(file) < 24) return pathToUtf8(file);
  if (fs::exists(none, ec) && ageHours(none) < 6) return {};

  std::shared_ptr<Socket> s;
  try {
    s = socket();
  } catch (...) {
    // Offline: an old picture is still the right face.
    return fs::exists(file, ec) ? pathToUtf8(file) : std::string();
  }
  std::optional<std::string> url;
  try {
    url = s->profilePictureUrl(jid, full ? "image" : "preview", std::chrono::milliseconds(options_.avatarQueryMs));
  } catch (const wa::WaError& e) {
    // No answer: what is kept stays the face (asked again once it is a day
    // old); with nothing kept, the error - the app asks again later.
    if ((e.statusCode == 408 || e.statusCode == 428) && fs::exists(file, ec)) return pathToUtf8(file);
    // 401/404: hidden by privacy settings or no picture at all.
    if (e.statusCode != 401 && e.statusCode != 404 && e.statusCode != 403) throw;
  }
  if (!url || url->empty()) {
    writeFile(none, "");
    fs::remove(file, ec);
    return {};
  }
  wa::utils::HttpOptions opts;
  opts.proxy = net::proxyFor(*url);  // tlsCaFile empty: the embedded roots
  opts.timeoutSecs = 30;
  opts.keepAlive = true;  // one handshake for a screenful of avatars
  const wa::utils::HttpResult r = wa::utils::httpRequest("GET", *url, "", opts);
  // A 200 whose body broke off (a dropped connection, a timeout) carries the
  // network error: nothing is kept, the next request fetches it again.
  if (r.status != 200 || r.body.empty() || !r.error.empty())
    throw std::runtime_error("profile picture: HTTP " + std::to_string(r.status) + " " + r.error);
  fs::path tmp = file;
  tmp += ".part";
  if (!writeFile(tmp, r.body)) {
    fs::remove(tmp, ec);
    throw std::runtime_error("cannot store the profile picture");
  }
  fs::rename(tmp, file, ec);
  if (ec) {
    fs::remove(tmp, ec);
    throw std::runtime_error("cannot store the profile picture");
  }
  fs::remove(none, ec);
  return pathToUtf8(file);
}

// ---------------------------------------------- downloads of what is deleted

void Client::removeCachedMedia(const std::string& path) {
  if (path.empty()) return;
  const fs::path file = pathFromUtf8(path);
  if (hasParentRef(file)) return;
  // Only the download cache: a file of ours we sent is the app's (outbox).
  const fs::path root = (dataDir_ / "media").lexically_normal();
  const fs::path dir = file.parent_path().lexically_normal();
  if (dir.parent_path() != root) return;
  std::error_code ec;
  fs::remove(file, ec);
  fs::path wav = dir / file.stem();
  wav += ".wav";
  fs::remove(wav, ec);
}

void Client::removeChatMedia(const std::string& chat) {
  try {
    std::error_code ec;
    fs::remove_all(fileIn(dataDir_ / "media", safeFileName(chat)), ec);
  } catch (const std::exception&) {
    // not a name of ours: nothing to remove
  }
}

// ---------------------------------------------------------------- streams

std::unique_ptr<Client::Stream> Client::openStream(const std::string& chat, const std::string& id) {
  auto msg = loadMessage(chat, id);
  if (!msg) throw std::runtime_error("no such message");
  const MessageRow row = makeRow(*msg, chat, {});
  if (row.size == 0) throw std::runtime_error("the media size is unknown");
  auto s = std::make_unique<Stream>();
  s->client = this;
  s->chat = chat;
  s->id = id;
  s->message = forDownload(*msg);
  s->size = row.size;
  s->mime = row.mime.empty() ? "video/mp4" : row.mime;
  return s;
}

int Client::readStream(Stream& st, uint64_t offset, uint8_t* buffer, int count) {
  if (offset >= st.size || count <= 0) return 0;
  const uint64_t end = std::min<uint64_t>(st.size, offset + static_cast<uint64_t>(count));
  std::lock_guard<std::mutex> lk(st.mtx);

  // Bytes of this read already in `buffer`. A range cut short (a dropped
  // connection, a proxy reset) fails with BaileysCPP's network error (500),
  // but what came before is right - a range has no MAC to check, and only
  // decrypted bytes reach the sink: a short read, and the reader asks for the
  // rest from where it ends (as before patch 0014 made the cut an error).
  size_t got = 0;
  auto attempt = [&](const wa::WAMessage& msg) -> int {
    const wa::utils::MediaContent media = wa::utils::assertMediaContent(msg.message());
    wa::utils::MediaDownloadOptions o;
    o.startByte = offset;
    o.endByte = end;
    o.proxy = net::proxyUrl();  // tlsCaFile empty: the embedded roots
    got = 0;
    const size_t want = static_cast<size_t>(end - offset);
    wa::utils::downloadContentFromMessage(media.downloadable, media.mediaType,
                                          [&](const uint8_t* d, size_t n) {
                                            const size_t take = std::min(n, want - got);
                                            std::memcpy(buffer + got, d, take);
                                            got += take;
                                          },
                                          o);
    return static_cast<int>(got);
  };
  // Gone from the CDN, by the rule downloadMediaMessage uses
  // (utils::mediaGoneFromCdn: 404/410, a 403 past the link's `oe` or on a
  // link without one) and by the server's clock - a phone's own can be far
  // off: the open socket's, else the offset its last login gave.
  auto gone = [&](const wa::WaError& e) {
    std::shared_ptr<Socket> s;
    {
      std::lock_guard<std::mutex> sl(sockMtx_);
      if (sock_ && open_) s = sock_;
    }
    return wa::utils::mediaGoneFromCdn(e.statusCode, e.data, s ? s->serverNowSeconds() : serverNow());
  };

  for (int tries = 0;; ++tries) {
    try {
      return attempt(st.message);
    } catch (const wa::WaError& e) {
      if (got > 0) return static_cast<int>(got);
      if (gone(e)) break;
      if (tries > 0) throw;
      wa::log::info(std::string("media stream: ") + e.what() + " (" + std::to_string(e.statusCode) +
                    "), once more");
    } catch (const std::exception& e) {
      if (got > 0) return static_cast<int>(got);
      if (tries > 0) throw;
      wa::log::info(std::string("media stream: ") + e.what() + ", once more");
    }
  }
  // Gone from the CDN: the phone uploads it again; the reads after this one
  // use the new link.
  auto s = socket();
  const wa::WAMessage fresh = s->updateMediaMessage(st.message);
  st.message = forDownload(fresh);
  try {
    return attempt(st.message);
  } catch (const std::exception&) {
    if (got > 0) return static_cast<int>(got);
    throw;
  }
}

}  // namespace wacore
