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
 */
#ifndef SUP_CORE_H
#define SUP_CORE_H

#include <stddef.h>
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SUP_CORE_ABI_VERSION 1u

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

typedef struct sup_core_config {
    unsigned size;                 /* sizeof(sup_core_config) */
    const wchar_t *data_dir;       /* ...\LocalState\sup: sup.db, auth.db, media\, logs\ */
    const wchar_t *ca_file;        /* ...\Assets\cacert.pem (mbedTLS cannot read the OS store) */
    const char *log_categories;    /* "wa,db,ipc", or NULL */
} sup_core_config;

SUP_API unsigned SUP_CALL sup_core_abi(void);

SUP_API int SUP_CALL sup_core_open(const sup_core_config *config, sup_frame_fn fn, void *ctx,
                                   sup_core **out);

SUP_API int SUP_CALL sup_core_post(sup_core *core, const unsigned char *frame, unsigned len);

SUP_API void SUP_CALL sup_core_close(sup_core *core);

#ifdef __cplusplus
}
#endif

#endif /* SUP_CORE_H */
