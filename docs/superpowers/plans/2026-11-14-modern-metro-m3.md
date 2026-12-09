# Современный Metro M3 — чат (Implementation Plan)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Страница чата по макету артефакта («Страница 2 · ChatPage», вид «metro + слои»): заголовок в одну строку со звонком и видео справа, пузыри «свои — акцент, чужие — хром», время раз на серию, день крупной светлой надписью, фото плиткой и мозаика альбома, цитата и служебные строки нового вида, поле ввода с одной кнопкой микрофона, панель «отправить, вложение, эмодзи, поиск», ответ свайпом с растущей строкой цитаты, движение отправки и входящего, кнопка «вниз», поиск по чату, «избранное»; протокол 21 (`StarMessage`) в ядре.

**Architecture:** Числа — из CSS макета (`.ch`, `.msgs`, `.bub*`, `.day`, `.sysl`, `.rq*`, `.cmp`, `.fld`, `.att`, `.hy …`) ×1.6, записываются в комментарии XAML. Логика без WinRT (начало дня, роли альбома, «показывать время», окно до цитаты, поиск по чату) — в `Sup/Data` и проверяется на хосте. Заголовок дня и время серии — части пузыря, а не отдельные строки списка: их меняет то же обновление, что сейчас меняет `Grouped`, без вставок в список. Переход к цитате и к найденному — одно чтение от сообщения до края окна, которое ложится в нынешний `MessageWindow::applyOlder`. Свайп и рост строки цитаты — рецепты проб D3/D4 (`Pages/DesignProbePage`), уже проверенные на телефоне.

**Tech Stack:** MSVC 2013 C++/CX + XAML (WinRT 8.1); ядро — llvm-mingw C++23, baileys-cpp (`Socket::star` уже есть); хост-тесты — googletest (`tests/build.cmd`).

**Spec:** [docs/superpowers/specs/2026-11-13-modern-metro-design.md](../specs/2026-11-13-modern-metro-design.md) — §3, §4 (уровень 1 у заголовка и строки ввода), §5, §6.3, §8 (D3, D4), §9.1–9.3 (что нужно для M3), §11 (M3). Макет: https://claude.ai/artifact/RfJ6yeupBKe5a4Zw8WeYFP, раздел `#chat`. План 3 из 8.

## Числа макета (CSS ×1.6)

| Что | CSS макета | XAML |
|---|---|---|
| Заголовок `.ch` | padding 3/12/6, gap 8; фото 22; имя 600 13px/1.2; состояние 9px `#5fd6c2`; кнопки 22 в круге 1.5, значок 11, gap 9 | поля 19.2 по бокам, 4.8 сверху, 9.6 снизу; фото 35.2; между фото и именем 12.8; имя Semibold 20.8; состояние 14.4 `WaAccentTextBrush`; круги 35.2, рамка 2.4, значок 17.6, между ними 14.4 |
| Слой заголовка (`.hy .ch`) | фон #000, тень 0 3px 5px | `WaLayer1Style`, фон `PhoneBackgroundBrush` |
| Список `.msgs` | поля 0/12/8, gap 3 | 19.2 по бокам, 12.8 снизу, 4.8 между пузырями серии |
| Пузырь `.bub` | max 75 %, padding 5/7, 11px; чужой #2a2a2a, свой акцент; хвост 6×6; `.g` + 6 снизу | до 75 %; поля 8 / 11.2; текст 17.6; чужой `WaIncomingBrush`, свой `PhoneAccentBrush`; хвост 9.6×9.6; между сериями +9.6 (итого 14.4) |
| Время `.bub time` | 8px, opacity .7, margin-left 8 | 12.8, 0.7, 12.8 от текста |
| День `.day` | 300 16px/1, строчные, mid, margin 6/0/4 | Segoe WP Light (`WaDisplayFontFamily`) 25.6, `WaSubtleBrush`, 9.6 сверху, 6.4 снизу |
| Фото `.bub.pic` | ширина 150, высота 92; подпись: градиент → rgba(0,0,0,.7), padding 14/6/4, 10px | ширина 240, высота — по форме снимка (92 → 147.2 у альбомной); затемнение → `#B3000000`, поля 22.4 / 9.6 / 6.4, 16 |
| Цитата в пузыре `.qt` | линия 2.5 белая, фон rgba(0,0,0,.22), margin −1/−3/4, padding 2/6, 9px/1.3, имя 600 | линия 4, фон `#38000000`, поля −1.6 / −4.8 / 6.4, внутри 3.2 / 9.6, 14.4, имя Semibold |
| Служебная строка `.sysl` | gap 5, 9px mid, margin 4/0; линии 22×1 rgba(255,255,255,.25) | 8 между частями, 14.4 `WaSubtleBrush`, 6.4 сверху и снизу; линии 35.2×1.6 `#40FFFFFF` (1 px = 1.6, как граница в `CallHistoryList.xaml`) |
| Строка цитаты над полем `.rq` | высота до 36, padding 6/0, margin 0/8, gap 6; линия 2.5 `#5fd6c2`, отступ 6, 9px/1.3, имя 600 акцентом; ✕ 24×24, 13px; 250 мс | до 57.6, 9.6 сверху и снизу, 12.8 по бокам, 9.6 между частями; линия 4 `WaAccentTextBrush`, 9.6, 14.4, имя Semibold акцентом; ✕ 38.4, 20.8; 250 мс |
| Строка ввода `.cmp` / `.fld` | padding 0/8/6 (+6 сверху в «слоях»), gap 6; поле rgba(255,255,255,.85), #555, padding 5/7, 11px; микрофон 24 в круге 1.5, значок 12 | 12.8 по бокам, 9.6 сверху и снизу, 9.6 между полем и микрофоном; поле `#D9FFFFFF`, текст `#FF555555`, поля 8 / 11.2, 17.6, без хвоста; микрофон 38.4, рамка 2.4, значок 19.2 |
| Слой строки ввода (`.hy .cmp`) | фон #1f1f1f, тень 0 −2px 5px | новый `WaLayer1UpStyle`, фон `WaChromeBrush` |
| Вложения `.att` | 3 колонки, gap 5, padding 0/12/8; плитка 1.25:1 на акценте, padding 4, 9px; «доска» 300 мс, −60°→0°, шаг 20 мс, ось сверху; в «слоях» тень у плиток | 8 между плитками, 19.2 по бокам, 12.8 снизу; плитка ширина/1.25, `PhoneAccentBrush`, текст 14.4 снизу слева с 6.4; та же доска; `WaLayer1Style` у плиток |
| Движение | `rise`: translateY(40px)→0, 350 мс; отправка 250 мс; свайп: порог 5, ответ 60, возврат 300 мс; кривая cubic-bezier(.1,.9,.2,1) | входящее поднимается на 64 за 350 мс; отправка 250 мс; свайп 5 / 60 / 90 (как в D3), 300 мс; `ExponentialEase` 6 `EaseOut` |

