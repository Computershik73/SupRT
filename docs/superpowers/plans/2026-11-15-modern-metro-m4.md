# Современный Metro M4 — сведения и просмотр медиа (Implementation Plan)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Сведения о человеке и группе (`ChatInfoPage`) и просмотр медиа (`ChatMediaPage`) по макету артефакта («Страницы 3–4 · ChatInfoPage, ChatMediaPage»): фото во всю ширину с именем Light поверх затемнения и параллаксом, ряд круглых действий, поля «подпись над значением», полоса из четырёх последних медиа, звонки строкой, раскрывающейся на месте, участники группы с «добавить участника» первой строкой, панель «изменить, поделиться, поиск»; просмотр во весь экран с хромом, уходящим через 3 с, ростом миниатюры при открытии и закрытием жестом вниз или щипком.

**Architecture:** Числа — из CSS макета (`.hero`, `.acts`, `.fv`, `.strip`, `.ab` и встроенные стили просмотра) ×1.6, записываются в комментарии XAML. Пивота нет (ответ автора, 2026-11-15: «макет как на артефакте»): страница — один `ListView` участников, в его `Header` герой, действия и поля; компактная полоса и полёт из заголовка чата остаются, «сворачивание» (`Fold`) уходит. Сетка всех медиа — новая страница `Pages/MediaListPage` (заголовок + нынешний `MediaTabView`), туда ведут «МЕДИА · N» и «медиа» меню чата. `ChatInfoTabHeader` растворяется в полях и действиях и удаляется. Просмотр сохраняет `FlipView` со своим `ScrollViewer` на странице; рост и возврат миниатюры — второй `Image` поверх фрейма с `CompositeTransform` (как полёт `ChatInfoPage::Morph`). Логики без WinRT нет, кроме текста «3 из 128» и порога закрытия — они в `Sup/Data/viewerclose` с хост-тестом.

**Tech Stack:** MSVC 2013 C++/CX + XAML (WinRT 8.1); хост-тесты — googletest (`tests/build.cmd`). Mute — `ChatAction` протокола 20, звонки — `CallService::Place`. Новое в ядре одно: протокол 22 `EditContact` — имя контакта WhatsApp через app state (`ChatsSocket::addOrEditContact` baileys-cpp уже есть), по образцу `StarMessage` (коммиты `289d351`, `1992521`).

**Spec:** [docs/superpowers/specs/2026-11-13-modern-metro-design.md](../specs/2026-11-13-modern-metro-design.md) — §3, §4, §5, §6.4, §6.5, §8 (параллакс, рост миниатюры — «нужна проба»), §11 (M4). Макет: https://claude.ai/artifact/RfJ6yeupBKe5a4Zw8WeYFP, раздел «сведения и просмотр медиа». План 4 из 8.

## Числа макета (CSS ×1.6; телефон макета 250 px = 400)

| Что | CSS макета | XAML |
|---|---|---|
| Герой `.hero` | высота 176 при ширине 250; затемнение с 40 % высоты до низа → rgba(0,0,0,.75) | высота = ширина × 0.704 (281.6 при 400); прямоугольник с `Offset` 0.4 → `#BF000000` внизу; верхнее затемнение 96 под строку состояния остаётся |
| Имя `.hero .big` | 300 25px/1, left 12, bottom 8 | `WaDisplayFontFamily` 40, поля 19.2 слева, 12.8 снизу; под ним состояние 10px → 16, opacity .8 |
| Параллакс | фото уезжает вдвое медленнее, слегка темнеет | `HeroPhotoMove.TranslateY = offset × 0.5`; `HeroDim.Opacity = min(1, offset / heroHeight) × 0.6`, чёрный |
| Действия `.acts` | padding 10/16/4, space-between; круг 28, рамка 1.5, значок 13; подпись 8px mid, gap 3 | поля 16 сверху, 25.6 по бокам, 6.4 снизу; 4 равные колонки; круг 44.8, рамка 2.4, значок 20.8; подпись 12.8 `WaSubtleBrush`, 4.8 под кругом |
| Поле `.fv` | padding 6/12/0; подпись 600 8px/1.4, ls .1em, mid; значение 300 15px/1.2 | 9.6 сверху, 19.2 по бокам; подпись Semibold 12.8, `CharacterSpacing="100"`, ПРОПИСНЫЕ, `WaSubtleBrush`; значение `WaDisplayFontFamily` 24 |
| Полоса `.strip` | 4 колонки, gap 4, padding 6/12/0, квадраты | 4 квадрата, 6.4 между, 9.6 сверху, 19.2 по бокам; сторона = (ширина − 38.4 − 19.2) / 4 |
| Панель `.ab` | изменить, поделиться, поиск, «···» | `CommandBar`: «изменить», «поделиться», «поиск»; вторичные — как сейчас у группы |
| Просмотр, верх | градиент rgba(0,0,0,.6)→0, padding 18/12/22; имя 600 12px; строка 9px opacity .8 | `#99000000`→0; поля 28.8 / 19.2 / 35.2; имя Semibold 19.2; «сегодня 20:31 · 3 из 128» 14.4, 0.8 |
| Просмотр, низ | градиент 0→rgba(0,0,0,.7), padding 26/12/12, 11px | 0→`#B3000000`; поля 41.6 / 19.2 / 19.2; подпись `WaTextFontFamily` 17.6 белым |
| Движение | рост 350 мс; хром уходит через 3 с | рост и возврат 350 мс `ExponentialEase` 6; хром 3 с, появление/уход 250 мс по `Opacity` |

