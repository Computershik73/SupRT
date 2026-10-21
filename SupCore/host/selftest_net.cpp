// The self-test's network checks (host/selftest.h), through baileys' wa::net -
// DNS, Winsock, mbedTLS and the packaged cacert.pem, the path phase 1's socket
// takes - split by phase, so a FAIL says where it stopped: tcp (WhatsApp's
// address and port), tls (a handshake and a certificate check against a host
// reachable where WhatsApp is blocked), wa (WhatsApp's WebSocket answering
// 101). select-x is a temporary probe of the emulator's Winsock provider.

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "host/selftest.h"
#include "net/net.h"

namespace sup::host {
namespace {

const char *const kWaHost = "web.whatsapp.com";
const char *const kTlsHost = "www.microsoft.com";
const int kDeadlineMs = 15000;

// Sends request, returns the response's status line.
std::string statusLine(wa::net::Stream &stream, const std::string &request, wa::net::Deadline deadline)
{
    wa::net::writeAll(stream, request, deadline);
    std::string head;
    uint8_t buf[256];
    while (head.find("\r\n") == std::string::npos) {
        if (head.size() > 1024)
            throw std::runtime_error("no status line");
        size_t n = wa::net::readSome(stream, std::span<uint8_t>(buf, sizeof buf), deadline);
        if (n == 0)
            throw std::runtime_error("closed before the status line");
        head.append(reinterpret_cast<const char *>(buf), n);
    }
    return head.substr(0, head.find("\r\n"));
}

std::string selectResult(int rc)
{
    char text[48];
    std::snprintf(text, sizeof text, "rc %d err %d", rc, rc < 0 ? WSAGetLastError() : 0);
    return text;
}

}  // namespace

std::string checkTcp()
{
    auto stream = wa::net::connect(kWaHost, 443, false, wa::net::ConnectOptions(), wa::net::deadlineIn(kDeadlineMs));
    return std::string("connected to ") + kWaHost + ":443";
}

std::string checkTls(const std::filesystem::path &caFile)
{
    wa::net::Deadline deadline = wa::net::deadlineIn(kDeadlineMs);
    wa::net::ConnectOptions opts;
    opts.tlsCaFile = caFile.string();
    auto stream = wa::net::connect(kTlsHost, 443, true, opts, deadline);
    std::string status = statusLine(*stream,
                                    std::string("HEAD / HTTP/1.1\r\nHost: ") + kTlsHost + "\r\nConnection: close\r\n\r\n",
                                    deadline);
    if (status.rfind("HTTP/1.", 0) != 0)
        throw std::runtime_error(status);
    return std::string(kTlsHost) + ": " + status;
}

std::string checkWhatsApp(const std::filesystem::path &caFile)
{
    wa::net::Deadline deadline = wa::net::deadlineIn(kDeadlineMs);
    wa::net::ConnectOptions opts;
    opts.tlsCaFile = caFile.string();
    auto stream = wa::net::connect(kWaHost, 443, true, opts, deadline);
    // The key is RFC 6455's sample nonce: the server does not check that it is
    // random, and nothing here reads the WebSocket afterwards.
    std::string status = statusLine(*stream,
                                    std::string("GET /ws/chat HTTP/1.1\r\n"
                                                "Host: ") + kWaHost + "\r\n"
                                    "Upgrade: websocket\r\n"
                                    "Connection: Upgrade\r\n"
                                    "Sec-WebSocket-Version: 13\r\n"
                                    "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                                    "Origin: https://web.whatsapp.com\r\n"
                                    "\r\n",
                                    deadline);
    if (status.rfind("HTTP/1.1 101", 0) != 0)
        throw std::runtime_error(status);
    return status;
}

// A temporary experiment: the emulator's Winsock provider
// (XdeWSP.dll) answered baileys' select() with WSAEINVAL. Does it refuse a
// socket in exceptfds, which baileys sets to see a failed connect on NT 6.3?
std::string checkSelectModes()
{
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    addrinfo hints = {};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo *ai = nullptr;
    if (getaddrinfo(kTlsHost, "443", &hints, &ai) != 0 || !ai)
        throw std::runtime_error("getaddrinfo " + std::to_string(WSAGetLastError()));
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    u_long on = 1;
    ioctlsocket(s, FIONBIO, &on);
    int rc = connect(s, ai->ai_addr, static_cast<int>(ai->ai_addrlen));
    std::string out = "connect " + selectResult(rc);
    freeaddrinfo(ai);

    fd_set w, e;
    timeval tv = {3, 0};
    FD_ZERO(&w);
    FD_SET(s, &w);
    out += "; w " + selectResult(select(0, nullptr, &w, nullptr, &tv));
    FD_ZERO(&w);
    FD_ZERO(&e);
    FD_SET(s, &w);
    FD_SET(s, &e);
    out += "; we " + selectResult(select(0, nullptr, &w, &e, &tv));
    closesocket(s);
    return out;
}

std::string runSelfTest(const std::filesystem::path &caFile)
{
    std::vector<Check> checks;
    checks.push_back(runCheck("exception", checkException));
    checks.push_back(runCheck("thread", checkThread));
    checks.push_back(runCheck("entropy", checkEntropy));
    checks.push_back(runCheck("select-x", checkSelectModes));
    checks.push_back(runCheck("tcp", checkTcp));
    checks.push_back(runCheck("tls", [&caFile] { return checkTls(caFile); }));
    checks.push_back(runCheck("wa", [&caFile] { return checkWhatsApp(caFile); }));
    return formatReport(checks);
}

}  // namespace sup::host
