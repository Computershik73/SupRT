//
// NamedPipe.cpp
//

// The desktop API partition, for this file alone (AppContainer.cpp says why
// it is switched here and how Sup.vcxproj puts the desktop headers first).
#include <winapifamily.h>
#if defined(WINAPI_FAMILY) && WINAPI_FAMILY != WINAPI_FAMILY_DESKTOP_APP
#undef WINAPI_FAMILY
#define WINAPI_FAMILY WINAPI_FAMILY_DESKTOP_APP
#define _ARM_WINAPI_PARTITION_DESKTOP_SDK_AVAILABLE 1
#endif

#include <windows.h>

#include <vector>

#include "Platform\NamedPipe.h"
#include "ipc\framestream.h"

using namespace Sup::Native;
using sup::ipc::FrameStream;

namespace
{
	const DWORD kBufferSize = 64 * 1024;
	const DWORD kWriteTimeoutMs = 5000;  // the daemon reads on its own thread; longer means it hangs

	// Windows 8's GetCurrentProcessToken() (see AppContainer.cpp).
	HANDLE ProcessToken()
	{
		return reinterpret_cast<HANDLE>(static_cast<LONG_PTR>(-4));
	}

	// The token's user and package SIDs (package empty outside an app
	// container), copied out: the token buffers are this function's.
	struct Identity
	{
		std::vector<unsigned char> user;
		std::vector<unsigned char> package;
		DWORD session;
	};

	std::vector<unsigned char> CopySid(PSID sid)
	{
		const unsigned char *p = static_cast<const unsigned char *>(sid);
		return std::vector<unsigned char>(p, p + GetLengthSid(sid));
	}

	Identity ReadIdentity()
	{
		Identity id;
		id.session = 0;
		unsigned char buf[512];
		DWORD n = 0;
		if (GetTokenInformation(ProcessToken(), TokenUser, buf, sizeof buf, &n))
		{
			id.user = CopySid(reinterpret_cast<TOKEN_USER *>(buf)->User.Sid);
		}
		DWORD isContainer = 0;
		if (GetTokenInformation(ProcessToken(), TokenIsAppContainer, &isContainer, sizeof isContainer, &n) && isContainer &&
			GetTokenInformation(ProcessToken(), TokenAppContainerSid, buf, sizeof buf, &n))
		{
			id.package = CopySid(reinterpret_cast<TOKEN_APPCONTAINER_INFORMATION *>(buf)->TokenAppContainer);
		}
		GetTokenInformation(ProcessToken(), TokenSessionId, &id.session, sizeof id.session, &n);
		return id;
	}

	// S-1-15-2-...: ConvertSidToStringSidW would be one more import for this.
	std::wstring SidText(const std::vector<unsigned char> &bytes)
	{
		const SID *sid = reinterpret_cast<const SID *>(bytes.data());
		unsigned long long authority = 0;
		for (int i = 0; i < 6; ++i)
		{
			authority = (authority << 8) | sid->IdentifierAuthority.Value[i];
		}
		std::wstring s = L"S-" + std::to_wstring(sid->Revision) + L"-" + std::to_wstring(authority);
		for (int i = 0; i < sid->SubAuthorityCount; ++i)
		{
			s += L"-" + std::to_wstring(static_cast<unsigned long long>(sid->SubAuthority[i]));
		}
		return s;
	}

	bool WriteAnnounce(const std::wstring &file, const std::wstring &name)
	{
		// ...\sup\ui\ui.pipe: the folders may not exist yet - with the daemon
		// on, no core in this process ever made them.
		for (size_t slash = file.find(L'\\', 3); slash != std::wstring::npos; slash = file.find(L'\\', slash + 1))
		{
			CreateDirectoryW(file.substr(0, slash).c_str(), NULL);
		}
		const int n = WideCharToMultiByte(CP_UTF8, 0, name.c_str(), static_cast<int>(name.size()), NULL, 0, NULL, NULL);
		std::string utf8(n > 0 ? n : 0, '\0');
		if (n > 0)
		{
			WideCharToMultiByte(CP_UTF8, 0, name.c_str(), static_cast<int>(name.size()), &utf8[0], n, NULL, NULL);
		}
		HANDLE h = CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		if (h == INVALID_HANDLE_VALUE)
		{
			return false;
		}
		DWORD wrote = 0;
		const BOOL ok = WriteFile(h, utf8.data(), static_cast<DWORD>(utf8.size()), &wrote, NULL);
		CloseHandle(h);
		return ok && wrote == utf8.size();
	}
}

std::wstring PipeServer::LocalNamespace()
{
	const Identity id = ReadIdentity();
	if (id.user.empty())
	{
		return std::wstring();
	}
	if (id.package.empty())
	{
		return std::wstring();  // not an app container: the global namespace
	}
	return L"Sessions\\" + std::to_wstring(static_cast<unsigned long long>(id.session)) +
		L"\\AppContainerNamedObjects\\" + SidText(id.package) + L"\\";
}

