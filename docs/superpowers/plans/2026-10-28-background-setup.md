# Фоновые уведомления в SupRT — план реализации

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** шаг мастера «Уведомления» и переключатель в настройках, которые ставят и удаляют
`supd` через CMD Injector из самого SupRT и бесшовно переводят приложение между ядром в процессе
и ядром в демоне.

**Architecture:** логика консоли и тексты команд — в `Sup/Data` (C++11, host-тесты); сокет к
CMD Injector — `Services/Injector`; переход между ядрами — `SwitchCoreLink` под неизменным
`ControlClient`, закрываемые `InProcCoreLink`/`PipeCoreLink` и `AppHost::UseBackground`; один
`Views/BackgroundSetupView` (установка / удаление, авто / вручную) живёт и в мастере, и на
странице `Pages/BackgroundPage` из настроек.

**Tech Stack:** C++/CX + XAML (MSVC 2013, `v120_wp81`), C++11 в `Data/`, googletest +
llvm-mingw на хосте (`tests/build.cmd`), `supd.exe` из `SupDaemon/`.

**Spec:** `docs/superpowers/specs/2026-10-28-background-setup-design.md` (и дизайн фона
`2026-10-27-background-daemon-design.md` §7). Исходный код, который переносится:
`..\SupPipeLab\SupPipeLab\Lab\console.{h,cpp}`, `..\SupPipeLab\SupPipeLab\Injector.{h,cpp}`,
`..\SupPipeLab\tests\tst_console.cpp`, `InstallScript`/`RemoveScript` в
`..\SupPipeLab\SupPipeLab\MainPage.xaml.cpp`.

## Global Constraints

- CLAUDE.md, «Rules that bite»: MSVC 2013 (нет `noexcept`, `constexpr`, неявных move);
  UI-поток никогда не ждёт; у объекта один поток; `Data/` без WinRT (`CompileAsWinRT=false`,
  `PrecompiledHeader=NotUsing`); каждый заголовок открывается комментарием «почему так».
