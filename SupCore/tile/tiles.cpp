#include "tile/tiles.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <system_error>

#include "db/db.h"
#include "log/log.h"
#include "paths.h"
#include "tile/render.h"

namespace sup::tile {

namespace {

int64_t nowMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

bool exists(const std::string &path)
{
    std::error_code ec;
    return std::filesystem::exists(paths::fsPath(path), ec);
}

// "w-12-0.png" -> 12; 0 for a name that is not ours.
uint64_t genOf(const std::string &name)
{
    if (name.size() < 3 || name[1] != '-') return 0;
    return std::strtoull(name.c_str() + 2, nullptr, 10);
}

} // namespace

std::string largeAvatar(const std::string &avatar)
{
    const size_t dot = avatar.rfind('.');
    return dot == std::string::npos ? avatar + ".192.jpg" : avatar.substr(0, dot) + ".192" + avatar.substr(dot);
}

Tiles::Tiles(std::string dbPath, std::string dir, Hooks hooks)
    : dbPath_(std::move(dbPath))
    , dir_(std::move(dir))
    , hooks_(std::move(hooks))
    , lane_("sup-tiles")
{
}

Tiles::~Tiles()
{
    lane_.drop();
    // On the lane: the renderer's COM objects belong to its thread's apartment.
    lane_.post([this] {
        renderer_.reset();
        db_.reset();
    });
    lane_.stop();
}

void Tiles::refresh()
{
    if (!pending_.exchange(true)) lane_.post([this] { run(); });
}

void Tiles::run()
{
    pending_ = false;
    if (!db_) db_.reset(new db::Db(dbPath_, db::Mode::Reader));
    State st = collect(*db_, nowMs());
    for (Card &c : st.cards) {
        if (!c.avatarKnown && hooks_.fetchAvatar) hooks_.fetchAvatar(c.jid);
        if (c.avatar.empty()) continue;
        const std::string large = largeAvatar(c.avatar);
        if (exists(large)) c.avatar = large;
        else if (hooks_.fetchLarge) hooks_.fetchLarge(c.jid, large, [this] { refresh(); });
    }
    if (sent_ && st == last_) return;

    if (!st.cards.empty() && !renderer_) renderer_.reset(new Renderer);
    if (renderer_ && !renderer_->ok()) {
        SUP_WARN("tile") << "cannot draw:" << renderer_->error().c_str();
        renderer_.reset();  // tried again on the next change
        return;
    }
    std::error_code ec;
    std::filesystem::create_directories(paths::fsPath(dir_), ec);
    // The clock: names never repeat across runs, so no tile shows a cached old picture.
    const uint64_t prev = gen_;
    gen_ = std::max<uint64_t>(gen_ + 1, uint64_t(nowMs()));
    const std::string g = std::to_string(gen_);
    wire::TileState f;
    f.unread = st.unread;
    if (!st.cards.empty()) {
        f.mediumTile = dir_ + "\\m-" + g + ".png";
        f.smallTile = dir_ + "\\s-" + g + ".png";
        bool ok = renderer_->drawCount(st.unread, Renderer::kMedium, f.mediumTile) &&
                  renderer_->drawCount(st.unread, Renderer::kSmall, f.smallTile);
        for (size_t i = 0; ok && i < st.cards.size(); ++i) {
            f.chats.push_back(st.cards[i].jid);
            f.wide.push_back(dir_ + "\\w-" + g + "-" + std::to_string(i) + ".png");
            ok = renderer_->drawCard(st.cards[i], st.cards[i].avatar, f.wide.back());
        }
        if (!ok) {
            SUP_WARN("tile") << "drawing failed:" << renderer_->error().c_str();
            return;
        }
    }
    last_ = std::move(st);
    sent_ = true;
    if (hooks_.emit) hooks_.emit(std::move(f));
    prune(prev);
}

void Tiles::prune(uint64_t keepFrom)
{
    if (keepFrom == 0) return;
    std::error_code ec;
    for (const auto &e : std::filesystem::directory_iterator(paths::fsPath(dir_), ec)) {
        const std::string name = paths::utf8(e.path().filename());
        if (genOf(name) < keepFrom) std::filesystem::remove(e.path(), ec);
    }
}

} // namespace sup::tile
