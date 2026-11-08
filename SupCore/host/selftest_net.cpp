// The self-test's network checks (host/selftest.h), through baileys' wa::net -
// DNS, Winsock, mbedTLS and the packaged cacert.pem, the path phase 1's socket
// takes - split by phase, so a FAIL says where it stopped: tcp (WhatsApp's
// address and port), tls (a handshake and a certificate check against a host
// reachable where WhatsApp is blocked), wa (WhatsApp's WebSocket answering
// 101). And the call codecs (codec), which need baileys as the network ones do.

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "host/selftest.h"
#include "net/net.h"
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
    checks.push_back(runCheck("codec", checkCodec));
    return formatReport(checks);
}

}  // namespace sup::host
