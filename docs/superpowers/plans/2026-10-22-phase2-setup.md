# Этап 2: мастер, локализация, вход — план реализации

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** закрыть этап 2 (spec §15): первый запуск ведёт мастер `SetupPage` (язык → стиль → вход → QR-код / номер телефона) на живом фоне до `State.conn == Open`, тексты переключаются на лету на пяти языках, выход из аккаунта возвращает в мастер.

**Architecture:** решения мастера, не зависящие от WinRT, — чистый C++11 в `Sup/Data/` с хост-тестами (`languages`, `setupflow`, `qr`, `noisemath`, `titlefit`); WinRT-часть — сервисы (`Localizer`, `Settings`, `NetworkMonitor`), контролы (`Loc`, `NoiseBackground`, `SupTitle`, `FlowButton`) и сама страница. Ядро не меняется: вход — кадры `Login` и `RequestPairingCode`, состояние — `State`; английские тексты ошибок ядра (`State.error`, `Reply.error`) переводит приложение по таблице в `Data/setupflow`. Вид и тайминги — по `WhatsAppUWP/docs/superpowers/specs/2026-10-20-setup-flow-design.md` (дальше «спека мастера»); её код не копируется.

**Tech Stack:** MSVC 2013 C++/CX + XAML (WP 8.1), Direct3D 11 уровня 9_3 (`d3d11.lib` из Windows Phone Kits 8.1, `fxc` из Windows Kits 8.1), qrcodegen (C, MIT), llvm-mingw x86_64 + googletest (хост-тесты `Data/`), Python 3 (`tools/`).

**Spec:** `docs/superpowers/specs/2026-10-21-suprt-design.md` (§7.1, §7.2, §7.4, §8.3, §8.5, §9, §12, §13, §15 этап 2) и спека мастера WhatsAppUWP (экраны, тайминги, палитры, шейдер).

## Global Constraints

- Приложение — C++11 из подмножества MSVC 2013: нет `noexcept`, `constexpr`, `namespace a::b {`, неявных move; локальные `static` не потокобезопасны (§12.2).
- UI-поток никогда не ждёт: ни SQL, ни файлов, ни `task::get()`/`wait()`, ни `join()` потока, ни замков дольше копирования полей (§7.2).
- `Data/` и `Shared/` — без WinRT (`CompileAsWinRT=false`, без PCH); файлы там — lowercase, как `Data/utf.*` (§12.1, §12.5). Остальное — PascalCase, табы, как шаблон.
- Ядро и C ABI не меняются (`SUP_CORE_ABI_VERSION 1`, `kProtocolVersion 14`).
- `x:Uid` не используется — только `Loc.Key` (§9). Свои ключи — с префиксом `Sup`; нет ключа — показывается ключ.
- Языки: `en-US` (по умолчанию), `ru-RU`, `de-DE`, `es-ES`, `tr-TR`; папки `Sup/Strings/<тег>/Resources.resw`.
- Каждый заголовок начинается с комментария «почему так» (§12.5); комментарии в коде — по-английски, документы — по-русски.
- Хост-тесты: `tests\build.cmd` (весь набор зелёный). Сборка: `MSBuild Sup.sln` Debug `ARM` и `Win32` без ошибок, `check_imports` для `Sup.exe` — `all imports resolve`.
- Коммит в `main` после каждой задачи, сообщение по-английски, с атрибуцией сессии.

## Review Focus

1. **Нет сети при запуске и пропажа сети посреди входа:** слой «нет сети» с «повторить», а не вечное кольцо; вернулась сеть — мастер продолжает с того же шага. — тест `SetupFlow.OfflineThenOnline` (задача 1) + ручной шаг эмулятора (задача 8).
2. **QR истёк / сервер недоступен до первого QR:** ядро уходит в `LoggedOut` без ошибки; мастер показывает «нажмите для нового кода», нажатие шлёт `Login`. — тесты `SetupFlow.QrExpiredOffersRetry`, `SetupFlow.ClosedBeforeQrOffersRetry` (задача 1).
3. **Приостановка посреди раскрытия / на шаге QR:** поток рисования стоит, `Trim` после его остановки, UI не ждёт его `join`; возврат — с того же места. — ручной шаг (задача 8), устройство потоков — ревью задачи 4.
4. **Смена языка на шаге, который не на экране:** заголовки и содержимое всех пунктов пивота переведены (не только видимого). — `Loc` раздаёт по реестру, а не по визуальному дереву (задача 3), ручной шаг (задача 8).
5. **Номер телефона с пробелами, `+`, скобками или слишком короткий:** ядро отвечает `BadRequest`, мастер показывает перевод «номер целиком, с кодом страны», не английский текст. — тест `SetupFlow.CoreErrorsTranslated` (задача 1).

---

### Task 1: `Data/languages` и `Data/setupflow` — решения мастера

**Files:**
- Create: `Sup/Data/languages.h/.cpp`, `Sup/Data/setupflow.h/.cpp`, `tests/tst_data.cpp`
- Modify: `tests/CMakeLists.txt`, `Sup/Sup.vcxproj` (+`.filters`; оба `.cpp` с `CompileAsWinRT=false`, `PrecompiledHeader=NotUsing`, как `Data\utf.cpp`)

