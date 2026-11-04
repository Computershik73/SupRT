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
//   telnet        plain Winsock connects to :23 on 127.0.0.1 and each of the
//                 phone's IPv4 addresses: which of them the sandbox lets
//                 through to CMD Injector (background setup §9.2)
// Lines in the core's format, "<name> ok|FAIL <detail>\n".
//
// Threads: called on the UI thread; the checks run on the thread pool (one of
// them joins a thread), done runs back on the UI thread, once.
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
