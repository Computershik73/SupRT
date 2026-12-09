# Современный Metro M2 — главная и журнал звонков (Implementation Plan)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Главная страница по спеке §6.1–6.2: вкладки «чаты, звонки, статусы, люди» со счётчиками в заголовках, плитки закреплённых чатов, меню строки с закреплением, архивом, «без звука», удалением и «на рабочий стол», страница архива, «печатает…» в списке, журнал звонков с раскрытием группы на месте; протокол 20 (`ChatAction`) в ядре.

**Architecture:** Одна новая команда протокола `ChatAction {jid, action, value}` (по образцу `GroupAction`) вместо шести из спеки §9.1: ядро шлёт патч app state (`Socket::chatModify` baileys-cpp — в нём уже есть mute, archive, markRead, pin, clear, delete; апстрим не трогаем) и, только если он ушёл, пишет то же в `sup.db`. Список чатов делится на три части одним слиянием (`Data/chatlistmerge` с `ChatPart`): основная, закреплённые (плитки в `ListView.Header`), архив (своя страница). Журнал звонков раскрывает группу вставкой строк в `CallLogModel::Items()`, соседей двигает системный переход списка. Заголовок пивота остаётся «SUP» со строкой подключения и синхронизации (решение автора 14.11.2026), счётчики уходят в заголовки вкладок.

**Tech Stack:** MSVC 2013 C++/CX + XAML (WinRT 8.1); ядро — llvm-mingw C++23, baileys-cpp; хост-тесты — googletest (`tests/build.cmd`).

**Spec:** [docs/superpowers/specs/2026-11-13-modern-metro-design.md](../specs/2026-11-13-modern-metro-design.md) — §3, §4 (уровень 1 у плиток), §5 (вход, перестановка, `SlideInAnimationGroup`), §6.1, §6.2, §6.9 (статусы — сетка), §9.1–9.3 (что нужно для M2), §11 (M2). План 2 из 8.

**Решения автора к плану (14.11.2026):**
- «Люди»: люди WhatsApp из `sup.db` по алфавиту, после них группой — люди адресной книги без WhatsApp.
- Заголовок «SUP» остаётся; рядом только кольцо и строка подключения/синхронизации (`Data/mainstatus`). Счётчики непрочитанных и пропущенных — в заголовках вкладок.
- Статусы — вкладка главной, сразу сеткой §6.9; `StatusPage` удаляется.

## Global Constraints

- MSVC 2013: без `noexcept`/`constexpr`/неявных move; function-local static не потокобезопасны. API сверять с `Windows Phone Kits\8.1\References\CommonConfiguration\Neutral\Windows.winmd` (`Pivot.SlideInAnimationGroup`, `SecondaryTile.RequestCreateAsync`, `SecondaryTile.Exists` в нём есть).
- Поток UI не ждёт: ни SQL, ни `task::get()`; данные между потоками — по значению.
- Анимируются только `Opacity`, `RenderTransform`, `Projection`, `Clip`; свои раскадровки — числами спеки §5 через `Controls/Motion`. Высота строк не анимируется (§6.2).
- Отклик на нажатие — только наклон (`PointerDown/UpThemeAnimation` в `Pressed` своих шаблонов). Тени — только у плиток закреплённых (`WaLayer1Style`), не у строк, меню и диалогов.
- Акцент — `#FF086458` Sup (`WaAccentBrush`/`PhoneAccentBrush` как в соседнем коде); аватары квадратные; кегль заголовков вкладок 30 (`Segoe WP SL`).
- Строки WhatsApp — его ключи (`Archive`, `Unarchive`, `MuteTitle`, `Unmute`, `Mute8`, `Mute168`, `Mute8670`, `PinTitle`, `UnpinTitle`, `PinErrorPlural`, `MarkAsRead`, `MarkAsUnread`, `DeleteChat`, `ClearChatHistory`, `ArchivedChats`, `Typing`, `UserIsTyping`, `ComposingAudio`, `UserIsRecording`, `CallsHeader`, `ChatsHeader`, `StatusV3Title`); свои — `Sup…` во всех пяти `Sup/Strings/*/Resources.resw`; через `Localizer`/`Loc.Key`.
- Протокол: `kProtocolVersion = 20`, комментарий рядом дополняется «20: ChatAction». Схема `sup.db` не меняется (2).
- Файлы ядра — в `SupCore/CMakeLists.txt` и `SupCore.vcxproj.filters`; файлы приложения — в `Sup.vcxproj` и `.filters`; файлы `Sup/Data` — ещё и в `app_data` (`tests/CMakeLists.txt`).
- Каждый новый заголовок открывается комментарием «почему так»; меняется поведение — меняется и он. Комментарии в коде по-английски, документы по-русски.
- Проверка задачи: хост-тесты `tests/build.cmd` + `ctest --test-dir tests/out` — PASS; ARM Debug `"C:/Program Files (x86)/MSBuild/12.0/Bin/MSBuild.exe" Sup.sln -p:Configuration=Debug -p:Platform=ARM` — 0 ошибок. Эмулятор пакет не ставит: агент собирает, коммитит в `main`, автор проверяет на телефоне.
- Незакоммиченные `Shared/sup_core.h` и `SupCore/api.cpp` (`sup_http_get`) — чужая работа: не трогать и не включать в коммиты (`git add` только своих файлов).

