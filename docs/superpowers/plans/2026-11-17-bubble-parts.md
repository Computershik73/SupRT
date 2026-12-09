# Пузырь из отдельных частей — план

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** медиа, кнопка, цитата, аватар и сам пузырь сообщения — отдельные элементы со своим откликом; кнопка скачивания — круглая кнопка панели с отменой, отмена держится.

**Architecture:** ядро получает команду `CancelDownload` (протокол 23) и состояние `MediaState::Cancelled = 4`; какая кнопка видна, решает чистая функция в `Sup/Data` (хост-тесты); в XAML общая обёртка `PART_Tap` каждого вида распадается на вложенные `Button` — внешняя наклоняет пузырь, внутренние (медиа, кнопка, цитата) забирают нажатие себе; строка списка теряет общий наклон.

**Tech Stack:** C++/CX + XAML (MSVC 2013, `v120_wp81`), ядро C++23 (llvm-mingw), googletest (`tests/build.cmd`).

**Spec:** `docs/superpowers/specs/2026-11-17-bubble-parts-design.md`

## Global Constraints

- MSVC 2013: без `noexcept`, `constexpr`, неявных move; `Sup/Data` — C++11 без WinRT (`-Werror=c++14-extensions`).
- Анимации только `Opacity`, `RenderTransform`, `Projection`, `Clip`; наклон — `PointerDownThemeAnimation` / `PointerUpThemeAnimation`.
- Круглая кнопка — пропорции кнопки панели: кольцо 38.5, линия 2.5, значок растянут на кольцо, всё в `Viewbox` (CLAUDE.md, правило круглых кнопок).
- Перевёрнутый список: `Tapped`/`Holding` до строк не доходят — нажимаемая часть = `Button` (собрана из pointer-событий).
- Отклик медиа — затемнение 0.6 (как `WaBareButtonStyle`), не наклон.
- Протокол 23 (`kProtocolVersion` в `Shared/wire/protocol.h`), номер схемы БД не растёт (спека §5).
- Голосовые (`MsgType::Voice`) и стикеры не меняются.
- Комментарии в коде — английские, документы — русские; у каждого заголовка — комментарий «почему так».

## Review Focus

1. Отмена приходит, когда скачивание уже закончилось: файл должен остаться, состояние `Done` (тест в задаче 3).
2. Скачать снова после отмены: должно скачиваться, а не молча отменяться (тест в задаче 3).
3. Перезапуск ядра: `Loading` сбрасывается в `None` (как сейчас), а `Cancelled` остаётся (тест в задаче 3).
4. Свайп-ответ, начатый на фото, кнопке или тексте: ответ, и отпускание не нажатие (проверка на телефоне, задача 8).
5. Режим выбора: нажатие на любую часть отмечает сообщение и ничего не открывает (проверка на телефоне, задача 8).

---

### Task 1: Состояние «отменено» и выбор кнопки в `Sup/Data`

**Files:**
- Modify: `SupCore/common/db/types.h:28`, `Sup/Data/rows.h:34` — `MediaState::Cancelled = 4` в обоих.
- Create: `Sup/Data/mediabutton.h`, `Sup/Data/mediabutton.cpp` (в `tests/CMakeLists.txt` `app_data`, в `Sup.vcxproj` + `.filters`).
- Test: `tests/tst_chat.cpp`

**Interfaces:**
- Produces:
  - `enum class MediaButton { None, Download, Cancel, Retry, Play };`
  - `bool sup::data::mediaHere(const MessageRow &row);` — то же, что нынешний `Controls::MediaHere` (путь не пуст и `Done` или наше).
  - `MediaButton sup::data::mediaButton(const MessageRow &row, bool moving);` — `moving`: `Loading` или прогресс ≥ 0.
- Правила `mediaButton` (порядок важен): наше `Pending` → `None`; `moving` → `Cancel`; `mediaHere` → `Play` для `Video` и `Audio`, иначе `None`; `Failed` → `Retry`; иначе (`None`, `Cancelled`) → `Download`. `Voice` и `Sticker` → всегда `None` (их виды не трогаем).

- [ ] **Step 1: тесты** `TEST(Chat, mediaButtonStates)`: фото `None` → `Download`; фото `Cancelled` → `Download`; `Failed` → `Retry`; `moving=true` → `Cancel`; наше `Pending` с `moving=true` → `None`; скачанное видео → `Play`; скачанное фото → `None`; скачанный документ → `None`; скачанный аудиофайл → `Play`; голосовое `None` → `None`. `TEST(Chat, mediaHereMatchesControls)`: пустой путь → false; `Done` с путём → true; наше `None` с путём → true.
- [ ] **Step 2:** `tests/build.cmd` → не собирается (`mediaButton` нет).
- [ ] **Step 3:** реализовать; `Controls::MediaHere` (`Controls/Messages/MessageMedia.cpp:156`) вызывает `sup::data::mediaHere`.
- [ ] **Step 4:** `tests/build.cmd` и `ctest` в `tests/out` → всё зелёное.
- [ ] **Step 5:** commit `feat(data): the media button's state and a cancelled download`.