## Решения, которых нет в макете (предлагаю — нужен ответ автора)

1. **Где в CSS и в прозе расходятся, беру CSS.** Имя в заголовке — 20.8 (13px), а не «Semibold 18» прозы; входящее поднимается на 64 (40px), а не «на 40 единиц»; день — Light 25.6, а не `GroupHeaderTextBlockStyle` (SemiLight 23.73); у плиток вложений тень уровня 1 у каждой (CSS `.hy .att div`), а не уровень 2 у всей панели (спека §4). В той же задаче поправлю спеку.
2. **Цвет чужого пузыря** — новая кисть `WaIncomingBrush`: тёмная тема `#FF2A2A2A` (из макета; на ступень светлее хрома `#1F1F1F`), светлая `#FFE6E6E6` (на ступень светлее светлого хрома `#DDDDDD`); текст чужих — `PhoneForegroundBrush` темы, своих — белый на акценте. Сейчас весь текст пузырей белый.
3. **Заголовок дня и время серии — части пузыря**, не строки списка (спека §9.2 предлагала `MessageKind::Day`): первый пузырь местного дня показывает над собой надпись дня. Так не нужны вставки и сдвиг индексов в `MessageModel`, а пересчёт идёт там же, где сейчас `Grouped`. Спеку поправлю.
4. **Альбом**: мозаика 2×2 только для четырёх и больше снимков одного альбома (`messages.album`) подряд от одного отправителя; на четвёртой плитке «+N» (Light 38.4 белым на `#99000000`), если их больше; 2–3 снимка — отдельными плитками, как сейчас. Мозаика 240×240, между плитками 3.2. Так поступает и WhatsApp; раскладки для 2 и 3 не нужны.
5. **Место, контакт, документ**: место — плитка-фото (его картинка карты) с названием на затемнении, как фото; контакт и документ — полоса 240×64: слева квадрат 64 на акценте с белым значком, справа две строки 17.6 / 14.4. Ссылок не будет: превью ссылок Sup не хранит.
6. **Кнопка «вниз»**: круг 38.4 (как кнопки строки ввода), рамка 2.4, стрелка 19.2, на `WaChromeBrush` с `WaLayer1Style`; 12.8 от правого края, 9.6 над строкой ввода; число новых — Semibold 14.4 `WaAccentTextBrush` над кругом. Появляется, когда список дальше 1 экрана от низа.
7. **«Печатает…» внизу списка**: строка 14.4 `WaAccentTextBrush` с 19.2 слева, в `ListView.Header` (в перевёрнутом списке это низ); в заголовке состояние остаётся тоже.
8. **Поиск по чату**: кнопка панели заменяет заголовок полем той же высоты (стиль поля ввода, 17.6) со счётчиком «3/12» справа (14.4 `WaSubtleBrush`); панель приложения на это время — «старее» и «новее»; найденный пузырь подсвечивается на 1.5 с (как `Reveal`). Назад закрывает поиск. Подсветки слов внутри пузыря нет (`shortcut`, M7 вместе с поиском §6.9).
9. **Меню «···» панели**: сведения, медиа (сведения на вкладке медиа), без звука / со звуком (подменю из `ShowChatMenu` M2), выбрать сообщения, очистить чат. Неактивные «плитка чата» и «обои» 2.16 убираются; «видеозвонок» уходит в заголовок.
10. **Переход к цитате / найденному** — одно чтение всех сообщений от него до края окна, не больше 1500 (нынешний предел `kRevealPages` 30 × 50). Дальше — касание ничего не делает, как сейчас.

