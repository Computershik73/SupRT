// Поддельное ядро WaCore.dll для тестов на столе (см. fakecore.h).
//
// Обычный C++11 без Qt: DLL не должна тянуть второй экземпляр QtCore и
// собирается теми же компиляторами, что и тесты (в том числе VS2013).

#define WACORE_BUILD

#include "wa_core.h"
#include "fakecore.h"

#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct wa_client {
    int unused;
};

struct wa_stream {
    int unused;
};

namespace {

struct Rule {
    std::string fn;
    std::string match;
    std::string answer;
    std::string error;
    bool fails;
    int value;
};

struct Call {
    std::string fn;
    std::string args;
};

// Состояние - на уровне модуля и под одной блокировкой; строится при
// загрузке DLL, до первого потока.
std::mutex g_mutex;
std::condition_variable g_changed;
std::vector<Rule> g_rules;
std::vector<Call> g_calls;
std::deque<std::string> g_events;
std::map<std::string, int> g_holds;
std::map<std::string, int> g_waiting;
std::map<std::thread::id, std::string> g_errors;
bool g_holdEvents = false;
int g_registered = 0;
bool g_createFails = false;
std::string g_createError;

const int kMaxEventWaitMs = 50;
const int kMaxHoldMs = 10000;

char *copyBuffer(const std::string &text, int *len)
{
    char *buffer = static_cast<char *>(std::malloc(text.size() + 1));
    std::memcpy(buffer, text.c_str(), text.size() + 1);
    if (len)
        *len = int(text.size());
    return buffer;
}

// Под блокировкой.
void setErrorLocked(const std::string &error)
{
    g_errors[std::this_thread::get_id()] = error;
}

void setError(const std::string &error)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    setErrorLocked(error);
}

std::string str(const char *s)
{
    return s ? std::string(s) : std::string("<null>");
}

std::string num(long long v)
{
    return std::to_string(v);
}

// Записать вызов, переждать задержку и найти правило. true - правило есть.
bool enter(const char *fn, const std::string &args, Rule *found)
{
    std::unique_lock<std::mutex> lock(g_mutex);
    Call call;
    call.fn = fn;
    call.args = args;
    g_calls.push_back(call);

    std::map<std::string, int>::iterator hold = g_holds.find(fn);
    if (hold != g_holds.end() && hold->second) {
        ++g_waiting[fn];
        g_changed.notify_all();
        const std::string name(fn);
        g_changed.wait_for(lock, std::chrono::milliseconds(kMaxHoldMs), [name]() {
            std::map<std::string, int>::iterator h = g_holds.find(name);
            return h == g_holds.end() || !h->second;
        });
        --g_waiting[fn];
    }

    for (size_t i = g_rules.size(); i > 0; --i) {
        const Rule &rule = g_rules[i - 1];
        if (rule.fn == fn && (rule.match.empty() || args.find(rule.match) != std::string::npos)) {
            *found = rule;
            return true;
        }
    }
    return false;
}

// Функция, отдающая буфер. fallback - ответ без правила; failure - ошибка
// без правила (тогда fallback не используется).
char *buffer(const char *fn, const std::string &args, int *len, const char *fallback, const char *failure)
{
    if (len)
        *len = 0;
    Rule rule;
    if (enter(fn, args, &rule)) {
        if (rule.fails) {
            setError(rule.error);
            return nullptr;
        }
        setError(std::string());
        return copyBuffer(rule.answer, len);
    }
    if (failure) {
        setError(failure);
        return nullptr;
    }
    setError(std::string());
    return copyBuffer(fallback ? fallback : "", len);
}

int integer(const char *fn, const std::string &args, int fallback)
{
    Rule rule;
    if (enter(fn, args, &rule)) {
        if (rule.fails) {
            setError(rule.error);
            return -1;
        }
        setError(std::string());
        return rule.value;
    }
    setError(std::string());
    return fallback;
}