## Review Focus

- Действие над чатом без связи: ядро отвечает `Failed`, в базе ничего не меняется; пункты меню, которым нужна связь, неактивны, пока `conn != Open`. Задача 2 (тест), задача 7 (меню).
- Закрепить четвёртый чат: отказ с `PinErrorPlural` (3), без команды ядру. Задача 7.
- Архивировать закреплённый чат: он уходит из плиток в архив, из архива возвращается незакреплённым. Задача 2 (локальная запись снимает `pinned`), задача 3 (тест частей).
- «Печатает…», после которого не пришло ничего (собеседник пропал из сети): строка возвращается к превью через 25 с. Задача 4 (тест).
- Человек из книги с несколькими номерами, один из которых в WhatsApp: он только в группе WhatsApp, не в «без WhatsApp». Задача 8 (тест).

---

### Task 1: Протокол 20 — `ChatAction`

**Files:**
- Modify: `Shared/wire/wire.h` (`ChatAction` в конец `Type` после `ClearCalls`), `Shared/wire/protocol.h`, `Shared/wire/protocol.cpp`
- Modify: `Sup/Services/ControlClient.h`, `.cpp`
- Test: `tests/tst_wire.cpp`

**Interfaces:**
- Produces:

```cpp
// A chat's own state, changed through app state as WhatsApp Web does it
// (protocol 20). Reply when the patch went out - Failed offline, and then
// nothing changes here; the chat follows by Changed.
struct ChatAction {
    static const Type kType = Type::ChatAction;
    enum Action : uint8_t { Pin = 0, Unpin = 1, Archive = 2, Unarchive = 3, Mute = 4,
                            MarkUnread = 5, MarkRead = 6, Delete = 7, Clear = 8 };
    std::string jid;
    uint8_t action = Pin;
    int64_t value = 0;  // Mute: until, ms since the epoch; 0 unmutes, -1 always
};
```

- `void ControlClient::ChatAction(const std::string &jid, int action, int64_t value, std::function<void(const sup::wire::Reply &)> done);` — как `GroupAction`.

- [ ] **Step 1: Тест** `TEST(Wire, ChatActionRoundTrip)`: `jid "7900@s.whatsapp.net"`, `action Mute`, `value -1` → `encode(9, m)` → `onlyFrame`: `type == Type::ChatAction`, `reqId == 9`; после `decode` все три поля равны; второй случай `value 1700000000000`. Усечённое тело (`body.substr(0, body.size()-1)`) — `EXPECT_THROW(decode(...), Error)`.
- [ ] **Step 2:** `tests/build.cmd` — не собирается (нет `ChatAction`).
- [ ] **Step 3:** структура, `encode`/`decode` по образцу `GroupAction` (`str`, `u8`, `i64`), `kProtocolVersion = 20`; `ControlClient::ChatAction`.
- [ ] **Step 4:** `tests/build.cmd` и `ctest --test-dir tests/out -R Wire` — PASS.
- [ ] **Step 5: Commit** — `feat(wire): ChatAction (protocol 20) - pin, archive, mute, unread, delete, clear a chat`.

### Task 2: Ядро — `ChatAction` через app state

**Files:**
- Modify: `SupCore/store/records.h`, `.cpp` (`clearChat`), `SupCore/chat/messenger.h`, `.cpp` (`chatAction`), `SupCore/host/corehost.cpp` (case рядом с `GroupAction`)
- Test: `tests/tst_records.cpp`, `tests/tst_corehost.cpp`

