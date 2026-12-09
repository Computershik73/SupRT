/*
 * The C ABI of SupCore.dll (spec §5.3): the only thing the app and the core
 * share besides Shared/wire.
 *
 * Why C: the app is MSVC 2013 (C++11, msvcr120_app), the core is llvm-mingw
 * (C++20, libc++, the phone's msvcrt). Two compilers, two C++ runtimes, two
 * STLs - no C++ type, exception or allocation may cross. So: opaque handle,
 * byte frames in, byte frames out through a callback, explicit calling
 * convention, a size-prefixed config struct for versioning.
 *
 * Why frames: they are Sup's control protocol (Shared/wire). The same frames
 * will travel over a pipe when the core moves into a daemon (spec §14); the
 * app's ControlClient does not change, only the link under it.
 *
 * Contract:
 * - sup_core_post copies the frame into the core's queue and returns at once;
 *   it may be called from any thread and never calls the callback itself.
 * - The callback runs only on the core's dispatch thread, one call at a time.
 *   The frame is valid only during the call. It must return quickly and must
 *   not call back into sup_core_*.
 * - After sup_core_close returns the callback is never called again. Closing
 *   may wait seconds (baileys shuts down) - never from the UI thread.
 * - Every function catches everything inside: the result is a code, never an
 *   exception.
 *
 * The media channel (ABI 2, voip spec §3.4): a call's audio every 60 ms and
 * its video cannot take the frame path - the dispatch thread does database
 * work and the app's frame sink is its UI thread - so they have their own:
 * - config->media is called on the call's media thread (baileys'), never on
 *   the dispatch thread. It copies what it needs and returns at once; it must
 *   not call back into sup_core_*. NULL (supd, an ABI 1 host): calls are off
 *   and the socket handles a call as Baileys does (only the call log is kept).
 * - sup_core_media_post may be called from any thread (never during or after
 *   sup_core_close: stop the call's media first) and never blocks: audio
 *   goes into a short ring (full: the oldest frame goes), video into baileys'
 *   bounded queue. A frame for a call that is over is dropped (SUP_OK).
 */
#ifndef SUP_CORE_H
#define SUP_CORE_H

#include <stddef.h>
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SUP_CORE_ABI_VERSION 3u  /* 2: the media channel; 3: voice notes, stickers */

/* Explicit: on x86 MSVC and clang must agree, and the emulator is x86. */
#define SUP_CALL __cdecl

#ifdef SUP_CORE_BUILD
#  define SUP_API __declspec(dllexport)
#else
#  define SUP_API __declspec(dllimport)
#endif

/* Result codes. */
#define SUP_OK            0
#define SUP_E_ARG         1   /* a null or malformed argument */
#define SUP_E_ABI         2   /* config->size not understood */
#define SUP_E_STATE       3   /* closed, or already open */
#define SUP_E_IO          4   /* the data folder cannot be used */
#define SUP_E_INTERNAL    5   /* anything else; details in the core log */

typedef struct sup_core sup_core;

typedef void (SUP_CALL *sup_frame_fn)(void *ctx, const unsigned char *frame, unsigned len);

/* Media kinds. AUDIO: int16 PCM, 960 samples (60 ms) of 16 kHz mono, arg 0.
   VIDEO: one H.264 Annex B access unit; from the app arg is its duration in
   microseconds, from the core arg is its rotation (0..3, clockwise quarter
   turns to show it upright) | SUP_MEDIA_VIDEO_KEY when it holds an IDR.
   KEYFRAME: core -> app, the peer needs an IDR next; no data. */
#define SUP_MEDIA_AUDIO     1u
#define SUP_MEDIA_VIDEO     2u
#define SUP_MEDIA_KEYFRAME  3u
#define SUP_MEDIA_VIDEO_KEY 0x100u

typedef void (SUP_CALL *sup_media_fn)(void *ctx, unsigned kind, const char *call_id,
                                      const unsigned char *data, unsigned len, unsigned arg);

typedef struct sup_core_config {
    unsigned size;                 /* sizeof(sup_core_config) */
    const wchar_t *data_dir;       /* ...\LocalState\sup: sup.db, auth.db, media\, logs\ */
    const wchar_t *ca_file;        /* ...\Assets\cacert.pem (mbedTLS cannot read the OS store) */
    const char *log_categories;    /* "wa,db,ipc", or NULL */
    /* ABI 2; a smaller size (ABI 1) leaves them NULL */
    sup_media_fn media;            /* a call's media for the app; NULL: calls off */
    void *media_ctx;
} sup_core_config;

SUP_API unsigned SUP_CALL sup_core_abi(void);

SUP_API int SUP_CALL sup_core_open(const sup_core_config *config, sup_frame_fn fn, void *ctx,
                                   sup_core **out);

SUP_API int SUP_CALL sup_core_post(sup_core *core, const unsigned char *frame, unsigned len);

SUP_API int SUP_CALL sup_core_media_post(sup_core *core, unsigned kind, const char *call_id,
                                         const unsigned char *data, unsigned len, unsigned arg);

SUP_API void SUP_CALL sup_core_close(sup_core *core);

/* Voice notes (SupCore/chat/voicenote.h), file to file: a WAV the app
   recorded -> WhatsApp's Ogg/Opus, and a voice note -> a 16 kHz mono WAV the
   app can play (WinRT 8.1 has no Opus). Synchronous and stateless: any thread
   but the UI's, with or without a core open. SUP_OK; SUP_E_ARG; SUP_E_IO (a
   file not read or not written); SUP_E_INTERNAL (not audio it knows). */
SUP_API int SUP_CALL sup_voice_encode(const wchar_t *wav_path, const wchar_t *ogg_path);
SUP_API int SUP_CALL sup_voice_decode(const wchar_t *ogg_path, const wchar_t *wav_path);

/* A sticker (WebP, still or animated: its first frame) -> PNG with alpha
   (SupCore/chat/sticker.h): WinRT 8.1 decodes no WebP. As the voice exports:
   file to file, any thread but the UI's, the same codes. */
SUP_API int SUP_CALL sup_image_webp_to_png(const wchar_t *webp_path, const wchar_t *png_path);
/* The way back: a PNG the app made of a photo's square -> a lossy WebP to
   send as a sticker. The same rules and codes. */
SUP_API int SUP_CALL sup_image_png_to_webp(const wchar_t *png_path, const wchar_t *webp_path);

/* An HTTP(S) GET into a file, by the core's own client (baileys' sockets and
   mbedTLS with ca_file): on the phone the system's HTTP stack refused the
   app's requests ("access denied", 0x80072EFD) while these sockets go
   through - the location map's tiles come this way. Synchronous (up to 20 s
   of silence), any thread but the UI's, with or without a core open. url and
   user_agent are UTF-8. SUP_OK: status 200 and the body written; SUP_E_ARG;
   SUP_E_IO: no answer, another status, or the file not written. */
SUP_API int SUP_CALL sup_http_get(const char *url, const char *user_agent, const wchar_t *ca_file,
                                  const wchar_t *out_path);

#ifdef __cplusplus
}
#endif

#endif /* SUP_CORE_H */