**Interfaces:**
- Produces (`namespace sup { namespace data {`):
  - `struct LanguageInfo { const char *tag; const char *nativeName; };` `extern const LanguageInfo kLanguages[5];` — порядок и названия: `ru-RU` «Русский», `en-US` «English», `de-DE` «Deutsch», `es-ES` «Español», `tr-TR` «Türkçe» (UTF-8).
  - `std::string DefaultLanguage(const std::string &systemTag);` — по первому подтегу без учёта регистра; нет в списке или пусто — `"en-US"`.
  - `int LanguageIndex(const std::string &tag);` — индекс в `kLanguages`, `-1` нет.
  - `enum class SetupStep { Language = 0, Style = 1, Signin = 2, Qr = 3, Phone = 4 };` (значения = индексы пунктов пивота).
  - `SetupStep FirstStep(bool prefsDone);` — `Signin` при `prefsDone`, иначе `Language`.
  - `int BackTarget(SetupStep step, bool offline);` — индекс шага для «назад»: `Style→Language`, `Signin→Style`, `Qr→Signin`, `Phone→Signin`; `Language` и `offline` → `-1` (система закрывает приложение).
  - `const char *CoreErrorKey(const std::string &coreError);` — ключ строки для английского текста ядра, `nullptr` нет: `"Logged out on the phone"→"SupLoginUnlinkedPhone"`, `"WhatsApp refused this account"→"SupLoginRefused"`, `"The session is no longer valid"→"SupLoginSessionInvalid"`, `"The session was opened elsewhere"→"SupLoginReplaced"`, `"Enter the phone number with the country code"→"SupLoginPhoneFull"`, `"storage full"→"SupStorageFull"`, `"storage failed"→"SupStorageFailed"` (тексты — `SupCore/session/policy.cpp`, `session.cpp`, `host/corehost.cpp`; таблица с комментарием-источником).
  - `struct LoginView { std::string qr; std::string pairingCode; bool waiting; bool tapToRetry; bool finished; const char *statusKey; std::string statusRaw; };` — `statusKey == nullptr` и `statusRaw` пусто — строки статуса нет; `statusRaw` — текст ядра без ключа (показывается как есть).
  - `class LoginFlow { public: LoginFlow(); void OnLoginSent(); void OnState(const sup::wire::State &s); void OnNetwork(bool up); void OnPairingReply(const sup::wire::Reply &r); bool ShouldLoginOnEnter() const; bool Offline() const; LoginView View() const; };` — UI-поток; помнит «Login отправлен», «QR был показан» (сбрасывается в `OnLoginSent`), последнюю ошибку ответа на код.
  - Правила `View()`: `Open` → `finished`; `Connecting` → `waiting`, `SupLoginConnecting`; `Pairing` с `pairingCode` → код, `SupLoginEnterCode`; `Pairing` с `qr` → `qr`, `SupLoginCodeRefresh`; `LoggedOut` до `OnLoginSent` → `waiting` без статуса; `LoggedOut` после `OnLoginSent`: был QR → `tapToRetry`, `SupLoginCodeExpired`, не было → `tapToRetry`, `SupLoginClosed`; `Offline` без ошибки → `waiting`, `SupLoginNoServer`; непустой `State.error` → `CoreErrorKey` или `statusRaw` (поверх правил выше, кроме `finished`); ошибка `OnPairingReply` → её ключ, иначе `SupLoginCodeFailed` + `statusRaw = r.error`. `ShouldLoginOnEnter()` — `conn == LoggedOut`. `Offline()` — последний `OnNetwork(false)` без `OnNetwork(true)` после.
- `tests/CMakeLists.txt`: `app_test(name sources...)` — `sup_test` + `CXX_STANDARD 11`, `CXX_EXTENSIONS OFF`, `-Werror=c++14-extensions -Werror=c++17-extensions`, include `Sup/` и `Shared/`, исходники `Sup/Data/*.cpp` и `${SUP_WIRE}` поимённо.

- [ ] **Step 1: Тесты** `tests/tst_data.cpp`:
  - `Languages.DefaultFromSystemTag`: `"ru-RU"→"ru-RU"`, `"de-AT"→"de-DE"`, `"es-419"→"es-ES"`, `"tr"→"tr-TR"`, `"EN-gb"→"en-US"`, `"fr-FR"→"en-US"`, `""→"en-US"`; `LanguageIndex("es-ES") == 3`, `LanguageIndex("fr-FR") == -1`.
  - `SetupFlow.FirstStepAndBack`: `FirstStep(false) == Language`, `FirstStep(true) == Signin`; `BackTarget(Language,false) == -1`, `(Style,false) == 0`, `(Signin,false) == 1`, `(Qr,false) == 2`, `(Phone,false) == 2`, `(Qr,true) == -1`.
  - `SetupFlow.ConnectingThenQr`: `OnLoginSent()`; `State{Connecting}` → `waiting`, `"SupLoginConnecting"`; `State{Pairing, qr "2@x"}` → `qr == "2@x"`, `"SupLoginCodeRefresh"`, `!waiting`.
  - `SetupFlow.QrExpiredOffersRetry`: после QR `State{LoggedOut}` → `tapToRetry`, `"SupLoginCodeExpired"`; `OnLoginSent()` → `ShouldLoginOnEnter()` по-прежнему по `conn`; `State{Connecting}` → `!tapToRetry`.
  - `SetupFlow.ClosedBeforeQrOffersRetry`: `OnLoginSent()`, `State{Connecting}`, `State{LoggedOut}` → `tapToRetry`, `"SupLoginClosed"`; без `OnLoginSent()` `State{LoggedOut}` → `waiting`, `statusKey == nullptr`.
  - `SetupFlow.PairingCode`: `State{Pairing, qr "2@x", pairingCode "ABCD-EFGH"}` → `pairingCode == "ABCD-EFGH"`, `"SupLoginEnterCode"`.
  - `SetupFlow.CoreErrorsTranslated`: каждая из семи строк таблицы → свой ключ; `State{LoggedOut, error "Logged out on the phone"}` → `"SupLoginUnlinkedPhone"`; `OnPairingReply(Reply{BadRequest, "Enter the phone number with the country code"})` → `"SupLoginPhoneFull"`; `Reply{Failed, "boom"}` → `"SupLoginCodeFailed"`, `statusRaw == "boom"`; `State{Offline, error "xyz"}` → `statusKey == nullptr`, `statusRaw == "xyz"`.
  - `SetupFlow.OfflineThenOnline`: `OnNetwork(false)` → `Offline()`; `OnNetwork(true)` → `!Offline()`.
  - `SetupFlow.OpenFinishes`: `State{Open}` → `finished`.
