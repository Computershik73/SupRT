// mbedTLS's locks for a test program, before anything in it can use mbedTLS.
//
// WaCore's mbedTLS is built with MBEDTLS_THREADING_ALT (native/mbedtls/
// wa_mbedtls_config.h): until wa_mbedtls_threading_init() installs the SRW-lock
// functions, every mbedtls_mutex_lock fails (MBEDTLS_ERR_THREADING_BAD_INPUT_DATA)
// and with it the PSA key store, the DRBGs and TLS. WaCore.dll installs them
// while it loads (net_config.cpp); a test program has no such DLL, so this
// file is compiled into each one (native/tests/CMakeLists.txt).
//
// init_seg(lib): the C++ library's initialization section, which the CRT runs
// before every user-level static initializer, so even a static object in a
// test that touched mbedTLS would find the locks in place.
#include "../mbedtls/threading_alt.h"

#pragma warning(disable : 4073)  // "initializers put in library initialization area"
#pragma init_seg(lib)

namespace {

struct MbedTlsThreads {
  MbedTlsThreads() { wa_mbedtls_threading_init(); }
};

const MbedTlsThreads kMbedTlsThreads;

}  // namespace
