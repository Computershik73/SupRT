// supd.exe - the SupRT background daemon (основной спек §14, дизайн
// docs/superpowers/specs/2026-10-27-background-daemon-design.md).
//
// Нативная сервисная запись (llvm-mingw armv7): линкует ту же SupCore.dll по
// C ABI и переправляет кадры между C ABI и именованным каналом, который
// обслуживает приложение (Relay). Живёт ВНЕ папки установки приложения: из неё
// SCM недоступен.
//
// `run <dataDir>` - так его запускает SCM (install регистрирует эту строку).
// `console <dataDir>` - то же реле на переднем плане (отладка через CMD
// Injector), Ctrl+C или `supd stop` останавливают. Остальные глаголы управляют службой.
// Одно ядро на sup.db: именованный мьютекс не пускает второй run/console.
#include <cstdio>
#include <string>

#include "relay.h"
#include "service.h"
#include "sup_core.h"
#include "toaster.h"
#include "toastinfo.h"

using namespace sup::supd;

namespace {

HANDLE g_consoleStop;

BOOL WINAPI onConsoleCtrl(DWORD)
{
    SetEvent(g_consoleStop);
    return TRUE;
}

// cacert.pem ships next to supd.exe (SupCore/out has it beside SupCore.dll).
std::wstring caFileBesideExe()
{
    wchar_t self[MAX_PATH];
    const DWORD n = GetModuleFileNameW(NULL, self, MAX_PATH);
    std::wstring p(self, n);
    const size_t slash = p.find_last_of(L'\\');
    return (slash == std::wstring::npos ? std::wstring() : p.substr(0, slash + 1)) + L"cacert.pem";
}

int relay(const std::wstring &dataDir, HANDLE stop)
{
    HANDLE one = CreateMutexW(NULL, TRUE, L"Global\\SupRT.supd");
    if (!one || GetLastError() == ERROR_ALREADY_EXISTS) {
        printf("supd: another daemon already owns sup.db\n");
        if (one) CloseHandle(one);
        return 1;
    }
    const std::wstring ca = caFileBesideExe();
    sup_core_config cfg = {};
    cfg.size = sizeof cfg;
    cfg.data_dir = dataDir.c_str();
    cfg.ca_file = ca.c_str();
    cfg.log_categories = "wa,db,ipc";
    // Toasts while the app is away (дизайн фона §4), under the app the data
    // folder belongs to. Declared before the relay: it outlives every onNotify.
    const std::wstring aumid = aumidFromDataDir(dataDir);
    printf("supd: toasts as %ls\n", aumid.empty() ? L"(none: not a package's folder)" : aumid.c_str());
    Toaster toaster(aumid);
    Relay r(cfg);
    r.watchNetwork = true;
    r.onNotify = [&toaster](const sup::wire::Notify &n, bool appInFront) {
        // One line each: why a toast came or did not is otherwise invisible.
        printf("supd: notify %s %s, app %s\n", n.jid.c_str(), n.clear ? "clear" : "new",
               appInFront ? "in front: no toast" : "away");
        // A clear is the app's to do (Shared/toasttag.h says why).
        if (!n.clear && !appInFront)
            toaster.show(n.jid, n.title, n.body);
    };
    const bool ok = r.run(dataDir + L"\\ui\\ui.pipe", stop);
    if (!ok) printf("supd: core did not open in %ls\n", dataDir.c_str());
    ReleaseMutex(one);
    CloseHandle(one);
    return ok ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
    const std::string verb = argc >= 2 ? cleanArg(argv[1]) : std::string();
    const std::string arg2 = argc >= 3 ? cleanArg(argv[2]) : std::string();
    switch (parseVerb(verb)) {
    case Verb::Version: printf("supd abi=%u\n", sup_core_abi()); return 0;
    case Verb::Install: return doInstall(arg2, argc >= 4 ? cleanArg(argv[3]) : std::string());
    case Verb::Start:   return doStart();
    case Verb::Stop:    return doStop();
    case Verb::Status:  return doStatus();
    case Verb::Remove:  return doRemove();
    case Verb::Run: {
        const std::wstring dataDir = widen(arg2);
        // SCM gives a service no stdout: the lines that say why a toast came
        // or did not go to logs\supd.log beside core.log, unbuffered as in
        // console. shortcut: rewritten at each start, no rotation - a size cap
        // when it runs for weeks.
        CreateDirectoryW((dataDir + L"\\logs").c_str(), NULL);
        if (_wfreopen((dataDir + L"\\logs\\supd.log").c_str(), L"w", stdout))
            setvbuf(stdout, NULL, _IONBF, 0);
        runService([&dataDir](HANDLE stop) { relay(dataDir, stop); });
        return 0;
    }
    case Verb::Console: {
        if (arg2.empty()) { printf("supd console <LocalState\\sup>\n"); return 2; }
        // Unbuffered: the console's output often goes to a file on the phone,
        // and a daemon that dies must not take its last lines with it.
        setvbuf(stdout, NULL, _IONBF, 0);
        g_consoleStop = createConsoleStop();  // Ctrl+C sets it, and `supd stop` too
        SetConsoleCtrlHandler(onConsoleCtrl, TRUE);
        const int rc = relay(widen(arg2), g_consoleStop);
        CloseHandle(g_consoleStop);
        return rc;
    }
    default:
        printf("supd: install <LocalState\\sup> [image] | start | stop | status | remove | console <dir> | version\n");
        return 2;
    }
}