- [ ] **Step 2: Запуск — падает** (`tests\build.cmd`: нет `Data/languages.h`).
- [ ] **Step 3: Реализация** по интерфейсам; проект — `ClCompile` с `CompileAsWinRT=false`.
- [ ] **Step 4: Запуск — проходит:** `tests\build.cmd` — `Languages.*`, `SetupFlow.*` и весь прежний набор; `MSBuild` ARM/Win32 — без ошибок (MSVC 2013 тоже компилирует `Data/`).
- [ ] **Step 5: Коммит** `Data: the setup wizard's decisions, host-tested`.

### Task 2: QR — `Shared/qr` и `Data/qr`

**Files:**
- Create: `Shared/qr/qrcodegen.h/.c` (копия `deps/baileys-cpp/third_party/qrcodegen/c/` без изменений, ревизия baileys в шапке `README` рядом: `Shared/qr/README.md` — откуда, лицензия MIT), `Sup/Data/qr.h/.cpp`
- Modify: `tests/tst_data.cpp`, `tests/CMakeLists.txt` (`tst_data` + `Shared/qr/qrcodegen.c`), `Sup/Sup.vcxproj` (`qrcodegen.c`: `CompileAs=CompileAsC`, `CompileAsWinRT=false`, без PCH)

**Interfaces:**
- Produces:
  - `struct QrModules { int size; std::vector<uint8_t> dark; };` — `size×size`, по строкам, `1` — тёмный.
  - `bool EncodeQr(const std::string &text, QrModules *out);` — `qrcodegen_encodeText`, `qrcodegen_Ecc_LOW`, `boostEcl = true`, маска авто, версии 1–40; `false` — не влезло.
  - `void RasterizeQr(const QrModules &q, int targetPx, int quietModules, std::vector<uint32_t> *bgra, int *sidePx);` — модуль = `targetPx / (q.size + 2*quietModules)` целых пикселей (не меньше 1), сторона = модуль × (`size + 2*quiet`), тёмный `0xFF000000`, светлый `0xFFFFFFFF` (BGRA для `WriteableBitmap`). Целый модуль — потому что растяжение `Image` размывает края (§8.3).

- [ ] **Step 1: Тесты:** `Qr.EncodesWhatsAppRef` — `EncodeQr("2@" + std::string(200, 'A'), &q)` → `true`, `q.size % 4 == 1`, `q.size >= 21`, левый верхний угол (0,0) тёмный (искатель), (7,7) светлый (разделитель); `Qr.RasterIntegerModules` — `QrModules{21, …}` с тёмным (0,0), `RasterizeQr(q, 260, 2, &px, &side)` → `side == 250` (модуль 10), пиксель (0,0) светлый (тихая зона), пиксель (20,20) тёмный, `px.size() == 250*250`; `RasterizeQr(q, 10, 2, …)` → модуль 1, `side == 25`.
- [ ] **Step 2: Запуск — падает.**
- [ ] **Step 3: Реализация;** `qrcodegen.c` в проекте как C. Не компилируется MSVC 2013 как C — тогда как C++ (`CompileAs=CompileAsCpp`) и ruling в журнал.
- [ ] **Step 4: Запуск — проходит:** `tests\build.cmd`; `MSBuild` ARM/Win32.
- [ ] **Step 5: Коммит** `QR: qrcodegen in Shared, integer-module raster in Data`.

### Task 3: Локализация — строки, `Localizer`, `Loc.Key`, `Settings`

**Files:**
- Create: `tools/import-resx.py`, `tools/test_import_resx.py`, `Sup/Strings/{ru-RU,de-DE,es-ES,tr-TR}/Resources.resw`, `Sup/Services/Localizer.h/.cpp`, `Sup/Services/Settings.h/.cpp`, `Sup/Controls/Loc.h/.cpp`
- Modify: `Sup/Strings/en-US/Resources.resw` (импорт WhatsApp + ключи `Sup`), `Sup/Sup.vcxproj` (+`.filters`; пять `PRIResource`), `Sup/Services/AppHost.h/.cpp` (владеет `Settings` и `Localizer`), `Sup/App.xaml.cpp` (регистрация `Loc`, язык до первой навигации), `Sup/Pages/MainPage.xaml(.cpp)` (строки — через `Loc.Key`/`Localizer`)

