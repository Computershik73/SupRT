# Звонки WhatsApp в SupRT (голос и видео 1:1, передний план)

Статус: V1 (ядро) сделан — план `2026-11-08-voip-v1-core.md`; V2 (голос) сделан, пробы П1/П2/П6
ждут телефона; V3 (видео) написан — камера через свой `IMFMediaSink`, видео собеседника через
`MediaStreamSource`, ждёт проб П3/П4 на телефоне; V4 частично — вкладка «звонки» и счётчик
пропущенных (без журнала контакта, баннера, строки в чате и удаления журнала). Экран у уха
гаснет с первого гудка/звонка до конца, кроме громкой связи (пожелание пользователя, 2026-11-10). Опирается на [основной спек](2026-10-21-suprt-design.md)
(форма ядра, шов, правила) и [UI-спек](2026-10-23-wa-ui-winrt-design.md) (облик 2.16, 2.18 —
только то, чего в 2.16 нет). Протокол звонков — ветка `voip` baileys-cpp (`IarChep/BaileysCPP`,
`b1fa49f`, README «Calls (VoIP)»).

## 0. Зачем

В baileys-cpp появились звонки 1:1: сигнализация, ретранслятор, SRTP, аудиокодек MLow/Opus и
транспорт H.264 — всё внутри сокета. Наружу библиотека отдаёт только PCM (16 кГц моно, кадры по
60 мс) и H.264 Annex B; микрофон, динамик, камера и кодер/декодер видео — дело приложения. SupRT
должен звонить и принимать звонки как WhatsApp на телефоне, с экраном звонка WhatsApp, перенесённым
на WinRT.

## 1. Цели, не-цели, анти-цели

**Цели**
- Исходящий голосовой и видеозвонок контакту: из чата (панель приложения), из сведений о контакте,
  из журнала звонков.
- Входящий звонок, пока Sup на экране: на любой странице открывается полноэкранный экран звонка —
  «Ответить», «Ответить сообщением», «Отклонить»; рингтон и вибрация.
- Разговор: слышим друг друга; микрофон вкл/выкл; громкая связь / трубка; длительность; состояние
  собеседника (без звука, видео на паузе).
- Видео в обе стороны: видео собеседника во весь экран, своё превью в углу, смена камеры, перевод
  голосового звонка в видео и обратно, запрос собеседника на видео (принять / отклонить).
- Журнал звонков: вкладка «звонки» на главной (2.16), журнал в сведениях о контакте, пропущенные
  звонки строкой в чате и счётчиком в заголовке главной.
- Баннер «идёт звонок» на других страницах Sup (вернуться к звонку).
- Экран не гаснет, пока идёт звонок.

**Не-цели**
- Звонки, когда Sup свёрнут или закрыт, под экраном блокировки, системный экран входящего (§2).
- Звонки через supd: при включённом фоне звонков нет (§3.7).
- Групповые звонки, демонстрация экрана, реакции (их нет и в baileys).
- Окно оценки звонка 2.16 (`CallRatingPage`): оно шлёт отзыв на серверы WhatsApp.
- Bluetooth-гарнитура как отдельная кнопка (2.18 `BluetoothButton`): что сделает система — то и
  будет.

**Анти-цели** (провал, даже если «работает»)
- Звук заикается из-за работы с БД, разбора сообщений или UI: медиа не ходит через поток
  диспетчера ядра и через поток UI.
- Поток UI ждёт: WASAPI, камера, кодер — только на своих потоках (правило «UI thread never waits»).
- Звонок продолжает «висеть» у собеседника после того, как Sup ушёл с экрана: при уходе звонок
  завершается явно.
- Самодельный облик: экран звонка, журнал и баннер — WhatsApp'овские (2.16; видео — 2.18).

## 2. Платформа: что проверено

Проба 2026-11-08 (эмулятор WP8.1, временный код на кнопке самопроверки, удалён):

| Вызов | Результат |
|---|---|
| `RoGetActivationFactory("Windows.Phone.Networking.Voip.VoipCallCoordinator")`, `GetDefault` | `S_OK`: класс есть в ОС |
| `RequestNewOutgoingCall` | `0x80070005` E_ACCESSDENIED |
| `RequestNewIncomingCall` (все URI непустые) | `0x80070006` E_HANDLE, системного экрана нет |
| Поток-пульс под блокировкой / на «Пуске» | процесс заморожен (паузы 8–33 с) |
| Миграция `sup.db` v1 → v2 на Lumia 930 (2026-11-08, обновление поверх) | чаты на месте и открываются |
| П5, самопроверка ядра на Lumia 930 (2026-11-08): `codec` | MLow enc 5.2 / dec 0.3, Opus enc 1.6 / dec 0.2 мс на кадр 60 мс: MLow ~9 % одного ядра, кодек — `Auto` |

