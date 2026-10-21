#pragma once

// The core's self-test (wire SelfTest): phase 0's on-device checks (spec §15,
// §16), kept as a diagnostic because the emulator and the phone differ - the
// emulator's loader refused images the phone took. Each check proves one thing
// phase 1 stands on:
//   exception  libc++/libunwind throw and catch inside this DLL
//   thread     std::thread over Win32 threads (winpthreads, static)
//   entropy    BCryptGenRandom, mbedTLS's entropy source on Windows
//   tls        DNS + Winsock + mbedTLS + cacert.pem up to web.whatsapp.com:
//              baileys' own wa::net, so the path is the one phase 1 uses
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
std::string checkTls(const std::filesystem::path &caFile);  // selftest_net.cpp

// "<name> ok <detail>\n" or "<name> FAIL <detail>\n", one line per check.
std::string formatReport(const std::vector<Check> &checks);

// Every check above in order, formatted (selftest_net.cpp). Blocks for the
// TLS deadline (15 s) plus name resolution, which wa::net does not bound
// (getaddrinfo; seconds on a network with a dead DNS server): never on the
// dispatch thread.
std::string runSelfTest(const std::filesystem::path &caFile);

}  // namespace sup::host
