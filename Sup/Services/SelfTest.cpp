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

#include <wrl\client.h>
#include <wrl\wrappers\corewrappers.h>

#include "sqlite3.h"
#include "Data\utf.h"
#include "Platform\AppContainer.h"
#include "Platform\Proximity.h"
#include "Services\CallAudio.h"

using Sup::Services::CallAudio;

using namespace concurrency;
using namespace Microsoft::WRL;
using namespace Microsoft::WRL::Wrappers;
using namespace Windows::Networking;
using namespace Windows::Networking::Connectivity;

namespace
{
	// Windows.Phone.Networking.Voip, after the 8.0 kit's
	// windows.phone.networking.voip.idl: the phone has the class (Silverlight's
	// VoIP apps, WhatsApp's call screen), the 8.1 SDK's metadata does not. Only
	// the slots up to what the check calls; the enum is an int, the TimeSpan and
	// the EventRegistrationTokens INT64s (never called).
	MIDL_INTERFACE("10FB55BB-E07D-407E-BC39-F7CC3641D979")
	IVoipCallCoordinatorStatics : public IInspectable
	{
		virtual HRESULT STDMETHODCALLTYPE GetDefault(IInspectable **coordinator) = 0;
	};

	MIDL_INTERFACE("0D5F3579-F6DD-4E10-9F25-3D8C91376EE8")
	IVoipCallCoordinator : public IInspectable
	{
		virtual HRESULT STDMETHODCALLTYPE add_MuteRequested(IUnknown *handler, INT64 *token) = 0;
		virtual HRESULT STDMETHODCALLTYPE remove_MuteRequested(INT64 token) = 0;
		virtual HRESULT STDMETHODCALLTYPE add_UnmuteRequested(IUnknown *handler, INT64 *token) = 0;
		virtual HRESULT STDMETHODCALLTYPE remove_UnmuteRequested(INT64 token) = 0;
		virtual HRESULT STDMETHODCALLTYPE RequestNewIncomingCall(HSTRING context, HSTRING contactName, HSTRING contactNumber,
			IUnknown *contactImage, HSTRING serviceName, IUnknown *brandingImage, HSTRING callDetails, IUnknown *ringtone,
			int media, INT64 ringTimeout, IInspectable **call) = 0;
		virtual HRESULT STDMETHODCALLTYPE RequestNewOutgoingCall(HSTRING context, HSTRING contactName, HSTRING serviceName,
			int media, IInspectable **call) = 0;
	};

	MIDL_INTERFACE("716654BE-28E8-495E-B657-8053074B4150")
	IVoipPhoneCall : public IInspectable
	{
		virtual HRESULT STDMETHODCALLTYPE add_EndRequested(IUnknown *handler, INT64 *token) = 0;
		virtual HRESULT STDMETHODCALLTYPE remove_EndRequested(INT64 token) = 0;
		virtual HRESULT STDMETHODCALLTYPE add_HoldRequested(IUnknown *handler, INT64 *token) = 0;
		virtual HRESULT STDMETHODCALLTYPE remove_HoldRequested(INT64 token) = 0;
		virtual HRESULT STDMETHODCALLTYPE add_ResumeRequested(IUnknown *handler, INT64 *token) = 0;
		virtual HRESULT STDMETHODCALLTYPE remove_ResumeRequested(INT64 token) = 0;
		virtual HRESULT STDMETHODCALLTYPE add_AnswerRequested(IUnknown *handler, INT64 *token) = 0;
		virtual HRESULT STDMETHODCALLTYPE remove_AnswerRequested(INT64 token) = 0;
		virtual HRESULT STDMETHODCALLTYPE add_RejectRequested(IUnknown *handler, INT64 *token) = 0;
		virtual HRESULT STDMETHODCALLTYPE remove_RejectRequested(INT64 token) = 0;
		virtual HRESULT STDMETHODCALLTYPE NotifyCallHeld() = 0;
		virtual HRESULT STDMETHODCALLTYPE NotifyCallActive() = 0;
		virtual HRESULT STDMETHODCALLTYPE NotifyCallEnded() = 0;
	};

	// ID_CAP_VOIP's SID: S-1-15-3-1024-<SHA-256 of the name in UTF-16>, as the
	// phone's SecurityManager\Capabilities\ID_CAP_VOIP has it.
	const unsigned char kVoipCapSid[] = {
		0x01, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x03, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00,
		0x02, 0x21, 0x4D, 0x41, 0x5A, 0xB3, 0xA7, 0xC5, 0x9A, 0x0D, 0x89, 0x78, 0xAB, 0xA7, 0xDF, 0x7D,
		0x42, 0x29, 0xB0, 0xED, 0xD5, 0xA0, 0xBE, 0x66, 0xBE, 0x24, 0x27, 0x40, 0xD8, 0x18, 0xCE, 0xF7
	};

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

