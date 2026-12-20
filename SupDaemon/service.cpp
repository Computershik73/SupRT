#include "service.h"

#include <windows.h>
#include <sddl.h>

#include <cstdio>

#include "say.h"

namespace sup {
namespace supd {

const wchar_t *const kServiceName = L"SupBackground";
static const wchar_t *const kConsoleStopEvent = L"Global\\SupRT.supd.stop";

// ----- pure helpers (host-tested) -----------------------------------------

std::string cleanArg(const char *s)
{
    std::string a(s ? s : "");
    size_t b = 0, e = a.size();
    while (b < e && (unsigned char)a[b] <= ' ')
        ++b;
    while (e > b && (unsigned char)a[e - 1] <= ' ')
        --e;
    return a.substr(b, e - b);
}

Verb parseVerb(const std::string &v)
{
    if (v.empty()) return Verb::None;
    if (v == "install") return Verb::Install;
    if (v == "start") return Verb::Start;
    if (v == "stop") return Verb::Stop;
    if (v == "status") return Verb::Status;
    if (v == "remove") return Verb::Remove;
    if (v == "console") return Verb::Console;
    if (v == "run") return Verb::Run;
    if (v == "version") return Verb::Version;
    return Verb::Unknown;
}

std::wstring widen(const std::string &s)
{
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, NULL, 0);
    std::wstring w(n ? n - 1 : 0, L'\0');
    if (n) MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, &w[0], n);
    return w;
}

std::wstring serviceCommandLine(const std::wstring &image, const std::wstring &dataDir)
{
    return L"\"" + image + L"\" run \"" + dataDir + L"\"";
}

std::wstring fuseFile(const std::wstring &dataDir)
{
    return dataDir + L"\\supd.fuse";
}

std::wstring blockedFile(const std::wstring &dataDir)
{
    return dataDir + L"\\supd.blocked";
}

std::wstring failsFile(const std::wstring &dataDir)
{
    return dataDir + L"\\supd.fails";
}

int parseFails(const std::string &text)
{
    int n = 0;
    for (char c : text) {
        if (c < '0' || c > '9') break;
        n = n * 10 + (c - '0');
        if (n > 1000) return 1000;   // a damaged file: as many as it takes
    }
    return n;
}

std::wstring parseAppDir(const std::string &text)
{
    const size_t end = text.find_first_of("\r\n");
    std::string line = text.substr(0, end);
    while (!line.empty() && (line.back() == ' ' || line.back() == '\t')) line.pop_back();
    size_t b = 0;
    while (b < line.size() && (line[b] == ' ' || line[b] == '\t')) ++b;
    return widen(line.substr(b));
}

bool missingError(DWORD error)
{
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

// ----- SCM lifecycle (device) ---------------------------------------------

namespace {

// Started with the phone, supd put some Lumias into a boot loop (supd.cpp
// guardedRelay says more); delayed, it did not.
void delayStart(SC_HANDLE svc)
{
    SERVICE_DELAYED_AUTO_START_INFO info = { TRUE };
    if (!ChangeServiceConfig2W(svc, SERVICE_CONFIG_DELAYED_AUTO_START_INFO, &info))
        printf("no delayed start: %lu\n", GetLastError());
}

SC_HANDLE openService(DWORD access)
{
    SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) { printf("no service manager: %lu\n", GetLastError()); return NULL; }
    SC_HANDLE svc = OpenServiceW(scm, kServiceName, access);
    if (!svc) printf("not installed: %lu\n", GetLastError());
    CloseServiceHandle(scm);
    return svc;
}

} // namespace

