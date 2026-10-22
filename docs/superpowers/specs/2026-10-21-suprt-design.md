# Sup для Windows Phone 8.1 (SupRT): устройство проекта

Дата: 2026-10-21. Статус: черновик на согласование.

Документ описывает новый клиент WhatsApp для Windows Phone 8.1 — порт Sup
(MeeGo Harmattan, `F:\opt\projects\sup`) на чистый WinRT: C++/CX + XAML, без
Qt и без C#. Здесь — структура, устройство, потоки, правила кода и сборка;
по нему пишется план реализации.

## 0. Зачем

Предыдущий порт (WhatsAppUWP) живёт на смеси Qt и XAML через мост, с
хаотичной структурой исходников, и написан не нами. Он не продолжается.
Нужен новый клиент, где каждый элемент лежит там, где ему место по канонам
WinRT и Windows API, а логика переносится из Sup почти один в один.

**Успех первой версии:** на телефоне с WP8.1 — мастер первой настройки
(язык, вид главной, вход по QR или коду), приложение на выбранном языке с
переключением на лету, главная в одном из двух видов (Zune / Metro) со
списком чатов, переписка текстом в интерфейсе оригинального WhatsApp для WP.

## 1. Цели, не-цели, анти-цели

**Цели**

1. C++/CX, WinRT и прямой Windows API — максимальная интеграция с системой.
   Где API телефона шире, чем SDK, — импорт из библиотек, снятых с
   телефона (`lib/phone`), с проверкой каждого импорта при сборке.
2. Проект Visual Studio 2013 в форме шаблона
   `Visual Studio 2013\Projects\CPPExample` (WP8.1 Pivot App, C++).
3. Лучшие практики WinRT: встроенные элементы и API платформы вместо
   своих, где платформа это умеет.
4. Скорость и устойчивость заложены в структуру: UI-поток никогда не ждёт,
   у каждого объекта один поток-владелец, данные между потоками — только
   по значению, исключения не пересекают границ модулей.
5. Лёгкий перенос с MeeGo: ядро Sup переезжает с теми же именами файлов,
   классов и кадров протокола.
6. Никакого Qt.
7. Монолит (один процесс), но шов между UI и ядром — ровно тот, по которому
   позже пройдёт граница процесса демона.
8. baileys-cpp — последний `master` (на момент записи `1137e20`, при старте
   работ — свежий `master`) и его зависимости.

**Не-цели первой версии:** отправка и показ медиа (только заглушки в
пузырях), аватарки (силуэт-заглушка), уведомления, плитки, фоновая работа,
демон, звонки, статусы, группы (управление), поиск, профиль, Windows 10
как отдельная цель.

**Анти-цели** (провал, даже если «работает»):

- UI-поток блокируется на сети, диске или замке;
- объект ядра или указатель на него виден в UI-коде;
- исключение C++ пересекает границу DLL или WinRT;
- структура «как получилось»: файл не в своём слое, второй способ сделать
  то же самое, обход правил ради одной фичи;
- расхождение с Sup без причины (имена, кадры, схема) — каждое расхождение
  обосновано в комментарии;
- локальные патчи baileys-cpp: правки для Windows идут в upstream
  (`IarChep/BaileysCPP`, `master`).

## 2. Платформа: факты, на которых стоит решение

| Факт | Следствие |
|---|---|
| WP8.1 Store-приложение: VS2013, тулсет `v120_wp81`, рантайм `msvcr120_app`; MSVC 2013 — частичный C++11 | Код приложения — C++11 из подмножества MSVC 2013 (§12.2). |
| baileys-cpp — C++20 | Ядро собирается **llvm-mingw** (`C:\tools\llvm-mingw-20261006-msvcrt-x86_64`, armv7 и i686) в отдельную DLL; граница с приложением — чистый C ABI. |
| На телефоне есть `msvcrt.dll`, нет UCRT и нет `KERNEL32.dll` | llvm-mingw в варианте msvcrt; импорт из `KERNELBASE`, `NTDLL` и др. — через `lib/phone` первыми в строке линковки (`phone_link()` EchoHelper). |
| Загрузчик отвергает образ с хотя бы одним отсутствующим импортом, ничего не сообщая | `tools/check_imports.py` по `lib/phone/exports_index.tsv` — шаг после сборки **всех трёх образов** (`Sup.exe`, `SupCore.dll`, `sqlite3.dll`), сборка падает. |
| Заголовки и import-библиотеки SDK телефона ограничены разделом API приложений, но DLL телефона экспортируют больше (Win32 и системные API) | Приложению тоже разрешён прямой импорт из DLL телефона (§7.6): поштучные `.def` → import-библиотеки (`lib/appimports`, приём EchoHelper); целиком `lib/phone/kernelbase.lib` в приложение не линкуется — его `atexit` конфликтует с CRT приложения. |
| baileys-cpp `master` имеет сетевой слой с бэкендами (`BAILEYS_NET_BACKEND=win32`: Winsock + mbedTLS) | Сеть ядра — Winsock внутри процесса приложения; TLS — mbedTLS; корни — свой `cacert.pem` в пакете. |
| WP8.1 SDK (проверено по `Windows.winmd`): есть `ItemsStackPanel`, `ItemsUpdatingScrollMode` (`KeepItemsInView`, `KeepScrollOffset`), `ContainerContentChanging`, `ScrollViewer.ChangeView/ViewChanged`, `ContentDialog`, `ContinuumNavigationTransitionInfo`, `StatusBar`, `HardwareButtons`, `SwapChainPanel`, `IsColorFontEnabled`; **нет** `KeepLastItemInView` и `x:Bind`/`x:Phase` (это Windows 10) | Прилипание чата к низу — вручную (§8.6); привязки — `{Binding}` с `[Bindable]`, в горячих шаблонах — код. |
| Приостановленное приложение заморожено целиком, сокеты рвутся; из приостановки процесс может быть убит без уведомления | Ядро крэш-устойчиво (SQLite WAL); после `Resuming` — переподключение; состояние навигации — через `SuspensionManager`. |
| Декомпиляция WhatsApp (`WhatsAppDecompilated\WhatsApp`, v2.18.370) — **Silverlight 8.0** (`Microsoft.Phone`, Toolkit, Coding4Fun) | XAML переводится на WinRT по таблице §8.2; картинок в декомпиляции нет (они в XAP). |
| Декомпиляция `WhatsAppDecompilated\WhatsAppCommon` (та же версия): `Loc/AppResources.resx` — **1880 строк только en-US** (переводы WhatsApp лежали в спутниковых `<культура>/WhatsAppCommon.resources.dll` XAP — их здесь нет); логика текстов интерфейса (§8.7) | Строки WhatsApp импортируются в `.resw` с теми же ключами и форматом (§9); тексты интерфейса переносятся в чистый C++ (§8.7); протокол, база и криптография WhatsApp не берутся — их заменяют baileys-cpp и Sup. |
| WhatsApp сам был разделён так же: управляемый UI + нативный компонент `WhatsAppNative.winmd` (Axolotl, SQLite, AES-GCM, VoIP, `OutOfProc`-агент); в декомпиляции только метаданные, без реализации | Форма `Sup.exe` + `SupCore.dll` повторяет проверенную на этой платформе; реализация `WhatsAppNative` не нужна и не переносится. |

## 3. Общая форма

```
 Пакет appx (WP8.1, ARM / x86-эмулятор)
 ┌─────────────────────────── Sup.exe (MSVC 2013, C++/CX) ───────────────────────────┐
 │ Pages/  Controls/  Themes/        XAML: страницы, контролы, шаблоны               │
 │ ViewModels/                       ref-классы для привязок, модели списков         │
 │ Services/                         AppHost, ControlClient, CoreLink, Reader,       │
 │                                   Settings, Localizer, Network, UiDispatcher      │
 │ Data/                             чистый C++11: SQL-запросы, строки, алгоритмы    │
 │ Common/                           из шаблона VS: NavigationHelper, Suspension…    │
 └───────────┬──────────────────────────────────────────┬──────────────────────────────┘
   кадры Sup │ sup_core_post / колбэк (C ABI)             │ чтение sup.db (read-only)
 ┌───────────▼───────────── SupCore.dll (llvm-mingw, C++20) ──┐   ┌─▼──────────────────┐
 │ host/     CoreHost (бывший Daemon), Dispatcher-поток        │   │ sqlite3.dll        │
 │ session/ auth/ ingest/ store/ chat/ ops/ notify/  (из Sup)  │──►│ (llvm-mingw, одна  │
 │ baileys-cpp master · protobuf 21.12 · zlib · mbedTLS · opus │   │  копия на процесс) │
 └─────────────────────────────────────────────────────────────┘   └────────────────────┘
```

- **Плоскость управления** — протокол управления Sup (`Shared/wire`), те же
  кадры и правила (`Hello` первым, `Reply` на каждую команду, `State`,
  `Changed`, `Progress`). В монолите кадры передаются вызовами C ABI, в
  будущем демоне — по именованному каналу. Чаты и сообщения по нему не
  ходят.
- **Плоскость данных** — SQLite: ядро — единственный писатель, приложение
  читает своим соединением только для чтения и догоняет изменения по `seq`.
- **Ядро не знает о WinRT**, приложение не знает о baileys.

## 4. Раскладка репозитория

Форма — как у `CPPExample`: решение в корне, папка проекта рядом.

