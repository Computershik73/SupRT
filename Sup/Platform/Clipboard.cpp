//
// Clipboard.cpp
//

// The desktop API partition for this file alone (AppContainer.cpp says why).
#include <winapifamily.h>
#if defined(WINAPI_FAMILY) && WINAPI_FAMILY != WINAPI_FAMILY_DESKTOP_APP
#undef WINAPI_FAMILY
#define WINAPI_FAMILY WINAPI_FAMILY_DESKTOP_APP
#define _ARM_WINAPI_PARTITION_DESKTOP_SDK_AVAILABLE 1
#endif

#include <windows.h>

#include "Platform\Clipboard.h"

namespace
{
	typedef HRESULT (WINAPI *CopyStringToClipboardFn)(PCWSTR text);

	// Resolved once, on the UI thread; the DLL stays loaded.
	CopyStringToClipboardFn s_copy = nullptr;
	bool s_resolved = false;
}

bool Sup::Native::SetClipboardText(const wchar_t *text, unsigned long &error)
{
	if (!s_resolved)
	{
		s_resolved = true;
		HMODULE module = LoadLibraryExW(L"CommsAppsShared.dll", nullptr, 0);
		if (module != nullptr)
		{
			s_copy = reinterpret_cast<CopyStringToClipboardFn>(GetProcAddress(module, "CopyStringToClipboard"));
		}
	}
	if (s_copy == nullptr)
	{
		error = GetLastError();
		return false;
	}
	const HRESULT hr = s_copy(text);
	error = static_cast<unsigned long>(hr);
	return SUCCEEDED(hr);
}
