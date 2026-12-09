# Этап 0: проверки на устройстве — план реализации

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** закрыть этап 0 (spec §15): одной кнопкой на телефоне и в эмуляторе проверить всё, на что опирается этап 1, и записать итог в spec §16.

**Architecture:** проверки ядра идут по обычному шву — кадр `SelfTest` от UI, ответ `Reply`, потом `SelfTestReport` с текстом отчёта (тот же путь пройдёт и через канал демона, §14). Ядро гоняет их на своём рабочем потоке, не на `sup-dispatch`. Проверки приложения (свой `std::thread`, загрузка `sqlite3.dll`, вызов через `lib/appimports` из `Sup/Platform/`) идут на пуле потоков; MainPage склеивает два отчёта, показывает и пишет в `OutputDebugString`. Сборка начинает проверять `Sup.exe` (`check_imports`), а `tests/` получает каркас хост-тестов, нужный этапу 1.

**Tech Stack:** llvm-mingw (C++20, ядро и хост-тесты, googletest из `deps/baileys-cpp/third_party/googletest`), MSVC 2013 C++/CX (приложение), baileys-cpp `wa::net` (Winsock + mbedTLS), Python 3 (`tools/`).

**Spec:** `docs/superpowers/specs/2026-10-21-suprt-design.md` (§5.4, §7.2, §7.6, §10, §13, §15 этап 0, §16)

## Global Constraints

- Приложение — C++11 из подмножества MSVC 2013: нет `noexcept`, `constexpr`, `namespace a::b {`, неявных move; локальные `static` не потокобезопасны (§12.2).
- UI-поток никогда не ждёт: ни сети, ни файлов, ни `task::get()`/`wait()`, ни замков (§7.2).
- Через `SupCore.dll` — только C ABI, кадры; C ABI не меняется (`SUP_CORE_ABI_VERSION 1`).
- Кадры только SupRT нумеруются с `0x100` (§5.4); `kProtocolVersion` остаётся 14.
- Прямые импорты из DLL телефона вне SDK — только в `Sup/Platform/`, файл компилируется с `WINAPI_FAMILY=WINAPI_FAMILY_DESKTOP_APP` (§7.6, §12.1); символ обязан быть в `lib/phone/exports_index.tsv`.
- Ядро: стиль Sup — файлы lowercase, члены с `_`, `namespace sup::…` (§12.4). Приложение: PascalCase, отступ табами, как в шаблоне.
- Каждый заголовок начинается с комментария «почему так» (§12.5); комментарии в коде — по-английски, документы — по-русски.
- Перед коммитом: `MSBuild Sup.sln` Debug для `ARM` и `Win32` без ошибок.

## Review Focus

1. **Нет сети / режим «в самолёте»:** проверка `tls` заканчивается строкой `FAIL` за ≤ 15 с, `SelfTestReport` всё равно приходит, UI не замирает. — тест в задаче 2: `SelfTest.RunCheckReportsThrowAsFail` (исключение проверки → строка FAIL, не падение) + ручной шаг в задаче 5.
2. **Двойное нажатие «Self-test»:** второй запрос получает `Reply{BadRequest, "self-test running"}`, второго потока нет. — ручная проверка в задаче 5, ветка кода в задаче 2.
3. **Нет или испорчен `cacert.pem`:** `tls FAIL <текст NetError>`, не падение. — покрыто тестом `RunCheckReportsThrowAsFail` (тот же путь — исключение внутри проверки).
4. **Исключение на рабочем потоке ядра** роняет процесс (`std::terminate`): всё тело потока — в `try`/`catch(...)`. — тест `RunCheckReportsThrowAsFail` + проверка `catch(...)` на ревью.
5. **Ответ ядра после ухода со страницы / при закрытии:** колбэк не трогает удалённую страницу (держит `WeakReference`), `~CoreHost` ждёт поток проверок. — ревью задачи 4.

---

### Task 1: Кадры `SelfTest` / `SelfTestReport` и каркас хост-тестов

