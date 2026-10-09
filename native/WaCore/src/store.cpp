#include "store.h"

#include <mutex>

#include <sqlite3.h>

#include <map>
#include <stdexcept>
#include <vector>

namespace wacore {

// ------------------------------------------------------------- statements

class Stmt {
 public:
  Stmt(sqlite3* db, const char* sql) : db_(db) {
    if (sqlite3_prepare_v2(db, sql, -1, &st_, nullptr) != SQLITE_OK)
      throw std::runtime_error(std::string("sqlite prepare: ") + sqlite3_errmsg(db) + " in " + sql);
  }
  ~Stmt() { sqlite3_finalize(st_); }
  Stmt(const Stmt&) = delete;
  Stmt& operator=(const Stmt&) = delete;

  Stmt& bind(int i, const std::string& v) {
    sqlite3_bind_text(st_, i, v.data(), static_cast<int>(v.size()), SQLITE_TRANSIENT);
    return *this;
  }
  Stmt& bind(int i, const char* v) {
    sqlite3_bind_text(st_, i, v, -1, SQLITE_TRANSIENT);
    return *this;
  }
  Stmt& bind(int i, int64_t v) {
    sqlite3_bind_int64(st_, i, v);
    return *this;
  }
  Stmt& bind(int i, int v) { return bind(i, static_cast<int64_t>(v)); }
  Stmt& bind(int i, bool v) { return bind(i, static_cast<int64_t>(v ? 1 : 0)); }
  Stmt& bindBlob(int i, const void* data, size_t n) {
    if (n == 0) sqlite3_bind_null(st_, i);
    else sqlite3_bind_blob(st_, i, data, static_cast<int>(n), SQLITE_TRANSIENT);
    return *this;
  }
  Stmt& bindNull(int i) {
    sqlite3_bind_null(st_, i);
    return *this;
  }
  template <class T>
  Stmt& bindOpt(int i, const std::optional<T>& v) {
    if (!v) return bindNull(i);
    return bind(i, *v);
  }

  bool step() {
    const int rc = sqlite3_step(st_);
    if (rc == SQLITE_ROW) return true;
    if (rc == SQLITE_DONE) return false;
    throw std::runtime_error(std::string("sqlite step: ") + sqlite3_errmsg(db_));
  }
  void run() {
    while (step()) {
    }
  }
  void reset() {
    sqlite3_reset(st_);
    sqlite3_clear_bindings(st_);
  }

  std::string text(int c) const {
    const auto* p = reinterpret_cast<const char*>(sqlite3_column_text(st_, c));
    return p ? std::string(p, sqlite3_column_bytes(st_, c)) : std::string();
  }
  int64_t num(int c) const { return sqlite3_column_int64(st_, c); }
  bool isNull(int c) const { return sqlite3_column_type(st_, c) == SQLITE_NULL; }
  wa::Bytes blob(int c) const {
    const auto* p = static_cast<const uint8_t*>(sqlite3_column_blob(st_, c));
    return p ? wa::Bytes(p, p + sqlite3_column_bytes(st_, c)) : wa::Bytes();
  }