**Interfaces:**
- Consumes: `wire::ChatAction` (задача 1); `wa::utils::ChatModification` (`deps/baileys-cpp/src/utils/chat_utils.h`), `Socket::chatModify(mod, jid)`.
- Produces:
  - `void store::clearChat(Txn &t, const std::string &jid);` — удаляет сообщения чата со всем, что к ним привязано (`media`, `reactions`, `receipts`, `message_raw`), строку чата оставляет (WhatsApp оставляет очищенный чат в списке), `touchChat`.
  - `void Messenger::chatAction(const std::string &jid, uint8_t action, int64_t value, std::function<void(const std::string &error)> done);`

- [ ] **Step 1: Тест** `TEST(Records, clearChatKeepsTheChat)`: два чата по два сообщения с реакцией и медиа; `clearChat(t, a)` → у `a` 0 сообщений, 0 строк `media`/`reactions` его сообщений, строка `chats` есть; у `b` всё на месте; `seq` чата `a` вырос.
- [ ] **Step 2: Тест** в `commandsAreRouted` — `ChatAction` даёт ответ, не `NotImplemented`; `TEST(CoreHost, chatActionOfflineFails)`: без сессии `ChatAction{Pin}` → `Reply.code == Failed`, `chats.pinned` в базе не изменился.
- [ ] **Step 3:** `tests/build.cmd` — FAIL.
- [ ] **Step 4: `chatAction`** на `lane_`. Нет `sock` или `!online_` → `done("offline")`. Иначе `ChatModification`: Pin/Unpin → `pin`; Archive/Unarchive → `archive`; Mute → `mute = value` (0 — снять; сверить в `chatModificationToAppPatch`, что −1 уходит как «навсегда»); MarkUnread/MarkRead → `markRead = false/true`; Delete → `deleteChat`; Clear → `clear`. Archive, MarkUnread, MarkRead, Delete, Clear требуют `lastMessages`: самое новое сообщение чата (ключ из `message_raw`, как `targetOf`; `messageTimestamp` в секундах) — помощник `lastOf(db::Db &, jid)` рядом с `targetOf`; чат без сообщений — пустой список. `chatModify` бросил → `done(e.what())`. Ушло → `writer_.post` локальной записи и `done("")`:

| action | запись |
|---|---|
| Pin / Unpin | `ChatRec.pinned = true / false` |
| Archive | `archived = true`, `pinned = false` (WhatsApp снимает закрепление с архивного) |
| Unarchive | `archived = false` |
| Mute | `mutedUntil = value` |
| MarkUnread | `unread = -1` |
| MarkRead | `store::clearUnread` |
| Delete | `Batch.deletedChats` |
| Clear | `store::clearChat` |

Проверить в `store::apply`, что `ChatRec` с одним `jid` и одним полем не перетирает `kind` и имя существующего чата; если перетирает — писать через свой `UPDATE` в `records.cpp`.
- [ ] **Step 5:** `CoreHost`: case `ChatAction` по образцу `GroupAction` (`answer` → `Reply.code = Failed`, `error`).
- [ ] **Step 6:** `tests/build.cmd`, `ctest --test-dir tests/out` — PASS; `SupCore/build.cmd ARM Debug` — собран, `check_imports` проходит.
- [ ] **Step 7: Commit** — `feat(core): ChatAction - a chat pinned, archived, muted, marked, deleted or cleared through app state`.

### Task 3: Список чатов из трёх частей

**Files:**
- Modify: `Sup/Data/chatlistmerge.h`, `.cpp`, `Sup/ViewModels/ChatListModel.h`, `.cpp`
- Test: `tests/tst_data.cpp` (группа `ChatListMerge`)

**Interfaces:**
- Produces:
  - `enum class ChatPart { Main, Pinned, Archived };`
  - `bool chatListed(const ChatRow &r, ChatPart part);` — Main: `!archived && !pinned && lastTs > 0`; Pinned: `!archived && pinned`; Archived: `archived && lastTs > 0`.
  - `std::vector<ChatRow> listedSorted(const std::vector<ChatRow> &rows, ChatPart part);`
  - `std::vector<ListOp> mergeChats(std::vector<ChatRow> *rows, const ChatsResult &r, ChatPart part);`
  - `ChatListModel::Items()` (основная), `Pinned()`, `Archived()` — по `IObservableVector<Object^>^` своих `ChatItem^`; `Find(jid)` ищет во всех трёх; `UnreadChats()` считает основную и закреплённые (архив молчит, как в WhatsApp).