**Files:**
- Modify: `Shared/wire/wire.h` (enum `Type`), `Shared/wire/protocol.h`, `Shared/wire/protocol.cpp`
- Create: `tests/CMakeLists.txt`, `tests/build.cmd`, `tests/tst_wire.cpp`
- Modify: `.gitignore` (`/tests/out/`), `CLAUDE.md` (раздел Build: как запустить тесты)

**Interfaces:**
- Produces: `Type::SelfTest = 0x103` (UI → ядро, тело пустое), `Type::SelfTestReport = 0x104` (ядро → UI). `struct SelfTest { static const Type kType = Type::SelfTest; };`, `struct SelfTestReport { static const Type kType = Type::SelfTestReport; std::string text; };`. `std::string encode(uint32_t reqId, const SelfTest &)`, `std::string encode(uint32_t reqId, const SelfTestReport &)`, `void decode(const std::string &body, SelfTestReport &)`. Правило: ядро отвечает на `SelfTest` сразу `Reply`, позже шлёт один `SelfTestReport` с **тем же `reqId`**.
- Produces: `tests/build.cmd` — `cmake` (llvm-mingw-x86_64.cmake, Ninja) в `tests\out`, сборка, `ctest --output-on-failure`; цель `tst_wire`.

- [ ] **Step 1: Каркас `tests/`.** `tests/CMakeLists.txt`: `project(SupTests CXX)`, C++20, `add_subdirectory(${SUP_ROOT}/deps/baileys-cpp/third_party/googletest …)` с `gtest_force_shared_crt OFF`, `INSTALL_GTEST OFF`; цель `tst_wire` из `tst_wire.cpp` + `Shared/wire/wire.cpp` + `Shared/wire/protocol.cpp`, `gtest_main`, `gtest_discover_tests`. Отдельная статическая библиотека `wire_cxx11` из тех же двух файлов с `CXX_STANDARD 11` и `-Werror=c++14-extensions` — только чтобы C++14+ не просочился в общий код (§13). `tests/build.cmd` — по образцу `SupCore/build.cmd` (те же `CMAKE`/`NINJA`/`LLVM_MINGW`, конфигурация один раз, `locked.cmake` вокруг configure и build).
- [ ] **Step 2: Падающий тест.** В `tests/tst_wire.cpp`:

```cpp
TEST(Wire, SelfTestRoundTrip) {
    auto bytes = sup::wire::encode(7, sup::wire::SelfTest());
    sup::wire::FrameBuffer buf; buf.append(bytes.data(), bytes.size());
    sup::wire::Frame f; ASSERT_TRUE(buf.next(&f));
    EXPECT_EQ(f.type, sup::wire::Type::SelfTest);
    EXPECT_EQ(f.reqId, 7u);
    EXPECT_TRUE(f.body.empty());
}
TEST(Wire, SelfTestReportRoundTrip) {
    sup::wire::SelfTestReport r; r.text = "exception ok\ntls FAIL timeout\n";
    auto bytes = sup::wire::encode(9, r);
    sup::wire::FrameBuffer buf; buf.append(bytes.data(), bytes.size());
    sup::wire::Frame f; ASSERT_TRUE(buf.next(&f));
    EXPECT_EQ(f.type, sup::wire::Type::SelfTestReport);
    EXPECT_EQ(f.reqId, 9u);
    sup::wire::SelfTestReport back; sup::wire::decode(f.body, back);
    EXPECT_EQ(back.text, r.text);
}
TEST(Wire, SelfTestReportTruncatedThrows) {
    sup::wire::SelfTestReport r; r.text = "abc";
    auto bytes = sup::wire::encode(1, r);
    sup::wire::FrameBuffer buf; buf.append(bytes.data(), bytes.size());
    sup::wire::Frame f; ASSERT_TRUE(buf.next(&f));
    sup::wire::SelfTestReport back;
    EXPECT_THROW(sup::wire::decode(f.body.substr(0, f.body.size() - 1), back), sup::wire::Error);
}
```

