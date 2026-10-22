# Этап 3б: главная Metro — точная копия WhatsApp 2.18

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:executing-plans. Steps use checkbox (`- [ ]`) syntax.

**Goal:** вид Metro главной — WhatsApp 2.18.370 для WP «точь-в-точь» (просьба пользователя после этапа 3):
та же раскладка в тех же единицах и с тем же масштабом, те же вкладки, панели приложения,
значки (PNG из оригинального XAP), круглые аватары (настоящие, через `FetchAvatar` ядра),
превью и переводы строк из спутниковых сборок WhatsApp.

**Источники:** декомпиляция `..\WhatsAppDecompilated\WhatsApp` (`ContactsPage.cs`, `ContactsPagePivotHeader.cs`,
`TabHeaderControl.cs`, `ChatItemControl.cs`, `ItemControlBase.cs`, `ChatItemViewModel.cs`, `AssetStore.cs`,
`ResolutionHelper.cs`, `ZoomBox.cs`, `CallHistoryList.cs`, `WaStatusList.cs`, `WaSelfStatusItemControl.cs`,
`StatusItemControl.cs`, `Localizable.cs`), `WhatsAppCommon` (`MessageExtensions.GetPreviewText`,
`DateTimeUtils.FormatDuration`), XAP `C:\Users\yarch\Downloads\WhatsApp_v2_18_370_0.xap` (`Images/`, спутники
`<язык>/WhatsAppCommon.resources.dll`, настоящий `themes/generic.xaml` внутри `WhatsApp.dll`).

## Что было не так (разбор после этапа 3)

- вкладки «чаты/контакты» вместо WhatsApp «Chats / Calls / Status»; у WhatsApp контакты — через «новый чат»;
- панель приложения не та (у WhatsApp на каждой вкладке своя: камера, поиск, новый чат, новая группа + меню);
- размеры — догадка ×0,8; у WhatsApp всё в единицах Silverlight (экран 480) и `ZoomBox` ×0,93/×0,78 по диагонали;
- значки нарисованы кодом и глифами; у WhatsApp — PNG, перекрашенные в `PhoneSubtleBrush`/акцент;
- аватар — зелёный квадрат; у WhatsApp — круг 68 с фото или `default-contact-icon.png` на `PhoneChromeBrush`;
- превью — первая строка, 120 кодовых точек; у WhatsApp — 128 знаков UTF-16, переводы строк → пробел,
  голосовое — только длительность рядом с микрофоном, опрос (нет в 2.18) — «неподдерживаемое»;
- строка состояния Metro писала «соединение…» — главная WhatsApp ничего не пишет.

## Global Constraints

Как в плане этапа 3 (MSVC 2013, UI-поток не ждёт, `Data/` без WinRT и с хост-тестами, `Loc.Key`, комментарий
«почему так» в каждом заголовке, коммит в `main` после задачи). Вид Zune остаётся видом WhatsAppUWP; общая с ним
строка чата переходит на единицы WhatsApp, поэтому и его списки — внутри того же масштабирующего контейнера.

### Task 1: Переводы WhatsApp из XAP
- [ ] `tools/import-resx.py` принимает и спутниковую `WhatsAppCommon.resources.dll` (разбор `.resources` v1/v2);
  тест в `tools/test_import_resx.py` на собранном в тесте `.resources` (RED → GREEN).
- [ ] Импорт в `ru-RU`, `de-DE`, `es-ES`, `tr-TR` (ключи `Sup*` сохраняются); ручные переводы ключей WhatsApp
  этапа 3 заменяются оригинальными. Коммит.

### Task 2: `Data/preview` по `GetPreviewText(oneLine)`, `Data/wazoom`
- [ ] Тесты (RED): 128 единиц UTF-16 без разрыва суррогатной пары, `\n`/`\r` → пробел; голосовое — `m:ss` /
  `h:mm:ss`, 0 → `0:00`; опрос → `UnsupportedMessage`; значок превью (`PreviewIcon`) по типу; цвет микрофона
  (прослушано → синий, чужое → зелёный, своё → приглушённый). `waZoomMultiplier` (диагональ² > 29,5 → 0,78,
  > 19,5 → 0,93, иначе 1; без DPI — по ширине в пикселях) и `waScale`.
- [ ] Реализация (GREEN), сборки, коммит.

### Task 3: Аватары
- [ ] `ChatRow.avatarPath`, `avatarKnown` (`contacts.avatar_id IS NOT NULL`), тест `Queries.Avatar` (RED → GREEN).
- [ ] `ControlClient::FetchAvatar`; `ChatListModel` просит аватар у чата без известного — раз за сессию (как
  `askAvatar` Sup); путь → `ms-appdata:///local/...`. Коммит.

### Task 4: Ассеты, тема WhatsApp, масштаб
- [ ] PNG из XAP в `Sup/Assets/Images/` (те же относительные пути), в `.vcxproj` как содержимое пакета.
- [ ] `Themes/WhatsApp.xaml`: размеры и кисти тёмной темы Silverlight (`PhoneFontSize*`, `PhoneSubtleBrush` #99FFFFFF,
  `PhoneInactiveBrush` #33FFFFFF, `PhoneChromeBrush` #FF1F1F1F, стили `PhoneTextLargeStyle`, `PhoneTextNormalStyle`).
- [ ] `Controls/WaZoomBox`: раскладывает содержимое в единицах WhatsApp (ширина 480 / множитель) и масштабирует
  до ширины окна. Коммит.

### Task 5: Строка чата WhatsApp
- [ ] `ChatItemControl` в единицах WhatsApp: круг 68, фото/картинка по умолчанию, значки `BitmapIcon`
  (перекраска альфы, как `CreateColorIcon`), синие галочки и микрофоны — как есть; подсветка — непрочитанный чат
  (не важно, без звука ли). Коммит.

### Task 6: Вид Metro
- [ ] `MetroMainView` внутри `WaZoomBox`: `TabHeader` (32 Light, 24 по краям, черта 3, бейдж 24, неактивный
  `PhoneInactiveBrush`), `Pivot` без заголовков, `PivotItem.Margin = 0`, неактивные вкладки свёрнуты.
- [ ] Вкладки: чаты (список WhatsApp: сдвиг 24, поля `0,24,24,0`, подвал `24,24,24,88`, подсказка
  `StartNewChatHelpText` с «➕» при пустом списке), звонки (пусто, как у WhatsApp без звонков), статус (строка
  «Мой статус» / `StatusSubtitleTooltip`, `status.png` на круге, «⋯»).
- [ ] Панели приложения по вкладкам с PNG WhatsApp и строчными подписями (кроме немецкого); работающие пункты —
  «настройки»; остальные выключены до своих этапов. Строка состояния — видна, без текста.
- [ ] Zune: списки внутри `WaZoomBox`. Сборка Debug/Release ARM/Win32, `check_imports`, хост-тесты. Коммит.

### Task 7: Документы
- [ ] spec §8.1, §8.2 (единицы и масштаб WhatsApp), §8.4, §8.5, §9 (переводы из XAP); `CLAUDE.md`. Коммит.