## Global Constraints

- MSVC 2013: без `noexcept`/`constexpr`/неявных move; function-local static не потокобезопасны. Любой API сверять с `Windows Phone Kits\8.1\References\CommonConfiguration\Neutral\Windows.winmd`.
- Поток UI не ждёт: ни SQL, ни `task::get()`; данные между потоками — по значению.
- Анимируются только `Opacity`, `RenderTransform`, `Projection`, `Clip`; кривая `ExponentialEase` 6; свои раскадровки — через `Controls/Motion`. Конечное значение — локальным до `Begin()`, в `Completed` только `Stop()` (§8.3); раскадровки различаются счётчиком запусков, не `ReferenceEquals` с `sender` (`Controls/MainPageTitlePanel.cpp`).
- Отклик на нажатие — только наклон. Значки в системных кнопках — `BitmapIcon`/`SymbolIcon`; у шаблона круглой кнопки корень без `Background`, у круга `Fill="Transparent"` (касание только по кругу).
- Тени — только у заголовка (`WaLayer1Style`), строки ввода (`WaLayer1UpStyle`), кнопки «вниз» и плиток вложений; у пузырей и меню — нет.
- Поля считаются вместе с системными: шаблон `ListViewItem`, `PhoneTouchTargetOverhang` у `Button`/`AppBarButton`, межстрочный запас шрифта — сверять с `Windows Phone Kits\8.1\Include\abi\Xaml\Design\generic.xaml`; итог должен совпасть с таблицей чисел, а не прибавиться к ней.
- Акцент заливкой — `PhoneAccentBrush` (Sup `#086458`); акцент текстом — `WaAccentTextBrush`; крупные строки — `WaDisplayFontFamily` (Segoe WP Light); аватары квадратные.
- Голосовые (запись и воспроизведение) не меняются: `AudioMessageView` (вид Voice) и микрофон `ChatInputPanel` — как есть, кроме размеров круга микрофона.
- Строки — ключи WhatsApp (`StarLower`, `UnstarLower`, `Search`, `Info`, `GroupInfo`, `Media`, `MuteTitle`, `Unmute`, `SelectMessages`, `ClearChatHistory`, `Today`, `Yesterday`, `Typing`); свои — `Sup…` во всех пяти `Sup/Strings/*/Resources.resw`.
- Протокол: `kProtocolVersion = 21`, комментарий дополняется «21: StarMessage». Схема `sup.db` не меняется (бит в `messages.flags`).
- Файлы ядра — в `SupCore/CMakeLists.txt` и `SupCore.vcxproj.filters`; приложения — в `Sup.vcxproj` и `.filters`; `Sup/Data` — ещё и в `app_data` (`tests/CMakeLists.txt`).
- Каждый новый заголовок открывается комментарием «почему так»; меняется поведение — меняется он и, при расхождении, спека. Код и комментарии по-английски, документы по-русски.
- Проверка задачи: `tests/build.cmd` + `ctest --test-dir tests/out` — PASS; `"C:/Program Files (x86)/MSBuild/12.0/Bin/MSBuild.exe" Sup.sln -p:Configuration=Debug -p:Platform=ARM` — 0 ошибок (LNK1201 на `Sup.pdb` — файл держит Visual Studio автора: сказать, не обходить). Коммит в `main` после каждой задачи.
- Незакоммиченные `Shared/sup_core.h`, `SupCore/api.cpp` и неотслеживаемые файлы — чужие: `git add` только своих файлов.

## Review Focus

- Пузырь, отпущенный в начале свайпа, пока список забрал прокрутку: возвращается на место (D3: возврат по `ManipulationCompleted`, `PointerCaptureLost` и `CoreWindow.PointerReleased`). Задача 9.
- Новое сообщение, пока список прокручен вверх: ничего не двигается, число на «вниз» растёт; касание «вниз» — к низу, число сбрасывается. Задача 10.
- Полночь при открытом чате и смена языка: надписи дня пересчитываются («сегодня» → «вчера») без запроса, как сейчас `Refresh`. Задача 4 (тест), задача 6.
- Альбом, разрезанный краем окна (старшие снимки ещё не загружены): мозаика из загруженных, растёт при подгрузке; меньше четырёх — отдельные плитки. Задача 4 (тест).
- Цитата на сообщение, которого нет в базе (`quotedId == 0`) или дальше 1500: касание ничего не делает и ничего не читает. Задача 3 (тест), задача 11.

---

### Task 1: Протокол 21 — `StarMessage`

**Files:**
- Modify: `Shared/wire/wire.h` (`StarMessage` в конец `Type` после `ChatAction`), `Shared/wire/protocol.h`, `Shared/wire/protocol.cpp`, `Sup/Services/ControlClient.h`, `.cpp`
- Test: `tests/tst_wire.cpp`