- [ ] **Step 3: Запуск — падает.** `tests\build.cmd` → ошибка компиляции: нет `SelfTest`.
- [ ] **Step 4: Кадры.** В enum после `Resume`: `SelfTest = 0x103, SelfTestReport` с комментарием «phase 0 on-device checks, kept as a diagnostic: the emulator and the phone differ (0xC000007B taught that)». В `protocol.h` — две структуры в разделе SupRT, encode/decode рядом с `Resume`; `SelfTest` кодируется как `Resume` (`empty(...)`), `SelfTestReport` — одной строкой через тот же `Writer`/`Reader`, что у строковых полей Sup.
- [ ] **Step 5: Запуск — проходит.** `tests\build.cmd` → `100% tests passed`, `wire_cxx11` собрана.
- [ ] **Step 6: Коммит.** `git commit -m "Add SelfTest frames and the host test skeleton"` (+ строки в `.gitignore`, `CLAUDE.md`).

### Task 2: Проверки ядра

**Files:**
- Create: `SupCore/host/selftest.h`, `SupCore/host/selftest.cpp` (без сети), `SupCore/host/selftest_net.cpp` (TLS)
- Modify: `SupCore/host/corehost.h`, `SupCore/host/corehost.cpp`, `SupCore/CMakeLists.txt`, `SupCore/SupCore.vcxproj` (элементы для обзора)
- Test: `tests/tst_selftest.cpp`, `tests/CMakeLists.txt` (цель `tst_selftest`: `selftest.cpp`, `-lbcrypt`)

**Interfaces:**
- Consumes: кадры задачи 1.
- Produces (namespace `sup::host`):
  - `struct Check { std::string name; bool ok = false; std::string detail; };`
  - `Check runCheck(const std::string &name, const std::function<std::string()> &fn);` — `ok`, если `fn` вернула (её строка → `detail`); исключение → `ok=false`, `detail` = `what()` или `"unknown exception"`; плюс `" (N ms)"` в конце `detail`.
  - `std::string checkException();` — бросает `std::runtime_error` из функции `[[gnu::noinline]]` и ловит; бросает `std::logic_error`, если не поймано.
  - `std::string checkThread();` — `std::thread` пишет `std::atomic<int>` = 42, `join`; иначе бросает.
  - `std::string checkEntropy();` — `BCryptGenRandom(nullptr, buf, 32, BCRYPT_USE_SYSTEM_PREFERRED_RNG)`; бросает при ошибке NTSTATUS или если все 32 байта одинаковы; `detail` — первые 4 байта hex.
  - `std::string checkTls(const std::filesystem::path &caFile);` (в `selftest_net.cpp`) — `wa::net::connect("web.whatsapp.com", 443, true, {.tlsCaFile = caFile.string()}, wa::net::deadlineIn(15000))`, запрос `GET /ws/chat HTTP/1.1` с `Host: web.whatsapp.com`, `Upgrade: websocket`, `Connection: Upgrade`, `Sec-WebSocket-Version: 13`, `Sec-WebSocket-Key` (base64 16 случайных байт), `Origin: https://web.whatsapp.com`; читает до `\r\n`; успех — строка начинается с `HTTP/1.1 101`, `detail` — эта строка; иначе бросает с ней.
  - `std::string formatReport(const std::vector<Check> &checks);` — по строке на проверку: `"<name> ok <detail>\n"` или `"<name> FAIL <detail>\n"`.
  - `std::string runSelfTest(const std::filesystem::path &caFile);` — `exception`, `thread`, `entropy`, `tls` по порядку через `runCheck`, затем `formatReport`.

- [ ] **Step 1: Падающие тесты** в `tests/tst_selftest.cpp`:

