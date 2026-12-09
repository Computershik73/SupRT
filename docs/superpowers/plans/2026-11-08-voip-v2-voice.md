# Звонки V2 — голос: звук, экран звонка, входящий (Implementation Plan)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Голосовой звонок 1:1 из приложения: позвонить из чата, принять входящий на любой странице, слышать друг друга, без звука и громкая связь, экран звонка 2.16; пробы П1/П2/П6 — на устройстве в конце.

**Architecture:** Приложение отдаёт ядру медиа-обратный вызов (`InProcCoreLink`), и ядро V1 включает звонки. `Services/CallAudio` — WASAPI (захват и воспроизведение на своих потоках, 16 кГц через `Data/resample`), `Services/CallService` — владелец звонка на потоке UI (команды, `DisplayRequest`, переходы, звук), `Pages/CallScreenPage` — облик 2.16. Что экран показывает при каком `CallState` — чистая функция `Data/callview` (хост-тесты).

**Tech Stack:** MSVC 2013 C++/CX + XAML (WinRT 8.1), WASAPI (`ActivateAudioInterfaceAsync`, `IAudioClient2`, `mmdevapi.lib`), `Windows.Phone.Media.Devices.AudioRoutingManager`, `Windows.System.Display.DisplayRequest`, `Windows.Phone.Devices.Notification.VibrationDevice`; `Sup/Data` C++11 с хост-тестами.

**Spec:** [docs/superpowers/specs/2026-11-08-voip-calls-design.md](../specs/2026-11-08-voip-calls-design.md) — §1, §2, §3.4, §3.6, §4.1–§4.3, §5, §6 (П1, П2, П6). План 2 из 4 (V1 — ядро, сделан; V3 — видео; V4 — журнал, вкладка, баннер и кнопки звонка в сведениях о контакте и в журнале).

## Global Constraints

- MSVC 2013: без `noexcept`/`constexpr`/неявных move, function-local static не потокобезопасны. `Sup/Data` — C++11 без WinRT (`CompileAsWinRT=false`, `PrecompiledHeader NotUsing`, как `Data\plurals.cpp` в `Sup.vcxproj`), в хост-тестах — `app_data` в `tests/CMakeLists.txt`.
- Поток UI никогда не ждёт: WASAPI, активация устройств, `Join` потоков — не на нём.
- Ничто C++ не пересекает `SupCore.dll`; медиа — только `sup_core_config::media` / `sup_core_media_post` (`Shared/sup_core.h`). PCM на шве — int16, 16 кГц моно, 960 сэмплов (60 мс).
- WASAPI и `AudioRoutingManager` — из SDK, их место `Sup/Services` (в `Sup/Platform` — только импорты DLL вне SDK). `Sup.exe` проходит `check_imports` (новое: `MMDEVAPI.DLL!ActivateAudioInterfaceAsync`).
- Облик — 2.16 (`WhatsAppDecompilated\216\WhatsApp\pages\callscreenpage.xaml`, `CallScreenPage.cs`, `CallScreenViewModel.cs`), числа ×0.8 один раз; PNG и звуки — через `tools/wa-assets.txt` + `tools/import-wa-assets.py`.
- Строки — ключи WhatsApp (`CallScreen*`, `IgnoreCallTextReply0/1`, `IgnoreCallTypeAMessage`, `InitiateVoiceCall` уже в resw), язык переключается живьём (`Localizer`), не `x:Uid`.
- Шапка каждого нового заголовка — почему он так устроен. Коммиты — прямо в `main`.

## Review Focus

- **Входящий, пока открыта не главная страница** (настройки, сведения, мастер; переход в процессе) — экран звонка открывается поверх, «Назад» после конца возвращает туда же. Проверка — Task 8, шаг 3.
- **Звонок кончился, пока открыт выбор «Ответить сообщением»** — выбор закрывается, экран показывает «Звонок завершён». Проверка — Task 6, шаг 4 (эмулятор: собеседник кладёт трубку при открытом выборе).
- **Двойное нажатие «Ответить» / «Завершить»** — одна команда: кнопки гаснут после первого нажатия. Тест — Task 5 `CallService` хранит `_acting`; проверка — Task 8.
- **Микрофон или динамик не открылись** (отказ в доступе, занято другим приложением) — звонок идёт дальше, экран не падает, в журнале отладки строка `CallAudio:`; П1 записывает, что было. Проверка — Task 8.
- **Приложение свёрнуто посреди звонка и открыто снова** — экран звонка показывает «Звонок завершён» и закрывается (ядро завершило звонок на `Suspend`, `CallState Ended` пришёл после возобновления). Тест — Task 2 `CallView.EndedAfterResume`; проверка — Task 8.

