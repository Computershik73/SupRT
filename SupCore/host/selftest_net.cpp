// The self-test's network checks (host/selftest.h), through baileys' wa::net -
// DNS, Winsock, mbedTLS and the packaged cacert.pem, the path phase 1's socket
// takes - split by phase, so a FAIL says where it stopped: tcp (WhatsApp's
// address and port), tls (a handshake and a certificate check against a host
// reachable where WhatsApp is blocked), wa (WhatsApp's WebSocket answering
// 101), osm and osm-connect (where a map tile's time goes: each step, each
// tile on one kept connection, fresh connections one by one). And the call
// codecs (codec), which need baileys as the network ones do.

#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "host/selftest.h"
#include "net/net.h"
#include "net/sockets.h"
#include "voip/codec.h"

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

namespace {

const char *const kOsmHost = "tile.openstreetmap.org";
using Clock = std::chrono::steady_clock;

long long msSince(Clock::time_point t0)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
}

std::string firstIpv4(const char *host)
{
    const std::vector<wa::net::sock::Address> addrs = wa::net::sock::resolve(host, 443, wa::net::sock::Family::V4);
    char ip[32];
    std::snprintf(ip, sizeof ip, "%u.%u.%u.%u", addrs[0].ip[0], addrs[0].ip[1], addrs[0].ip[2], addrs[0].ip[3]);
    return ip;
}

// One 200 response read off a kept connection: its head, then a
// Content-Length body (OSM's tiles always have one). Returns the body's
// size; *ttfb is when its first byte came, *close whether the server ends
// the connection after it.
size_t readTile(wa::net::Stream &s, wa::net::Deadline deadline, Clock::time_point t0, long long *ttfb, bool *close)
{
    std::string buf;
    uint8_t tmp[16384];
    auto more = [&] {
        const size_t n = wa::net::readSome(s, std::span<uint8_t>(tmp, sizeof tmp), deadline);
        if (n == 0) throw std::runtime_error("closed after " + std::to_string(buf.size()) + " B");
        if (*ttfb < 0) *ttfb = msSince(t0);
        buf.append(reinterpret_cast<const char *>(tmp), n);
    };
    size_t headEnd;
    while ((headEnd = buf.find("\r\n\r\n")) == std::string::npos) more();
    std::string head = buf.substr(0, headEnd);
    for (char &c : head) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (head.rfind("http/1.1 200", 0) != 0) throw std::runtime_error(head.substr(0, head.find('\r')));
    *close = head.find("\r\nconnection: close") != std::string::npos;
    const size_t cl = head.find("\r\ncontent-length:");
    if (cl == std::string::npos) throw std::runtime_error("no Content-Length");
    const size_t length = std::stoul(head.substr(cl + 17));
    buf.erase(0, headEnd + 4);
    while (buf.size() < length) more();
    return length;
}

}  // namespace

// Where an OSM tile's time goes (the map's tiles come through baileys'
// client, sup_http_get, and one of three took 17 s on the phone): DNS, TCP to
// the first IPv4, TLS, then ten tiles one after another on that connection -
// each "first byte/whole ms, size" - stopping at the first failure, which
// says how far it got. Ten tiles of a city at zoom 14, 10-40 KB each: a
// connection that stalls past some kilobytes shows it.
std::string checkOsm(const std::filesystem::path &caFile)
{
    Clock::time_point t0 = Clock::now();
    const std::string ip = firstIpv4(kOsmHost);
    std::string out = "dns " + std::to_string(msSince(t0)) + " ms";
    t0 = Clock::now();
    std::unique_ptr<wa::net::Stream> s =
        wa::net::connect(ip, 443, false, wa::net::ConnectOptions(), wa::net::deadlineIn(kDeadlineMs));
    out += ", tcp " + ip + " " + std::to_string(msSince(t0)) + " ms";
    t0 = Clock::now();
    s = wa::net::startTls(std::move(s), kOsmHost, wa::net::resolveTlsCaFile(caFile.string()),
                          wa::net::deadlineIn(kDeadlineMs));
    out += ", tls " + std::to_string(msSince(t0)) + " ms; tiles";
    size_t total = 0;
    try {
        for (int i = 0; i < 10; ++i) {
            const int x = 8298 + i % 5, y = 5636 + i / 5;  // Paris at zoom 14
            t0 = Clock::now();
            const wa::net::Deadline deadline = wa::net::deadlineIn(kDeadlineMs);
            wa::net::writeAll(*s,
                              "GET /14/" + std::to_string(x) + "/" + std::to_string(y) + ".png HTTP/1.1\r\nHost: " +
                                  kOsmHost + "\r\nUser-Agent: Sup-WindowsPhone/0.1\r\nConnection: keep-alive\r\n\r\n",
                              deadline);
            long long ttfb = -1;
            bool close = false;
            const size_t n = readTile(*s, deadline, t0, &ttfb, &close);
            total += n;
            out += " " + std::to_string(ttfb) + "/" + std::to_string(msSince(t0)) + " " + std::to_string(n / 1024) + "K";
            if (close) {
                out += " (server closed)";
                break;
            }
        }
    } catch (const std::exception &e) {
        throw std::runtime_error(out + " - then, " + std::to_string(total / 1024) + " KB into it, " + e.what() +
                                 " at " + std::to_string(msSince(t0)) + " ms");
    }
    return out + "; " + std::to_string(total / 1024) + " KB on one connection";
}