PipeServer::PipeServer()
	: _pipe(INVALID_HANDLE_VALUE),
	  _stop(CreateEventExW(NULL, NULL, CREATE_EVENT_MANUAL_RESET, EVENT_ALL_ACCESS)),
	  _outReady(CreateEventExW(NULL, NULL, CREATE_EVENT_MANUAL_RESET, EVENT_ALL_ACCESS)),
	  _ioDone(CreateEventExW(NULL, NULL, CREATE_EVENT_MANUAL_RESET, EVENT_ALL_ACCESS)),
	  _writeDone(CreateEventExW(NULL, NULL, CREATE_EVENT_MANUAL_RESET, EVENT_ALL_ACCESS)),
	  _connected(false)
{
}

PipeServer::~PipeServer()
{
	Close();
	CloseHandle(_writeDone);
	CloseHandle(_ioDone);
	CloseHandle(_outReady);
	CloseHandle(_stop);
}

void PipeServer::Close()
{
	SetEvent(_stop);
	if (_thread.joinable())
	{
		_thread.join();
	}
	ResetEvent(_stop);
	if (_pipe != INVALID_HANDLE_VALUE)
	{
		CloseHandle(_pipe);
		_pipe = INVALID_HANDLE_VALUE;
	}
	{
		std::lock_guard<std::mutex> lk(_lock);
		_out.clear();  // for the daemon that went: the next one gets the greeting
		_connected = false;
	}
	if (!_announce.empty())
	{
		DeleteFileW(_announce.c_str());
		_announce.clear();
	}
}

bool PipeServer::Connected() const
{
	std::lock_guard<std::mutex> lk(_lock);
	return _connected;
}

bool PipeServer::Listen(const std::wstring &name, const std::wstring &announce, FrameFn onFrame)
{
	if (_pipe != INVALID_HANDLE_VALUE)
	{
		return false;
	}
	// SYSTEM, and this app's user and package: both halves, or an app
	// container is refused (NamedPipe.h).
	const Identity id = ReadIdentity();
	unsigned char system[SECURITY_MAX_SID_SIZE];
	DWORD systemSize = sizeof system;
	if (!CreateWellKnownSid(WinLocalSystemSid, NULL, system, &systemSize))
	{
		return false;
	}
	std::vector<PSID> sids;
	sids.push_back(system);
	if (!id.user.empty())
	{
		sids.push_back(const_cast<unsigned char *>(id.user.data()));
	}
	if (!id.package.empty())
	{
		sids.push_back(const_cast<unsigned char *>(id.package.data()));
	}
	DWORD aclSize = sizeof(ACL);
	for (size_t i = 0; i < sids.size(); ++i)
	{
		aclSize += sizeof(ACCESS_ALLOWED_ACE) - sizeof(DWORD) + GetLengthSid(sids[i]);
	}
	std::vector<unsigned char> aclBytes(aclSize);
	PACL acl = reinterpret_cast<PACL>(aclBytes.data());
	SECURITY_DESCRIPTOR sd;
	bool ok = InitializeAcl(acl, aclSize, ACL_REVISION) != FALSE;
	for (size_t i = 0; ok && i < sids.size(); ++i)
	{
		ok = AddAccessAllowedAce(acl, ACL_REVISION, GENERIC_ALL, sids[i]) != FALSE;
	}
	ok = ok && InitializeSecurityDescriptor(&sd, SECURITY_DESCRIPTOR_REVISION) &&
		SetSecurityDescriptorDacl(&sd, TRUE, acl, FALSE);
	if (!ok)
	{
		return false;
	}
	SECURITY_ATTRIBUTES sa = { sizeof sa, &sd, FALSE };

	// One instance: one daemon. FIRST_PIPE_INSTANCE: if the name is somehow
	// taken, fail rather than become a second instance of someone's pipe.
	const std::wstring full = L"\\\\.\\pipe\\" + name;
	HANDLE pipe = CreateNamedPipeW(full.c_str(),
		PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
		PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
		1, kBufferSize, kBufferSize, 0, &sa);
	if (pipe == INVALID_HANDLE_VALUE)
	{
		return false;
	}
	if (!WriteAnnounce(announce, name))
	{
		CloseHandle(pipe);
		return false;
	}
	_pipe = pipe;
	_announce = announce;
	_onFrame = onFrame;
	_thread = std::thread(&PipeServer::Run, this);
	return true;
}

void PipeServer::Send(const std::string &frame)
{
	{
		std::lock_guard<std::mutex> lk(_lock);
		_out.push_back(frame);
	}
	SetEvent(_outReady);
}

