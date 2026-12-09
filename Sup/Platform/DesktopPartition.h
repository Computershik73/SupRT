//
// DesktopPartition.h
// What every file of Platform/ that reaches past the app's API partition
// starts with: the desktop partition and <windows.h>, and the way to an
// export of a phone DLL the SDK has no import library for.
//
// The partition is switched here, in the source: a per-file /D in Sup.vcxproj
// loses, the phone's platform props add WINAPI_FAMILY_PHONE_APP after it and
// cl takes the last /D (EchoHelper's pipe.cpp does the same). The Phone kit's
// windows.h has no desktop half (winreg.h & co), so Sup.vcxproj puts the
// desktop Windows 8.1 SDK's headers first for these files;
// _ARM_WINAPI_PARTITION_DESKTOP_SDK_AVAILABLE lets the CRT accept desktop on
// ARM. So this header comes first in the file, before anything of the SDK.
//
// PhoneExport loads the DLL when asked, it is not imported: had it failed to
// load in the app's sandbox, a static import would keep Sup from starting
// (the phone's loader refuses the image and says nothing).
//

#pragma once

#include <winapifamily.h>
#if defined(WINAPI_FAMILY) && WINAPI_FAMILY != WINAPI_FAMILY_DESKTOP_APP
#undef WINAPI_FAMILY
#define WINAPI_FAMILY WINAPI_FAMILY_DESKTOP_APP
#define _ARM_WINAPI_PARTITION_DESKTOP_SDK_AVAILABLE 1
#endif

#include <windows.h>

namespace Sup
{
	namespace Native
	{
		// The export name of the phone's dll as an Fn, or nullptr with
		// GetLastError saying why (the DLL did not load, or lacks the export).
		// The DLL stays loaded.
		template <typename Fn>
		Fn PhoneExport(const wchar_t *dll, const char *name)
		{
			const HMODULE module = LoadLibraryExW(dll, nullptr, 0);
			return module != nullptr ? reinterpret_cast<Fn>(GetProcAddress(module, name)) : nullptr;
		}
	}
}