WhatsApp 2.16/2.18 — приложение Silverlight 8.1 с `ID_CAP_VOIP`, VoIP-агентами
(`VoIPForegroundLifetimeAgent`, `VoIPCallInProgressAgent`), процессом-сервером
`WhatsApp.ServerHost.exe` и `VoipCallCoordinator`: система держит его звонок под блокировкой и
показывает свой экран входящего. Его экран разговора и видео — свои (`CallScreenPage`, два
`MediaElement`); видео идёт через Silverlight-only `Microsoft.Phone.Media.MediaStreamer` и потоки
камеры `ms-media-stream-id:camera-*`. В метаданных WinRT 8.1 (`Windows.winmd`) пространства
`Windows.Phone.Networking.Voip` нет, UWP-шные `Windows.ApplicationModel.Calls` и
`ExtendedExecution` — только Windows 10.

Отсюда решение (пользователя): **звонки только на переднем плане**. Приложение держит экран
включённым (`Windows.System.Display.DisplayRequest`); нажатие питания, «Пуск», входящий GSM-звонок —
приостановка, и звонок завершается (§4.3). Путь «выдать пакету VoIP-право через CMD Injector»
отложен.

Что есть в WinRT 8.1 и на что опираемся: WASAPI (`ActivateAudioInterfaceAsync`,
`AudioCategory_Communications`), `Windows.Phone.Media.Devices.AudioRoutingManager`,
`Windows.Media.Capture.MediaCapture` (+ `StartRecordToCustomSinkAsync`, `CaptureElement`),
`Windows.Media.Core.MediaStreamSource` + `MediaElement.RealTimePlayback`,
`Windows.Phone.Devices.Notification.VibrationDevice`. Датчика приближения в WinRT 8.1 нет
(`ProximitySensor` — Windows 10); экран у уха гасит служба PowerNotif, как для системной звонилки
(`CommsAppsShared!CreateProximitySensorManager`, `Platform/Proximity`), и требует
SeShutdownPrivilege.

Права, которых нет в словаре манифеста 8.1, — в `Sup/WindowsPhoneReservedAppInfo.xml` (установщик
читает его при регистрации пакета): `ID_CAP_BUILTIN_SHUTDOWN` (даёт SeShutdownPrivilege),
`ID_CAP_AUDIO_INTERNAL`. (`ID_CAP_VOIP` был там же и убран 2026-11-12: на телефоне он ничего не
давал.) Оба выдаёт
только телефон с разблокированными правами (все права в классе third-party); на стоковом пакет не
ставится. Запасных путей в коде звонка нет (проверено на Lumia 930, 2026-11-10).

Неизвестное закрывается пробами в начале плана (§6): эхоподавление и категория Communications без
VoIP-права, переключение трубка/динамик, кодер H.264 камеры, декодер через `MediaStreamSource`,
нагрузка MLow на Lumia 520.

## 3. Форма

### 3.1 baileys-cpp

Подмодуль `deps/baileys-cpp` стоит на ветке `voip` (`b1fa49f`), пока она не влита в `master`
(после слияния — обратно на `master`; правило «изменения baileys — только upstream» в силе). Ветка
поднимает стандарт до C++23: ядро (`SupCore/CMakeLists.txt`) и хост-тесты (`tests/CMakeLists.txt`)
— тоже C++23. В сборке ядра появляются `baileys_sctp`, `baileys_mlow`; libopus уже собирается.
`check_imports.py` проходит для `SupCore.dll` ARM и x86 (UDP — тот же Winsock-бэкенд).

Сделано в V1 и потребовало двух правок upstream (`f2fd706`, `b1fa49f`): генератору таблиц MLow не
хватало `<bit>` под libc++, а кросс-сборка не могла запустить собранный под телефон генератор.
Теперь его хост-сборку даёт `deps/mlow-host` через `BAILEYS_MLOW_TABLES_GENERATOR` (как `protoc_host`).

### 3.2 Ядро: модуль звонков

Новый модуль `SupCore/call/` (имя — SupRT'шное: в Sup звонков нет; расхождение объясняется в
шапке). `CoreHost` создаёт его рядом с `Messenger`, когда сессия открыта, и включает
`cfg.calls.enabled = true` (только в процессе приложения, §3.7).