---

### Task 1: Картинки и звуки звонка

**Files:**
- Modify: `tools/import-wa-assets.py` (строки с исходником `*.wav` копируются как есть в `Sup/Assets/Wa/<name>.wav`, без `.scale-240`), `tools/test_import_wa_assets.py`, `tools/wa-assets.txt`, `Sup/Sup.vcxproj` (+ `.filters`)

**Interfaces:**
- Produces: `ms-appx:///Assets/Wa/speaker.png`, `mute-call.png`, `message.png`, `wa-callscreen-icon.png`, `phone.png` (MRT, `.scale-240`), `ms-appx:///Assets/Wa/incoming.wav`, `end_call.wav`.

- [ ] **Step 1: Failing test** `test_wav_copied_verbatim` в `tools/test_import_wa_assets.py`: строка `216:Sounds/incoming.wav incoming` → в выходной папке `incoming.wav` с теми же байтами, что в xap, и нет `incoming.scale-240.*`.
- [ ] **Step 2:** Run `python -I tools/test_import_wa_assets.py` — FAIL.
- [ ] **Step 3:** Реализовать ветку `.wav` в `import-wa-assets.py`; добавить в `wa-assets.txt`: `216:assets/dark/speaker.png speaker`, `216:assets/dark/mute-call.png mute-call`, `216:assets/dark/message.png message`, `216:assets/dark/wa-callscreen-icon.png wa-callscreen-icon`, `216:assets/dark/phone.png phone`, `216:Sounds/incoming.wav incoming`, `216:Sounds/end_call.wav end_call`.
- [ ] **Step 4:** Run тесты — PASS; `python -I tools/import-wa-assets.py`; новые файлы — в `Sup.vcxproj` (`Image`/`Content` как соседние `Assets\Wa\*`).
- [ ] **Step 5:** Commit `assets: the call screen's pictures and sounds (2.16)`.

### Task 2: `Data/callview` — что показывает экран звонка

**Files:**
- Create: `Sup/Data/callview.h`, `Sup/Data/callview.cpp`
- Modify: `tests/CMakeLists.txt` (в `app_data`), `Sup/Sup.vcxproj` (+ `.filters`)
- Test: `tests/tst_chat.cpp` (раздел `CallView`)

**Interfaces:**
- Consumes: `sup::wire::CallState`, `CallPhase` (`Shared/wire/protocol.h`), `formatDuration(int)` (`Data/preview.h`).
- Produces (`namespace sup { namespace data {`):
  ```cpp
  enum class CallScreen { Incoming, InCall, Ended };
  struct CallView {
      CallScreen screen;
      std::string labelKey;   // resw key of the line above the name; "" when Active (duration instead)
      std::string duration;   // formatDuration((now - startedAt) / 1000) when Active, else ""
      bool ringtone;          // incoming and ringing: incoming.wav + vibration
      bool ringback;          // outgoing and ringing at the peer: the ringback tone
      bool audio;             // Connecting or Active: CallAudio runs
  };
  CallView callView(const sup::wire::CallState &s, int64_t nowMs);
  ```

- [ ] **Step 1: Failing tests** (`TEST(CallView, …)`):
  - `IncomingRinging` — `incoming, Ringing` → `Incoming`, `"CallScreenLabelIncomingCall"`, `ringtone`, `!audio`.
  - `OutgoingDialing` — `Calling` → `InCall`, `"CallScreenLabelDialing"`, `!ringback`.
  - `OutgoingRinging` — `!incoming, Ringing` → `"CallScreenLabelRinging"`, `ringback`.
  - `Connecting` — → `"CallScreenLabelConnecting"`, `audio`, `!ringback`.
  - `ActiveShowsDuration` — `Active, startedAt 1000`, now `66000` → `labelKey ""`, `duration "1:05"`, `audio`.
  - `EndedRejected` — `!incoming, Ended, "rejected"` → `Ended`, `"CallScreenLabelRejected"`.
  - `EndedUnanswered` — `!incoming, Ended, "timeout"` → `"CallScreenLabelUnavailable"`.
  - `EndedAfterResume` — `Ended, "connection_closed"` → `"CallScreenLabelEnded"`, `!audio`, `!ringtone`.
- [ ] **Step 2:** `tests\build.cmd` — FAIL (нет `callview.h`).
- [ ] **Step 3:** Реализовать (таблица выше; иные причины конца → `CallScreenLabelEnded`).
- [ ] **Step 4:** `tests\build.cmd` — PASS.
- [ ] **Step 5:** Commit `feat(data): what the call screen shows (callview)`.