- [ ] **Step 1: Тесты:** `PinnedStayOnTop` переписать в `PinnedGoToTheirPart` (закреплённый есть в Pinned, нет в Main); `TEST(ChatListMerge, ArchivingAPinnedChatMovesItToArchive)`: строка `pinned, archived` — только в Archived; та же строка потом `archived = false, pinned = false` — Remove из Archived, Insert в Main; `TEST(ChatListMerge, PartsTogetherHoldEveryListedChatOnce)` — на наборе из 6 строк (обычные, закреплённые, архивные, без `lastTs`) каждый id в ровно одной части, кроме архивной без `lastTs` (ни в одной). `OpsReplayToSameOrder` — для каждой части.
- [ ] **Step 2:** `tests/build.cmd` — FAIL.
- [ ] **Step 3:** `chatlistmerge`: часть — параметр, без значения по умолчанию (все вызовы видны компилятору); `chatBefore` прежний. `ChatListModel::Apply`: три `_rows`/вектора, одно слияние на часть, `newIncoming` по основной и закреплённым. `MetroMainView`, `InAppBanner`, `ChatPage` и прочие пользователи `Items()`/`Find` — пройти `grep -rn "Chats()\." Sup --include=*.cpp` и проверить, что им нужна именно основная часть.
- [ ] **Step 4:** `ctest --test-dir tests/out -R ChatListMerge` — PASS; ARM Debug — 0 ошибок.
- [ ] **Step 5: Commit** — `feat(chats): the list in three parts - main, pinned, archived - from one merge`.

### Task 4: «Печатает…» в списке

**Files:**
- Create: `Sup/Data/typing.h`, `.cpp`
- Modify: `Sup/ViewModels/ChatListModel.*` (подписка на `Presence`), `Sup/ViewModels/ChatItem.*` (свойство `Typing`), `tests/CMakeLists.txt` (`app_data`), `Sup.vcxproj`/`.filters`
- Test: `tests/tst_data.cpp`

**Interfaces:**
- Produces:

```cpp
// Who types in which chat, for the chat list (modern Metro §6.1): Presence
// comes for any chat (CoreHost broadcasts all), "paused"/"available" may
// never come - a peer gone from the network - so a state lapses by itself.
struct TypingState { std::string participant; bool recording; };
class TypingBook {
public:
    static const int64_t kLapseMs = 25000;
    // true when what stateOf(jid) gives changed.
    bool onPresence(const std::string &jid, const std::string &participant, const std::string &state, int64_t nowMs);
    // false: nobody types in jid (or it lapsed).
    bool stateOf(const std::string &jid, int64_t nowMs, TypingState *out) const;
    // The chats whose state lapsed by nowMs, forgotten.
    std::vector<std::string> expire(int64_t nowMs);
};
```

- `ChatItem::Typing` — `String^`, `nullptr` когда никто: «typing…» / «recording audio…» (`Typing`, `ComposingAudio`), в группе — `UserIsTyping`/`UserIsRecording` с `phoneTitle(participant)`, как `ChatPage::OnPresence`. Меняется через `ChatItem::SetTyping(String^)` с одним `PropertyChanged("")`.

- [ ] **Step 1: Тесты** `TEST(Typing, ComposingThenPaused)`, `TEST(Typing, RecordingIsNotTyping)` (`recording == true`), `TEST(Typing, LapsesAfter25s)` (`stateOf` на `now + 25000` — false, `expire` отдаёт jid один раз), `TEST(Typing, AvailableEndsIt)`, `TEST(Typing, GroupKeepsTheParticipant)`.
- [ ] **Step 2:** FAIL; **Step 3:** реализация; `ChatListModel` подписывается на `Presence` (`ControlClient::SubscribePresence`) в `Start`, меняет `Typing` у строки (любой части), а `DispatcherTimer` 5 с, идущий только пока книга не пуста, зовёт `expire`.
- [ ] **Step 4:** `ctest -R Typing` — PASS; ARM Debug — 0 ошибок.
- [ ] **Step 5: Commit** — `feat(chats): "typing..." in the chat list from every chat's Presence, lapsing after 25 s`.

### Task 5: Строка чата и плитки закреплённых

**Files:**
- Modify: `Sup/Themes/WhatsApp.xaml` (шаблон `ChatItemControl`), `Sup/Controls/ChatItemControl.h`, `.cpp`, `Sup/Views/ChatListPanel.xaml`, `.xaml.h`, `.xaml.cpp`

**Interfaces:**
- Consumes: `ChatListModel::Pinned()` (задача 3), `ChatItem::Typing` (задача 4), `WaLayer1Style` (`Themes/Layers.xaml`).

