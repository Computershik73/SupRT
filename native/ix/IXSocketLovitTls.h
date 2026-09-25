// TLS through LovitTls.dll (Lovit-WP's own OpenSSL build with compiled-in
// roots) instead of the system TLS or mbedTLS.
//
// The TCP connection itself is made by IXWebSocket (SocketConnect: DNS,
// cancellation, the HTTP proxy tunnel), then handed to lovit_tls_attach for
// the handshake. From there the socket is LovitTls's: reads and writes go
// through it, and close() hands it back to lovit_tls_close.
//
// LovitTls.dll is a separate DLL on purpose: on Windows Phone 8.1 it is built
// with VS2013 against the phone's msvcr120_app and OpenSSL 1.0.2, while this
// code is C++20 with a static CRT. Only a C API crosses between the two.
#pragma once

#include "IXCancellationRequest.h"
#include "IXSocket.h"
#include "IXSocketTLSOptions.h"

#include <memory>
#include <mutex>
#include <string>

namespace ix {

struct LovitConnection;

class SocketLovitTls final : public Socket {
 public:
  explicit SocketLovitTls(const SocketTLSOptions& tlsOptions, int fd = -1);
  ~SocketLovitTls() override;

  // Loads LovitTls.dll once; false when it is not in the package.
  static bool load();

  bool accept(std::string& errMsg) override;
  bool connect(const std::string& host, int port, std::string& errMsg,
               const CancellationRequest& isCancellationRequested) override;
  void close() override;

  ssize_t send(char* buffer, size_t length) override;
  ssize_t recv(void* buffer, size_t length) override;

 private:
  SocketTLSOptions _tlsOptions;
  std::mutex _mutex;  // guards _conn against close() racing a read/write
  std::shared_ptr<LovitConnection> _conn;
};

}  // namespace ix
