// supd service lifecycle (plan task 4). Pure helpers (parseVerb/cleanArg) are
// host-tested; the SCM wrappers and the service dispatcher run on the device
// (verified in the device pass). Service name and placement are fixed here.
#pragma once

#include <string>

namespace sup {
namespace supd {

// The NT service entry name and the pipe the app announces/serves.
extern const wchar_t *const kServiceName;   // L"SupBackground"

enum class Verb { Install, Start, Stop, Status, Remove, Console, Version, None, Unknown };

// A verb as typed, minus what the phone's console wraps around it: the telnet
// console hands "status\r", and strcmp would then miss it. Strips only
// surrounding whitespace and control bytes - nothing a verb/path can start/end.
std::string cleanArg(const char *s);
Verb parseVerb(const std::string &v);

// SCM lifecycle (device). Each prints a human line and returns a process code.
// install("") registers this exe; a non-empty path registers that image.
int doInstall(const std::string &image);
int doStart();
int doStop();
int doStatus();
int doRemove();

// StartServiceCtrlDispatcher entry. `run` is the service body (Task 5 plugs in
// the relay; Task 4 ships a minimal RUNNING-until-stop loop).
void runService();

} // namespace supd
} // namespace sup
