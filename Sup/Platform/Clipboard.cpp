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
#include <string.h>

#include "Platform\Clipboard.h"

namespace
{
	// CoreWindow.h's ICoreWindowInterop (the desktop SDK's winrt headers, not
	// on this file's include path).
	MIDL_INTERFACE("45D64A29-A63E-4CB6-B498-5781D298CB4F")
	ICoreWindowInterop : public IUnknown
	{
	public:
		virtual HRESULT STDMETHODCALLTYPE get_WindowHandle(HWND *hwnd) = 0;
		virtual HRESULT STDMETHODCALLTYPE put_MessageHandled(unsigned char value) = 0;
	};
}

bool Sup::Native::SetClipboardText(IUnknown *coreWindow, const wchar_t *text, size_t length, unsigned long &error)
{
	HWND window = nullptr;
	ICoreWindowInterop *interop = nullptr;
	HRESULT hr = coreWindow != nullptr ? coreWindow->QueryInterface(__uuidof(ICoreWindowInterop),
		reinterpret_cast<void **>(&interop)) : E_POINTER;
	if (FAILED(hr))
	{
		error = static_cast<unsigned long>(hr);
		return false;
	}
	hr = interop->get_WindowHandle(&window);
	interop->Release();
	if (FAILED(hr))
	{
		error = static_cast<unsigned long>(hr);
		return false;
	}
	const size_t bytes = (length + 1) * sizeof(wchar_t);
	HGLOBAL block = GlobalAlloc(GMEM_FIXED, bytes);
	if (block == nullptr)
	{
		error = GetLastError();
		return false;
	}
	memcpy(block, text, length * sizeof(wchar_t));
	static_cast<wchar_t *>(block)[length] = L'\0';
	if (!OpenClipboard(window))
	{
		error = GetLastError();
		GlobalFree(block);
		return false;
	}
	bool done = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, block) != nullptr;
	error = done ? 0 : GetLastError();
	CloseClipboard();
	if (!done)
	{
		GlobalFree(block);  // the clipboard owns it only once SetClipboardData took it
	}
	return done;
}