```
SupRT/
  Sup.sln                     решение: Sup (app), SupCore (Makefile-проект)
  CLAUDE.md  README.md
  .gitmodules  .gitignore  .clang-format
  docs/
    architecture.md           краткая выжимка этого документа (живой документ)
    conventions.md            правила кода (§12), живой документ
    superpowers/specs/ plans/
  Sup/                        проект приложения (Sup.vcxproj, Sup.vcxproj.filters)
    App.xaml(.h/.cpp)         точка входа, композиция (AppHost), жизненный цикл
    Package.appxmanifest
    pch.h  pch.cpp
    Assets/                   плитки, заставка; Images/ — PNG WhatsApp из XAP 2.18.370
                              (те же пути: Images/assets/dark|notheme/...)
    Strings/<язык>/Resources.resw
    Common/                   из шаблона VS2013: NavigationHelper, SuspensionManager,
                              RelayCommand, ObservableDictionary — стиль шаблона
    Themes/
      Generic.xaml            стили своих контролов (шаблоны Control)
      Sup.xaml                цвета, кисти, размеры, текстовые стили (MergedDictionaries)
      WhatsApp.xaml           тема Silverlight WhatsApp (Wa*) и стили его контролов
    Pages/                    SetupPage, MainPage, ChatPage, SettingsPage
    Views/                    ZuneMainView, MetroMainView (UserControl главной),
                              TabHeader (строка вкладок Metro), ChatListPanel,
                              ContactListPanel (вкладки, общие для обоих видов)
    Controls/                 свои контролы (§8.5), включая Messages/ (пузыри)
      Messages/
    ViewModels/               ChatItem, ContactItem, ChatListModel, ContactListModel;
                              дальше MessageItem, MessageModel
    Services/                 AppHost, CoreLink, InProcCoreLink, ControlClient,
                              Settings, Localizer, NetworkMonitor, Format, SelfTest
    Data/                     чистый C++11 без WinRT, файлы строчными: rows, queries,
                              reader (поток чтения sup.db), chatlistmerge, utf
                              (UTF-8 ↔ UTF-16); тексты из WhatsAppCommon (§8.7):
                              preview, chattime, дальше plurals, richtext,
                              systemtext, emoji; мастер (этап 2): languages,
                              setupflow, phoneformat, qr, noisemath, titlefit; wazoom (масштаб WhatsApp)
    Platform/                 обёртки над API из DLL телефона вне SDK (§7.6):
                              один файл — одна системная возможность
  Shared/
    wire/                     протокол Sup: wire.h/.cpp, protocol.h/.cpp
                              (C++11, без зависимостей; компилируют обе стороны)
    qr/                       qrcodegen (C): строка State.qr → матрица модулей
    sup_core.h                C ABI ядра (§5.3)
  SupCore/                    ядро: CMakeLists.txt, build.cmd (import-библиотеки —
                              llvm-dlltool из .def, который пишет lld)
    api.cpp                   экспорт C ABI (одно ядро на процесс)
    host/                     CoreHost (Daemon Sup + серверная половина
                              ControlServer), Dispatcher, SelfTest
    common/                   src/common Sup без wire: db/ (Db, Stmt, Transaction,
                              display), threading/ (BlockingQueue, job, thread), log/, paths
    session/ auth/ ingest/ store/ chat/ ops/ notify/   — src/core Sup, те же имена
                              (ops/ — Lane); всё, кроме api.cpp, — статическая
                              библиотека supcore: её линкуют SupCore.dll и хост-тесты
    out/<arch>/<config>/      SupCore.dll, sqlite3.dll, *.lib (import), cacert.pem
  deps/                       подмодули: baileys-cpp (master), protobuf (21.12),
                              zlib (1.3.1); sqlite/ — амальгама (вендорная)
  build/toolchain/            llvm-mingw-armv7.cmake, llvm-mingw-i686.cmake,
                              llvm-mingw-x86_64.cmake (хост), phone.cmake
  lib/
    phone/                    import-библиотеки ARM-телефона + exports_index.tsv
                              (сняты с устройства; для ядра — целиком)
    phone-x86/                то же для эмулятора
    appimports/               для приложения: <dll>_app.def (ARM) и <dll>_app_x86.def
                              (stdcall-имена), ARM/ и Win32/ — .lib из llvm-dlltool;
                              README.md — таблица «символ → DLL → кто использует»
  tools/                      check_imports.py, build-shaders.cmd, import-resx.py
  tests/                      CMake, хост x86_64 llvm-mingw + googletest
```

Зависимости направлены в одну сторону:
`Pages/Views/Controls → ViewModels → Services → Data → Shared`;
`Services → Platform`; `SupCore → Shared`. `Data/` и `Shared/` не видят
WinRT (§12.1).

Откуда берётся вендорное: `lib/phone` — копия `EchoHelper\lib\phone`
(снято с устройства, вместе с `exports_index.tsv`); `lib/phone-x86` —
`WhatsAppUWP\lib\phone-x86`; `tools/check_imports.py` — из EchoHelper;
`Common/` — из шаблона `CPPExample` без изменений, кроме пространства имён.
`Shared/qr/` — `qrcodegen.c/.h` (nayuki, MIT, та же ревизия, что в
baileys-cpp) для отрисовки QR в приложении.

## 5. Ядро: `SupCore.dll`

### 5.1 Состав

Перенос `src/common`, `src/core` и `src/daemon/daemon.*` из Sup с теми же
именами файлов и классов. Qt в ядре Sup — только `QString`, `QFile`, `QDir`,
`QDateTime` (около 50 мест в `messenger.cpp`, `ingest.cpp`, `alerts.cpp`) —
заменяется на `std::string` (UTF-8), `std::filesystem` (широкие пути) и
`std::chrono`. `QLocalServer`/`ControlServer` и `Notifier` (MeeGo) в DLL не
идут: их место занимают C ABI и (позже) сервисный exe.

| Модуль | Откуда в Sup | Что делает |
|---|---|---|
| `host/CoreHost` | `daemon/daemon.*` | композиция, разбор команд, активный чат и «на переднем плане», `Changed` с коалесценцией ≤ 10/с |
| `host/Dispatcher` | роль `main`-потока Sup (`QCoreApplication`) | поток с очередью задач; через него идут команды и все уведомления наружу |
| `session/` | то же | жизненный цикл сокета baileys на потоке `sup-session`, `policy` кодов разрыва, backoff 1→60 с |
| `auth/` | то же | `auth.db`: creds + `SqliteKeyStore` (`SignalKeyStore` baileys) |
| `ingest/` | то же | события baileys → строки `store::Batch`, чистые функции, `Canon` (LID ↔ номер) |
| `store/` | то же | схема, `Writer` с групповыми коммитами и `seq`, `records` |
| `chat/` | то же | `Messenger`: отправка, отметки, outbox, история по запросу |
| `ops/` | то же | `Lane`: потоки интерактивных и медийных задач с `JobToken` |
| `notify/` | то же | `collect()` текстов уведомлений — в v1 не вызывается, остаётся для тостов |
| `common/` | `src/common` без `wire` | RAII SQLite, потоки, лог, пути |

### 5.2 Потоки ядра

Как в спецификации Sup §2, с заменой `main` на `Dispatcher`:

| Поток | Делает | Никогда |
|---|---|---|
| `sup-dispatch` | принимает кадры из `sup_core_post`, маршрутизирует, отдаёт кадры наружу через колбэк | не блокируется на сети и диске |
| `sup-session` | создание/уничтожение сокета baileys, переподключение | не трогает БД |
| baileys `wa-*` | протокол; наши слушатели переводят события в строки и ставят в очередь писателю | не делают медленной работы |
| `writer` | пакеты ≤ ~50 мс / 500 записей, `BEGIN IMMEDIATE…COMMIT`, `seq`, сообщает `sup-dispatch` | не ждёт сеть |
| `interactive` / `bulk` lanes | блокирующие вызовы baileys | — |

Потоки — `std::thread` libc++ (llvm-mingw, Win32-потоки). Имён потоков
в системе нет (`SetThreadDescription` появился в Windows 10): имя потока
пишется только в строки лога.

### 5.3 C ABI (`Shared/sup_core.h`)

```c
#define SUP_CORE_ABI_VERSION 1
#define SUP_CALL __cdecl              /* явно: на x86 у MSVC и clang иначе разные умолчания */
#ifdef SUP_CORE_BUILD
#  define SUP_API __declspec(dllexport)
#else
#  define SUP_API __declspec(dllimport)
#endif

typedef struct sup_core sup_core;

/* Кадр ядра наружу. Вызывается только с потока sup-dispatch, последовательно.
   frame валиден лишь на время вызова. Обязан вернуться быстро и не звать
   sup_core_* изнутри. */
typedef void (SUP_CALL *sup_frame_fn)(void *ctx, const unsigned char *frame, unsigned len);

typedef struct sup_core_config {
    unsigned       size;            /* sizeof(sup_core_config): версия структуры */
    const wchar_t *data_dir;        /* ...\LocalState\sup — sup.db, auth.db, media\, logs\ */
    const wchar_t *ca_file;         /* ...\Assets\cacert.pem */
    const char    *log_categories;  /* "wa,db,ipc" или NULL */
} sup_core_config;

SUP_API unsigned SUP_CALL sup_core_abi(void);
/* 0 — ок; иначе код ошибки. Не блокирует дольше открытия БД. */
SUP_API int  SUP_CALL sup_core_open(const sup_core_config *cfg, sup_frame_fn fn, void *ctx,
                                    sup_core **out);
/* Копирует кадр в очередь sup-dispatch и сразу возвращается. Можно с любого потока. */
SUP_API int  SUP_CALL sup_core_post(sup_core *core, const unsigned char *frame, unsigned len);
/* Останавливает всё; после возврата колбэк больше не вызывается. Может
   ждать секунды (остановка baileys) — никогда с UI-потока. */
SUP_API void SUP_CALL sup_core_close(sup_core *core);
```