**Interfaces:**
- Produces:

```cpp
// A message starred or not, through app state as WhatsApp Web does it
// (protocol 21). Reply when the patch went out - Failed offline, and then
// nothing changes here; the message follows by Changed.
struct StarMessage {
    static const Type kType = Type::StarMessage;
    int64_t msgId = 0;  // messages.id
    bool on = true;
};
```

- `void ControlClient::StarMessage(int64_t msgId, bool on, std::function<void(const sup::wire::Reply &)> done);` — как `ChatAction`.

- [ ] **Step 1: Тест** `TEST(Wire, StarMessageRoundTrip)`: `msgId 42, on false` → `encode(7, m)` → `onlyFrame`: `type == Type::StarMessage`, `reqId == 7`; после `decode` поля равны; усечённое тело — `EXPECT_THROW(decode(...), Error)`.
- [ ] **Step 2:** `tests/build.cmd` — не собирается.
- [ ] **Step 3:** структура, `encode`/`decode` (`i64`, `u8`), `kProtocolVersion = 21`, `ControlClient::StarMessage`.
- [ ] **Step 4:** `ctest --test-dir tests/out -R Wire` — PASS.
- [ ] **Step 5: Commit** — `feat(wire): StarMessage (protocol 21)`.

### Task 2: Ядро — «избранное»

**Files:**
- Modify: `SupCore/store/records.h`, `.cpp` (`setStarred`), `SupCore/chat/messenger.h`, `.cpp` (`star`), `SupCore/host/corehost.cpp`, `SupCore/ingest/ingest.cpp` (`MessagesUpdate.starred`, `WebMessageInfo.starred` истории), `Sup/Data/rows.h` (`kStarred = 16`)
- Test: `tests/tst_records.cpp`, `tests/tst_corehost.cpp`, `tests/tst_ingest.cpp`

**Interfaces:**
- Consumes: `wire::StarMessage` (задача 1); `Socket::star(jid, {{waId, fromMe}}, on)` (`deps/baileys-cpp/src/socket/chats.h:77`); `MessagesUpdate` с `update.starred()` (`chat_utils.cpp:635`).
- Produces:
  - `enum MsgFlag { …, kStarred = 16 };` — в ядре там же, где `kGif` (ядро и `Sup/Data/rows.h` держат одни значения).
  - `void store::setStarred(Txn &t, int64_t msgId, bool on);` — бит в `flags`, `seq` сообщения и `touchChat`.
  - `void Messenger::star(int64_t msgId, bool on, std::function<void(const std::string &error)> done);`

- [ ] **Step 1: Тесты** `TEST(Records, setStarredFlipsOnlyItsBit)` (`flags = kEdited` → после `on` `kEdited|kStarred`, после `off` снова `kEdited`, `seq` вырос); `TEST(CoreHost, starOfflineFails)` (без сессии → `Failed`, `flags` не изменился; в `commandsAreRouted` — не `NotImplemented`); `TEST(Ingest, starFromAppState)` (`MessagesUpdate` с `starred = true` на известный ключ → бит стоит; на неизвестный — ничего); `TEST(Ingest, starredInHistory)` (сообщение истории со `starred` → бит).
- [ ] **Step 2:** `tests/build.cmd` — FAIL.
- [ ] **Step 3:** `star` на `lane_`: нет сессии → `done("offline")`; ключ (`chat`, `wa_id`, `from_me`) — как `targetOf` для удаления; `sock->star` бросил → `done(e.what())`; ушло → `writer_.post(setStarred)`, `done("")`. `CoreHost`: case по образцу `ChatAction`. `ingest`: `starred` в обработчике `MessagesUpdate` и при записи сообщений истории.
- [ ] **Step 4:** `ctest --test-dir tests/out` — PASS; `SupCore/build.cmd ARM Debug` — собран, `check_imports` проходит.
- [ ] **Step 5: Commit** — `feat(core): starred messages - StarMessage through app state, the star read from sync and app state`.

### Task 3: Чтение — поиск по чату, путь до сообщения, альбом

**Files:**
- Modify: `Sup/Data/queries.h`, `.cpp`, `Sup/Data/rows.h` (`MessageRow.album`), `Sup/Pages/SearchPage.xaml.cpp` (новый параметр)
- Test: `tests/tst_queries.cpp`

**Interfaces:**
- Produces:
  - `std::string MessageRow::album;` — `messages.album` («» нет).
  - `bool searchMessages(sqlite3 *db, const std::string &words, const std::string &jid, int limit, std::vector<FoundMessage> *out, std::string *error);` — `jid` «» — вся база (как сейчас).
  - `bool readMessagesDownTo(sqlite3 *db, const std::string &jid, int64_t targetId, int64_t beforeTs, int64_t beforeId, int maxCount, MessagesResult *out, bool *within, std::string *error);` — сообщения чата от `targetId` (включительно) до `(beforeTs, beforeId)` (исключая), старые первыми, со звонками промежутка, как `readMessages`; `*within = false` и пустой `out->rows`, если их больше `maxCount` или `targetId` не из этого чата; `reachedStart` — как у `readMessages`.