## Решения, которых нет в макете (предлагаю — нужен ответ автора)

1. **Пивота нет** (ответ автора). Вкладка «медиа» становится страницей `Pages/MediaListPage`.
2. **Касание по полосе** (принято): квадрат открывает просмотр с этого снимка (растёт из квадрата), строка «МЕДИА · N» над полосой — `MediaListPage`.
3. **Действия группы**: «написать», «без звука» в первых двух колонках, две другие пусты (звонки в группу Sup не умеет). «Без звука» включённое — круг залит `PhoneForegroundBrush`, значок цветом фона (как «включённое залито белым» экрана звонка); касание при выключенном — меню сроков `ChatListPanel::ShowMuteMenu`, при включённом — `ChatAction::Mute` с 0. Без сети — как в чате, слова `SupChatActionFailed`.
4. **Поля человека**, по порядку: номер (подпись — `PhoneNumber`-тип из адресной книги, иначе «телефон»), «сведения» (about), «медиа · N» + полоса, «общие группы · N» (названия через запятую; касание — нынешний переход к общим группам), строки адресной книги (`BookFooter`) — тоже полями, «шифрование» (касание — нынешнее объяснение). Поля без значения не показываются. **Группы**: «сведения» (описание), «медиа · N» + полоса, «шифрование», затем «участники · N», первая строка «добавить участника» (круг «+» 44.8 и текст Light 24; только если мы админ), участники `UserItemControl`, в конце «создана …».
5. **Звонки с человеком** — одна строка «звонки · N» с последним звонком под ней; касание раскрывает на месте список (`ShowCallLog` нынешний), 350 мс как группа журнала звонков M2 (`CallLogModel::Toggle` — тот же рецепт высоты и сдвига).
6. **Панель приложения у человека**: «изменить» — имя контакта WhatsApp (ответ автора; диалог как у темы группы: «имя», «фамилия», `ContentDialog`; протокол 22 `EditContact`), «поделиться» (`CardSharing::ShareContact`), «поиск» (чат с открытым поиском). Адресную книгу телефона Sup не правит.
7. **Хром просмотра**: «···» в углу заменяется панелью приложения (`CommandBar` Minimal: сохранить, переслать, поделиться, удалить — `MediaActions`), она прячется вместе с хромом. Хром уходит через 3 с после открытия, после каждого касания и после пролистывания; во время видео и загрузки — не уходит.
8. **Закрытие жестом**: при зуме 100 % вертикальный сдвиг пальцем ведёт снимок (`TranslateY`, масштаб `1 − |dy| / высота × 0.5`, фон чернее→прозрачнее); отпустил дальше 18 % высоты или быстрее 0.8 px/мс — закрыть, иначе вернуть за 300 мс. Щипок: `MinZoomFactor` 0.7; окончание жеста с зумом < 0.9 — закрыть. Закрытие = возврат в исходный прямоугольник, если листали обратно к тому же снимку; иначе — уменьшение к центру с затуханием 250 мс.
9. **Рост миниатюры**: при открытии из пузыря, мозаики, ячейки вкладки «медиа», полосы и статуса источник передаёт свой прямоугольник в окне и картинку превью (`ChatMediaPage::Morph`); без него — нынешний вход страницы. Переход фрейма для этой страницы — `SuppressNavigationTransitionInfo`.
10. **Параллакс** — по пробе D1 (§8.1: `ViewChanging` чуть лучше `ViewChanged`): сдвиг из `ViewChanging` по `NextView->VerticalOffset`, как `DesignProbePage::MoveD1Photo`; флаг `kParallax` (0.5), 0 — без параллакса.
11. **Рост миниатюры** — рецепт D5 (`DesignProbePage::D5Board`: большой `Image` масштабом и сдвигом в квадрат миниатюры, `Motion::AddSlide`/`AddSlideAway`, тень `Opacity`); между страницами — под ним снимок прежней страницы (`App::Seamless`, как полёт `ChatInfoPage`).