void record(const char *fn, const std::string &args)
{
    Rule ignored;
    enter(fn, args, &ignored);
}

std::string join(const std::string &a, const std::string &b)
{
    return a + "\t" + b;
}

void addRule(const char *fn, const char *match, const std::string &answer, const std::string &error,
             bool fails, int value)
{
    Rule rule;
    rule.fn = str(fn);
    rule.match = match ? match : "";
    rule.answer = answer;
    rule.error = error;
    rule.fails = fails;
    rule.value = value;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_rules.push_back(rule);
}

} // namespace

// ----- управление -----

extern "C" {

FAKE_API unsigned char fake_stream_byte(long long at)
{
    return static_cast<unsigned char>((at * 31 + at / 251) % 251);
}

FAKE_API void fake_reset(void)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_rules.clear();
    g_calls.clear();
    g_events.clear();
    g_holds.clear();
    g_holdEvents = false;
    g_registered = 0;
    g_createFails = false;
    g_createError.clear();
    g_changed.notify_all();
}

FAKE_API void fake_set_registered(int registered)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_registered = registered;
}

FAKE_API void fake_set_create_error(const char *error)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_createFails = error != nullptr;
    g_createError = error ? error : "";
}

FAKE_API void fake_answer(const char *fn, const char *match, const char *answer)
{
    addRule(fn, match, answer ? answer : "", std::string(), false, 0);
}

FAKE_API void fake_answer_int(const char *fn, const char *match, int value)
{
    addRule(fn, match, std::string(), std::string(), false, value);
}

FAKE_API void fake_fail(const char *fn, const char *match, const char *error)
{
    addRule(fn, match, std::string(), error ? error : "", true, -1);
}

FAKE_API void fake_push_event(const char *json)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_events.push_back(json ? json : "");
    g_changed.notify_all();
}

FAKE_API void fake_hold_events(int hold)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_holdEvents = hold != 0;
    g_changed.notify_all();
}

FAKE_API int fake_pending_events(void)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    return int(g_events.size());
}

FAKE_API void fake_hold(const char *fn, int hold)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_holds[str(fn)] = hold;
    g_changed.notify_all();
}

FAKE_API int fake_held_calls(const char *fn)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    std::map<std::string, int>::const_iterator it = g_waiting.find(str(fn));
    return it == g_waiting.end() ? 0 : it->second;
}

FAKE_API int fake_call_count(const char *fn)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!fn)
        return int(g_calls.size());
    int n = 0;
    for (size_t i = 0; i < g_calls.size(); ++i) {
        if (g_calls[i].fn == fn)
            ++n;
    }
    return n;
}

FAKE_API char *fake_calls(const char *fn, int *len)
{
    std::string text;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (size_t i = 0; i < g_calls.size(); ++i) {
            if (fn && g_calls[i].fn != fn)
                continue;
            text += fn ? g_calls[i].args : join(g_calls[i].fn, g_calls[i].args);
            text += "\n";
        }
    }
    return copyBuffer(text, len);
}

FAKE_API void fake_clear_calls(void)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_calls.clear();
}

// ----- память, версия, сеть -----

WA_API void WA_CALL wa_free(void *buffer)
{
    std::free(buffer);
}

WA_API const char *WA_CALL wa_last_error(void)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    // Строка узла map не переезжает, пока поток не задаст новую ошибку.
    return g_errors[std::this_thread::get_id()].c_str();
}

WA_API const char *WA_CALL wa_version(void)
{
    return "WaCore 0.0.0 (fake)";
}

WA_API void WA_CALL wa_set_proxy_url(const char *url)
{
    record("wa_set_proxy_url", str(url));
}

WA_API void WA_CALL wa_set_proxy(const char *host, int port, const char *user, const char *password)
{
    record("wa_set_proxy", join(join(str(host), num(port)), join(str(user), str(password))));
}

WA_API void WA_CALL wa_set_tls_backend(int backend)
{
    record("wa_set_tls_backend", num(backend));
}

