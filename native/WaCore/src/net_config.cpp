#include "net_config.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <iterator>
#include <mutex>

#include "threading_alt.h"  // native/mbedtls: wa_mbedtls_threading_init
#include "utils/http.h"     // closeIdleConnections
#include "wa_roots_pem.h"

namespace wacore::net {

namespace {

// mbedTLS's locks (MBEDTLS_THREADING_ALT) before anything can use mbedTLS:
// while WaCore.dll loads.
const bool kMbedTlsThreads = (wa_mbedtls_threading_init(), true);

std::mutex gMutex;
std::string gProxyUrl;     // "" = direct
std::string gLastSession;  // noteTlsSession
std::atomic<TlsBackend> gBackend{TlsBackend::Auto};

bool isLoopback(const std::string& host) {
  return host == "localhost" || host == "::1" || host.rfind("127.", 0) == 0;
}

// RFC 3986 unreserved characters stay, everything else becomes %XX:
// wa::net::parseUrl percent-decodes user and password.
std::string percentEncode(const std::string& s) {
  static const char kHex[] = "0123456789ABCDEF";
  std::string out;
  for (const char ch : s) {
    const auto c = static_cast<unsigned char>(ch);
    if (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') {
      out += ch;
    } else {
      out += '%';
      out += kHex[c >> 4];
      out += kHex[c & 15];
    }
  }
  return out;
}

}  // namespace

void installNetworking() {
  static std::once_flag once;
  std::call_once(once, [] {
    // Winsock needs nothing from us: wa::net::sock::startup() runs
    // WSAStartup on the first socket or name lookup.
    //
    // An empty tlsCaFile (Config, HttpOptions, MediaDownloadOptions, the
    // version fetch) = the embedded roots: PEM text for mbedTLS, and the set
    // LovitTls.dll has compiled in. This is what "SYSTEM" meant with
    // IXWebSocket.
    wa::net::setDefaultTlsCaFile(embeddedRootsPem());
    wa::net::setTlsProvider(&lovitTlsProvider);
  });
}

const std::string& embeddedRootsPem() {
  static const std::string pem = waRootsPem();
  return pem;
}

void setProxyUrl(std::string url) {
  {
    std::lock_guard<std::mutex> lk(gMutex);
    gProxyUrl = std::move(url);
  }
  // actions: the HTTP connections kept for reuse went through the old proxy.
  wa::utils::closeIdleConnections();
}

std::string proxyUrl() {
  std::lock_guard<std::mutex> lk(gMutex);
  return gProxyUrl;
}

std::string proxyFor(const std::string& targetUrl) {
  std::string proxy = proxyUrl();
  if (proxy.empty()) return proxy;
  try {
    if (isLoopback(wa::net::parseUrl(targetUrl).host)) return {};
  } catch (const wa::net::NetError&) {
    // not a URL: the request itself reports that
  }
  return proxy;
}

std::string proxyDisplay() {
  const std::string p = proxyUrl();
  if (p.empty()) return p;
  try {
    const wa::net::Url u = wa::net::parseUrl(p);
    const std::string host = u.host.find(':') != std::string::npos ? "[" + u.host + "]" : u.host;
    return u.scheme + "://" + host + ":" + std::to_string(u.port);
  } catch (const wa::net::NetError&) {
    return "invalid";
  }
}

void checkProxyUrl(const std::string& url) {
  const wa::net::Url u = wa::net::parseUrl(url);  // throws NetError
  static const char* const kSchemes[] = {"http", "https", "socks", "socks5", "socks5h", "socks4", "socks4a"};
  if (std::find(std::begin(kSchemes), std::end(kSchemes), u.scheme) == std::end(kSchemes))
    throw wa::net::NetError("unsupported proxy scheme: " + u.scheme);
}

std::string makeProxyUrl(const std::string& scheme, const std::string& host, int port, const std::string& user,
                         const std::string& password) {
  if (host.empty() || port <= 0 || port > 65535) return {};
  std::string url = scheme + "://";
  if (!user.empty() || !password.empty()) {
    url += percentEncode(user);
    if (!password.empty()) url += ":" + percentEncode(password);
    url += "@";
  }
  const bool v6 = host.find(':') != std::string::npos && host.front() != '[';
  url += v6 ? "[" + host + "]" : host;
  return url + ":" + std::to_string(port);
}

void setTlsBackend(TlsBackend backend) {
  gBackend = backend;
  // actions: the kept connections are the other TLS stack's.
  wa::utils::closeIdleConnections();
}
TlsBackend tlsBackend() { return gBackend; }

std::string lastTlsSession() {
  std::lock_guard<std::mutex> lk(gMutex);
  return gLastSession;
}

void noteTlsSession(const std::string& description) {
  std::lock_guard<std::mutex> lk(gMutex);
  gLastSession = description;
}

}  // namespace wacore::net
