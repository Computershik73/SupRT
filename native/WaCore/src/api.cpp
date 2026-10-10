// The exported C API (wa_core.h): argument checks, exception barriers and
// buffer hand-over. Nothing below may let a C++ exception reach the caller.
#include "wa_core.h"

#include <cctype>
#include <cstdlib>
#include <cstring>

#include "client.h"
#include "net_config.h"
#include "qrcodegen.hpp"

namespace wacore {
bool wavToVoice(const std::string& wavPath, const std::string& oggPath, uint32_t& seconds, std::string& waveform);
}

using wacore::Client;
using wacore::JsonIn;

struct wa_client {
  std::unique_ptr<Client> impl;
};

struct wa_stream {
  std::unique_ptr<Client::Stream> impl;
};

namespace {

thread_local std::string tError;

void setError(const std::string& e) { tError = e; }

char* hand(const std::string& s, int* len) {
  char* p = static_cast<char*>(std::malloc(s.size() + 1));
  if (!p) {
    setError("out of memory");
    return nullptr;
  }
  std::memcpy(p, s.data(), s.size());
  p[s.size()] = 0;
  if (len) *len = static_cast<int>(s.size());
  tError.clear();
  return p;
}

// Runs `f`, turning exceptions into wa_last_error.
template <class F>
char* guardStr(int* len, F&& f) {
  if (len) *len = 0;
  try {
    return hand(f(), len);
  } catch (const wa::WaError& e) {
    setError(std::string(e.what()) + " (" + std::to_string(e.statusCode) + ")");
  } catch (const std::exception& e) {
    setError(e.what());
  } catch (...) {
    setError("unknown error");
  }
  return nullptr;
}

template <class F>
int guardInt(F&& f) {
  try {
    f();
    tError.clear();
    return 0;
  } catch (const wa::WaError& e) {
    setError(std::string(e.what()) + " (" + std::to_string(e.statusCode) + ")");
  } catch (const std::exception& e) {
    setError(e.what());
  } catch (...) {
    setError("unknown error");
  }
  return -1;
}

std::string s(const char* p) { return p ? std::string(p) : std::string(); }

}  // namespace