WA_API char *WA_CALL wa_network_info(int *len)
{
    return buffer("wa_network_info", std::string(), len, "{}", nullptr);
}

// ----- клиент -----

WA_API wa_client *WA_CALL wa_client_create(const char *data_dir, const char *options_json)
{
    record("wa_client_create", join(str(data_dir), str(options_json)));
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_createFails) {
        setErrorLocked(g_createError);
        return nullptr;
    }
    setErrorLocked(std::string());
    wa_client *client = new wa_client;
    client->unused = 0;
    return client;
}

WA_API void WA_CALL wa_client_destroy(wa_client *client)
{
    record("wa_client_destroy", std::string());
    delete client;
}

WA_API int WA_CALL wa_client_start(wa_client *)
{
    return integer("wa_client_start", std::string(), 0);
}

WA_API void WA_CALL wa_client_stop(wa_client *)
{
    record("wa_client_stop", std::string());
}

WA_API void WA_CALL wa_client_reconnect_now(wa_client *)
{
    record("wa_client_reconnect_now", std::string());
}

WA_API void WA_CALL wa_client_network_up(wa_client *)
{
    record("wa_client_network_up", std::string());
}

WA_API void WA_CALL wa_client_set_foreground(wa_client *, int foreground, int show_online)
{
    record("wa_client_set_foreground", join(num(foreground), num(show_online)));
}

WA_API int WA_CALL wa_client_logout(wa_client *)
{
    return integer("wa_client_logout", std::string(), 0);
}

WA_API int WA_CALL wa_client_is_registered(wa_client *)
{
    int registered = 0;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        registered = g_registered;
    }
    return integer("wa_client_is_registered", std::string(), registered);
}

WA_API char *WA_CALL wa_request_pairing_code(wa_client *, const char *phone, int *len)
{
    return buffer("wa_request_pairing_code", str(phone), len, nullptr, "fake: no pairing code");
}

WA_API char *WA_CALL wa_next_event(wa_client *, int timeout_ms, int *len)
{
    if (len)
        *len = 0;
    std::unique_lock<std::mutex> lock(g_mutex);
    const int wait = timeout_ms < kMaxEventWaitMs ? timeout_ms : kMaxEventWaitMs;
    if (wait > 0) {
        g_changed.wait_for(lock, std::chrono::milliseconds(wait), []() {
            return !g_holdEvents && !g_events.empty();
        });
    }
    if (g_holdEvents || g_events.empty()) {
        setErrorLocked(std::string());
        return nullptr;
    }
    const std::string event = g_events.front();
    g_events.pop_front();
    setErrorLocked(std::string());
    return copyBuffer(event, len);
}

// ----- запросы -----

WA_API char *WA_CALL wa_get_chats(wa_client *, const char *query_json, int *len)
{
    return buffer("wa_get_chats", str(query_json), len, "[]", nullptr);
}

WA_API char *WA_CALL wa_get_chat(wa_client *, const char *jid, int *len)
{
    return buffer("wa_get_chat", str(jid), len, nullptr, "fake: no chat");
}

WA_API char *WA_CALL wa_get_messages(wa_client *, const char *query_json, int *len)
{
    return buffer("wa_get_messages", str(query_json), len, "[]", nullptr);
}

WA_API char *WA_CALL wa_get_message(wa_client *, const char *chat, const char *id, int *len)
{
    return buffer("wa_get_message", join(str(chat), str(id)), len, nullptr, "fake: no message");
}

WA_API char *WA_CALL wa_get_me(wa_client *, int *len)
{
    return buffer("wa_get_me", std::string(), len, "{}", nullptr);
}

WA_API char *WA_CALL wa_get_contact(wa_client *, const char *jid, int *len)
{
    return buffer("wa_get_contact", str(jid), len, "{}", nullptr);
}

WA_API char *WA_CALL wa_get_group(wa_client *, const char *jid, int *len)
{
    return buffer("wa_get_group", str(jid), len, nullptr, "fake: no group");
}

