# Интерфейс 2.16, этапы U0–U2: пробы, основа, главная

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** главная страница Metro — WhatsApp 2.16.14 (chats / favorites / all, «WHATSAPP» с бейджем, квадратные аватары) на средствах WinRT 8.1, без `WaZoomBox` и единиц 2.18; пробы S1–S4 выполнены и записаны в спецификацию.

**Architecture:** размеры WhatsApp ×0.8 один раз в XAML (`Themes/WhatsApp.xaml`), масштаб отдаётся системе; картинки 2.16 — через MRT (`*.scale-100/240.png`) и `BitmapIcon`; списки — `ListView`/`SemanticZoom` с шаблонными контролами, заполняемыми из кода; группировка контактов — системная `CharacterGroupings`, как у WhatsApp (`SortedLocaleGrouping`).

**Tech Stack:** C++/CX, XAML WinRT 8.1 (MSVC 2013 `v120_wp81`), `Sup/Data` C++11 с хост-тестами (googletest, `tests/build.cmd`), Python 3 (`tools/`, тесты `unittest`).

**Spec:** [docs/superpowers/specs/2026-10-23-wa-ui-winrt-design.md](../specs/2026-10-23-wa-ui-winrt-design.md) (далее «спец. UI»), основная — [2026-10-21-suprt-design.md](../specs/2026-10-21-suprt-design.md).

Этапы U3 (чат), U4, U5 — отдельные планы после задачи 2: от проб S1, S2, S4 зависит их устройство.

## Global Constraints

- MSVC 2013: нет `noexcept`, `constexpr`, неявных перемещающих конструкторов, потокобезопасных локальных статиков (`CLAUDE.md`).
- UI-поток не ждёт: нет SQL, файлового I/O, `task::get()/wait()` на UI; WinRT-асинхронность — `create_task(...).then(...)` с `try { t.get(); }` в последнем продолжении (основная спец. §7.2).
- `Data/` — без WinRT, C++11, хост-тесты в `tests/tst_data.cpp`, новый `.cpp` — в `tests/CMakeLists.txt` (`app_data`) и в `Sup/Sup.vcxproj` + `.filters`.
- Каждый заголовок открывается комментарием «почему так»; у перенесённого — файл-источник 2.16 и что изменено против WhatsApp.
- Числа WhatsApp — ×0.8 без округления (24 → 19.2, 68 → 54.4); если в теме WinRT есть ключ с тем же значением — ключ темы (таблица спец. UI §3.1).
- Тема всегда тёмная, акцент `#086458`; производные: `WaDarkAccentBrush #FF054139`, `WaDarkerAccentBrush #FF021E1A`, `WaDarkAccentMetadataBrush #A5054139`, `WaMetadataBrush #99FFFFFF`, `WaInactiveBrush #FF666666` (спец. UI §3.2).
- Внутри строк длинных списков — ни `{Binding}`, ни `UserControl`: шаблонный `Control` + части по имени `PART_*`, заполняемые кодом по одному `PropertyChanged("")`.
- Строки — ключи WhatsApp через `Loc.Key`/`Localizer`; подписи панели приложения — `Localizer::GetLower`.
- Новые контролы с `DependencyProperty` регистрируются в `App::App` до загрузки XAML (как `ChatItemControl::Register`).
- Каждое изображение проходит `check_imports.py` (сборка делает сама); сборка — `Sup.sln` Debug ARM и Debug Win32 без ошибок и новых предупреждений.
- Коммит в `main` после каждой задачи; сообщение по-английски, с двумя строками атрибуции сессии.

## Review Focus