int doInstall(const std::string &dataDir, const std::string &image)
{
    wchar_t self[MAX_PATH];
    const std::wstring exe = image.empty() ? (GetModuleFileNameW(NULL, self, MAX_PATH), std::wstring(self))
                                           : widen(image);
    if (!image.empty() && GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) {
        printf("install failed: no such image: %lu\n", GetLastError());
        return 1;
    }
    const std::wstring data = widen(dataDir);
    const DWORD attr = data.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(data.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
        printf("install failed: no such data folder (supd install <LocalState\\sup> [image])\n");
        return 1;
    }
    const std::wstring path = serviceCommandLine(exe, data);
    openToUsers(exe.substr(0, exe.find_last_of(L'\\')));
    DeleteFileW(fuseFile(data).c_str());   // installed again: the user wants it tried again
    DeleteFileW(blockedFile(data).c_str());
    DeleteFileW(failsFile(data).c_str());
    SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
    if (!scm) { printf("no service manager: %lu\n", GetLastError()); return 1; }
    SC_HANDLE svc = CreateServiceW(scm, kServiceName, kServiceName, SERVICE_ALL_ACCESS,
                                   SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START,
                                   SERVICE_ERROR_NORMAL, path.c_str(), NULL, NULL, NULL, NULL, NULL);
    if (svc) {
        printf("installed: %ls -> %ls\n", kServiceName, path.c_str());
        delayStart(svc);
        CloseServiceHandle(svc);
        CloseServiceHandle(scm);
        return 0;
    }
    if (GetLastError() == ERROR_SERVICE_EXISTS) {
        svc = OpenServiceW(scm, kServiceName, SERVICE_CHANGE_CONFIG);
        if (svc) {
            ChangeServiceConfigW(svc, SERVICE_NO_CHANGE, SERVICE_AUTO_START, SERVICE_NO_CHANGE,
                                 path.c_str(), NULL, NULL, NULL, NULL, NULL, NULL);
            printf("already installed; image refreshed -> %ls\n", path.c_str());
            delayStart(svc);
            CloseServiceHandle(svc);
        }
        CloseServiceHandle(scm);
        return 0;
    }
    printf("install failed: %lu\n", GetLastError());
    CloseServiceHandle(scm);
    return 1;
}

int doStart()
{
    SC_HANDLE svc = openService(SERVICE_START);
    if (!svc) return 1;
    int rc = 0;
    if (!StartServiceW(svc, 0, NULL)) {
        DWORD e = GetLastError();
        if (e == ERROR_SERVICE_ALREADY_RUNNING) printf("already running\n");
        else { printf("start failed: %lu\n", e); rc = 1; }
    } else {
        printf("start ok\n");
    }
    CloseServiceHandle(svc);
    return rc;
}

HANDLE createConsoleStop()
{
    HANDLE e = CreateEventW(NULL, TRUE, FALSE, kConsoleStopEvent);
    if (e) ResetEvent(e);  // a stop left set by a racing `supd stop` is not ours
    return e;
}

bool signalConsoleStop()
{
    HANDLE e = OpenEventW(EVENT_MODIFY_STATE, FALSE, kConsoleStopEvent);
    if (!e) return false;
    const bool ok = SetEvent(e) != FALSE;
    CloseHandle(e);
    return ok;
}

int doStop()
{
    const bool console = signalConsoleStop();
    if (console) printf("console stop requested\n");
    SC_HANDLE svc = openService(SERVICE_STOP);
    if (!svc) return console ? 0 : 1;
    SERVICE_STATUS ss;
    if (!ControlService(svc, SERVICE_CONTROL_STOP, &ss)) {
        // Not running is no failure when it was the console that ran.
        if (!console || GetLastError() != ERROR_SERVICE_NOT_ACTIVE) printf("stop failed: %lu\n", GetLastError());
    } else {
        printf("stop requested\n");
    }
    CloseServiceHandle(svc);
    return 0;
}

int doStatus()
{
    SC_HANDLE svc = openService(SERVICE_QUERY_STATUS);
    if (!svc) return 1;   // openService already printed why (not installed)
    SERVICE_STATUS ss;
    if (!QueryServiceStatus(svc, &ss)) printf("status failed: %lu\n", GetLastError());
    else printf("state=%lu\n", ss.dwCurrentState);
    CloseServiceHandle(svc);
    return 0;
}

namespace {

// Every file (not folder) right in dir.
template <class F> void eachFile(const std::wstring &dir, F f)
{
    WIN32_FIND_DATAW d;
    HANDLE find = FindFirstFileW((dir + L"\\*").c_str(), &d);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) f(dir + L"\\" + d.cFileName);
    } while (FindNextFileW(find, &d));
    FindClose(find);
}

} // namespace