 private:
  sqlite3* db_;
  sqlite3_stmt* st_ = nullptr;
};

// ------------------------------------------------------------------ setup

Store::Store(const std::filesystem::path& file) {
  std::filesystem::create_directories(file.parent_path());
  // The Win32 VFS (SQLite 3.53 has no WinRT one) asks GetTempPathW for its
  // temporary files, and an app container has no business writing there:
  // they go next to the store. Process-wide, so set once.
  static std::once_flag tempOnce;
  std::call_once(tempOnce, [&] {
    sqlite3_win32_set_directory8(SQLITE_WIN32_TEMP_DIRECTORY_TYPE, pathToUtf8(file.parent_path()).c_str());
  });
  if (sqlite3_open_v2(pathToUtf8(file).c_str(), &db_,
                      SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, nullptr) != SQLITE_OK) {
    std::string err = db_ ? sqlite3_errmsg(db_) : "out of memory";
    sqlite3_close(db_);
    db_ = nullptr;
    throw std::runtime_error("cannot open the store: " + err);
  }
  try {
    // Rollback journal. (WAL works on WP8.1 with the Win32 VFS - EchoHelper
    // showed a service and an app sharing one WAL database on the device - but
    // one process needs none of it, and TRUNCATE has been tried on phones.)
    exec("PRAGMA journal_mode=TRUNCATE");
    exec("PRAGMA synchronous=NORMAL");
    exec("PRAGMA temp_store=MEMORY");
    exec("PRAGMA cache_size=-2000");  // 2 MB: the phone is short of memory
    migrate();
  } catch (...) {
    sqlite3_close(db_);
    db_ = nullptr;
    throw;
  }
  repairLastMessages();
}

// Stores from before the rule in refreshLast showed a service line as a
// chat's last message where a real one exists: those chats get their last
// real message. Once per store (kv), in one transaction, and best effort: a
// full disk must not keep the store from opening over a preview.
void Store::repairLastMessages() {
  if (kvGet("lastRule") == "1") return;
  try {
    exec("BEGIN");
    std::vector<std::string> stale;
    {
      Stmt q(db_,
             "SELECT jid FROM chats c WHERE c.last_kind = 'system' AND EXISTS "
             "(SELECT 1 FROM messages m WHERE m.chat = c.jid AND m.kind IS NOT 'system')");
      while (q.step()) stale.push_back(q.text(0));
    }
    for (const std::string& jid : stale) refreshLast(jid);
    kvSet("lastRule", "1");
    exec("COMMIT");
  } catch (const std::exception&) {
    sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
  }
}

Store::~Store() {
  if (db_) sqlite3_close(db_);
}

void Store::exec(const char* sql) {
  char* err = nullptr;
  if (sqlite3_exec(db_, sql, nullptr, nullptr, &err) != SQLITE_OK) {
    std::string m = err ? err : "?";
    sqlite3_free(err);
    throw std::runtime_error("sqlite: " + m);
  }
}

void Store::migrate() {
  exec(R"sql(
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
)sql");
}

Store::Batch::Batch(Store& s) : s_(s) {
  s_.mtx_.lock();
  try {
    s_.exec("BEGIN");
  } catch (...) {
    s_.mtx_.unlock();
    throw;
  }
}

Store::Batch::~Batch() {
  // A failed COMMIT (disk full) must not leave the transaction open: every
  // later BEGIN would fail, and the history would stop being stored.
  try {
    s_.exec("COMMIT");
  } catch (...) {
    try {
      s_.exec("ROLLBACK");
    } catch (...) {
    }
  }
  s_.mtx_.unlock();
}

void Store::wipe() {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  exec("DELETE FROM chats; DELETE FROM contacts; DELETE FROM messages; DELETE FROM reactions;"
       "DELETE FROM groups_meta; DELETE FROM kv;");
}

// --------------------------------------------------------------- messages

bool Store::upsertMessage(const MessageRow& r, bool unread) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  bool existed = false;
  {
    Stmt q(db_, "SELECT 1 FROM messages WHERE chat=? AND id=?");
    q.bind(1, r.chat).bind(2, r.id);
    existed = q.step();
  }
  {
    // A message seen again (history after a live copy, our own echo, a
    // resend) keeps what we learned since: status only goes up, the cached
    // media file and the unread mark stay.
    Stmt st(db_, R"sql(
INSERT INTO messages(chat,id,from_me,sender,push_name,ts,kind,text,status,forwarded,edited,starred,view_once,
  quoted_id,quoted_sender,quoted_text,quoted_kind,mime,width,height,seconds,size,file_name,animated,lottie,
  thumb,waveform,extra,mentions,unread,proto)
VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)
ON CONFLICT(chat,id) DO UPDATE SET
  sender=excluded.sender, push_name=COALESCE(NULLIF(excluded.push_name,''),push_name),
  kind=CASE WHEN kind IN ('deleted') THEN kind ELSE excluded.kind END,
  text=CASE WHEN edited=1 OR kind='deleted' THEN text ELSE excluded.text END,
  status=MAX(status, excluded.status), forwarded=excluded.forwarded, starred=excluded.starred,
  quoted_id=excluded.quoted_id, quoted_sender=excluded.quoted_sender, quoted_text=excluded.quoted_text,
  quoted_kind=excluded.quoted_kind, mime=excluded.mime, width=excluded.width, height=excluded.height,
  seconds=excluded.seconds, size=excluded.size, file_name=excluded.file_name, animated=excluded.animated,
  lottie=excluded.lottie, thumb=COALESCE(excluded.thumb, thumb), waveform=COALESCE(excluded.waveform, waveform),
  extra=excluded.extra, mentions=excluded.mentions, proto=excluded.proto
)sql");
    int i = 1;
    st.bind(i++, r.chat).bind(i++, r.id).bind(i++, r.fromMe).bind(i++, r.sender).bind(i++, r.pushName);
    st.bind(i++, r.ts).bind(i++, r.kind).bind(i++, r.text).bind(i++, r.status).bind(i++, r.forwarded);
    st.bind(i++, r.edited).bind(i++, r.starred).bind(i++, r.viewOnce);
    st.bind(i++, r.quotedId).bind(i++, r.quotedSender).bind(i++, r.quotedText).bind(i++, r.quotedKind);
    st.bind(i++, r.mime).bind(i++, static_cast<int64_t>(r.width)).bind(i++, static_cast<int64_t>(r.height));
    st.bind(i++, static_cast<int64_t>(r.seconds)).bind(i++, static_cast<int64_t>(r.size)).bind(i++, r.fileName);
    st.bind(i++, r.animated).bind(i++, r.lottie);
    st.bindBlob(i++, r.thumb.data(), r.thumb.size()).bindBlob(i++, r.waveform.data(), r.waveform.size());
    st.bind(i++, r.extraJson).bind(i++, r.mentionsJson).bind(i++, unread && !existed);
    st.bindBlob(i++, r.proto.data(), r.proto.size());
    st.run();
  }

  {
    Stmt c(db_, "INSERT OR IGNORE INTO chats(jid,is_group) VALUES(?,?)");
    c.bind(1, r.chat).bind(2, r.chat.find("@g.us") != std::string::npos);
    c.run();
  }
  if (unread && !existed) {
    Stmt u(db_, "UPDATE chats SET unread=unread+1 WHERE jid=?");
    u.bind(1, r.chat).run();
  }
  {
    // The chat row follows the message as stored, not the incoming copy: a
    // re-delivered message may be deleted, edited or further along already.
    MessageRow stored = r;
    {
      Stmt q(db_, "SELECT kind, text, status, file_name, seconds FROM messages WHERE chat=? AND id=?");
      q.bind(1, r.chat).bind(2, r.id);
      if (q.step()) {
        stored.kind = q.text(0);
        stored.text = q.text(1);
        stored.status = static_cast<int>(q.num(2));
        stored.fileName = q.text(3);
        stored.seconds = static_cast<uint32_t>(q.num(4));
      }
    }
    // A real message displaces a service line as the chat's last one, and
    // then its own time is the chat's time; a service line never displaces
    // a real one (refreshLast says why).
    Stmt last(db_, R"sql(
UPDATE chats SET
  last_ts=CASE WHEN ?7 <> 'system' AND last_kind = 'system' AND last_id <> ?3 THEN ?2 ELSE MAX(last_ts, ?2) END,
  last_id=?3, last_from_me=?4, last_sender=?5, last_preview=?6, last_kind=?7, last_status=?8
WHERE jid=?1 AND (last_id IS NULL OR last_id = ?3 OR
  (?7 <> 'system' AND last_kind = 'system') OR
  (NOT (?7 = 'system' AND last_kind <> 'system') AND
   NOT EXISTS (SELECT 1 FROM messages m WHERE m.chat=?1 AND m.id=chats.last_id AND
               (m.ts > ?2 OR (m.ts = ?2 AND m.id > ?3)))))
)sql");
    last.bind(1, r.chat).bind(2, r.ts).bind(3, r.id).bind(4, r.fromMe).bind(5, r.sender);
    last.bind(6, previewOf(stored)).bind(7, stored.kind).bind(8, stored.status).run();
  }
  return !existed;
}

