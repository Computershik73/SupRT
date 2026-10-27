// supd.exe - the SupRT background daemon (основной спек §14, дизайн
// docs/superpowers/specs/2026-10-27-background-daemon-design.md).
//
// Нативная сервисная запись (llvm-mingw armv7): линкует ту же SupCore.dll по
// C ABI и переправляет кадры между C ABI и именованным каналом, который
// обслуживает приложение. Живёт ВНЕ папки установки приложения: из неё SCM
// недоступен.
//
// Без аргументов exe запущен службой (SCM) -> runService(). С глаголом - им
// управляют с устройства (через CMD Injector / приложение): install/start/
// stop/status/remove/version. `console` (реле на переднем плане) наполняет
// задача 5.
#include <cstdio>
#include <string>

#include "service.h"
#include "sup_core.h"

using namespace sup::supd;

int main(int argc, char **argv)
{
    if (argc < 2) {          // launched by the service controller
        runService();
        return 0;
    }
    const std::string verb = cleanArg(argv[1]);
    switch (parseVerb(verb)) {
    case Verb::Version: printf("supd abi=%u\n", sup_core_abi()); return 0;
    case Verb::Install: return doInstall(argc >= 3 ? cleanArg(argv[2]) : std::string());
    case Verb::Start:   return doStart();
    case Verb::Stop:    return doStop();
    case Verb::Status:  return doStatus();
    case Verb::Remove:  return doRemove();
    case Verb::Console: printf("console: relay comes in task 5\n"); return 0;
    default:            printf("supd: unknown verb (install/start/stop/status/remove/version)\n"); return 2;
    }
}