WA_API char *WA_CALL wa_get_contacts(wa_client *, const char *search, int *len)
{
    return buffer("wa_get_contacts", str(search), len, "[]", nullptr);
}

WA_API char *WA_CALL wa_on_whatsapp(wa_client *, const char *phones_json, int *len)
{
    return buffer("wa_on_whatsapp", str(phones_json), len, "[]", nullptr);
}

// ----- действия -----

WA_API char *WA_CALL wa_send_text(wa_client *, const char *request_json, int *len)
{
    return buffer("wa_send_text", str(request_json), len, "{}", nullptr);
}

WA_API char *WA_CALL wa_send_media(wa_client *, const char *request_json, int *len)
{
    return buffer("wa_send_media", str(request_json), len, "{}", nullptr);
}

WA_API int WA_CALL wa_send_reaction(wa_client *, const char *request_json)
{
    return integer("wa_send_reaction", str(request_json), 0);
}

WA_API int WA_CALL wa_delete_message(wa_client *, const char *request_json)
{
    return integer("wa_delete_message", str(request_json), 0);
}

WA_API int WA_CALL wa_edit_message(wa_client *, const char *request_json)
{
    return integer("wa_edit_message", str(request_json), 0);
}

WA_API int WA_CALL wa_forward_messages(wa_client *, const char *request_json)
{
    return integer("wa_forward_messages", str(request_json), 0);
}

WA_API int WA_CALL wa_mark_read(wa_client *, const char *chat)
{
    return integer("wa_mark_read", str(chat), 0);
}

WA_API int WA_CALL wa_send_presence(wa_client *, const char *chat, const char *state)
{
    return integer("wa_send_presence", join(str(chat), str(state)), 0);
}

WA_API int WA_CALL wa_subscribe_presence(wa_client *, const char *jid)
{
    return integer("wa_subscribe_presence", str(jid), 0);
}

WA_API int WA_CALL wa_modify_chat(wa_client *, const char *request_json)
{
    return integer("wa_modify_chat", str(request_json), 0);
}

WA_API char *WA_CALL wa_create_group(wa_client *, const char *request_json, int *len)
{
    return buffer("wa_create_group", str(request_json), len, nullptr, "fake: no group");
}

WA_API int WA_CALL wa_fetch_history(wa_client *, const char *chat)
{
    return integer("wa_fetch_history", str(chat), 0);
}

// ----- вложения -----

WA_API char *WA_CALL wa_download_media(wa_client *, const char *chat, const char *id, int *len)
{
    return buffer("wa_download_media", join(str(chat), str(id)), len, nullptr, "fake: no media");
}

WA_API char *WA_CALL wa_voice_wav(wa_client *, const char *chat, const char *id, int *len)
{
    return buffer("wa_voice_wav", join(str(chat), str(id)), len, nullptr, "fake: no media");
}

WA_API char *WA_CALL wa_voice_encode(const char *wav_path, const char *ogg_path, int *len)
{
    return buffer("wa_voice_encode", join(str(wav_path), str(ogg_path)), len, nullptr, "fake: no encoder");
}

WA_API char *WA_CALL wa_profile_picture(wa_client *, const char *jid, int full, int *len)
{
    // Без правила - «аватарки нет»: пустой буфер, не ошибка (как у ядра).
    return buffer("wa_profile_picture", join(str(jid), num(full)), len, "", nullptr);
}

WA_API wa_stream *WA_CALL wa_stream_open(wa_client *, const char *chat, const char *id)
{
    Rule rule;
    if (enter("wa_stream_open", join(str(chat), str(id)), &rule) && rule.fails) {
        setError(rule.error);
        return nullptr;
    }
    setError(std::string());
    wa_stream *stream = new wa_stream;
    stream->unused = 0;
    return stream;
}

WA_API char *WA_CALL wa_stream_info(wa_stream *, int *len)
{
    return buffer("wa_stream_info", std::string(), len, "{}", nullptr);
}

