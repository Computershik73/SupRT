/* mbedTLS mutexes on Win32 SRW locks (MBEDTLS_THREADING_ALT): see
 * wa_mbedtls_config.h for why mbedTLS needs them here. SRW locks are in every
 * target's API sets, the Windows Phone 8.1 ones included. */
#include <windows.h>

#include "mbedtls/threading.h"

static void wa_mutex_init(mbedtls_threading_mutex_t *m)
{
    InitializeSRWLock((PSRWLOCK)&m->lock);
    m->is_valid = 1;
}

static void wa_mutex_free(mbedtls_threading_mutex_t *m)
{
    m->is_valid = 0;
}

static int wa_mutex_lock(mbedtls_threading_mutex_t *m)
{
    if (!m->is_valid) return MBEDTLS_ERR_THREADING_BAD_INPUT_DATA;
    AcquireSRWLockExclusive((PSRWLOCK)&m->lock);
    return 0;
}

static int wa_mutex_unlock(mbedtls_threading_mutex_t *m)
{
    if (!m->is_valid) return MBEDTLS_ERR_THREADING_BAD_INPUT_DATA;
    ReleaseSRWLockExclusive((PSRWLOCK)&m->lock);
    return 0;
}

void wa_mbedtls_threading_init(void)
{
    /* Also initialises mbedTLS's global mutexes (the PSA key store's among
     * them), so it has to come before anything else in mbedTLS. */
    mbedtls_threading_set_alt(wa_mutex_init, wa_mutex_free, wa_mutex_lock, wa_mutex_unlock);
}
