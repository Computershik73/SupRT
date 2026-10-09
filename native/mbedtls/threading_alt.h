/* mbedTLS's mutex type under MBEDTLS_THREADING_ALT (wa_mbedtls_config.h):
 * a Win32 SRW lock. SRWLOCK is one pointer and needs no cleanup; it is kept
 * as void* here so that mbedTLS's headers do not pull in <windows.h>. */
#ifndef WA_MBEDTLS_THREADING_ALT_H
#define WA_MBEDTLS_THREADING_ALT_H

typedef struct mbedtls_threading_mutex_t {
    void *lock;      /* SRWLOCK */
    char is_valid;
} mbedtls_threading_mutex_t;

#ifdef __cplusplus
extern "C" {
#endif

/* Installs the SRW-lock functions (mbedtls_threading_set_alt). Must run
 * before mbedTLS is used: WaCore calls it while the DLL loads. */
void wa_mbedtls_threading_init(void);

#ifdef __cplusplus
}
#endif

#endif