Что делает модуль:
- Подписывается на `CallUpdate`, `CallStateChanged`, `CallPeerMuted`, `CallVideoState`,
  `CallKeyframeRequest` (они приходят на рабочем потоке сокета) и переносит их в диспетчер.
- На каждое изменение шлёт фрейм `CallState` (§3.3) со снимком звонка.
- Выполняет команды звонка (§3.3) через методы сокета; `WaError` 404/409/412 → `Reply` с
  `ErrorCode::Failed` и текстом.
- На каждый живой звонок ставит свои `AudioSource` / `AudioSink` / `VideoSink`
  (`setCallAudio`, `setCallVideoSink`), которые ходят в медиа-канал (§3.4), а не в диспетчер.
- Второй входящий при живом звонке не звонит и не отклоняется: отклонение со связанного устройства
  сбрасывает звонок на всех устройствах аккаунта, включая телефон. Он только пишется в журнал,
  когда закончится. При выключенных звонках (supd) так ведут себя все звонки: ничего не
  публикуется, журнал пишется. Обрыв соединения без `terminate` завершает все звонки.
- `CallUpdate` с `offline = true` (сервер досылает звонки, пришедшие, пока Sup был закрыт) и
  групповые (`isGroup`) не звонят: только запись «пропущенный» в журнал. Так пропущенные за время
  отсутствия всё же видны.
- `offerCall` блокирует (USync, пре-ключи): команды звонка выполняются на `ops::Lane`, не на
  потоке диспетчера.
- Собеседник в журнале и `CallState` — PN-JID контакта: `callerPn`, иначе LID через `contacts.lid`
  (как сообщения).
- `Suspend` и `Logout` завершают все живые звонки (`terminateCall`) до остановки сессии.
- Пишет журнал звонков (§3.5) через `store::Writer` — ядро остаётся единственным писателем.

Отображение событий baileys на итог звонка в журнале — чистая функция (тестируется на хосте).

### 3.3 Протокол: фреймы звонков

Продолжают SupRT'шный диапазон (`Shared/wire/wire.h`, после `Notify`); `kProtocolVersion` и
`kSchemaVersion` поднимаются.

UI → ядро (ответ — `Reply` с тем же `reqId`):
- `StartCall { jid, video }` → `Reply` (ошибка или успех), затем `CallState` с id звонка. Звонок
  у Sup одновременно один, поэтому UI берёт id из первого `CallState` исходящего.
- `AcceptCall { callId }`, `RejectCall { callId }`, `EndCall { callId }`.
- `SetCallMuted { callId, muted }`.
- `SetCallVideo { callId, on }` (`startCallVideo` / `stopCallVideo`).
- `AnswerVideoUpgrade { callId, accept }` (`acceptCallVideo` / `rejectCallVideo`).
- `SetCallOrientation { callId, quarterTurns }`.

Ядро → UI (`reqId` 0):
- `CallState { callId, jid, incoming, video, phase, reason, muted, peerMuted, sendingVideo,
  peerVideo, upgradeRequested, peerOrientation, startedAt }` — полный снимок, UI не копит
  дельты. `phase` — `Calling/Ringing/Connecting/Active/Ended`; `reason` — строка baileys
  (`hangup`, `rejected`, `relay_timeout`, `server:<code>`, ...).

Кодирование — как у остальных фреймов (`Writer`/`Reader`, `encode`/`decode`, круговые тесты).

### 3.4 Медиа-канал через шов

PCM каждые 60 мс в обе стороны и H.264 до 30 кадров/с не идут фреймами управления: диспетчер ядра
занят БД, а приёмник фреймов в приложении — поток UI. C ABI получает второй, медиа-канал
(`SUP_CORE_ABI_VERSION` → 2; `sup_core_config` растёт полями с проверкой `size`, как задумано):

```c
/* kind: SUP_MEDIA_AUDIO (int16 PCM, 960 сэмплов, 16 кГц моно),
         SUP_MEDIA_VIDEO (Annex B access unit),
         SUP_MEDIA_KEYFRAME (ядро -> приложение: пришли IDR; data пусто) */
typedef void (SUP_CALL *sup_media_fn)(void *ctx, unsigned kind, const char *call_id,
                                      const unsigned char *data, unsigned len, unsigned arg);
/* в sup_core_config: sup_media_fn media; void *media_ctx; */
SUP_API int SUP_CALL sup_core_media_post(sup_core *core, unsigned kind, const char *call_id,
                                         const unsigned char *data, unsigned len, unsigned arg);
```