## Global Constraints

- MSVC 2013: без `noexcept`/`constexpr`/неявных move; function-local static не потокобезопасны. Любой API сверять с `Windows Phone Kits\8.1\References\CommonConfiguration\Neutral\Windows.winmd`.
- Поток UI не ждёт: ни SQL, ни `task::get()`; данные между потоками — по значению.
- Анимируются только `Opacity`, `RenderTransform`, `Projection`, `Clip`; кривая `ExponentialEase` 6; свои раскадровки — через `Controls/Motion`. Конечное значение — локальным до `Begin()`, в `Completed` только `Stop()` (спека §8.3); раскадровки различаются счётчиком запусков.
- Отклик на нажатие — только наклон. Значки — `BitmapIcon` из `Sup/Assets/Wa` (`call-message.png`, `title-msg`, `call-video.png`, `inline-mute.png`, `search.png`) или `SymbolIcon`; у круглой кнопки корень без `Background`, у круга `Fill="Transparent"`. Круг — `WaCircleButtonStyle` (M3), размер задаётся `Width`/`Height`.
- Тени: у этих страниц нет (§4: тень только у своих прямоугольников уровня 1–2; герой и поля — уровень 0).
- Акцент заливкой — `PhoneAccentBrush`; акцент текстом — `WaAccentTextBrush`; крупные строки — `WaDisplayFontFamily`; аватары квадратные. Просмотр всегда тёмный (`RequestedTheme="Dark"`).
- Поля считаются вместе с системными (шаблон `ListViewItem`, `PhoneTouchTargetOverhang`, межстрочный запас) — сверять с `Windows Phone Kits\8.1\Include\abi\Xaml\Design\generic.xaml`; итог совпадает с таблицей чисел.
- Строки — ключи WhatsApp (`MuteTitle`, `Unmute`, `Media`, `GroupsInCommon`, `Encryption`, `GroupAddParticipantAppBarButton`, `Search`, `ShareContact`, `Edit`, `VideoCallAContact`, `CallAContact`); свои — `Sup…` во всех пяти `Sup/Strings/*/Resources.resw` (`SupInfoMessage` «написать», `SupInfoCall` «звонок», `SupInfoVideo` «видео», `SupInfoAbout` «сведения», `SupInfoCalls` «звонки», `SupViewerOf` «{0} из {1}»).
- Файлы приложения — в `Sup.vcxproj` и `.filters`; `Sup/Data` — ещё и в `app_data` (`tests/CMakeLists.txt`).
- Каждый новый заголовок открывается комментарием «почему так»; меняется поведение — меняется он (у `ChatInfoPage.xaml.h` и `ChatMediaPage.xaml.h` — переписать) и спека §6.4/§6.5. Код и комментарии по-английски, документы по-русски.
- Проверка задачи: `tests/build.cmd` + `ctest --test-dir tests/out` — PASS; `"C:/Program Files (x86)/MSBuild/12.0/Bin/MSBuild.exe" Sup.sln -p:Configuration=Debug -p:Platform=ARM` — 0 ошибок (LNK1201 на `Sup.pdb` — файл держит Visual Studio автора: сказать, не обходить). Коммит в `main` после каждой задачи.
- Незакоммиченные `Shared/sup_core.h`, `SupCore/api.cpp` и неотслеживаемые файлы — чужие: `git add` только своих файлов.

## Review Focus

