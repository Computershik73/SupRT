//
// Clipboard.h
// Text onto the phone's clipboard. WinRT 8.1 on the phone has no Clipboard
// (Windows.winmd lacks Windows.ApplicationModel.DataTransfer.Clipboard there)
// and Silverlight's Clipboard.SetText is AGCore's; the phone's USER32 exports
// the classic clipboard, which this uses: OpenClipboard on the app's window,
// EmptyClipboard, SetClipboardData(CF_UNICODETEXT) with a GMEM_FIXED block
// from KERNELBASE's GlobalAlloc (GlobalLock is not exported there; a fixed
// block's handle is its address). The window matters: opened without one,
// EmptyClipboard leaves no owner and SetClipboardData refuses. Its HWND comes
// from the CoreWindow's ICoreWindowInterop.
//
// Imported through lib/appimports (spec §7.6); compiled in the desktop
// partition, without WinRT and the PCH, as AppContainer.cpp.
//
// The namespace is Sup::Native, not Sup::Platform (AppContainer.h says why).
//

#pragma once

#include <stddef.h>

struct IUnknown;

namespace Sup
{
	namespace Native
	{
		// coreWindow: the thread's CoreWindow as IUnknown. true when the text is
		// on the clipboard; false and error (GetLastError or an HRESULT) otherwise.
		bool SetClipboardText(IUnknown *coreWindow, const wchar_t *text, size_t length, unsigned long &error);
	}
}