- [ ] **Step 1: Строка (§6.1).** Непрочитанное (`HasUnread`): имя — `ms-appx:///Assets/Fonts/SegoeWP.ttc#Segoe WP SB`, превью — акцентом; прочитанное — как сейчас (Light и `WaSubtleBrush`). Прежнее правило `ShouldHighlight` (автор, значки, счётчик акцентом) остаётся для счётчика и значков; комментарий шапки `ChatItemControl.h` переписать. `Typing` не пуст — в строке превью он акцентом вместо автора, значков и превью. `PART_Title` — `Pivot.SlideInAnimationGroup="GroupOne"`, строка превью (`Grid` второй строки) — `GroupTwo`.
- [ ] **Step 2: Плитки.** `ListView.Header` в `ChatListPanel`: `ItemsControl` над `Pinned()` с `ItemsWrapGrid` (`MaximumRowsOrColumns="3"`, `Orientation="Horizontal"`), отступы 19.2 по краям, 9.6 между плитками и под рядом; сторона плитки — `(ширина − 2·19.2 − 2·9.6) / 3`, ставится в `SizeChanged` в `ItemWidth`/`ItemHeight`. Плитка в `WaLayer1Style`: фон `WaChromeBrush`, фото `UniformToFill` во всю плитку (`DecodePixelWidth` — сторона в физических пикселях), снизу затемнение (`LinearGradientBrush` прозрачный → `#99000000` на нижней трети), имя белым `TextStyleMediumFontSize` в одну строку с обрезкой на 7.2 от левого и нижнего края; счётчик (`Unread > 0`) справа сверху — Semibold белым на квадрате акцента. Нажатие — наклон; касание открывает чат (`ChatPage::OpenFrom(jid, nullptr, …)`), удержание — нынешнее меню строки (`OnRowHolding`; задача 7 сводит оба в `ShowChatMenu`). Пустой `Pinned()` — `Header` свёрнут.
- [ ] **Step 3:** ARM Debug — 0 ошибок.
- [ ] **Step 4: Commit** — `feat(chats): unread rows by weight and accent, "typing..." in the row, pinned chats as tiles over the list`.

### Task 6: Журнал звонков — группа раскрывается на месте

**Files:**
- Modify: `Sup/Data/calllog.h`, `.cpp`, `Sup/ViewModels/CallLogModel.*`, `Sup/ViewModels/CallLogItem.h`, `Sup/Views/CallHistoryList.xaml`, `.xaml.h`, `.xaml.cpp`
- Test: `tests/tst_data.cpp`

**Interfaces:**
- Produces:
  - `enum class CallArrow { In, Out, Missed }; CallArrow callArrow(const CallRow &c);` (`Missed` — `result == Missed` у входящего; `fromMe` → `Out`).
  - `CallLogItem` получает `int64_t LatestId` (id самого нового звонка группы) и `size_t First, Count` (internal).
  - `CallDetailItem` (bindable, неизменяемый): `Arrow` (глиф), `Text` («incoming, video call, 3:12»: слово `callLogKindKey`, вид — ключи `SupCallVoice`/`SupCallVideo`, длительность `formatDuration` только у отвеченных), `Time` (`Format::CallTime`), `TextBrush` (акцент у пропущенного, иначе `WaSubtleBrush`).
  - `CallActionsItem` (bindable): `Jid`.
  - `void CallLogModel::Toggle(CallLogItem^ group);` — раскрытая группа одна; повторное касание сворачивает; `Fill` после изменения журнала раскрывает заново группу с тем же `LatestId`, если она осталась.

- [ ] **Step 1: Тест** `TEST(CallLog, Arrow)`: входящий отвеченный — In, входящий пропущенный — Missed, наш неотвеченный — Out.
- [ ] **Step 2:** FAIL; **Step 3:** `callArrow`; модель: раскрытие — `InsertAt` за строкой группы `Count` строк `CallDetailItem` и одной `CallActionsItem`; сворачивание — `RemoveAt` их же. Без `Reset`.
- [ ] **Step 4: Вид.** `ItemTemplateSelector` (свой класс в `CallHistoryList.xaml.h`, по типу элемента): группа — как сейчас; деталь и действия — на `WaChromeBrush` во всю ширину строки (без отступов 19.2 у фона, текст с 19.2): деталь — глиф стрелки (`↙` U+2199 входящий, `↗` U+2197 исходящий, акцентом у пропущенного), текст, справа время; действия — две системные кнопки в рамке рядом, «написать» (`SupCallWrite` → `ChatPage::OpenFrom`) и «видеозвонок» (`InitiateVideoCall` → `Calls().Place(jid, true)` при `CallsAvailable()`), 9.6 под ними. Касание группы — `Toggle` вместо открытия чата. У `ListView` — `ItemContainerTransitions`: `AddDeleteThemeTransition` и `RepositionThemeTransition` (§5 «перестановка»). Круглая кнопка «позвонить» остаётся.
- [ ] **Step 5:** строки `SupCallVoice`, `SupCallVideo`, `SupCallWrite` в пяти языках; ARM Debug — 0 ошибок; `ctest -R CallLog` — PASS.
- [ ] **Step 6: Commit** — `feat(calls): a group of calls opens in place - each call, "message" and "video call"`.