- Длинное имя (40 Light шире страницы) — бегущая строка `StartMarquee` должна работать с новым кеглем; проверить, что `FitName` берёт высоту строки 40.
- Человек без фото — герой цвета `WaChromeBrush` той же высоты с именем; параллакс двигает пустоту без ошибок; полёт из заголовка чата всё равно попадает в новые точки (`MeasureFlight`).
- Чат без медиа — нет поля «медиа» и полосы; 1–3 медиа — полоса из стольких квадратов, слева.
- Просмотр, открытый из статуса или из `MediaTabView` после удаления исходного сообщения — возврат не ищет исчезнувший прямоугольник, а уходит к центру.
- Щипок/свайп вниз при зуме > 100 % двигает снимок, а не закрывает страницу.

---

### Task 1: «3 из 128» и порог закрытия на хосте

**Files:**
- Create: `Sup/Data/viewerclose.h`, `Sup/Data/viewerclose.cpp`
- Modify: `tests/CMakeLists.txt` (в `app_data`), `tests/tst_chat.cpp` (новые тесты), `Sup/Sup.vcxproj`, `Sup/Sup.vcxproj.filters`

**Interfaces:**
- Produces: `namespace sup { namespace data {`
  - `bool viewerShouldClose(double dy, double height, double velocity);` — true при `|dy| > 0.18 × height` или `|velocity| > 0.8` (px/мс) в сторону сдвига; `height <= 0` → false.
  - `double viewerDragScale(double dy, double height);` — `max(0.5, 1 − |dy| / height × 0.5)`.
  - `bool viewerPinchCloses(double zoom);` — `zoom < 0.9`.

- [ ] **Step 1: Тесты в `tests/tst_chat.cpp`**

```cpp
TEST(ViewerClose, Threshold) {
    EXPECT_FALSE(sup::data::viewerShouldClose(100, 800, 0.1));
    EXPECT_TRUE(sup::data::viewerShouldClose(150, 800, 0.1));
    EXPECT_TRUE(sup::data::viewerShouldClose(-150, 800, -0.1));
    EXPECT_TRUE(sup::data::viewerShouldClose(30, 800, 1.0));
    EXPECT_FALSE(sup::data::viewerShouldClose(30, 800, -1.0));   // a flick against the drag
    EXPECT_FALSE(sup::data::viewerShouldClose(500, 0, 0));
}
TEST(ViewerClose, Scale) {
    EXPECT_DOUBLE_EQ(1.0, sup::data::viewerDragScale(0, 800));
    EXPECT_DOUBLE_EQ(0.75, sup::data::viewerDragScale(-400, 800));
    EXPECT_DOUBLE_EQ(0.5, sup::data::viewerDragScale(4000, 800));
}
TEST(ViewerClose, Pinch) {
    EXPECT_TRUE(sup::data::viewerPinchCloses(0.85));
    EXPECT_FALSE(sup::data::viewerPinchCloses(1.0));
}
```

- [ ] **Step 2:** `tests/build.cmd` — FAIL (нет `viewerclose.h`).
- [ ] **Step 3:** Реализовать в `Sup/Data/viewerclose.cpp` (C++11, без WinRT), заголовок с комментарием «почему» (числа решения 8).
- [ ] **Step 4:** `tests/build.cmd` + `ctest --test-dir tests/out` — PASS.
- [ ] **Step 5:** Коммит `feat(data): the viewer's close by a drag or a pinch`.

### Task 2: Герой — высота макета, имя Light 40, параллакс

**Files:**
- Modify: `Sup/Pages/ChatInfoPage.xaml` (`Hero`, `HeroShade`, новое `HeroDim`, `HeroName` 40, `HeroSub` 16), `Sup/Pages/ChatInfoPage.xaml.cpp` (`OnScrollerSizeChanged` — высота героя, `OnScrolled` → `ViewChanging` — параллакс; `Fold` и `Scroller` уходят: прокручивает `ListView` `Members`, герой в его `Header`, `MeasureFlight`/`FitName` — новые размеры), `Sup/Pages/ChatInfoPage.xaml.h` (комментарий)

**Interfaces:**
- Consumes: нынешние `Scroller`, `HeroPhotoMove`, `Fold`, `ShowCompact`.
- Produces: `static const double kParallax = 0.5;` в `ChatInfoPage.xaml.cpp`; `Rectangle x:Name="HeroDim"` (чёрный, `Opacity` 0).

