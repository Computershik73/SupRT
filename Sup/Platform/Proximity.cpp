//
// Proximity.cpp
//

// The desktop API partition for this file alone (AppContainer.cpp says why).
#include <winapifamily.h>
#if defined(WINAPI_FAMILY) && WINAPI_FAMILY != WINAPI_FAMILY_DESKTOP_APP
#undef WINAPI_FAMILY
#define WINAPI_FAMILY WINAPI_FAMILY_DESKTOP_APP
#define _ARM_WINAPI_PARTITION_DESKTOP_SDK_AVAILABLE 1
#endif

#include <windows.h>
#include <unknwn.h>
#include <stdio.h>

#include "Platform\Proximity.h"

namespace
{
	// The dialer's interface as CommsAppsShared builds it (Proximity.h).
	struct IProximitySensorManager : public IUnknown
	{
		virtual HRESULT STDMETHODCALLTYPE Enable(BOOL on) = 0;
	};

	typedef HRESULT (WINAPI *CreateFn)(IProximitySensorManager **out);

	// Made once, on the UI thread, kept for the process: the phone keeps the
	// last value per manager, and one manager is all a call needs.
	IProximitySensorManager *s_manager = nullptr;
	bool s_tried = false;

	void Log(const char *what, HRESULT hr)
	{
		char line[128];
		sprintf_s(line, "Proximity: %s (0x%08X)\n", what, static_cast<unsigned>(hr));
		OutputDebugStringA(line);
	}
}

bool Sup::Native::SetProximityScreenOff(bool on)
{
	if (!s_tried)
	{
		s_tried = true;
		HMODULE module = LoadLibraryExW(L"CommsAppsShared.dll", nullptr, 0);
		CreateFn create = module != nullptr
			? reinterpret_cast<CreateFn>(GetProcAddress(module, "CreateProximitySensorManager")) : nullptr;
		if (create == nullptr)
		{
			Log("no CreateProximitySensorManager", HRESULT_FROM_WIN32(GetLastError()));
			return false;
		}
		const HRESULT hr = create(&s_manager);
		if (FAILED(hr) || s_manager == nullptr)
		{
			Log("CreateProximitySensorManager failed", hr);
			s_manager = nullptr;
			return false;
		}
	}
	if (s_manager == nullptr)
	{
		return false;
	}
	const HRESULT hr = s_manager->Enable(on ? TRUE : FALSE);
	if (FAILED(hr))
	{
		Log(on ? "Enable(TRUE) failed" : "Enable(FALSE) failed", hr);
		return false;
	}
	Log(on ? "on" : "off", hr);
	return true;
}
