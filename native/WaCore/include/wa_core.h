/*
 * wa_core.h - the WhatsApp client core (BaileysCPP) behind a flat C API.
 *
 * The app (C#/XAML, Windows Phone 8.1 and UWP) talks to WhatsApp only through
 * this header: WaCore.dll keeps the session (BaileysCPP socket, auth folder),
 * the message store (SQLite) and the media cache, and reports what happened
 * as JSON events.
 *
 * Conventions
 *   - Strings in and out are UTF-8, NUL-terminated on input.
 *   - Functions returning char* hand over a buffer from wa_alloc: free it with
 *     wa_free. *len receives its length in bytes (without the NUL).
 *   - NULL / a negative int means failure; wa_last_error() then describes it
 *     (per thread, valid until the next call on that thread).
 *   - Everything may block (network, disk): call from a worker thread, never
 *     from the UI thread. Every function is thread-safe.
 *   - JSON shapes are documented in docs/core-api.md.
 */
#ifndef WA_CORE_H
#define WA_CORE_H

#ifdef __cplusplus
extern "C" {
#endif

#ifdef WACORE_BUILD
#define WA_API __declspec(dllexport)
#else
#define WA_API __declspec(dllimport)
#endif
#define WA_CALL __cdecl

typedef struct wa_client wa_client;
typedef struct wa_stream wa_stream;

/* ------------------------------------------------------------------ memory */
WA_API void WA_CALL wa_free(void *buffer);
WA_API const char *WA_CALL wa_last_error(void);
WA_API const char *WA_CALL wa_version(void);

/* ------------------------------------------------------------- networking */
/*
 * Proxy for every connection (WebSocket, media, avatars, the WA Web version
 * fetch), as a URL; NULL/"" = direct. Applies from the next connection.
 *   http://host:port      HTTP CONNECT
 *   https://host:port     HTTP CONNECT over TLS to the proxy
 *   socks5://  socks5h:// SOCKS5 (h: the proxy resolves names)
 *   socks4://  socks4a:// SOCKS4 (a: the proxy resolves names)
 * user:password@ before the host when needed, percent-encoded. A URL that
 * cannot be used is kept (connections fail with its error rather than go
 * around the proxy) and reported through wa_last_error.
 */
WA_API void WA_CALL wa_set_proxy_url(const char *url);
/* The same for an HTTP CONNECT proxy: http://user:password@host:port; host NULL/"" = direct. */
WA_API void WA_CALL wa_set_proxy(const char *host, int port, const char *user, const char *password);
/* 0 = LovitTls.dll if present else mbedTLS, 1 = LovitTls only, 2 = mbedTLS only.
 * LovitTls also needs a plain socket: TLS inside an https:// proxy's TLS is mbedTLS's. */
WA_API void WA_CALL wa_set_tls_backend(int backend);
/* {"lovitTls":true,"lastSession":"LovitTls TLSv1.2 ECDHE-RSA-AES128-GCM-SHA256","proxy":"socks5h://10.0.0.1:1080"} */
WA_API char *WA_CALL wa_network_info(int *len);

/* ----------------------------------------------------------------- client */
/*
 * data_dir: a folder of the app's own (LocalFolder\wa): auth\ (Baileys'
 * multi-file auth state), store.db, media\, avatars\. options_json:
 *   {"browser":["Windows Phone","Edge"], "logLevel":"info",
 *    "syncFullHistory":false, "markOnline":true}
 */
WA_API wa_client *WA_CALL wa_client_create(const char *data_dir, const char *options_json);
WA_API void WA_CALL wa_client_destroy(wa_client *client);

/* Starts the connection loop (QR / pairing on first run, then reconnects). */
WA_API int WA_CALL wa_client_start(wa_client *client);
/* Ends the connection and stops reconnecting. */
WA_API void WA_CALL wa_client_stop(wa_client *client);
/* The person asked to connect (a tap, refresh, new network settings): the
 * back-off starts over and a 'waiting' or 'closed' state retries now. Asked
 * while connecting or connected it changes nothing later. Never blocks. */
WA_API void WA_CALL wa_client_reconnect_now(wa_client *client);
/* The network came back or the app resumed: a pending retry ('waiting')
 * goes now, from the first delay, and so does a 'closed' after the Noise
 * handshake kept failing (a proxy or a portal in the way). Any other
 * 'closed' session stays closed (440: the session was opened elsewhere -
 * taking it back would kick that one). Never blocks. */
WA_API void WA_CALL wa_client_network_up(wa_client *client);
/* foreground: the app is in front (its window visible and active);
 * show_online: contacts may see us "online" (the app's setting). The account
 * is "available" only while both hold, "unavailable" otherwise - sent at
 * once on an open connection and again by every new one. In front also lets
 * the login QR codes keep rotating: a 'closed' state after codes expired
 * unseen (408) ends when the app comes to front. Never blocks. */
WA_API void WA_CALL wa_client_set_foreground(wa_client *client, int foreground, int show_online);
/* Logs this device out and wipes the auth state and the store. Not
 * connected, it connects first (up to 20 s) to tell WhatsApp. Returns 0 when
 * WhatsApp was told (the phone drops this device), 1 when it was not reached
 * and the device was wiped here only (the phone still lists it), -1 on
 * failure. Blocks up to ~35 s. */
WA_API int WA_CALL wa_client_logout(wa_client *client);
/* Whether this device is paired with a phone (creds.registered - not merely
 * the number a pairing-code request writes). 0 while a wipe of the account
 * is owed (one an earlier run began - wa_client_create only notes it, the
 * connection loop does it first, before connecting, and says logged_out). */
WA_API int WA_CALL wa_client_is_registered(wa_client *client);

/* Pairing code instead of the QR (digits with country code, at least 7).
 * Waits (up to 20 s) for the connection's first QR code, connecting at once
 * if the loop was waiting or closed. Refused once paired or connected. */
WA_API char *WA_CALL wa_request_pairing_code(wa_client *client, const char *phone, int *len);

/*
 * Next event, waiting up to timeout_ms; NULL on timeout (wa_last_error "").
 * {"type":"qr"|"connection"|"chats"|"message"|"message_update"|"presence"|...}
 */
WA_API char *WA_CALL wa_next_event(wa_client *client, int timeout_ms, int *len);

/* --------------------------------------------------------------- queries */
/* {"archived":false,"offset":0,"limit":200,"search":""} -> [chat...] */
WA_API char *WA_CALL wa_get_chats(wa_client *client, const char *query_json, int *len);
WA_API char *WA_CALL wa_get_chat(wa_client *client, const char *jid, int *len);
/* {"chat":jid,"beforeTs":0,"beforeId":"","limit":40} -> [message...], newest first */
WA_API char *WA_CALL wa_get_messages(wa_client *client, const char *query_json, int *len);
WA_API char *WA_CALL wa_get_message(wa_client *client, const char *chat, const char *id, int *len);
/* Our account: {"jid","lid","name","phone"} */
WA_API char *WA_CALL wa_get_me(wa_client *client, int *len);
/* Contact card: {"jid","name","notify","phone","status","isBusiness"} */
WA_API char *WA_CALL wa_get_contact(wa_client *client, const char *jid, int *len);
/* Group metadata (fetched when stale): {"jid","subject","desc","participants":[...]} */
WA_API char *WA_CALL wa_get_group(wa_client *client, const char *jid, int *len);
/* Known people with a phone number, address-book names first:
 * [{"jid","title","phoneNumber","name","notify","verifiedName","status"}] */
WA_API char *WA_CALL wa_get_contacts(wa_client *client, const char *search, int *len);
/* Phone numbers -> [{"jid","exists"}] */
WA_API char *WA_CALL wa_on_whatsapp(wa_client *client, const char *phones_json, int *len);

/* ------------------------------------------- store: search, chat media, receipts */
/*
 * wa_get_messages also takes
 *   {"chat","aroundId":id,"before":20,"after":20}  a window around a message
 *        (a search hit): `after` newer ones, the message, `before` older ones;
 *        [] when it is not stored
 *   {"chat","afterTs","afterId","limit":40}       messages newer than that one
 * newest first, as every page.
 */
/* Full-text search over message text: each word a prefix, any case (Cyrillic
 * too), U+0451 read as U+0435.
 * {"query":"...","chat":"" (every chat) or jid,"limit":50,"beforeTs":0,"beforeId":""}
 * -> [{"chat","title","group","id","ts","fromMe","sender","senderName","kind","text"}], newest first */
WA_API char *WA_CALL wa_search_messages(wa_client *client, const char *query_json, int *len);
/* A chat's media, newest first, revoked ones left out:
 * {"chat","kind":"media"|"photos"|"videos"|"files"|"audio"|"links","beforeTs":0,"beforeId":"","limit":60}
 * ("media": photos and videos together) -> [message...] as wa_get_messages */
WA_API char *WA_CALL wa_get_chat_media(wa_client *client, const char *query_json, int *len);
/* Who got / read a message (ours in a group): [{"jid","name","status","ts"}],
 * status 3 delivered, 4 read, 5 played; ts in ms */
WA_API char *WA_CALL wa_get_receipts(wa_client *client, const char *chat, const char *id, int *len);

/* ---------------------------------------------------------------- actions */
/* {"chat","text","quotedId","mentions":[...]} -> the stored message, pending
 * (status 1): the core sends it, now or at the next open ("actions" below) */
WA_API char *WA_CALL wa_send_text(wa_client *client, const char *request_json, int *len);
/*
 * {"chat","kind":"image|video|audio|ptt|document|sticker","path","caption",
 *  "mime","fileName","thumbPath","width","height","seconds","gif","quotedId",
 *  "waveform" (voice notes, base64 of 64 bars 0..100: see wa_voice_encode)}
 */
WA_API char *WA_CALL wa_send_media(wa_client *client, const char *request_json, int *len);
/* {"chat","id","fromMe","sender","emoji"}; emoji "" removes ours. */
WA_API int WA_CALL wa_send_reaction(wa_client *client, const char *request_json);
/* {"chat","id","forEveryone":true}. Ours not gone out yet: deleted here only
 * (nothing reached anyone). One being sent is stopped while it can be, and
 * waited for when it cannot (a text in its relay, a file whose upload is
 * done: then revoked, or deleted for me on our devices too). */
WA_API int WA_CALL wa_delete_message(wa_client *client, const char *request_json);
/* {"chat","id","text"}. Ours not gone out yet (queued, failed): what goes
 * out is the new text, and no edit is sent; a file still uploading refuses
 * a new caption. */
WA_API int WA_CALL wa_edit_message(wa_client *client, const char *request_json);
/* {"chat","ids":[...],"to":jid} */
WA_API int WA_CALL wa_forward_messages(wa_client *client, const char *request_json);
/* The chat is read here at once; its read receipts go now when connected,
 * with the keys the messages came with, else they stay owed and go at the
 * next open (or the next read of the chat). */
WA_API int WA_CALL wa_mark_read(wa_client *client, const char *chat);
/* "composing" | "recording" | "paused" | "available" | "unavailable" */
WA_API int WA_CALL wa_send_presence(wa_client *client, const char *chat, const char *state);
WA_API int WA_CALL wa_subscribe_presence(wa_client *client, const char *jid);
/* {"chat","archive":true} | {"chat","pin":true} | {"chat","muteUntilMs":...} | {"chat","delete":true} */
WA_API int WA_CALL wa_modify_chat(wa_client *client, const char *request_json);
/* {"subject","participants":[jid,...]} -> the new group's chat (as wa_get_chat) */
WA_API char *WA_CALL wa_create_group(wa_client *client, const char *request_json, int *len);
/* Asks the phone for up to 50 messages older than the oldest stored one; they
 * arrive later as a "history" event. Returns 1 if asked, 0 if there is nothing
 * to page back from, -1 on failure. */
WA_API int WA_CALL wa_fetch_history(wa_client *client, const char *chat);

/* ------------------------------------------------------------------ media */
/* Downloads + decrypts the media of a message into the cache; returns the
 * file path (already cached = immediate). Received media gets the core's
 * own name: the message id and an extension of [a-z0-9] only
 * (docs/core-api.md), directly in <data_dir>\media\<chat>\. Our own sent
 * media returns the path the app gave to wa_send_media while that file
 * exists. */
WA_API char *WA_CALL wa_download_media(wa_client *client, const char *chat, const char *id, int *len);
/* A voice note as a WAV file (Ogg/Opus decoded by the core): the system
 * players of Windows Phone 8.1 and Windows 10 do not play Opus. */
WA_API char *WA_CALL wa_voice_wav(wa_client *client, const char *chat, const char *id, int *len);
/* A recorded WAV (16-bit or float PCM) -> an Ogg/Opus voice note at ogg_path,
 * ready for wa_send_media kind "ptt": {"seconds":7,"waveform":"<base64>"}. */
WA_API char *WA_CALL wa_voice_encode(const char *wav_path, const char *ogg_path, int *len);
/* Cached profile picture path, fetching it when missing or stale; "" = none. */
WA_API char *WA_CALL wa_profile_picture(wa_client *client, const char *jid, int full, int *len);

/*
 * Random access to a message's media without downloading all of it (video
 * playback): each read fetches the byte range it needs and decrypts it.
 * wa_stream_info: {"size":123456,"mime":"video/mp4"}.
 */
WA_API wa_stream *WA_CALL wa_stream_open(wa_client *client, const char *chat, const char *id);
WA_API char *WA_CALL wa_stream_info(wa_stream *stream, int *len);
/* Reads up to `count` bytes at `offset` into `buffer`; returns bytes read,
 * 0 at the end, negative on failure. */
WA_API int WA_CALL wa_stream_read(wa_stream *stream, long long offset, unsigned char *buffer, int count);
WA_API void WA_CALL wa_stream_close(wa_stream *stream);

/* ------------------------------------------------------------------ misc */
/* QR code modules for `text`: returns size*size bytes (1 = dark). */
WA_API unsigned char *WA_CALL wa_qr_encode(const char *text, int *size);

/* ---------------------------------------------------------------- actions
 * (docs/core-api.md "Действия": the outbox, transfers, receipts, profile,
 * stickers.)
 *
 * wa_send_text / wa_send_media store our message first - a pending row
 * (status 1), shown at once (event "message") and returned - and the core
 * sends it: now when connected, else at the next open, until it went out;
 * one interrupted mid-way goes again with the same id (once for WhatsApp).
 * A failure while connected leaves it failed (status 0, "sendError").
 * Transfers report {"type":"progress","chat","id","done","total"} about four
 * times a second (done -1: stopped; done == total: finished).
 */
/* wa_download_media with flags: WA_DL_NO_REUPLOAD - an automatic download
 * (prefetch): never asks the phone to upload expired media again; an expired
 * link fails at once (410) without a request. */
#define WA_DL_NO_REUPLOAD 1
WA_API char *WA_CALL wa_download_media_ex(wa_client *client, const char *chat, const char *id, int flags, int *len);
/* wa_profile_picture with flags: WA_PIC_FULL - the large picture;
 * WA_PIC_CACHED - only the kept file, whatever its age, never the network
 * ("" when none). */
#define WA_PIC_FULL 1
#define WA_PIC_CACHED 2
WA_API char *WA_CALL wa_profile_picture_ex(wa_client *client, const char *jid, int flags, int *len);
/* {"chat","path","quotedId"}: a WebP file sent as a sticker of ours (copied
 * into media\<chat>\ first) -> the pending row. */
WA_API char *WA_CALL wa_send_sticker(wa_client *client, const char *request_json, int *len);
/* A failed message of ours (status 0) sent again, the same id. */
WA_API int WA_CALL wa_resend(wa_client *client, const char *chat, const char *id);
/* Stops the download or upload of a message (an upload fails as
 * "cancelled" and is not sent again by itself): 1 stopped, 0 nothing ran -
 * or nothing can stop it any more (a text being sent, a file whose upload
 * is done: the message is going out). */
WA_API int WA_CALL wa_cancel_transfer(wa_client *client, const char *chat, const char *id);
/* A person's about (or a group's description) from WhatsApp:
 * {"about","setAt"} (setAt: unix seconds, 0 unknown). Waits 10 s for the
 * answer at most (error 408). */
WA_API char *WA_CALL wa_get_about(wa_client *client, const char *jid, int *len);
/* Our profile: {"name"} | {"about"} | {"photo":path} | {"removePhoto":true}. */
WA_API int WA_CALL wa_update_profile(wa_client *client, const char *request_json);
/* The sticker panel: {"limit":60} -> favorites from the phone first, then the
 * stickers of the chats (one per file, newest first):
 * [{"path","width","height","animated","favorite","key"} | {..., "chat","id"}] */
WA_API char *WA_CALL wa_get_stickers(wa_client *client, const char *query_json, int *len);

#ifdef __cplusplus
}
#endif

#endif