Правила шва:

- каждая экспортируемая функция — `noexcept`-обёртка, ловит всё, возвращает
  код; ни одно исключение и ни один тип C++ не пересекают DLL;
- память не передаётся во владение через границу: вход копируется ядром,
  выход живёт только на время колбэка;
- `sup_core_post` никогда не вызывает колбэк синхронно (нет повторного входа);
- строки внутри кадров — UTF-8, пути в конфиге — UTF-16 (как Win32 `W`-API);
- проверка версии: приложение сверяет `sup_core_abi()` до `open`, затем
  обычный `Hello` (протокол + версия схемы) — как в Sup.

### 5.4 Протокол

`Shared/wire` — `wire.*` и `protocol.*` Sup, переписанные под C++11 MSVC 2013
(без `std::string_view`, `constexpr`, `inline`-переменных и вложенных
`namespace a::b`; см. EchoHelper `src/common/wire`, где это уже сделано).
Номера кадров, порядок полей и `kProtocolVersion` — Sup (сейчас 14). Кадры
только SupRT нумеруются с `0x100`:

| Кадр | Направление | Поля | Зачем |
|---|---|---|---|
| `NetworkChanged` (`0x100`) | UI → ядро | `u8 up` | сеть телефона (`NetworkInformation`), а не наблюдатель внутри ядра |
| `Suspend` (`0x101`) | UI → ядро | — | приложение уходит в приостановку: закрыть сокет чисто, сбросить писателя |
| `Resume` (`0x102`) | UI → ядро | — | вернулись: переподключиться сразу |

Команды v1: `Hello`, `Login`, `Logout`, `RequestPairingCode`, `SendText`,
`MarkRead`, `SetActiveChat`, `SetForeground`, `FetchHistory`, `Cancel` и
три кадра выше. Уведомления v1: `Reply`, `State`, `Changed`, `Presence`.
Остальные кадры Sup переносятся вместе с `wire` (тесты Sup на них есть),
но в v1 UI их не шлёт.

## 6. Данные

- Файлы: `ApplicationData::Current->LocalFolder` → `sup\sup.db`, `sup\auth.db`,
  `sup\media\`, `sup\logs\`, `sup\debug` (категории лога, как `~/.sup/debug`).
  `LocalFolder` выбран потому, что доступен и будущему демону (так EchoHelper
  делит `LocalState\sup`).
- Схема — Sup v9 целиком (`meta`, `chats`, `contacts`, `members`, `messages`,
  `message_raw`, `media`, `reactions`, `receipts`, `stickers`, `messages_fts`),
  в SupRT — **версия 1**. До первого выпуска миграций нет (другая версия —
  пересоздание с полной синхронизацией, сессия в `auth.db` выживает); после
  выпуска — `PRAGMA user_version`, мигрирует только ядро до приёма команд.
- Прагмы — как в Sup: WAL, `synchronous=NORMAL`, `temp_store=MEMORY`,
  `busy_timeout`; ядро `cache_size` ≈ 4 МБ, `mmap_size` ≈ 32 МБ (32-битное
  адресное пространство и лимит памяти приложения WP8.1); приложение —
  `query_only=ON`, `cache_size` ≈ 2 МБ.
- `sqlite3.dll`: одна копия на процесс, собирается llvm-mingw из амальгамы с
  набором опций Sup (`SQLITE_THREADSAFE=2`, `DQS=0`, `OMIT_DEPRECATED`,
  `OMIT_LOAD_EXTENSION`, `OMIT_SHARED_CACHE`, `DEFAULT_MEMSTATUS=0`,
  `ENABLE_FTS5`), Win32-вариант файлового слоя (не `SQLITE_OS_WINRT`):
  импорты проверяются `check_imports`. Приложение линкует `sqlite3.lib`
  (import-библиотека из `sqlite3.def`).
- Каждое соединение принадлежит одному потоку: в ядре W (writer), K
  (`auth.db`, под мьютексом), R (чтение для baileys); в приложении —
  единственное соединение потока `Reader`.
- UI догоняет по `seq`: `Changed{seq, chats}` — только подсказка;
  потерянные и склеенные подсказки безвредны. Смена `meta.epoch` (выход,
  пересоздание) — полная перезагрузка моделей.

## 7. Приложение `Sup.exe`

### 7.1 Композиция

`App` создаёт один `AppHost` (обычный C++-класс, живёт всё время процесса,
доступ только с UI-потока через `AppHost::Current()`). Он владеет:

| Сервис | Что | Поток |
|---|---|---|
| `UiDispatcher` | `CoreDispatcher` окна + `Post(fn)` и `PostCoalesced(flag, fn)` | любой → UI |
| `Settings` | типизированная обёртка `LocalSettings`: `Language`, `MainStyle`, `PrefsDone` (язык и стиль выбраны: мастер продолжает с «вход»), `SetupDone` | UI |
| `Localizer` | §9 | UI |
| `CoreLink` (абстрактный) → `InProcCoreLink` | `Post(frame)`, приёмник кадров; в будущем `PipeCoreLink` | любой → UI |
| `ControlClient` | имя и правила Sup: `reqId`, `Reply` → колбэк, состояние `State`, `Changed` → модели | **только UI** |
| `Reader` | поток с соединением `sup.db` и очередью задач, поколения для отмены | свой |
| `NetworkMonitor` | `NetworkInformation::NetworkStatusChanged` → `NetworkChanged` | UI |
| `ChatListModel` | один экземпляр на приложение (общий для Zune и Metro) | UI |
| `Log` | `OutputDebugStringW` + `logs\ui.log` фоновой записью | любой |

Страницы получают сервисы из `AppHost`, не создают их и не хранят
указатели дольше, чем живут сами.

### 7.2 Потоки и владение

В приложении два вида потоков: **UI** и **рабочие**. Каждый объект
принадлежит одному из них; между ними данные идут по значению
(`std::vector<ChatRow>`, `std::string` кадра) или как неизменяемые объекты,
отданные целиком.

- **UI-поток:** XAML, модели, `ControlClient`. Никакого SQL, файлового I/O,
  `task::get()`/`wait()`, ожидания замков, кроме коротких очередей.
- **`Reader`** (`Data/reader`): собственный поток (`std::thread`, приоритет
  ниже обычного), очередь задач `sqlite3* → продолжение для UI`, жетон отмены
  (`JobToken`, `shared_ptr<atomic<bool>>`) на каждую модель; результат
  приходит на UI через `CoreDispatcher::RunAsync` и отбрасывается, если
  жетон отменён (закрытый чат, новый запрос). Соединение открывается лениво
  и сбрасывается после ошибки (до первого запуска ядра `sup.db` нет).
  Аналог `WorkerHost` + `JobToken` Sup.
- **Колбэк ядра:** `InProcCoreLink` копирует кадр в `std::string` и
  `Post`-ит на UI; разбор кадра — на UI в `ControlClient` (кадры 20–200 байт).
- **Асинхронный WinRT:** PPL `create_task` для `IAsyncOperation`;
  продолжение на UI — только `task_continuation_context::use_current()` из
  UI; каждая цепочка заканчивается продолжением, принимающим `task<T>` и
  вызывающим `get()` в `try` (неосмотренное исключение задачи роняет
  процесс).
- **Синхронизация:** свои обёртки `SrwLock` / `CondVar` над `SRWLOCK` /
  `CONDITION_VARIABLE` (в API приложения WP8.1 есть), а не `std::mutex`
  MSVC 2013 (ConcRT, нет `constexpr`-конструктора). Атомики — `std::atomic`.
- **Рабочие потоки:** `std::thread` (`msvcr120_app`); если этап 0 покажет
  ограничения — `CreateThread` из KERNELBASE телефона через `Platform/` (§7.6).
- **Время жизни:** колбэки, переживающие страницу, держат
  `Platform::WeakReference`; подписки на события (`EventRegistrationToken`)
  снимаются в `OnNavigatedFrom`/`Unloaded`; лямбды в `ref new …Handler` не
  захватывают `this` ref-класса сильной ссылкой там, где это создаёт цикл.

### 7.3 Модели

- **Строки** (`Data/rows.h`): POD-структуры `ChatRow`, `MessageRow`,
  `ContactRow` — UTF-8 и целые, как читает SQL.
- **Элементы** (`ViewModels/`): `ChatItem`, `MessageItem` — `ref class sealed`
  `[Bindable]`, `INotifyPropertyChanged`, не `DependencyObject`. Элемент
  хранит строку, из которой сделан, и тексты для экрана; строка в элемент
  превращается **на UI-потоке**, не на `Reader`: тексты зависят от языка
  (`Localizer`, превью по ключам WhatsApp) и от «сегодня» (`Format`), оба —
  UI-сервисы, и пересчитываются из сохранённой строки при смене языка, при
  `Resuming` и со сменой суток без запроса к БД; сотни строк — миллисекунды.
  Изменение поднимает один `PropertyChanged("")`: контрол строки заполняет
  свои части из кода целиком.
- **`ChatListModel`:** `Platform::Collections::Vector<Object^>` — перестановка
  делается `RemoveAt` + `InsertAt` того же объекта (два изменения, не `Reset`),
  своя реализация `IObservableVector` не нужна. На `Changed`:
  `SELECT … WHERE seq > last OR id IN (подсказки)`, слияние на месте
  (`Data/chatlistmerge`: `RefreshGate` — когда спрашивать, `mergeChats` —
  операции вставки, удаления, перестановки и обновления; хост-тесты):
  изменения строки — `PropertyChanged` элемента, новые — `ItemInserted`,
  перестановка — `ItemRemoved` + `ItemInserted` того же объекта. `Reset`
  (`ReplaceAll`) — только первая загрузка и смена `meta.epoch`: прокрутка и
  контейнеры живут. Контакты (`ContactListModel`) читаются только при новом
  `contacts.seq` или эпохе и меняются целиком.
- **`MessageModel`:** окно Sup: последние 50 по `(chat, ts)` при открытии,
  ещё 50 старше у верхнего края, изменения по `(chat, seq)`, не больше ~500
  строк (дальний край отрезается); кончились сохранённые — `FetchHistory`.
  Логика окна — `Data/MessageWindow` (хост-тесты).
- **Коалесценция:** пока запрос модели идёт, новые `Changed` только помечают
  её «грязной»; по завершении — один повторный запрос.

### 7.4 Навигация и жизненный цикл

- `Frame` из шаблона, `SuspensionManager` и `NavigationHelper` (обрабатывает
  `HardwareButtons::BackPressed`). Параметры навигации — только строки (JID),
  чтобы `SuspensionManager` мог их сохранить.
- Запуск: `OnLaunched` → `Settings` → сразу навигация на `SetupPage` или
  `MainPage` (UI не ждёт ядро) → параллельно рабочей задачей
  `sup_core_open` и открытие БД в `Reader` → `Hello` → `State`.
- `MainPage` — `NavigationCacheMode::Required` (список чатов не строится
  заново). `ChatPage` — тоже `Required` и **один экземпляр на все чаты**
  (как `ConversationPage` Sup: `prepare(jid)` в `OnNavigatedTo`).
- Переходы: `NavigationThemeTransition` с `ContinuumNavigationTransitionInfo`
  в чат (повторяет «континуум» заголовка WhatsApp), `CommonNavigationTransitionInfo`
  в остальных случаях.
- `Window::Activated` → `SetForeground`; открытие/уход с чата →
  `SetActiveChat`; видимый чат при активном окне → `MarkRead`.
- `Suspending` (с deferral): `SetForeground(false)`, `Suspend`, сохранение
  навигации. `Resuming`: `Resume`, `SetForeground(true)`, повторный запрос
  моделей. Завершение из приостановки — обычный холодный старт, ядро
  восстанавливается по БД.
- `sup_core_close` вызывается только при явном выходе (выход из аккаунта не
  закрывает ядро); на обычное закрытие приложения — не вызывается.

### 7.5 Статусная строка

`StatusBar` телефона: «соединение…», «загрузка истории» — через
`StatusBarProgressIndicator` (так делал WhatsApp: `SystemTray`
+ `ProgressIndicator`). Состояние — из `State`.

Показана строка или скрыта, решает экран, который пришёл: каждый экран
выставляет её в своём `Loaded` (мастер и Zune — скрыта, остальные — показана)
и не восстанавливает в `Unloaded` — `Loaded` следующего экрана может прийти
раньше, и строка возвращалась поверх Zune, сдвигая «Sup».

### 7.6 API телефона вне SDK

Порядок выбора для любой системной возможности:

1. **WinRT из SDK 8.1**, если покрывает задачу полностью (уведомления,
   контакты, выбор файлов, медиа, сеть, настройки).
2. **Win32 и системные API из DLL телефона**, если WinRT не покрывает,
   покрывает хуже (лишние копии, нет нужного режима, медленнее) или не
   даёт нужной интеграции с системой. Сюда же — функции, которые SDK
   прячет за `WINAPI_FAMILY_PHONE_APP` (`CreateThread`, `CreateFileMappingW`,
   именованные каналы, токены и дескрипторы безопасности…).

Как это устроено:

- Каждая такая возможность — один файл в `Sup/Platform/`
  (`Platform/<Feature>.h/.cpp`), наружу — обычный C++ или ref-класс,
  остальное приложение не знает, откуда функция.
- Файл компилируется в нужном разделе API: `#undef WINAPI_FAMILY` /
  `#define WINAPI_FAMILY WINAPI_FAMILY_DESKTOP_APP` в начале самого `.cpp`, до
  заголовков (свойство `PreprocessorDefinitions` в `.vcxproj` не работает:
  свойства платформы телефона добавляют `WINAPI_FAMILY_PHONE_APP` после него,
  а `cl` берёт последнее `/D`); без PCH и WinRT;
  прототипы, которых нет в заголовках SDK, объявляются в самом файле с
  комментарием-источником (заголовок Windows SDK / документация / экспорт).
