// Network settings shared by every socket IXWebSocket opens: the WebSocket
// to WhatsApp and the HTTPS requests for media, profile pictures and the WA
// Web version all go through ix::SocketConnect / ix::createSocket.
//
// Not part of upstream IXWebSocket: native/ix replaces its socket factory and
// SocketConnect (see native/CMakeLists.txt).
#pragma once

#include <string>

namespace ix {

struct HttpProxy {
  std::string host;  // empty = connect directly
  int port = 0;
  std::string user, password;  // Basic auth, optional
};

// Process-wide: set before connecting (the app sets it from its settings).
void setHttpProxy(const HttpProxy& proxy);
HttpProxy httpProxy();

// Which TLS stack the factory hands out.
enum class TlsBackend {
  Auto,     // LovitTls.dll when it can be loaded, otherwise mbedTLS
  Lovit,    // LovitTls.dll only (connections fail without it)
  MbedTls,  // the built-in mbedTLS
};
void setTlsBackend(TlsBackend backend);
TlsBackend tlsBackend();

// Whether LovitTls.dll was found in the package, and what it negotiated last
// ("TLSv1.2 ECDHE-RSA-AES128-GCM-SHA256" or "" before the first handshake).
bool lovitTlsAvailable();
std::string lastTlsSession();
void noteTlsSession(const std::string& description);

}  // namespace ix
