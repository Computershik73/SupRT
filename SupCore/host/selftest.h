#pragma once

// The core's self-test (wire SelfTest): phase 0's on-device checks (spec §15,
// §16), kept as a diagnostic because the emulator and the phone differ - the
// emulator's loader refused images the phone took. Each check proves one thing
// phase 1 stands on:
//   exception  libc++/libunwind throw and catch inside this DLL
//   thread     std::thread over Win32 threads (winpthreads, static)
//   entropy    BCryptGenRandom, mbedTLS's entropy source on Windows
//   tcp        DNS + Winsock up to web.whatsapp.com:443
//   tls        mbedTLS + cacert.pem: a handshake and a certificate check
//              with a host reachable where WhatsApp is blocked
//   wa         WhatsApp's WebSocket answering 101
//   osm        where an OSM tile's time goes: DNS, TCP, TLS, then ten tiles
//              on that one connection, each first byte / whole / size (the
//              map's tiles come by sup_http_get; one took 17 s on the phone)
//   osm-connect five fresh TCP connections to OSM, each timed (lost SYNs)
//   osm-tls    four handshakes with OSM's address: its name with and without
//              the CA check, another Fastly name, its name again (where a
//              handshake's 8 s on the phone go: CPU, the SNI, chance)
//   codec      MLow and Opus encode + decode CPU per 60 ms call frame: whether
//              this phone keeps up with a call's codec (voip spec §6, P5)
// The network ones go through baileys' own wa::net, the path phase 1 uses.
// A check returns its detail or throws; runCheck turns either into a line, so
// nothing escapes the thread that runs them. The network check lives in
// selftest_net.cpp, with runSelfTest: the host tests build selftest.cpp
// without baileys-cpp.

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace sup::host {

struct Check {
    std::string name;
    bool ok = false;
    std::string detail;
};

// ok when fn returns (its string is the detail); a throw is a FAIL with what()
// as the detail. Either way the detail ends with " (N ms)".
Check runCheck(const std::string &name, const std::function<std::string()> &fn);

std::string checkException();
std::string checkThread();
std::string checkEntropy();
// selftest_net.cpp
std::string checkTcp();
std::string checkTls(const std::filesystem::path &caFile);
std::string checkWhatsApp(const std::filesystem::path &caFile);
std::string checkOsm(const std::filesystem::path &caFile);
std::string checkOsmConnect();
std::string checkOsmTls(const std::filesystem::path &caFile);
// "mlow enc 4.2 dec 1.1, opus enc 3.0 dec 0.9 ms/frame"; throws when a codec fails.
std::string checkCodec();

// "<name> ok <detail>\n" or "<name> FAIL <detail>\n", one line per check.
std::string formatReport(const std::vector<Check> &checks);

// Every check above in order, formatted (selftest_net.cpp). Blocks for up to
// three network deadlines (15 s each), osm's (15 s a step) and osm-connect's
// (10 s a connection), plus name resolution, which wa::net does
// not bound (getaddrinfo; seconds on a network with a dead DNS server): never
// on the dispatch thread.
std::string runSelfTest(const std::filesystem::path &caFile);

}  // namespace sup::host