### Task 7: Меню строки и «на рабочий стол»

**Files:**
- Create: `Sup/Data/tileid.h`, `.cpp`
- Modify: `Sup/Views/ChatListPanel.xaml.cpp` (`OnRowHolding` → общая функция меню), `tests/CMakeLists.txt`, `Sup.vcxproj`/`.filters`
- Test: `tests/tst_data.cpp`

**Interfaces:**
- Consumes: `ControlClient::ChatAction` (задача 1), `ChatListModel::Pinned()`.
- Produces:
  - `std::string chatTileId(const std::string &jid);` — `SecondaryTile` принимает id до 64 знаков из букв, цифр, `.` и `_`, начинающийся с буквы или цифры: каждый прочий знак → `_`, обрезка до 63.
  - `void ChatListPanel::ShowChatMenu(ViewModels::ChatItem^ chat, FrameworkElement^ at);` (internal, static) — общее для строки, плитки и страницы архива.

- [ ] **Step 1: Тест** `TEST(TileId, SafeAndShort)`: `"7900@s.whatsapp.net"` → `"7900_s.whatsapp.net"`; `"120363-1@g.us"` → `"120363_1_g.us"`; 80 знаков → длина 63.
- [ ] **Step 2:** FAIL; **Step 3:** `chatTileId`.
- [ ] **Step 4: Меню** (порядок): «прочитано / не прочитано» (`MarkAsRead` → `MarkRead` и, если чат отмечен вручную (`Unread == 0 && HasUnread`), ещё `ChatAction MarkRead`; `MarkAsUnread` → `ChatAction MarkUnread`); «закрепить / открепить» (`PinTitle`/`UnpinTitle`; при трёх закреплённых — `MessageDialog` с `PinErrorPlural` для 3 (`Localizer::GetPlural`, `{0}` → 3) и без команды); «в архив / из архива» (`Archive`/`Unarchive`); «без звука / со звуком» (`MuteTitle` → второе `MenuFlyout` на том же месте: `Mute8` 8 ч, `Mute168` неделя, `Mute8670` год → `value = now + часы·3600000`; `Unmute` → 0); «удалить чат» (`DeleteChat`, `MessageDialog` `SupConfirmDeleteChat` «Удалить чат с «{0}»?» с кнопками `Delete`/`Cancel` → `ChatAction Delete`; плитку на рабочем столе, если есть, снять `RequestDeleteAsync`); сведения (как сейчас); «на рабочий стол / убрать с рабочего стола» (`SupPinToStart`/`SupUnpinFromStart`; `SecondaryTile(chatTileId(jid), Title, jid, лого, TileSize::Square150x150)`: лого — `AvatarUri`, если есть, иначе `ms-appx:///Assets/Square150x150Logo.png`; `Arguments = jid` — запуск с аргументом-чатом уже открывает чат, `App::Open`). Пункты с командой ядра неактивны, пока `CurrentState().conn != Open`. Ответ `Failed` — `MessageDialog` с `SupChatActionFailed`.
- [ ] **Step 5:** строки `SupConfirmDeleteChat`, `SupPinToStart`, `SupUnpinFromStart`, `SupChatActionFailed` в пяти языках; `ctest -R TileId` — PASS; ARM Debug — 0 ошибок.
- [ ] **Step 6: Commit** — `feat(chats): the row's menu - read, pin, archive, mute, delete, pin to Start`.

### Task 8: Вкладка «люди»

**Files:**
- Create: `Sup/Views/PeopleList.xaml`, `.xaml.h`, `.xaml.cpp` (из `FavoriteList`, который удаляется вместе с `AllContactsList`, если их больше никто не использует — `grep`)
- Modify: `Sup/ViewModels/PhoneContacts.*` (номера у `PhoneContactItem`), `Sup/ViewModels/ContactGroups.*` (заголовок группы), `Sup/Data/phonematch.h`, `.cpp`
- Test: `tests/tst_data.cpp`