```cpp
using namespace sup::host;
TEST(SelfTest, ExceptionThreadEntropyPassOnHost) {
    EXPECT_TRUE(runCheck("exception", checkException).ok);
    EXPECT_TRUE(runCheck("thread", checkThread).ok);
    EXPECT_TRUE(runCheck("entropy", checkEntropy).ok);
}
TEST(SelfTest, RunCheckReportsThrowAsFail) {
    Check c = runCheck("tls", [] () -> std::string { throw std::runtime_error("no route"); });
    EXPECT_FALSE(c.ok);
    EXPECT_EQ(c.detail.rfind("no route", 0), 0u);
}
TEST(SelfTest, FormatReport) {
    std::vector<Check> v = {{"exception", true, "caught (0 ms)"}, {"tls", false, "timeout (15000 ms)"}};
    EXPECT_EQ(formatReport(v), "exception ok caught (0 ms)\ntls FAIL timeout (15000 ms)\n");
}
```

- [ ] **Step 2: Запуск — падает** (`tests\build.cmd`: нет `selftest.h`).
- [ ] **Step 3: `selftest.h/.cpp`, `selftest_net.cpp`** по сигнатурам выше. Заголовок `selftest.h` — комментарий: зачем (этап 0 и диагностика: телефон и эмулятор отличаются), что каждая проверка доказывает (libc++/libunwind исключения в DLL, `std::thread` на потоках Win32, `BCryptGenRandom` — энтропия mbedTLS, Winsock + DNS + mbedTLS + `cacert.pem` до WhatsApp), почему TLS в отдельном файле (хост-тест без baileys). `SupCore/CMakeLists.txt`: оба `.cpp` в `SupCore`.
- [ ] **Step 4: Запуск — проходит** (`tests\build.cmd`).
- [ ] **Step 5: `CoreHost` отвечает на `SelfTest`.** В `onFrame` (после проверки `greeted_`): если `selfTestRunning_` — `Reply{BadRequest, "self-test running"}`; иначе `Reply{}` сразу, `selfTestRunning_ = true`, старый `selfTest_` (если joinable) — `join`, новый `std::thread selfTest_` выполняет `runSelfTest(config_.caFile)` внутри `try { … } catch (...) { text = "self-test crashed\n"; }` и делает `dispatcher_.post([this, reqId, text] { selfTestRunning_ = false; emit(encode(reqId, SelfTestReport{text})); })`. Члены: `std::thread selfTest_;` и `bool selfTestRunning_ = false;` (только поток dispatch). `stop()`: сначала `join` `selfTest_`, потом `dispatcher_.stop()`. Комментарий в `corehost.h` (шапка) дополняется: `SelfTest` — первая команда, которую ядро исполняет.
- [ ] **Step 6: Сборка ядра обеих платформ.** `SupCore\build.cmd ARM Debug` и `SupCore\build.cmd Win32 Debug` → `all imports resolve on the device` для обеих DLL.
- [ ] **Step 7: Коммит.** `git commit -m "Run the phase 0 checks in the core on SelfTest"`.

### Task 3: `check_imports` проверяет `Sup.exe`

**Files:**
- Modify: `tools/check_imports.py`
- Create: `tools/test_check_imports.py`
- Modify: `Sup/Sup.vcxproj` (пост-сборка), `CLAUDE.md` (снять оговорку, что `Sup.exe` не проверяется — если она есть в разделе Rules)

**Interfaces:**
- Produces: `check_imports.py [--local DIR_OR_DLL ...] [--framework APPX ...] image [...]` — прежний вызов без ключей работает как раньше (так его зовёт `phone_link()`).
- Produces: функция `resolve(dll, name, by_dll, local, framework) -> (ok: bool, note: str)` — чистая, её тестирует `test_check_imports.py`.

