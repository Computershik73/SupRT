#include "IXSocketLovitTls.h"

#include "IXNetConfig.h"
#include "IXNetSystem.h"
#include "IXSocketConnect.h"

#include <windows.h>

#include <memory>

namespace ix {

namespace {

// lovit_tls.h, loaded at run time: the x86 phone emulator has no OpenSSL build
// and so no LovitTls.dll, and then the factory falls back to mbedTLS.
struct LovitApi {
  int(__cdecl* prepare)(void) = nullptr;
  void*(__cdecl* attach)(unsigned long long sock, const char* host, int timeoutMs) = nullptr;
  int(__cdecl* read)(void* h, unsigned char* buf, int len, int timeoutMs) = nullptr;
  int(__cdecl* write)(void* h, const unsigned char* buf, int len) = nullptr;
  void(__cdecl* close)(void* h) = nullptr;
  int(__cdecl* error)(void* h, char* buf, int len) = nullptr;
  int(__cdecl* session)(void* h, char* buf, int len) = nullptr;
  bool ok = false;
};

constexpr int kLovitClosed = 0;
constexpr int kLovitError = -1;
constexpr int kLovitTimeout = -2;
constexpr int kHandshakeTimeoutMs = 20'000;

LovitApi& api() {
  static LovitApi a;
  static std::once_flag once;
  std::call_once(once, [] {
#if defined(WA_WP81)
    // The phone's API sets have LoadLibraryExW but not LoadPackagedLibrary;
    // a bare name is looked up in the package.
    HMODULE m = LoadLibraryExW(L"LovitTls.dll", nullptr, 0);
#elif defined(WA_UWP)
    HMODULE m = LoadPackagedLibrary(L"LovitTls.dll", 0);
#else
    HMODULE m = LoadLibraryW(L"LovitTls.dll");
#endif
    if (!m) return;
    auto get = [m](auto& fn, const char* name) {
      fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(GetProcAddress(m, name));
      return fn != nullptr;
    };
    // lovit_tls_attach is ours (not in Lovit's own build): without it the DLL
    // is some other LovitTls and cannot be used.
    if (!get(a.prepare, "lovit_tls_prepare") || !get(a.attach, "lovit_tls_attach") ||
        !get(a.read, "lovit_tls_read") || !get(a.write, "lovit_tls_write") ||
        !get(a.close, "lovit_tls_close") || !get(a.error, "lovit_tls_error") ||
        !get(a.session, "lovit_tls_session"))
      return;
    a.ok = a.prepare() > 0;  // number of compiled-in roots
  });
  return a;
}

std::string lovitError(void* h) {
  char buf[256] = {};
  api().error(h, buf, sizeof(buf));
  return buf;
}

}  // namespace

// One TLS connection. Reads and writes hold a reference while inside
// LovitTls, so a close() from another thread never frees it under them: it
// shuts the socket down (waking a blocked call) and the last one out calls
// lovit_tls_close.
struct LovitConnection {
  void* handle;
  SOCKET sock;
  ~LovitConnection() { api().close(handle); }
};

bool SocketLovitTls::load() { return api().ok; }

SocketLovitTls::SocketLovitTls(const SocketTLSOptions& tlsOptions, int fd)
    : Socket(fd), _tlsOptions(tlsOptions) {}

SocketLovitTls::~SocketLovitTls() { close(); }

bool SocketLovitTls::accept(std::string& errMsg) {
  errMsg = "LovitTls is client-only";
  return false;
}

bool SocketLovitTls::connect(const std::string& host, int port, std::string& errMsg,
                             const CancellationRequest& isCancellationRequested) {
  if (!api().ok) {
    errMsg = "LovitTls.dll is not available";
    return false;
  }
  const int fd = SocketConnect::connect(host, port, errMsg, isCancellationRequested);
  if (fd == -1) return false;

  void* h = api().attach(static_cast<unsigned long long>(static_cast<SOCKET>(fd)), host.c_str(),
                         kHandshakeTimeoutMs);
  if (!h) {
    errMsg = "TLS handshake with " + host + " failed: " + lovitError(nullptr);
    Socket::closeSocket(fd);
    return false;
  }

  char session[128] = {};
  api().session(h, session, sizeof(session));
  noteTlsSession(std::string("LovitTls ") + session);

  auto conn = std::shared_ptr<LovitConnection>(new LovitConnection{h, static_cast<SOCKET>(fd)});
  std::lock_guard<std::mutex> lock(_mutex);
  _conn = std::move(conn);
  _sockfd = fd;  // IXWebSocket polls it for readability
  return true;
}

void SocketLovitTls::close() {
  std::shared_ptr<LovitConnection> conn;
  {
    std::lock_guard<std::mutex> lock(_mutex);
    conn = std::move(_conn);
    _sockfd = -1;  // the socket is LovitTls's: Socket::close must not close it
  }
  if (!conn) return;
  // Wakes a read/write blocked inside LovitTls; they then drop their
  // references and the last one closes the connection.
  ::shutdown(conn->sock, SD_BOTH);
}

ssize_t SocketLovitTls::send(char* buffer, size_t length) {
  std::shared_ptr<LovitConnection> conn;
  {
    std::lock_guard<std::mutex> lock(_mutex);
    conn = _conn;
  }
  if (!conn) {
    WSASetLastError(WSAENOTCONN);
    return -1;
  }
  // lovit_tls_write sends everything (or fails after 15 s without progress).
  const int n = api().write(conn->handle, reinterpret_cast<const unsigned char*>(buffer),
                            static_cast<int>(length));
  if (n < 0) {
    WSASetLastError(WSAECONNRESET);
    return -1;
  }
  return n;
}

ssize_t SocketLovitTls::recv(void* buffer, size_t length) {
  std::shared_ptr<LovitConnection> conn;
  {
    std::lock_guard<std::mutex> lock(_mutex);
    conn = _conn;
  }
  if (!conn) {
    WSASetLastError(WSAENOTCONN);
    return -1;
  }
  // Zero timeout: IXWebSocket already waited for the socket and drains
  // records until "would block".
  const int n = api().read(conn->handle, static_cast<unsigned char*>(buffer), static_cast<int>(length), 0);
  if (n > 0) return n;
  if (n == kLovitClosed) return 0;
  if (n == kLovitTimeout) {
    WSASetLastError(WSAEWOULDBLOCK);
    return -1;
  }
  WSASetLastError(WSAECONNRESET);
  return -1;
}

bool lovitTlsAvailable() { return SocketLovitTls::load(); }

}  // namespace ix