**Interfaces:**
- Produces:
  - `bool onWhatsApp(const std::vector<std::string> &numbers, const std::string &myJid, const std::set<std::string> &knownJids);` — хоть один номер даёт `userJid(internationalDigits(n, myJid))` из `knownJids`.
  - `PhoneContactItem` — internal `std::vector<std::string> Numbers` (UTF-8, из `Contact::Phones`).
  - `ContactGroup::Title` — для букв равен `Key`; у группы книги — `SupPeopleNotOnWhatsApp`.

- [ ] **Step 1: Тест** `TEST(PhoneMatch, OnWhatsAppByAnyNumber)`: номера `{"8 900 111-22-33", "+7 900 555 00 00"}`, `myJid "79001234567@s.whatsapp.net"`, известен `"79005550000@s.whatsapp.net"` → true; известен только чужой → false; пустые номера → false.
- [ ] **Step 2:** FAIL; **Step 3:** `onWhatsApp`.
- [ ] **Step 4: Вид.** Буквенные группы людей WhatsApp (`ContactListModel`, правило «меньше 30 — плоский список» из `FavoriteList` остаётся), за ними одна группа книги: ключ `☎` (U+260E) на плитке списка-перехода, заголовок — `Title`; в ней люди книги, для которых `onWhatsApp` ложно, по имени. Книга читается при первом показе вкладки и после возобновления (`Data/reloadgate`, как `AllContactsList`); отказ в доступе — группа книги не показывается, строка ошибки `ErrorReadingContacts` под списком. Строка книги — имя и фото контакта, касание ничего не делает (приглашений нет — CLAUDE.md «Not yet»), наклона нет.
- [ ] **Step 5:** строка `SupPeopleNotOnWhatsApp` в пяти языках; `ctest -R PhoneMatch` — PASS; ARM Debug — 0 ошибок.
- [ ] **Step 6: Commit** — `feat(people): one tab - WhatsApp people by letter, then the address book's people without WhatsApp`.

### Task 9: Вкладка «статусы» сеткой

**Files:**
- Create: `Sup/Views/StatusGrid.xaml`, `.xaml.h`, `.xaml.cpp` (содержимое `StatusPage`)
- Delete: `Sup/Pages/StatusPage.*` (и из `Sup.vcxproj`/`.filters`)
- Modify: `Sup/Services/Settings.*` (`StatusesSeenMs`/`SetStatusesSeenMs` по образцу `CallsSeenMs`), `Sup/App.xaml.cpp` (продолжение выбора фото для статуса — туда, куда раньше шёл `StatusPage`)

**Interfaces:**
- Produces: `StatusGrid::PostText()`, `StatusGrid::PostPhoto()` (для панели вкладки, задача 10); `StatusGrid::MarkSeen()` — `StatusesSeenMs` = время самого нового показанного статуса.

- [ ] **Step 1:** сетка §6.9: `GridView` с `ItemsWrapGrid` 3 в ряд, 19.2 по краям, 4.8 между плитками, плитка квадратная (`SizeChanged`, как плитки закреплённых), без тени. Плитка: фото — `UniformToFill`; видео — кадр, если есть, иначе `WaChromeBrush` со значком воспроизведения; текст — на акценте, сам текст белым до 4 строк с обрезкой. Снизу затемнение с именем и временем (`Format::ChatTime`). Непросмотренный (новее `StatusesSeenMs`) — полоса акцента 2.4 по верху плитки. Свой статус первым. Касание: фото или видео есть — `ChatMediaPage` над `status@broadcast` на этом сообщении, как `StatusPage::OnPhotoClick`; не скачано — `DownloadMedia`, как сейчас; текст — ничего (просмотр с сегментами — M7). Данные, чтение по `Changed` чата статусов и выбор фото — как в `StatusPage`.
- [ ] **Step 2:** `grep -rn "StatusPage" Sup` — пусто, кроме истории в комментариях; продолжение выбора фото (`App.xaml.cpp`, `Services/PickerContinuation`) отправляет снимок в статус без страницы.
- [ ] **Step 3:** ARM Debug — 0 ошибок.
- [ ] **Step 4: Commit** — `feat(status): statuses as a tab of tiles, three a row; the status page goes`.

### Task 10: Каркас главной — вкладки, счётчики, заголовок, панели

**Files:**
- Create: `Sup/ViewModels/TabHeader.h`
- Modify: `Sup/Views/MetroMainView.xaml`, `.xaml.h`, `.xaml.cpp`, `Sup/Themes/WhatsApp.xaml` (`WaPivotHeaderTemplate`), `Sup/Controls/MainPageTitlePanel.h`, `.cpp` и его шаблон, `Sup/Pages/ArchivedChatsPage.xaml`, `.xaml.h`, `.xaml.cpp` (новая), `Sup.vcxproj`/`.filters`

