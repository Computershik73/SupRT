// Network settings of WaCore and how BaileysCPP's net layer (wa::net in
// third_party/BaileysCPP/src/net) gets them: the proxy for every connection
// (wa_set_proxy_url / wa_set_proxy), the TLS stack (wa_set_tls_backend:
// LovitTls.dll or the built-in mbedTLS) and the embedded trust anchors.
//
// Replaces native/ix (IXWebSocket's socket factory): BaileysCPP no longer
// uses IXWebSocket, it connects through wa::net::connect.
#pragma once

#include <memory>
#include <string>

#include "net/net.h"

namespace wacore::net {

enum class TlsBackend {
  Auto = 0,     // LovitTls.dll when it can be loaded, otherwise mbedTLS
  Lovit = 1,    // LovitTls.dll only (connections fail without it)
  MbedTls = 2,  // the built-in mbedTLS
};

// Once per process, before the first connection (Client's constructor calls
// it; repeated calls do nothing): the embedded roots become the CA bundle
// behind an empty tlsCaFile, and LovitTls the TLS provider.
void installNetworking();

// The proxy for every connection as a URL, "" = direct: http:// https://
// (CONNECT, to the proxy in clear / over TLS), socks5:// socks5h:// socks4://
// socks4a://, with user:password@ (percent-encoded) when it needs them. Read
// at each connection: a change applies from the next one.
void setProxyUrl(std::string url);
[[nodiscard]] std::string proxyUrl();
// proxyUrl(), but "" when the target's host is a loopback address (a local
// test server), as native/ix/IXSocketConnect.cpp did.
[[nodiscard]] std::string proxyFor(const std::string& targetUrl);
// scheme://host:port of the proxy, without credentials ("" = direct).
[[nodiscard]] std::string proxyDisplay();
// Throws wa::net::NetError for a URL wa::net::connect would refuse as a proxy.
void checkProxyUrl(const std::string& url);
// The wa_set_proxy form as a URL; "" when host is empty or port is out of range.
[[nodiscard]] std::string makeProxyUrl(const std::string& scheme, const std::string& host, int port,
                                       const std::string& user, const std::string& password);

void setTlsBackend(TlsBackend backend);
[[nodiscard]] TlsBackend tlsBackend();

// LovitTls.dll loaded and its roots in place.
[[nodiscard]] bool lovitTlsAvailable();
// What LovitTls negotiated last: "LovitTls TLSv1.2 ECDHE-RSA-AES128-GCM-SHA256",
// "" before the first handshake.
[[nodiscard]] std::string lastTlsSession();
void noteTlsSession(const std::string& description);

// The roots LovitTls.dll has compiled in, as PEM text (wa_roots_pem.h): what
// an empty tlsCaFile resolves to, and how the provider tells "our roots"
// from a custom CA.
[[nodiscard]] const std::string& embeddedRootsPem();

// The wa::net::TlsProvider (lovit_tls_stream.cpp), installed by installNetworking().
[[nodiscard]] std::unique_ptr<wa::net::Stream> lovitTlsProvider(wa::net::Stream& inner, const std::string& host,
                                                                const std::string& caFile,
                                                                wa::net::Deadline deadline);

}  // namespace wacore::net
