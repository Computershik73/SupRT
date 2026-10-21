// The self-test's network check (host/selftest.h): a WebSocket upgrade to
// WhatsApp's chat endpoint through baileys' wa::net - DNS, Winsock, mbedTLS
// and the packaged cacert.pem, the path phase 1's socket takes. 101 means the
// whole stack works; the handshake goes no further.

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "host/selftest.h"
#include "net/net.h"

namespace sup::host {

std::string checkTls(const std::filesystem::path &caFile)
{
    wa::net::Deadline deadline = wa::net::deadlineIn(15000);
    wa::net::ConnectOptions opts;
    opts.tlsCaFile = caFile.string();
    auto stream = wa::net::connect("web.whatsapp.com", 443, true, opts, deadline);
    // The key is RFC 6455's sample nonce: the server does not check that it is
    // random, and nothing here reads the WebSocket afterwards.
    wa::net::writeAll(*stream,
                      "GET /ws/chat HTTP/1.1\r\n"
                      "Host: web.whatsapp.com\r\n"
                      "Upgrade: websocket\r\n"
                      "Connection: Upgrade\r\n"
                      "Sec-WebSocket-Version: 13\r\n"
                      "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                      "Origin: https://web.whatsapp.com\r\n"
                      "\r\n",
                      deadline);
    std::string head;
    uint8_t buf[256];
    while (head.find("\r\n") == std::string::npos) {
        if (head.size() > 1024)
            throw std::runtime_error("no status line");
        size_t n = wa::net::readSome(*stream, std::span<uint8_t>(buf, sizeof buf), deadline);
        if (n == 0)
            throw std::runtime_error("closed before the status line");
        head.append(reinterpret_cast<const char *>(buf), n);
    }
    std::string status = head.substr(0, head.find("\r\n"));
    if (status.rfind("HTTP/1.1 101", 0) != 0)
        throw std::runtime_error(status);
    return status;
}

std::string runSelfTest(const std::filesystem::path &caFile)
{
    std::vector<Check> checks;
    checks.push_back(runCheck("exception", checkException));
    checks.push_back(runCheck("thread", checkThread));
    checks.push_back(runCheck("entropy", checkEntropy));
    checks.push_back(runCheck("tls", [&caFile] { return checkTls(caFile); }));
    return formatReport(checks);
}

}  // namespace sup::host