- Инвариант: **одно ядро на `sup.db`** в любой момент, включая промежуточные состояния.
- Каждая команда, введённая в CMD Injector, показывается человеку с выводом и кодом.
- Команды ASCII; папка демона `C:\Data\Users\Public\Documents\SupRT`; данные
  `<LocalFolder>\sup`; файлы демона в пакете — `supd\` (только ARM).
- Таймауты: проверка CMD Injector 3 с; ожидание демона (подключился / ушёл) 15 с;
  `CommandRun`: тик 500 мс, консоль молчит 10 с → отказ, одна команда — 2 мин.
- Строки: ключи `Sup*` в пяти `Sup/Strings/<lang>/Resources.resw` (en-US, ru-RU, de-DE, es-ES,
  tr-TR), в разметке `c:Loc.Key`, в коде `Localizer`. Вывод команд не переводится.
- Коммиты прямо в `main`, по одному на задачу; `tests/build.cmd` зелёный перед каждым.
- Сборка приложения: `"C:/Program Files (x86)/MSBuild/12.0/Bin/MSBuild.exe" Sup.sln
  -p:Configuration=Debug -p:Platform=ARM` → `all imports resolve on the device`.

## Отступление от дизайна (моё решение, правится в спеке в задаче 11)

§4.2 говорит «остановить службу» при отказе / «назад» с шага установки. Служба `AUTO_START`:
остановленная, она поднимется после перезагрузки рядом с ядром в процессе. Поэтому откат —
**полное удаление** (`removeScript`) через CMD Injector, видимое человеку; если удаление не
прошло, приложение остаётся на канале (ядро в процессе не открывается) и показывает команды
удаления для ручного ввода. И ещё: тап по тосту открывает чат, открытие чата убирает его тост
(в стенде есть, в дизайне не названо) — задача 10.

## Review Focus

1. Удаление в настройках, когда демон уже мёртв или служба не установлена: `stop`/`remove`
   падают (допустимо), папки нет — `rd` + проверка дают 0; итог — успех, ядро в процессе
   открыто. Тест — в задаче 2 (`RemoveScriptTolerates...`) и проверка на телефоне в задаче 11.
2. Человек уходит «назад» с шага установки посреди автоматического прогона: прогон
   останавливается (`Injector::Stop`), затем откат (удаление) — не открывать своё ядро, пока
   демон на канале. Ручная проверка в задаче 11, шаг «назад».
3. Ответы старого ядра после переключения (кадры, пришедшие до `Close`-колбэка) не доходят до
   `ControlClient`; незавершённые запросы получают отказ, а не висят. Тест — задача 6
   (`SwitchLink.DropsTheOldLinksFrames` на хосте; `ControlClient::Relink` — по коду и на
   телефоне: ни один экран не ждёт ответа вечно после переключения).
4. Пути с пробелами в кавычках, не-ASCII путь пакета: команды остаются в кавычках; не-ASCII
   (не ожидается на телефоне) — `installScript` возвращает пустой список, пункт показывает
   ошибку. Тест — задача 2 (`InstallScriptRefusesNonAscii`).
5. Мастер прерван (Sup закрыт) на шаге установки: `PrefsDone` ещё не стоит → следующий запуск
   с языка, `Settings::Background` = false, ядро в процессе. Если служба уже стоит — это
   риск 1 спеки (оставленная служба), вне плана. Отмечается в отчёте задачи 11.

---

### Task 1: Консоль CMD Injector в `Sup/Data`

**Files:**
- Create: `Sup/Data/cmdconsole.h`, `Sup/Data/cmdconsole.cpp` (из `Lab/console.*` стенда)
- Create: `tests/tst_console.cpp` (gtest, из `tests/tst_console.cpp` стенда)
- Modify: `tests/CMakeLists.txt` (в `app_data` + `app_test(tst_console tst_console.cpp)`),
  `Sup/Sup.vcxproj` и `.filters` (как другие `Data/*.cpp`: `NotUsing`, `CompileAsWinRT=false`)

**Interfaces:**
- Produces (`namespace sup { namespace data {`): `class TelnetText { void feed(const
  std::string &bytes, std::string *text, std::string *replies); }`; `std::string
  markerLine(const char *kind, int n)`; `bool findMarker(...)`; `std::string
  outputBetween(...)`; `struct Command { std::string line; bool check; int tries; }`;
  `struct Finished { std::string line; int code; std::string output; }`;
  `class CommandRun { enum State { Running, Done, Failed }; static const int kTickMs = 500;
  explicit CommandRun(const std::vector<Command> &); std::vector<std::string> onText(const
  std::string &text); std::vector<std::string> onTick(); State state() const; const
  std::vector<Finished> &finished() const; const std::string &failure() const; }` — сигнатуры
  и поведение как в стенде, только пространство имён.

- [ ] **Step 1:** перенести 7 проверок стенда в gtest: `Console.TelnetOptionsRefused`,
  `EscapesDroppedAcrossReads`, `Markers`, `OutputBetween`, `RunTypesOneLineAtATime`,
  `RunRetriesThenFails`, `RunTimesOut` — те же входы и ожидания, `CHECK` → `EXPECT_*`.
- [ ] **Step 2:** `tests/build.cmd` → FAIL (нет `cmdconsole.h`).
- [ ] **Step 3:** перенести код стенда в `cmdconsole.*`, `lab` → `sup::data`; заголовок
  сохраняет комментарий стенда (почему маркеры, почему по строке) и называет источник опыта.
- [ ] **Step 4:** `tests/build.cmd` → `100% tests passed` (было 271, станет 278).
- [ ] **Step 5:** коммит `feat(data): CMD Injector's console - telnet text, markers, CommandRun`.

### Task 2: Тексты команд установки и удаления

**Files:**
- Create: `Sup/Data/supdscript.h`, `Sup/Data/supdscript.cpp`
- Modify: `tests/tst_console.cpp`, `tests/CMakeLists.txt`, `Sup/Sup.vcxproj` (+ `.filters`)

**Interfaces:**
- Consumes: `sup::data::Command` (задача 1).
- Produces: `extern const char kSupdDir[];` (= `C:\Data\Users\Public\Documents\SupRT`);
  `std::vector<Command> installScript(const std::string &packageDir, const std::string
  &dataDir);` (UTF-8 пути; пустой вектор, если в путях не-ASCII);
  `std::vector<Command> removeScript();`.

- [ ] **Step 1: тесты**

```cpp
TEST(SupdScript, InstallLinesAndChecks)
{
    const std::vector<Command> s = installScript("C:\\Data\\Programs\\{X}\\Install",
        "C:\\Data\\Users\\DefApps\\APPDATA\\Local\\Packages\\P_1\\LocalState\\sup");
    ASSERT_EQ(7u, s.size());
    EXPECT_EQ("md \"C:\\Data\\Users\\Public\\Documents\\SupRT\"", s[0].line);
    EXPECT_EQ("md \"C:\\Data\\Users\\DefApps\\APPDATA\\Local\\Packages\\P_1\\LocalState\\sup\"", s[1].line);
    EXPECT_EQ("\"C:\\Data\\Users\\Public\\Documents\\SupRT\\supd.exe\" stop", s[2].line);
    EXPECT_EQ("copy /y \"C:\\Data\\Programs\\{X}\\Install\\supd\\*\" \"C:\\Data\\Users\\Public\\Documents\\SupRT\\\"", s[3].line);
    EXPECT_EQ("\"C:\\Data\\Users\\Public\\Documents\\SupRT\\supd.exe\" install \"C:\\Data\\Users\\DefApps\\APPDATA\\Local\\Packages\\P_1\\LocalState\\sup\"", s[4].line);
    EXPECT_EQ("\"C:\\Data\\Users\\Public\\Documents\\SupRT\\supd.exe\" start", s[5].line);
    EXPECT_EQ("\"C:\\Data\\Users\\Public\\Documents\\SupRT\\supd.exe\" status", s[6].line);
    EXPECT_FALSE(s[0].check); EXPECT_FALSE(s[1].check); EXPECT_FALSE(s[2].check);
    EXPECT_TRUE(s[3].check); EXPECT_EQ(10, s[3].tries);
    EXPECT_TRUE(s[4].check); EXPECT_TRUE(s[5].check); EXPECT_TRUE(s[6].check);
}

TEST(SupdScript, RemoveScriptToleratesWhatIsGone)
{
    const std::vector<Command> s = removeScript();
    ASSERT_EQ(3u, s.size());
    EXPECT_EQ("\"C:\\Data\\Users\\Public\\Documents\\SupRT\\supd.exe\" stop", s[0].line);
    EXPECT_EQ("\"C:\\Data\\Users\\Public\\Documents\\SupRT\\supd.exe\" remove", s[1].line);
    EXPECT_EQ("rd /s /q \"C:\\Data\\Users\\Public\\Documents\\SupRT\" & if exist \"C:\\Data\\Users\\Public\\Documents\\SupRT\\\" (cmd /c exit 1) else (cmd /c exit 0)", s[2].line);
    EXPECT_FALSE(s[0].check); EXPECT_FALSE(s[1].check);
    EXPECT_TRUE(s[2].check); EXPECT_EQ(10, s[2].tries);
}

TEST(SupdScript, InstallScriptRefusesNonAscii)
{
    EXPECT_TRUE(installScript("C:\\Data\\\xd0\x9f", "C:\\x").empty());
}
```

- [ ] **Step 2:** `tests/build.cmd` → FAIL.
- [ ] **Step 3:** реализация; заголовок объясняет порядок (stop до copy, tries у copy и rd, почему
  rd проверяется `if exist`: rd оставляет ERRORLEVEL 0) и что данные приложения не трогаются.
- [ ] **Step 4:** `tests/build.cmd` → PASS.
- [ ] **Step 5:** коммит `feat(data): supd's install and remove commands`.

### Task 3: Шаги мастера

**Files:**
- Modify: `Sup/Data/setupflow.h`, `Sup/Data/setupflow.cpp`, `tests/tst_data.cpp`
  (`SetupFlow.FirstStepAndBack`)

**Interfaces:**
- Produces: `enum class SetupStep { Language = 0, Style = 1, Notifications = 2,
  BackgroundInstall = 3, Signin = 4, Qr = 5, Phone = 6 };` (индексы детей `Steps` в
  `SetupPage.xaml`); `firstStep`, `backTarget` с теми же сигнатурами.

- [ ] **Step 1: тест** — заменить ожидания `FirstStepAndBack`:

```cpp
EXPECT_EQ(int(firstStep(false)), int(SetupStep::Language));
EXPECT_EQ(int(firstStep(true)), int(SetupStep::Signin));
EXPECT_EQ(backTarget(SetupStep::Language, false), -1);
EXPECT_EQ(backTarget(SetupStep::Style, false), 0);
EXPECT_EQ(backTarget(SetupStep::Notifications, false), 1);
EXPECT_EQ(backTarget(SetupStep::BackgroundInstall, false), 2);
EXPECT_EQ(backTarget(SetupStep::Signin, false), 2);
EXPECT_EQ(backTarget(SetupStep::Qr, false), 4);
EXPECT_EQ(backTarget(SetupStep::Phone, false), 4);
EXPECT_EQ(backTarget(SetupStep::Qr, true), -1);
```

- [ ] **Step 2:** `tests/build.cmd` → FAIL. **Step 3:** реализация (`PrefsDone` теперь значит
  «язык, стиль и уведомления выбраны» — комментарий в `setupflow.h` и `Settings.h`).
  Все `int(SetupStep::...)` в `SetupPage.xaml.cpp` компилируются без правок; индекс слоя
  «нет сети» (после `Phone`) сдвигается — найти его ссылки и поправить в задаче 8.
- [ ] **Step 4:** PASS. **Step 5:** коммит `feat(data): the wizard's notifications steps`.

### Task 4: `Services/Injector` и проверка CMD Injector

**Files:**
- Create: `Sup/Services/Injector.h`, `Sup/Services/Injector.cpp` (из стенда)
- Modify: `Sup/Sup.vcxproj` (+ `.filters`), `Sup/Package.appxmanifest` — проверить, что
  `internetClientServer` есть (стенду его хватило для `127.0.0.1:23`)

**Interfaces:**
- Consumes: `sup::data::CommandRun`, `Command`, `Finished` (задача 1).
- Produces (`namespace Sup { namespace Services {`): `class Injector :
  std::enable_shared_from_this<Injector> { typedef std::function<void(const std::string
  &line)> Say; typedef std::function<void(bool ok)> Done; Injector(const
  std::vector<sup::data::Command> &, Say, Done); void Start(); void Stop();
  static void Probe(std::function<void(bool reachable)> done); }` — `Probe`: подключение к
  `127.0.0.1:23`, сразу закрыть; `done(false)` через 3 с без ответа (закрыть сокет), один
  вызов `done` в любом случае, на UI-потоке.

- [ ] **Step 1:** перенести `Injector` стенда (поведение и комментарии: строки маркеров не
  показываются, команды — с `> `, `Finish` копирует `_done` перед вызовом).
- [ ] **Step 2:** добавить `Probe` (DispatcherTimer 3 с + `ConnectAsync`; кто первый — тот
  вызывает `done`, второй — ничего).
- [ ] **Step 3:** сборка ARM → `all imports resolve on the device`.
- [ ] **Step 4:** коммит `feat(app): Injector - commands into CMD Injector, and whether it answers`.

### Task 5: Связи с ядром закрываются

**Files:**
- Modify: `Sup/Services/InProcCoreLink.{h,cpp}`, `Sup/Platform/NamedPipe.{h,cpp}`,
  `Sup/Services/PipeCoreLink.{h,cpp}`, `tests/tst_apppipe.cpp`

**Interfaces:**
- Produces: `void InProcCoreLink::Close(std::function<void()> done);` — `sup_core_close` на
  пуле потоков, `done` на UI-потоке после того, как доставлены все кадры этого ядра (они
  ставятся в диспетчер раньше `done`); после — `Open` можно звать снова.
  `void PipeServer::Close();` — останавливает поток, закрывает канал, удаляет announce-файл;
  `Listen` снова работает. `void PipeCoreLink::Close();` — `_server.Close()`; `Open` снова
  работает.

- [ ] **Step 1: тест** `AppPipe.ServesAgainAfterClose` в `tst_apppipe.cpp`: `Listen` → клиент
  (`PipeClient` демона) подключается и получает приветствие → `Close()` → клиент видит обрыв и
  announce-файла нет → `Listen` с тем же именем → новый клиент подключается и снова получает
  приветствие.
- [ ] **Step 2:** FAIL. **Step 3:** реализация (`PipeServer`: `Close` = то, что сейчас делает
  деструктор, плюс `DeleteFileW(announce)`; деструктор зовёт `Close`). `InProcCoreLink`:
  заголовок больше не говорит «sup_core_close is not called» — теперь вызывается при
  переключении; `OnFrame` с сырым `this` безопасен, потому что объект живёт весь процесс.
- [ ] **Step 4:** `tests/build.cmd` PASS; сборка ARM.
- [ ] **Step 5:** коммит `feat(app): the core links close and open again`.

### Task 6: Бесшовное переключение ядра

**Files:**
- Create: `Sup/Services/SwitchCoreLink.h` (header-only), `tests/tst_switchlink.cpp`
- Modify: `Sup/Services/ControlClient.{h,cpp}`, `Sup/Services/AppHost.{h,cpp}`,
  `Sup/Sup.vcxproj` (+ `.filters`), `tests/CMakeLists.txt`

**Interfaces:**
- Consumes: `Close`/`Open` задачи 5; `PipeCoreLink::DaemonConnected()`.
- Produces:
  - `class SwitchCoreLink : public CoreLink { void Use(CoreLink &link); }` — `Post` идёт в
    текущую; кадры приходят в `_sink` только от текущей (синки внутренних связей ставятся в
    `Use` и проверяют, что их связь всё ещё текущая).
  - `void ControlClient::Relink();` — сбрасывает `_buffer`, отвечает всем `_pending` и
    self-test отказом (`Reply` с `error = "core switched"`), затем `Hello()`.
  - `AppHost`: `void UseBackground(bool on, std::function<void(bool ok)> done);` — `on`:
    закрыть ядро в процессе → `_pipeLink.Open` → `_switch.Use(_pipeLink)` → `_client.Relink()`,
    `_client.SetForeground(true)`; `off`: только когда `!_pipeLink.DaemonConnected()`
    (иначе `done(false)`), `_pipeLink.Close()` → `_link.Open` → `Use(_link)` → `Relink`,
    `SetForeground(true)`. `bool BackgroundActive() const;`
    `void WaitForDaemon(bool connected, std::function<void(bool ok)> done);` — опрос раз в
    500 мс до 15 с: `connected` — `DaemonConnected() && _client.IsReady()`; иначе
    `!DaemonConnected()`. `Settings::Background` здесь не пишется — его ставит вызывающий.
  - `AppHost::Start` открывает выбранную по `Settings::Background` связь как сейчас, но через
    `_switch.Use(...)`.

- [ ] **Step 1: тест** `tests/tst_switchlink.cpp` (`sup_test(tst_switchlink ...)`, include
  `${SUP_ROOT}/Sup`; `SwitchCoreLink` — header-only, без WinRT, как `CoreLink.h`), с фейковой
  `CoreLink`, которая запоминает `Post` и умеет «прислать» кадр в свой синк:
  `SwitchLink.PostGoesToTheCurrent` — после `Use(a)` `Post("x")` у `a`, после `Use(b)`
  `Post("y")` у `b`, у `a` только `"x"`; `SwitchLink.DropsTheOldLinksFrames` — после
  `Use(a)`, `Use(b)` кадр от `a` не доходит до синка, кадр от `b` доходит.
- [ ] **Step 2:** `tests/build.cmd` → FAIL; реализация `SwitchCoreLink.h` → PASS.
- [ ] **Step 3:** `ControlClient::Relink`, `AppHost`; заголовки `SwitchCoreLink.h` и
  `AppHost.h` объясняют инвариант «одно ядро» и порядок (закрыть до открытия). `CoreLink.h`
  больше не говорит «replaces it later».
- [ ] **Step 4:** сборка ARM; на эмуляторе (`python -I tools/emu.py build`, `deploy`) — вход и
  чаты работают как раньше (ядро в процессе, переключения ещё никто не вызывает).
- [ ] **Step 5:** коммит `feat(app): switch between the in-process core and supd's without a restart`.

### Task 7: `Views/BackgroundSetupView`

**Files:**
- Create: `Sup/Views/BackgroundSetupView.xaml`, `.xaml.h`, `.xaml.cpp`
- Modify: `Sup/Sup.vcxproj` (+ `.filters`), пять `Resources.resw`

**Interfaces:**
- Consumes: `Injector`, `installScript`, `removeScript`, `AppHost::UseBackground`,
  `WaitForDaemon`, `Settings::SetBackground`, `Platform/Clipboard` (`SetClipboardText`).
- Produces: `public ref class BackgroundSetupView sealed : UserControl { void
  Begin(bool install); void Leave(); event EventHandler<bool>^ Finished; }` — `Begin(true)`:
  выбор «автоматически / вручную»; `Begin(false)`: удаление сразу автоматически. `Leave()` —
  «назад»: остановить прогон, если идёт, и откатить (ниже). `Finished(true)` — фон включён
  (установка) / выключен (удаление).

Поведение (спека 3.2, 3.3, 4.2 и отступление выше):
- Установка, авто: `UseBackground(true)` → `Injector(installScript)` → `WaitForDaemon(true)` →
  `SetBackground(true)` → `Finished(true)`. Ошибка на любом шаге → откат.
- Установка, вручную: `UseBackground(true)`; подсказка; команды по одной (текущая + «Копировать»,
  предыдущие приглушённо с «Копировать»); после последней «Готово» → `WaitForDaemon(true)` →
  успех как выше; нет — ошибка, кнопки «Ещё раз» (снова с первой команды) и «Назад».
- Откат (ошибка авто, «назад», `Leave`): `Injector(removeScript)` (видимо) →
  `WaitForDaemon(false)` → `UseBackground(false)`; если удаление не прошло — остаться на канале,
  показать `removeScript` в ручном режиме.
- Удаление: `Injector(removeScript)` → `WaitForDaemon(false)` → `UseBackground(false)` →
  `SetBackground(false)` → `Finished(true)`; ошибка — ручной режим с `removeScript` и «Готово»
  → `WaitForDaemon(false)`.
- Строки вывода `Injector` — в прокручиваемый `TextBlock` под кнопками, как в стенде.

Строки (en / ru; de, es, tr — перевод исполнителя, в том же стиле):

| Ключ | en-US | ru-RU |
|---|---|---|
| `SupBgInstallHeader` | background notifications | фоновые уведомления |
| `SupBgAuto` | install automatically | установить автоматически |
| `SupBgManual` | install manually | установить вручную |
| `SupBgManualHint` | Open CMD Injector and paste these commands one by one. | Откройте CMD Injector и по очереди вставьте эти команды. |
| `SupBgCopy` | copy | копировать |
| `SupBgDone` | done | готово |
| `SupBgRetry` | try again | ещё раз |
| `SupBgStop` | stop | остановить |
| `SupBgWaiting` | waiting for the background service… | ждём фоновую службу… |
| `SupBgNoInjector` | No connection to CMD Injector. Is it running? | Нет связи с CMD Injector. Он запущен? |
| `SupBgCommandFailed` | A command did not succeed. | Команда не выполнилась. |
| `SupBgNoDaemon` | The background service did not start. | Фоновая служба не запустилась. |
| `SupBgRemoving` | removing the background service… | удаляем фоновую службу… |
| `SupBgRemoveFailed` | Could not remove the background service; paste these commands into CMD Injector. | Не удалось удалить фоновую службу; вставьте эти команды в CMD Injector. |

- [ ] **Step 1:** разметка и код по поведению выше; заголовок `.xaml.h` объясняет откат через
  удаление (AUTO_START) и что своё ядро открывается только без демона на канале.
- [ ] **Step 2:** строки в пять `resw`; сборка ARM.
- [ ] **Step 3:** коммит `feat(app): BackgroundSetupView - install and remove supd, auto or by hand`.

### Task 8: Мастер: «Уведомления» и «Установка фона»

**Files:**
- Modify: `Sup/Pages/SetupPage.xaml`, `.xaml.h`, `.xaml.cpp`, пять `Resources.resw`

**Interfaces:**
- Consumes: `SetupStep` (задача 3), `Injector::Probe`, `BackgroundSetupView`.

Поведение:
- Два новых ребёнка `Steps` после «стиля», `Tag` — ключ заголовка: `SupSetupNotificationsHeader`,
  `SupBgInstallHeader`. Индекс слоя «нет сети» сдвигается — поправить ссылки.
- «Стиль» → «Далее» ведёт на `Notifications` (не на `Signin`); `SetPrefsDone(true)` — при уходе
  с `Notifications` (пропуск или успешная установка).
- На входе в `Notifications`: пункт фона серый с «проверяю…», `Probe` → доступен, или серый с
  «требуется CMD Injector». Тап → `BackgroundInstall` + `Begin(true)`; «пропустить» →
  `SetBackground(false)`, `Signin`.
- `Finished(true)` → `Signin`. «Назад» с `BackgroundInstall` → `view->Leave()`, затем
  `Notifications` (не раньше, чем откат закончился: на время отката «назад» игнорируется).

Строки:

| Ключ | en-US | ru-RU |
|---|---|---|
| `SupSetupNotificationsHeader` | notifications | уведомления |
| `SupBgEnable` | background notifications | фоновые уведомления |
| `SupBgEnableNote` | come even when Sup is closed | приходят, даже когда Sup закрыт |
| `SupBgChecking` | checking… | проверяю… |
| `SupBgNeedsInjector` | CMD Injector required | требуется CMD Injector |
| `SupBgSkip` | skip | пропустить |

- [ ] **Step 1:** разметка и код; **Step 2:** строки; сборка ARM; на эмуляторе
  (`emu.py deploy` без сохранённого входа или сброс мастера): шаг «уведомления» после стиля,
  пункт фона серый с «требуется CMD Injector», «пропустить» → вход.
- [ ] **Step 3:** коммит `feat(setup): the notifications step and installing supd`.

### Task 9: Настройки: переключатель и `BackgroundPage`

**Files:**
- Create: `Sup/Pages/BackgroundPage.xaml`, `.xaml.h`, `.xaml.cpp`
- Modify: `Sup/Pages/SettingsPage.xaml`, `.xaml.h`, `.xaml.cpp`, пять `Resources.resw`

**Interfaces:**
- Consumes: `BackgroundSetupView`, `Injector::Probe`, `Settings::Background`.
- Produces: `BackgroundPage` принимает параметр навигации `bool install` (boxed); заголовок —
  `WaPageTitle` с `SupBgInstallHeader`; `Finished` → `Frame->GoBack()`; «назад» → `Leave()`,
  после отката — `GoBack()`.

Поведение:
- `ToggleSwitch` `SupBgSetting` перед кнопкой «Выйти»; `IsOn` = `Settings::Background()`.
  Без CMD Injector (`Probe` при открытии страницы) — `IsEnabled=false` и подпись
  `SupBgNeedsInjector`.
- Включение → `BackgroundPage(true)`; выключение → `ContentDialog` (как у «Выйти»:
  `SupBgRemoveConfirm`, кнопки `SupBgRemove` / отмена) → `BackgroundPage(false)`. Отмена
  возвращает переключатель. По возвращении `IsOn` перечитывается из `Settings`.

Строки:

| Ключ | en-US | ru-RU |
|---|---|---|
| `SupBgSetting` | background notifications | фоновые уведомления |
| `SupBgRemove` | remove | удалить |
| `SupBgRemoveConfirm` | Remove the background service? Notifications will come only while Sup is open. | Удалить фоновую службу? Уведомления будут приходить, только пока Sup открыт. |

- [ ] **Step 1:** страница и переключатель; **Step 2:** строки; сборка ARM.
- [ ] **Step 3:** коммит `feat(settings): the background switch - install or remove supd`.

### Task 10: Пакет и тосты

**Files:**
- Modify: `Sup/Sup.vcxproj` (файлы демона), `Sup.sln` (Sup зависит от SupDaemon),
  `Sup/App.xaml.cpp`, `Sup/Pages/ChatPage.xaml.cpp`

Поведение:
- `Sup.vcxproj`: `SupDaemonOut` = `$(SupRoot)SupDaemon\out\$(Platform)\$(Configuration)\`;
  `supd.exe`, `SupCore.dll`, `sqlite3.dll`, `cacert.pem` → `supd\` пакета,
  `Condition="'$(Platform)'=='ARM'"` (как в стенде, комментарий — зачем вне пакета).
- `Sup.sln`: `ProjectDependencies` Sup → SupDaemon (SupDaemon уже зависит от SupCore).
- Тап по тосту: `launch` = JID (`SupDaemon/toastinfo`). В `App::Open`: если окно уже есть и
  `arguments` не пуст и `SetupDone()` — `ShowChat(arguments)`; при холодном старте — как
  ветка `chat` сейчас (чат поверх главной).
- `ChatPage` при открытии чата: `ToastNotificationManager::History->Remove(tag, group)` с
  `sup::toast::tagFor(jid)` и `sup::toast::kGroup` (`Shared/toasttag.h`), исключение ловится
  и пишется в отладку (как в стенде).

- [ ] **Step 1:** правки; **Step 2:** сборка ARM; `unzip -l` пакета показывает `supd/supd.exe`
  и остальные три; Win32-сборка не тащит `supd\`.
- [ ] **Step 3:** коммит `feat(app): supd ships in the package; toasts open and leave with their chat`.

### Task 11: Телефон, документы

**Files:**
- Modify: `docs/superpowers/specs/2026-10-28-background-setup-design.md` (§4.2: откат =
  удаление; тосты из задачи 10; итоги проверки), `CLAUDE.md` (Status: фон в мастере и
  настройках), `docs/superpowers/specs/2026-10-27-background-daemon-design.md` §7 (ссылка)

- [ ] **Step 1:** Lumia 930, по шагам (пользователь ставит пакет, агент читает
  `logs\supd.log` / `core.log` по telnet): мастер с CMD Injector — авто → вход через демон →
  тост при закрытом Sup → тап открывает чат → тост уходит; «назад» посреди авто-установки →
  служба удалена, ядро в процессе; ручная установка; без CMD Injector — пункт серый;
  настройки: выключить → служба и папка удалены, вход сохранён, чаты работают; включить снова.
  Review Focus 1 и 5 — отдельными пунктами.
- [ ] **Step 2:** правки документов с результатами (что прошло, что нет — как есть).
- [ ] **Step 3:** коммит `docs: background notifications in SupRT - on the phone`.