**Interfaces:**
- `tools/import-resx.py <AppResources.resx> <Resources.resw>`: разбор `xml.etree` (закомментированный пример в шапке resx не попадает), берутся корневые `<data>` без атрибута `type`; в `.resw` переписываются все ключи не на `Sup`, ключи `Sup*` сохраняются как были; порядок — WhatsApp по алфавиту, затем `Sup*` по алфавиту; UTF-8 с BOM, CRLF, шапка `.resw` как у VS. Источник: `..\WhatsAppDecompilated\WhatsAppCommon\WhatsAppCommon\Loc\AppResources.resx` (1880 ключей).
- Ключи `Sup` (en-US — тексты ниже; ru/de/es/tr — тексты одноимённого ключа из `..\WhatsAppUWP\src\app\Strings\<тег>\Resources.resw`, имя в скобках):
  - мастер: `SupSetupLanguageHeader` (`setup_language_header`), `SupSetupLanguageHint` (`setup_language_hint`), `SupSetupStyleHeader`, `SupSetupStyleHint`, `SupSetupStyleZune`, `SupSetupStyleMetro`, `SupSetupStyleNote`, `SupSetupSigninHeader` (`setup_signin_header`), `SupSetupSigninHint`, `SupSetupByQr` (`setup_by_qr`), `SupSetupByPhone`, `SupSetupQrHeader`, `SupSetupQrHint`, `SupSetupPhoneHeader`, `SupSetupPhoneHint`, `SupSetupPhonePlaceholder`, `SupSetupGetCode` (`setup_get_code`), `SupSetupOfflineHeader`, `SupSetupOfflineText`, `SupSetupNext`, `SupSetupBack`, `SupSetupRetry` — соответствие `SupSetupXxxYyy` ↔ `setup_xxx_yyy`;
  - вход: `SupLoginConnecting` (`login_connecting`), `SupLoginUnlinkedPhone`, `SupLoginRefused`, `SupLoginSessionInvalid`, `SupLoginWaitingCode`, `SupLoginPhoneFull`, `SupLoginEnterCode`, `SupLoginCodeFailed`, `SupLoginNoServer`, `SupLoginCodeExpired`, `SupLoginClosed`, `SupLoginCodeRefresh` — `SupLoginXxx` ↔ `login_xxx`; в `SupLoginCodeExpired` у en/ru слово «нажмите»/«tap» остаётся (QR нажимается);
  - новые (текстов в WhatsAppUWP нет):
    - `SupLoginReplaced`: en «The session was opened on another device.» / ru «Сеанс открыт на другом устройстве.» / de «Die Sitzung wurde auf einem anderen Gerät geöffnet.» / es «La sesión se abrió en otro dispositivo.» / tr «Oturum başka bir cihazda açıldı.»
    - `SupStorageFull`: en «The phone's storage is full: new messages wait for space.» / ru «Память телефона заполнена: новые сообщения ждут места.» / de «Der Telefonspeicher ist voll: neue Nachrichten warten auf Platz.» / es «La memoria del teléfono está llena: los mensajes nuevos esperan espacio.» / tr «Telefonun belleği dolu: yeni mesajlar yer bekliyor.»
    - `SupStorageFailed`: en «Sup cannot save messages. Restart the app.» / ru «Sup не может сохранять сообщения. Перезапустите приложение.» / de «Sup kann keine Nachrichten speichern. Starte die App neu.» / es «Sup no puede guardar mensajes. Reinicia la aplicación.» / tr «Sup mesajları kaydedemiyor. Uygulamayı yeniden başlatın.»
    - прежние `SupAppName` «Sup» (все языки), `SupCoreStarting` en «starting the core...» / ru «запуск ядра...» / de «Kern wird gestartet...» / es «iniciando el núcleo...» / tr «çekirdek başlatılıyor...», `SupSelfTest` en «Self-test» / ru «Самопроверка» / de «Selbsttest» / es «Autoprueba» / tr «Kendini sına». `SupLogin` удаляется (кнопку заменяет мастер, задача 7).
  - ru/de/es/tr содержат только ключи `Sup*` (переводов WhatsApp нет, XAP не найден — spec §9, §16); недостающий ключ берётся из en-US средствами PRI.
- `class Localizer` (UI-поток; один, во владении `AppHost`: `AppHost::Current().Localizer()`): `void SetLanguage(Platform::String^ tag)` — `ResourceContext` с `Languages = {tag}` + `ApplicationLanguages::PrimaryLanguageOverride = tag`, затем `Loc::Refresh()`; `Platform::String^ Get(Platform::String^ key) const` — `MainResourceMap->GetSubtree("Resources")->GetValue(key, context)->ValueAsString`, исключение или пусто → сам `key`; `Platform::String^ Language() const`.
- `ref class Loc sealed` (`Sup::Controls`): вложенное свойство `Key` (`String^`) — `static void Register()` (явно из `App::App()` до `InitializeComponent`: регистрация DP в статическом инициализаторе — до готовности XAML), `static DependencyProperty^ KeyProperty { get; }`, `static String^ GetKey(DependencyObject^)`, `static void SetKey(DependencyObject^, String^)`; при установке — текст сразу и элемент в реестр (`std::vector<Platform::WeakReference>`, мёртвые выбрасываются при обходе); `static void Refresh()` — заново раздать всем живым из реестра. Цели: `TextBlock.Text`, `ContentControl.Content` (кнопки, `ComboBoxItem`), `TextBox.PlaceholderText`, `PivotItem.Header`. Реестр, а не обход визуального дерева: пункты заблокированного пивота вне экрана не в дереве (Review Focus 4).
- `class Settings` (UI-поток, во владении `AppHost`: `AppHost::Current().Settings()`; над `ApplicationData::Current->LocalSettings->Values`): `String^ Language()` (`""` — не выбран) / `SetLanguage`; `int MainStyle()` (`0` Zune по умолчанию, `1` Metro) / `SetMainStyle`; `bool PrefsDone()` / `SetPrefsDone`; `bool SetupDone()` / `SetSetupDone`. Ключи: `ui.language`, `ui.mainStyle`, `setup.prefsDone`, `setup.done`.
- Запуск: язык — `Settings.Language()`, пусто → `DefaultLanguage(ApplicationLanguages::Languages->GetAt(0))`.