- Импорт — поштучно: символ дописывается в `lib/appimports/<dll>_app.def`
  (и в `_x86.def` с `@N`), библиотеки пересобираются `llvm-dlltool`
  (`-m arm`; `-m i386 -k`), строка — в таблицу `lib/appimports/README.md`.
  Символ обязан быть в `lib/phone/exports_index.tsv` для этой DLL.
- `check_imports.py` проверяет `Sup.exe` после сборки так же, как ядро.
- В заголовке файла — почему не WinRT, какая DLL, на каком устройстве и
  сборке ОС проверено. Если API — недокументированный, это сказано явно,
  а вызов защищён проверкой результата (отказ → тот же путь, что без
  возможности).
- Доступ процесса AppContainer проверяется на телефоне до того, как на
  возможность опирается UI (у EchoHelper `OpenSCManager` отвечал 5 из
  приложения, хотя импорт был).

Ядро пользуется `lib/phone` целиком (через `phone_link()`): ему разрешено
всё, что экспортирует устройство, при той же проверке импортов.

## 8. Интерфейс

### 8.1 Откуда что

| Часть | Источник | Что берём |
|---|---|---|
| Мастер первой настройки | WhatsAppUWP (`docs/superpowers/specs/2026-10-20-setup-flow-design.md`, `src/app/pages/SetupPage.xaml`) | только вид и поведение экранов; код пишется заново |
| Главная «Zune» | WhatsAppUWP (`MainPage`, `SupTitle`) | огромное «Sup», пивот под ним, влёт заголовка |
| Главная «Metro» | декомпиляция: `pages/contactspage.xaml`, `ContactsPage.cs`, `ContactsPagePivotHeader`/`TabHeaderControl`, `controls/chatlistcontrol.xaml`, `ChatItemControl`/`ItemControlBase`/`ChatItemViewModel`, `CallHistoryList`, `WaStatusList`; XAP 2.18.370 — значки (`Images/`) и настоящий `themes/generic.xaml` из `WhatsApp.dll` | точь-в-точь: те же единицы и масштаб (§8.2), вкладки Chats / Calls / Status, панели приложения по вкладкам |
| Чат, пузыри, ввод, диалоги, меню | декомпиляция: `pages/chatpage.xaml`, `ChatPage.cs`, `MessageListControl`, `*MessageViewPanel`/`*MessageViewModel`, `ChatInputBar`, `EmojiTextBox`, `MessageFooterPanel`, `QuotedMessageViewPanel`, `DateDividerViewModel`, `UnreadDividerViewPanel` | разметка, размеры, анимации, состояния |

### 8.2 Перенос Silverlight 8.0 → WinRT 8.1

