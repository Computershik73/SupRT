// supd.exe - the SupRT background daemon (основной спек §14, дизайн
// docs/superpowers/specs/2026-10-27-background-daemon-design.md).
//
// Нативная сервисная запись (llvm-mingw armv7): линкует ту же SupCore.dll по
// C ABI и переправляет кадры между C ABI и именованным каналом, который
// обслуживает приложение (канал/реле/heartbeat добавляют задачи 3-7 плана
// каркаса). Живёт ВНЕ папки установки приложения: из неё SCM недоступен.
//
// Task 1 - только каркас входа: глагол `version` печатает версию C ABI, чтобы
// запуск на телефоне доказал, что exe грузит SupCore.dll. Остальные глаголы
// (install/start/stop/status/remove/console) наполняют задачи 4-5.
#include <stdio.h>
#include <string.h>

#include "sup_core.h"

int main(int argc, char **argv) {
    const char *verb = argc >= 2 ? argv[1] : "";
    if (strcmp(verb, "version") == 0) {
        printf("supd abi=%u\n", sup_core_abi());
        return 0;
    }
    printf("supd: verbs: version (install/start/stop/status/remove/console - later tasks)\n");
    return 0;
}