### Task 3: `Data/resample` и `Data/tones`

**Files:**
- Create: `Sup/Data/resample.h/.cpp`, `Sup/Data/tones.h/.cpp`
- Modify: `tests/CMakeLists.txt`, `Sup/Sup.vcxproj` (+ `.filters`)
- Test: `tests/tst_chat.cpp` (разделы `Resample`, `Ringback`)

**Interfaces:**
- Produces:
  ```cpp
  // Any rate <-> any rate, float mono; state kept between calls (a stream in chunks).
  class Resampler {
  public:
      Resampler(int inRate, int outRate);
      void process(const float *in, size_t n, std::vector<float> &out);  // appends
  };
  // ETSI ringback at 16 kHz: 425 Hz, 1 s on / 4 s off, peak 0.25 full scale.
  class Ringback {
  public:
      Ringback();
      void next(int16_t *frame);  // 960 samples
  };
  ```
- Фильтр — windowed-sinc FIR (32 tap на выходную частоту, окно Блэкмана, срез 0.45 × меньшей частоты) с линейной интерполяцией фаз; когда частоты равны — копия.

- [ ] **Step 1: Failing tests:** `Resample.DownKeepsLengthAndTone` (48 000 → 16 000: 4 800 сэмплов синуса 1 кГц амплитуды 0.5 → 1 600 ± 1, амплитуда после первых 64 — 0.5 ± 0.05); `Resample.UpTriples` (16 000 → 48 000: 960 → 2 880 ± 2); `Resample.DownRemovesAlias` (12 кГц при 48 000 → 16 000: пик после первых 64 < 0.05); `Resample.ChunksEqualWhole` (то же, по 480 сэмплов и разом — разница < 1e-5); `Ringback.OnThenOff` (кадр 0 — пик 8191 ± 2; кадры 17…83 — нули; кадр 84 снова звучит).
- [ ] **Step 2:** `tests\build.cmd` — FAIL.
- [ ] **Step 3:** Реализовать.
- [ ] **Step 4:** `tests\build.cmd` — PASS.
- [ ] **Step 5:** Commit `feat(data): resampler and ringback for call audio`.

### Task 4: Звонок в `ControlClient` и медиа в `InProcCoreLink`

**Files:**
- Modify: `Sup/Services/ControlClient.h/.cpp`, `Sup/Services/InProcCoreLink.h/.cpp`, `Sup/Services/AppHost.h/.cpp`

**Interfaces:**
- Produces (`ControlClient`, поток UI):
  ```cpp
  void StartCall(const std::string &jid, std::function<void(const sup::wire::Reply &)> done);  // video false (V3)
  void AcceptCall(const std::string &callId);
  void RejectCall(const std::string &callId);
  void EndCall(const std::string &callId);
  void SetCallMuted(const std::string &callId, bool muted);
  int SubscribeCall(std::function<void(const sup::wire::CallState &)> fn);  // every CallState frame
  void UnsubscribeCall(int id);
  ```
- Produces (`InProcCoreLink`):
  ```cpp
  struct MediaSink {  // the core's media thread; copies and returns at once
      virtual void OnMedia(unsigned kind, const char *callId, const unsigned char *data, unsigned len, unsigned arg) = 0;
  };
  void SetMediaSink(MediaSink *sink);  // UI thread; nullptr: frames dropped
  bool PostMedia(unsigned kind, const std::string &callId, const unsigned char *data, unsigned len, unsigned arg);  // any thread; false: no core
  ```
  `sup_core_config.media = &InProcCoreLink::OnMedia`, `media_ctx = this` — с этого коммита ядро включает звонки. `_core` и сток — `std::atomic` (их читают медиа-потоки).
- Produces (`AppHost`): `InProcCoreLink &CoreLink()`; `bool CallsAvailable() const` — `!BackgroundActive() && Client().IsReady()`; `Services::CallService &Calls()` (Task 5 создаёт).

- [ ] **Step 1:** Реализовать; шапки `ControlClient.h` («So far: …» + calls) и `InProcCoreLink.h` (медиа-поток: что можно в `OnMedia`) дополнить.
- [ ] **Step 2:** `MSBuild Sup.sln Debug Win32` и `ARM` — 0 ошибок; `check_imports` для `Sup.exe` зелёный.
- [ ] **Step 3:** Commit `feat(app): call commands and the media channel`.

### Task 5: `CallAudio` (WASAPI) и `CallService`

