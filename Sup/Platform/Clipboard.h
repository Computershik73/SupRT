//
// Clipboard.h
// Text onto the phone's clipboard - the one its keyboard pastes from. WinRT 8.1
// on the phone has no Clipboard (Windows.winmd lacks it there), Silverlight's
// AGCore!Clipboard_SetText needs a Silverlight core, and USER32's classic
// clipboard is a different one: text put there never reached the keyboard's
// paste (seen on the emulator, 2026-10-24). The phone's own apps copy with
// CommsAppsShared!CopyStringToClipboard (the Messaging app's "copy"):
// HRESULT __stdcall (PCWSTR) - "ret 4" in the emulator's x86 build - which
// sets CF_UNICODETEXT through CoreUIComponents' client of the shell's
// clipboard.
//
// CommsAppsShared.dll is loaded when first needed (LoadLibraryExW from the
// phone's KERNELBASE, through lib/appimports), not imported: had it failed to
// load in the app's sandbox, a static import would keep Sup from starting.
//
// Compiled in the desktop partition, without WinRT and the PCH, as
// AppContainer.cpp. UI thread only. The namespace is Sup::Native, not
// Sup::Platform (AppContainer.h says why).
//

#pragma once

#include <stddef.h>

namespace Sup
{
	namespace Native
	{
		// true when the text is on the clipboard; false and error (an HRESULT or
		// GetLastError) otherwise.
		bool SetClipboardText(const wchar_t *text, unsigned long &error);
	}
}