### Task 2: Команда `CancelDownload` (протокол 23)

**Files:**
- Modify: `Shared/wire/wire.h` (`Type::CancelDownload` в конце перечисления), `Shared/wire/protocol.h` (структура, `encode`/`decode`, `kProtocolVersion = 23` и комментарий «23: CancelDownload»), `Shared/wire/protocol.cpp`.
- Test: `tests/tst_wire.cpp`, `tests/tst_corehost.cpp`

**Interfaces:**
- Produces: `struct CancelDownload { static const Type kType = Type::CancelDownload; int64_t msgId = 0; };` — кодируется как `DownloadMedia` (`i64`).

- [ ] **Step 1: тесты** `TEST(Wire, CancelDownloadRoundTrip)` по образцу `StarMessageRoundTrip` (msgId 42 туда и обратно, тип `CancelDownload`). В тесте маршрутизации `tst_corehost.cpp` (рядом со `StarMessage`, ~строка 359) — `routed(wire::encode(++id, wire::CancelDownload()), "CancelDownload")`.
- [ ] **Step 2:** сборка тестов падает.
- [ ] **Step 3:** реализовать в wire; в `SupCore/host/corehost.cpp` рядом с `case wire::Type::DownloadMedia` — `CancelDownload` → `messenger_->cancelDownload(m.msgId)` и `reply(wire::Reply())` (метод — задача 3; до неё — заглушка в `Messenger`, вызов которой ничего не делает, чтобы задача собиралась).
- [ ] **Step 4:** `tests/build.cmd`, `ctest` зелёные.
- [ ] **Step 5:** commit `feat(wire): CancelDownload (protocol 23)`.

### Task 3: Отмена в ядре

**Files:**
- Modify: `SupCore/chat/messenger.h` (метод и набор), `SupCore/chat/messenger.cpp` (`downloadMedia` ~849), `SupCore/store/records.cpp` (если нужно: условная запись).
- Test: `tests/tst_ingest.cpp` (харнесс как у `failedPhotoNotRefetchedForPreview`: без сокета), `tests/tst_records.cpp` для сброса при старте.

**Interfaces:**
- Consumes: `CancelDownload` (задача 2), `db::MediaState::Cancelled` (задача 1).
- Produces: `void Messenger::cancelDownload(int64_t msgId);` — main thread, как `downloadMedia`.
- Поведение: `cancelDownload` кладёт id в `std::set<int64_t> cancelled_` (под `dlMtx_`) и пишет `Cancelled` **только если состояние сейчас `Loading`** (`UPDATE media SET state = 4 WHERE msg = ?1 AND state = 1` — новая функция `store::cancelMedia(Txn&, int64_t)` рядом с `setMediaState`). `downloadMedia` в начале (на main thread, до записи `Loading`) убирает id из `cancelled_`. Задача на media-lane: отменённый до начала — выходит, ничего не записывая; `opts.onReceived` бросает при отменённом id; `catch` при отменённом id пишет `Cancelled` вместо `Failed` и стирает `.part` (уже стирает). `thumbnail` не меняется: он сам качает только `None`.

- [ ] **Step 1: тесты** (`tst_ingest.cpp`):
  - `cancelledDownloadStaysCancelled`: занять media-lane задачей, ждущей `std::promise` (`media.post`), затем `downloadMedia(1)`, `cancelDownload(1)`, отпустить задачу → итоговое `state == 4` (не `Failed`, хотя сокета нет).
  - `cancelDoneKeepsFile`: `media` с `state = 2` и путём; `cancelDownload(1)` → `state == 2`, путь прежний.
  - `downloadAfterCancelRuns`: `state = 4`; `downloadMedia(1)` (сокета нет) → итог `Failed` (3), то есть скачивание попробовали, а не отменили.
  - `cancelledPhotoNotRefetchedForPreview`: как `failedPhotoNotRefetchedForPreview`, но `state = 4` → `thumbnail(1)` не даёт коммитов, состояние 4.
  - `tst_records.cpp`: сброс зависших загрузок при старте (функция в `records.cpp:478-486`) превращает 1 в 0 и не трогает 4.
- [ ] **Step 2:** тесты падают.
- [ ] **Step 3:** реализовать.
- [ ] **Step 4:** `tests/build.cmd`, `ctest` зелёные; `SupCore/build.cmd ARM Debug` собирается, `check_imports` проходит.
- [ ] **Step 5:** commit `feat(core): a download cancelled stays cancelled`.