**Files:**
- Create: `Sup/Services/CallAudio.h/.cpp`, `Sup/Services/CallService.h/.cpp`
- Modify: `Sup/Services/AppHost.h/.cpp`, `Sup/Package.appxmanifest` (`<DeviceCapability Name="microphone" />`), `Sup/Sup.vcxproj` (+ `.filters`, `mmdevapi.lib` в `AdditionalDependencies` ARM и Win32)

**Interfaces:**
- Consumes: Task 3 (`Resampler`, `Ringback`), Task 4 (`MediaSink`, `PostMedia`, `ControlClient` calls), Task 2 (`callView`).
- Produces (`CallAudio : InProcCoreLink::MediaSink`):
  ```cpp
  explicit CallAudio(InProcCoreLink &link);
  void Start(const std::string &callId);  // UI thread; devices open on the thread pool, never waited for
  void Stop();                            // UI thread; threads joined on the thread pool
  void SetMuted(bool muted);              // capture sends silence
  void SetRingback(bool on);              // render plays Ringback instead of the peer
  bool SpeakerAvailable() const;          // AudioRoutingManager answered (P2)
  bool SetSpeaker(bool on);               // false: not allowed / failed
  ```
  Устройства: `MediaDevice::GetDefaultAudioCaptureId/RenderId(AudioDeviceRole::Communications)`, `ActivateAudioInterfaceAsync` → `IAudioClient2::SetClientProperties({sizeof, FALSE, AudioCategory_Communications})` (ошибка → без свойств, `OutputDebugString("CallAudio: no Communications category")` — П1), общий режим, `AUDCLNT_STREAMFLAGS_EVENTCALLBACK`, буфер 40 мс; формат — `GetMixFormat` (float32 или int16, 1–2 канала → моно), `Resampler` к/от 16 кГц. Воспроизведение берёт из кольца на 8 кадров (переполнение — выбросить старое, пусто — тишина). Ошибка активации любого устройства — строка `CallAudio: …`, звонок идёт без него.
- Produces (`CallService`, поток UI):
  ```cpp
  CallService(ControlClient &client, InProcCoreLink &link);
  void Start();                                  // AppHost::Start: subscribes to CallState
  const sup::wire::CallState *Current() const;   // nullptr: no call
  std::string PeerJid() const;                   // the call's, or the one being dialled
  void Place(const std::string &jid);            // StartCall + CallScreenPage at once; ignored while a call is live
  void Answer(); void Decline(); void Hangup();  // ignored while _acting (one tap, one command)
  void SetMuted(bool muted);
  bool SetSpeaker(bool on);
  void ReplyWithText(const std::string &text);   // SendText(peer) + Decline
  int Subscribe(std::function<void()> fn); void Unsubscribe(int id);  // after every change
  ```
  На каждый `CallState`: `callView` → `CallAudio` Start/Stop/SetRingback; `DisplayRequest::RequestActive` с первого не-`Ended`, `RequestRelease` на `Ended`; входящий `Ringing`, а на экране не `CallScreenPage` → `rootFrame->Navigate(CallScreenPage::typeid)`. `_acting` сбрасывается с каждым новым `CallState`. Ответ `StartCall` с ошибкой → искусственный `Ended` (`reason "start_failed"`) для экрана.

- [ ] **Step 1:** Реализовать `CallAudio`, `CallService`; `AppHost` создаёт `CallService` и отдаёт `CallAudio` в `SetMediaSink`.
- [ ] **Step 2:** `MSBuild Sup.sln` Win32 и ARM — 0 ошибок, `check_imports` для `Sup.exe` зелёный (`MMDEVAPI.DLL`).
- [ ] **Step 3:** Commit `feat(app): call audio (WASAPI) and the call service`.

### Task 6: `CallScreenPage` (облик 2.16)

**Files:**
- Create: `Sup/Pages/CallScreenPage.xaml/.xaml.h/.xaml.cpp`
- Modify: `Sup/Sup.vcxproj` (+ `.filters`)

