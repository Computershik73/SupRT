// Cryptographic randomness on Windows Phone 8.1.
//
// The phone's API sets have neither bcrypt (BCryptGenRandom) nor advapi32
// (RtlGenRandom): the desktop sources mbedTLS and the static CRT's rand_s
// rely on. What an app may use is the Windows Runtime's
// CryptographicBuffer.GenerateRandom, the same system CSPRNG behind a WinRT
// class. Both consumers are pointed at it:
//
//   mbedtls_hardware_poll  mbedTLS's entropy source (MBEDTLS_ENTROPY_HARDWARE_ALT,
//                          see native/mbedtls/wa_mbedtls_config.h); seeds BaileysCPP's CTR-DRBG
//                          and the TLS fallback
//   rand_s                 std::random_device (IXWebSocket's handshake keys);
//                          replaces the static UCRT's, which would look for
//                          advapi32 and fail
#include <windows.h>

#include <robuffer.h>
#include <roapi.h>
#include <windows.security.cryptography.h>
#include <windows.storage.streams.h>
#include <winstring.h>
#include <wrl/client.h>

#include <cerrno>
#include <cstring>

using Microsoft::WRL::ComPtr;
namespace crypto = ABI::Windows::Security::Cryptography;
namespace streams = ABI::Windows::Storage::Streams;

namespace {

HRESULT fill(unsigned char* out, size_t len) {
  HSTRING_HEADER header;
  HSTRING name;
  const wchar_t* cls = RuntimeClass_Windows_Security_Cryptography_CryptographicBuffer;
  HRESULT hr = WindowsCreateStringReference(cls, static_cast<UINT32>(wcslen(cls)), &header, &name);
  if (FAILED(hr)) return hr;

  ComPtr<crypto::ICryptographicBufferStatics> statics;
  hr = RoGetActivationFactory(name, IID_PPV_ARGS(&statics));
  if (hr == CO_E_NOTINITIALIZED) {
    // A thread of ours that never met the Windows Runtime: join the MTA.
    RoInitialize(RO_INIT_MULTITHREADED);
    hr = RoGetActivationFactory(name, IID_PPV_ARGS(&statics));
  }
  if (FAILED(hr)) return hr;

  while (len > 0) {
    const UINT32 chunk = len > 4096 ? 4096 : static_cast<UINT32>(len);
    ComPtr<streams::IBuffer> buffer;
    hr = statics->GenerateRandom(chunk, &buffer);
    if (FAILED(hr)) return hr;
    ComPtr<Windows::Storage::Streams::IBufferByteAccess> bytes;
    hr = buffer.As(&bytes);
    if (FAILED(hr)) return hr;
    byte* data = nullptr;
    hr = bytes->Buffer(&data);
    if (FAILED(hr)) return hr;
    std::memcpy(out, data, chunk);
    out += chunk;
    len -= chunk;
  }
  return S_OK;
}

}  // namespace

extern "C" int mbedtls_hardware_poll(void* data, unsigned char* output, size_t len, size_t* olen) {
  (void)data;
  if (FAILED(fill(output, len))) {
    *olen = 0;
    return -1;
  }
  *olen = len;
  return 0;
}

extern "C" errno_t __cdecl rand_s(unsigned int* value) {
  if (!value) return EINVAL;
  if (FAILED(fill(reinterpret_cast<unsigned char*>(value), sizeof(*value)))) {
    *value = 0;
    return EINVAL;
  }
  return 0;
}