Контракт (дополняет шапку `sup_core.h`):
- `media` вызывается на медиа-потоке звонка (baileys), копирует данные и сразу возвращается;
  в `sup_core_*` из него не заходит. Входящее видео: `arg` = поворот (0..3) | флаг ключевого кадра.
- `sup_core_media_post` — с любого потока, никогда не блокирует: аудио кладётся в кольцо
  ограниченной длины (переполнение — выбрасываем старое), видео — в `sendCallVideo` (у baileys своя
  ограниченная очередь); `arg` для видео — длительность кадра, мкс.
- `AudioSource::read` ядра берёт кадр из кольца; кольцо пусто — отдаёт тишину (`true`), не ждёт.
- Неизвестный `call_id` — молча выбрасывается (звонок уже кончился).

Всё C: ни один C++-тип не пересекает DLL. `PipeCoreLink` медиа-канала не получает (§3.7).

### 3.5 Журнал звонков в sup.db

Таблица `calls` (миграция схемы SupRT v1 → v2 в `store/schema.cpp`; `Hello` несёт новую версию):
id звонка WhatsApp, контакт (`contacts.id`), чат (`chats.id`), исходящий ли, видео ли, время
начала, длительность (с), итог (отвеченный / пропущенный / отклонённый / отменённый / недоступен /
сбой), `seq` — чтобы приложение догоняло по `Changed`, как с сообщениями. Пропущенный входящий —
ещё и строка в чате (системная, тексты `MissedCallSystemMessage` / `MissedVideoCallSystemMessage`):
как именно (своя строка `messages` с типом-заглушкой или вставка из `calls` при чтении окна) —
строителю, главное — один источник правды. Счётчик «новых пропущенных» — по отметке «последний
просмотр журнала» в настройках приложения (как `Settings.LastSeenMissedCallTimeUtc` в 2.16).

Запросы чтения — в `Sup/Data` (C++11, без WinRT, хост-тесты против схемы ядра, как
`tst_queries`), группировка подряд идущих звонков одного контакта — по `CallCoalesceTable` 2.16.

### 3.6 Приложение

- `Services/CallService` — владелец звонка на потоке UI: держит последний `CallState`, шлёт
  команды через `ControlClient`, открывает `CallScreenPage` на входящем, включает/выключает
  `DisplayRequest`, рингтон и вибрацию, баннер, запускает/останавливает аудио и видео.
- `Services/CallAudio` — WASAPI: захват и воспроизведение на своих потоках (event-driven, общий
  режим), категория `AudioCategory_Communications`, пересэмплирование частоты устройства ↔ 16 кГц.
  Захваченные кадры → `sup_core_media_post`; принятые из `media` → кольцо воспроизведения.
- `Services/CallVideo` — камера: `MediaCapture` → H.264 Annex B → `sup_core_media_post`
  (способ — по пробе П3); превью — `CaptureElement`; передняя камера зеркалится. Видео собеседника —
  `MediaStreamSource` с H.264 (`VideoEncodingProperties::CreateH264`) в `MediaElement`
  (`RealTimePlayback`), поворот — трансформом, как `RemoteVideoRotation` в 2.18. Ориентация
  телефона → `SetCallOrientation`.
- `Sup/Data`: пересэмплер (`Data/resample`), тоны (гудки вызова и «занято» синтезом — в xap 2.16
  есть только `incoming.wav`, `end_call.wav`, `Ring0x.wma`), разбор Annex B (типы NAL, SPS/PPS перед
  IDR), запросы журнала. Всё — с хост-тестами.
- `InProcCoreLink` регистрирует `media`-обратный вызов и отдаёт его в `CallAudio`/`CallVideo` —
  не через `CoreLink::FrameSink` (тот — поток UI).
- Манифест: `DeviceCapability` `microphone` и `webcam`.

### 3.7 Фоновый режим (supd)

Пока звонки только в процессе приложения. При включённом фоне ядро живёт в supd без медиа-канала:
там `cfg.calls.enabled = false` (baileys ведёт себя как Baileys: только `CallUpdate`), кнопки звонка
в приложении скрыты, а журнал (пропущенные) пишется так же — модуль звонков работает и без
сигнализации. Это решение строителя спеки, не пользователя; звонки через supd — отдельный проект.

## 4. Жизнь звонка