// The chat list shows a chat's last real message, as WhatsApp does: a service
// line ("messages are end-to-end encrypted", "security code changed") only
// when there is nothing else. History brings such lines stamped as ours and
// still "pending", which showed as an empty preview with a clock.
void Store::refreshLast(const std::string& chat) {
  // Two queries, each walking messages_by_ts from the newest message: an
  // ORDER BY on kind first would sort the whole chat.
  Stmt q(db_, "SELECT id, ts, from_me, sender, kind, text, status, file_name, seconds FROM messages "
              "WHERE chat=? AND kind IS NOT 'system' ORDER BY ts DESC, id DESC LIMIT 1");
  q.bind(1, chat);
  bool found = q.step();
  Stmt any(db_, "SELECT id, ts, from_me, sender, kind, text, status, file_name, seconds FROM messages "
                "WHERE chat=? ORDER BY ts DESC, id DESC LIMIT 1");
  Stmt* row = &q;
  if (!found) {
    any.bind(1, chat);
    found = any.step();
    row = &any;
  }
  if (!found) {
    Stmt u(db_, "UPDATE chats SET last_id=NULL, last_preview='', last_kind='' WHERE jid=?");
    u.bind(1, chat).run();
    return;
  }
  MessageRow r;
  r.id = row->text(0);
  r.ts = row->num(1);
  r.fromMe = row->num(2) != 0;
  r.sender = row->text(3);
  r.kind = row->text(4);
  r.text = row->text(5);
  r.status = static_cast<int>(row->num(6));
  r.fileName = row->text(7);
  r.seconds = static_cast<uint32_t>(row->num(8));
  Stmt u(db_, "UPDATE chats SET last_ts=?2, last_id=?3, last_from_me=?4, last_sender=?5, last_preview=?6, "
              "last_kind=?7, last_status=?8 WHERE jid=?1");
  u.bind(1, chat).bind(2, r.ts).bind(3, r.id).bind(4, r.fromMe).bind(5, r.sender).bind(6, previewOf(r));
  u.bind(7, r.kind).bind(8, r.status).run();
}

