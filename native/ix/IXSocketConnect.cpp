/*
 *  IXSocketConnect.cpp
 *  Author: Benjamin Sergeant
 *  Copyright (c) 2018 Machine Zone, Inc. All rights reserved.
 *
 *  Taken from IXWebSocket 11.4.5 for the WhatsApp client, with one addition:
 *  an HTTP proxy (ix::setHttpProxy). When one is set, the TCP connection goes
 *  to the proxy and a CONNECT tunnel is opened to the real host; TLS (LovitTls
 *  or mbedTLS) then runs through the tunnel as if connected directly. Where
 *  WhatsApp is blocked this is the only way the app reaches it at all.
 */

#include "IXSocketConnect.h"

#include "IXBase64.h"
#include "IXDNSLookup.h"
#include "IXNetConfig.h"
#include "IXNetSystem.h"
#include "IXSelectInterrupt.h"
#include "IXSocket.h"
#include "IXUniquePtr.h"
#include <chrono>
#include <fcntl.h>
#include <string.h>
#include <sys/types.h>

#include <ixwebsocket/IXSelectInterruptFactory.h>

namespace ix
{
    namespace
    {
        constexpr int kProxyHandshakeTimeoutMs = 20000;

        bool isLoopback(const std::string& host)
        {
            return host == "localhost" || host == "127.0.0.1" || host == "::1" || host == "[::1]";
        }

        // Waits for the socket (read or write), honouring cancellation.
        bool waitFor(int fd,
                     bool readyToRead,
                     std::chrono::steady_clock::time_point deadline,
                     const CancellationRequest& isCancellationRequested,
                     std::string& errMsg)
        {
            for (;;)
            {
                if (isCancellationRequested && isCancellationRequested())
                {
                    errMsg = "Cancelled";
                    return false;
                }
                if (std::chrono::steady_clock::now() >= deadline)
                {
                    errMsg = "Proxy did not answer in time";
                    return false;
                }
                PollResultType r = Socket::poll(readyToRead, 50, fd, nullptr);
                if (r == PollResultType::Timeout) continue;
                if (r == PollResultType::Error)
                {
                    errMsg = "Proxy connection error";
                    return false;
                }
                return true;
            }
        }

        // CONNECT host:port through the proxy on an already connected socket.
        bool openTunnel(int fd,
                        const std::string& host,
                        int port,
                        const HttpProxy& proxy,
                        std::string& errMsg,
                        const CancellationRequest& isCancellationRequested)
        {
            const auto deadline =
                std::chrono::steady_clock::now() + std::chrono::milliseconds(kProxyHandshakeTimeoutMs);
            const std::string authority = (host.find(':') != std::string::npos ? "[" + host + "]" : host) +
                                          ":" + std::to_string(port);

            std::string request = "CONNECT " + authority + " HTTP/1.1\r\nHost: " + authority + "\r\n";
            if (!proxy.user.empty())
            {
                request += "Proxy-Authorization: Basic " +
                           macaron::Base64::Encode(proxy.user + ":" + proxy.password) + "\r\n";
            }
            request += "\r\n";

            size_t sent = 0;
            while (sent < request.size())
            {
                int n = ::send(fd, request.data() + sent, (int) (request.size() - sent), 0);
                if (n > 0)
                {
                    sent += n;
                    continue;
                }
                if (n < 0 && Socket::isWaitNeeded())
                {
                    if (!waitFor(fd, false, deadline, isCancellationRequested, errMsg)) return false;
                    continue;
                }
                errMsg = "Proxy connection closed while sending CONNECT";
                return false;
            }

            // Byte by byte up to the blank line: whatever follows it is the
            // tunnelled stream and must stay in the socket for TLS.
            std::string response;
            while (response.size() < 16384)
            {
                char c;
                int n = ::recv(fd, &c, 1, 0);
                if (n == 1)
                {
                    response += c;
                    if (response.size() >= 4 && response.compare(response.size() - 4, 4, "\r\n\r\n") == 0)
                        break;
                    continue;
                }
                if (n < 0 && Socket::isWaitNeeded())
                {
                    if (!waitFor(fd, true, deadline, isCancellationRequested, errMsg)) return false;
                    continue;
                }
                errMsg = "Proxy closed the connection";
                return false;
            }

            // "HTTP/1.1 200 Connection established"
            const size_t space = response.find(' ');
            const std::string status = space == std::string::npos ? "" : response.substr(space + 1, 3);
            if (status != "200")
            {
                const size_t eol = response.find("\r\n");
                errMsg = "Proxy refused the tunnel: " + response.substr(0, eol);
                return false;
            }
            return true;
        }
    } // namespace