// Ответ правила - сколько байт «прочитано» (не больше count), сами байты -
// узор fake_stream_byte(offset + i): тест узнаёт по нему каждое место файла.
WA_API int WA_CALL wa_stream_read(wa_stream *, long long offset, unsigned char *buffer, int count)
{
    const int got = integer("wa_stream_read", join(num(offset), num(count)), 0);
    if (got <= 0 || !buffer)
        return got;
    const int n = got < count ? got : count;
    for (int i = 0; i < n; ++i)
        buffer[i] = fake_stream_byte(offset + i);
    return n;
}

WA_API void WA_CALL wa_stream_close(wa_stream *stream)
{
    record("wa_stream_close", std::string());
    delete stream;
}

// ----- прочее -----

// Код 21 x 21: тёмный модуль там, где (x + 2y) делится на 3, - узор, по
// которому тест узнаёт каждую точку картинки.
WA_API unsigned char *WA_CALL wa_qr_encode(const char *text, int *size)
{
    record("wa_qr_encode", str(text));
    const int side = 21;
    unsigned char *modules = static_cast<unsigned char *>(std::malloc(side * side));
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x)
            modules[y * side + x] = (x + 2 * y) % 3 == 0 ? 1 : 0;
    }
    if (size)
        *size = side;
    return modules;
}

// ----- хранилище: поиск, медиа чата, квитанции -----

WA_API char *WA_CALL wa_search_messages(wa_client *, const char *query_json, int *len)
{
    return buffer("wa_search_messages", str(query_json), len, "[]", nullptr);
}

WA_API char *WA_CALL wa_get_chat_media(wa_client *, const char *query_json, int *len)
{
    return buffer("wa_get_chat_media", str(query_json), len, "[]", nullptr);
}

WA_API char *WA_CALL wa_get_receipts(wa_client *, const char *chat, const char *id, int *len)
{
    return buffer("wa_get_receipts", join(str(chat), str(id)), len, "[]", nullptr);
}

// ----- действия (actions): очередь отправки, передачи, профиль, стикеры -----

// Та же функция, что wa_download_media, с флагами: её вызовы, правила и
// задержки - у wa_download_media (тесты очередей считают их там), а флаги
// пишутся ещё и под своим именем.
WA_API char *WA_CALL wa_download_media_ex(wa_client *client, const char *chat, const char *id, int flags, int *len)
{
    record("wa_download_media_ex", join(join(str(chat), str(id)), num(flags)));
    return wa_download_media(client, chat, id, len);
}

WA_API char *WA_CALL wa_profile_picture_ex(wa_client *, const char *jid, int flags, int *len)
{
    // Без правила - «аватарки нет», как у wa_profile_picture.
    return buffer("wa_profile_picture_ex", join(str(jid), num(flags)), len, "", nullptr);
}

WA_API char *WA_CALL wa_send_sticker(wa_client *, const char *request_json, int *len)
{
    return buffer("wa_send_sticker", str(request_json), len, "{}", nullptr);
}

WA_API int WA_CALL wa_resend(wa_client *, const char *chat, const char *id)
{
    return integer("wa_resend", join(str(chat), str(id)), 0);
}

WA_API int WA_CALL wa_cancel_transfer(wa_client *, const char *chat, const char *id)
{
    return integer("wa_cancel_transfer", join(str(chat), str(id)), 0);
}

WA_API char *WA_CALL wa_get_about(wa_client *, const char *jid, int *len)
{
    return buffer("wa_get_about", str(jid), len, "{}", nullptr);
}

WA_API int WA_CALL wa_update_profile(wa_client *, const char *request_json)
{
    return integer("wa_update_profile", str(request_json), 0);
}

WA_API char *WA_CALL wa_get_stickers(wa_client *, const char *query_json, int *len)
{
    return buffer("wa_get_stickers", str(query_json), len, "[]", nullptr);
}

} // extern "C"
