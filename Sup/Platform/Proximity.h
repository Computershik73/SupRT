//
// Proximity.h
// The screen off while the phone is at the ear during a call (voip plan V2,
// probe P6). WinRT 8.1 has no proximity sensor (ProximitySensor is Windows
// 10's) and the VoIP call coordinator that turns this on for Silverlight
// calls refuses a WinRT app (voip spec §2). The phone's own dialer does it
// through CommsAppsShared!CreateProximitySensorManager, read from the Lumia
// 930's DLL (2026-11-08):
//
//   HRESULT CreateProximitySensorManager(IProximitySensorManager **out)
//   - a 0x28-byte object, IUnknown first (QI, AddRef, Release), then one
//     method of its own, slot 3: HRESULT Enable(BOOL on) - it keeps the last
//     value and, on a change, passes the byte to a phone service by RPC
//     (retried once when the server went away, 0x80010006). The vtable slot
//     after it is the object's deleting destructor, not the interface's.
//
// Whether the service answers an app's sandbox is what P6 finds out: a
// refusal is logged ("Proximity: ..." with the HRESULT) and the call goes on
// with the screen on. CommsAppsShared.dll is loaded when first needed, as for
// Clipboard (Clipboard.h says why not imported). Compiled in the desktop
// partition, without WinRT and the PCH, as Clipboard.cpp. UI thread only.
//

#pragma once

#include <string>

namespace Sup
{
	namespace Native
	{
		// on: the phone blanks the screen (and its touch) while something is at
		// the ear; off: as usual. false when the phone refused (logged).
		bool SetProximityScreenOff(bool on);

		// The self-test's look at the path above, no call in progress: loads
		// CommsAppsShared, makes the manager, blanks the screen and restores it,
		// and fills detail with the HRESULT of each step. false on the first that
		// failed - which is why "still doesn't work".
		bool ProbeProximity(std::string &detail);
	}
}
