# Фоновый демон SupRT — каркас (Implementation Plan)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Ходячий скелет демона: `supd.exe` ставится/крутится как NT-сервис, канал приложение↔демон несёт реальные кадры ядра, работает WinAPI-heartbeat с подстройкой под ОС, потребление RAM минимально.

**Architecture:** `supd.exe` (нативный armv7, llvm-mingw) линкует `SupCore.dll` по C ABI и переправляет кадры между C ABI и именованным каналом; канал обслуживает приложение (сервер), демон дозванивается. В приложении линк под `ControlClient` переключается `InProcCoreLink → PipeCoreLink`. Протокол, `ControlClient`, модели, БД, страницы не меняются (контракт §14).

**Tech Stack:** C++ (ядро/демон — llvm-mingw C++20, msvcrt, `-static`; приложение — MSVC 2013 C++11/CX); Win32 named pipes + SCM + waitable timers; `Shared/wire` (кадры); host-тесты — llvm-mingw x86_64 + googletest.

**Spec:** [docs/superpowers/specs/2026-10-27-background-daemon-design.md](../specs/2026-10-27-background-daemon-design.md) (дополняет §14 основного спека).

## Global Constraints

- Ядро и демон — llvm-mingw armv7 (msvcrt, `-static`, C++20); каждый образ проходит `phone_link()` + `tools/check_imports.py` (зелёный для ARM и x86), иначе загрузчик телефона молча откажет.
- `Shared/` и `Sup/Data/` компилируются БЕЗ WinRT (`CompileAsWinRT=false`). Новое в `Shared/ipc/` — чистый C++ без WinRT и без Win32, чтобы host-тесты и обе стороны собирали его из одних исходников (как `Shared/wire`).
- Приложение — MSVC 2013: нет `noexcept`/`constexpr`/неявных move-конструкторов/потокобезопасных function-local static. Прямые импорты DLL телефона вне SDK — только в `Sup/Platform/`.
- Приложение зовёт ядро ТОЛЬКО кадрами; данные — только через `sup.db`. Ничто C++ не пересекает границу `SupCore.dll` — C ABI only.
- Нативный exe вне папки установки приложения (из неё SCM недоступен, код 5). Коммиты — прямо в main, по ходу задач.
- Кадры little-endian: `[u32 length][u16 type][u32 reqId][поля]` (`Shared/wire`).

## Review Focus

- **Приложение ещё не подняло канал, когда демон дозванивается** — демон ждёт и повторяет с backoff, не падает (тест в Task 6).
- **Частичный/битый кадр на канале** (TCP/pipe-граница внутри длины, длина-мусор) — `FrameStream` собирает по байтам через границы чтения и отвергает несуразную длину, не роняя поток (тест в Task 2).
- **Сервис уже установлен / уже запущен** — `install` идемпотентен и обновляет путь образа; повторный `start` на `ERROR_SERVICE_ALREADY_RUNNING` — не ошибка (тест в Task 4).
- **DACL канала** — только SYSTEM и это приложение; чужой процесс не подключается (тест в Task 3).
- **Демон умер/перезапущен при живом приложении** — приложение переподключает канал с backoff; один демон за раз (named mutex) (тест в Task 6).

---

## Task 1: `supd.exe` — сборочная цель и каркас входа

**Files:**
- Create: `SupCore/supd/supd.cpp` (entry: разбор глагола / сервисный диспетчер)
- Modify: `SupCore/CMakeLists.txt` (цель `supd`, `phone_link(supd LOCAL $<TARGET_FILE:SupCore>)`), `SupCore.vcxproj.filters` (новые исходники в дерево)
- Test: on-device verification (SCM/exe недоступны host)

**Interfaces:**
- Produces: `supd.exe` рядом с `SupCore.dll`/`sqlite3.dll` в `SupCore/out/<Platform>/<Config>`.

