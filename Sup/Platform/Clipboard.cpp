//
// Clipboard.cpp
//

// First: the desktop API partition and <windows.h> (the header says why).
#include "Platform\DesktopPartition.h"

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
		s_copy = Sup::Native::PhoneExport<CopyStringToClipboardFn>(L"CommsAppsShared.dll", "CopyStringToClipboard");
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