void Store::updateStatus(const std::string& chat, const std::string& id, int status) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt st(db_, "UPDATE messages SET status=MAX(status,?3) WHERE chat=?1 AND id=?2");
  st.bind(1, chat).bind(2, id).bind(3, status).run();
  Stmt c(db_, "UPDATE chats SET last_status=MAX(last_status,?3) WHERE jid=?1 AND last_id=?2");
  c.bind(1, chat).bind(2, id).bind(3, status).run();
}

void Store::markDeleted(const std::string& chat, const std::string& id) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt st(db_, "UPDATE messages SET kind='deleted', text='', thumb=NULL, quoted_id=NULL, extra=NULL "
               "WHERE chat=? AND id=?");
  st.bind(1, chat).bind(2, id).run();
  Stmt c(db_, "UPDATE chats SET last_kind='deleted', last_preview='' WHERE jid=? AND last_id=?");
  c.bind(1, chat).bind(2, id).run();
}

void Store::editMessage(const std::string& chat, const std::string& id, const std::string& kind,
                        const std::string& text) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt st(db_, "UPDATE messages SET text=?3, edited=1, kind=CASE WHEN ?4='' THEN kind ELSE kind END "
               "WHERE chat=?1 AND id=?2 AND kind<>'deleted'");
  st.bind(1, chat).bind(2, id).bind(3, text).bind(4, kind).run();
  Stmt c(db_, "UPDATE chats SET last_preview=?3 WHERE jid=?1 AND last_id=?2 AND last_kind='text'");
  c.bind(1, chat).bind(2, id).bind(3, text).run();
}

void Store::setReaction(const std::string& chat, const std::string& id, const std::string& sender,
                        const std::string& emoji) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  if (emoji.empty()) {
    Stmt st(db_, "DELETE FROM reactions WHERE chat=? AND id=? AND sender=?");
    st.bind(1, chat).bind(2, id).bind(3, sender).run();
  } else {
    Stmt st(db_, "INSERT OR REPLACE INTO reactions(chat,id,sender,emoji) VALUES(?,?,?,?)");
    st.bind(1, chat).bind(2, id).bind(3, sender).bind(4, emoji).run();
  }
}

void Store::deleteMessage(const std::string& chat, const std::string& id) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt st(db_, "DELETE FROM messages WHERE chat=? AND id=?");
  st.bind(1, chat).bind(2, id).run();
  Stmt r(db_, "DELETE FROM reactions WHERE chat=? AND id=?");
  r.bind(1, chat).bind(2, id).run();
  refreshLast(chat);
}

void Store::clearChat(const std::string& chat) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt st(db_, "DELETE FROM messages WHERE chat=?");
  st.bind(1, chat).run();
  Stmt r(db_, "DELETE FROM reactions WHERE chat=?");
  r.bind(1, chat).run();
  refreshLast(chat);
}

void Store::setMediaPath(const std::string& chat, const std::string& id, const std::string& path) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt st(db_, "UPDATE messages SET media_path=? WHERE chat=? AND id=?");
  st.bind(1, path).bind(2, chat).bind(3, id).run();
}