### 4.1 Исходящий
Кнопка → `StartCall` → `CallScreenPage` в состоянии «Вызов…» (`CallScreenLabelDialing`), гудки
синтезом после `Ringing`; `Connecting` → «Соединение…»; `Active` → счётчик времени, гудки стоп,
`CallAudio` (и `CallVideo` для видеозвонка) уже работают с момента `Connecting`. `Ended` → текст
причины (`CallScreenLabelEnded/Rejected/Unavailable`...), `end_call.wav`, экран закрывается через
~2 с (как 2.16), журнал обновится по `Changed`.

### 4.2 Входящий
`CallState{incoming, Ringing}` → `CallService` открывает `CallScreenPage` поверх текущей страницы,
рингтон (`incoming.wav` в цикле) и вибрация. «Ответить» → `AcceptCall`; «Отклонить» → `RejectCall`;
«Ответить сообщением» → выбор из готовых текстов 2.18 (`CallScreenTextReplyPickerHeader`) →
`SendText` в чат + `RejectCall`. Входящий видеозвонок отвечается сразу с видео.

### 4.3 Уход с экрана
`Application::Suspending` → `CallService` шлёт `EndCall` перед `Suspend`; ядро на `Suspend` всё
равно завершает живые звонки (§3.2) — защита на случай, если команда не успела. `DisplayRequest`
держится от `Calling`/`Ringing` до `Ended`.

### 4.4 Видео
- Видеозвонок: камера и превью с `Connecting`; `SetCallVideo off` — своё видео на паузу.
- Голосовой → видео: кнопка `UpgradeButton` → `SetCallVideo on` → у собеседника запрос; пока он не
  принял — оверлей `UpgradeRequestOverlay` с отменой.
- Запрос собеседника (`upgradeRequested`) → кнопки `UpgradeConfirmButton`/`UpgradeDenyButton` →
  `AnswerVideoUpgrade`.
- `SUP_MEDIA_KEYFRAME` → кодер шлёт IDR (как — проба П3).
- Голосовые звонки по умолчанию в трубку, видео — на громкую связь (если П2 даст переключение).

## 5. Интерфейс

Правила UI-спеки в силе: числа WhatsApp ×0.8 один раз, PNG через MRT (`tools/wa-assets.txt` +
`tools/import-wa-assets.py`), строки — ключи WhatsApp (`CallScreen*`, `CallLog*`,
`MissedCall*`, `CallsHeader` уже есть в resx; ru/de/es/tr — из 2.18), `Sup*` — только своё.
Звуки `incoming.wav`, `end_call.wav` берутся из xap так же, как PNG (импорт-скрипт расширить или
второй список — строителю). Расхождения с 2.16/2.18 — в §11.1 UI-спека.

| Что | Источник облика | В SupRT |
|---|---|---|
| Экран звонка: имя, фото, состояние, длительность, кнопки разговора | 2.16 `pages/callscreenpage.xaml`, `CallScreenPage.cs`, `CallScreenViewModel` | `Pages/CallScreenPage` |
| Видео собеседника, превью, смена камеры, видео вкл/выкл, перевод в видео, запрос, «видео на паузе» | 2.18 те же файлы (`remoteVideoGrid`, `previewVideoGrid`, `SwitchCameraButton`, `UpgradeButton`/`DowngradeButton`, `CallUpgradeButtons`, `UpgradeRequestOverlay`, `videoPausedOverlay`) | там же |
| Входящий: «Ответить», «Ответить сообщением», «Игнорировать» | 2.18 `CallIncomingButtons` (в 2.16 входящий показывала система) | там же |
| Вкладка «звонки» на главной (Metro), вставлена второй | 2.16 `ContactsPage.UpdateForVoipCapability`, `CallHistoryList`, `CallLogItemControl` | `Views/CallHistoryList` в `MetroMainView` |
| Счётчик пропущенных в заголовке «WHATSAPP» | 2.16 `MainPageTitlePanel` | заголовок главной |
| Журнал звонков контакта | 2.16 `ContactCallLogView` в `ContactInfoTabView` | вкладка сведений о контакте (U4) |
| Кнопки звонка в чате | 2.16 `ChatPage.Call_Click` (панель приложения), видео — 2.18 `VideoCall_Click` | `ChatPage` |
| Баннер «идёт звонок» | 2.18 `InAppVoipBanner` / `InAppVoipBannerView` | `Views/InAppBanner` (уже есть для сообщений) |
| Пропущенный звонок в чате | `MissedCallSystemMessage` / `MissedVideoCallSystemMessage` | системная строка `MessageListView` |

