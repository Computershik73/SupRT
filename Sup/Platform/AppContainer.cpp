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

#include "Platform\AppContainer.h"

bool Sup::Native::QueryIsAppContainer(bool &isAppContainer, unsigned long &error)
{
	// Windows 8's pseudo-handle of the process token, GetCurrentProcessToken()
	// (an inline in the desktop processthreadsapi.h, not visible from these
	// headers): no OpenProcessToken, nothing to close.
	HANDLE token = reinterpret_cast<HANDLE>(static_cast<LONG_PTR>(-4));
	DWORD value = 0;
	DWORD length = 0;
	if (!GetTokenInformation(token, TokenIsAppContainer, &value, sizeof value, &length))
	{
		error = GetLastError();
		return false;
	}
	isAppContainer = value != 0;
	error = 0;
	return true;
}