- [ ] **Step 1:** XAML по таблице («Герой», «Имя»); `Hero->Height = width × 0.704` в `OnScrollerSizeChanged`; фото декодируется по ширине страницы (`DecodePixelWidth`), как сейчас.
- [ ] **Step 2:** В `ViewChanging` внутреннего `ScrollViewer` списка (`NextView->VerticalOffset`): пока герой виден, `HeroPhotoMove->TranslateY = offset × kParallax`, `HeroDim->Opacity = min(1.0, offset / Hero->Height) × 0.6`; при сворачивании — оба на месте, как сейчас; полёт (`Pose`) их сбрасывает в 0.
- [ ] **Step 3:** `MeasureFlight` и `FitName` — с новыми кеглем и полями (19.2 / 12.8); бегущая строка — с новой шириной.
- [ ] **Step 4:** Сборка ARM Debug — 0 ошибок.
- [ ] **Step 5:** Коммит `feat(info): the hero as the mock-up's, the name in Light 40, the picture behind at half speed`.

### Task 3: Ряд действий и «без звука»

**Files:**
- Create: `Sup/Views/InfoActions.xaml`, `.xaml.h`, `.xaml.cpp` (ряд из 4 колонок; заголовок «почему»)
- Modify: `Sup/Pages/ChatInfoPage.xaml` (ряд под героем, в `ListView.Header`; `PersonPart` удаляется), `Sup/Pages/ChatInfoPage.xaml.cpp` (`OnMessageClick` остаётся; звонки), `Sup/Strings/*/Resources.resw` (`SupInfoMessage`, `SupInfoCall`, `SupInfoVideo`), `Sup/Sup.vcxproj`, `.filters`

**Interfaces:**
- Consumes: `CallService::Place(const std::string &jid, bool video)`, `Views::ChatListPanel::ShowMuteMenu(Platform::String^ jid, FrameworkElement^ at)`, `Client().ChatAction(jid, sup::wire::ChatAction::Mute, 0, ...)` (как `ChatPage.xaml.cpp:940`).
- Produces: `ref class InfoActions` с `void Show(bool group, bool muted)` и событиями-колбэками `std::function<void()> Message, Call, Video; std::function<void(FrameworkElement^)> Mute;` (поля `internal`).

- [ ] **Step 1:** XAML по таблице («Действия»), решения 3; значки — список Global Constraints.
- [ ] **Step 2:** `ChatInfoPage` подписывает колбэки: написать → `OnMessageClick`; звонок/видео → `CallService::Place(_jid, video)` (тот же путь, что кнопки заголовка чата, включая его проверку сети); без звука → решение 3. Состояние mute — из `InfoModel` строки чата, обновляется по его `Changed`.
- [ ] **Step 3:** Сборка ARM Debug — 0 ошибок.
- [ ] **Step 4:** Коммит `feat(info): message, call, video and mute as a row of circles under the picture`.

### Task 4: Поля «подпись над значением» и полоса медиа

**Files:**
- Create: `Sup/Themes/Fields.xaml` (стили `WaFieldLabelStyle`, `WaFieldValueStyle`; подключить в `App.xaml`), `Sup/Views/MediaStrip.xaml`, `.xaml.h`, `.xaml.cpp`
- Create: `Sup/Pages/MediaListPage.xaml`, `.xaml.h`, `.xaml.cpp` (`WaPageTitle` с именем чата + `v:MediaTabView`; `static void Show(Platform::String^ jid)`)
- Modify: `Sup/Pages/ChatInfoPage.xaml` (пивот и `MediaTab` убрать; `Details` → поля; `v:ChatInfoTabHeader` убрать), `Sup/Pages/ChatPage.xaml.cpp` («медиа» меню → `MediaListPage::Show`; `ChatInfoPage::OpenOnMedia` удалить), `Sup/Pages/ChatInfoPage.xaml.cpp` (`ShowTexts`), `Sup/Services/BookFooter.cpp` (строки — стилями полей), `Sup/Strings/*/Resources.resw` (`SupInfoAbout`)
- Delete: `Sup/Views/ChatInfoTabHeader.xaml`, `.xaml.h`, `.xaml.cpp` (+ проект, `.filters`) — его общие группы, шифрование и mute переезжают в поля и действия.

**Interfaces:**
- Consumes: `InfoModel` (строка контакта/группы, `about`, общие группы), `MediaModel::Open(jid, true)`, `Items()`, `RequestThumb(MediaItem^)`, `Subscribe`.
- Produces: `ref class MediaStrip` с `void Open(Platform::String^ jid)`, `void Close()`, `int Count()`, колбэк `std::function<void(MediaItem^, FrameworkElement^)> Opened` (квадрат для роста миниатюры, Task 8); `ChatInfoPage` открывает `MediaListPage::Show(jid)` по касанию строки «МЕДИА · N».

