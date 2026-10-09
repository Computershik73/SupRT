/* mbedTLS additions for every build of WaCore (MBEDTLS_USER_CONFIG_FILE).
 *
 * Threads. BaileysCPP's net layer runs TLS 1.3 on the WebSocket and on HTTP
 * requests (media, avatars, history blobs) at the same time, and TLS 1.3 in
 * mbedTLS 3.6 goes through PSA crypto, whose key store is process-wide: that
 * is only safe with MBEDTLS_THREADING_C. BaileysCPP's own config turns it on
 * with pthreads, which MSVC does not have; here the locks are Win32 SRW locks
 * (threading_alt.h, wa_threading.c), installed by WaCore when it loads.
 *
 * Entropy (Windows Phone 8.1). The platform source is BCryptGenRandom, which
 * the phone's API sets do not have; wp81/wp81_random.cpp provides
 * mbedtls_hardware_poll on top of the Windows Runtime's CryptographicBuffer
 * instead. */
#define MBEDTLS_THREADING_C
#define MBEDTLS_THREADING_ALT

#if defined(WA_WP81)
#define MBEDTLS_NO_PLATFORM_ENTROPY
#define MBEDTLS_ENTROPY_HARDWARE_ALT
#endif