- [ ] **Step 1: Тесты** `TEST(Queries, searchWithinAChat)` (одно слово в двух чатах: с `jid` — только его, без — оба); `TEST(Queries, downToTheTarget)` (10 сообщений, окно с 8-го: до 3-го → 3..7, звонок между 4 и 5 — в выдаче, `within`); `TEST(Queries, downToTooFar)` (`maxCount 3` на 5 → `within == false`, строк нет); `TEST(Queries, downToOtherChat)` (id чужого чата → `within == false`); `TEST(Queries, albumIsRead)`.
- [ ] **Step 2:** FAIL; **Step 3:** запросы (общая часть с `readMessages` — тот же `SELECT` строк сообщения, не копия); `SearchPage` передаёт «».
- [ ] **Step 4:** `ctest -R Queries` — PASS; ARM Debug — 0 ошибок.
- [ ] **Step 5: Commit** — `feat(data): search within a chat, the messages down to one, the album read`.

### Task 4: Раскладка ленты — день, время серии, альбом, отступы

**Files:**
- Modify: `Sup/Data/bubblelayout.h`, `.cpp`, `Sup/Data/chattime.h`, `.cpp`
- Test: `tests/tst_chat.cpp`

**Interfaces:**
- Produces:
  - `std::vector<bool> dayStarts(const std::vector<MessageRow> &rows, int64_t utcOffsetMs);` — `true` у первой строки окна и у каждой, чей местный день отличается от предыдущей (звонки тоже строки).
  - `enum class DayTitleStyle { Today, Yesterday, Weekday, Date, DateYear }; DayTitleStyle dayTitleStyle(int64_t tsMs, int64_t nowMs, int64_t utcOffsetMs);` — день недели в пределах 6 дней, дата в этом году, дата с годом раньше.
  - `enum class AlbumRole { None, Head, Member };` `std::vector<AlbumRole> albumRoles(const std::vector<MessageRow> &rows, int minCount);` — подряд ≥ `minCount` строк с одним непустым `album`, одним `fromMe`/`senderJid`, тип Image/Video, не `kRevoked`: самая новая — `Head`, прочие — `Member`.
  - `bool showsTime(Grouped g);` — `Bottom` или `None`.
  - `BubbleLayout`: поля по таблице чисел — `marginTop` 0, `marginBottom` 4.8 внутри серии и 14.4 у последнего в серии; `contentTop` прежний смысл; хвост 9.6.

- [ ] **Step 1: Тесты** `TEST(DayStarts, FirstAndEachNewLocalDay)` (три сообщения 23:50, 00:10, 00:20 по местному смещению +3 ч → `true, true, false`); `TEST(DayStarts, CallsCount)`; `TEST(DayTitle, Styles)` (сегодня, вчера, 3 дня назад — Weekday, 20 дней — Date, 400 дней — DateYear); `TEST(Album, FourMakeAMosaic)` (4 снимка альбома → M M M H); `TEST(Album, ThreeStayApart)` (все `None` при `minCount 4`); `TEST(Album, BrokenByAnotherSender)`; `TEST(Album, RevokedLeavesIt)`; `TEST(ShowsTime, LastOfRun)`. `MarginsIncoming`/`MarginsOutgoing` — новые ожидаемые числа.
- [ ] **Step 2:** FAIL; **Step 3:** функции; `dayTitleStyle` рядом с `bubbleTimeStyle` в `chattime`.
- [ ] **Step 4:** `ctest -R "DayStarts|DayTitle|Album|ShowsTime|BubbleLayout"` — PASS.
- [ ] **Step 5: Commit** — `feat(data): the feed's layout - day starts, the run's time, albums, the new margins`.

### Task 5: Заголовок чата

**Files:**
- Modify: `Sup/Pages/ChatPage.xaml`, `.xaml.h`, `.xaml.cpp`, `Sup/Views/NameFlight.*` (`kTitleIn*` под новые числа), `Sup/Themes/Layers.xaml` (`WaLayer1UpStyle` — понадобится в задаче 8, добавляется здесь рядом с `WaLayer1Style`: `Margin="-4.583,-5.583,-4.583,-3.583"`), `Sup/Themes/WhatsApp.xaml` (стиль круглой кнопки `WaCircleButtonStyle`, если такого ещё нет — `grep`)

**Interfaces:**
- Produces: `WaCircleButtonStyle` (`Button`): круг 35.2 по умолчанию (размер — `Width`/`Height`), рамка 2.4 `PhoneForegroundBrush`, содержимое — `BitmapIcon`; наклон в `Pressed`; корень без `Background`, круг `Fill="Transparent"`. `WaLayer1UpStyle`.