- [ ] **Step 1:** Стили по таблице («Поле»); поля по решению 4, пустые — `Collapsed`.
- [ ] **Step 2:** `MediaStrip`: 4 первых элемента `MediaModel` (новейшие), квадраты по таблице («Полоса»), превью через `RequestThumb`; 1–3 — слева.
- [ ] **Step 3:** Сборка ARM Debug — 0 ошибок.
- [ ] **Step 4:** Коммит `feat(info): fields as label over value, the last four media as a strip`.

### Task 4b: Протокол 22 `EditContact`

**Files:**
- Modify: `Shared/wire/wire.h`, `Shared/wire/protocol.h/.cpp` (`kProtocolVersion = 22`, «22: EditContact»), `Sup/Services/ControlClient.h/.cpp`, `SupCore/chat/messenger.h/.cpp`, `SupCore/host/corehost.cpp`, `tests/tst_wire.cpp`, `tests/tst_corehost.cpp`

**Interfaces:**
- Produces: `struct EditContact { std::string jid; std::string firstName; std::string fullName; };` (UTF-8); `ControlClient::EditContact(const std::string &jid, const std::string &firstName, const std::string &fullName, std::function<void(const wire::Reply &)> done)`; `Messenger::editContact(jid, firstName, fullName, GroupDone done)` — `Socket::addOrEditContact` с `ContactAction{fullName, firstName, saveOnPrimaryAddressbook = true}`, затем `ContactRec{jid, name = fullName}` в `store::Batch` (как `star`); оффлайн — `"not connected"`.

- [ ] **Step 1:** Тесты: `tst_wire` — круг кодирования `EditContact` (jid, имена с кириллицей); `tst_corehost` — `EditContact` маршрутизируется (`commandsAreRouted`) и `editContactOfflineFails` (Failed, «not connected»).
- [ ] **Step 2:** `tests/build.cmd` — FAIL (нет типа).
- [ ] **Step 3:** Реализовать по образцу `StarMessage`.
- [ ] **Step 4:** `tests/build.cmd` + `ctest --test-dir tests/out` — PASS; `SupCore/build.cmd ARM Debug` — собирается.
- [ ] **Step 5:** Коммиты `feat(wire): EditContact (protocol 22)`, `feat(core): a contact's name edited through app state`.

### Task 5: Звонки строкой, участники, панель

**Files:**
- Modify: `Sup/Pages/ChatInfoPage.xaml` (`CallLog` — свёрнутая строка + `CallLogRows`; `MembersHeader` → поле «участники · N»; первая строка «добавить участника»), `Sup/Pages/ChatInfoPage.xaml.cpp` (`ShowCallLog`, `ShowBar`), `Sup/Pages/ChatPage.xaml.h/.cpp` (`static void OpenOnSearch()` — как `ChatInfoPage::OpenOnMedia`), `Sup/Strings/*/Resources.resw` (`SupInfoCalls`)

**Interfaces:**
- Consumes: `Services::CardSharing::ShareContact(Platform::String^ jid)`; нынешний «добавить участника» из `ShowBar` (переносится в строку); рецепт раскрытия из `CallLogModel::Toggle` / `Views/CallHistoryList`.
- Produces: `ChatPage::OpenOnSearch()` — следующее открытие чата сразу с полем поиска.

- [ ] **Step 1:** Звонки — решение 5 (строка, раскрытие 350 мс).
- [ ] **Step 2:** Группа — решение 4 (участники, «добавить участника» первой у админа).
- [ ] **Step 3:** Панель — решение 6: человек «изменить» (диалог → `ControlClient::EditContact` Task 4b; ошибка — `SupChatActionFailed`), «поделиться», «поиск»; группа «изменить» (тема), «поиск», вторичные — выйти из группы. «Поиск» = `ChatPage::OpenOnSearch()` и навигация в чат (если чат — предыдущая страница, `GoBack`).
- [ ] **Step 4:** Сборка ARM Debug — 0 ошибок.
- [ ] **Step 5:** Коммит `feat(info): calls as a row unrolling in place, add a participant as the first row, share and search in the bar`.

### Task 6: Хром просмотра

