// TLS through LovitTls.dll (Lovit-WP's own OpenSSL build with compiled-in
// roots) as the TLS provider of BaileysCPP's net layer
// (wa::net::setTlsProvider, installed by installNetworking()).
//
// wa::net::connect makes the TCP connection (DNS, cancellation, the proxy:
// HTTP CONNECT, SOCKS4/5) and calls startTls, which offers the stream here
// before mbedTLS. A plain TCP stream gives its socket up (Stream::releaseFd)
// and LovitTls does the handshake and the records over it; from then on
// lovit_tls_close is what closes the socket, exactly once. Declined (the
// stream goes to mbedTLS): the mbedTLS backend, a custom CA bundle, no DLL,
// and TLS inside TLS (wss:// through an https:// proxy).
//
// LovitTls.dll is a separate DLL on purpose: on Windows Phone 8.1 it is built
// with VS2013 against the phone's msvcr120_app and OpenSSL 1.0.2, while this
// code is C++20 with a static CRT. Only a C API crosses between the two, and
// it is loaded at run time: the x86 phone emulator has no OpenSSL build and
// so no LovitTls.dll.
#include "net/net.h"
#include "net/sockets.h"  // winsock2.h, before windows.h

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <type_traits>

#include "net_config.h"

namespace wacore::net {

namespace {

namespace wn = wa::net;

// lovit_tls.h through function pointers.
struct LovitApi {
  // Every LovitTls.dll of ours has these (lovit_tls_attach is not in
  // Lovit's own build: without it the DLL is some other LovitTls).
  int(__cdecl* prepare)(void) = nullptr;
  void*(__cdecl* attach)(unsigned long long sock, const char* host, int timeoutMs) = nullptr;
  int(__cdecl* read)(void* h, unsigned char* buf, int len, int timeoutMs) = nullptr;
  int(__cdecl* write)(void* h, const unsigned char* buf, int len) = nullptr;
  void(__cdecl* close)(void* h) = nullptr;
  int(__cdecl* error)(void* h, char* buf, int len) = nullptr;
  int(__cdecl* session)(void* h, char* buf, int len) = nullptr;
  // The calls without waiting (lovit_tls_begin & co.). A DLL from before
  // them still works, through the blocking calls above.
  void*(__cdecl* begin)(unsigned long long sock, const char* host) = nullptr;
  int(__cdecl* handshake)(void* h) = nullptr;
  int(__cdecl* readSome)(void* h, unsigned char* buf, int len) = nullptr;
  int(__cdecl* writeSome)(void* h, const unsigned char* buf, int len) = nullptr;
  int(__cdecl* pending)(void* h) = nullptr;
  bool ok = false;           // loaded, and lovit_tls_prepare found its roots
  bool nonBlocking = false;  // all five calls without waiting are there
};

constexpr int kLovitClosed = 0;
constexpr int kLovitTimeout = -2;
constexpr int kLovitWantRead = -3;
constexpr int kLovitWantWrite = -4;
// The largest TLS record payload: one SSL_read never returns more, and one
// SSL_write of this much is a single record.
constexpr size_t kRecord = 16 * 1024;

const LovitApi& api() {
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
    if (!get(a.prepare, "lovit_tls_prepare") || !get(a.attach, "lovit_tls_attach") ||
        !get(a.read, "lovit_tls_read") || !get(a.write, "lovit_tls_write") || !get(a.close, "lovit_tls_close") ||
        !get(a.error, "lovit_tls_error") || !get(a.session, "lovit_tls_session"))
      return;
    a.nonBlocking = get(a.begin, "lovit_tls_begin") && get(a.handshake, "lovit_tls_handshake") &&
                    get(a.readSome, "lovit_tls_read_some") && get(a.writeSome, "lovit_tls_write_some") &&
                    get(a.pending, "lovit_tls_pending");
    a.ok = a.prepare() > 0;  // the number of compiled-in roots
  });
  return a;
}

// lovit_tls_error: the connection's last error, or (h == nullptr) the last
// failed open/attach/begin.
std::string lovitError(void* h) {
  char buf[256] = {};
  api().error(h, buf, sizeof buf);
  return buf;
}

int msLeft(wn::Deadline deadline) {
  const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - wn::Clock::now()).count();
  return static_cast<int>(std::clamp<long long>(ms, 0, INT_MAX));
}

// net/sockets.h keeps a SOCKET as an int; back to the SOCKET LovitTls wants,
// as net/sockets.cpp does it.
unsigned long long socketArg(int fd) {
  return static_cast<unsigned long long>(static_cast<SOCKET>(static_cast<unsigned int>(fd)));
}