1. **Имена контактов без буквы алфавита языка** (цифры, эмодзи, латиница в русском интерфейсе, пустое имя) — попадают в группу «🌐» или «#» системы, а не теряются и не роняют список (задача 8, ручная проверка на списке с такими именами).
2. **Смена языка при открытой главной** — заголовки вкладок, подписи панели приложения, подвал favorites («N контактов» с нужной формой) и группировка по алфавиту нового языка обновляются без перезапуска (задачи 6, 7, 8).
3. **Адресная книга: отказ в доступе, 0 контактов, 2000+ контактов** — вкладка all показывает `ErrorReadingContacts`/пустой список/прокручивается без задержки UI (задача 9).
4. **Картинка есть только в одном разрешении** (только `hd` или только корень `Images/`) — импорт кладёт то, что есть, и не молчит, если нет ничего (задача 3, тест `test_missing_source_fails`).
5. **Длинное имя и превью на экране 384 DIP** (WVGA 4") — многоточие, счётчик непрочитанных и время не выталкиваются (задача 5, ручная проверка).

---

### Task 1: Страница проб S1–S4

**Files:**
- Create: `Sup/Pages/ProbePage.xaml`, `Sup/Pages/ProbePage.xaml.h`, `Sup/Pages/ProbePage.xaml.cpp`
- Create: `Sup/Assets/Probe/scale.scale-100.png`, `scale.scale-140.png`, `scale.scale-240.png`
- Create: `Sup/Assets/Fonts/TwemojiMozilla.ttf`
- Modify: `Sup/Pages/SettingsPage.xaml`, `Sup/Pages/SettingsPage.xaml.cpp`, `Sup/Sup.vcxproj`, `Sup/Sup.vcxproj.filters`

**Interfaces:**
- Produces: `Sup::Pages::ProbePage` (страница без параметров); ресурс шрифта `ms-appx:///Assets/Fonts/TwemojiMozilla.ttf#<семейство>` — задача 2 решает, остаётся ли он.

- [ ] **Step 1: Ресурсы пробы.** Шрифт — `https://github.com/mozilla/twemoji-colr/releases/download/v0.7.0/Twemoji.Mozilla.ttf` (1 474 284 байт), сохранить как `Sup/Assets/Fonts/TwemojiMozilla.ttf`; имя семейства прочитать из таблицы `name` (nameID 1) коротким скриптом Python из scratchpad и записать в комментарий `ProbePage.xaml`. Три PNG 48×48 сплошного цвета: `scale-100` — красный, `scale-140` — зелёный, `scale-240` — синий (любым способом, файл — валидный PNG). Все — `<Image>`/`<Font>` содержимое пакета в `.vcxproj` (`DeploymentContent`), как `Assets\Logo.scale-240.png`.

- [ ] **Step 2: `ProbePage` — `Pivot` с четырьмя пунктами** (заголовки `S1`…`S4`, без локализации — страница отладочная) и строкой сверху «кадров/с: N» (счёт `CompositionTarget::Rendering` за последнюю секунду, подписка в `Loaded`, отписка в `Unloaded`). Ресурс страницы: `<FontFamily x:Key="ProbeEmojiFont">Segoe WP, ms-appx:///Assets/Fonts/TwemojiMozilla.ttf#<семейство></FontFamily>`.
  - **S1 (перевёрнутый список):** `ListView` с `RenderTransform` `ScaleY=-1` и `RenderTransformOrigin="0.5,0.5"`, `ItemContainerStyle` с тем же у `ListViewItem`, `ItemContainerTransitions` — пустая коллекция, `ItemsStackPanel`; элементы — 300 строк `"#N " + текст` длиной 1–6 предложений по кругу; шаблон — `Border` (`PhoneAccentBrush`, поля 19.2,4.8, `MaxWidth` 288, чётные слева, нечётные справа) с `TextBlock` с переносом. Новые — `InsertAt(0)`. По `ScrollViewer::ViewChanged` (ScrollViewer — часть шаблона `ListView` с именем `ScrollViewer`, найти обходом `VisualTreeHelper` после `Loaded`): смещение ≤ 1 → `ItemsUpdatingScrollMode::KeepScrollOffset`, иначе `KeepItemsInView`; поверх списка — текст «режим, смещение». `Holding` элемента → `MenuFlyout` с тремя пунктами `ShowAt(элемент)`. Панель приложения пункта: «новое» (`InsertAt(0)`), «старые ×20» (20 в конец), «выбор» (`SelectionMode` `Multiple` ↔ `None`).
  - **S2 (эмодзи):** строка `L"Ёж 😀 🥰 🫠 👍🏽 👨\u200D👩\u200D👧 🇷🇺 1\uFE0F\u20E3 ❤ ❤\uFE0F 🏳\uFE0F\u200D🌈"` в: `TextBlock` с `ProbeEmojiFont`, `RichTextBlock` с ним же, `TextBox` с ним же, `TextBlock` шрифтом по умолчанию; кегли 18.14 и 102.4. Ниже — `ListView` из 500 строк `"N " + та же строка` шрифтом `ProbeEmojiFont`.
  - **S3 (масштаб ресурсов):** тексты: `DisplayInformation::RawPixelsPerViewPixel`, `ResolutionScale` (числом), `LogicalDpi`, ширина `Window::Current->Bounds`; `Image` `ms-appx:///Assets/Probe/scale.png`, `Stretch="None"`. Панель приложения пункта: `AppBarButton` с `BitmapIcon` `ms-appx:///Assets/Images/search.png` и рядом `AppBarButton` с `SymbolIcon Find`.
  - **S4 (место под время):** `ListView` из 500 элементов; элемент — `RichTextBlock` с одним абзацем: `Run` (текст 1–6 предложений) и в конце либо `InlineUIContainer` с `Border Width="60" Height="1"`, либо `Run` из 12 пробелов; переключатель на панели приложения пересоздаёт `ItemsSource` в другом режиме; надпись режима сверху.
  Панель приложения страницы меняется по `Pivot::SelectionChanged` (у S2 — пустая).

- [ ] **Step 3: Вход.** В `SettingsPage.xaml` — кнопка `x:Name="ProbeButton"` с текстом `Probes` под `SelfTestButton`; в конструкторе `SettingsPage` — `#ifdef NDEBUG` `ProbeButton->Visibility = Collapsed` `#endif`; по нажатию — `Frame->Navigate(ProbePage::typeid)`.

- [ ] **Step 4: Сборка.** Run: `"C:/Program Files (x86)/MSBuild/12.0/Bin/MSBuild.exe" Sup.sln -p:Configuration=Debug -p:Platform=ARM` и `-p:Platform=Win32`. Expected: `0 Error(s)`, `check_imports` без отказов; в `Release|ARM` кнопки нет (сборка Release тоже проходит).

- [ ] **Step 5: Commit**

```bash
git add Sup/Pages/ProbePage.* Sup/Assets/Probe Sup/Assets/Fonts Sup/Pages/SettingsPage.* Sup/Sup.vcxproj Sup/Sup.vcxproj.filters
git commit -m "Probes S1-S4 for the 2.16 UI: inverted list, COLR emoji, MRT scale, footer room"
```

### Task 2: Прогон проб и решения (человек + документ)

**Files:**
- Modify: `docs/superpowers/specs/2026-10-23-wa-ui-winrt-design.md` (§3.3, §6.1, §6.3, §6.8, §12, §14)

**Interfaces:**
- Produces: решения, на которые опираются задача 3 (соответствие `wvga`/`hd` → квалификаторы, обрезка значков панели), задача 5 и планы U3+ (список, эмодзи, подвал).

- [ ] **Step 1: Прогон (человек)** на эмуляторах 8.1 «WVGA 4 inch 512MB», «720p 4.7 inch», «1080p 6 inch» и на телефоне; Debug, «Настройки → Probes». Записать по каждому:
  - S1: (а) у низа новое видно сразу, без рывка; (б) прокрутив вверх, «новое» не сдвигает видимое; (в) «старые ×20» у верха не сдвигают видимое; (г) меню встаёт у удержанного пузыря; (д) флажки «выбор» на месте и выезжают; (е) полоса прокрутки — где ожидается; (ж) мерцание при вставке; кадры/с при быстрой прокрутке.
  - S2: для каждого из 10 эмодзи в 4 элементах — цветом / монохромно / квадрат / разобран на части; кадры/с при прокрутке 500 строк.
  - S3: `RawPixelsPerViewPixel`, `ResolutionScale`, ширина, цвет квадрата на каждом устройстве; размер значка `search.png` против `SymbolIcon` (меньше / равен / больше).
  - S4: кадры/с при быстрой прокрутке в обоих режимах.
- [ ] **Step 2: Решения в спецификацию.** §12 — таблица результатов (устройство × проба). По ним: §6.1 — перевёрнутый список или запасной вариант; §6.8 — шрифт в пакете (все строки S2 цветом в `TextBlock`/`RichTextBlock`/`TextBox`), только одиночные эмодзи шрифтом (последовательности разобраны) или системный Segoe UI Emoji (шрифт монохромный/квадраты) — в последнем случае `TwemojiMozilla.ttf` удаляется из пакета в этой же задаче; §6.3 — `InlineUIContainer` (кадры/с не хуже пробелов более чем на 10 %) или пробелы; §3.3 — какой `ResolutionScale` у каждого устройства, подтверждено ли `wvga` → `scale-100`, `hd` → `scale-240`, нужна ли обрезка PNG панели (значок меньше `SymbolIcon` → обрезать поля до рисунка). §14 — изменённые решения.
- [ ] **Step 3: Commit**

```bash
git add docs/superpowers/specs/2026-10-23-wa-ui-winrt-design.md Sup
git commit -m "UI spec: probe results S1-S4 and the decisions they settle"
```

### Task 3: Картинки WhatsApp 2.16 через MRT

**Files:**
- Create: `tools/import-wa-assets.py`, `tools/test_import_wa_assets.py`, `tools/wa-assets.txt`
- Create: `Sup/Assets/Wa/*.png` (вывод скрипта)
- Modify: `Sup/Sup.vcxproj`, `Sup/Sup.vcxproj.filters`, `Sup/Controls/ChatItemControl.cpp`, `Sup/Themes/WhatsApp.xaml`, `Sup/Views/ContactListPanel.xaml`

**Interfaces:**
- Produces: `ms-appx:///Assets/Wa/<имя>.png` для каждого `<имя>` из `tools/wa-assets.txt`; задачи 5, 7, 8, 9 ссылаются только на эти пути.

- [ ] **Step 1: Тесты скрипта** (`tools/test_import_wa_assets.py`, `unittest`, временные zip-файлы, запуск скрипта функцией `run(argv) -> int` из модуля):
  - `test_hd_and_wvga_become_scale_240_and_100`: в zip 2.16 есть `Images/assets/hd/dark/inline-check.png` и `Images/assets/wvga/dark/inline-check.png`; строка `216:assets/dark/inline-check.png inline-check` → в выводе ровно `inline-check.scale-240.png` (байты hd) и `inline-check.scale-100.png` (байты wvga).
  - `test_only_hd_gives_only_scale_240`: есть только hd → только `.scale-240.png`.
  - `test_root_image_is_unqualified`: `216:search.png search` → `search.png` из `Images/search.png`.
  - `test_218_source`: `218:assets/dark/inline-pin.png inline-pin` из второго zip (`Images/assets/dark/inline-pin.png`) → `inline-pin.png`.
  - `test_missing_source_fails`: строка на отсутствующий файл → код возврата 1, в stderr номер строки и путь, вывод не создан.
  - `test_comments_and_blank_lines_ignored`: `#…` и пустые строки пропускаются.
  - `test_items_lists_every_file`: `--items` печатает по одной строке `<Image Include="Assets\Wa\<файл>" />` на каждый созданный файл, по алфавиту.
- [ ] **Step 2: Run** `python -I -m unittest tools/test_import_wa_assets.py -v` → FAIL (`ModuleNotFoundError`/нет `run`).
- [ ] **Step 3: `tools/import-wa-assets.py`**: `run(argv) -> int`; аргументы `--xap216 PATH --xap218 PATH --list PATH --out DIR [--items]`. Строка списка — `<источник> <имя>`; источник `216:<путь>` ищет `Images/assets/wvga/<путь без assets/>`→`<имя>.scale-100.png` и `Images/assets/hd/…`→`<имя>.scale-240.png`, если путь начинается с `assets/`; иначе `Images/<путь>` → `<имя>.png`; `218:<путь>` → `Images/<путь>` → `<имя>.png`. Соответствие масштабов и обрезка — по итогам задачи 2 (если S3 потребовал обрезку значков панели — флаг `crop` третьим полем строки: обрезать прозрачные поля до ограничивающего прямоугольника альфы, затем дополнить до квадрата; тест `test_crop_trims_transparent_border` добавить в шаг 1).
- [ ] **Step 4: Run** тот же unittest → PASS (7 тестов, 8 с обрезкой).
- [ ] **Step 5: `tools/wa-assets.txt`** — ровно эти строки (комментарий в начале: зачем файл и откуда XAP):
  ```
  216:assets/dark/default-contact-icon.png default-contact-icon
  216:assets/dark/default-group-icon.png default-group-icon
  216:assets/dark/inline-check.png inline-check
  216:assets/dark/inline-clock.png inline-clock
  216:assets/dark/inline-double-check.png inline-double-check
  216:assets/dark/inline-error.png inline-error
  216:assets/dark/title-msg.png title-msg
  216:assets/notheme/inline-blue-checks.png inline-blue-checks
  216:assets/notheme/inline-blue-mic.png inline-blue-mic
  216:assets/notheme/inline-green-mic.png inline-green-mic
  216:assets/notheme/inline-mic.png inline-mic
  216:assets/notheme/inline-doc.png inline-doc
  216:inline-audio.png inline-audio
  216:inline-video.png inline-video
  216:inline-contact.png inline-contact
  216:inline-location.png inline-location
  216:inline-photo.png inline-photo
  216:mute-36.png inline-mute
  216:search.png search
  216:add.png add
  216:newgroup.png newgroup
  218:assets/dark/inline-pin.png inline-pin
  218:assets/notheme/inline-gif.png inline-gif
  218:assets/notheme/inline-sticker.png inline-sticker
  218:assets/notheme/inline-revoke-white.png inline-revoke
  ```
  (последние четыре — возможности Sup, которых нет в 2.16: спец. UI §7). Run: `python -I tools/import-wa-assets.py --xap216 C:/Users/yarch/Downloads/whatsapp.xap --xap218 C:/Users/yarch/Downloads/WhatsApp_v2_18_370_0.xap --list tools/wa-assets.txt --out Sup/Assets/Wa --items` → код 0; строки `--items` вставить в `Sup.vcxproj` (группа `Image`, `DeploymentContent`) и в `.filters` (папка `Assets\Wa`).
- [ ] **Step 6: Переключить ссылки** `ChatItemControl.cpp` (`kAssets` → `ms-appx:///Assets/Wa/`, имена файлов — правые столбцы списка: `inline-picture` → `inline-photo`, `notheme/inline-mute` → `inline-mute`, `inline-revoke-white` → `inline-revoke`, без папок), `Themes/WhatsApp.xaml` (`inline-blue-checks`, `inline-mute`, `inline-pin`), `ContactListPanel.xaml` (`default-contact-icon`). `MetroMainView` пока ссылается на `Assets/Images` — его переписывает задача 7, она же удаляет `Assets/Images`.
- [ ] **Step 7: Сборка** Debug ARM и Win32 → `0 Error(s)`; на эмуляторе WVGA главная показывает значки (человек, вместе с задачей 5).
- [ ] **Step 8: Commit**

```bash
git add tools/import-wa-assets.py tools/test_import_wa_assets.py tools/wa-assets.txt Sup/Assets/Wa Sup/Sup.vcxproj Sup/Sup.vcxproj.filters Sup/Controls/ChatItemControl.cpp Sup/Themes/WhatsApp.xaml Sup/Views/ContactListPanel.xaml
git commit -m "WhatsApp 2.16's pictures through MRT: scale-100 from wvga, scale-240 from hd"
```

### Task 4: Тема ×0.8, без `WaZoomBox`

**Files:**
- Delete: `Sup/Controls/WaZoomBox.h`, `Sup/Controls/WaZoomBox.cpp`, `Sup/Data/wazoom.h`, `Sup/Data/wazoom.cpp`
- Modify: `Sup/Themes/WhatsApp.xaml`, `Sup/Views/ZuneMainView.xaml`, `Sup/Views/MetroMainView.xaml`, `Sup/Views/ChatListPanel.xaml`, `Sup/Views/ChatListPanel.xaml.h`, `Sup/Views/ContactListPanel.xaml`, `Sup/Controls/ChatItemControl.h`, `Sup/pch.h`, `Sup/App.xaml.cpp` (если регистрирует `WaZoomBox`), `Sup/Sup.vcxproj`, `Sup/Sup.vcxproj.filters`, `tests/tst_data.cpp`, `tests/CMakeLists.txt`

**Interfaces:**
- Produces (ключи `Themes/WhatsApp.xaml`, ими пользуются задачи 5–10):
  - `x:Double WaFontSizeSmall` = `14.933` (SL `PhoneFontSizeSmall` 18.667 × 0.8; у WinRT такого ключа нет);
  - кисти `WaSubtleBrush #99FFFFFF`, `WaChromeBrush #FF1F1F1F`, `WaMetadataBrush #99FFFFFF`, `WaInactiveBrush #FF666666`, `WaPhoneInactiveBrush #33FFFFFF`, `WaDarkAccentBrush #FF054139`, `WaDarkerAccentBrush #FF021E1A`, `WaDarkAccentMetadataBrush #A5054139`;
  - стили `WaTextNormalStyle` (Segoe WP, `{ThemeResource TextStyleMediumFontSize}`), `WaTextLargeStyle` (Segoe WP SemiLight, `{ThemeResource TextStyleExtraLargeFontSize}`), `WaTextSubtleStyle` (Segoe WP, `TextStyleMediumFontSize`, `WaSubtleBrush`);
  - `DataTemplate x:Key="WaPivotHeaderTemplate"`: `TextBlock` Segoe WP SemiLight, `FontSize="43.2"`, `Margin="0"` (`App.xaml` 2.16: заголовок пивота 54).
  - Остальные кегли WhatsApp — прямо ключами WinRT по таблице спец. UI §3.1 (`PhoneFontSizeNormal` → `TextStyleMediumFontSize`, `Medium` → `TextStyleLargeFontSize`, `MediumLarge` → `ContentControlFontSize`, `Large` → `TextStyleExtraLargeFontSize`, `ExtraLarge` → `TextStyleExtraExtraLargeFontSize`).
- Removes: `WaFontSizeNormal/Medium/MediumLarge/Large/ExtraLarge`, `sup::data::waZoomMultiplier`, `waScale`, `Sup::Controls::WaZoomBox`.

- [ ] **Step 1: Удалить тесты `WaZoom.*`** из `tests/tst_data.cpp` (и `#include "Data/wazoom.h"`), `wazoom.cpp` из `app_data` в `tests/CMakeLists.txt`. Run: `tests/build.cmd` → сборка и `ctest` проходят (остальные тесты зелёные).
- [ ] **Step 2: Удалить файлы `WaZoomBox`/`wazoom`** и все ссылки (`grep -rn "WaZoomBox\|wazoom" Sup tests` — пусто, кроме `Generated Files`). В `ZuneMainView.xaml` и `MetroMainView.xaml` содержимое `c:WaZoomBox` встаёт на его место.
- [ ] **Step 3: `Themes/WhatsApp.xaml`** — ключи из «Produces»; комментарий в начале: правило ×0.8 и почему нет зума (Microsoft: WinRT сам держит физический размер; ссылка на спец. UI §3.1), формулы производных кистей (§3.2: «при смене акцента Sup пересчитать: ×0.65, ×0.3, альфа 165»).
- [ ] **Step 4: Числа в существующей разметке ×0.8** (механически, вид 2.16 — задачи 5 и 7): `ChatListPanel.xaml`, `ContactListPanel.xaml`, шаблон `ChatItemControl` в `Themes/WhatsApp.xaml`: 24 → 19.2, 88 → 70.4, 68 → 54.4, 28 → 22.4, 18 → 14.4, 12 → 9.6, 6 → 4.8, 4 → 3.2, 2 → 1.6, значки 25×18 → 20×14.4, 24 → 19.2, 26.1 → 20.88, 16.4 → 13.12; кегли — ключами из «Produces». `TabHeader` не трогать (удаляется в задаче 7). Комментарии над разметкой: «WhatsApp's numbers × 0.8» вместо «in its own units / WaZoomBox».
- [ ] **Step 5: Сборка** Debug ARM и Win32 → `0 Error(s)`; `tests/build.cmd` → все тесты PASS.
- [ ] **Step 6: Commit**

```bash
git add -A Sup tests
git commit -m "No WaZoomBox: WhatsApp's numbers x0.8 once, the system scales (spec UI 3.1)"
```

### Task 5: Строка чата WhatsApp 2.16

**Files:**
- Modify: `Sup/Themes/WhatsApp.xaml` (шаблон `c:ChatItemControl`), `Sup/Controls/ChatItemControl.h`, `Sup/Controls/ChatItemControl.cpp`, `Sup/Views/ChatListPanel.xaml`

**Interfaces:**
- Consumes: ключи задачи 4, картинки задачи 3.
- Produces: та же `ChatItemControl` (`Item` = `ViewModels::ChatItem^`), часть `PART_Picture` — теперь `Image`.

- [ ] **Step 1: Шаблон по `ItemControlBase` + `ChatItemControl` 2.16** (спец. UI §5.3): корневой `Grid` (`Background="Transparent"`), колонки Auto/*; картинка — `Grid` 54.4×54.4, `VerticalAlignment="Top"`, `Margin="0,0,14.4,0"`, `Background="{StaticResource WaChromeBrush}"`, внутри `Image x:Name="PART_Picture" Stretch="UniformToFill"`; детали — `Grid MaxHeight="54.4"`, строки Auto/*; имя — `TextBlock PART_Title` Segoe WP SemiLight, `TextStyleExtraLargeFontSize`, `Margin="0,-4.8,0,0"`, `NoWrap`, `CharacterEllipsis`; время — `PART_Time` `WaFontSizeSmall`, `Margin="14.4,0,0,3.2"`, справа внизу строки имени; второй ряд `MaxHeight="22.4"`: автор `PART_Sender` (`TextStyleMediumFontSize`), статус `PART_Status` 20×14.4 `Margin="0,-1.6,4.8,0"`, медиа `PART_Media` высотой 19.2 `Margin="0,1.6,4.8,0"`, превью `PART_Preview` (`TextStyleMediumFontSize`, `NoWrap`, `CharacterEllipsis`), «без звука» `PART_Muted` 19.2 `Margin="9.6,1.6,0,-1.6"`, «закреплён» `PART_Pinned` так же, счётчик `PART_Unread` (`TextStyleMediumFontSize`, `Margin="14.4,0,0,0"`). Комментарий над стилем — источник и отличия (квадрат вместо круга 2.18; −12 у WhatsApp компенсировал отступ его `RichTextBox`, у `TextBlock` его нет).
- [ ] **Step 2: Код.** `_pictureEllipse` (`Ellipse^`) → `_picture` (`Image^`); `ShowPicture` ставит `ref new BitmapImage(uri)` в `Source` (с `DecodePixelWidth` = `ceil(54.4 × RawPixelsPerViewPixel)` из `DisplayInformation::GetForCurrentView()`, один раз на контрол). Значок у рассылки (`ChatKind::Broadcast`) — пока картинка по умолчанию группы (вида 2.16 «48 на акценте» в данных строки нет — признак `IsBroadcast` добавит план U3). Подсветка — как сейчас (`HasUnread` → `SupAccentBrush`, иначе `WaSubtleBrush`). Заголовок `ChatItemControl.h` переписать под 2.16.
- [ ] **Step 3: `ChatListPanel.xaml` по `ChatListControl` 2.16:** `ListView Margin="0,9.6,0,0"`; элемент — `c:ChatItemControl Item="{Binding}" Margin="19.2,0,19.2,19.2"` (2.16: поле элемента 0,0,24,24 + сдвиг презентера 24); подвал `Margin="19.2,19.2,19.2,70.4"`; пустой — `Margin="19.2"`, `WaTextLargeStyle`. Комментарий — источник.
- [ ] **Step 4: Сборка** Debug ARM и Win32 → `0 Error(s)`.
- [ ] **Step 5: Проверка (человек), Review Focus 5:** эмулятор WVGA 4" (384 DIP): чат с именем в 60 знаков и превью с эмодзи — имя и превью с многоточием, время и счётчик видны целиком; 720p — ряд рядом со снимком эталона.
- [ ] **Step 6: Commit**

```bash
git add Sup/Themes/WhatsApp.xaml Sup/Controls/ChatItemControl.* Sup/Views/ChatListPanel.xaml
git commit -m "Chat row: WhatsApp 2.16's - square picture, its numbers x0.8"
```

### Task 6: Множественные числа WhatsApp

**Files:**
- Create: `Sup/Data/plurals.h`, `Sup/Data/plurals.cpp`
- Modify: `tests/tst_data.cpp`, `tests/CMakeLists.txt`, `Sup/Services/Localizer.h`, `Sup/Services/Localizer.cpp`, `Sup/Sup.vcxproj`, `Sup/Sup.vcxproj.filters`

**Interfaces:**
- Produces:
  - `namespace sup { namespace data { int pluralCategory(const std::string &lang, int64_t n); std::string pluralString(const std::string &locArray, const std::string &lang, int64_t n); } }` — `lang` — две буквы (`"ru"`); `locArray` — значение ключа `…Plural` (первый символ — разделитель); результат — форма с `{0}`, заменённым на `n`.
  - `Platform::String^ Localizer::GetPlural(Platform::String^ key, int64_t n) const` — по языку `Localizer` в эту минуту.

- [ ] **Step 1: Тесты** (`tests/tst_data.cpp`):
  ```cpp
  TEST(Plurals, EnglishGermanSpanish) {
      EXPECT_EQ(pluralCategory("en", 1), 0); EXPECT_EQ(pluralCategory("en", 0), 1); EXPECT_EQ(pluralCategory("en", 2), 1);
      EXPECT_EQ(pluralCategory("de", 1), 0); EXPECT_EQ(pluralCategory("es", 5), 1);
  }
  TEST(Plurals, Russian) {  // Plurals.cs: hr ru sr uk be bs sh
      EXPECT_EQ(pluralCategory("ru", 1), 0);  EXPECT_EQ(pluralCategory("ru", 21), 0); EXPECT_EQ(pluralCategory("ru", 101), 0);
      EXPECT_EQ(pluralCategory("ru", 2), 1);  EXPECT_EQ(pluralCategory("ru", 22), 1);
      EXPECT_EQ(pluralCategory("ru", 5), 2);  EXPECT_EQ(pluralCategory("ru", 11), 2); EXPECT_EQ(pluralCategory("ru", 12), 2);
      EXPECT_EQ(pluralCategory("ru", 0), 2);  EXPECT_EQ(pluralCategory("ru", 111), 2);
  }
  TEST(Plurals, TurkishAndUnknownHaveOneForm) {
      EXPECT_EQ(pluralCategory("tr", 1), 0); EXPECT_EQ(pluralCategory("tr", 7), 0); EXPECT_EQ(pluralCategory("xx", 7), 0);
  }
  TEST(Plurals, PicksAndFormats) {
      EXPECT_EQ(pluralString("|{0} favorite|{0} favorites", "en", 1), "1 favorite");
      EXPECT_EQ(pluralString("|{0} favorite|{0} favorites", "en", 30), "30 favorites");
      EXPECT_EQ(pluralString("|{0} контакт|{0} контакта|{0} контактов", "ru", 21), "21 контакт");
      EXPECT_EQ(pluralString("|{0} контакт|{0} контакта|{0} контактов", "ru", 0), "0 контактов");
      EXPECT_EQ(pluralString("|a|b", "ru", 5), "b");   // category past the forms: the last one (GetStringWithIndex)
      EXPECT_EQ(pluralString("", "en", 1), "");
  }
  ```
- [ ] **Step 2: Run** `tests/build.cmd` → сборка падает (`pluralCategory` не объявлена).
- [ ] **Step 3: `Data/plurals`** — правила `Plurals.cs` 2.16 (`WhatsAppCommon/WhatsApp/Plurals.cs`) для всех его групп языков (функции «категория i подходит» по порядку, первая подошедшая — номер; ни одна — их число), `ParseLocArray` (разделитель — первый символ); заголовок — источник и почему не CLDR (строки WhatsApp написаны под его правила). `plurals.cpp` — в `app_data` и в `.vcxproj`.
- [ ] **Step 4: Run** `tests/build.cmd` → `Plurals.*` PASS, остальные PASS.
- [ ] **Step 5: `Localizer::GetPlural`** — `Get(key)` → UTF-8 → `pluralString(…, язык до «-», n)` → `String^`.
- [ ] **Step 6: Сборка** Debug ARM → `0 Error(s)`. **Commit**

```bash
git add Sup/Data/plurals.* tests Sup/Services/Localizer.* Sup/Sup.vcxproj Sup/Sup.vcxproj.filters
git commit -m "WhatsApp's plurals (Plurals.cs): separator-first arrays, its language rules"
```

### Task 7: Главная Metro 2.16: заголовок, вкладки, панели, меню строки

**Files:**
- Create: `Sup/Controls/MainPageTitlePanel.h`, `Sup/Controls/MainPageTitlePanel.cpp`
- Delete: `Sup/Views/TabHeader.h`, `Sup/Views/TabHeader.cpp`, `Sup/Assets/Images/` (вся папка и её строки в `.vcxproj`/`.filters`)
- Modify: `Sup/Views/MetroMainView.xaml`, `.xaml.h`, `.xaml.cpp`, `Sup/Views/ChatListPanel.xaml.h`, `.xaml.cpp`, `Sup/Services/ControlClient.h`, `.cpp`, `Sup/Themes/WhatsApp.xaml`, `Sup/App.xaml.cpp`, `Sup/Sup.vcxproj`, `Sup/Sup.vcxproj.filters`

**Interfaces:**
- Consumes: `WaPivotHeaderTemplate`, `title-msg`, `search`, `add`, `newgroup`; `ChatListModel::UnreadChats()`.
- Produces:
  - `Sup::Controls::MainPageTitlePanel` (`Control`): `property int UnreadChats` (0 — значок и число скрыты); `static void Register()`.
  - `void ControlClient::MarkRead(const std::string &jid)` — кадр `sup::wire::MarkRead{jid}`, как `FetchAvatar`.
  - `MetroMainView` — вкладки по индексам `kChats = 0`, `kFavorites = 1`, `kAll = 2`; содержимое favorites и all — задачи 8 и 9 (до них — пустые `Grid x:Name="FavoritesHost"`/`"AllHost"`).

- [ ] **Step 1: `MainPageTitlePanel`** (шаблон в `Themes/WhatsApp.xaml`, по `PageTitlePanel` + `MainPageTitlePanel` 2.16): горизонтальный `StackPanel`: «WHATSAPP» (Segoe WP Medium, `FontSize="18.4"`), `BitmapIcon PART_Icon` 16×16 `title-msg.png` цветом `SupAccentBrush`, поле слева 0, `TextBlock PART_Count` SemiBold 16 `SupAccentBrush` с полем слева 2.4. Пропущенные звонки не делаются (спец. UI §5.2, В3).
- [ ] **Step 2: `MetroMainView.xaml`:** `Pivot x:Name="Tabs" Margin="0,-12,0,0" HeaderTemplate="{StaticResource WaPivotHeaderTemplate}"`, `Pivot.Title` — `c:MainPageTitlePanel x:Name="Title"`; пункты: chats (`PivotItem Margin="0"`, `v:ChatListPanel`), favorites (`Margin="19.2,0,0,0"`, `Grid x:Name="FavoritesHost"`), all (`Margin="19.2,0,0,0"`, `Grid x:Name="AllHost"`); заголовки из кода — `Localizer::GetLower` ключей `ChatsHeader`, `FavoritesHeader`, `AllHeader` (и снова при смене языка). Удалить сворачивание частей шаблона пивота и `TabHeader`. `UnreadChats` заголовка ← `ChatListModel::UnreadChats()` в подписке модели.
- [ ] **Step 3: Панели приложения** (`MakeAppBar(int tab)`, по `contactspage.xaml` 2.16): chats — `search` (выкл.), `add` «NewConvo» (выкл. до U3), `newgroup` «CreateGroup» (выкл.); меню — `BroadcastLists` (выкл.), `ArchivedChats` (выкл.), `SettingsTitle` (вкл.); favorites — `search` (выкл.); меню — `RefreshFavorites` (выкл.), `SettingsTitle`; all — `add` «AddContact» (выкл.), `search` (выкл.); меню — `SettingsTitle`. Значки — `ms-appx:///Assets/Wa/<имя>.png`.
- [ ] **Step 4: Меню строки** (`ConversationToContextMenuConverter` 2.16) в `ChatListPanel`: `Holding` (`HoldingState::Started`) на контейнере → `MenuFlyout`, пункты строчными: `MarkAsRead` (вкл., если `HasUnread`; → `ControlClient::MarkRead(jid)`), `MarkAsUnread`, `Archive`, `Delete`, `GroupInfo` (группа) / `ViewContactDetails` (контакт), `LeaveGroup` (группа) — выключены (в протоколе нет команд; сведения — U4). Меню строится при каждом открытии (тексты — текущего языка).
- [ ] **Step 5: Удалить** `TabHeader.*`, папку `Sup/Assets/Images` и её строки в проекте; значок S3 в `ProbePage` переключить на `ms-appx:///Assets/Wa/search.png` (`grep -rn "Assets/Images\|Assets\\\\Images" Sup` — пусто, кроме `Generated Files`); регистрация `MainPageTitlePanel::Register()` в `App::App`. Заголовок `MetroMainView.xaml.h` — по 2.16 (`ContactsPage`), без зума и `TabHeader`.
- [ ] **Step 6: Сборка** Debug ARM и Win32 → `0 Error(s)`.
- [ ] **Step 7: Проверка (человек):** эмулятор 720p — «WHATSAPP» и бейдж с числом непрочитанных чатов, «chats favorites all» строчными, свайп между вкладками, панели меняются по вкладке, «настройки» открываются; удержание строки → меню, «прочитано» снимает счётчик (Review Focus 2: смена языка в настройках → вернуться: заголовки и подписи на новом языке).
- [ ] **Step 8: Commit**

```bash
git add -A Sup
git commit -m "Metro main page: WhatsApp 2.16's ContactsPage - title with the badge, chats/favorites/all, its app bars and row menu"
```

### Task 8: Вкладка favorites

**Files:**
- Create: `Sup/Controls/UserItemControl.h`, `.cpp`, `Sup/Views/FavoriteList.xaml`, `.xaml.h`, `.xaml.cpp`, `Sup/ViewModels/ContactGroups.h`, `.cpp`
- Modify: `Sup/Views/MetroMainView.xaml(.cpp)`, `Sup/Themes/WhatsApp.xaml`, `Sup/App.xaml.cpp`, `Sup/Sup.vcxproj`, `Sup/Sup.vcxproj.filters`

**Interfaces:**
- Consumes: `ContactListModel::Items()` (`ContactItem^`: `Jid`, `Name`), `IsLoaded()`, `Subscribe`; `Localizer::GetPlural`.
- Produces:
  - `Sup::ViewModels::ContactGroup` (`[Bindable] ref class sealed`): `property Platform::String^ Key`, `property Windows::Foundation::Collections::IVector<Platform::Object^>^ Items`.
  - `Sup::ViewModels::ContactGroups` (C++ класс): `static Windows::Foundation::Collections::IVector<Platform::Object^>^ Group(Windows::Foundation::Collections::IVector<Platform::Object^>^ items, std::function<Platform::String^(Platform::Object^)> nameOf)` — все группы `CharacterGroupings` по порядку системы плюс «🌐» последней, пустые тоже (их гасят `JumpListItem*Converter` по числу элементов группы); ключ элемента — `CharacterGroupings::Lookup(nameOf(item))`, пустой или `"..."` → `L"\U0001F310"` (`CharGroupingFromSystem` 2.16); порядок внутри группы — как в `items`.
  - `Sup::Controls::UserItemControl` (`Control`, `property Object^ Item` — `ContactItem^`, `static void Register()`).
  - `Sup::Views::FavoriteList` (`UserControl`): `bool HandleBack()` — свёрнутый вид → развернуть, вернуть `true`.

- [ ] **Step 1: `UserItemControl`** (шаблон в `Themes/WhatsApp.xaml`, `ItemControlBase` 2.16): картинка 54.4 на `WaChromeBrush` (`default-contact-icon.png`, `UniformToFill`), поле 14.4; имя `PART_Name` SemiLight `TextStyleExtraLargeFontSize`, по центру по вертикали, `NoWrap`, `CharacterEllipsis`. Заполнение из кода (как `ChatItemControl`).
- [ ] **Step 2: `ContactGroups::Group`** по «Produces» (для favorites `nameOf` — `ContactItem::Name`); заголовок — источник (`CharGroupings`/`CharGroupingFromSystem` 2.16) и почему системная группировка (так делал WhatsApp; алфавит языка интерфейса — `ApplicationLanguages::PrimaryLanguageOverride`, который выставляет `Localizer`).
- [ ] **Step 3: `FavoriteList.xaml`** (`favoritelist.xaml` 2.16): `ProgressBar IsIndeterminate` пока `!IsLoaded()`; меньше 30 контактов — плоский `ListView` (`FavoriteList.cs`: `itemsCount < 30`); иначе `SemanticZoom`: развёрнутый — `ListView` по `CollectionViewSource` (`IsSourceGrouped="True"`, `ItemsPath="Items"`), `GroupStyle` с `HidesIfEmpty="True"` и заголовком — `Border` 54.4×54.4 `PhoneAccentBrush`, `Margin="0,0,0,19.2"`, слева; в нём `TextBlock` SemiLight 38.4 белым, `Margin="4.8,0,0,4.8"`, слева внизу; свёрнутый — `GridView` по `CollectionGroups`, плитки 54.4 с отступом 4.8, фон и цвет — `JumpListItemBackgroundConverter`/`JumpListItemForegroundConverter` (`Windows.UI.Xaml.Controls.Primitives`), фон свёрнутого вида `#CC000000`. Элемент — `c:UserItemControl Margin="0,0,19.2,19.2"`. Подвал: кнопка `InviteFriendsToWA` (выключена) и `TextBlock` — `GetPlural("NumOfFavsPlural", число)` в `TextStyleLargeFontSize` `WaSubtleBrush`, общий отступ снизу 89.6 (112 × 0.8). Пересборка групп — по подписке модели и смене языка.
- [ ] **Step 4: `MetroMainView`** кладёт `FavoriteList` в `FavoritesHost`; аппаратная «назад» (`HardwareButtons::BackPressed`, подписка `Loaded`/`Unloaded`, как `SettingsPage`): выбрана favorites и `HandleBack()` → `args->Handled = true`.
- [ ] **Step 5: Регистрация** `UserItemControl::Register()` в `App::App`; сборка Debug ARM и Win32 → `0 Error(s)`.
- [ ] **Step 6: Проверка (человек), Review Focus 1–2:** аккаунт с 30+ контактами, среди них имена «123», «😀», «John», «Ёлка», пустое — все видны, «123» и «😀» в группе «#»/«🌐» системы; плитка-буква открывает алфавит, «назад» возвращает список; смена языка ru ↔ en перестраивает группы и подвал («21 контакт» / «21 favorites»).
- [ ] **Step 7: Commit**

```bash
git add -A Sup
git commit -m "Favorites tab: WhatsApp 2.16's FavoriteList - system letter groups, jump list, count"
```

### Task 9: Вкладка all (адресная книга телефона)

**Files:**
- Create: `Sup/ViewModels/PhoneContacts.h`, `.cpp`, `Sup/Views/AllContactsList.xaml`, `.xaml.h`, `.xaml.cpp`
- Modify: `Sup/Package.appxmanifest`, `Sup/Views/MetroMainView.xaml(.cpp)`, `Sup/Sup.vcxproj`, `Sup/Sup.vcxproj.filters`

**Interfaces:**
- Consumes: `ContactGroups::Group(items, [](Object^ o) { return safe_cast<PhoneContactItem^>(o)->Name; })`; `UserItemControl` не используется — строка вкладки all у 2.16 своя (ниже).
- Produces:
  - `Sup::ViewModels::PhoneContactItem` (`[Bindable] ref class sealed`): `Name`, `Thumbnail` (`Windows::Storage::Streams::IRandomAccessStreamReference^`, может быть `nullptr`).
  - `Sup::ViewModels::PhoneContacts` (C++ класс, владелец — `AllContactsList`): `void Load(std::function<void(Platform::String^ error)> done)` — `ContactManager::RequestStoreAsync()` → `FindContactsAsync()` → `Items()` (`IVector<Object^>^` из `PhoneContactItem^`, по имени); `done(nullptr)` — успех, иначе текст ошибки.

- [ ] **Step 1: Манифест:** в `<Capabilities>` — `<m3:Capability Name="contacts" />` (схема `AppxManifestSchema2014.xsd` SDK 8.1, пространство `m3` уже объявлено).
- [ ] **Step 2: `PhoneContacts`** — цепочка `create_task` без ожидания на UI; ошибка (`AccessDenied` и любая другая) → `done(e->Message)`; заголовок — почему WinRT `ContactManager` (спец. UI §5.2), что вкладка грузится лениво.
- [ ] **Step 3: `AllContactsList.xaml`** (вкладка `AllPivotItem` `contactspage.xaml` 2.16): `ProgressBar` до ответа; ошибка → `TextBlock`: строка `ErrorReadingContacts` с `{0}`, заменённым на текст ошибки, (`TextStyleExtraLargeFontSize`, перенос); `SemanticZoom` как в задаче 8, плитка-буква 49.6×49.6 (`62 × 0.8`), буква 38.4; строка — `Grid Margin="0,0,0,9.6"`: `Image` 49.6×49.6 `UniformToFill` (миниатюра из `Thumbnail` — `BitmapImage::SetSourceAsync` с `DecodePixelWidth` в `ContainerContentChanging`, фаза 1; без миниатюры — `default-contact-icon` на `WaChromeBrush`), имя `Margin="12.8,0,0,0"` SemiLight `TextStyleExtraLargeFontSize` `FontWeight="ExtraLight"`, по центру. Загрузка — при первом выборе вкладки all и снова на `Resuming`.
- [ ] **Step 4: `MetroMainView`** — `AllContactsList` в `AllHost`, «назад» — как в задаче 8.
- [ ] **Step 5: Сборка** Debug ARM и Win32 → `0 Error(s)`.
- [ ] **Step 6: Проверка (человек), Review Focus 3:** эмулятор с 0 контактов (пусто, без кольца навсегда), с 2000 контактов (импорт vCard в «Люди» эмулятора; прокрутка и алфавит без задержек), отказ в доступе (Настройки телефона → конфиденциальность → контакты: выключить для Sup) → текст ошибки.
- [ ] **Step 7: Commit**

```bash
git add -A Sup
git commit -m "All tab: the phone's address book through ContactManager, letter groups as favorites"
```

### Task 10: Заголовок страниц WhatsApp и переходы

**Files:**
- Create: `Sup/Controls/WaPageTitle.h`, `.cpp`
- Modify: `Sup/Themes/WhatsApp.xaml`, `Sup/Pages/SettingsPage.xaml`, `Sup/App.xaml.cpp`, `Sup/Sup.vcxproj`, `Sup/Sup.vcxproj.filters`

**Interfaces:**
- Produces: `Sup::Controls::WaPageTitle` (`Control`): `property Platform::String^ SmallTitle` (показывается заглавными), `property Platform::String^ LargeTitle` (строчными), `property Platform::String^ Subtitle`; `static void Register()`. Ими пользуются страницы U4–U5.

- [ ] **Step 1: `WaPageTitle`** (`PageTitlePanel` 2.16 без режимов зума, спец. UI §5.1): `StackPanel Margin="19.2,9.6,0,0"`; малый — Segoe WP Medium 18.4, `NoWrap`; большой — SemiLight 43.2, `Margin="-1.6,-5.6,0,22.4"`, `NoWrap`; подзаголовок — 17.6 `WaSubtleBrush` (виден, только если нет большого — правило `OnSubtitleChanged` 2.16). Регистр — при присвоении из кода (`Localizer::GetLower`/верхний регистр строки), не конвертером.
- [ ] **Step 2: `SettingsPage`** — свой заголовок → `c:WaPageTitle SmallTitle="SUP"` и `LargeTitle` из `SettingsTitle` (в коде, и снова при смене языка). Переход на страницу настроек — `SlideNavigationTransitionInfo` (`Page.Transitions` → `NavigationThemeTransition` с `DefaultNavigationTransitionInfo`), как `SlideTransition SlideUpFadeIn` `settingspage.xaml` 2.16; у главной — `CommonNavigationTransitionInfo` (турникет 2.16).
- [ ] **Step 3: Сборка** Debug ARM и Win32 → `0 Error(s)`; эмулятор: заголовок настроек тот же, что был, переход «снизу вверх».
- [ ] **Step 4: Commit**

```bash
git add -A Sup
git commit -m "WaPageTitle (PageTitlePanel without zoom modes), WhatsApp's page transitions"
```

### Task 11: Документы, уборка, общая проверка

**Files:**
- Delete: `Sup/Pages/ProbePage.*`, `Sup/Assets/Probe/` (строки в `.vcxproj`/`.filters`, кнопка в `SettingsPage`)
- Modify: `docs/superpowers/specs/2026-10-23-wa-ui-winrt-design.md`, `docs/superpowers/specs/2026-10-21-suprt-design.md`, `CLAUDE.md`

- [ ] **Step 1: Удалить пробы** (их выводы — в спец. UI §12, задача 2); `TwemojiMozilla.ttf` остаётся, если задача 2 так решила.
- [ ] **Step 2: Спец. UI:** §10 — `Data/chargrouping` → системная `CharacterGroupings` (`ViewModels/ContactGroups`), `+ Data/plurals`; §3.2 — две кисти «неактивного»: `WaInactiveBrush #FF666666` (`UIUtils.InactiveBrush`) и `WaPhoneInactiveBrush #33FFFFFF` (`PhoneInactiveBrush`, полоса категорий эмодзи §6.5); §5.2 — мультивыбор, архив, «без звука», удаление и страница архива ждут команд ядра (`Archive`, `DeleteChat`, `Mute`, `Pin`, `MarkUnread` нет в `Shared/wire/protocol.h`); маршрутизатор «назад» (§4) — с U3, до него страницы подписываются сами; §11 — U0–U2 сделаны.
- [ ] **Step 3: Основная спец.:** §8.1–8.6 — одна строка-ссылка на спец. UI на месте каждого заменённого раздела; §17 — «Эмодзи — системный цветной шрифт» → решение задачи 2.
- [ ] **Step 4: `CLAUDE.md`:** статус (этап 3c: интерфейс 2.16, U0–U2); таблица «References»: `C:\Users\yarch\Downloads\whatsapp.xap` (2.16.14) и `..\WhatsAppDecompilated\216` — эталон вида; `..\WhatsAppDecompilated\WhatsApp` (2.18) — строки и только возможности спец. UI §7; `tools/import-wa-assets.py` в разделе Build.
- [ ] **Step 5: Общая проверка.** `Sup.sln` Debug и Release, ARM и Win32 → `0 Error(s)`; `tests/build.cmd` + `ctest` → все PASS; `python -I -m unittest discover tools -p "test_*.py"` → OK. Человек: Review Focus 1–5 на эмуляторе WVGA 4" и 720p, Zune и Metro (переключение в настройках без перезапуска), приостановка и возврат на главной.
- [ ] **Step 6: Commit**

```bash
git add -A Sup docs CLAUDE.md
git commit -m "Phase 3c docs: WhatsApp 2.16 main page done, probes recorded, references to 2.16"
```