Zune-вид главной вкладку звонков не получает (в нём её не было) — решение строителя спеки.
Назад с экрана идущего звонка — на предыдущую страницу, звонок продолжается, виден баннер (2.18).

## 6. Пробы в начале плана

Каждая — временный код (как S1–S4 на `ProbePage`), результат — в этот спек, §2.

| # | Что | Если нет |
|---|---|---|
| П1 | WASAPI захват+воспроизведение в WinRT-приложении, `IAudioClient2::SetClientProperties(Communications)`; есть ли эхоподавление (звонок с громкой связью) | — (итог: категория Communications принимается; без неё поток не открывается) |
| П2 | `AudioRoutingManager::SetAudioEndpoint(Earpiece/Speakerphone)` без VoIP-права | — (итог: с `ID_CAP_VOIP` работает; без него отказ, кнопка не переключает) |
| П3 | H.264 с камеры: `StartRecordToCustomSinkAsync` (H.264-профиль, без звука) в свой `IMFMediaSink`; формат сэмплов (Annex B?), SPS/PPS; как вызвать IDR по запросу | несжатые NV12 из своего приёмника + MFT-кодер H.264 (`CLSID_MSH264EncoderMFT`), если доступен; IDR — перезапуском записи с ограничением частоты. **Написано (V3):** приёмник принимает и Annex B, и AVCC, SPS/PPS из `MF_MT_MPEG_SEQUENCE_HEADER` ставятся перед IDR (`Data/annexb`); IDR по запросу — перезапуск записи не чаще раза в 2 с; в WinRT 8.1 нет `Windows.Phone.Media.Capture` (только в метаданных 8.0/Silverlight) |
| П4 | `MediaStreamSource` + H.264 Annex B из `call_bot`-записи (`annexBRecorder`) в `MediaElement`, задержка с `RealTimePlayback` | AVCC вместо Annex B; иначе — свой декодер MFT в `SwapChainPanel` |
| П5 | MLow: CPU на кадр 60 мс (строка `codec` самопроверки ядра). **Сделано:** 5.5 мс enc+dec — остаётся `Auto` | `AudioCodecPolicy::OpusOnly` |
| П6 | Нужна ли защита от щеки: держим ли экран и что нажимается у уха | — (итог: экран гасит PowerNotif через `Platform/Proximity`, нужен `ID_CAP_BUILTIN_SHUTDOWN`) |

## 7. Проверка

- Хост (`tests/build.cmd`): круговые тесты новых фреймов; отображение событий baileys → итог
  журнала; миграция схемы v1→v2 и запись `calls`; запросы журнала и группировка (`Sup/Data`);
  пересэмплер (частотная характеристика, длины кадров); тоны; разбор Annex B; кольцо аудио медиа-
  канала (пусто → тишина, переполнение → выбрасывает старое).
- Эмулятор (`tools/emu.py`): экран звонка во всех состояниях, вкладка «звонки», баннер, переходы;
  входящий от реального телефона; голос через микрофон хоста.
- Телефон (Lumia 930 и 520) с реальным WhatsApp на другом телефоне: голос в обе стороны, громкая
  связь/трубка, видео в обе стороны, перевод в видео с обеих сторон, отклонение, «ответить
  сообщением», пропущенный, уход с экрана во время звонка (собеседник видит завершение).

## 8. Оставлено строителю

- Точная раскладка фреймов, имена полей, номер протокола.
- Как пропущенный звонок попадает в окно сообщений (§3.5).
- Разрешение, частота кадров и битрейт видео (по умолчанию — 480×360 / 15 к/с для 520, выше на
  930), размер аудиокольца (~3 кадра), фильтр пересэмплера.
- Разбиение на этапы плана; предлагается: пробы → ядро и протокол → голос с экраном звонка →
  видео → журнал, вкладка, баннер.

## 9. Решения строителя спеки (не пользователя)

- Подмодуль на ветке `voip` до слияния в `master`.
- Медиа-канал через C ABI v2, а не фреймами управления.
- При включённом фоне звонков нет; supd пишет только журнал (§3.7).
- Окна оценки звонка и кнопки Bluetooth нет.
- Вкладка «звонки» только в Metro-виде.
- Второй входящий при живом звонке не звонит и пишется в журнал (не отклоняется: см. §3.2).
- Досланные (`offline`) и групповые звонки не звонят, только пишутся в журнал пропущенными.
- Один звонок одновременно; id исходящего приходит в `CallState`.