**Interfaces:**
- Consumes: `CallService` (Task 5), `callView` (Task 2), `readChatHeader` (`Data/queries.h`: `title`, `avatarPath`) через `Reader::run`, `phoneTitle(jid)` (`Data/rows.h`).
- Разметка — `callscreenpage.xaml` 2.16 ×0.8: верхняя строка 444 (555), фото `UniformToFill` (нет фото — `default-contact-icon`), градиенты 96 и 160 (120, 200) теми же стопами; шапка — `wa-callscreen-icon` 20×20 и текст `TitleBlock` (ключ — как в `CallScreenPage.cs` 2.16); строка состояния/длительности, имя 70.4 (88) `PhoneTextTitle1Style`, номер; входящие кнопки 67.2 (84) / зазор 4.8 (6): «Ответить» (акцент), «Игнорировать», «Ответить сообщением» на всю ширину; в разговоре 75.2 (94): «Динамик» (скрыт без `SpeakerAvailable`), «Без звука», «Завершить» (акцент, на 3 колонки). «Bluetooth» и «Сообщение» не показываются (спек §1; «Сообщение» — с баннером в V4). Иконки 38.4 (48), подписи 14.4 (18).
- Поведение: длительность — `DispatcherTimer` 1 с, пока `Active`; рингтон — `MediaElement` `incoming.wav` `IsLooping`, вибрация `VibrationDevice` 1 с каждые 2 с, пока `ringtone`; `end_call.wav` на `Ended`, страница уходит назад через 2 с. «Назад»: входящий звонит — ничего (2.16), идёт разговор — ничего до V4 (баннера ещё нет), `Ended` — назад сразу. «Ответить сообщением» — `ListPickerFlyout`, заголовок `CallScreenTextReplyPickerHeader` с именем, пункты `"IgnoreCallTextReply0"`, `"IgnoreCallTextReply1"` (в кавычках, как 2.16) → `ReplyWithText`, `IgnoreCallTypeAMessage` → `Decline` + `ChatPage(jid)`; на `Ended` открытый выбор закрывается.

- [ ] **Step 1:** Разметка и код.
- [ ] **Step 2:** `python -I tools/emu.py build` — 0 ошибок.
- [ ] **Step 3: Эмулятор, входящий:** `emu.py deploy --clean`, войти; с телефона позвонить → экран звонка поверх главной, рингтон; «Отклонить» → у звонящего «отклонено», экран закрывается. Снимки `emu.py shot` до/после.
- [ ] **Step 4: Эмулятор, конец при открытом выборе:** входящий → «Ответить сообщением» → собеседник кладёт трубку → выбор закрыт, «Звонок завершён».
- [ ] **Step 5:** Commit `feat(ui): the call screen (2.16)`.

### Task 7: Кнопка звонка в чате

**Files:**
- Modify: `Sup/Pages/ChatPage.xaml.cpp` (панель приложения), `Sup/Pages/ChatPage.xaml.h`

**Interfaces:**
- Consumes: `CallService::Place`, `AppHost::CallsAvailable`.
- `BarButton(L"phone.png", loc.GetLower(L"InitiateVoiceCall"))` третьей в `PrimaryCommands` (как `defaultBar.Buttons.Insert(2, callButton)` в 2.16) — только чаты `ChatKind::User`; `IsEnabled = CallsAvailable() && !_readOnly`, обновляется по `State` (подписка уже есть у страницы).

- [ ] **Step 1:** Кнопка; нажатие → `AppHost::Current().Calls().Place(jid)`.
- [ ] **Step 2:** Эмулятор: исходящий на телефон — «Вызов…» → «Звонит…» (гудки) → ответ на телефоне → длительность идёт, голос слышен в обе стороны (микрофон хоста); «Завершить» — у собеседника конец.
- [ ] **Step 3:** Commit `feat(ui): a call button in the chat`.

### Task 8: Устройство: пробы П1, П2, П6 и проверка

**Files:**
- Modify: `docs/superpowers/specs/2026-11-08-voip-calls-design.md` (§2 — строки П1, П2, П6; §6 — итоги), `CLAUDE.md` (Status: V2)

- [ ] **Step 1:** ARM Debug-пакет, установка на Lumia 930 обновлением (`AppDeployCmd /update … /targetdevice:de`), фон выключен.
- [ ] **Step 2: П1/П2:** звонок с другим телефоном с WhatsApp: голос в обе стороны в трубке; «Динамик» — есть ли кнопка (П2), переключает ли; на громкой связи — слышит ли собеседник себя (эхо, П1). Записать строки `CallAudio:` из отладки, если были.
- [ ] **Step 3: Review Focus:** входящий на странице настроек → экран поверх, после конца — обратно в настройки; двойное «Ответить» — одна команда; свернуть посреди разговора и вернуться → «Звонок завершён»; отказ в микрофоне (выключить доступ в настройках телефона) → звонок идёт, экран жив.
- [ ] **Step 4: П6:** разговор у уха 1 мин — нажимает ли щека кнопки; итог и решение (заглушка — нужна / нет) — в спек §6.
- [ ] **Step 5:** Commit `docs: calls V2 (voice) done, P1 P2 P6`.
