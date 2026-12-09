#include "notify/alerts.h"

#include "db/db.h"
#include "db/display.h"
#include "db/types.h"

namespace sup::notify {

// SupRT: no QString round trip (Sup's qs()/utf8()): display works on UTF-8.
std::vector<Alert> collect(db::Db &db, const std::vector<std::string> &notifyChats,
                           const std::vector<std::string> &readChats, int64_t nowMs)
{
    std::vector<Alert> out;
    if (!notifyChats.empty()) {
        db::Stmt s = db.prepare(
            "SELECT c.kind, COALESCE(ct.name, c.name, ct.notify), c.unread, c.archived, COALESCE(c.muted_until, 0),"
            " m.text, m.type, m.flags, m.from_me, COALESCE(st.name, st.notify), st.jid, COALESCE(ct.avatar_path, '')"
            " FROM chats c LEFT JOIN contacts ct ON ct.jid = c.jid LEFT JOIN messages m ON m.id = c.last_msg"
            " LEFT JOIN contacts st ON st.id = m.sender WHERE c.jid = ?1");
        for (const std::string &jid : notifyChats) {
            s.bind(1, jid);
            if (s.step()) {
                const int64_t muted = s.i64(4);
                // SupRT: statuses (status@broadcast, kind Broadcast) never alert.
                const bool silent = s.i64(3) != 0 || muted == -1 || muted > nowMs ||
                                    s.i64(0) == int64_t(db::ChatKind::Broadcast);
                if (!silent && !s.isNull(6) && s.i64(8) == 0) {
                    Alert a;
                    a.jid = jid;
                    const std::string title(s.text(1));
                    a.title = title.empty() ? display::phoneTitle(jid) : title;
                    std::string body = display::preview(static_cast<int>(s.i64(6)), std::string(s.text(5)), static_cast<int>(s.i64(7)));
                    if (s.i64(0) == int(db::ChatKind::Group)) {
                        std::string sender(s.text(9));
                        if (sender.empty()) sender = display::phoneTitle(std::string(s.text(10)));
                        body = sender + ": " + body;
                    }
                    a.body = std::move(body);
                    a.unread = s.i64(2) > 0 ? s.i64(2) : 1;
                    a.avatar = std::string(s.text(11));
                    out.push_back(std::move(a));
                }
            }
            s.reset();
        }
    }
    for (const std::string &jid : readChats) {
        Alert a;
        a.jid = jid;
        a.clear = true;
        out.push_back(std::move(a));
    }
    return out;
}

bool shouldShow(const Alert &a, bool uiForeground, const std::string &activeChat)
{
    return a.clear || !(uiForeground && a.jid == activeChat);
}

} // namespace sup::notify