std::string Store::mediaPath(const std::string& chat, const std::string& id) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt q(db_, "SELECT media_path FROM messages WHERE chat=? AND id=?");
  q.bind(1, chat).bind(2, id);
  return q.step() ? q.text(0) : std::string();
}

std::optional<std::string> Store::messageProto(const std::string& chat, const std::string& id) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt q(db_, "SELECT proto FROM messages WHERE chat=? AND id=?");
  q.bind(1, chat).bind(2, id);
  if (!q.step() || q.isNull(0)) return std::nullopt;
  wa::Bytes b = q.blob(0);
  return std::string(b.begin(), b.end());
}

std::optional<std::string> Store::messageProtoById(const std::string& id) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt q(db_, "SELECT proto FROM messages WHERE id=? LIMIT 1");
  q.bind(1, id);
  if (!q.step() || q.isNull(0)) return std::nullopt;
  wa::Bytes b = q.blob(0);
  return std::string(b.begin(), b.end());
}

std::optional<std::pair<std::string, int64_t>> Store::oldestProto(const std::string& chat) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt q(db_, "SELECT proto, ts FROM messages WHERE chat=? AND proto IS NOT NULL ORDER BY ts, id LIMIT 1");
  q.bind(1, chat);
  if (!q.step()) return std::nullopt;
  wa::Bytes b = q.blob(0);
  return std::make_pair(std::string(b.begin(), b.end()), q.num(1));
}

std::optional<MessageRef> Store::lastMessage(const std::string& chat) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt q(db_, "SELECT id, sender, from_me, ts FROM messages WHERE chat=? ORDER BY ts DESC, id DESC LIMIT 1");
  q.bind(1, chat);
  if (!q.step()) return std::nullopt;
  return MessageRef{q.text(0), q.text(1), q.num(2) != 0, q.num(3)};
}

// ------------------------------------------------------------------ chats

void Store::upsertChat(const ChatPatch& p) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  {
    Stmt c(db_, "INSERT OR IGNORE INTO chats(jid,is_group) VALUES(?,?)");
    c.bind(1, p.jid).bind(2, p.jid.find("@g.us") != std::string::npos).run();
  }
  Stmt st(db_, R"sql(
UPDATE chats SET
  name=COALESCE(?2, name), unread=COALESCE(?3, unread), archived=COALESCE(?4, archived),
  pinned=COALESCE(?5, pinned), muted_until=COALESCE(?6, muted_until), ephemeral=COALESCE(?7, ephemeral),
  last_ts=CASE WHEN last_id IS NULL THEN MAX(last_ts, COALESCE(?8, 0)) ELSE last_ts END,
  read_only=COALESCE(?9, read_only)
WHERE jid=?1
)sql");
  st.bind(1, p.jid).bindOpt(2, p.name).bindOpt(3, p.unread).bindOpt(4, p.archived).bindOpt(5, p.pinned);
  st.bindOpt(6, p.mutedUntil).bindOpt(7, p.ephemeral).bindOpt(8, p.ts).bindOpt(9, p.readOnly).run();
  if (p.unread && *p.unread == 0) {
    Stmt m(db_, "UPDATE messages SET unread=0 WHERE chat=? AND unread=1");
    m.bind(1, p.jid).run();
  }
  if (p.markedUnread) {
    Stmt m(db_, "UPDATE chats SET unread=MAX(unread, 1) WHERE jid=?");
    m.bind(1, p.jid).run();
  }
}

void Store::deleteChat(const std::string& jid) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  for (const char* sql : {"DELETE FROM chats WHERE jid=?", "DELETE FROM messages WHERE chat=?",
                          "DELETE FROM reactions WHERE chat=?"}) {
    Stmt st(db_, sql);
    st.bind(1, jid).run();
  }
}

bool Store::chatExists(const std::string& jid) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt q(db_, "SELECT 1 FROM chats WHERE jid=?");
  q.bind(1, jid);
  return q.step();
}

std::vector<MessageRef> Store::takeUnread(const std::string& chat, int limit) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  std::vector<MessageRef> out;
  {
    Stmt q(db_, "SELECT id, sender, ts FROM messages WHERE chat=? AND unread=1 AND from_me=0 "
                "ORDER BY ts DESC LIMIT ?");
    q.bind(1, chat).bind(2, limit);
    while (q.step()) out.push_back(MessageRef{q.text(0), q.text(1), false, q.num(2)});
  }
  Stmt m(db_, "UPDATE messages SET unread=0 WHERE chat=? AND unread=1");
  m.bind(1, chat).run();
  Stmt c(db_, "UPDATE chats SET unread=0 WHERE jid=?");
  c.bind(1, chat).run();
  return out;
}