- [ ] **Step 1: Добавить цель `supd` в `SupCore/CMakeLists.txt`** — `add_executable(supd supd/supd.cpp)`, линк импорт-либы `SupCore` (C ABI), `phone_link(supd LOCAL $<TARGET_FILE:SupCore>)`. Глагол по умолчанию без аргументов — сервисный диспетчер (Task 4); `supd version` печатает `sup_core_abi()`.
- [ ] **Step 2: Собрать ARM и x86** — Run: `SupCore/build.cmd ARM Debug` и `SupCore/build.cmd Win32 Debug`. Expected: `supd.exe` создан, `check_imports` печатает «all imports resolve on the device».
- [ ] **Step 3: Проверка на устройстве** — положить `supd.exe` в `C:\Data\Users\Public\Documents\`, через telnet (`scratchpad/wptel.py`) выполнить `supd version`. Expected: печатает `abi=1`.
- [ ] **Step 4: Commit** — `git commit -m "feat(supd): service-exe target that links SupCore"`

## Task 2: `FrameStream` — обрамление кадров над потоком байт

**Files:**
- Create: `Shared/ipc/framestream.h`, `Shared/ipc/framestream.cpp`
- Modify: `tests/CMakeLists.txt` (цель `tst_ipc` или добавить в существующую)
- Test: `tests/tst_framestream.cpp`

**Interfaces:**
- Produces:
  ```cpp
  namespace sup::ipc {
  class FrameStream {
  public:
      // Накопить сырые байты; на каждый собранный кадр зовёт onFrame(frame).
      // Кадр = полезная нагрузка БЕЗ префикса длины.
      void feed(const unsigned char *data, size_t len);
      std::function<void(const std::string &frame)> onFrame;
      // Обернуть кадр для отправки: [u32 length LE][frame].
      static std::string wrap(const std::string &frame);
      // Несуразная длина (> kMaxFrame) -> поток сбрасывается, вернёт false.
      static const uint32_t kMaxFrame = 8u * 1024u * 1024u;
      bool ok() const;
  };
  }
  ```

- [ ] **Step 1: Написать падающие тесты** `tests/tst_framestream.cpp`:
  ```cpp
  TEST(FrameStream, OneFrameRoundTrip);              // wrap -> feed целиком -> onFrame ровно раз, равен исходному
  TEST(FrameStream, SplitAcrossReads);               // wrap, скормить по 1 байту -> ровно один onFrame в конце
  TEST(FrameStream, TwoFramesOneChunk);              // два wrap склеены -> два onFrame по порядку
  TEST(FrameStream, OversizeLengthResetsAndNotOk);   // length > kMaxFrame -> onFrame не зовётся, ok()==false
  TEST(FrameStream, EmptyFrameAllowed);              // длина 0 -> onFrame с ""
  ```
- [ ] **Step 2: Запустить — убедиться, что падают** — Run: `tests/build.cmd && ctest` (цель `tst_framestream`). Expected: FAIL (нет символов).
- [ ] **Step 3: Реализовать `FrameStream`** в `Shared/ipc/framestream.cpp` — буфер-накопитель, читает `u32` LE длину, затем столько байт; переносит остаток между `feed`. Без WinRT/Win32.
- [ ] **Step 4: Запустить — проходят** — Run: `tests/build.cmd && ctest`. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -m "feat(ipc): FrameStream length-prefixed framing"`

## Task 3: Именованный канал — сервер (приложение) и клиент (демон)

**Files:**
- Create: `Sup/Services/PipeServer.h`, `Sup/Services/PipeServer.cpp` (Win32, сторона приложения: сервер + DACL + анонс)
- Create: `SupCore/supd/pipeclient.h`, `SupCore/supd/pipeclient.cpp` (Win32, сторона демона: дозвон)
- Modify: `Sup/Sup.vcxproj`(.filters), `SupCore/CMakeLists.txt`, `SupCore.vcxproj.filters`
- Test: `tests/tst_pipe.cpp` (десктоп-петля llvm-mingw: тестовый сервер + `pipeclient`)

**Interfaces:**
- Consumes: `sup::ipc::FrameStream` (Task 2).
- Produces:
  - Приложение: `class PipeServer { void start(const std::wstring &name); std::function<void(const std::string&)> onFrame; void send(const std::string &frame); bool connected() const; };` — DACL: SYSTEM + текущий AppContainer; имя канала анонсируется в `LocalState\sup\ui\ui.pipe`.
  - Демон: `class PipeClient { bool dial(const std::wstring &name); std::function<void(const std::string&)> onFrame; bool send(const std::string &frame); void close(); };`
  - Формат на проводе — `FrameStream::wrap`.

- [ ] **Step 1: Написать падающий тест** `tests/tst_pipe.cpp` (оба конца на llvm-mingw десктопе, реальный named pipe):
  ```cpp
  TEST(Pipe, DialSendEcho);        // тест-сервер поднимает pipe, PipeClient дозванивается, обмен кадром в обе стороны
  TEST(Pipe, DaclRejectsStranger); // подключение без нужного SID отклонено (проверка DACL)
  ```
