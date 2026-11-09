//
// SelfTest.h
// The app's half of the self-test (the core's is host/selftest.h): what phase
// 0 (spec §15) proves on the device about the app itself, kept as a
// diagnostic - the emulator and the phone differ.
//   app-thread    std::thread of the app's CRT (msvcp120_app)
//   sqlite        sqlite3.dll loads into the app: until this call nothing in
//                 Sup.exe imported it, so it never had
//   appcontainer  an import from lib/appimports answers from the sandbox
//                 (Platform/AppContainer)
//   voip-cap      ID_CAP_VOIP is in the process token: an 8.1 manifest cannot
//                 ask for it, it is given by hand in the phone's registry
//                 (tools/phone-cap.py) and a deploy from VS takes it back
//   call-ui       the phone's call UI (VoipCallCoordinator): an outgoing call
//                 asked for (then the incoming path), each HRESULT reported -
//                 E_INVALIDARG is the app's missing VoIP agent (spec §2)
//   proximity     CommsAppsShared's screen-off at the ear: made, blanked and
//                 restored, each HRESULT reported (Platform/Proximity)
//   audio-routing AudioRoutingManager answers (the speaker, probe P2)
//   call-capture, call-render  the microphone and the earpiece take the
//                 Communications category and initialize (probe P1)
//   telnet        plain Winsock connects to :23 on 127.0.0.1 and each of the
//                 phone's IPv4 addresses: which of them the sandbox lets
//                 through to CMD Injector (background setup §9.2)
//   call-log      what CallAudio logged since the app started: the phone has
//                 no debugger to read it, and redeploying to attach one
//                 would take ID_CAP_VOIP back
// Lines in the core's format, "<name> ok|FAIL <detail>\n".
//
// Threads: called on the UI thread, which starts activating the call's
// streams (as a call does); the checks run on the thread pool (one joins a
// thread, one waits up to 3 s for the streams), done runs back on the UI
// thread, once.
//

#pragma once

#include <functional>
#include <string>

namespace Sup
{
	namespace Services
	{
		void RunAppSelfTest(std::function<void(const std::string &report)> done);
	}
}