- [ ] **Step 1: Тест скрипта** `tools/test_import_resx.py` (`unittest`, как `test_check_imports.py`): на временном resx с закомментированным `<data name="Color1" type=...>`, двумя строками и `…Plural` (`|{0} contact|{0} contacts`) и на resw с ключом `SupX` → в результате оба ключа WhatsApp, `SupX` сохранён, `Color1` нет, значение `Plural` дословно, файл начинается с BOM.
- [ ] **Step 2: Запуск — падает** (`python tools/test_import_resx.py`: нет `import-resx.py`).
- [ ] **Step 3: Скрипт;** прогон на настоящем resx → `Sup/Strings/en-US/Resources.resw`; дописать ключи `Sup` в en-US; создать ru/de/es/tr.
- [ ] **Step 4: Запуск — проходит:** `python tools/test_import_resx.py`; `python tools/import-resx.py …` дважды подряд — второй прогон не меняет файл (`git diff --quiet`); в en-US 1880 + ключей `Sup`.
- [ ] **Step 5: `Localizer`, `Loc`, `Settings`, запуск;** MainPage: `CoreText`/`SelfTestButton` через `Loc.Key`.
- [ ] **Step 6: Сборка** `MSBuild` ARM/Win32; в `resources.pri` пакета (`AppPackages`/`bin`) есть все пять языков и `SupSetupNext` (поиск байтов в `.pri` — `makepri dump` на этом PRI падает). Языка нет — удалить `Sup\obj\**\{layout,pri,resources}.resfiles` и `priconfig.xml` (VS2013 не пересобирает их при новом `.resw`) и собрать заново; записать в журнал.
- [ ] **Step 7: Коммит** `Localization: WhatsApp's strings, five languages, Loc.Key switching live`.

### Task 4: Живой фон — `NoiseBackground`

**Files:**
- Create: `Sup/Data/noisemath.h/.cpp`, `Sup/Controls/Noise.hlsl`, `tools/build-shaders.cmd`, `Sup/Controls/NoiseVs.h`, `Sup/Controls/NoisePs.h` (генерируются, лежат в репозитории), `Sup/Services/SrwLock.h`, `Sup/Controls/NoiseRenderer.h/.cpp`, `Sup/Controls/NoiseBackground.h/.cpp`
- Modify: `tests/tst_data.cpp`, `Sup/Sup.vcxproj` (`d3d11.lib`; `.hlsl` — `None`, не `FxCompile`: байт-код готовый)

**Interfaces:**
- `Data/noisemath`: `extern const uint32_t kSupPalette[4]` = `0x054C43, 0x086458, 0x0D8271, 0x3FB39C`; `kErrorPalette[4]` = `0x7A0A0A, 0xB4300D, 0xE5481B, 0xFF7A36`; `void PaletteFloats(const uint32_t rgb[4], float out[16])` (RGBA, A = 1); `double ExpoEaseOut(double t, double exponent)` — как `ExponentialEase` WinRT в `EaseOut`: `1 − (e^(k(1−t)) − 1)/(e^k − 1)`, `t` обрезается в [0,1]; `float RevealRadius(double elapsedSec, float fullRadius)` — `fullRadius × ExpoEaseOut(elapsed / 0.8, 6)`; `float FarCorner(float cx, float cy, float w, float h)` — до дальнего угла; `double FieldTime(double seconds)` — `fmod(seconds × 0.4 × 0.375, 5780)` (5780 — общий период смещений `t·0.5, t·0.35, t·0.2` при периоде шума 289: шов незаметен, float не теряет точность); `float PaletteMix(double sinceChangeSec)` — линейно 0→1 за 0,8 с.
- `Noise.hlsl`: `vs_main` (вход `float2 POSITION`, один треугольник на весь буфер), `ps_main` — классический 3D-шум Перлина Gustavson webgl-noise (MIT, атрибуция в шапке), поле: `p × (0.75 / ширина) + (t·0.5, t·0.35)`, `z = t·0.2`; `n = pow(saturate((n+1)/2), 3.5)`; четыре цвета по `n·3`; смесь двух палитр по `mix`; круг: альфа `saturate((r − dist)/1.5 + 0.5)`, вывод премультиплицированный. `cbuffer` (176 байт): `float4 size` (x,y буфер; z время; w край 1.5), `float4 circle` (x,y центр; z радиус), `float4 mix`, `float4 a[4]`, `float4 b[4]`.
- `tools/build-shaders.cmd`: `fxc /T vs_4_0_level_9_3 /E vs_main /Vn g_noiseVs /Fh Sup\Controls\NoiseVs.h` и `/T ps_4_0_level_9_3 /E ps_main /Vn g_noisePs /Fh Sup\Controls\NoisePs.h`; `fxc` — `%ProgramFiles(x86)%\Windows Kits\8.1\bin\x86\fxc.exe`; без `if ( … )`-блоков с путём внутри (`(x86)` ломает разбор `cmd`).
- `Services/SrwLock.h`: `class SrwLock` (`SRWLOCK`, `Lock/Unlock`), `class SrwGuard` (RAII), без копирования (§7.2).
- `class NoiseRenderer` (обычный C++, `Microsoft::WRL::ComPtr`): живёт в `std::shared_ptr`, которым владеют панель и поток рисования. Поток (`std::thread`, отсоединённый) создаёт устройство (`D3D11CreateDevice`, `D3D_FEATURE_LEVEL_9_3`, `BGRA_SUPPORT`) и цепочку (`IDXGIFactory2::CreateSwapChainForComposition` через `IDXGIDevice → adapter → GetParent`; BGRA8, 2 буфера, `FLIP_SEQUENTIAL`, `ALPHA_MODE_PREMULTIPLIED`, размер = половина пикселей панели), отдаёт цепочку на UI (`ISwapChainPanelNative::SetSwapChain` только там) и рисует с `Present(2, 0)` (30 к/с от вертикальной развёртки, без таймеров), `IDXGISwapChain2::SetMatrixTransform` — масштаб `2 / CompositionScale`. Параметры (размер, палитра и момент её смены, центр, момент раскрытия, «во всю», «скрыто») — под `SrwLock`, поток копирует их в начале кадра. `DXGI_ERROR_DEVICE_REMOVED/RESET` — пересоздание на следующем кадре. `void Stop(bool trim, std::function<void()> done)` — флаг; поток выходит после текущего кадра, при `trim` — `ClearState` + `IDXGIDevice3::Trim` на своём потоке, затем `done` на UI. UI никогда не ждёт поток.
- `ref class NoiseBackground sealed : SwapChainPanel` (`Sup::Controls`, `[WebHostHidden]`): `internal:` `void SetPalette(bool error, bool animate)`, `void Reveal(Windows::Foundation::Point center, std::function<void()> done)` (`done` — `DispatcherTimer` через 0,8 с, одинаково с D3D и без), `void ShowAll()`, `void HideAll()`. Сама стартует на `Loaded`, стоит на `Unloaded`; `Suspending` — `Stop(true, …)` с deferral, `Resuming` — снова. Не создалось устройство или уровень ниже 9_3 — `Background` = `#086458` / `#B4300D`, раскрытие — `Opacity` 0→1 за 0,8 с.