- [ ] **Step 2: Запустить — падает** — Run: `tests/build.cmd && ctest -R Pipe`. Expected: FAIL.
- [ ] **Step 3: Реализовать `pipeclient` (демон) и десктоп-тест-сервер** — `CreateFile` к `\\.\pipe\<name>`, байты через `FrameStream`; overlapped-чтение в своём потоке. DACL собирает тест-сервер.
- [ ] **Step 4: Реализовать `PipeServer` (приложение)** — `CreateNamedPipeW` с `SECURITY_ATTRIBUTES` (DACL: SYSTEM + `CreateWellKnownSid`/токен приложения), `ConnectNamedPipe`, анонс имени в `ui.pipe`. (Собирается только MSVC — проверяется в Task 6 на устройстве; host-тест покрывает протокол и DACL через llvm-mingw тест-сервер.)
- [ ] **Step 5: Запустить — проходит** — Run: `tests/build.cmd && ctest -R Pipe`. Expected: PASS.
- [ ] **Step 6: Commit** — `git commit -m "feat(ipc): named-pipe transport (app server, daemon client)"`

## Task 4: Жизненный цикл сервиса в `supd`

**Files:**
- Create: `SupCore/supd/service.h`, `SupCore/supd/service.cpp` (SCM-обёртки + сервисный диспетчер)
- Modify: `SupCore/supd/supd.cpp` (разбор глаголов)
- Test: `tests/tst_supd_args.cpp` (чистый разбор глагола/очистка аргумента — host); SCM — на устройстве

**Interfaces:**
- Produces: глаголы `install [<образ>]` / `start` / `stop` / `status` / `remove` / `console`; `std::string cleanArg(const char*)` (убрать обрамляющие whitespace/control — консоль телефона шлёт `status\r`). Сервис: `SERVICE_WIN32_OWN_PROCESS`, `SERVICE_AUTO_START`.

- [ ] **Step 1: Написать падающий тест** `tests/tst_supd_args.cpp`:
  ```cpp
  TEST(SupdArgs, CleanStripsTrailingCR);   // "status\r" -> "status"
  TEST(SupdArgs, VerbParse);               // "install" -> Verb::Install; неизвестное -> Verb::Unknown
  ```
- [ ] **Step 2: Запустить — падает** — Run: `tests/build.cmd && ctest -R SupdArgs`. Expected: FAIL.
- [ ] **Step 3: Реализовать разбор глаголов + `cleanArg`** в `service.cpp`; SCM-обёртки: `OpenSCManagerW`/`CreateServiceW(... SERVICE_AUTO_START ...)`/`StartServiceW`/`ControlService`/`QueryServiceStatus`/`DeleteService`; `install` идемпотентен (на `ERROR_SERVICE_EXISTS` — `ChangeServiceConfigW` с новым путём образа); `start` на `ERROR_SERVICE_ALREADY_RUNNING` — успех. Сервисный диспетчер: `StartServiceCtrlDispatcherW` + `RegisterServiceCtrlHandlerExW` + `SetServiceStatus`.
- [ ] **Step 4: Запустить — проходит (host-часть)** — Run: `tests/build.cmd && ctest -R SupdArgs`. Expected: PASS.
- [ ] **Step 5: Проверка на устройстве** — через telnet: `supd install C:\Data\Users\Public\Documents\supd.exe`, `supd status` (ожидать `state=1`), `supd start`, `supd status` (`state=4`), `supd stop`, `supd remove`. Expected: соответствующие ответы без ошибок прав.
- [ ] **Step 6: Commit** — `git commit -m "feat(supd): NT-service lifecycle (install/start/stop/status/remove)"`

## Task 5: Реле C ABI ↔ канал в демоне

**Files:**
- Create: `SupCore/supd/relay.h`, `SupCore/supd/relay.cpp`
- Modify: `SupCore/supd/supd.cpp` (сервисная ветка запускает реле)
- Test: `tests/tst_relay.cpp` (реле поверх заглушки ядра + петли канала, host)