Как разрешается импорт (по порядку):
1. DLL из `--local` (файл или все `*.dll` папки) — по её собственным экспортам (`llvm-readobj --coff-exports`): `SupCore.dll`, `sqlite3.dll`.
2. DLL из `--framework` (`.appx` фреймворка VCLibs: DLL внутри читаются из zip во временную папку) — `vccorlib120*_app.dll`, `msvcp120*_app.dll`, `msvcr120*_app.dll`.
3. `api-ms-win-*` — набор API: хост по первому совпавшему префиксу, затем как обычная DLL по индексу. Таблица (факты схемы наборов API Windows 8.1):
   `api-ms-win-core-com-` → combase.dll; `api-ms-win-core-winrt-` → combase.dll; `api-ms-win-core-rtlsupport-` → ntdll.dll, kernelbase.dll; `api-ms-win-security-sddl-` / `-lsalookup-` → sechost.dll; `api-ms-win-security-` → kernelbase.dll, sechost.dll; `api-ms-win-core-` → kernelbase.dll; прочие `api-ms-win-` → kernelbase.dll. Символ принят, если его экспортирует любой из хостов строки.
4. Иначе — `lib/phone/exports_index.tsv`, как сейчас.

- [ ] **Step 1: Падающий тест** `tools/test_check_imports.py` (`unittest`, без файлов на диске — словари):

```python
by_dll = {"kernelbase.dll": {"AcquireSRWLockExclusive", "GetTokenInformation"},
          "combase.dll": {"RoInitialize"}}
local = {"supcore.dll": {"sup_core_abi"}}
framework = {"vccorlib120d_app.dll": {"?GetCmdArguments@Details@Platform@@YAPAPA_WPAH@Z"}}
def ok(dll, name): return resolve(dll, name, by_dll, local, framework)[0]
class Resolve(unittest.TestCase):
    def test_api_set_core(self):   self.assertTrue(ok("api-ms-win-core-synch-l1-2-0.dll", "AcquireSRWLockExclusive"))
    def test_api_set_winrt(self):  self.assertTrue(ok("api-ms-win-core-winrt-l1-1-0.dll", "RoInitialize"))
    def test_api_set_missing(self):self.assertFalse(ok("api-ms-win-core-synch-l1-2-0.dll", "NoSuchFunction"))
    def test_local(self):          self.assertTrue(ok("SupCore.dll", "sup_core_abi"))
    def test_local_missing(self):  self.assertFalse(ok("SupCore.dll", "sup_core_gone"))
    def test_framework(self):      self.assertTrue(ok("vccorlib120d_app.DLL", "?GetCmdArguments@Details@Platform@@YAPAPA_WPAH@Z"))
    def test_plain(self):          self.assertTrue(ok("KERNELBASE.dll", "GetTokenInformation"))
    def test_unknown_dll(self):    self.assertFalse(ok("KERNEL32.dll", "Sleep"))
```

- [ ] **Step 2: Запуск — падает.** `python -I tools/test_check_imports.py` → `ImportError: resolve`.
- [ ] **Step 3: Реализация** `resolve` и ключей `--local` / `--framework` в `check_imports.py`; docstring дополнить таблицей «как разрешается импорт» (из этой задачи). Без ключей поведение прежнее.
- [ ] **Step 4: Запуск — проходит**, и прежний вызов цел: `python tools/check_imports.py SupCore/out/ARM/Debug/SupCore.dll` → `all imports resolve on the device`.
- [ ] **Step 5: Пост-сборка `Sup.exe`.** В `Sup.vcxproj` — `PostBuildEvent` (все конфигурации): `python "$(SupRoot)tools\check_imports.py" --local "$(SupCoreOut)" --framework "<SDK>\ExtensionSDKs\Microsoft.VCLibs\12.0\AppX\<Debug|Retail>\<ARM|x86>\Microsoft.VCLibs.<arm|x86>[.Debug].12.00.Phone.appx" "$(TargetPath)"`, где путь SDK — `$(MSBuildProgramFiles32)\Microsoft SDKs\Windows Phone\v8.1`, `Debug|Retail` и суффикс `.Debug` — по `$(Configuration)`, `arm|x86` — по `$(Platform)` (`Win32` → `x86`). `LLVM_MINGW` — то же значение по умолчанию, что в `build.cmd`, если переменная не задана.
- [ ] **Step 6: Проверка.** `MSBuild Sup.sln` Debug `ARM` и `Win32` → в выводе `Sup.exe: N imports from …` и `all imports resolve on the device`. Если на x86 не находятся только x86-имена KERNELBASE (`Interlocked*`): индекс снят с ARM — добавить их в `resolve` как принятые для `i386`-образа с комментарием, другие пропуски не прятать.
- [ ] **Step 7: Коммит.** `git commit -m "Check Sup.exe's imports after every build"`.