**Interfaces:**
- Consumes: `PeopleList` (8), `StatusGrid` (9), `ChatListModel::Archived()` (3), `ChatListPanel::ShowChatMenu` (7).
- Produces: `TabHeader` — bindable, неизменяемый: `Title`, `Count` (`""` — нет); при смене счётчика `PivotItem::Header` получает новый объект.

- [ ] **Step 1: Вкладки** в порядке: чаты, звонки, статусы, люди. Заголовки: `TabHeader` → шаблон — `StackPanel` по горизонтали: `Title` `Segoe WP SL` 30, `Count` Semibold 16 акцентом, `Margin="2.4,3.2,0,0"`, `VerticalAlignment="Top"`, скрыт при пустом. Счётчики: чаты — `UnreadChats()`, звонки — `MissedUnseen()`; статусы, люди — без. Отметки «просмотрено» как сейчас (звонки при показе), статусы — `MarkSeen` при уходе с вкладки.
- [ ] **Step 2: Заголовок.** `MainPageTitlePanel` — только «SUP», кольцо и строка состояния: свойства `UnreadChats`, `MissedCalls` и их части шаблона удаляются, комментарий шапки переписывается («счётчики ушли в заголовки вкладок, спека M §6.1»). `SetupPage` им пользуется без счётчиков — проверить сборкой.
- [ ] **Step 3: Панели** (§6.1): чаты — поиск, новый чат, новая группа; меню — профиль, архив (`ArchivedChats` → `ArchivedChatsPage`), настройки, о программе (пункт «статусы» убирается, «рассылки» — тоже, они неактивны). Звонки — поиск (`SearchPage`), новый звонок; меню — удалить журнал, настройки, о программе. Статусы — мой статус (`StatusGrid::PostText`), фото (`PostPhoto`); меню — настройки, о программе. Люди — поиск; меню — настройки, о программе.
- [ ] **Step 4: Архив.** `ArchivedChatsPage`: `WaPageTitle` «SUP» / `ArchivedChats`, список `ChatItemControl` над `Archived()` (как `ChatListPanel`, без плиток), касание — чат, удержание — `ShowChatMenu`; пусто — `SupArchiveEmpty`. Вход слайдом (`SlideNavigationTransitionInfo`, §5).
- [ ] **Step 5:** `Intro`/`IntroFromSetup` и обратный полёт имени (`NameFlight`) работают с новыми вкладками — проверить чтением, что они ссылаются на `Chats`, а не на индексы удалённых вкладок; `HandleBack` списка-перехода — у `PeopleList`.
- [ ] **Step 6:** строка `SupArchiveEmpty` в пяти языках; ARM Debug — 0 ошибок; `ctest --test-dir tests/out` — PASS.
- [ ] **Step 7: Commit** — `feat(main): chats, calls, statuses, people - counters in the headers, SUP with the connection only, an app bar per tab, the archive page`.

### Task 11: Документы и передача на телефон

**Files:**
- Modify: спека `2026-11-13-modern-metro-design.md` (шапка — M2 в коде; §9.1 — одна команда `ChatAction` вместо шести; §6.1 — решения автора 14.11), `docs/superpowers/specs/2026-10-21-suprt-design.md` (протокол 20 в перечне кадров), `CLAUDE.md` (строка о M2 в разделе Modern Metro)

- [ ] **Step 1:** правки документов (по-русски); `tests/build.cmd` + `ctest --test-dir tests/out` — PASS; ARM Debug — 0 ошибок.
- [ ] **Step 2: Commit** — `docs: modern Metro M2 - the main page and the call log, protocol 20`.
- [ ] **Step 3:** список проверок для автора на телефоне: закрепить/открепить/в архив/из архива/без звука/не прочитано/удалить/очистить — на Sup и следом на телефоне-хозяине (доходит ли туда и обратно, §9.5); четвёртое закрепление — отказ; «печатает…» в строке чата, которого нет на экране (приходит ли `Presence` без подписки — если нет, ядру нужна подписка на видимые чаты, отдельной задачей); плитка на рабочем столе открывает чат; раскрытие группы звонков и сдвиг соседей; вкладка «люди» с книгой; сетка статусов и полоса непросмотренных; смена языка — заголовки со счётчиками; светлая тема — плитки и раскрытая группа.