**Interfaces:**
- Consumes: C ABI (`sup_core_open/post/close`, `sup_frame_fn`), `PipeClient` (Task 3), `FrameStream` (Task 2).
- Produces: `class Relay { Relay(const sup_core_config&); bool run(const std::wstring &pipeName, const volatile LONG *stop); };` — поднимает ядро, дозванивается до канала приложения, перекладывает: кадр из канала → `sup_core_post`; колбэк ядра → `PipeClient::send`. `data_dir` указывает в LocalState приложения (§5 дизайна).

- [ ] **Step 1: Написать падающий тест** `tests/tst_relay.cpp`:
  ```cpp
  TEST(Relay, FrameFromPipeReachesCore);   // кадр с тест-сервера -> заглушка ядра получила его в sup_core_post
  TEST(Relay, CoreCallbackReachesPipe);    // заглушка дёргает колбэк -> тест-сервер получил кадр
  ```
  (Заглушка ядра — тестовая реализация C ABI; линкуется вместо `SupCore` в этой цели.)
- [ ] **Step 2: Запустить — падает** — Run: `tests/build.cmd && ctest -R Relay`. Expected: FAIL.
- [ ] **Step 3: Реализовать `Relay`** — колбэк ядра (на dispatch-потоке) копирует байты и шлёт через `PipeClient`; кадры из канала идут в `sup_core_post`. Ничего C++ не пересекает C ABI.
- [ ] **Step 4: Запустить — проходит** — Run: `tests/build.cmd && ctest -R Relay`. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -m "feat(supd): relay C ABI <-> pipe"`

## Task 6: `PipeCoreLink` в приложении + выбор линка

**Files:**
- Create: `Sup/Services/PipeCoreLink.h`, `Sup/Services/PipeCoreLink.cpp`
- Modify: `Sup/Services/AppHost.cpp`(.h) (выбор линка по настройке фона), `Sup/Sup.vcxproj`(.filters)
- Test: `tests/tst_corelink_select.cpp` (чистый выбор линка, host) + проверка сквозняка на устройстве

**Interfaces:**
- Consumes: `CoreLink` (база), `PipeServer` (Task 3), `Relay`/`supd` (Task 5).
- Produces: `class PipeCoreLink : public Sup::Services::CoreLink { explicit PipeCoreLink(Windows::UI::Core::CoreDispatcher^); void Open(std::function<void(int)> done); virtual void Post(const std::string&) override; };` — поднимает `PipeServer`, анонсирует канал, ждёт дозвон демона (backoff), кадры демона → `_sink` на UI-потоке. Выбор линка в `AppHost`: фон включён → `PipeCoreLink`, иначе `InProcCoreLink` (та же `CoreLink` сверху).

- [ ] **Step 1: Написать падающий тест** `tests/tst_corelink_select.cpp` — `chooseLink(bool backgroundEnabled)` возвращает тег `Pipe`/`InProc`:
  ```cpp
  TEST(CoreLinkSelect, BackgroundOnPicksPipe);
  TEST(CoreLinkSelect, BackgroundOffPicksInProc);
  ```
  (Логика выбора — чистая функция в `AppHost`, тестируемая без WinRT.)
- [ ] **Step 2: Запустить — падает** — Run: `tests/build.cmd && ctest -R CoreLinkSelect`. Expected: FAIL.
- [ ] **Step 3: Реализовать выбор + `PipeCoreLink`** — `Post` до дозвона копит в `_pending` (как `InProcCoreLink`); дозвон демона → слив; разрыв → переподключение с backoff (Review Focus). Один демон за раз — проверяется его named mutex.
- [ ] **Step 4: Запустить — проходит (host-часть)** — Run: `tests/build.cmd && ctest -R CoreLinkSelect`. Expected: PASS.
- [ ] **Step 5: Сквозняк на устройстве** — собрать приложение (ARM), установить и запустить `supd` (Task 4), включить фон в отладочной настройке. Expected: приложение получает реальный кадр `State` ОТ демона (не из in-proc ядра) — видно в логе `ipc`; демон до подъёма канала ждёт и дозванивается (Review Focus: порядок старта).
- [ ] **Step 6: Commit** — `git commit -m "feat(app): PipeCoreLink and background link selection"`

## Task 7: Heartbeat на WinAPI с подстройкой под ОС

**Files:**
- Create: `Shared/ipc/heartbeat.h`, `Shared/ipc/heartbeat.cpp` (чистая `HeartbeatSchedule` — расчёт интервала по состоянию ОС)
- Create: `SupCore/supd/heartbeat_win.cpp` (WinAPI-петля: waitable timer + события сервис-контроллера)
- Modify: `SupCore/supd/service.cpp` (обработчик принимает `SERVICE_CONTROL_POWEREVENT`), `SupCore/supd/relay.cpp` (петля крутит heartbeat)
- Test: `tests/tst_heartbeat.cpp` (чистый расчёт интервала, host)

**Interfaces:**
- Produces:
  ```cpp
  namespace sup::ipc {
  enum class OsState { Active, ScreenOff, LowPower };
  class HeartbeatSchedule {
  public:
      void setOsState(OsState);
      // Следующий интервал в мс: Active -> kActiveMs, ScreenOff/LowPower -> дольше (экономия).
      unsigned nextIntervalMs() const;
      static const unsigned kActiveMs = 20000;
      static const unsigned kIdleMs   = 120000;
  };
  }
  ```
  Петля демона (`heartbeat_win.cpp`): `CreateWaitableTimerW` + `WaitForMultipleObjects(stop, timer)`; на тик — keepalive-проверка соединения и `SetServiceStatus` checkpoint; `SERVICE_CONTROL_POWEREVENT`/подсказки сети меняют `OsState` (подстройка под ОС). Heartbeat внутренний — нового кадра протокола не вводит (контракт §14).

- [ ] **Step 1: Написать падающий тест** `tests/tst_heartbeat.cpp`:
  ```cpp
  TEST(Heartbeat, ActiveIsFast);     // OsState::Active -> kActiveMs
  TEST(Heartbeat, ScreenOffBacksOff);// OsState::ScreenOff -> kIdleMs
  ```
- [ ] **Step 2: Запустить — падает** — Run: `tests/build.cmd && ctest -R Heartbeat`. Expected: FAIL.
- [ ] **Step 3: Реализовать `HeartbeatSchedule`** (чистая) и `heartbeat_win.cpp` (WinAPI-петля + хук `OsState` из обработчика сервиса).
- [ ] **Step 4: Запустить — проходит (host-часть)** — Run: `tests/build.cmd && ctest -R Heartbeat`. Expected: PASS.
- [ ] **Step 5: Проверка на устройстве** — демон крутится, в логе виден тик heartbeat с ожидаемым интервалом; при гашении экрана интервал растёт. Expected: соответствует `HeartbeatSchedule`.
- [ ] **Step 6: Commit** — `git commit -m "feat(supd): WinAPI heartbeat with OS-adaptive interval"`

## Task 8: Минимальный RAM

**Files:**
- Modify: `SupCore/CMakeLists.txt` (флаги цели `supd`: `--gc-sections`, `--icf=safe`, `--strip` в Release; не тянуть mfplat/mfreadwrite/shcore, если демону не нужны — отдельный `phone_link` без них для `supd`)
- Test: измерение на устройстве (`tlist`), без host-юнит-теста

**Interfaces:**
- Consumes: всё предыдущее.

- [ ] **Step 1: Урезать линк `supd`** — убрать из его `phone_link` библиотеки, которые тянет только видеотумбнейлер baileys, если ядро демона их не использует; `--gc-sections`/`--icf=safe`; Release `--strip-all`.
- [ ] **Step 2: Собрать ARM Release** — Run: `SupCore/build.cmd ARM Release`. Expected: `check_imports` зелёный.
- [ ] **Step 3: Замер на устройстве** — демон запущен и держит соединение; через telnet `tlist` найти `supd.exe`, записать рабочий набор. Expected: задокументировать фактический RSS как базовую линию (бюджет уточнить по факту; цель — единицы-десятки МБ, не как весь UI).
- [ ] **Step 4: Commit** — `git commit -m "chore(supd): trim link for minimal footprint; record RSS baseline"`

---

## Вне области этого плана (следующие планы)

- Авто-установка из приложения через локальный telnet (127.0.0.1:23) с откатом на ручную команду (§7 дизайна) — отдельный план: нужен устойчивый скрейпер консоли (посимвольный echo-storm, как в пробах).
- Тосты из демона (`notify::collect()` → нативный WinRT) и баннер (§4 дизайна).
- Кросс-sandbox WAL на железе (§10 дизайна, п.1) — проверить до переноса реального дата-плана; в каркасе демон держит `data_dir` приложения, но полная проверка WAL — отдельно.
- Полная устойчивость к ребуту и обновлению образа.