**Files:**
- Modify: `Sup/Pages/ChatMediaPage.xaml` (`Overlay` по таблице; `CommandBar` вместо «···»), `Sup/Pages/ChatMediaPage.xaml.cpp` (`ShowChrome`, таймер 3 с — `DispatcherTimer`), `.xaml.h` (комментарий), `Sup/Strings/*/Resources.resw` (`SupViewerOf`)

**Interfaces:**
- Consumes: `Services/MediaActions` (нынешние пункты меню).
- Produces: `void ChatMediaPage::ShowChrome(bool shown)`; `void Linger()` — перезапуск таймера 3 с.

- [ ] **Step 1:** Верх: имя отправителя (группа — «имя в группе»), «сегодня 20:31 · 3 из 128» (`chattime` + `SupViewerOf`); низ: подпись. Решение 7 — панель и таймер.
- [ ] **Step 2:** Сборка ARM Debug — 0 ошибок.
- [ ] **Step 3:** Коммит `feat(viewer): the mock-up's chrome, the app bar, gone by itself after 3 s`.

### Task 7: Закрытие жестом вниз и щипком

**Files:**
- Modify: `Sup/Pages/ChatMediaPage.xaml.cpp/.h` (обработчики манипуляции на `MediaSlot::scroll` при `ZoomFactor == 1`, `MinZoomFactor` 0.7, `ViewChanged` с `!IsIntermediate`)

**Interfaces:**
- Consumes: Task 1 `viewerShouldClose`, `viewerDragScale`, `viewerPinchCloses`.
- Produces: `void ChatMediaPage::Leave()` — закрытие с возвратом (Task 8 подставит прямоугольник; до неё — уменьшение к центру с затуханием 250 мс, затем `GoBack`).

- [ ] **Step 1:** Перетаскивание по решению 8; `ManipulationMode` — `TranslateY | TranslateRailsY` только при зуме 1, чтобы `FlipView` листал вбок, а зум двигал снимок.
- [ ] **Step 2:** Щипок: в `ViewChanged` окончательный зум < 0.9 → `Leave()`, иначе `ChangeView(…, 1.0)`.
- [ ] **Step 3:** Сборка ARM Debug — 0 ошибок.
- [ ] **Step 4:** Коммит `feat(viewer): pulled down or pinched small, the picture goes back`.

### Task 8: Рост миниатюры и возврат в неё

**Files:**
- Modify: `Sup/Pages/ChatMediaPage.xaml` (`Image x:Name="Flier"` с `CompositeTransform` поверх `Flip`), `.xaml.cpp/.h`; вызовы `ChatMediaPage::Show` в `Sup/Controls/Messages/MessageMedia.cpp:179`, `Sup/Pages/ChatInfoPage.xaml.cpp:542`, `Sup/Views/StatusGrid.xaml.cpp:271`, `Sup/Views/MediaStrip.xaml.cpp` (Task 4), мозаика `Sup/Controls/Messages/AlbumMessageView.cpp`

**Interfaces:**
- Consumes: Task 7 `Leave()`.
- Produces: `static void ChatMediaPage::Morph(Windows::UI::Xaml::FrameworkElement^ from, Windows::UI::Xaml::Media::ImageSource^ preview);` — вызвать перед `Show`; прямоугольник `from` в окне берётся сразу (`TransformToVisual(nullptr)`), элемент не хранится.

- [ ] **Step 1:** Открытие: `Flier` с превью в прямоугольнике источника → в прямоугольник `Uniform` снимка на экране, 350 мс; `Flip` скрыт до конца; фон страницы из прозрачного в чёрный. Переход фрейма — решение 9.
- [ ] **Step 2:** `Leave()`: если показан снимок, с которого открыли, — обратный полёт в исходный прямоугольник; иначе — к центру с затуханием (Task 7).
- [ ] **Step 3:** Сборка ARM Debug — 0 ошибок.
- [ ] **Step 4:** Коммит `feat(viewer): the thumbnail grows to the screen and goes back to its place`.

### Task 9: Спека и CLAUDE.md

**Files:**
- Modify: `docs/superpowers/specs/2026-11-13-modern-metro-design.md` (шапка: «M4 в коде и ждёт телефона»; §6.4/§6.5 — принятые решения; §11), `CLAUDE.md` (абзац «Modern Metro»: M4)

- [ ] **Step 1:** Записать, что сделано и чем отличается от макета (решения 2, 3, 6, 8).
- [ ] **Step 2:** Коммит `docs: modern Metro M4 - info and the media viewer`.