int Store::unreadCount(const std::string& chat) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt q(db_, "SELECT unread FROM chats WHERE jid=?");
  q.bind(1, chat);
  return q.step() ? static_cast<int>(q.num(0)) : 0;
}

// --------------------------------------------------------------- contacts

void Store::upsertContact(const ContactPatch& p) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  {
    Stmt c(db_, "INSERT OR IGNORE INTO contacts(jid) VALUES(?)");
    c.bind(1, p.jid).run();
  }
  Stmt st(db_, R"sql(
UPDATE contacts SET lid=COALESCE(?2,lid), phone=COALESCE(?3,phone), name=COALESCE(?4,name),
  notify=COALESCE(?5,notify), verified=COALESCE(?6,verified), status=COALESCE(?7,status) WHERE jid=?1
)sql");
  st.bind(1, p.jid).bindOpt(2, p.lid).bindOpt(3, p.phone).bindOpt(4, p.name).bindOpt(5, p.notify);
  st.bindOpt(6, p.verified).bindOpt(7, p.status).run();
}

static std::string phoneOf(const std::string& jid) {
  const size_t at = jid.find('@');
  const std::string user = jid.substr(0, at);
  if (jid.find("@s.whatsapp.net") == std::string::npos) return user;
  return "+" + user.substr(0, user.find(':'));
}

std::string Store::displayName(const std::string& jid) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt q(db_, R"sql(
SELECT COALESCE(NULLIF(c.name,''), NULLIF(ct.name,''), NULLIF(ct.notify,''), NULLIF(ct.verified,''))
FROM (SELECT ?1 AS jid) k LEFT JOIN chats c ON c.jid=k.jid LEFT JOIN contacts ct ON ct.jid=k.jid
)sql");
  q.bind(1, jid);
  if (q.step() && !q.isNull(0)) return q.text(0);
  return phoneOf(jid);
}

// ----------------------------------------------------------------- groups

void Store::setGroup(const std::string& jid, const std::string& subject, const std::string& json) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt st(db_, "INSERT OR REPLACE INTO groups_meta(jid,subject,json,fetched) VALUES(?,?,?,?)");
  st.bind(1, jid).bind(2, subject).bind(3, json).bind(4, nowSeconds()).run();
  if (!subject.empty()) {
    ChatPatch p;
    p.jid = jid;
    p.name = subject;
    upsertChat(p);
  }
}

std::optional<std::pair<std::string, int64_t>> Store::groupJson(const std::string& jid) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt q(db_, "SELECT json, fetched FROM groups_meta WHERE jid=?");
  q.bind(1, jid);
  if (!q.step()) return std::nullopt;
  return std::make_pair(q.text(0), q.num(1));
}

// --------------------------------------------------------------------- kv

std::string Store::kvGet(const std::string& key) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt q(db_, "SELECT v FROM kv WHERE k=?");
  q.bind(1, key);
  return q.step() ? q.text(0) : std::string();
}

void Store::kvSet(const std::string& key, const std::string& value) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt st(db_, "INSERT OR REPLACE INTO kv(k,v) VALUES(?,?)");
  st.bind(1, key).bind(2, value).run();
}

// ------------------------------------------------------------------- JSON

static const char* kChatSelect = R"sql(
SELECT c.jid,
  COALESCE(NULLIF(c.name,''), NULLIF(ct.name,''), NULLIF(ct.notify,''), NULLIF(ct.verified,'')) AS title,
  c.is_group, c.unread, c.last_ts, c.last_id, c.last_from_me, c.last_sender, c.last_preview, c.last_kind,
  c.last_status, c.archived, c.pinned, c.muted_until, c.ephemeral, c.read_only,
  (SELECT COALESCE(NULLIF(s.name,''), NULLIF(s.notify,'')) FROM contacts s WHERE s.jid=c.last_sender)
FROM chats c LEFT JOIN contacts ct ON ct.jid = c.jid
)sql";

