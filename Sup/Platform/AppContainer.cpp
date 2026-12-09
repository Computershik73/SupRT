//
// AppContainer.cpp
//

// First: the desktop API partition and <windows.h> (the header says why).
#include "Platform\DesktopPartition.h"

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