// Why a TLS handshake with OSM can take 8 s on the phone while microsoft.com's
// takes 0.5 s on the same code: four handshakes on fresh connections to the
// same address - OSM's name with the CA check, without it (the check's CPU),
// another Fastly-hosted name without it (a middlebox reading the SNI), and
// OSM's again (chance). Each "tcp+tls ms".
std::string checkOsmTls(const std::filesystem::path &caFile)
{
    const std::string ip = firstIpv4(kOsmHost);
    const std::string ca = wa::net::resolveTlsCaFile(caFile.string());
    struct Try { const char *label, *sni; bool check; };
    const Try tries[] = {{"osm+ca", kOsmHost, true}, {"osm", kOsmHost, false},
                         {"python", "www.python.org", false}, {"osm+ca", kOsmHost, true}};
    std::string out = ip + ":";
    for (const Try &t : tries) {
        Clock::time_point t0 = Clock::now();
        long long tcp = -1;
        try {
            const wa::net::Deadline deadline = wa::net::deadlineIn(kDeadlineMs);
            std::unique_ptr<wa::net::Stream> s = wa::net::connect(ip, 443, false, wa::net::ConnectOptions(), deadline);
            tcp = msSince(t0);
            t0 = Clock::now();
            s = wa::net::startTls(std::move(s), t.sni, t.check ? ca : std::string("NONE"), deadline);
            out += std::string(" ") + t.label + " " + std::to_string(tcp) + "+" + std::to_string(msSince(t0));
        } catch (const std::exception &e) {
            out += std::string(" ") + t.label + " fail" + (tcp < 0 ? "@tcp " : "@tls ") + std::to_string(msSince(t0)) +
                   " (" + e.what() + ")";
        }
    }
    return out + " ms";
}

// Five fresh TCP connections to OSM's first IPv4, each timed: lost SYNs show
// as whole seconds (the phone's WinRT socket took 3.9 and 9.1 s once).
std::string checkOsmConnect()
{
    const std::string ip = firstIpv4(kOsmHost);
    std::string out = ip + ":";
    int failed = 0;
    for (int i = 0; i < 5; ++i) {
        const Clock::time_point t0 = Clock::now();
        try {
            std::unique_ptr<wa::net::Stream> s =
                wa::net::connect(ip, 443, false, wa::net::ConnectOptions(), wa::net::deadlineIn(10000));
            out += " " + std::to_string(msSince(t0));
        } catch (const std::exception &) {
            out += " fail@" + std::to_string(msSince(t0));
            ++failed;
        }
    }
    if (failed == 5) throw std::runtime_error(out);
    return out + " ms";
}

namespace {

// Average ms per 60 ms frame to encode and to decode a 440 Hz tone; "" when the
// build has no such codec (Opus without libopus).
std::string timeCodec(wa::voip::AudioCodec codec, const char *name)
{
    using namespace wa::voip;
    auto enc = makeAudioEncoder(codec);
    auto dec = makeAudioDecoder(codec);
    if (!enc || !dec) return std::string(name) + " n/a";
    const int kFrames = 50;
    std::vector<int16_t> pcm(kAudioFrameSamples), out(kMaxAudioPacketSamples);
    std::vector<uint8_t> packet(kMaxAudioPayload);
    std::chrono::steady_clock::duration encTime{}, decTime{};
    for (int f = 0; f < kFrames; ++f) {
        for (size_t i = 0; i < pcm.size(); ++i)
            pcm[i] = static_cast<int16_t>(8000 * std::sin(2 * 3.14159265 * 440 * double(f * pcm.size() + i) / kAudioSampleRate));
        auto t0 = std::chrono::steady_clock::now();
        const size_t n = enc->encode(pcm, packet);
        auto t1 = std::chrono::steady_clock::now();
        if (n == 0) throw std::runtime_error(std::string(name) + " encode failed");
        dec->decode(std::span<const uint8_t>(packet.data(), n), out);
        auto t2 = std::chrono::steady_clock::now();
        encTime += t1 - t0;
        decTime += t2 - t1;
    }
    auto ms = [&](std::chrono::steady_clock::duration d) {
        return std::chrono::duration<double, std::milli>(d).count() / kFrames;
    };
    char buf[96];
    std::snprintf(buf, sizeof buf, "%s enc %.1f dec %.1f", name, ms(encTime), ms(decTime));
    return buf;
}

}  // namespace

std::string checkCodec()
{
    return timeCodec(wa::voip::AudioCodec::Mlow, "mlow") + ", " + timeCodec(wa::voip::AudioCodec::Opus, "opus") +
           " ms/frame";
}

std::string runSelfTest(const std::filesystem::path &caFile)
{
    std::vector<Check> checks;
    checks.push_back(runCheck("exception", checkException));
    checks.push_back(runCheck("thread", checkThread));
    checks.push_back(runCheck("entropy", checkEntropy));
    checks.push_back(runCheck("tcp", checkTcp));
    checks.push_back(runCheck("tls", [&caFile] { return checkTls(caFile); }));
    checks.push_back(runCheck("wa", [&caFile] { return checkWhatsApp(caFile); }));
    checks.push_back(runCheck("osm", [&caFile] { return checkOsm(caFile); }));
    checks.push_back(runCheck("osm-connect", checkOsmConnect));
    checks.push_back(runCheck("osm-tls", [&caFile] { return checkOsmTls(caFile); }));
    checks.push_back(runCheck("codec", checkCodec));
    return formatReport(checks);
}

}  // namespace sup::host