extern "C" {

void WA_CALL wa_free(void* buffer) { std::free(buffer); }

const char* WA_CALL wa_last_error(void) { return tError.c_str(); }

const char* WA_CALL wa_version(void) { return "WaCore 0.1.0 (BaileysCPP)"; }

// ------------------------------------------------------------ networking

// The old form: an HTTP CONNECT proxy, as http://user:password@host:port.
void WA_CALL wa_set_proxy(const char* host, int port, const char* user, const char* password) {
  wacore::net::setProxyUrl(wacore::net::makeProxyUrl("http", s(host), port, s(user), s(password)));
  tError.clear();
}

void WA_CALL wa_set_proxy_url(const char* url) {
  std::string u = s(url);
  while (!u.empty() && std::isspace(static_cast<unsigned char>(u.back()))) u.pop_back();
  while (!u.empty() && std::isspace(static_cast<unsigned char>(u.front()))) u.erase(0, 1);
  try {
    if (!u.empty()) wacore::net::checkProxyUrl(u);
    tError.clear();
  } catch (const std::exception& e) {
    // Kept all the same: connections then fail with this error instead of
    // quietly going around the proxy the user asked for.
    setError(e.what());
  }
  wacore::net::setProxyUrl(std::move(u));
}

void WA_CALL wa_set_tls_backend(int backend) {
  using wacore::net::TlsBackend;
  wacore::net::setTlsBackend(backend == 1   ? TlsBackend::Lovit
                             : backend == 2 ? TlsBackend::MbedTls
                                            : TlsBackend::Auto);
}

char* WA_CALL wa_network_info(int* len) {
  return guardStr(len, [] {
    wacore::Json j;
    j.obj()
        .kvb("lovitTls", wacore::net::lovitTlsAvailable())
        .kv("lastSession", wacore::net::lastTlsSession());
    j.opt("proxy", wacore::net::proxyDisplay()).end();  // scheme://host:port, no credentials
    return j.take();
  });
}

// ---------------------------------------------------------------- client

wa_client* WA_CALL wa_client_create(const char* data_dir, const char* options_json) {
  try {
    if (!data_dir || !*data_dir) throw std::runtime_error("data_dir is required");
    wacore::ClientOptions o;
    JsonIn in(options_json ? options_json : "{}");
    const auto browser = in.strings("browser");
    if (browser.size() == 2) o.browser = {browser[0], browser[1]};
    if (in.has("logLevel")) o.logLevel = in.str("logLevel");
    o.syncFullHistory = in.boolean("syncFullHistory", false);
    o.markOnline = in.boolean("markOnline", true);
    // A client that cannot be made (a new store.db on a full disk, say)
    // leaves nothing behind.
    auto c = std::make_unique<wa_client>();
    c->impl = std::make_unique<Client>(wacore::pathFromUtf8(data_dir), std::move(o));
    tError.clear();
    return c.release();
  } catch (const std::exception& e) {
    setError(e.what());
  } catch (...) {
    setError("unknown error");
  }
  return nullptr;
}

void WA_CALL wa_client_destroy(wa_client* client) {
  try {
    delete client;
  } catch (...) {
  }
}

int WA_CALL wa_client_start(wa_client* c) {
  if (!c) return -1;
  return guardInt([&] { c->impl->start(); });
}

void WA_CALL wa_client_stop(wa_client* c) {
  if (c) guardInt([&] { c->impl->stop(); });
}

void WA_CALL wa_client_reconnect_now(wa_client* c) {
  if (c) guardInt([&] { c->impl->reconnectNow(); });
}

// ---- connection: network and foreground (never block) ----

void WA_CALL wa_client_network_up(wa_client* c) {
  if (c) guardInt([&] { c->impl->networkUp(); });
}

void WA_CALL wa_client_set_foreground(wa_client* c, int foreground, int show_online) {
  if (c) guardInt([&] { c->impl->setForeground(foreground != 0, show_online != 0); });
}

int WA_CALL wa_client_logout(wa_client* c) {
  if (!c) return -1;
  int told = -1;
  if (guardInt([&] { told = c->impl->logout(); }) != 0) return -1;
  if (told < 0) setError("the client stopped during the logout");
  return told;
}

int WA_CALL wa_client_is_registered(wa_client* c) {
  if (!c) return 0;
  try {
    return c->impl->registered() ? 1 : 0;
  } catch (...) {
    return 0;
  }
}

char* WA_CALL wa_request_pairing_code(wa_client* c, const char* phone, int* len) {
  return guardStr(len, [&] { return c->impl->requestPairingCode(s(phone)); });
}

char* WA_CALL wa_next_event(wa_client* c, int timeout_ms, int* len) {
  if (len) *len = 0;
  if (!c) return nullptr;
  auto e = c->impl->events().pop(timeout_ms);
  if (!e) {
    tError.clear();
    return nullptr;
  }
  return hand(*e, len);
}

// --------------------------------------------------------------- queries

char* WA_CALL wa_get_chats(wa_client* c, const char* query_json, int* len) {
  return guardStr(len, [&] {
    JsonIn q(query_json ? query_json : "{}");
    return c->impl->store().chatsJson(q.boolean("archived"), static_cast<int>(q.num("offset")),
                                      static_cast<int>(q.num("limit", 300)), q.str("search"));
  });
}

char* WA_CALL wa_get_chat(wa_client* c, const char* jid, int* len) {
  return guardStr(len, [&] { return c->impl->store().chatJson(s(jid)); });
}

char* WA_CALL wa_get_messages(wa_client* c, const char* query_json, int* len) {
  return guardStr(len, [&] {
    JsonIn q(query_json ? query_json : "{}");
    // ---- store: a window around a message (a search hit), newer pages
    if (q.has("aroundId"))
      return c->impl->store().messagesAroundJson(q.str("chat"), q.str("aroundId"), static_cast<int>(q.num("before", 20)),
                                                 static_cast<int>(q.num("after", 20)));
    if (q.has("afterTs"))
      return c->impl->store().messagesAfterJson(q.str("chat"), q.num("afterTs"), q.str("afterId"),
                                                static_cast<int>(q.num("limit", 40)));
    return c->impl->store().messagesJson(q.str("chat"), q.num("beforeTs"), q.str("beforeId"),
                                         static_cast<int>(q.num("limit", 40)));
  });
}

char* WA_CALL wa_get_message(wa_client* c, const char* chat, const char* id, int* len) {
  return guardStr(len, [&] { return c->impl->store().messageJson(s(chat), s(id)); });
}

char* WA_CALL wa_get_me(wa_client* c, int* len) {
  return guardStr(len, [&] { return c->impl->me(); });
}

char* WA_CALL wa_get_contact(wa_client* c, const char* jid, int* len) {
  return guardStr(len, [&] { return c->impl->contact(s(jid)); });
}

char* WA_CALL wa_get_contacts(wa_client* c, const char* search, int* len) {
  return guardStr(len, [&] { return c->impl->store().contactsJson(s(search)); });
}

char* WA_CALL wa_get_group(wa_client* c, const char* jid, int* len) {
  return guardStr(len, [&] { return c->impl->group(s(jid)); });
}

char* WA_CALL wa_on_whatsapp(wa_client* c, const char* phones_json, int* len) {
  return guardStr(len, [&] {
    std::string wrapped = std::string("{\"p\":") + (phones_json ? phones_json : "[]") + "}";
    JsonIn in(wrapped.c_str());
    return c->impl->onWhatsApp(in.strings("p"));
  });
}

// ------------------------------------------- store: search, chat media, receipts

char* WA_CALL wa_search_messages(wa_client* c, const char* query_json, int* len) {
  return guardStr(len, [&] {
    JsonIn q(query_json ? query_json : "{}");
    return c->impl->store().searchMessagesJson(q.str("query"), q.str("chat"), static_cast<int>(q.num("limit", 50)),
                                               q.num("beforeTs"), q.str("beforeId"));
  });
}

char* WA_CALL wa_get_chat_media(wa_client* c, const char* query_json, int* len) {
  return guardStr(len, [&] {
    JsonIn q(query_json ? query_json : "{}");
    return c->impl->store().chatMediaJson(q.str("chat"), q.str("kind"), q.num("beforeTs"), q.str("beforeId"),
                                          static_cast<int>(q.num("limit", 60)));
  });
}

char* WA_CALL wa_get_receipts(wa_client* c, const char* chat, const char* id, int* len) {
  return guardStr(len, [&] { return c->impl->store().receiptsJson(s(chat), s(id)); });
}

// ---------------------------------------------------------------- actions

char* WA_CALL wa_send_text(wa_client* c, const char* request_json, int* len) {
  return guardStr(len, [&] {
    JsonIn r(request_json);
    return c->impl->sendText(r);
  });
}

char* WA_CALL wa_send_media(wa_client* c, const char* request_json, int* len) {
  return guardStr(len, [&] {
    JsonIn r(request_json);
    return c->impl->sendMedia(r);
  });
}

int WA_CALL wa_send_reaction(wa_client* c, const char* request_json) {
  return guardInt([&] {
    JsonIn r(request_json);
    c->impl->sendReaction(r);
  });
}

int WA_CALL wa_delete_message(wa_client* c, const char* request_json) {
  return guardInt([&] {
    JsonIn r(request_json);
    c->impl->deleteMessage(r);
  });
}

int WA_CALL wa_edit_message(wa_client* c, const char* request_json) {
  return guardInt([&] {
    JsonIn r(request_json);
    c->impl->editMessage(r);
  });
}

int WA_CALL wa_forward_messages(wa_client* c, const char* request_json) {
  return guardInt([&] {
    JsonIn r(request_json);
    c->impl->forwardMessages(r);
  });
}

int WA_CALL wa_mark_read(wa_client* c, const char* chat) {
  return guardInt([&] { c->impl->markRead(s(chat)); });
}

int WA_CALL wa_send_presence(wa_client* c, const char* chat, const char* state) {
  return guardInt([&] { c->impl->sendPresence(s(chat), s(state)); });
}

int WA_CALL wa_subscribe_presence(wa_client* c, const char* jid) {
  return guardInt([&] { c->impl->subscribePresence(s(jid)); });
}

int WA_CALL wa_modify_chat(wa_client* c, const char* request_json) {
  return guardInt([&] {
    JsonIn r(request_json);
    c->impl->modifyChat(r);
  });
}

char* WA_CALL wa_create_group(wa_client* c, const char* request_json, int* len) {
  return guardStr(len, [&] {
    JsonIn r(request_json);
    return c->impl->createGroup(r);
  });
}

int WA_CALL wa_fetch_history(wa_client* c, const char* chat) {
  try {
    const int r = c->impl->fetchHistory(s(chat)) ? 1 : 0;
    tError.clear();
    return r;
  } catch (const std::exception& e) {
    setError(e.what());
  } catch (...) {
    setError("unknown error");
  }
  return -1;
}

// ------------------------------------------------------------------ media

char* WA_CALL wa_download_media(wa_client* c, const char* chat, const char* id, int* len) {
  return guardStr(len, [&] { return c->impl->downloadMedia(s(chat), s(id)); });
}

char* WA_CALL wa_voice_wav(wa_client* c, const char* chat, const char* id, int* len) {
  return guardStr(len, [&] { return c->impl->voiceWav(s(chat), s(id)); });
}

char* WA_CALL wa_voice_encode(const char* wav_path, const char* ogg_path, int* len) {
  return guardStr(len, [&] {
    uint32_t seconds = 0;
    std::string waveform;
    if (!wacore::wavToVoice(s(wav_path), s(ogg_path), seconds, waveform))
      throw std::runtime_error("the recording could not be encoded");
    wacore::Json j;
    j.obj().kv("seconds", static_cast<int64_t>(seconds));
    j.kv("waveform", wa::base64Encode(wa::Bytes(waveform.begin(), waveform.end()))).end();
    return j.take();
  });
}

char* WA_CALL wa_profile_picture(wa_client* c, const char* jid, int full, int* len) {
  return guardStr(len, [&] { return c->impl->profilePicture(s(jid), full != 0); });
}

wa_stream* WA_CALL wa_stream_open(wa_client* c, const char* chat, const char* id) {
  try {
    auto st = new wa_stream;
    st->impl = c->impl->openStream(s(chat), s(id));
    tError.clear();
    return st;
  } catch (const std::exception& e) {
    setError(e.what());
  } catch (...) {
    setError("unknown error");
  }
  return nullptr;
}

char* WA_CALL wa_stream_info(wa_stream* st, int* len) {
  return guardStr(len, [&] {
    wacore::Json j;
    j.obj().kv("size", st->impl->size).kv("mime", st->impl->mime).end();
    return j.take();
  });
}

int WA_CALL wa_stream_read(wa_stream* st, long long offset, unsigned char* buffer, int count) {
  if (!st || !buffer || offset < 0) return -1;
  try {
    const int n = st->impl->client->readStream(*st->impl, static_cast<uint64_t>(offset), buffer, count);
    tError.clear();
    return n;
  } catch (const wa::WaError& e) {
    setError(std::string(e.what()) + " (" + std::to_string(e.statusCode) + ")");
  } catch (const std::exception& e) {
    setError(e.what());
  } catch (...) {
    setError("unknown error");
  }
  return -1;
}

void WA_CALL wa_stream_close(wa_stream* st) { delete st; }

// ---------------------------------------------------------------- actions

char* WA_CALL wa_download_media_ex(wa_client* c, const char* chat, const char* id, int flags, int* len) {
  return guardStr(len, [&] {
    return c->impl->downloadMedia(s(chat), s(id), (flags & WA_DL_NO_REUPLOAD) ? Client::kNoReupload : 0);
  });
}

char* WA_CALL wa_profile_picture_ex(wa_client* c, const char* jid, int flags, int* len) {
  return guardStr(len, [&] {
    const int f = ((flags & WA_PIC_FULL) ? Client::kPicFull : 0) | ((flags & WA_PIC_CACHED) ? Client::kPicCached : 0);
    return c->impl->profilePicture(s(jid), f);
  });
}

char* WA_CALL wa_send_sticker(wa_client* c, const char* request_json, int* len) {
  return guardStr(len, [&] {
    JsonIn r(request_json);
    return c->impl->sendSticker(r);
  });
}

int WA_CALL wa_resend(wa_client* c, const char* chat, const char* id) {
  return guardInt([&] { c->impl->resend(s(chat), s(id)); });
}

int WA_CALL wa_cancel_transfer(wa_client* c, const char* chat, const char* id) {
  bool stopped = false;
  if (guardInt([&] { stopped = c->impl->cancelTransfer(s(chat), s(id)); }) != 0) return -1;
  return stopped ? 1 : 0;
}

char* WA_CALL wa_get_about(wa_client* c, const char* jid, int* len) {
  return guardStr(len, [&] { return c->impl->about(s(jid)); });
}

int WA_CALL wa_update_profile(wa_client* c, const char* request_json) {
  return guardInt([&] {
    JsonIn r(request_json);
    c->impl->updateProfile(r);
  });
}

char* WA_CALL wa_get_stickers(wa_client* c, const char* query_json, int* len) {
  return guardStr(len, [&] {
    JsonIn q(query_json ? query_json : "{}");
    return c->impl->stickers(static_cast<int>(q.num("limit", 60)));
  });
}

// ------------------------------------------------------------------- misc

unsigned char* WA_CALL wa_qr_encode(const char* text, int* size) {
  if (size) *size = 0;
  try {
    const auto qr = qrcodegen::QrCode::encodeText(text ? text : "", qrcodegen::QrCode::Ecc::MEDIUM);
    const int n = qr.getSize();
    auto* out = static_cast<unsigned char*>(std::malloc(static_cast<size_t>(n) * n));
    if (!out) return nullptr;
    for (int y = 0; y < n; y++)
      for (int x = 0; x < n; x++) out[y * n + x] = qr.getModule(x, y) ? 1 : 0;
    if (size) *size = n;
    return out;
  } catch (const std::exception& e) {
    setError(e.what());
    return nullptr;
  }
}

}  // extern "C"
