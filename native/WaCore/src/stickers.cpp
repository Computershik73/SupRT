// The phone's favorite stickers (Sup Messenger: the StickerActionUpdate
// handler, downloadStickers, resyncForStickers), ported.
//
// The phone keeps its favorites in app state (StickerAction); BaileysCPP
// reports them as StickerActionUpdate (patch 0021). Each is kept in the
// store (stickers), its file fetched to <data>\stickers\fav-<key>.webp (not
// Lottie ones: nothing here plays them as a sticker of ours), and the app is
// told ("stickers"). The favorites that went by before they were kept are in
// the app state's snapshots: once per store they are read from there - and
// only they. Sup resets the collections' versions and calls resyncAppState,
// which applies every action of the snapshots again as if it came now: a
// "delete chat" of long ago would delete the chat that has new messages
// since, an "archive" re-archive a chat its new messages took out, a "read"
// clear what is unread now. Reading the snapshots here applies nothing but
// the stickers, and leaves the app state's versions as they are.
#include "client.h"

#include <cstdlib>
#include <fstream>
#include <iterator>

#include "binary/node_utils.h"
#include "utils/chat_utils.h"
#include "utils/media.h"
#include "utils/proto_json.h"

namespace wacore {

namespace fs = std::filesystem;

namespace {

wa::utils::MediaDownloadOptions downloadOptions(const Socket& s) {
  const wa::auth::Config& cfg = s.config();
  wa::utils::MediaDownloadOptions o;
  o.tlsCaFile = cfg.tlsCaFile;
  o.proxy = cfg.fetchAgent;
  o.headers = cfg.options.headers;
  o.scheme = cfg.mediaUrlScheme;
  // Small files on a connection's own background thread: a stalled one must
  // not hold the reconnect (dropSocket joins it) for the default minute.
  o.timeoutSecs = 20;
  return o;
}

}  // namespace

void Client::onSticker(const wa::StickerActionUpdate& u) {
  const act::StickerChange change = act::stickerChange(u, nowMs());
  if (change.op == act::StickerChange::Ignore) return;
  auto apply = [this, change] {
    if (change.op == act::StickerChange::Put) {
      store_->putSticker(change.row);
    } else {
      store_->removeSticker(change.row.key);
      std::error_code ec;
      try {
        fs::remove(fileIn(dataDir_ / "stickers", "fav-" + safeFileName(change.row.key) + ".webp"), ec);
      } catch (const std::exception&) {
        // not a name of ours: nothing was stored under it
      }
    }
    events_.push(R"({"type":"stickers"})");
  };
  guard_.run("sticker", apply, [&] { return ingest::WriteGuard::Copy{apply, 1024}; });
  if (change.op == act::StickerChange::Put) background([this] { fetchStickers(false); });
}

void Client::fetchStickers(bool withFailed) {
  // One fetch at a time; a favorite that comes meanwhile is fetched by the
  // one running (it looks again before it ends).
  if (fetchingStickers_.exchange(true)) {
    stickersAgain_ = true;
    return;
  }
  struct Done {
    std::atomic<bool>& flag;
    ~Done() { flag = false; }
  } done{fetchingStickers_};
  bool changed = false;
  do {
    stickersAgain_ = false;
    std::shared_ptr<Socket> s;
    {
      std::lock_guard<std::mutex> lk(sockMtx_);
      if (sock_ && open_) s = sock_;
    }
    if (!s) break;
    const std::vector<Store::StickerRow> rows = store_->stickersToFetch(withFailed);
    withFailed = false;
    if (rows.empty()) continue;
    const fs::path dir = dataDir_ / "stickers";
    fs::create_directories(dir);
    for (const Store::StickerRow& r : rows) {
      if (!connected()) break;
      try {
        wa::utils::DownloadableMessage d;
        d.mediaKey = r.mediaKey;
        d.directPath = r.directPath;
        d.url = r.url;
        const wa::Bytes webp = wa::utils::downloadContentFromMessage(d, "sticker", downloadOptions(*s));
        const std::optional<act::WebpInfo> info = act::webpInfo(webp.data(), webp.size());
        const fs::path file = fileIn(dir, "fav-" + safeFileName(r.key) + ".webp");
        fs::path tmp = file;
        tmp += ".part";
        {
          std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
          out.write(reinterpret_cast<const char*>(webp.data()), static_cast<std::streamsize>(webp.size()));
          out.close();
          if (!out) {
            std::error_code ec;
            fs::remove(tmp, ec);
            throw std::runtime_error("cannot write " + pathToUtf8(tmp));
          }
        }
        std::error_code ec;
        fs::rename(tmp, file, ec);
        if (ec) {
          fs::remove(tmp, ec);
          throw std::runtime_error("cannot store the sticker");
        }
        store_->setStickerFile(r.key, Store::StickerDone, pathToUtf8(file), info ? (info->animated ? 1 : 0) : -1);
        changed = true;
      } catch (const std::exception& e) {
        // Gone from the CDN (404/410, a 403 past the link's expiry - by the
        // server's clock): it never comes back by itself, only a new media
        // key or link does (putSticker). Anything else is tried again at
        // the next opens, a few times (Store::kStickerTries), not at every
        // open for ever - each a request that may stall on a bad link.
        const auto* wae = dynamic_cast<const wa::WaError*>(&e);
        const bool gone = wae && wa::utils::mediaGoneFromCdn(wae->statusCode, wae->data, s->serverNowSeconds());
        wa::log::warn("favorite sticker " + r.key + ": " + e.what() + (gone ? " (gone from the CDN)" : ""));
        try {
          store_->setStickerFile(r.key, gone ? Store::StickerGone : Store::StickerFailed, "");
        } catch (const std::exception&) {
        }
      }
    }
  } while (stickersAgain_);
  if (changed) events_.push(R"({"type":"stickers"})");
}

void Client::readFavoriteSnapshots(Socket& s) {
  static const char* const kCollections[] = {"critical_block", "critical_unblock_low", "regular_high", "regular",
                                             "regular_low"};
  const auto getKey = [&s](const std::string& id) -> std::optional<proto::Message_AppStateSyncKeyData> {
    const auto raw = s.keys().getOne(wa::auth::KeyType::AppStateSyncKey, id);
    if (!raw) return std::nullopt;
    proto::Message_AppStateSyncKeyData data;
    if (!wa::utils::protoFromJson(*raw, &data)) return std::nullopt;
    return data;
  };
  const wa::utils::MediaDownloadOptions blobs = downloadOptions(s);
  const wa::utils::BlobDownloader download = [&blobs](const proto::ExternalBlobReference& ref) {
    wa::utils::DownloadableMessage d;
    d.mediaKey = wa::Bytes(ref.mediakey().begin(), ref.mediakey().end());
    d.directPath = ref.directpath();
    return wa::utils::downloadContentFromMessage(d, "md-app-state", blobs);
  };
  const auto macs = s.config().appStateMacVerification;

  // As resyncAppState reads them (a snapshot from version 0, then the
  // patches after it), but nothing is written to the key store and nothing
  // is processed except the sticker actions.
  std::map<std::string, wa::utils::LTHashState> states;
  wa::utils::ChatMutationMap mutations;
  std::vector<std::string> toHandle(std::begin(kCollections), std::end(kCollections));
  bool complete = true;
  for (int round = 0; !toHandle.empty(); ++round) {
    if (round >= 10) {
      complete = false;
      break;
    }
    std::vector<wa::binary::BinaryNode> nodes;
    for (const std::string& name : toHandle) {
      const auto it = states.find(name);
      const bool first = it == states.end();
      nodes.push_back(wa::binary::node("collection", {{"name", name},
                                                      {"version", first ? "0" : std::to_string(it->second.version)},
                                                      {"return_snapshot", first ? "true" : "false"}}));
    }
    // The query itself, or a snapshot's blob, that fails (an error answer,
    // a media host out of reach) counts as a try as well: read again at the
    // next open, the third try the last - not every open for ever, each
    // with every collection's snapshot again. Not the connection going
    // (428, or not open any more: the app suspended, the link dropped right
    // after the open): that is no read at all, and three short connections
    // would have ended the import for good - read again at the next open,
    // nothing written.
    std::vector<wa::utils::CollectionPatches> colls;
    try {
      const wa::binary::BinaryNode result = s.query(
          wa::binary::node("iq", {{"to", "s.whatsapp.net"}, {"xmlns", "w:sync:app:state"}, {"type", "set"}},
                           std::vector<wa::binary::BinaryNode>{wa::binary::node("sync", {}, std::move(nodes))}));
      colls = wa::utils::extractSyncdPatches(result, download);
    } catch (const std::exception& e) {
      const auto* wae = dynamic_cast<const wa::WaError*>(&e);
      if ((wae && wae->statusCode == wa::socket::kConnectionClosed) || !connected()) {
        wa::log::warn(std::string("favorite stickers: the connection went before the app state's snapshots came (") +
                      e.what() + "): again at the next open");
        return;
      }
      wa::log::warn(std::string("favorite stickers: the app state's snapshots not read: ") + e.what());
      complete = false;
      break;
    }
    std::vector<std::string> next;
    for (const wa::utils::CollectionPatches& coll : colls) {
      try {
        if (coll.snapshot) {
          wa::utils::DecodedAppState r =
              wa::utils::decodeSyncdSnapshot(coll.name, *coll.snapshot, getKey, std::nullopt, macs.snapshot);
          states[coll.name] = r.state;
          mutations.merge(r.mutationMap);
        } else if (!states.count(coll.name)) {
          states[coll.name] = wa::utils::LTHashState{};
        }
        if (!coll.patches.empty()) {
          wa::utils::DecodedAppState r = wa::utils::decodePatches(coll.name, coll.patches, states[coll.name], getKey,
                                                                  download, std::nullopt, macs.patch);
          states[coll.name] = r.state;
          mutations.merge(r.mutationMap);
        }
        if (coll.hasMorePatches) next.push_back(coll.name);
      } catch (const std::exception& e) {
        // A key not here yet, a blob that did not come: read again at the next open.
        wa::log::warn("favorite stickers: " + coll.name + " not read: " + e.what());
        complete = false;
      }
    }
    toHandle = std::move(next);
  }

  // The sticker actions, as processSyncAction reports them.
  std::vector<act::StickerChange> changes;
  mutations.forEach([&](const wa::utils::ChatMutation& m) {
    const bool hasValue = m.syncAction.has_value();
    const proto::SyncActionValue& value = m.syncAction.value();
    const std::string type = m.index.empty() ? std::string() : m.index[0];
    if (!((hasValue && value.has_stickeraction()) || type == "favoriteSticker")) return;
    wa::StickerActionUpdate u;
    u.index = m.index;
    if (hasValue && value.has_stickeraction()) u.action = value.stickeraction();
    u.removed = m.operation == proto::SyncdMutation_SyncdOperation_REMOVE;
    act::StickerChange c = act::stickerChange(u, nowMs());
    if (c.op == act::StickerChange::Ignore) return;
    // When it was marked on the phone: the panel lists the newest first.
    if (hasValue && value.timestamp() > 0) c.row.ts = value.timestamp();
    changes.push_back(std::move(c));
  });
  size_t put = 0;
  // A collection that cannot be read (its key never came) is not fetched
  // again at every open for ever: the third try is the last.
  const int tries = std::atoi(store_->kvGet("stickers.tries").c_str()) + 1;
  const bool done = complete || tries >= 3;
  {
    Store::Batch batch(*store_);
    for (const act::StickerChange& c : changes) {
      if (c.op == act::StickerChange::Put) {
        store_->putSticker(c.row);
        ++put;
        continue;
      }
      store_->removeSticker(c.row.key);
      std::error_code ec;
      try {
        fs::remove(fileIn(dataDir_ / "stickers", "fav-" + safeFileName(c.row.key) + ".webp"), ec);
      } catch (const std::exception&) {
      }
    }
    store_->kvSet("stickers.tries", std::to_string(tries));
    if (done) store_->kvSet("stickers.synced", "1");
    batch.commit();
  }
  wa::log::info("favorite stickers from the app state's snapshots: " + std::to_string(put) +
                (done ? std::string() : std::string(" (not all read: again at the next open)")));
  if (!changes.empty()) events_.push(R"({"type":"stickers"})");
}

}  // namespace wacore