- [ ] **Step 1: Тесты** `Noise.*`: `ExpoEaseOut(0,6) == 0`, `(1,6) == 1`, `(0.5,6)` ≈ `0.95257` (±1e-4), `(2,6) == 1`; `RevealRadius(0.4, 100)` ≈ `100 × ExpoEaseOut(0.5, 6)`, `RevealRadius(5, 100) == 100`; `FarCorner(0,0,3,4) == 5`, `FarCorner(1,1,4,4)` ≈ `sqrt(18)`; `FieldTime(5780 / 0.15 + 10)` ≈ `FieldTime(10)` (±1e-3); `PaletteFloats(kSupPalette, f)` → `f[0..3]` = `5/255, 76/255, 67/255, 1`; `PaletteMix(0.4) == 0.5`, `PaletteMix(2) == 1`.
- [ ] **Step 2: Запуск — падает.**
- [ ] **Step 3: `noisemath`;** `tests\build.cmd` — `Noise.*` проходят.
- [ ] **Step 4: Шейдер** и `tools\build-shaders.cmd` → `shaders: ok`, заголовки созданы.
- [ ] **Step 5: `SrwLock`, `NoiseRenderer`, `NoiseBackground`;** `d3d11.lib` в `AdditionalDependencies`.
- [ ] **Step 6: Сборка** ARM/Win32; `check_imports` для `Sup.exe` — новый импорт `D3D11.DLL!D3D11CreateDevice`, `all imports resolve`.
- [ ] **Step 7: Коммит** `NoiseBackground: Sup's living Perlin background on Direct3D 9_3`.

### Task 5: `SupTitle`, `FlowButton`, темы

**Files:**
- Create: `Sup/Data/titlefit.h/.cpp`, `Sup/Controls/SupTitle.h/.cpp`, `Sup/Controls/Motion.h/.cpp`, `Sup/Controls/FlowButton.h/.cpp`, `Sup/Themes/Generic.xaml`, `Sup/Themes/Sup.xaml`
- Modify: `tests/tst_data.cpp`, `Sup/App.xaml` (`MergedDictionaries`: `Themes/Sup.xaml`), `Sup/App.xaml.cpp` (`FlowButton::Register()`), `Sup/Sup.vcxproj`

**Interfaces:**
- `Data/titlefit`: `const double kTitleVisible = 90; const double kTitleTail = 0.08;` (`static const`, не `constexpr`); `double TitleFontSize(double width, double widthAt100)` — `100 × width / widthAt100` (`widthAt100 <= 0` → 100); `double TitleHidden(double lineHeight, double fontSize)` — `max(0, lineHeight + kTitleTail × fontSize − kTitleVisible)`.
- `ref class SupTitle sealed : Control` (шаблон в `Generic.xaml`: `TextBlock` `PART_Text` «Sup», `TextLineBounds="Tight"`, `FontFamily="Segoe WP Light"`): `void Fit(Pivot^ pivot)` — кегль по ширине пивота (`Measure` при 100, затем `TitleFontSize`), нижнее поле и `Clip` — хвост «p» `kTitleTail × кегль`, `Margin` корня пивотного заголовка: снять поля `TitleContentControl` (часть шаблона по имени) и поднять на `TitleHidden(...)` + верхний отступ видимой области (`ApplicationView::VisibleBounds.Top − Window::Bounds.Top`). Пивот зовёт `Fit` на `SizeChanged`. Тот же контрол — в Zune главной (этап 3).
- `Controls/Motion`: `TimeSpan Seconds(double)`, `void AddFlyIn(Storyboard^, DependencyObject^ target, String^ property, double delay)` — смещение 900 до `delay`, затем 0,8 с `ExponentialEase` 7 `EaseOut` к 0; `void AddFade(Storyboard^, DependencyObject^, double from, double to, double delay, double duration)`; `void AddSlide(…, double fromX, double toX, double delay, double duration)` — `ExponentialEase` 6.
- `ref class FlowButton sealed : Button` + `public enum class FlowIconSide { Left, Right }`: DP `Icon` (`IconElement^` — `SymbolIcon`, `PathIcon`, как у `AppBarButton`) и `IconSide` (`FlowIconSide`, по умолчанию `Right`); `static void Register()`; стиль по умолчанию в `Generic.xaml`: высота 72, без рамки и фона; текст 24, `PhoneFontFamilySemiLight`, у своего края, поле 19; значок — **части шаблона `AppBarButton` SDK 8.1 один в один** (`Windows Phone Kits\8.1\Include\abi\Xaml\Design\generic.xaml`): `Grid` 38.5×38.5, в нём `Ellipse` 38.5×38.5, `StrokeThickness` 2.5, `Fill` `AppBarItemBackgroundThemeBrush`, `Stroke` — `Foreground`, и `ContentPresenter` с `Icon` (растянут, как там); поле 19 у другого края; `Pressed` — как у `AppBarButton`: `Ellipse.Stroke` и `Fill` — `Foreground`, значок — `AppBarItemPressedForegroundThemeBrush`, текст не меняется; `Disabled` — круг, значок и текст `AppBarItemDisabledForegroundThemeBrush`. Значки на панели и в мастере выглядят одинаково. Сторона значка меняется из кода (`OnApplyTemplate` + обработчик DP: столбцы `PART_Text`/`PART_Icon`). Подкласс, а не стиль с вложенными свойствами (spec §8.5): `TemplateBinding` в WinRT не берёт вложенные свойства.
- `Themes/Sup.xaml`: кисти `SupEmeraldBrush` `#0D8271`, `SupHintBrush` (белый 80 %), стиль `SupHintTextStyle` (20, Segoe WP, `SupHintBrush`, поля 19, перенос), `SupPairingCodeStyle` (Consolas, 40, `CharacterSpacing` 120).
- Значки — `SymbolIcon`, как на панели приложения: далее `Symbol="Forward"`, назад `Back`, номер телефона `Phone`, повторить `Refresh`, получить код `Forward`; QR — `PathIcon` с геометрией `SupQrGlyphData` из `Themes/Sup.xaml` (три квадрата-искателя и несколько модулей, поле 20×20 — размер глифа `SymbolIcon`).