### Task 4: Проверки приложения, `Platform/`, `lib/appimports`, кнопка на MainPage

**Files:**
- Create: `lib/appimports/kernelbase_app.def`, `lib/appimports/kernelbase_app_x86.def`, `lib/appimports/ARM/kernelbase_app.lib`, `lib/appimports/Win32/kernelbase_app.lib`, `lib/appimports/README.md`, `tools/make_appimports.cmd`
- Create: `Sup/Platform/AppContainer.h`, `Sup/Platform/AppContainer.cpp`
- Create: `Sup/Services/SelfTest.h`, `Sup/Services/SelfTest.cpp`
- Modify: `Sup/Services/ControlClient.h/.cpp`, `Sup/Pages/MainPage.xaml(.h/.cpp)`, `Sup/Strings/en-US/Resources.resw`, `Sup/Sup.vcxproj`, `Sup/Sup.vcxproj.filters`

**Interfaces:**
- Consumes: `SelfTest` / `SelfTestReport` (задача 1); проверка импортов `Sup.exe` (задача 3) ловит ошибку в `.def`.
- Produces:
  - `namespace Sup { namespace Native { bool QueryIsAppContainer(bool &isAppContainer, unsigned long &error); } }` — **`Native`, не `Platform`**: `Sup::Platform` затенил бы `::Platform` C++/CX во всём `namespace Sup`. Тело: `GetTokenInformation(GetCurrentProcessToken(), TokenIsAppContainer, &value, sizeof value, &len)` (псевдо-дескриптор токена Windows 8, без `OpenProcessToken`); `false` + `GetLastError()` при отказе.
  - `void ControlClient::SelfTest(std::function<void(const std::string &report)> done);` — один запрос за раз; `done` зовётся на UI-потоке ровно один раз: текстом `SelfTestReport`, или `"core: <Reply.error>\n"`, если `Reply` с ошибкой, или `"core: not ready\n"`, если `!IsReady()`.
  - `void Sup::Services::RunAppSelfTest(std::function<void(const std::string &report)> done);` — на пуле (`create_task`) строки `app-thread`, `sqlite`, `appcontainer` в формате ядра (`"<name> ok|FAIL <detail>\n"`), `done` — на UI (`task_continuation_context::use_current()`, вызывается с UI-потока), цепочка кончается продолжением с `task<T>` и `get()` в `try`.

