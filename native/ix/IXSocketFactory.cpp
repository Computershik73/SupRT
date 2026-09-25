// Replaces IXWebSocket's IXSocketFactory.cpp: TLS sockets come from
// LovitTls.dll (Lovit-WP's own OpenSSL with compiled-in roots) and fall back
// to the built-in mbedTLS when the DLL is not in the package.
#include "IXSocketFactory.h"

#include "IXNetConfig.h"
#include "IXSocketLovitTls.h"
#include "IXSocketMbedTLS.h"
#include "IXUniquePtr.h"
#include "wa_roots_pem.h"

#include <atomic>
#include <mutex>

namespace ix {

namespace {
std::mutex gConfigMutex;
HttpProxy gProxy;
std::atomic<TlsBackend> gBackend{TlsBackend::Auto};
std::string gLastSession;
}  // namespace

void setHttpProxy(const HttpProxy& proxy) {
  std::lock_guard<std::mutex> lock(gConfigMutex);
  gProxy = proxy;
}

HttpProxy httpProxy() {
  std::lock_guard<std::mutex> lock(gConfigMutex);
  return gProxy;
}

void setTlsBackend(TlsBackend backend) { gBackend = backend; }
TlsBackend tlsBackend() { return gBackend; }

std::string lastTlsSession() {
  std::lock_guard<std::mutex> lock(gConfigMutex);
  return gLastSession;
}

void noteTlsSession(const std::string& description) {
  std::lock_guard<std::mutex> lock(gConfigMutex);
  gLastSession = description;
}

std::unique_ptr<Socket> createSocket(bool tls, int fd, std::string& errorMsg,
                                     const SocketTLSOptions& tlsOptions) {
  errorMsg.clear();
  std::unique_ptr<Socket> socket;

  if (!tls) {
    socket = ix::make_unique<Socket>(fd);
  } else {
    // LovitTls always verifies against its own compiled-in roots; a custom CA
    // (the offline tests) or "NONE" can only be honoured by mbedTLS.
    const bool defaultTrust = tlsOptions.caFile.empty() || tlsOptions.isUsingSystemDefaults();
    const TlsBackend backend = gBackend;
    bool useLovit = false;
    if (backend == TlsBackend::Lovit) {
      useLovit = true;
    } else if (backend == TlsBackend::Auto) {
      useLovit = defaultTrust && SocketLovitTls::load();
    }

    if (useLovit) {
      socket = ix::make_unique<SocketLovitTls>(tlsOptions, fd);
    } else {
      SocketTLSOptions options = tlsOptions;
      // mbedTLS cannot read the system store from an app container: "SYSTEM"
      // means the roots LovitTls.dll has compiled in.
      if (options.caFile.empty() || options.isUsingSystemDefaults()) options.caFile = waRootsPem();
      socket = ix::make_unique<SocketMbedTLS>(options, fd);
    }
  }

  if (!socket->init(errorMsg)) socket.reset();
  return socket;
}

}  // namespace ix