- [ ] **Step 1:** `TopBanner` по таблице: `ContentControl` `WaLayer1Style` с фоном `PhoneBackgroundBrush` во всю ширину, внутри фото 35.2, имя `WaSemiboldTextFontFamily` 20.8, состояние 14.4 (`WaAccentTextBrush` всегда, не только при «печатает»), справа две `WaCircleButtonStyle`: звонок (`StartCall`, как нынешняя кнопка панели), видеозвонок (как нынешний пункт меню; при `!CallsAvailable()` обе неактивны, у группы обе скрыты — как сейчас). Касание фото и имени — сведения; касание кнопок до них не доходит. Подсказка «tap for info» 2.5 с убирается (`_tipTimer`, `_tipOver`) — комментарий шапки `ChatPage.xaml.h` переписать.
- [ ] **Step 2:** список сообщений уезжает под заголовок: заголовок и список в одной ячейке `Grid`, у списка верхний отступ — высота заголовка (по `SizeChanged`), заголовок поверх (`Canvas.ZIndex`). Полёт имени из строки (`NameFlight`) садится в новые размеры.
- [ ] **Step 3:** ARM Debug — 0 ошибок.
- [ ] **Step 4: Commit** — `feat(chat): a one-line title with call and video on the right, over the list as a layer`.

### Task 6: Пузыри — цвет, время серии, день, цитата, служебные строки, звезда

**Files:**
- Modify: `Sup/Themes/Messages.xaml`, `Sup/Themes/WhatsApp.xaml` (`WaIncomingBrush` в обеих темах), `Sup/Controls/MessageBubble.h`, `.cpp`, `Sup/Controls/MessageFooter.*`, `Sup/Controls/Messages/QuotedMessageView.*`, `TextMessageView.*`, `UnreadDividerView.*`, `Sup/ViewModels/MessageItem.h`, `.cpp`, `Sup/ViewModels/MessageModel.cpp`

**Interfaces:**
- Consumes: `dayStarts`, `dayTitleStyle`, `showsTime`, новые `BubbleLayout` (задача 4); `kStarred` (задача 2).
- Produces: `MessageItem::DayTitle` (`String^`, `nullptr` — не начало дня), `MessageItem::ShowsTime` (bool), `void MessageItem::SetPlace(Grouped g, bool dayStart)` вместо `SetGrouped` (одно `PropertyChanged("")` при изменении), `MessageItem::Starred`, `void MessageItem::ToggleTime()` — время показано по касанию у пузыря не в конце серии; сбрасывается при `SetPlace`.

- [ ] **Step 1: Модель.** `MessageModel` там, где сейчас пересчитывает `groupPositions`, считает и `dayStarts` и зовёт `SetPlace`. Полночь — `untilNextLocalDay` уже есть у списка чатов: тот же таймер зовёт `Refresh` у элементов (надписи «сегодня/вчера»), язык — как сейчас.
- [ ] **Step 2: Шаблон пузыря** (таблица чисел): `PART_Day` над пузырём (не внутри фона: свайп и меню его не берут); фон — `WaIncomingBrush` / `PhoneAccentBrush`; хвост 9.6 (у чужого сверху слева у первого в серии, у своего снизу справа у последнего; у группы — как сейчас, у фото автора); поля содержимого 8 / 11.2; время 12.8 при 0.7 в конце текста только при `ShowsTime`; текст чужих — `PhoneForegroundBrush`, своих — белый. Касание пузыря — `ToggleTime`. Звезда (`Starred`) — значок перед временем, `star.png` из 2.16, если он есть в `tools/wa-assets.txt`, иначе глиф `★` 12.8.
- [ ] **Step 3: Цитата** (`QuotedMessageView`) по строке `.qt`; **служебная строка** (звонок, `UnreadDividerView` для `Call` и `Divider`) — по `.sysl`: значок, текст, две линии 35.2×1.6 по бокам, по центру.
- [ ] **Step 4:** размер текста по умолчанию 17.6 (`Settings` «размер шрифта» — проверить, во что сейчас переводится «средний», и сменить на 17.6; остальные шаги — в той же пропорции).
- [ ] **Step 5:** ARM Debug — 0 ошибок; `ctest` — PASS.
- [ ] **Step 6: Commit** — `feat(chat): bubbles by side, the time once a run, the day over its first message, quotes and bands of the design`.

### Task 7: Плитки медиа и альбом

**Files:**
- Modify: `Sup/Controls/Messages/ImageMessageView.*`, `LocationMessageView.*`, `ContactMessageView.*`, `DocumentMessageView.*`, `Sup/Themes/Messages.xaml`, `Sup/ViewModels/MessageItem.*`, `Sup/ViewModels/MessageModel.*`, `Sup/Controls/MessageBubble.cpp`
- Create: `Sup/Controls/Messages/AlbumMessageView.h`, `.cpp` (+ `Sup.vcxproj`/`.filters`)

**Interfaces:**
- Consumes: `albumRoles` (задача 4), `MessageRow.album` (задача 3).
- Produces: `MessageItem::Album()` — для `Head`: элементы альбома (до 4 показываемых и общее число), старые первыми; `Member` — пузырь свёрнут (`Visibility::Collapsed` у корня, контейнер списка без высоты — проверить шаблон `ListViewItem` в `MessageListView.xaml`: `MinHeight` 0, без `Padding`).

