//
// AppContainer.cpp
//

// The desktop API partition, for this file alone (EchoHelper's pipe.cpp does
// the same). It is switched here: a per-file /D in Sup.vcxproj loses, the
// phone's platform props add WINAPI_FAMILY_PHONE_APP after it and cl takes the
// last /D. The Phone kit's windows.h has no desktop half (winreg.h & co), so
// Sup.vcxproj puts the desktop Windows 8.1 SDK's headers first for this file;
// _ARM_WINAPI_PARTITION_DESKTOP_SDK_AVAILABLE lets the CRT accept desktop on
// ARM.
#include <winapifamily.h>
#if defined(WINAPI_FAMILY) && WINAPI_FAMILY != WINAPI_FAMILY_DESKTOP_APP
#undef WINAPI_FAMILY
#define WINAPI_FAMILY WINAPI_FAMILY_DESKTOP_APP
#define _ARM_WINAPI_PARTITION_DESKTOP_SDK_AVAILABLE 1
#endif

#include <windows.h>

#include <cstring>
#include <vector>

#include "Platform\AppContainer.h"

namespace
{
	// Windows 8's pseudo-handle of the process token, GetCurrentProcessToken()
	// (an inline in the desktop processthreadsapi.h, not visible from these
	// headers): no OpenProcessToken, nothing to close.
	HANDLE ProcessToken()
	{
		return reinterpret_cast<HANDLE>(static_cast<LONG_PTR>(-4));
	}
}

bool Sup::Native::QueryHasCapability(const unsigned char *sid, bool &has, unsigned long &count, unsigned long &error)
{
	DWORD length = 0;
	GetTokenInformation(ProcessToken(), TokenCapabilities, nullptr, 0, &length);
	std::vector<unsigned char> buffer(length);
	if (length == 0 || !GetTokenInformation(ProcessToken(), TokenCapabilities, buffer.data(), length, &length))
	{
		error = GetLastError();
		return false;
	}
	const TOKEN_GROUPS *groups = reinterpret_cast<const TOKEN_GROUPS *>(buffer.data());
	const DWORD size = GetLengthSid(const_cast<unsigned char *>(sid));
	has = false;
	for (DWORD i = 0; i < groups->GroupCount; ++i)
	{
		if (GetLengthSid(groups->Groups[i].Sid) == size && memcmp(groups->Groups[i].Sid, sid, size) == 0)
		{
			has = true;
		}
	}
	count = groups->GroupCount;
	error = 0;
	return true;
}

bool Sup::Native::QueryIsAppContainer(bool &isAppContainer, unsigned long &error)
{
	DWORD value = 0;
	DWORD length = 0;
	if (!GetTokenInformation(ProcessToken(), TokenIsAppContainer, &value, sizeof value, &length))
	{
		error = GetLastError();
		return false;
	}
	isAppContainer = value != 0;
	error = 0;
	return true;
}
