//
// AppContainer.h
// Whether this process runs in an AppContainer: the token says so
// (TokenIsAppContainer). Not WinRT: SDK 8.1 has no way to read the process
// token. GetTokenInformation is imported from the phone's KERNELBASE.DLL
// through lib/appimports (spec §7.6) - the SDK leaves it out of the app
// partition - so this file compiles in the desktop partition, without WinRT
// and without the PCH (Sup.vcxproj). It is phase 0's check that such an import
// loads and answers from inside the app's sandbox; the pipe of a future daemon
// (spec §14) needs the token the same way.
//
// The namespace is Sup::Native, not Sup::Platform: that would hide C++/CX's
// ::Platform everywhere inside namespace Sup.
//
// Checked on: a WP8.1 phone (ARM, Snapdragon 8974) and the 8.1 emulator (x86,
// NT 6.3.9651), 2026-10-21: answers, "yes" on both (spec §16.1).
//
// The token's capabilities (TokenCapabilities) the same way: whether a
// capability granted by hand in the phone's registry (ID_CAP_VOIP, not in an
// 8.1 appx manifest's vocabulary) reached the process - a deploy from VS takes
// it away again (tools/phone-cap.py gives it back).
//

#pragma once

namespace Sup
{
	namespace Native
	{
		// true and isAppContainer set when the token answered; false and error
		// (GetLastError) when it did not.
		bool QueryIsAppContainer(bool &isAppContainer, unsigned long &error);
		// true, has (sid is among the token's capabilities) and count (how many
		// it has) set when the token answered; false and error when it did not.
		bool QueryHasCapability(const unsigned char *sid, bool &has, unsigned long &count, unsigned long &error);
	}
}