- [ ] **Step 1:** фото и видео без полей, ширина 240, высота по форме снимка (прежний расчёт `ImageMessageView` с новой шириной), подпись и время на затемнении по таблице; место — так же, своей картинкой карты, с названием; контакт и документ — полоса 240×64 (решение 5).
- [ ] **Step 2:** мозаика (решение 4): `AlbumMessageView` — `Grid` 2×2 по 118.4 с 3.2 между, у каждого `Image` `DecodePixelWidth` в физических пикселях; «+N» на четвёртой. Касание плитки — `ChatMediaPage` на этом сообщении (как касание фото сейчас); удержание — меню у `Head` (действия над всем альбомом не делаются: меню одного, самого нового, `shortcut`).
- [ ] **Step 3:** `MessageModel` считает `albumRoles(rows, 4)` при тех же пересчётах, что задача 6.
- [ ] **Step 4:** ARM Debug — 0 ошибок.
- [ ] **Step 5: Commit** — `feat(chat): photos and videos as tiles with the caption on them, albums of four and more as a mosaic`.

### Task 8: Строка ввода, панель приложения, вложения

**Files:**
- Modify: `Sup/Views/ChatInputPanel.xaml`, `.xaml.cpp`, `Sup/Controls/WaInputBox.*` (без хвоста), `Sup/Pages/ChatPage.xaml.cpp` (`ShowBar`), `Sup/Views/AttachPanel.xaml`, `.xaml.cpp`

**Interfaces:**
- Consumes: `WaLayer1UpStyle`, `WaCircleButtonStyle` (задача 5), `ChatListPanel::ShowChatMenu`/его подменю «без звука» (M2).

- [ ] **Step 1: Строка ввода** по таблице: `ContentControl` `WaLayer1UpStyle` на `WaChromeBrush`; поле `#D9FFFFFF` без хвоста, текст `#FF555555` 17.6; справа микрофон в круге 38.4 (вся механика записи прежняя, двигается тот же элемент).
- [ ] **Step 2: Панель** (`ShowBar`, обычный режим): отправить (неактивна при пустом поле — как `UpdateSend`), вложение (↔ клавиатура), эмодзи (↔ клавиатура), поиск (задача 11); меню — решение 9. Режим выбора — как сейчас.
- [ ] **Step 3: Вложения** по `.att`: плитки ширина/1.25, на акценте с `WaLayer1Style`, текст снизу слева; раскрытие «доской» (300 мс, `PlaneProjection.RotationX` −60→0, ось сверху, шаг 20 мс по плитке) через `Controls/Motion`; закрытие без анимации.
- [ ] **Step 4:** ARM Debug — 0 ошибок.
- [ ] **Step 5: Commit** — `feat(chat): the input line as a layer with the microphone, send / attach / emoji / search, attach tiles opening as a board`.

### Task 9: Ответ свайпом и строка цитаты над полем

**Files:**
- Modify: `Sup/Views/MessageListView.xaml.h`, `.xaml.cpp`, `Sup/Views/ChatInputPanel.xaml`, `.xaml.h`, `.xaml.cpp`, `Sup/Pages/ChatPage.xaml.cpp`

**Interfaces:**
- Produces: `std::function<void(ViewModels::MessageItem^)> MessageListView::Swiped;` — пузырь отпущен дальше 60. `ChatInputPanel::SetReply` — с анимацией роста; `ChatInputPanel::ReplyShown` (`std::function<void(double dy)>`) — на сколько сдвинуть список вместе с кромкой.

- [ ] **Step 1: Свайп** — рецепт D3 из `DesignProbePage.xaml.cpp` (`OnD3Started/Delta/Completed/Lost`, `OnD3Up`, `ReturnD3`): `ManipulationMode="TranslateX,System"` на `PART_Bubble`; порог 5, предел 90, значок ответа проявляется на пути до 60; возврат 300 мс по `ManipulationCompleted`, `PointerCaptureLost` и `CoreWindow.PointerReleased`; переиспользованный контейнер сбрасывает сдвиг (`ContainerContentChanging`, как в пробе). В режиме выбора и у служебных строк свайпа нет. Свайп помогает только списку сообщений — общий помощник жестов спеки §9.3 не делается, пока нет второго пользователя.
- [ ] **Step 2: Строка цитаты** — рецепт D4 (`OnD4Quote`/`OnD4Cancel`): высота сразу, строка и список сдвинуты на её высоту и за 250 мс доезжают до 0, строка открывается `Clip`; ✕ и строка не берут фокус у поля (`IsTabStop=False`, клавиатура остаётся). Отмена и отправка — в обратную сторону. Числа — `.rq` из таблицы.
- [ ] **Step 3:** ARM Debug — 0 ошибок.
- [ ] **Step 4: Commit** — `feat(chat): reply by swiping a bubble right, the quote line growing over the input`.

### Task 10: Движение ленты, «вниз», «печатает…»

**Files:**
- Modify: `Sup/Views/MessageListView.xaml`, `.xaml.h`, `.xaml.cpp`, `Sup/ViewModels/MessageModel.h`, `.cpp`, `Sup/Pages/ChatPage.xaml`, `.xaml.cpp`