// One TLS session over LovitTls. It owns the socket from the moment the TCP
// stream gave it up: itself while there is no LovitTls handle, LovitTls
// (lovit_tls_close) once there is one.
//
// Not thread-safe, like every net::Stream: the WebSocket client calls it
// under its I/O mutex, an HTTP request from its one thread.
class LovitTlsStream final : public wn::Stream {
 public:
  LovitTlsStream() = default;
  LovitTlsStream(const LovitTlsStream&) = delete;
  LovitTlsStream& operator=(const LovitTlsStream&) = delete;

  ~LovitTlsStream() override {
    if (h_) api().close(h_);    // shuts the socket down and closes it
    else wn::sock::close(fd_);  // no handle yet: still ours (close(-1) does nothing)
  }

  // Takes the socket of a plain TCP stream with nothing buffered; false, and
  // `inner` untouched, for any other stream.
  bool adopt(wn::Stream& inner) noexcept {
    if (inner.hasPending()) return false;  // bytes LovitTls would never see
    fd_ = inner.releaseFd();
    return fd_ >= 0;
  }

  // The handshake with `host` (SNI and the name check: LovitTls). Throws
  // NetError; the destructor then closes the socket.
  void handshake(const std::string& host, wn::Deadline deadline) {
    const LovitApi& a = api();
    if (a.nonBlocking) {
      h_ = a.begin(socketArg(fd_), host.c_str());
      if (!h_) throw wn::NetError("TLS with " + host + " failed: " + lovitError(nullptr));
      for (;;) {
        const int rc = a.handshake(h_);
        if (rc == 1) break;
        if (rc != kLovitWantRead && rc != kLovitWantWrite)
          throw wn::NetError("TLS handshake with " + host + " failed: " + lovitError(h_));
        // waitFd also watches the thread's net::CancelScope: WsClient::close()
        // aborts the handshake at once instead of waiting it out.
        if (!wn::waitFd(fd_, rc == kLovitWantWrite, deadline))
          throw wn::NetError("TLS handshake with " + host + " timed out");
      }
    } else {
      // A DLL without the calls without waiting: one blocking call with its
      // own wait (no cancellation, as with IXWebSocket).
      const int ms = msLeft(deadline);
      if (ms <= 0) throw wn::NetError("TLS handshake with " + host + " timed out");
      h_ = a.attach(socketArg(fd_), host.c_str(), ms);  // on failure the socket stays ours
      if (!h_) throw wn::NetError("TLS handshake with " + host + " failed: " + lovitError(nullptr));
    }
    char session[128] = {};
    a.session(h_, session, sizeof session);
    noteTlsSession(std::string("LovitTls ") + session);
  }

  wn::IoResult read(std::span<uint8_t> buf) override {
    if (buf.empty()) return {0, wn::Io::Ok};
    if (stagedOff_ < stagedLen_) return takeStaged(buf);
    const LovitApi& a = api();
    // Without lovit_tls_pending nothing may stay behind inside OpenSSL, where
    // hasPending() cannot see it: a buffer smaller than a record reads the
    // whole record into stage_ and hands it out from there.
    const bool viaStage = !a.nonBlocking && buf.size() < kRecord;
    if (viaStage && !stage_) stage_ = std::make_unique<uint8_t[]>(kRecord);
    uint8_t* dst = viaStage ? stage_.get() : buf.data();
    const int len = viaStage ? static_cast<int>(kRecord) : static_cast<int>(std::min<size_t>(buf.size(), INT_MAX));
    const int n = a.nonBlocking ? a.readSome(h_, dst, len) : a.read(h_, dst, len, 0);  // 0 ms: no waiting
    if (n > 0) {
      if (!viaStage) return {static_cast<size_t>(n), wn::Io::Ok};
      stagedOff_ = 0;
      stagedLen_ = static_cast<size_t>(n);
      return takeStaged(buf);
    }
    switch (n) {
      case kLovitClosed:
        return {0, wn::Io::Eof};
      case kLovitTimeout:  // lovit_tls_read: nothing yet (it does not say read or write)
      case kLovitWantRead:
        return {0, wn::Io::WantRead};
      case kLovitWantWrite:
        return {0, wn::Io::WantWrite};
      default:
        throw wn::NetError("TLS read failed: " + lovitError(h_));
    }
  }