	std::string CheckVoipCap()
	{
		bool has = false;
		unsigned long count = 0;
		unsigned long error = 0;
		if (!Sup::Native::QueryHasCapability(kVoipCapSid, has, count, error))
		{
			return Line("voip-cap", false, "token error " + std::to_string(error));
		}
		return Line("voip-cap", has, std::string(has ? "in the token" : "not in the token") + ", " +
			std::to_string(count) + " capabilities");
	}

	std::string Hex(HRESULT hr)
	{
		char text[16];
		sprintf_s(text, "0x%08X", static_cast<unsigned>(hr));
		return text;
	}

	// The phone's own call UI (VoipCallCoordinator). WhatsApp passes a page URI
	// as the call's context, which the coordinator launches through a registered
	// VoIP agent; an outgoing call refused with E_INVALIDARG (0x80070057) is most
	// likely that missing agent, not the context string - so the probe tries a
	// URI-shaped context, and on a refusal the incoming path too, and reports
	// each HRESULT. The call, if it starts, is ended at once.
	std::string EndCall(ComPtr<IVoipPhoneCall> call, const char *how)
	{
		const HRESULT ended = call->NotifyCallEnded();
		return Line("call-ui", SUCCEEDED(ended), std::string(how) + " ok, ended " + Hex(ended));
	}

	std::string CheckCallUi()
	{
		ComPtr<IVoipCallCoordinatorStatics> statics;
		HRESULT hr = RoGetActivationFactory(HStringReference(L"Windows.Phone.Networking.Voip.VoipCallCoordinator").Get(),
			__uuidof(IVoipCallCoordinatorStatics), &statics);
		if (FAILED(hr))
		{
			return Line("call-ui", false, "no factory " + Hex(hr));
		}
		ComPtr<IInspectable> object;
		ComPtr<IVoipCallCoordinator> coordinator;
		hr = statics->GetDefault(&object);
		if (SUCCEEDED(hr))
		{
			hr = object.As(&coordinator);
		}
		if (FAILED(hr))
		{
			return Line("call-ui", false, "no coordinator " + Hex(hr));
		}
		// WhatsApp's context: /<page>.xaml?... - a page its VoIP agent can launch.
		HStringReference context(L"/CallScreenPage.xaml?selftest=1");
		HStringReference name(L"Sup");

		ComPtr<IInspectable> outObject;
		ComPtr<IVoipPhoneCall> call;
		const HRESULT outgoing = coordinator->RequestNewOutgoingCall(context.Get(), name.Get(), name.Get(), 1, &outObject);
		if (SUCCEEDED(outgoing) && SUCCEEDED(outObject.As(&call)))
		{
			return EndCall(call, "outgoing call");
		}

		// The incoming path WhatsApp uses when the app is in the foreground.
		ComPtr<IInspectable> inObject;
		const HRESULT incoming = coordinator->RequestNewIncomingCall(context.Get(), name.Get(), name.Get(), nullptr,
			name.Get(), nullptr, name.Get(), nullptr, 1, 45LL * 10000000LL, &inObject);
		if (SUCCEEDED(incoming) && SUCCEEDED(inObject.As(&call)))
		{
			return EndCall(call, "incoming call");
		}
		return Line("call-ui", false, "outgoing " + Hex(outgoing) + ", incoming " + Hex(incoming));
	}

	std::string CheckProximity()
	{
		std::string detail;
		const bool ok = Sup::Native::ProbeProximity(detail);
		return Line("proximity", ok, detail);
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
	// The streams are activated from here, the UI thread, as a call's are.
	std::function<std::string()> callAudio = CallAudio::Probe();
	create_task([callAudio]() -> std::string
	{
		std::string audio;
		try
		{
			audio = callAudio();
		}
		catch (...)
		{
			audio = Line("call-audio", false, "exception");
		}
		return Guarded("app-thread", &CheckThread) +
			Guarded("sqlite", &CheckSqlite) +
			Guarded("appcontainer", &CheckAppContainer) +
			Guarded("voip-cap", &CheckVoipCap) +
			Guarded("call-ui", &CheckCallUi) +
			Guarded("proximity", &CheckProximity) +
			audio +
			Guarded("telnet", &CheckTelnet) +
			CallAudio::RecentLog();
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