    //
    // This function can be cancelled every 50 ms
    // This is important so that we don't block the main UI thread when shutting down a
    // connection which is already trying to reconnect, and can be blocked waiting for
    // ::connect to respond.
    //
    int SocketConnect::connectToAddress(const struct addrinfo* address,
                                        std::string& errMsg,
                                        const CancellationRequest& isCancellationRequested)
    {
        errMsg = "no error";

        socket_t fd = socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (fd < 0)
        {
            errMsg = "Cannot create a socket";
            return -1;
        }

        // Set the socket to non blocking mode, so that slow responses cannot
        // block us for too long
        SocketConnect::configure(fd);

        int res = ::connect(fd, address->ai_addr, address->ai_addrlen);

        if (res == -1 && !Socket::isWaitNeeded())
        {
            errMsg = strerror(Socket::getErrno());
            Socket::closeSocket(fd);
            return -1;
        }

        for (;;)
        {
            if (isCancellationRequested && isCancellationRequested()) // Must handle timeout as well
            {
                Socket::closeSocket(fd);
                errMsg = "Cancelled";
                return -1;
            }

            int timeoutMs = 10;
            bool readyToRead = false;
            SelectInterruptPtr selectInterrupt = ix::createSelectInterrupt();
            PollResultType pollResult = Socket::poll(readyToRead, timeoutMs, fd, selectInterrupt);

            if (pollResult == PollResultType::Timeout)
            {
                continue;
            }
            else if (pollResult == PollResultType::Error)
            {
                Socket::closeSocket(fd);
                errMsg = std::string("Connect error: ") + strerror(Socket::getErrno());
                return -1;
            }
            else if (pollResult == PollResultType::ReadyForWrite)
            {
                return fd;
            }
            else
            {
                Socket::closeSocket(fd);
                errMsg = std::string("Connect error: ") + strerror(Socket::getErrno());
                return -1;
            }
        }
    }

    int SocketConnect::connect(const std::string& hostname,
                               int port,
                               std::string& errMsg,
                               const CancellationRequest& isCancellationRequested)
    {
        const HttpProxy proxy = httpProxy();
        const bool viaProxy = !proxy.host.empty() && proxy.port > 0 && !isLoopback(hostname);

        //
        // First do DNS resolution (of the proxy, when there is one: the
        // target's name is resolved on the proxy's side)
        //
        auto dnsLookup = std::make_shared<DNSLookup>(viaProxy ? proxy.host : hostname,
                                                     viaProxy ? proxy.port : port);
        auto res = dnsLookup->resolve(errMsg, isCancellationRequested);
        if (res == nullptr)
        {
            return -1;
        }

        int sockfd = -1;

        // iterate through the records to find a working peer
        struct addrinfo* address;
        for (address = res.get(); address != nullptr; address = address->ai_next)
        {
            //
            // Second try to connect to the remote host
            //
            sockfd = connectToAddress(address, errMsg, isCancellationRequested);
            if (sockfd != -1)
            {
                break;
            }
        }

        if (sockfd != -1 && viaProxy &&
            !openTunnel(sockfd, hostname, port, proxy, errMsg, isCancellationRequested))
        {
            Socket::closeSocket(sockfd);
            return -1;
        }

        return sockfd;
    }

    // FIXME: configure is a terrible name
    void SocketConnect::configure(int sockfd)
    {
        // 1. disable Nagle's algorithm
        int flag = 1;
        setsockopt(sockfd, IPPROTO_TCP, TCP_NODELAY, (char*) &flag, sizeof(flag));

        // 2. make socket non blocking
#ifdef _WIN32
        unsigned long nonblocking = 1;
        ioctlsocket(sockfd, FIONBIO, &nonblocking);
#else
        fcntl(sockfd, F_SETFL, O_NONBLOCK); // make socket non blocking
#endif

        // 3. (apple) prevent SIGPIPE from being emitted when the remote end disconnect
#ifdef SO_NOSIGPIPE
        int value = 1;
        setsockopt(sockfd, SOL_SOCKET, SO_NOSIGPIPE, (void*) &value, sizeof(value));
#endif
    }
} // namespace ix