| WhatsApp (Silverlight) | SupRT (WinRT) |
|---|---|
| `phone:PhoneApplicationPage`, `NavigationService` | `Page`, `Frame` |
| `shell:ApplicationBar`, `ApplicationBarIconButton/MenuItem` | `Page.BottomAppBar` → `CommandBar`, `AppBarButton` (+`SymbolIcon`/`BitmapIcon`), `SecondaryCommands` |
| `shell:SystemTray`, `ProgressIndicator` | `StatusBar`, `StatusBarProgressIndicator` |
| `controls:Pivot` (Microsoft.Phone.Controls) | `Windows.UI.Xaml.Controls.Pivot` |
| `LongListSelector` (и `CompatibilityShims`) | `ListView` + `ItemsStackPanel`; группировка — `SemanticZoom` |
| `toolkit:ContextMenu` | `MenuFlyout`, открытие на `Holding` |
| `toolkit:TiltEffect` | встроенный наклон шаблонов 8.1 (`PointerDownThemeAnimation`) |
| `toolkit:TransitionService` (Turnstile, Slide) | `Frame.ContentTransitions` / `NavigationThemeTransition` |
| `MessageBox`, Coding4Fun-диалоги | `ContentDialog`, `MessageDialog` |
| `OnBackKeyPress` | `NavigationHelper` (`HardwareButtons::BackPressed`) |
| `PhoneFontSize*`, `PhoneSubtleBrush`, `PhoneInactiveBrush`, `PhoneChromeBrush` | `Themes/WhatsApp.xaml`: значения тёмной темы Silverlight 8.0 под префиксом `Wa` (`WaFontSizeLarge` 32, `WaSubtleBrush` #99FFFFFF…) — для перенесённых частей внутри `WaZoomBox` |
| единицы и `ZoomBox` WhatsApp (экран 480, `ResolutionHelper.ZoomMultiplier`) | `Controls/WaZoomBox`: раскладывает содержимое в единицах WhatsApp и масштабирует так, что единица на экране равна единице WhatsApp (множитель по диагонали — `Data/wazoom`, хост-тесты); числа WhatsApp (строка 68, имя 32, поля 24) переносятся как есть. Тема WinRT 8.1 (`TextStyle*FontSize`) — это Silverlight ×0,8, она остаётся своим частям Sup |
| `/Images/x.png` | `ms-appx:///Assets/Images/x.png` |
| `Localizable.Strings.Key` | `loc:Loc.Key="Key"` (§9) |
| код-построение `*MessageViewPanel : Grid` | шаблонные контролы `Controls/Messages/*` (`Control` + стиль в `Generic.xaml`), заполняемые из кода |

Тема и акцент — свои, не телефона: приложение всегда тёмное
(`Application.RequestedTheme="Dark"`), акцент — зелёный Sup `#086458`
(`UI.COLOR_ACCENT` Sup для MeeGo). Кисти SDK, сделанные из
`SystemColorControlAccentColor` (`themeresources.xaml`, словарь `Default`),
переопределены в `Themes/Sup.xaml` поимённо: системные кисти берут цвет из
своего словаря, переопределение одного цвета их не меняет. Что рисует не
приложение, а система (`MessageDialog`, клавиатура), этим кистям не подчиняется.

Картинки WhatsApp (галочки, значки превью, «без звука», «закреплён»,
аватары по умолчанию, значки панели) — PNG из XAP 2.18.370
(`Sup/Assets/Images/`, те же пути, что в XAP). Белые значки WhatsApp
перекрашивал (`IconUtils.CreateColorIcon`) в `PhoneSubtleBrush` или акцент —
в WinRT это `BitmapIcon`, который рисует альфу картинки цветом `Foreground`;
цветные (синие галочки, зелёный и синий микрофоны) — `Image` как есть.
Стили перенесённых контролов, которым нужны ключи `Wa*`, — неявные, в
`Themes/WhatsApp.xaml`: шаблон из `Generic.xaml` ресурсов приложения не видит.

Эмодзи WhatsApp рисовал спрайтами из XAP (`/Images/emojis/fullset-NN`,
`Emoji.cs`). SupRT рисует их системным цветным шрифтом Segoe UI Emoji
(`IsColorFontEnabled`, по умолчанию включён на телефоне 8.1): без спрайтов,
без своего разбора текста на картинки. Таблицы `Emoji.cs` (`TopFifty`,
группы) пригодятся панели эмодзи — не в v1.

### 8.3 Страницы v1

| Страница | Содержимое |
|---|---|
| `SetupPage` | заблокированный `Pivot` (`IsLocked`) с одним пунктом, «Sup» в `Pivot.Title` (`SupTitle`), шаги — дочерние элементы содержимого этого пункта, видим один (заголовок пункта — ключ шага из `Tag`, смена шага — своя раскадровка, как у пивота 8.1: старый шаг с заголовком уезжает с ускорением и гаснет (0,12 с), затем въезжает новый; одновременно двух шагов на экране нет (тексты накладывались), но и старый не пропадает по касанию (нажатая кнопка исчезала до того, как был виден её наклон): заблокированный пивот 8.1 при смене `SelectedIndex` показывал новый заголовок над пустым содержимым, а разблокированный на время перехода — заголовки соседей): язык → стиль → вход → QR-код / номер телефона; «нет сети» — последний шаг, куда ведёт только код (кнопки шагов туда не ведут, заголовок — как у шага); `NoiseBackground` на всю страницу; `RequestedTheme="Dark"`; `StatusBar` скрыт. Решения — `Data/setupflow` (`LoginFlow`: что показать по `State` и ответам, шаги, «назад», перевод английских ошибок ядра в ключи; хост-тесты); элементы ведёт код страницы — мастеру привязки не нужны, `SetupModel` нет. QR: строка `State.qr` → `Shared/qr` (на UI, это микросекунды) → `WriteableBitmap` сразу в целевом размере, модуль — целое число пикселей (растягивание `Image` в XAML размывает края, режима «ближайший сосед» нет); `Image` — `Stretch="Fill"` ровно в `side / scale` DIP: пиксель картинки для XAML — один DIP, и без этого на масштабе 2.4 код вылезал за белую подложку. Вид шагов QR и номера — по листу входа Sup для MeeGo: код или номер крупно, под ними нумерованные шаги «что сделать на телефоне», без абзацев; номер пишется на самой странице («+», цифры, линия под ними — `SupPhoneTextBoxStyle`), «получить код» — от 7 цифр, код привязки появляется по символу. Номер форматируется на ходу так, как пишет его страна набранного кода (коды стран префиксные — совпадает не больше одного), а после набранного серым идёт остаток примера этой страны (серый слой — второй, только для чтения, `TextBox` под полем с той же раскладкой: строку `TextBox` выкладывает выше `TextBlock` того же шрифта и ставит базовую линию по-своему, и подсказка-`TextBlock` стояла на 2–4 DIP выше цифр; «+» — часть текста поля); пока код не набран, пример и подсказка — страны языка (`ru-RU` → RU). Форматы — международный формат примера мобильного номера libphonenumber для каждого кода, таблицей `Data/phoneformats.inc` (генерирует `tools/gen-phoneformats.py`; на телефоне libphonenumber нет); решения — `Data/phoneformat` (хост-тесты); стёртый разделитель стирает цифру перед ним. Выход из мастера — `State.conn == Open` впервые → `SetupDone` → `MainPage` с очисткой стека. |
| `MainPage` | `ContentControl` с `ZuneMainView` или `MetroMainView` по `Settings.MainStyle`; смена — без перезапуска (замена содержимого). Zune: вкладки «чаты», «контакты» (из `contacts`), `CommandBar` — новый чат (v1 — неактивна), настройки. Metro: вкладки и панели приложения WhatsApp (§8.4). |
| `ChatPage` | заголовок (имя, присутствие из `Presence`), `MessageListControl`, `ChatInputBar` с `EmojiTextBox` (v1: `TextBox` с `IsColorFontEnabled`, без панели эмодзи). |
| `SettingsPage` | язык, вид главной, выход (`Logout`, подтверждение `ContentDialog`). Минимум, нужный, чтобы сменить выбор мастера. |

### 8.4 Zune и Metro

Оба вида — `UserControl` над одним `ChatListModel`; строка чата — общий
`ChatItemControl` в единицах WhatsApp (списки обоих видов — внутри
`WaZoomBox`). Zune — `SupTitle` (подбор кегля во всю ширину, видимая доля
90 px, «хвост» 0.08, влёт при запуске) над `Pivot` с обычными заголовками,
вкладки «чаты» и «контакты». Metro — `ContactsPage` WhatsApp целиком в его
единицах: строка вкладок `ContactsPagePivotHeader` (Light 32, черта 3, бейдж
24 — непрочитанные чаты; подпись длиннее 7 знаков при бейдже — 5 и «…»), под
ней `Pivot` без строк заголовка (части системного шаблона свёрнуты кодом),
`PivotItem.Margin = 0`; вкладки **Chats / Calls / Status**: список чатов
`ChatListControl` (строки 24 от краёв, подвал 24,24,24,88, пустой —
`StartNewChatHelpText` с «➕»), журнал звонков (пустой — ничего, как у
WhatsApp), шапка `WaStatusList` («Мой статус», `StatusSubtitleTooltip`,
«⋯»). У каждой вкладки своя панель приложения (`MainAppBar`,
`GetCallsAppBar`, `GetStatusAppBar`): значки WhatsApp, подписи строчными
(`Localizer::GetLower`, немецкий — как есть); пункты без функции пока
выключены. Строка состояния показана и молчит — главная WhatsApp о
соединении не пишет. Контакты в Metro — через «новый чат» (этап 4), как у
WhatsApp.

### 8.5 Контролы v1

| Контрол | Основа | Примечание |
|---|---|---|
| `NoiseBackground` | `SwapChainPanel`, D3D11 9_3 | шум Перлина в пиксельном шейдере (`ps_4_0_level_9_3`, байт-код заранее, `tools/build-shaders.cmd` → `Controls/NoisePs.h`), полразрешения + `SetMatrixTransform`, свой поток рендера по кадровым гасящим импульсам: 60 к/с, пока телефон успевает, иначе 30 (`Data/noisemath` `FramePacer`, раз в 10 с снова пробует 60); стоп на `Unloaded`/`Suspending` + `IDXGIDevice3::Trim`; пересоздание при `DEVICE_REMOVED`; нет устройства — сплошная заливка. Палитры Sup и «ошибка» — по спецификации мастера WhatsAppUWP. |
| `SupTitle` | `Control` | общий для мастера и Zune; `SetSmall` превращает его в маленький «SUP» заголовка пивота (стиль Metro) и обратно: обе надписи в шаблоне, переход — FLIP на `RenderTransform` и прозрачности, место под заголовком убывает распоркой-отступом покадрово (`CompositionTarget::Rendering`), так что шаг поднимается, а низ экрана стоит; в мастере выбор стиля на шаге «стиль» сразу меняет заголовок |
| `FlowButton` | подкласс `Button` | свойства `Icon` (`IconElement`) и `IconSide`; круг значка и выключенное состояние — части шаблона `AppBarButton` 8.1 один в один (38.5, обводка 2.5): значки мастера и панели приложения одинаковы; нажатие — как у `Button` 8.1 без подложки (наклон строки), круг и значок не меняются; не стиль с вложенными свойствами — `TemplateBinding` в WinRT их не берёт |
| `ChatItemControl` | `Control` | строка списка чатов WhatsApp в его единицах: круглый аватар 68 (фото ядра через `FetchAvatar` — по требованию, раз за сессию; иначе картинка WhatsApp по умолчанию на `PhoneChromeBrush`), имя 32, время 18, автор или значок статуса, значок превью, превью, «без звука», «закреплён», счётчик; акцент — у непрочитанного чата (`ShouldHighlight`) |
| `MessageListControl` | `UserControl` над `ListView` | §8.6 |
| `Controls/Messages/*` | `Control` на каждый тип | `TextMessageView`, `SystemMessageView`, `RevokedMessageView`, `UnsupportedMessageView`, `MediaPlaceholderView` (фото/видео/аудио/документ/стикер — подпись и значок), `DateDividerView`, `UnreadDividerView`; общие части `QuotedMessageView`, `MessageFooter` (время, «изм.», галочки) |
| `ChatInputBar` | `UserControl` | поле, отправка, ответ (полоса цитаты) |

### 8.6 Список сообщений

- `ListView` + `ItemsStackPanel` (виртуализация), `ItemTemplateSelector` по
  `MessageItem.Kind` → контрол из `Controls/Messages`.
- Заполнение — в `ContainerContentChanging` по фазам: фаза 0 — текст и
  размеры пузыря, фаза 1 — цитата и подвал, фаза 2 — тяжёлое (в v1 нет);
  `args->Handled = true`. Привязки `{Binding}` в пузырях не используются.
- Прилипание к низу (в 8.1 нет `KeepLastItemInView`):
  `ItemsUpdatingScrollMode = KeepItemsInView`; если до вставки новых снизу
  пользователь был у нижнего края (`VerticalOffset ≥ ScrollableHeight − ε`),
  после вставки — `ChangeView(null, ScrollableHeight, null, true)`.
- Подгрузка старых: `ScrollViewer::ViewChanged` у верхнего края →
  `MessageModel::LoadOlder()`; вставка сверху при `KeepItemsInView` держит
  видимые элементы на месте. `ISupportIncrementalLoading` не используется
  (он грузит у нижнего края).

### 8.7 Тексты интерфейса из WhatsAppCommon

Всё, что WhatsApp составлял из данных сообщения для показа, переносится
по поведению, но не по типам: WhatsApp работал со своей моделью `Message`
(FunXMPP, своя база), SupRT — со строками Sup (`MessageRow`, `ChatRow`).
Тексты — чистые функции в `Data/` (хост-тесты на примерах из WhatsApp),
строки берутся через `Localizer` по ключам WhatsApp.

| WhatsAppCommon | SupRT | v1 | Что делает |
|---|---|---|---|
| `Plurals.cs`, `Extensions.ParseLocArray` | `Data/Plurals` | да | категория числа по языку (правила WhatsApp, близкие к CLDR) и выбор формы из строки-массива |
| `Bidi.Format` | `Localizer::Format` | да | подстановка `{0}`, `{1}`…; изоляция направления (RLM/LRM) — нет: языков RTL в v1 нет |
| `DateTimeUtils` (`FormatCompact*`, `FormatLastSeen`, `GetDateTimeGroupingKey/Title`, `FormatDuration`) | `Services/Format` | да | время в списке чатов («сегодня» → время, вчера, день недели, дата), «был(а) в сети», разделители дней в чате; через `DateTimeFormatter` (§9) |
| `MessageExtensions.GetPreviewText(oneLine)`, `ChatItemViewModel` | `Data/preview` + ключи | да | превью в списке чатов: весь текст до 128 знаков UTF-16 (пара суррогатов не рвётся), переводы строк — пробелы; медиа — подпись или слово типа и значок; голосовое — длительность у микрофона; опрос (нет в 2.18) — «неподдерживаемое» |
| `NotificationString.GetTwoLineForMessage` | `Data/Preview` + ключи | позже | тексты тостов |
| `SystemMessageUtils`, `MultiParticipantsChatStrings` | `Data/SystemText` | да (основные) | строки «добавил», «вышел», «сменил тему», «сменил фото», смена номера; WhatsApp 2.18 хранил свои коды, SupRT получает `WebMessageInfo.StubType` из Sup — таблица соответствия «StubType → ключ строки» в `Data/SystemText` |
| `WaRichText`, `LinkDetector` | `Data/RichText` | да | разметка `*жирный*` `_курсив_` `~зачёркнутый~` ```` ```моно``` ````, ссылки, e-mail, упоминания → список отрезков с флагами `Formats` (те же значения); контрол пузыря строит из них `Inlines` (`Run`, `Bold`, `Italic`, `Hyperlink`) |
| `Emoji.cs` (крупные эмодзи) | `Data/Emoji` | да | «сообщение из 1–3 эмодзи» → `LargeEmojiMessageView` (как `LargeEmojiMessageViewPanel`): сегментация по кодовым точкам, без спрайтов |
| `CountryInfo` + `countries.tsv`, `PhoneNumberFormatter` | `Data/Phone` | по возможности | выбор страны и форматирование номера на шаге «номер телефона» мастера; `countries.tsv` лежит в XAP — нет файла → поле номера с кодом страны вручную |
| `JidHelper` | — | — | у Sup свои правила JID (LID ↔ номер), берутся они |

`Data/RichText` — ручной сканер, повторяющий регулярные выражения
`LinkDetector` (граничные условия `(?:^|[*_~\s]|\B)…(?=_|\W|$)` и порядок
слияния `MergeFormatings`), а не `std::regex`: в MSVC 2013 он медленный и
рекурсивный (переполнение стека на длинном тексте). Регулярки WhatsApp
переносятся в комментарий над сканером и в тесты.

Не берётся из WhatsAppCommon: `FunXMPP`, `Axolotl*`, `Sqlite*Context`
(своя схема), `Mms4*`/медиа-загрузки, `Voip*`, OneDrive-бэкапы, платежи,
`Wam` — всё это либо есть в baileys-cpp и Sup, либо вне целей.

## 9. Локализация

- Языки v1: `ru-RU`, `en-US` (по умолчанию, как `DefaultLanguage` шаблона),
  `de-DE`, `es-ES`, `tr-TR`; `Strings/<тег>/Resources.resw`, все в проекте как
  `PRIResource`.
- Смена на лету: `Localizer` держит `ResourceContext` с явным `Languages`
  выбранного языка и `ResourceMap` `Resources`; вложенное свойство
  `Loc.Key` ставит `TextBlock.Text`, `ContentControl.Content`,
  `TextBox.PlaceholderText`, `PivotItem.Header`, `AppBarButton.Label`;
  `Loc` помнит элементы со своим ключом (слабые ссылки), и `Loc::Refresh()`
  раздаёт им заново — обход визуального дерева не годится: пункты
  заблокированного пивота вне экрана в нём не лежат.
  `x:Uid` **не используется** — он связывается при загрузке страницы через
  контекст по умолчанию и на 8.1 не переключается без перезапуска.
  Дополнительно выставляется `ApplicationLanguages::PrimaryLanguageOverride`,
  чтобы следующий запуск и системные элементы были на том же языке.
- Нет ключа — показывается ключ (видно сразу).
- **Строки и формат — WhatsApp.** `tools/import-resx.py` переносит
  `WhatsAppCommon/Loc/AppResources.resx` в `Strings/en-US/Resources.resw`
  целиком (1880 ключей, имена и значения без изменений, `{0}`-подстановки
  .NET); свои строки Sup (мастер, Zune, ошибки ядра) добавляются туда же с
  префиксом `Sup` (`SupSetupNext`, `SupConnError…`), чтобы не столкнуться с
  ключами WhatsApp при повторном импорте. Переводы ru/de/es/tr: если найдётся
  XAP 2.18.370 — тот же скрипт берёт спутниковые `WhatsAppCommon.resources.dll`
  (через `resgen`/разбор `.resources`); иначе переводятся только ключи,
  реально используемые экранами (скрипт выводит их список по `Loc.Key` и
  `Localizer::Get` в исходниках).
- **Множественные числа — как в WhatsApp:** значение ключа `…Plural` —
  строка-массив, первый символ — разделитель (`|{0} unread message|{0} unread messages`),
  форма выбирается `Data/Plurals` (перенос `Plurals.cs`: категории по языку,
  индекс за пределами — последняя форма). Для ru — три формы, для tr — одна.
  Это заменяет схему `Key_one/_few/_many/_other`.
- Даты и время — `Windows::Globalization::DateTimeFormatting::DateTimeFormatter`
  с языком из `Localizer`, экземпляры кешируются в `Format` (создание
  дорогое); `Format` вызывается на `Reader` при сборке элементов.
- Ядро текстов для людей не делает: ошибки и состояния приходят кодами,
  переводит приложение.
- Ключи для перенесённых экранов WhatsApp — его имена ключей `AppResources`
  (`SettingsTitle`, `ArchivedChats`…): в C# WhatsApp это
  `AppResources.SettingsTitle` / `Localizable.Strings.SettingsTitle`, в XAML —
  `{Binding Path=Strings.SettingsTitle, Source={StaticResource Localizable}}`; при
  переносе это механически становится `loc:Loc.Key="SettingsTitle"` и
  `Localizer::Get(L"SettingsTitle")`.

## 10. Сборка

- `Sup.sln`, платформы `ARM` и `Win32` (эмулятор; как в `CPPExample.sln`),
  конфигурации Debug/Release. Проекты:
  - **`Sup`** — `Sup.vcxproj`, `ApplicationType=Windows Phone`, `8.1`,
    `v120_wp81`, как `CPPExample.vcxproj` (те же `ItemGroup`, `/bigobj`,
    `DisableSpecificWarnings 4453;28204`, PCH через `pch.cpp`). Добавлено:
    include `..\Shared`, линковка `SupCore.lib`, `sqlite3.lib` из
    `SupCore\out\$(Platform)\$(Configuration)` и `lib\appimports\$(Platform)\*.lib`, DLL —
    содержимым пакета (`DeploymentContent`), `Assets\cacert.pem`;
    пост-сборка — `check_imports.py` на `Sup.exe`. Зависит от `SupCore`.
  - **`SupCore`** — Makefile-проект, `SupCore\build.cmd <ARM|Win32> <Debug|Release>`:
    CMake + Ninja + llvm-mingw (`armv7-w64-mingw32` / `i686-w64-mingw32`),
    `-static` (libc++, libunwind, winpthreads внутри DLL), рантайм —
    `msvcrt.dll` телефона, `phone_link()` + `check_imports.py` для обеих DLL.
    У настольного Makefile-проекта есть только `Win32`, поэтому платформа
    телефона — в имени конфигурации (`Debug-ARM`, `Debug-x86`…), `Sup.sln`
    сопоставляет; порядок сборки — зависимость в решении, не
    `ProjectReference`. Import-библиотеки для MSVC — `llvm-dlltool` из `.def`,
    который пишет lld (`-Wl,--output-def`); все экспорты `__cdecl`, поэтому на
    x86 `-k` не нужен. DWARF выносится в `<образ>.debug` рядом (VS его не
    читает, в пакет не идёт). Версия ОС/подсистемы образов x86 — 6.2, как у
    `v120_wp81`: загрузчик эмулятора отвергает DLL пакета с 6.3 (0xC000007B),
    хотя сам он NT 6.3; ARM-устройство 6.3 принимает. Сборки одного дерева
    не идут параллельно (`locked.cmake`): две ninja в одном каталоге ломают
    `.ninja_deps` так, что каждая следующая сборка пересобирает всё.
  - MSBuild 12: без `NormalizeDirectory` и `Update=`/`Remove=` (VS2015+).
- **Release** — пакет, который уходит пользователям; как `n9-release` Sup для
  MeeGo: всё, что даёт инструмент, ради скорости и размера.
  - Ядро (`build.cmd … Release` → `CMAKE_BUILD_TYPE=Release`; Debug собирает
    RelWithDebInfo): `-O3`, LTO (ThinLTO clang/lld) по ядру, baileys-cpp и
    всему вендорному, включая zlib и protobuf (ExternalProject получают те же
    `_RELEASE`-флаги и `CMP0069 NEW`), `-ffunction-sections -fdata-sections`
    + `--gc-sections` (наружу — только C ABI, `SUP_API`), `--icf=safe`,
    `--strip-all` (DWARF — по-прежнему в `.debug` рядом). Без `-mcpu`: WP8.1
    идёт и на Krait, и на Cortex-A7; ARMv7 + NEON платформы — это и есть цель
    тройки. libopus на ARM — вне LTO: lld генерирует LTO для ARM COFF как PIC
    (статика — только на i386), и защита стека opus превращается в
    `movw/movt` «`__stack_chk_guard` − pc», для которого в ARM COFF нет
    релокации («Cannot represent this expression» при линковке); обычной
    компиляцией (статическая модель) он собирается и сохраняет защиту стека.
  - Приложение (MSVC 2013): `/GL` + `/LTCG`, `/O2` с `/Ot`, `/Ob2`, `/Oi`,
    `/GF`, `/Gy` + `/OPT:REF` + `/OPT:ICF`, `NDEBUG`; PDB — рядом с образом,
    не в пакете; `/GS` остаётся (приложение разбирает то, что пришло из сети).
    Пакет зависит от розничного VCLibs (`check_imports` сверяет с ним).
- Манифест: `Identity Name` и `PhoneProductId` — новый GUID, `DisplayName`
  «Sup», `OSMinVersion` 6.3.1 (как шаблон); возможности v1 —
  `internetClientServer`. Новые возможности добавляются вместе с функцией,
  которой они нужны.
- Хост: то же CMake-дерево с `llvm-mingw-x86_64.cmake` собирает `SupCore`,
  `protoc` и тесты (§13).
- `deps/`: подмодули `baileys-cpp` (`master`, рекурсивно, `--depth 1`),
  `protobuf` 21.12 (последний без abseil), `zlib` 1.3.1; `sqlite` — амальгама
  3.53.x вендорно. Правки baileys-cpp для телефона — в upstream `master`.
- baileys-cpp: `BAILEYS_NET_BACKEND=win32`, `BAILEYS_WITH_OPUS=ON`,
  `BAILEYS_WITH_GSTREAMER=OFF`, без тестов и примеров в сборке телефона;
  `Config::tlsCaFile` = `ca_file` из конфига ядра.
- Свежий `cacert.pem` Mozilla — при каждой сборке ядра (как `SUP_CA_BUNDLE`).

## 11. Ошибки и логи

- Ядро: каждая задача и слушатель обёрнуты; ошибки → `Reply` с кодом и лог;
  поток не умирает (правило Sup). Ошибки писателя — откат и одна повторная
  попытка; `SQLITE_FULL` → `State` «диск полон»; `SQLITE_CORRUPT` на
  `sup.db` → переименование, пересоздание, полная синхронизация.
- Приложение: `App::UnhandledException` → лог (в Debug — `__debugbreak`);
  исключения WinRT ловятся на концах цепочек задач; `HRESULT`/`Platform::Exception^`
  не выходят за обработчик события.
- Логи: `logs\core.log` (ядро, мс-метки, ротация 1 МБ, категории `SUP_DEBUG`
  из файла `sup\debug`) и `logs\ui.log` (приложение, тот же формат).
  baileys `Config::logger` — в лог ядра.

## 12. Правила кода

### 12.1 Слои (проверяются сборкой)

- `Data/*.cpp` и `Shared/**` компилируются с `CompileAsWinRT=false` и пустыми
  `ForcedUsingFiles`: `^` или `ref class` там не компилируется.
- `Data/` и `Shared/` не включают `<windows.h>` WinRT-частей и `ppltasks.h`.
- Тело, требующее WinRT, для класса из чистого слоя объявляется в чистом
  слое и определяется в `Services/` (приём EchoHelper `net::Socket`), без
  интерфейсов и фабрик.
- Прямые импорты из DLL телефона вне SDK — только в `Platform/` (§7.6);
  в других папках `lib/appimports` не используется.

### 12.2 C++ в приложении (MSVC 2013)

- Нет: `noexcept` (вместо — `throw()` через макрос `SUP_NOEXCEPT`),
  `constexpr`, пользовательских литералов, наследуемых конструкторов,
  `namespace a::b {`, неявных move-конструкторов (MSVC 2013 их **не
  генерирует** — пишутся явно или копирование запрещается).
- **Локальные `static` не потокобезопасны** в MSVC 2013 (magic statics — с
  VS2015): ленивые синглтоны только на UI-потоке или явно инициализированные
  при запуске.
- Есть и используются: `auto`, лямбды, range-for, `nullptr`, `enum class`,
  `std::unique_ptr`/`shared_ptr`, `std::atomic`, `std::thread`,
  `= delete`, вариадические шаблоны.
- Владение — RAII; голые `new`/`delete` только в `ref new`.

### 12.3 C++/CX

- Типы XAML и привязок — `ref class sealed`; публичные члены — PascalCase
  (требование WinRT); пространства имён `Sup`, `Sup::Pages`, `Sup::Views`,
  `Sup::Controls`, `Sup::ViewModels`, `Sup::Common`.
- Элементы привязки — `[Windows::UI::Xaml::Data::Bindable]`, не
  `DependencyObject`; `DependencyProperty` — только у контролов.
- `safe_cast` там, где тип гарантирован, `dynamic_cast` — где проверяется.
- Без `Platform::String^` в чистом C++: на границе — `Data/Utf`.
- Колбэки событий — методы класса (`ref new Handler(this, &T::OnX)`), не
  длинные лямбды в конструкторах.

### 12.4 Ядро

- Стиль Sup: `.clang-format` Sup, файлы lowercase, члены с `_` в конце,
  константы `kLikeThis`, пространство имён `sup` и подпространства по
  папкам. Перенесённые файлы сохраняют имена и структуру Sup, чтобы diff с
  MeeGo оставался читаемым.
- C++20 свободно; ни один заголовок ядра не включается приложением, кроме
  `Shared/sup_core.h`.

### 12.5 Общее

- Комментарии в коде — по-английски; документы — по-русски.
- **Каждый заголовок начинается с комментария, почему он устроен так**
  (правило Sup/EchoHelper): ограничение платформы, инвариант, что ломалось.
  Изменилось поведение — меняется и этот комментарий.
- Файлы проекта приложения — PascalCase, как в шаблоне VS (XAML и
  code-behind обязаны совпадать с `x:Class`); в `Data/`, `Shared/` и ядре —
  lowercase, как Sup.
- Два файла в одном проекте не носят одно базовое имя.

## 13. Тесты

- `tests/` — CMake, хост x86_64 llvm-mingw, googletest (из baileys-cpp):
  - перенос из Sup: `tst_wire` (против `Shared/wire`), `tst_store`,
    `tst_records`, `tst_ingest`, `tst_keystore`, `tst_threads`, `tst_session`
    (policy, backoff);
  - `Shared/wire` дополнительно компилируется с `-std=c++11`, чтобы
    C++14+ не просочился в общий код;
  - `Data/`: `ChatListMerge` (вставки, перестановки, без Reset),
    `MessageWindow` (страницы, потолок, отрезание), `Queries` на временной БД;
    `Plurals` (ru 1/2/5/11/21/112, tr, en), `RichText` (примеры разметки и
    ссылок, совпадающие с регулярками WhatsApp), `SystemText`, `Preview`, `Emoji`;
  - C ABI: открыть/послать/закрыть, нет колбэков после `close`, нет
    синхронного колбэка из `post`.
- На устройстве — ручной список проверки на каждом этапе (§15).

## 14. Готовность к демону

Что меняется, когда появится демон (по схеме EchoHelper):
`supd.exe` (llvm-mingw, сервисная запись) загружает ту же `SupCore.dll` и
переправляет кадры между C ABI и именованным каналом, который обслуживает
приложение; в приложении `InProcCoreLink` заменяется на `PipeCoreLink`.
Не меняется: протокол, `ControlClient`, модели, БД, страницы. Поэтому уже
сейчас:

- приложение не вызывает ядро иначе, чем кадрами;
- данные — только через `sup.db`, в папке, доступной сервису;
- ядро не зовёт WinRT и не зависит от жизненного цикла окна (только
  кадрами `Suspend`/`Resume`/`SetForeground`);
- `notify::collect()` остаётся в ядре — для тостов из демона.

## 15. Этапы

Каждый этап — свой план и рабочая сборка ARM на устройстве в конце.

0. **Каркас и проверки на устройстве.** Решение по форме CPPExample;
   `SupCore.dll` с `sup_core_abi()` и `sqlite3.dll` загружаются приложением
   на телефоне; `msvcrt.dll` и libc++ работают в AppContainer;
   Winsock + mbedTLS из DLL доходят до `web.whatsapp.com`; `std::thread`
   приложения; один вызов из `lib/appimports` в `Platform/` проходит из
   AppContainer; `check_imports` в сборке для всех трёх образов.
1. **Ядро.** Перенос Sup `common`/`core`/`daemon` в `SupCore`, `Shared/wire`,
   C ABI, хост-тесты зелёные. *Код и хост-тесты — 2026-10-22 (116 тестов,
   `check_imports` зелёный для ARM и x86); проверка на эмуляторе и телефоне
   кнопкой «Log in» MainPage — за человеком.*
2. **Мастер, локализация, вход.** `SetupPage`, `NoiseBackground`, `FlowButton`,
   `SupTitle`, `Localizer`, пять языков; QR и код привязки до `Open`. *Код и
   хост-тесты — 2026-10-22 (сборка ARM и x86, `check_imports` зелёный);
   проверка на эмуляторе и телефоне — за человеком.*
3. **Главная.** `ChatListModel`, `Reader`, `ZuneMainView`, `MetroMainView`,
   `ChatItemControl`, `SettingsPage`. *Код и хост-тесты — 2026-10-22 (сборка
   Debug и Release для ARM и x86, `check_imports` зелёный); проверка на
   эмуляторе и телефоне — за человеком.*
4. **Переписка.** `ChatPage`, `MessageModel`, пузыри v1, отправка текста,
   `MarkRead`, история по запросу, присутствие.

## 16. Риски и что проверить первым

| Риск | Проверка (этап 0) | Запасной путь |
|---|---|---|
| `msvcrt.dll` или импорты из `lib/phone` недоступны процессу AppContainer | загрузить DLL на телефоне, вызвать функцию, открыть сокет | сборка ядра VS2022 `/MT` + `WindowsPhoneCore.lib` (путь WhatsAppUWP) |
| Исключения C++ libc++/libunwind на armv7-windows в DLL | бросить и поймать внутри DLL на телефоне | `-fno-exceptions` невозможен для baileys → отчёт в llvm-mingw / сборка VS2022 |
| `BCryptGenRandom` недоступен приложению | энтропия mbedTLS на телефоне | `CryptographicBuffer::GenerateRandom` через колбэк из приложения в конфиге ядра |
| Переводы строк WhatsApp (спутниковые сборки), картинки и `countries.tsv` — только в XAP, которого нет | найти XAP 2.18.370 | en-US из `AppResources.resx` есть; ru/de/es/tr — свой перевод используемых ключей; `SymbolIcon` и `Path`; номер без выбора страны |
| Лимит памяти приложения WP8.1 на 512 МБ устройствах | замер на устройстве после этапа 4 | уменьшить окно сообщений, `mmap_size`, кеши |

### 16.1 Итог этапа 0 (2026-10-21)

Проверено кнопкой «Self-test» на MainPage (кадр `SelfTest`, ядро —
`SupCore/host/selftest.h`, приложение — `Sup/Services/SelfTest.h`) на
телефоне WP8.1 (ARM, Snapdragon 8974, Debug) и в эмуляторе 8.1 (x86, NT
6.3.9651, Debug). Запасные пути §16 не понадобились.

| Проверка | Телефон | Эмулятор |
|---|---|---|
| `SupCore.dll`, `sqlite3.dll` загружаются в AppContainer, `msvcrt.dll` телефона | да | да — после версии образов 6.2 (§10) |
| исключение libc++/libunwind бросается и ловится внутри DLL (`exception`) | ok | ok |
| `std::thread` ядра (`thread`) и приложения (`app-thread`) | ok | ok |
| `BCryptGenRandom` — энтропия mbedTLS (`entropy`) | ok | ok |
| Winsock + DNS до `web.whatsapp.com:443` (`tcp`) | ok | ok |
| mbedTLS + `cacert.pem`, рукопожатие и проверка сертификата (`tls`, www.microsoft.com) | ok | ok |
| WebSocket WhatsApp отвечает 101 (`wa`) | нет: сеть блокирует WhatsApp (TCP есть, TLS по SNI не проходит) — не код | ok |
| импорт из `lib/appimports` в `Platform/` из AppContainer (`appcontainer`) | ok, `yes` | ok, `yes` |
| `check_imports` для всех трёх образов | после каждой сборки | — |

Найдено по дороге:

- загрузчик эмулятора отвергает DLL пакета с версией ОС/подсистемы 6.3
  (0xC000007B) — образы x86 собираются с 6.2 (§10);
- провайдер Winsock эмулятора (`XdeWSP.dll`) отвечает `WSAEINVAL` на
  `select()` с пустым, но не нулевым набором — исправлено в baileys-cpp
  (`net: pass an empty fd_set to select() as nullptr`);
- на телефоне в сети, где WhatsApp заблокирован, этап 1 сможет войти только
  через VPN или прокси (`ConnectOptions::proxy` baileys).

## 17. Решения, принятые мной (не обсуждались отдельно)

- Цель — WP8.1 (ARM + x86-эмулятор); W10M запускает его как приложение 8.1.
- Языки v1: ru, en, de, es, tr; по умолчанию en-US.
- `SettingsPage` в v1 — минимальная (язык, вид, выход).
- Отдельная `sqlite3.dll` вместо второй копии SQLite в приложении.
- Кадры SupRT `NetworkChanged`, `Suspend`, `Resume` с номерами от `0x100`.
- `SrwLock`/`CondVar` вместо `std::mutex` MSVC 2013 в приложении.
- `x:Uid` не используется, вместо него `Loc.Key`.
- Строки WhatsApp импортируются целиком в en-US, свои — с префиксом `Sup`;
  множественные числа — формат и правила WhatsApp.
- Эмодзи — системный цветной шрифт, а не спрайты WhatsApp.
- `Data/RichText` — ручной сканер вместо `std::regex`.
- Схема Sup v9 переносится целиком как версия 1 SupRT.
- Комментарии в коде по-английски, документы по-русски.
- Порядок «сначала WinRT SDK, потом DLL телефона» и изоляция прямых
  импортов в `Sup/Platform/` (§7.6).
- Два стиля имён файлов: VS-PascalCase в приложении, lowercase Sup в ядре.

## 18. Оставлено исполнителю

- точные размеры, отступы и анимации — снимаются с XAML декомпиляции и
  WhatsAppUWP при переносе;
- внутреннее устройство `Reader` (одна очередь или приоритеты) при
  соблюдении §7.2;
- разбиение `ChatListModel` на классы, если реализация `IObservableVector`
  разрастётся;
- формат строки лога и имена категорий сверх Sup.

## Источники

- Sup: `F:\opt\projects\sup\docs\superpowers\specs\2026-09-27-backend-architecture-design.md`, `CLAUDE.md`
- EchoHelper: `docs/architecture.md`, `docs/conventions.md`, `build/toolchain/*`, `lib/appimports/README.md`, `tools/check_imports.py`
- WhatsAppUWP: `docs/superpowers/specs/2026-10-20-setup-flow-design.md` (только вид мастера)
- WhatsAppCommon 2.18.370 (декомпиляция): `WhatsAppCommon/Loc/AppResources.resx`, `WhatsApp/Plurals.cs`, `Extensions.cs` (`ParseLocArray`), `Bidi.cs`, `DateTimeUtils.cs`, `NotificationString.cs`, `SystemMessageUtils.cs`, `MultiParticipantsChatStrings.cs`, `WaRichText.cs`, `LinkDetector.cs`, `Emoji.cs`, `CountryInfo.cs`, `PhoneNumberFormatter.cs`, `AppState.cs` (`GetSupportedCultures`: переводы — спутниковые сборки XAP)
- baileys-cpp `master` `1137e20`: `README.md` (бэкенды сети, опции сборки)
- WP8.1 SDK: `Windows Phone Kits\8.1\References\CommonConfiguration\Neutral\Windows.winmd` (наличие API в §2)
- Microsoft Learn: «Optimize ListView and GridView» (ContainerContentChanging, фазы); «Asynchronous programming in C++/CX» (PPL, контексты продолжений, неосмотренные исключения); «Threading and Marshaling (C++/CX)»; «Weak references and breaking cycles (C++/CX)»; «Slim Reader/Writer (SRW) Locks»; «Visual C++ language conformance» (возможности MSVC 2013); «App lifecycle» (приостановка и завершение)
- SQLite: «Write-Ahead Logging»
