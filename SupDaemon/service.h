// supd service lifecycle (plan task 4). Pure helpers (parseVerb/cleanArg) are
// host-tested; the SCM wrappers and the service dispatcher run on the device
// (verified in the device pass). Service name and placement are fixed here.
//
// The service is registered as `"<image>" run "<dataDir>"`: SCM gives the
// binary path's arguments to main(), so the daemon learns the app's LocalState
// folder (where sup.db lives, дизайн §5) without a config file of its own.
#pragma once

#include <windows.h>

#include <functional>
#include <string>

namespace sup {
namespace supd {

// The NT service entry name and the pipe the app announces/serves.
extern const wchar_t *const kServiceName;   // L"SupBackground"

enum class Verb { Install, Start, Stop, Status, Remove, Console, Run, Version, None, Unknown };

// A verb as typed, minus what the phone's console wraps around it: the telnet
// console hands "status\r", and strcmp would then miss it. Strips only
// surrounding whitespace and control bytes - nothing a verb/path can start/end.
std::string cleanArg(const char *s);
Verb parseVerb(const std::string &v);
// ACP -> UTF-16: the console's argv is ACP.
std::wstring widen(const std::string &s);
// The SCM binary path: "<image>" run "<dataDir>".
std::wstring serviceCommandLine(const std::wstring &image, const std::wstring &dataDir);
// Present while the core starts (supd.cpp guardedRelay says why), and renamed
// to supd.blocked when found at start: supd stays off, and the app's self-test
// says so (Services/SelfTest). install removes both.
std::wstring fuseFile(const std::wstring &dataDir);
std::wstring blockedFile(const std::wstring &dataDir);
// How many starts in a row the core did not open (a number); at kMaxFails
// supd blocks itself as the fuse does. install removes it too.
std::wstring failsFile(const std::wstring &dataDir);
const int kMaxFails = 3;
int parseFails(const std::string &text);   // what failsFile holds; 0 for nothing readable

// The app's install folder, written by the app's install script into app.dir
// beside supd.exe (Sup/Data/supdscript). Gone, the app was uninstalled: supd
// then removes its service and its files. Its first line, trimmed; "" if none.
std::wstring parseAppDir(const std::string &text);
// "Gone" only for an answer that says so - not found - never for access denied.
bool missingError(DWORD error);
// The service deleted (it goes when it stops) and supd's folder - this exe's,
// its core, app.dir - deleted at the next boot, the files before the folder.
void forgetSelf(const std::wstring &exeDir);
// supd's folder and files deletable by the phone's user, not SYSTEM alone (install).
void openToUsers(const std::wstring &dir);

// SCM lifecycle (device). Each prints a human line and returns a process code.
// install(dataDir, "") registers this exe; a non-empty path registers that image.
int doInstall(const std::string &dataDir, const std::string &image);
int doStart();
// Stops the service and/or a console daemon (see createConsoleStop).
int doStop();
int doStatus();
int doRemove();

// A console daemon (`supd console`) is no service: SCM cannot stop it and the
// phone has no taskkill. It waits on this named manual-reset event instead,
// which `supd stop` sets (signalConsoleStop: false when no console holds it).
HANDLE createConsoleStop();
bool signalConsoleStop();

// StartServiceCtrlDispatcher entry. `body` runs on the service thread while
// the service reports RUNNING and returns once `stop` (set by SERVICE_CONTROL_STOP)
// is signalled.
void runService(const std::function<void(HANDLE stop)> &body);

} // namespace supd
} // namespace sup