void PipeServer::Greet(int slot, const std::string &frame)
{
	if (slot < 0 || slot >= kGreetings)
	{
		return;
	}
	bool now;
	{
		std::lock_guard<std::mutex> lk(_lock);
		_greeting[slot] = frame;
		now = _connected;
		if (now)
		{
			_out.push_back(frame);
		}
	}
	if (now)
	{
		SetEvent(_outReady);
	}
}

void PipeServer::Run()
{
	while (Pump())
	{
	}
}

bool PipeServer::Pump()
{
	HANDLE pipe = static_cast<HANDLE>(_pipe);
	OVERLAPPED ov = {};
	ov.hEvent = _ioDone;
	ResetEvent(_ioDone);
	DWORD n = 0;
	if (!ConnectNamedPipe(pipe, &ov))
	{
		const DWORD e = GetLastError();
		if (e == ERROR_IO_PENDING)
		{
			HANDLE wait[2] = { _stop, _ioDone };
			if (WaitForMultipleObjectsEx(2, wait, FALSE, INFINITE, FALSE) == WAIT_OBJECT_0)
			{
				CancelIoEx(pipe, &ov);
				GetOverlappedResult(pipe, &ov, &n, TRUE);  // ov is on this stack
				return false;
			}
			if (!GetOverlappedResult(pipe, &ov, &n, FALSE))
			{
				DisconnectNamedPipe(pipe);
				return true;
			}
		}
		else if (e != ERROR_PIPE_CONNECTED)
		{
			// ERROR_NO_DATA: the daemon came and went before we looked.
			DisconnectNamedPipe(pipe);
			return WaitForSingleObjectEx(_stop, 100, FALSE) != WAIT_OBJECT_0;
		}
	}

	{
		std::lock_guard<std::mutex> lk(_lock);
		_connected = true;
		for (int i = kGreetings - 1; i >= 0; --i)
		{
			if (!_greeting[i].empty())
			{
				_out.push_front(_greeting[i]);
			}
		}
	}
	SetEvent(_outReady);

	FrameStream in;
	in.onFrame = _onFrame;
	char buf[4096];
	OVERLAPPED rov = {};
	bool reading = false;
	bool stopping = false;
	for (;;)
	{
		if (!reading)
		{
			rov = OVERLAPPED();
			rov.hEvent = _ioDone;
			ResetEvent(_ioDone);
			if (!ReadFile(pipe, buf, sizeof buf, NULL, &rov) && GetLastError() != ERROR_IO_PENDING)
			{
				break;
			}
			reading = true;
		}
		HANDLE wait[3] = { _stop, _ioDone, _outReady };
		const DWORD r = WaitForMultipleObjectsEx(3, wait, FALSE, INFINITE, FALSE);
		if (r == WAIT_OBJECT_0)
		{
			stopping = true;
			break;
		}
		if (r == WAIT_OBJECT_0 + 1)
		{
			reading = false;
			DWORD got = 0;
			if (!GetOverlappedResult(pipe, &rov, &got, FALSE) || got == 0)
			{
				break;
			}
			in.feed(reinterpret_cast<const unsigned char *>(buf), got);
			if (!in.ok())
			{
				break;  // a garbage length: the stream cannot resync
			}
			continue;
		}
		if (r != WAIT_OBJECT_0 + 2)
		{
			break;
		}
		std::deque<std::string> batch;
		{
			std::lock_guard<std::mutex> lk(_lock);
			ResetEvent(_outReady);
			batch.swap(_out);
		}
		bool written = true;
		while (written && !batch.empty())
		{
			written = WriteAll(FrameStream::wrap(batch.front()));
			batch.pop_front();
		}
		if (!written)
		{
			// The frame that failed is lost; the ones after it wait for the
			// next daemon, ahead of anything queued since.
			std::lock_guard<std::mutex> lk(_lock);
			_out.insert(_out.begin(), batch.begin(), batch.end());
			break;
		}
	}
	if (reading)
	{
		CancelIoEx(pipe, &rov);
		GetOverlappedResult(pipe, &rov, &n, TRUE);
	}
	{
		std::lock_guard<std::mutex> lk(_lock);
		_connected = false;
	}
	DisconnectNamedPipe(pipe);
	return !stopping;
}

bool PipeServer::WriteAll(const std::string &bytes)
{
	HANDLE pipe = static_cast<HANDLE>(_pipe);
	OVERLAPPED ov = {};
	ov.hEvent = _writeDone;
	ResetEvent(_writeDone);
	DWORD wrote = 0;
	bool ok = WriteFile(pipe, bytes.data(), static_cast<DWORD>(bytes.size()), NULL, &ov) || GetLastError() == ERROR_IO_PENDING;
	if (ok && WaitForSingleObjectEx(_writeDone, kWriteTimeoutMs, FALSE) != WAIT_OBJECT_0)
	{
		CancelIoEx(pipe, &ov);
		ok = false;
	}
	ok = GetOverlappedResult(pipe, &ov, &wrote, TRUE) && ok && wrote == bytes.size();
	return ok;
}
