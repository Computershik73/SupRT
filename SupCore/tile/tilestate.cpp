#include "tile/tilestate.h"

#include "db/db.h"
#include "db/display.h"
#include "db/types.h"

namespace sup::tile {

namespace {

bool kindOf(int type, int flags, Media *out)
{
    switch (db::MsgType(type)) {
    case db::MsgType::Image: *out = Media::Photo; return true;
    case db::MsgType::Video: *out = (flags & db::Gif) ? Media::Gif : Media::Video; return true;
    case db::MsgType::Voice: *out = Media::Voice; return true;
    case db::MsgType::Audio: *out = Media::Audio; return true;
    case db::MsgType::Sticker: *out = Media::Sticker; return true;
    case db::MsgType::Document: *out = Media::Document; return true;
    case db::MsgType::Location: *out = Media::Location; return true;
    case db::MsgType::Contact: *out = Media::Contact; return true;
    default: return false;
    }
}

bool hasWords(int type)
{
    return type == int(db::MsgType::Text) || type == int(db::MsgType::Image) || type == int(db::MsgType::Video);
}

} // namespace

State collect(db::Db &db, int64_t nowMs)
{
    State st;
    // The same silence as notify::collect.
    db::Stmt chats = db.prepare(
        "SELECT c.id, c.jid, c.kind, c.unread, COALESCE(ct.name, c.name, ct.notify), COALESCE(ct.avatar_path, ''),"
        " ct.avatar_id IS NOT NULL"
        " FROM chats c LEFT JOIN contacts ct ON ct.jid = c.jid"
        " WHERE c.unread > 0 AND c.archived = 0 AND c.kind != ?1"
        " AND NOT (COALESCE(c.muted_until, 0) = -1 OR COALESCE(c.muted_until, 0) > ?2)"
        " ORDER BY c.last_ts DESC, c.id DESC");
    chats.bind(1, int64_t(db::ChatKind::Broadcast));
    chats.bind(2, nowMs);
    db::Stmt msgs = db.prepare(
        "SELECT m.type, m.text, m.flags, COALESCE(st.name, st.notify), st.jid"
        " FROM messages m LEFT JOIN contacts st ON st.id = m.sender"
        " WHERE m.chat = ?1 AND m.from_me = 0 AND (m.flags & ?2) = 0"
        " ORDER BY m.ts DESC, m.id DESC LIMIT ?3");
    while (chats.step()) {
        const int64_t unread = chats.i64(3);
        st.unread += unread;
        if (st.cards.size() == kMaxCards) continue;
        Card c;
        c.jid = std::string(chats.text(1));
        c.group = chats.i64(2) == int64_t(db::ChatKind::Group);
        c.title = std::string(chats.text(4));
        if (c.title.empty()) c.title = display::phoneTitle(c.jid);
        c.avatar = std::string(chats.text(5));
        c.avatarKnown = chats.i64(6) != 0;
        msgs.bind(1, chats.i64(0));
        msgs.bind(2, int64_t(db::Hidden | db::Revoked));
        msgs.bind(3, unread);
        while (msgs.step()) {
            const int type = static_cast<int>(msgs.i64(0));
            const std::string text = display::visibleText(std::string(msgs.text(1)));
            Media kind;
            if (kindOf(type, static_cast<int>(msgs.i64(2)), &kind)) ++c.media[size_t(kind)];
            if (c.text.empty() && hasWords(type) && !text.empty()) {
                c.text = text;
                if (c.group) {
                    std::string author(msgs.text(3));
                    if (author.empty()) author = display::phoneTitle(std::string(msgs.text(4)));
                    c.text = author + ": " + c.text;
                }
            }
        }
        msgs.reset();
        st.cards.push_back(std::move(c));
    }
    return st;
}

} // namespace sup::tile