### Task 4: Отмена в приложении

**Files:**
- Modify: `Sup/Services/ControlClient.h/.cpp` (рядом с `DownloadMedia`), `Sup/ViewModels/MessageModel.h/.cpp` (рядом с `Download`, ~281).

**Interfaces:**
- Produces: `void ControlClient::CancelDownload(int64_t msgId);` `void MessageModel::CancelDownload(MessageItem^ item);` — стирает id из `_downloadAsked`, `item->SetProgress(-1)`, шлёт команду. Новое состояние приходит обычным `Changed`.
- Также: прогресс участника альбома доходит до держателя — в `SubscribeProgress` (`MessageModel.cpp:61`) для `AlbumRole::Member` держатель получает `Raise(L"Progress")` тем же поиском, что `RaiseThumb` (`MessageModel.cpp:44-56`); обобщить в `MessageItem::RaiseMember(Platform::String^ property)`, `RaiseThumb` убрать.

- [ ] **Step 1:** реализовать (UI-код, хост-тестов нет); MSBuild ARM Debug собирается.
- [ ] **Step 2:** commit `feat(chat): cancel a download from the app`.

### Task 5: Стили — кнопка медиа, наклон пузыря, строка без наклона

**Files:**
- Modify: `Sup/Themes/WhatsApp.xaml` (рядом с `WaCircleButtonStyle`), `Sup/Themes/Messages.xaml` (рядом с `WaBareButtonStyle`), `Sup/Views/MessageListView.xaml:40-47`.

**Interfaces:**
- Produces:
  - `WaMediaButtonStyle` (Button): кольцо 38.5 / 2.5 и `ContentPresenter` в `Viewbox`, как `WaCircleButtonStyle`; кольцо и значок цветом `Foreground`; наклон; **нажато** — диск под кольцом цветом `Foreground`, значок цветом `Background` (каждое употребление задаёт оба: поверх медиа `White`/`Black`, в полосе — `SideText` и цвет пузыря). Как перекрасить значок в состоянии — выбор строителя (например `ObjectAnimationUsingKeyFrames` со значением `{Binding Background, RelativeSource={RelativeSource TemplatedParent}}`; если на 8.1 привязка в кадре не работает — второй слой).
  - `WaTiltButtonStyle` (Button, в `Messages.xaml`): как `WaBareButtonStyle`, но `Pressed` — `PointerDownThemeAnimation` на корне, `Normal` — `PointerUpThemeAnimation`; без затемнения.
  - Стиль контейнера строки: шаблон `ListViewItem` из SDK 8.1 `generic.xaml:3668-3933` целиком, без анимаций наклона `TiltContainer` (строки 3686, 3724 и пары в других состояниях); наклон флажка (`CheckboxTiltContainer`) оставить. Комментарий: зачем копия.

- [ ] **Step 1:** добавить; MSBuild ARM Debug собирается (XAML-компилятор).
- [ ] **Step 2:** commit `feat(chat): the media button's style, the bubble's tilt, a row that does not tilt`.

### Task 6: Пузырь и аватар

**Files:**
- Modify: `Sup/Themes/Messages.xaml:118-170` (шаблон `MessageBubble`), `Sup/Controls/MessageBubble.h/.cpp`.

**Interfaces:**
- Consumes: `WaTiltButtonStyle` (задача 5).
- Produces: в шаблоне содержимое `PART_Bubble` (фон, хвост, автор, контент, подвал) — внутри `Button x:Name="PART_BubbleTap"` с `WaTiltButtonStyle`; клик ничего не делает. `PART_AvatarBox` — внутри `Button x:Name="PART_AvatarTap"` с `WaTiltButtonStyle`; клик: `ChatInfoPage::ComingWith(nullptr); ChatInfoPage::Forget();` и навигация на `ChatInfoPage` с `Row().senderJid`. Обе кнопки — `SwipeWithBubble`. В режиме выбора (`BubblesSelecting()`) у `PART_BubbleTap` и `PART_AvatarTap` — `IsHitTestVisible = false`, чтобы нажатие отметило строку; это же для внутренних кнопок видов (задачи 7, 8) — одна функция `void SetPartsHitTest(bool on)` в `MessageBubble`, проходящая по видам.
- Цитата (`QuotedMessageView`, своя `PART_Tap` с `WaBareButtonStyle`) не меняется: внутри `PART_BubbleTap` она тускнеет сама и пузырь не наклоняет.
- Вложенные `Button`: внутренняя кнопка (фото, цитата) забирает нажатие, внешняя не переходит в `Pressed` — так пузырь не наклоняется при нажатии на фото. Если на телефоне внешняя всё же наклоняется, строитель гасит её по `PointerPressed` внутренней (`Handled`).