- [ ] **Step 1: Тесты** `Title.*`: `TitleFontSize(480, 160) == 300`, `TitleFontSize(480, 0) == 100`; `TitleHidden(200, 300) == 134`, `TitleHidden(50, 100) == 0`.
- [ ] **Step 2: Запуск — падает.**
- [ ] **Step 3: `titlefit`;** тесты проходят.
- [ ] **Step 4: `SupTitle`, `Motion`, `FlowButton`, темы.**
- [ ] **Step 5: Сборка** ARM/Win32 без ошибок.
- [ ] **Step 6: Коммит** `SupTitle, FlowButton and the Sup theme`.

### Task 6: Сервисы — `NetworkMonitor`, `ControlClient`, `AppHost`

**Files:**
- Create: `Sup/Services/NetworkMonitor.h/.cpp`
- Modify: `Sup/Services/ControlClient.h/.cpp`, `Sup/Services/AppHost.h/.cpp`, `Sup/Pages/MainPage.xaml.cpp`

**Interfaces:**
- `class NetworkMonitor` (UI-поток): `static bool HasInternet()` — `NetworkInformation::GetInternetConnectionProfile()`, не `nullptr` и `GetNetworkConnectivityLevel() == InternetAccess`; `void Start(std::function<void(bool up)> changed)` — `NetworkStatusChanged` (приходит на пуле) → `CoreDispatcher::RunAsync` → `changed(HasInternet())`, только при смене значения; токен снимается в деструкторе.
- `ControlClient` (UI-поток, без замков — как сейчас): `void Request(const std::string &frame, uint32_t reqId, std::function<void(const sup::wire::Reply &)> done)` — таблица `reqId → done`, `Reply` с этим `reqId` вызывает и убирает; `uint32_t NextReqId()` — публичный; `void RequestPairingCode(const std::string &phone, std::function<void(const sup::wire::Reply &)> done)`; `void NetworkChanged(bool up)`; подписки вместо одного `StateChanged`: `int Subscribe(std::function<void()> fn)`, `void Unsubscribe(int id)` — каждый `State` и `Fail` зовёт всех (копия списка перед обходом: подписчик может отписаться изнутри). `Login()` — остаётся.
- `AppHost`: ещё владеет `NetworkMonitor` (`Network()`), запускает его → `ControlClient::NetworkChanged`.
- `MainPage`: `Subscribe`/`Unsubscribe` в `OnNavigatedTo`/`OnNavigatedFrom` вместо `StateChanged`.

- [ ] **Step 1: Реализация** (логика проверяемых решений уже в `Data/setupflow`; здесь — проводка WinRT, проверяется сборкой и на устройстве, задача 8).
- [ ] **Step 2: Сборка** ARM/Win32; `tests\build.cmd` — зелёный.
- [ ] **Step 3: Коммит** `Services: network monitor, request replies, state subscriptions`.

### Task 7: `SetupPage` и навигация

**Files:**
- Create: `Sup/Pages/SetupPage.xaml/.h/.cpp`
- Modify: `Sup/App.xaml.h/.cpp`, `Sup/Services/AppHost.cpp`, `Sup/Pages/MainPage.xaml/.h/.cpp`, `Sup/Sup.vcxproj`

