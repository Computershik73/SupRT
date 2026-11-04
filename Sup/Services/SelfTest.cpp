//
// SelfTest.cpp
//

#include "pch.h"
#include "Services\SelfTest.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <atomic>
#include <exception>
#include <thread>

#include "sqlite3.h"
#include "Data\utf.h"
#include "Platform\AppContainer.h"

using namespace concurrency;
using namespace Windows::Networking;
using namespace Windows::Networking::Connectivity;

namespace
{
	std::string Line(const char *name, bool ok, const std::string &detail)
	{
		return std::string(name) + (ok ? " ok " : " FAIL ") + detail + "\n";
	}

	std::string CheckThread()
	{
		std::atomic<int> value(0);
		std::thread t([&value]() { value = 42; });
		t.join();
		return Line("app-thread", value == 42, value == 42 ? "joined" : "did not run");
	}

	std::string CheckSqlite()
	{
		return Line("sqlite", true, sqlite3_libversion());
	}

	std::string CheckAppContainer()
	{
		bool inContainer = false;
		unsigned long error = 0;
		if (!Sup::Native::QueryIsAppContainer(inContainer, error))
		{
			return Line("appcontainer", false, "error " + std::to_string(error));
		}
		return Line("appcontainer", true, inContainer ? "yes" : "no");
	}

	// One plain Winsock connect to ip:23, 3 s at most (a third session to CMD
	// Injector hangs): "connected" or the WSA error.
	std::string Telnet(const std::string &ip)
	{
		unsigned b[4];
		if (sscanf_s(ip.c_str(), "%u.%u.%u.%u", &b[0], &b[1], &b[2], &b[3]) != 4)
		{
			return Line("telnet", false, ip + " is not IPv4");
		}
		sockaddr_in addr = {};
		addr.sin_family = AF_INET;
		addr.sin_port = htons(23);
		// The phone SDK has no inet_pton.
		addr.sin_addr.s_addr = htonl((b[0] << 24) | (b[1] << 16) | (b[2] << 8) | b[3]);
		SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		if (s == INVALID_SOCKET)
		{
			return Line("telnet", false, ip + ":23 socket WSA " + std::to_string(WSAGetLastError()));
		}
		u_long nonblocking = 1;
		ioctlsocket(s, FIONBIO, &nonblocking);
		int error = 0;
		if (connect(s, reinterpret_cast<sockaddr *>(&addr), sizeof addr) != 0)
		{
			error = WSAGetLastError();
			if (error == WSAEWOULDBLOCK)
			{
				fd_set ok, failed;
				FD_ZERO(&ok);
				FD_ZERO(&failed);
				FD_SET(s, &ok);
				FD_SET(s, &failed);
				timeval wait = { 3, 0 };
				int n = select(0, nullptr, &ok, &failed, &wait);
				if (n == 0)
				{
					error = WSAETIMEDOUT;
				}
				else if (FD_ISSET(s, &failed))
				{
					int len = sizeof error;
					getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&error), &len);
				}
				else
				{
					error = 0;
				}
			}
		}
		closesocket(s);
		return Line("telnet", error == 0, ip + ":23 " + (error == 0 ? std::string("connected") : "WSA " + std::to_string(error)));
	}

	// Whether the sandbox lets the app reach CMD Injector: loopback, then each
	// of the phone's own IPv4 addresses (background setup §9.2 - a package not
	// deployed by VS may not reach 127.0.0.1).
	std::string CheckTelnet()
	{
		WSADATA wsa;
		int started = WSAStartup(MAKEWORD(2, 2), &wsa);
		if (started != 0)
		{
			return Line("telnet", false, "WSAStartup " + std::to_string(started));
		}
		std::string lines = Telnet("127.0.0.1");
		for (HostName^ host : NetworkInformation::GetHostNames())
		{
			if (host->Type == HostNameType::Ipv4 && host->IPInformation != nullptr)
			{
				lines += Telnet(sup::data::utf8(host->CanonicalName->Data(), host->CanonicalName->Length()));
			}
		}
		WSACleanup();
		return lines;
	}

	std::string Guarded(const char *name, std::string (*check)())
	{
		try
		{
			return check();
		}
		catch (const std::exception &e)
		{
			return Line(name, false, e.what());
		}
		catch (...)
		{
			return Line(name, false, "unknown exception");
		}
	}
}

void Sup::Services::RunAppSelfTest(std::function<void(const std::string &report)> done)
{
	create_task([]() -> std::string
	{
		return Guarded("app-thread", &CheckThread) +
			Guarded("sqlite", &CheckSqlite) +
			Guarded("appcontainer", &CheckAppContainer) +
			Guarded("telnet", &CheckTelnet);
	}).then([done](task<std::string> checks)
	{
		std::string report;
		try
		{
			report = checks.get();
		}
		catch (...)
		{
			report = "app self-test crashed\n";
		}
		done(report);
	}, task_continuation_context::use_current());
}