void Store::writeChat(Stmt& q, Json& j) {
  const std::string jid = q.text(0);
  j.obj().kv("jid", jid);
  j.kv("title", q.isNull(1) ? phoneOf(jid) : q.text(1));
  j.kvb("group", q.num(2) != 0).kv("unread", q.num(3)).kv("ts", q.num(4));
  j.opt("lastId", q.text(5)).kvb("lastFromMe", q.num(6) != 0);
  const std::string sender = q.text(7);
  if (!sender.empty()) j.kv("lastSender", q.isNull(16) ? phoneOf(sender) : q.text(16));
  j.kv("preview", q.text(8)).opt("lastKind", q.text(9)).kv("lastStatus", q.num(10));
  j.kvb("archived", q.num(11) != 0).kvb("pinned", q.num(12) != 0).opt("mutedUntil", q.num(13));
  j.opt("ephemeral", q.num(14)).optb("readOnly", q.num(15) != 0);
  j.end();
}

std::string Store::chatsJson(bool archived, int offset, int limit, const std::string& search) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  std::string sql = std::string(kChatSelect) + " WHERE c.archived=?1 AND (c.last_ts > 0 OR c.is_group=1)";
  if (!search.empty()) sql += " AND (title LIKE ?4 OR c.jid LIKE ?4)";
  sql += " ORDER BY c.pinned DESC, c.last_ts DESC LIMIT ?2 OFFSET ?3";
  Stmt q(db_, sql.c_str());
  q.bind(1, archived).bind(2, limit > 0 ? limit : 500).bind(3, offset);
  if (!search.empty()) q.bind(4, "%" + search + "%");
  Json j;
  j.arr();
  while (q.step()) writeChat(q, j);
  j.end();
  return j.take();
}

std::string Store::chatJson(const std::string& jid) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt q(db_, (std::string(kChatSelect) + " WHERE c.jid=?").c_str());
  q.bind(1, jid);
  Json j;
  if (q.step()) writeChat(q, j);
  else j.obj().kv("jid", jid).kv("title", displayName(jid)).kvb("group", jid.find("@g.us") != std::string::npos).end();
  return j.take();
}

static const char* kMessageSelect = R"sql(
SELECT m.chat, m.id, m.from_me, m.sender, m.push_name, m.ts, m.kind, m.text, m.status, m.forwarded, m.edited,
  m.starred, m.view_once, m.quoted_id, m.quoted_sender, m.quoted_text, m.quoted_kind, m.mime, m.width,
  m.height, m.seconds, m.size, m.file_name, m.animated, m.lottie, m.thumb, m.waveform, m.extra, m.mentions,
  m.media_path,
  (SELECT COALESCE(NULLIF(s.name,''), NULLIF(s.notify,''), NULLIF(s.verified,'')) FROM contacts s WHERE s.jid=m.sender),
  (SELECT COALESCE(NULLIF(q.name,''), NULLIF(q.notify,'')) FROM contacts q WHERE q.jid=m.quoted_sender)
FROM messages m
)sql";

void Store::writeMessage(Stmt& q, Json& j) {
  const std::string chat = q.text(0), id = q.text(1);
  j.obj().kv("chat", chat).kv("id", id).kvb("fromMe", q.num(2) != 0);
  const std::string sender = q.text(3);
  if (!sender.empty()) {
    j.kv("sender", sender);
    std::string name = q.text(30);
    if (name.empty()) name = q.text(4);  // push name
    if (name.empty()) name = phoneOf(sender);
    j.kv("senderName", name);
  }
  j.kv("ts", q.num(5)).kv("kind", q.text(6)).opt("text", q.text(7)).kv("status", q.num(8));
  j.optb("forwarded", q.num(9) != 0).optb("edited", q.num(10) != 0).optb("starred", q.num(11) != 0);
  j.optb("viewOnce", q.num(12) != 0);
  const std::string quotedId = q.text(13);
  if (!quotedId.empty()) {
    const std::string qs = q.text(14);
    j.key("quoted").obj().kv("id", quotedId).opt("sender", qs);
    if (!qs.empty()) j.kv("senderName", q.isNull(31) ? phoneOf(qs) : q.text(31));
    j.opt("text", q.text(15)).opt("kind", q.text(16)).end();
  }
  const std::string mime = q.text(17);
  const wa::Bytes thumb = q.blob(25);
  if (!mime.empty() || !thumb.empty() || q.num(20) != 0) {
    j.key("media").obj().opt("mime", mime).opt("width", q.num(18)).opt("height", q.num(19));
    j.opt("seconds", q.num(20)).opt("size", q.num(21)).opt("fileName", q.text(22));
    j.optb("animated", q.num(23) != 0).optb("lottie", q.num(24) != 0);
    if (!thumb.empty()) j.kv("thumb", wa::base64Encode(thumb));
    const wa::Bytes wave = q.blob(26);
    if (!wave.empty()) j.kv("waveform", wa::base64Encode(wave));
    // A path with a ".." part was written by an older core from a hostile
    // mimetype: never hand it out, so the app asks again and downloadMedia
    // stores the file under a checked name.
    const std::string path = q.text(29);
    if (!path.empty() && !hasParentRef(pathFromUtf8(path))) j.kv("path", path);
    j.end();
  }
  const std::string extra = q.text(27);
  if (!extra.empty()) j.key("extra").raw(extra);
  const std::string mentions = q.text(28);
  if (!mentions.empty()) j.key("mentions").raw(mentions);

  // reactions: emoji -> count, and ours
  Stmt r(db_, "SELECT emoji, COUNT(*), MAX(sender='') FROM reactions WHERE chat=? AND id=? GROUP BY emoji "
              "ORDER BY COUNT(*) DESC");
  r.bind(1, chat).bind(2, id);
  bool any = false;
  while (r.step()) {
    if (!any) {
      j.key("reactions").arr();
      any = true;
    }
    j.obj().kv("emoji", r.text(0)).kv("count", r.num(1)).optb("mine", r.num(2) != 0).end();
  }
  if (any) j.end();
  j.end();
}