  wn::IoResult write(std::span<const uint8_t> data) override {
    if (data.empty()) return {0, wn::Io::Ok};
    const LovitApi& a = api();
    if (a.nonBlocking) {
      // After WANT_*, OpenSSL holds the encrypted record and wants the same
      // write again: the same bytes (net::Stream's contract: the caller
      // restarts at the same offset; the buffer may have moved, which
      // SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER allows) and the same length.
      const size_t len = pendingLen_ ? pendingLen_ : std::min(data.size(), kRecord);
      if (len > data.size()) throw wn::NetError("TLS write retried with fewer bytes");
      const int n = a.writeSome(h_, data.data(), static_cast<int>(len));
      if (n > 0) {
        pendingLen_ = 0;
        return {static_cast<size_t>(n), wn::Io::Ok};
      }
      if (n == kLovitWantRead || n == kLovitWantWrite) {
        pendingLen_ = len;
        return {0, n == kLovitWantRead ? wn::Io::WantRead : wn::Io::WantWrite};
      }
      throw wn::NetError("TLS write failed: " + lovitError(h_));
    }
    // lovit_tls_write waits until all of it is sent: call it only when the
    // socket takes data now, one record at a time, so that it (almost) never
    // waits. A poll error goes on to the write, which reports it.
    wn::sock::PollFd p{fd_, wn::sock::kWritable, 0};
    if (wn::sock::poll(&p, 1, 0) == 0) return {0, wn::Io::WantWrite};
    const int n = a.write(h_, data.data(), static_cast<int>(std::min(data.size(), kRecord)));
    if (n > 0) return {static_cast<size_t>(n), wn::Io::Ok};
    throw wn::NetError("TLS write failed: " + lovitError(h_));
  }

  bool hasPending() const noexcept override {
    if (stagedOff_ < stagedLen_) return true;
    const LovitApi& a = api();
    return a.nonBlocking && h_ && a.pending(h_) > 0;
  }

  int fd() const noexcept override { return fd_; }
  // releaseFd(): the default, -1. The socket is LovitTls's; TLS over this
  // stream (an https:// proxy's tunnel) goes to mbedTLS.

 private:
  wn::IoResult takeStaged(std::span<uint8_t> buf) {
    const size_t n = std::min(buf.size(), stagedLen_ - stagedOff_);
    std::memcpy(buf.data(), stage_.get() + stagedOff_, n);
    stagedOff_ += n;
    if (stagedOff_ == stagedLen_) stagedOff_ = stagedLen_ = 0;
    return {n, wn::Io::Ok};
  }

  void* h_ = nullptr;  // lovit_tls handle; owns the socket once set
  int fd_ = -1;        // the socket: polled by the caller (fd()), closed by us while h_ is null
  size_t pendingLen_ = 0;             // length of a record OpenSSL still has to flush
  std::unique_ptr<uint8_t[]> stage_;  // one whole record (older DLL, small reads)
  size_t stagedOff_ = 0, stagedLen_ = 0;
};

}  // namespace

std::unique_ptr<wa::net::Stream> lovitTlsProvider(wa::net::Stream& inner, const std::string& host,
                                                  const std::string& caFile, wa::net::Deadline deadline) {
  const TlsBackend backend = tlsBackend();
  if (backend == TlsBackend::MbedTls) return nullptr;
  // LovitTls verifies against its compiled-in roots only (the set of
  // embeddedRootsPem()): a custom CA bundle (the offline tests) or "NONE" is
  // mbedTLS's job - unless LovitTls is forced, as before.
  if (backend == TlsBackend::Auto && caFile != embeddedRootsPem()) return nullptr;
  if (!api().ok) {
    if (backend == TlsBackend::Lovit) throw wa::net::NetError("LovitTls.dll is not available");
    return nullptr;
  }
  // An IP address (an https:// proxy given by IP): LovitTls checks the host
  // as a DNS name (X509_VERIFY_PARAM_set1_host) and sends it as SNI, so a
  // certificate with only an IP SAN fails there. mbedTLS sends no SNI for an
  // IP and checks the IP SAN: it takes these, unless LovitTls is forced.
  if (backend == TlsBackend::Auto) {
    in6_addr a6;
    in_addr a4;
    if (inet_pton(AF_INET, host.c_str(), &a4) == 1 || inet_pton(AF_INET6, host.c_str(), &a6) == 1) return nullptr;
  }
  auto s = std::make_unique<LovitTlsStream>();  // first: nothing may throw once the socket is taken
  // Only a plain TCP stream gives its socket away. TLS inside TLS (wss://
  // through an https:// proxy) stays with mbedTLS even when LovitTls is
  // forced: LovitTls needs a socket, not a stream.
  if (!s->adopt(inner)) return nullptr;
  s->handshake(host, deadline);
  return s;
}

bool lovitTlsAvailable() { return api().ok; }

}  // namespace wacore::net