- [ ] **Step 1: `lib/appimports`.** `kernelbase_app.def`: `LIBRARY KERNELBASE.dll`, `EXPORTS GetTokenInformation`; `_x86.def`: `GetTokenInformation@20`. `tools/make_appimports.cmd` делает обе `.lib` (`llvm-dlltool -m arm -d … -l ARM\…`, `-m i386 -k -d … -l Win32\…`). `README.md` — таблица «символ → DLL → кто использует» (`GetTokenInformation` → KERNELBASE.DLL → `Platform/AppContainer`) и правило: символ — в оба `.def`, пересобрать скриптом, проверить по `lib/phone/exports_index.tsv` (`GetTokenInformation\tKERNELBASE.DLL` там есть).
- [ ] **Step 2: `Platform/AppContainer`.** Шапка `.h`: почему не WinRT (в SDK 8.1 нет способа узнать токен процесса), DLL — KERNELBASE, проверено на (заполняется в задаче 5). В `Sup.vcxproj` для `Platform\AppContainer.cpp`: `PreprocessorDefinitions` `WINAPI_FAMILY=WINAPI_FAMILY_DESKTOP_APP;%(…)`, `CompileAsWinRT=false`, `PrecompiledHeader NotUsing`; `kernelbase_app.lib` + `$(SupRoot)lib\appimports\$(Platform)` в `Link`.
- [ ] **Step 3: `ControlClient::SelfTest`.** Хранит `_selfTestReqId` и `_selfTestDone`; в `OnFrame`: `Reply` с этим `reqId` и ошибкой → `done("core: …")`, без ошибки — ждать; `SelfTestReport` с этим `reqId` → `done(text)`, сброс.
- [ ] **Step 4: `Services/SelfTest`.** `app-thread`: `std::thread` пишет `std::atomic<int>` 42, `join` (на рабочем потоке, не на UI). `sqlite`: `sqlite3_libversion()` — заодно приложение начинает импортировать `sqlite3.dll` (сейчас не импортирует, потому что ничего не зовёт) и этап 0 доказывает её загрузку. `appcontainer`: `Native::QueryIsAppContainer` → `ok yes|no` или `FAIL error N`.
- [ ] **Step 5: MainPage.** Под `StateText` — `Button` (`Content` из ключа `SupSelfTest` = «Self-test», через `ResourceLoader`, как `SupCoreStarting`) и `TextBlock x:Name="SelfTestText"` (`TextWrapping="Wrap"`, моноширинный не нужен). Нажатие: кнопка выключается, `RunAppSelfTest` → затем `ControlClient::SelfTest` → итоговый текст `"app:\n" + app + "core:\n" + core` в `SelfTestText` и построчно в `OutputDebugStringW` с префиксом `SELFTEST `; кнопка включается. Колбэки держат `Platform::WeakReference` на страницу (§7.2).
- [ ] **Step 6: Сборка и проверка импортов.** `MSBuild Sup.sln` Debug `ARM` и `Win32` → без ошибок; пост-сборка задачи 3 показывает у `Sup.exe` импорты `KERNELBASE.dll!GetTokenInformation` и `sqlite3.dll!sqlite3_libversion`, `all imports resolve`.
- [ ] **Step 7: Коммит.** `git commit -m "Add the app's phase 0 checks and the self-test button"`.

### Task 5: Прогон на телефоне и в эмуляторе, итог этапа 0

**Files:**
- Modify: `docs/superpowers/specs/2026-10-21-suprt-design.md` (§16), `CLAUDE.md` (Status), `Sup/Platform/AppContainer.h` («проверено на»)

- [ ] **Step 1: Телефон (ARM, Debug).** Человек разворачивает пакет на устройстве, нажимает «Self-test» при работающей сети, присылает строки `SELFTEST` из Output (или фото экрана). Ожидается: все 7 строк `ok`, `tls ok HTTP/1.1 101 …`, `appcontainer ok yes`.
- [ ] **Step 2: Эмулятор (Win32, Debug).** То же.
- [ ] **Step 3: Отказ сети.** На эмуляторе (или телефоне в режиме «в самолёте») — «Self-test»: `tls FAIL …` за ≤ 15 с, остальные строки на месте, интерфейс отзывчив. Сразу второе нажатие во время прогона невозможно (кнопка выключена); проверка `BadRequest` ядра — на ревью кода задачи 2.
- [ ] **Step 4: Итог в spec.** В §16 — колонка «Итог (дата, устройство, сборка ОС)» по каждой строке рисков этапа 0 и строки «`std::thread` приложения», «`lib/appimports` из AppContainer», «`check_imports` для трёх образов». Любая строка `FAIL` — **стоп**: запасной путь из §16 обсуждается с человеком до этапа 1. В `CLAUDE.md` Status: этап 0 закрыт, дальше этап 1. Шапку `Platform/AppContainer.h` дополнить устройством и сборкой ОС.
- [ ] **Step 5: Коммит.** `git commit -m "Record phase 0 results"`.
