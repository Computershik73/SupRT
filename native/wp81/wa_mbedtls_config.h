/* mbedTLS additions for the Windows Phone 8.1 build (MBEDTLS_USER_CONFIG_FILE).
 *
 * The platform entropy source is BCryptGenRandom, which the phone's API sets
 * do not have; wp81_random.cpp provides mbedtls_hardware_poll on top of the
 * Windows Runtime's CryptographicBuffer instead. */
#define MBEDTLS_NO_PLATFORM_ENTROPY
#define MBEDTLS_ENTROPY_HARDWARE_ALT