std::string Store::messagesJson(const std::string& chat, int64_t beforeTs, const std::string& beforeId, int limit) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  std::string sql = std::string(kMessageSelect) + " WHERE m.chat=?1";
  if (beforeTs > 0) sql += " AND (m.ts < ?2 OR (m.ts = ?2 AND m.id < ?3))";
  sql += " ORDER BY m.ts DESC, m.id DESC LIMIT ?4";
  Stmt q(db_, sql.c_str());
  q.bind(1, chat).bind(4, limit > 0 ? limit : 40);
  if (beforeTs > 0) q.bind(2, beforeTs).bind(3, beforeId);
  Json j;
  j.arr();
  while (q.step()) writeMessage(q, j);
  j.end();
  return j.take();
}

std::string Store::messageJson(const std::string& chat, const std::string& id) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt q(db_, (std::string(kMessageSelect) + " WHERE m.chat=? AND m.id=?").c_str());
  q.bind(1, chat).bind(2, id);
  Json j;
  if (q.step()) writeMessage(q, j);
  else j.null();
  return j.take();
}

std::string Store::contactsJson(const std::string& search) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  std::string sql =
      "SELECT jid, name, notify, verified, status FROM contacts WHERE jid LIKE '%@s.whatsapp.net'"
      " AND (COALESCE(name,'') <> '' OR COALESCE(notify,'') <> '' OR COALESCE(verified,'') <> '')";
  if (!search.empty()) sql += " AND (name LIKE ?1 OR notify LIKE ?1 OR verified LIKE ?1 OR jid LIKE ?1)";
  sql += " ORDER BY COALESCE(name,'') = '', COALESCE(NULLIF(name,''), NULLIF(verified,''), notify) COLLATE NOCASE";
  Stmt q(db_, sql.c_str());
  if (!search.empty()) q.bind(1, "%" + search + "%");
  Json j;
  j.arr();
  while (q.step()) {
    const std::string jid = q.text(0);
    j.obj().kv("jid", jid).kv("title", displayName(jid)).kv("phoneNumber", phoneOf(jid));
    j.opt("name", q.text(1)).opt("notify", q.text(2)).opt("verifiedName", q.text(3)).opt("status", q.text(4));
    j.end();
  }
  j.end();
  return j.take();
}

std::string Store::contactJson(const std::string& jid) {
  std::lock_guard<std::recursive_mutex> lk(mtx_);
  Stmt q(db_, "SELECT lid, phone, name, notify, verified, status FROM contacts WHERE jid=?");
  q.bind(1, jid);
  Json j;
  j.obj().kv("jid", jid).kv("title", displayName(jid));
  if (q.step()) {
    j.opt("lid", q.text(0)).opt("phone", q.text(1)).opt("name", q.text(2)).opt("notify", q.text(3));
    j.opt("verifiedName", q.text(4)).opt("status", q.text(5));
  }
  if (jid.find("@s.whatsapp.net") != std::string::npos) j.kv("phoneNumber", phoneOf(jid));
  j.end();
  return j.take();
}

}  // namespace wacore