**Interfaces:**
- Produces: `std::function<void(int64_t id, bool fromMe)> MessageModel::Arrived;` — новое сообщение в конце окна из `applyChanged` (не при открытии и не при подгрузке старых). `MessageListView::NewBelow()` — число пришедших, пока список не у низа.

- [ ] **Step 1:** у низа: своё — контейнер на первом `ContainerContentChanging` с `TranslateY` от кромки поля до 0 за 250 мс; чужое — с 64 до 0 за 350 мс (в перевёрнутом списке знак сдвига обратный — проверить на `ScaleY=-1` контейнера). Не у низа — ничего не двигается, `NewBelow` растёт.
- [ ] **Step 2:** кнопка «вниз» (решение 6): видна дальше одного экрана от низа; касание — `ScrollToBottom`, число в 0.
- [ ] **Step 3:** «печатает…» (решение 7) в `ListView.Header` из того же `OnPresence`, что и заголовок; появляется и уходит переключением (без растворения, §5).
- [ ] **Step 4:** ARM Debug — 0 ошибок.
- [ ] **Step 5: Commit** — `feat(chat): sent and incoming messages move in, the "down" button with what came, "typing..." under the last message`.

### Task 11: Переход к цитате и поиск по чату

**Files:**
- Modify: `Sup/ViewModels/MessageModel.h`, `.cpp`, `Sup/Pages/ChatPage.xaml`, `.xaml.h`, `.xaml.cpp`, `Sup/Views/MessageListView.xaml.cpp`

**Interfaces:**
- Consumes: `readMessagesDownTo`, `searchMessages(…, jid, …)` (задача 3).
- Produces: `void MessageModel::RevealOlder(int64_t msgId, std::function<void(MessageItem^)> done);` — в окне — сразу; нет — одно чтение `readMessagesDownTo` (`maxCount 1500`) → `applyOlder` → `done(item)`; `within == false` — `done(nullptr)`. Заменяет постраничный `RevealWanted`/`kRevealPages` и в `ShowMessage`.

- [ ] **Step 1:** касание цитаты (`MessageBubble::QuoteTapped`) и `ShowMessage` — через `RevealOlder` + `MessageListView::Reveal`; `quotedId == 0` — ничего.
- [ ] **Step 2: Поиск** (решение 8): кнопка панели прячет заголовок и показывает строку поиска той же высоты; ввод с задержкой 300 мс → `searchMessages(words, jid, 200)` в `Reader`; «старее»/«новее» ходят по выдаче, каждое — `RevealOlder` + `Reveal`; счётчик «n/m»; Назад и смена чата закрывают поиск и возвращают панель.
- [ ] **Step 3:** строки `SupSearchOlder`, `SupSearchNewer`, `SupSearchNone` в пяти языках; ARM Debug — 0 ошибок; `ctest` — PASS.
- [ ] **Step 4: Commit** — `feat(chat): a quote's tap and the chat's search land on the message in one read`.

### Task 12: Меню сообщения, документы, передача на телефон

**Files:**
- Modify: `Sup/Pages/ChatPage.xaml.cpp` (`OnHeld`), спека `2026-11-13-modern-metro-design.md`, `docs/superpowers/specs/2026-10-21-suprt-design.md` (протокол 21), `CLAUDE.md` (строка о M3)

- [ ] **Step 1:** пункт меню «в избранное / из избранного» (`StarLower`/`UnstarLower`) включается: `StarMessage`, неактивен без связи (`conn != Open`), `Failed` — `MessageDialog` `SupChatActionFailed` (M2).
- [ ] **Step 2: Документы:** шапка спеки — M3 в коде; §6.3 и §9.2 — решения 1, 3, 4, 10 этого плана (CSS вместо прозы, день как часть пузыря, альбом от четырёх, предел 1500); §4 — тень у плиток вложений; §11 — протокол 21. CLAUDE.md — строка о M3.
- [ ] **Step 3:** `tests/build.cmd` + `ctest` — PASS; ARM Debug — 0 ошибок. **Commit** — `docs: modern Metro M3 - the chat, protocol 21`.
- [ ] **Step 4: Что смотреть на телефоне** (снимки, делить на 2.6): высота заголовка ≈ 57.6 и тень под ним над пузырями; поля списка 19.2 и 4.8 / 14.4 между пузырями; цвета пузырей в тёмной, чёрной и светлой темах; время только у последнего в серии и по касанию; надпись дня у первого сообщения дня, после полуночи; фото-плитки и мозаика альбома (нужен чат, где прислали 4+ снимка разом); цитата в пузыре и её касание к далёкому сообщению; строка звонка между линиями; поле, микрофон и тень над строкой ввода; кнопки панели и меню; доска вложений; свайп-ответ (пузырь всегда возвращается) и рост строки цитаты при открытой клавиатуре; отправка и входящее у низа; «вниз» с числом вдали от низа; «печатает…» внизу списка; поиск «старее/новее»; звезда — на Sup и потом на телефоне-хозяине (§9.5: доходит ли туда и обратно).