void forgetSelf(const std::wstring &exeDir)
{
    doRemove();
    eachFile(exeDir, [](const std::wstring &file) {
        if (!MoveFileExW(file.c_str(), NULL, MOVEFILE_DELAY_UNTIL_REBOOT))
            say("supd: %ls not left for deletion: %lu\n", file.c_str(), GetLastError());
    });
    if (!MoveFileExW(exeDir.c_str(), NULL, MOVEFILE_DELAY_UNTIL_REBOOT))
        say("supd: its folder not left for deletion: %lu\n", GetLastError());
}

// supd's folder and files may be deleted by the phone's user too - over USB,
// say - not by SYSTEM alone (the author's wish, 2026-12-20): a supd that
// turned itself off (supd.blocked) has exited and holds none of them. Full
// control for SYSTEM, Administrators, Users and Authenticated Users, given
// as the whole DACL of the folder (inherited by what comes later) and of
// every file in it. SetFileSecurityW, not SetNamedSecurityInfoW: that one
// is NTMARTA's on the phone, the other KERNELBASE's. The owner stays SYSTEM:
// one SID only, and it is the DACL that lets a user delete.
void openToUsers(const std::wstring &dir)
{
    PSECURITY_DESCRIPTOR sd = NULL;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;BU)(A;OICI;FA;;;AU)", SDDL_REVISION_1, &sd, NULL)) {
        printf("folder not opened to users: %lu\n", GetLastError());
        return;
    }
    int failed = 0;
    eachFile(dir, [sd, &failed](const std::wstring &file) {
        if (!SetFileSecurityW(file.c_str(), DACL_SECURITY_INFORMATION, sd)) ++failed;
    });
    if (!SetFileSecurityW(dir.c_str(), DACL_SECURITY_INFORMATION, sd)) ++failed;
    LocalFree(sd);
    if (failed) printf("folder opened to users but for %d item(s): %lu\n", failed, GetLastError());
    else printf("folder open to users: %ls\n", dir.c_str());
}

int doRemove()
{
    SC_HANDLE svc = openService(DELETE);
    if (!svc) return 1;
    if (!DeleteService(svc)) printf("remove failed: %lu\n", GetLastError());
    else printf("removed\n");
    CloseServiceHandle(svc);
    return 0;
}

// ----- the service body --------------------------------------------------------

namespace {

SERVICE_STATUS_HANDLE g_statusHandle;
SERVICE_STATUS g_status;
HANDLE g_stopEvent;
std::function<void(HANDLE)> g_body;

void setState(DWORD state)
{
    g_status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    g_status.dwCurrentState = state;
    // Shutdown too: the core then closes cleanly, and supd.log shows whether a
    // phone sends it at all (a restart on a Lumia did not clear the fuse).
    g_status.dwControlsAccepted = (state == SERVICE_RUNNING) ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN : 0;
    g_status.dwWin32ExitCode = NO_ERROR;
    g_status.dwWaitHint = 3000;
    SetServiceStatus(g_statusHandle, &g_status);
}

DWORD WINAPI ctrlHandler(DWORD ctrl, DWORD, LPVOID, LPVOID)
{
    if (ctrl == SERVICE_CONTROL_STOP || ctrl == SERVICE_CONTROL_SHUTDOWN) {
        say("supd: %s asked\n", ctrl == SERVICE_CONTROL_SHUTDOWN ? "shutdown" : "stop");
        setState(SERVICE_STOP_PENDING);
        SetEvent(g_stopEvent);
        return NO_ERROR;
    }
    return ERROR_CALL_NOT_IMPLEMENTED;
}

void WINAPI serviceEntry(DWORD, LPWSTR *)
{
    g_statusHandle = RegisterServiceCtrlHandlerExW(kServiceName, ctrlHandler, NULL);
    if (!g_statusHandle) return;
    g_stopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    setState(SERVICE_RUNNING);
    g_body(g_stopEvent);
    setState(SERVICE_STOPPED);
    CloseHandle(g_stopEvent);
}

} // namespace

void runService(const std::function<void(HANDLE stop)> &body)
{
    g_body = body;
    SERVICE_TABLE_ENTRYW table[] = {
        { const_cast<LPWSTR>(kServiceName), serviceEntry },
        { NULL, NULL }
    };
    if (!StartServiceCtrlDispatcherW(table))
        printf("not started as a service: %lu\n", GetLastError());
}

} // namespace supd
} // namespace sup