- [ ] **Step 1:** реализовать; MSBuild ARM Debug собирается.
- [ ] **Step 2:** commit `feat(chat): the bubble tilts by itself, the author's picture opens their info`.

### Task 7: Фото, видео, альбом

**Files:**
- Modify: `Sup/Themes/Messages.xaml` (`ImageMessageView` ~266-310, `AlbumMessageView` ~314-365), `Sup/Controls/Messages/ImageMessageView.h/.cpp`, `AlbumMessageView.h/.cpp`, `MessageMedia.h/.cpp`.

**Interfaces:**
- Consumes: `mediaButton`, `MediaButton` (1), `MessageModel::CancelDownload` (4), `WaMediaButtonStyle` (5), `RaiseMember` (4).
- Produces: `void Sup::Controls::ActMediaButton(MessageItem^ item, MediaButton which, FrameworkElement^ from);` в `MessageMedia` — `Download`/`Retry` → путь `OpenOrDownload` (с его проверкой связи), `Cancel` → `CancelDownload`, `Play` → просмотрщик (как `OpenOrDownload` для скачанного). Значки — `SymbolIcon`: `Download`, `Cancel`, `Refresh`, `Play`.
- `ImageMessageView`: `PART_Tap` убрать; `PART_Picture` — внутри своей `Button` (`WaBareButtonStyle`, клик — `OpenOrDownload` как сейчас); подпись — вне кнопок (её нажатие — пузырь); `PART_Button` — `Button` с `WaMediaButtonStyle`, `Foreground` белый, `Background` чёрный, размер около 76.8 (выбор строителя), видимость и значок — `mediaButton(row, MediaMoving(item))`; прогресс как сейчас, кнопка видна и поверх него (отмена).
- `AlbumMessageView`: на плитках 0-2 и на четвёртой без «+N» — своя кнопка (`WaMediaButtonStyle`, меньше, около 38.4) и своя полоса прогресса по `mediaButton` участника; на плитке с «+N» кнопки нет. Обновление по `Progress` держателя (задача 4).

- [ ] **Step 1:** реализовать; MSBuild ARM Debug собирается.
- [ ] **Step 2:** commit `feat(chat): a photo, its caption and its button apart; album tiles with their own button`.

### Task 8: Документ, аудиофайл, проверка на телефоне

**Files:**
- Modify: `Sup/Themes/Messages.xaml` (`DocumentMessageView` ~417-447, `AudioMessageView` ~367-410), `Sup/Controls/Messages/DocumentMessageView.cpp`, `AudioMessageView.cpp`; спека (`docs/superpowers/specs/2026-11-17-bubble-parts-design.md`, состояние) и `CLAUDE.md` (статус, протокол 23).

**Interfaces:**
- Consumes: всё выше.
- `DocumentMessageView`: полоса (столбцы 0-1, а при `MediaButton::None` — и 2) — `Button` с `WaBareButtonStyle`, клик — `OpenOrDownload`; кнопка в столбце 2 — `WaMediaButtonStyle`, `Foreground` = `SideText(item)`, `Background` = цвет пузыря, по `mediaButton`; `Grid.ColumnSpan` полосы меняет код при смене видимости кнопки.
- `AudioMessageView`: при `MsgType::Audio` кнопка — `WaMediaButtonStyle` по `mediaButton` (с отменой), при `Voice` — всё как сейчас.
- Контакт: у полосы нет действия и сейчас — отдельной частью не делается, нажатие на неё — пузырь (моё решение; спека §3 упоминает «как сейчас»). Место — уже своя кнопка-полоса, без изменений.

- [ ] **Step 1:** реализовать; MSBuild ARM Debug собирается; `tests/build.cmd`, `ctest` зелёные.
- [ ] **Step 2:** обновить спеку и `CLAUDE.md`; commit `feat(chat): a document's band and button apart, audio files with cancel`.
- [ ] **Step 3: проверка на телефоне (пользователь)** — список для него:
  - нажатие на фото с подписью гасит только фото; на подпись — наклон пузыря; на кнопку — наклон и белая заливка кнопки, фото не меняется;
  - скачивание: кнопка становится отменой, отмена возвращает «скачать»; после повторного входа в чат отменённое фото без превью не качается само;
  - документ: полоса открывает, кнопка качает и отменяет; после скачивания полоса занимает место кнопки;
  - аватар в группе: наклон только аватара, открываются сведения автора;
  - свайп вправо с фото, кнопки и текста — ответ, без открытия;
  - режим выбора: нажатие на фото, кнопку, текст, аватар только отмечает;
  - альбом: у плиток свои кнопки и прогресс; «+N» без кнопки.