**Interfaces:**
- `App`: `static void ShowSetup()` — `Frame::Navigate(SetupPage)` и `BackStack->Clear()`; `static void ShowMain(bool fromSetup)` — `Navigate(MainPage, fromSetup ? "setup" : "")` и `BackStack->Clear()`. `OnLaunched`: `Settings.SetupDone()` → `MainPage`, иначе `SetupPage` (UI не ждёт ядро).
- `AppHost`: глобальная подписка на `State`: `conn == LoggedOut` при `Settings.SetupDone()` (отвязали на телефоне, вышли) → `SetSetupDone(false)` и `App::ShowSetup()`.
- `SetupPage` (`RequestedTheme="Dark"`, `NavigationCacheMode::Disabled`), сцена снизу вверх: `NoiseBackground` во всю страницу; `Pivot` `x:Name="Wizard"` с `IsLocked="True"`, `Opacity 0`, `SupTitle` в `Pivot.Title`, пять `PivotItem` (`Header` — `Loc.Key` `SupSetup…Header`): язык (`SupHintTextStyle` + `ComboBox` из `kLanguages`, названия на своём языке, без перевода), стиль (`ComboBox` из двух `ComboBoxItem` с `Loc.Key` `SupSetupStyleZune/Metro`, ниже `SupSetupStyleNote` мельче), вход (подсказка; `FlowButton` QR-код с `PathIcon` `SupQrGlyphData`, номер телефона, назад), QR (подсказка тремя строками; белый квадрат 260 с `Image` QR, `ProgressRing` поверх при `waiting`; строка статуса; назад), номер (подсказка; `TextBox` с `InputScope="TelephoneNumber"` и `PlaceholderText` через `Loc.Key`; «получить код»; код — `SupPairingCodeStyle`; статус; назад). Кнопки каждого шага прижаты к низу, основное действие выше, «назад» — самая нижняя. Слой «нет сети» — `Grid` поверх пивота (заголовок стилем заголовка пивота, текст, «повторить»). `ProgressRing` проверки — по центру рабочей области, `#0D8271`.
- Поток страницы (значения — спека мастера, раздел «Тайминги»; кривые — `ExponentialEase` 6, влёт — 7):
  1. `Loaded`: `StatusBar::GetForCurrentView()->HideAsync()` (задача с продолжением `try { get(); } catch (...) {}`); влёт «Sup» 0,8 с (`AddFlyIn` на `TranslateX` заголовка); кольцо проявляется за 0,2 с после влёта.
  2. Проверка `NetworkMonitor::HasInternet()`; кольцо крутится не меньше 1,2 с (`DispatcherTimer`).
  3. Кольцо гаснет 0,25 с; `Noise->Reveal(центр кольца)` с палитрой Sup или ошибки; на 0,48 с (60 % от 0,8) мастер или слой «нет сети» въезжает: сдвиг 60→0 и проявление за 0,5 с. Стартовый шаг — `FirstStep(Settings.PrefsDone())`.
  4. «далее»/«назад»: `IsLocked=false`, `SelectedIndex ± k`, `IsLocked=true`; нажатия в течение 0,4 с после смены игнорируются. «далее» на языке и стиле пишет `Settings` (`SetLanguage`/`SetMainStyle`; на стиле ещё `SetPrefsDone(true)`). Выбор языка в `ComboBox` — `Localizer::SetLanguage` сразу (тексты меняются на месте). Аппаратная «назад» (`HardwareButtons::BackPressed`, снимается в `OnNavigatedFrom`): `BackTarget(step, offline)`; `-1` — не обрабатывать.
  5. «нет сети → повторить»: кольцо, проверка ≥ 1,2 с; сеть есть — `SetPalette(false, true)` (перетекание 0,8 с), слой уходит влево, мастер въезжает справа; нет — кольцо гаснет. `NetworkMonitor` во время мастера: пропала сеть — слой «нет сети» с красной палитрой; вернулась — как «повторить» успешно (`LoginFlow::OnNetwork`).
  6. Вход на шаг QR или номер: `LoginFlow::ShouldLoginOnEnter()` → `ControlClient::Login()` + `OnLoginSent()`. QR-шаг: `View().qr` → `EncodeQr` + `RasterizeQr(q, 260 × RawPixelsPerViewPixel, 2, …)` → `WriteableBitmap` (байты через `IBufferByteAccess`), `Image.Width/Height = side / RawPixelsPerViewPixel`, `Stretch="None"`; одинаковую строку не перерисовывать. Нажатие на квадрат при `tapToRetry` → `Login()` + `OnLoginSent()`. Номер: «получить код» → `RequestPairingCode(текст поля, …)` → `OnPairingReply`. Статус — `Localizer::Get(statusKey)` или `statusRaw`.
  7. Финал (`View().finished`, впервые): содержимое мастера гаснет 0,3 с; под панелью — `PhoneBackgroundBrush` темы телефона (без вспышки); `Noise` растворяется (`Opacity` 1→0) 0,8 с; `Settings.SetSetupDone(true)`; `App::ShowMain(true)`.
  8. Повторный вход (`App::ShowSetup()` после выхода): при `PrefsDone` мастер открывается на «вход», «назад» ведёт к стилю и языку.
- Подписка на `State` (`Subscribe` в `OnNavigatedTo`, `Unsubscribe` в `OnNavigatedFrom`); колбэки асинхронного WinRT держат `WeakReference` на страницу (§7.2).
- `MainPage`: кнопка «Log in», строка `qr:` и `SupLogin` убираются (их заменяет мастер); параметр `"setup"` пока ничего не меняет (влёт/проявление главной — этап 3).

- [ ] **Step 1: Страница, навигация, правка MainPage.**
- [ ] **Step 2: Сборка** ARM/Win32 без ошибок, `check_imports` зелёный; `tests\build.cmd` зелёный.
- [ ] **Step 3: Коммит** `SetupPage: the first-run wizard from language to Open`.

### Task 8: Проверка на устройстве и документы

**Files:**
- Modify: `CLAUDE.md` (Status: этап 2; `Sup/Data` — хост-тесты `tst_data`), `docs/superpowers/specs/2026-10-21-suprt-design.md` (§15 — отметка этапа 2; §4 — `Shared/qr`, `Data/*` если разошлось; §11 и §16.1 — только если проверка нашла новое)

- [ ] **Step 1: Эмулятор (человек):** первый запуск с сетью — влёт, кольцо, раскрытие, язык (смена на лету на всех шагах, Review Focus 4), стиль, вход → QR в квадрате, через ~20 с новый; «назад» кнопкой и аппаратной клавишей; номер с пробелами и `+` → код или переведённая ошибка; короткий номер → «номер целиком…» на выбранном языке. Без сети (сеть эмулятора выключена) — красный слой, «повторить»; включить — мастер продолжает. Приостановка (Win+стрелка, «Lifecycle Events → Suspend») посреди раскрытия и на шаге QR — возврат без зависания.
- [ ] **Step 2: Телефон (человек):** плавность фона (30 к/с), поток стоит вне экрана; вход по QR с основного телефона (через VPN, если WhatsApp заблокирован) → финал → MainPage; отвязка на основном телефоне → мастер с шага «вход».
- [ ] **Step 3: Документы** по итогам шагов 1–2.
- [ ] **Step 4: Коммит** `Close phase 2: the setup wizard signs in on the device`.
