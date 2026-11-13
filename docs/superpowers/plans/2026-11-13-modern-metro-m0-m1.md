# Современный Metro M0–M1 — пробы и основа (Implementation Plan)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Отладочная страница с пробами D1–D6 для телефона и основа редизайна: тень двух уровней, стили слоёв, светлая/тёмная/чёрная тема с выбором в настройках.

**Architecture:** Тень — PNG, нарисованные скриптом `tools/make-shadows.py` (размытый край полуплоскости, `math.erf`, без зависимостей), растягиваются `Image.NineGrid` в шаблонах `ContentControl` (`Themes/Layers.xaml`). Пробы — новая страница `Pages/DesignProbePage` (Debug), по пивоту на пробу. Тема выбирается при запуске: `App::App()` читает `Settings::Theme()` и ставит `Application::RequestedTheme` до `InitializeComponent`; кисти `Wa*` переезжают в `ThemeDictionaries` (`Default` и `Light`); «чёрная» — тёмная с `WaChromeBrush` = чёрный. Смена темы действует со следующего запуска.

**Tech Stack:** MSVC 2013 C++/CX + XAML (WinRT 8.1), Python 3 (stdlib) для ассетов.

**Spec:** [docs/superpowers/specs/2026-11-13-modern-metro-design.md](../specs/2026-11-13-modern-metro-design.md) — §3 (тема, акцент), §4 (слои), §5 (числа движения для проб), §8 (D1–D6), §9.3 («оформление», «слои»), §11 (M0, M1). План 1 из 8; следующие — M2…M7 по §11.

## Global Constraints

- MSVC 2013: без `noexcept`/`constexpr`/неявных move; function-local static не потокобезопасны. Сверять API с `Windows Phone Kits\8.1\References\CommonConfiguration\Neutral\Windows.winmd` (`ViewChanging`, `NineGrid`, `TranslateRailsX`, `InputPane` в нём есть).
- Поток UI не ждёт; пробы нарочно грузят его только в режиме «нагрузка» D1.
- Анимируются только `Opacity`, `RenderTransform`, `Projection`, `Clip`; кривая `ExponentialEase` с `Exponent` 6, вход `EaseOut`, выход `EaseIn`; общие куски — `Controls/Motion`.
- Каждый новый заголовочный файл открывается комментарием «почему так»; комментарии в коде по-английски, документы по-русски.
- Строки Sup — ключи `Sup…` во всех пяти `Sup/Strings/*/Resources.resw` (en-US, ru-RU, de-DE, es-ES, tr-TR), через `Loc.Key`/`Localizer`, не `x:Uid`.
- Мастер (`SetupPage`, `BackgroundPage`), `AboutPage`, `CallScreenPage`, `ChatMediaPage`, `CropPage` остаются тёмными (`RequestedTheme="Dark"` на странице) в любой теме.
- Акцент всегда Sup `#FF086458`, одинаковый в обеих темах; системные элементы (меню, диалоги, панель приложения) без своих теней.
- Новые файлы — в `Sup.vcxproj` (и `.filters`); ассеты — `<Image Include=…>`.
- Сборка: `"C:/Program Files (x86)/MSBuild/12.0/Bin/MSBuild.exe" Sup.sln -p:Configuration=Debug -p:Platform=ARM` — 0 ошибок. Эмулятор пакет не ставит (зарезервированные возможности): проверка на телефоне автором; агент собирает ARM Debug, коммитит в `main` и отдаёт список проверок.

## Review Focus

- Страница с `RequestedTheme="Dark"` в светлом приложении: кисть, взятая кодом через `Application::Current->Resources->Lookup`, приходит светлой (`CallScreenPage.xaml.cpp:622` берёт `PhoneChromeBrush`) — тёмные страницы не должны получить светлые плашки. Задача 7.
- Тема «как в телефоне», когда телефон в светлой теме: приложение светлое, мастер и экран звонка — тёмные. Задача 6, проверка на телефоне.
- Новые строки есть во всех пяти языках: пропуск даёт пустую подпись в комбобоксе. Задача 5, шаг проверки ключей.
- Уход со страницы проб останавливает таймеры, `Rendering` и нагрузку D1: иначе остальной Sup дёргается после проб. Задача 2.
- `NineGrid` у ассета `.scale-240`: в пикселях источника или в DIP — от ответа зависит толщина тени на других масштабах. D6 показывает обе трактовки рядом. Задачи 1, 2.

---

### Task 1: Ассет тени

**Files:**
- Create: `tools/make-shadows.py`, `tools/test_make_shadows.py`
- Create (вывод скрипта): `Sup/Assets/Shadow/layer1.scale-240.png`, `Sup/Assets/Shadow/layer2.scale-240.png`
- Modify: `Sup/Sup.vcxproj`, `Sup/Sup.vcxproj.filters` (два `<Image Include="Assets\Shadow\layerN.scale-240.png" />`), `CLAUDE.md` (строка о скрипте рядом с `make-icons.py`)

**Interfaces:**
- Produces: `ms-appx:///Assets/Shadow/layer1.png`, `layer2.png` (MRT берёт `.scale-240`); для уровня N: `pad(N)` пикселей — ширина края; квадрат `W = 2*pad + 2`; `NineGrid` = `pad` со всех сторон. Числа уровней (DIP, по памяти о Material, спека §4 «2–3» и «6–8»):

| Уровень | σ, DIP | сдвиг вниз, DIP | непрозрачность |
|---|---|---|---|
| 1 | 1.5 | 1 | 0.30 |
| 2 | 3.5 | 4 | 0.35 |

`σ_px = round(σ·2.4, 1)`, `pad = ceil(6·σ_px)` (3σ снаружи края + 3σ внутри), сдвиг в PNG не входит — его даёт `Margin` в стилях (задача 2).

- [ ] **Step 1: Тест** — `tools/test_make_shadows.py` (stdlib, загрузка модуля как в `test_make_icons.py`), функция `shadow(sigma_px, opacity) -> (size, rows)` где `rows` — список строк альфа-значений 0–255:
  - `size == 2*ceil(6*sigma_px) + 2`;
  - угол `rows[0][0] <= 1`;
  - центр `rows[size//2][size//2] == round(255*opacity)` (±1);
  - на краю контента (x = pad/2, y = центр) альфа ≈ половина центра (±2);
  - симметрия: `rows[y][x] == rows[y][size-1-x] == rows[size-1-y][x]`;
  - по строке центра альфа не убывает от 0 до `size//2`;
  - `write_png(path, size, rows)` пишет PNG, который читается обратно: сигнатура, IHDR `size×size`, цвет 6 (RGBA), RGB везде 0.
- [ ] **Step 2:** `python -I tools/test_make_shadows.py` — FAIL (нет модуля).
- [ ] **Step 3: Скрипт.** Профиль края полуплоскости (бесконечный прямоугольник, размытый гауссом), край контента на `pad/2` от внешней кромки:

```python
def edge(d, s):  # d: distance inside the content edge, px (negative outside)
    return 0.5 * (1 + math.erf(d / (s * math.sqrt(2))))
# alpha(x, y) = opacity * edge(min(x, size-1-x) + 0.5 - pad/2, s) * edge(min(y, size-1-y) + 0.5 - pad/2, s)
```

PNG — `zlib` + `struct` (фильтр 0 на строку). `main()` пишет оба уровня в `Sup/Assets/Shadow/` относительно корня репозитория; докстринг — команда запуска и таблица уровней.
- [ ] **Step 4:** тест — PASS; `python -I tools/make-shadows.py` создаёт два файла.
- [ ] **Step 5:** элементы в `Sup.vcxproj`/`.filters`, строка в `CLAUDE.md` (раздел Build, рядом с `make-icons.py`: что рисует, `python -I`, тесты).
- [ ] **Step 6: Commit** — `feat(ui): the layers' shadow, drawn by tools/make-shadows.py (two levels, NineGrid PNGs)`.

### Task 2: Стили слоёв и страница проб с D6

**Files:**
- Create: `Sup/Themes/Layers.xaml`; `Sup/Pages/DesignProbePage.xaml`, `.xaml.h`, `.xaml.cpp`
- Modify: `Sup/App.xaml` (слить `Themes/Layers.xaml` после `Messages.xaml`), `Sup/Pages/SettingsPage.xaml` + `.xaml.cpp` (кнопка `DesignProbeButton` «Design probes» под `ProbeButton`, скрыта при `NDEBUG`, `Frame->Navigate(DesignProbePage::typeid)`), `Sup.vcxproj`/`.filters`

**Interfaces:**
- Consumes: ассеты задачи 1.
- Produces: стили `WaLayer1Style`, `WaLayer2Style` (`TargetType="ContentControl"`): шаблон — `Grid` из `Image` тени (`Stretch="Fill"`, `NineGrid` = pad уровня, `Margin` = `-pad_dip, -pad_dip+dy, -pad_dip, -pad_dip-dy`, где `pad_dip = pad/2.4`, `IsHitTestVisible="False"`) и `ContentPresenter`; `HorizontalContentAlignment`/`VerticalContentAlignment` = `Stretch`. Комментарий в начале файла: почему PNG (нет `DropShadow` в 8.1), почему на чёрном не видно (спека §4), откуда числа.
- Produces: `DesignProbePage` — `Pivot x:Name="Tabs"` с `PivotItem` D1…D6 (D1–D5 пока пустые, заполняют задачи 3–5), строка `FpsText` сверху, счёт кадров из `CompositionTarget::Rendering` раз в секунду (как в `ProbePage`), `Attach()`/`Detach()` на `Loaded`/`Unloaded` и Back — снимают `Rendering`, таймеры и обработчики всех проб. Заголовок файла: что за пробы (спека §8), Debug only, удаляется, когда результаты записаны в спеку; UI thread only.

- [ ] **Step 1: D6.** Пивот «D6»: фон — переключатель из панели приложения «фон» по кругу: `PhoneBackgroundBrush`, `#FF808080`, градиент-«фото» (`LinearGradientBrush` акцент → `#FFE0A030`); на нём три прямоугольника 200×56 с текстом: «1» в `WaLayer1Style`, «2» в `WaLayer2Style`, «2 · NineGrid ÷2.4» — копия стиля 2 с `NineGrid` и `Margin`, делёнными на 2.4 (вторая трактовка `NineGrid`). Под ними `TextBlock` с `DisplayInformation::RawPixelsPerViewPixel` и `ResolutionScale`.
- [ ] **Step 2:** сборка ARM Debug — 0 ошибок; `check_imports` проходит.
- [ ] **Step 3: Commit** — `feat(probe): DesignProbePage (Debug) with D6 - the layers' shadow over black, grey and a picture`.

### Task 3: D1 — параллакс, D2 — лист места и выезд страницы

**Files:**
- Modify: `Sup/Pages/DesignProbePage.xaml`, `.xaml.h`, `.xaml.cpp`
- Create: `Sup/Pages/DesignProbeSheetPage.xaml`, `.xaml.h`, `.xaml.cpp` (D2 — отдельная страница: выезд проверяется только настоящей навигацией); `Sup.vcxproj`/`.filters`

**Interfaces:**
- Consumes: `DesignProbePage::Attach/Detach` (задача 2), `WaLayer2Style`; `App::Seamless(navigate)`, `App::TakeBackdrop()`, `App::BackdropTop()`, `App::GoBackQuietly()` (`Sup/App.xaml.h`: переход без перехода фрейма, прежняя страница картинкой под новой — как полёт имени в сведения).
- Produces: `DesignProbeSheetPage`, параметр навигации — множитель длительности листа `k` (`double`, упакован в `Platform::Object^`).

- [ ] **Step 1: D1.** `ScrollViewer` → `Grid`: «фото» 240 DIP (градиент + крупное имя Light поверх, как в спеке §6.4) и `StackPanel` из 60 строк «подпись над значением» под ним (первая строка начинается на 240). Панель приложения: «режим» по кругу — `off` / `changed` / `changing`; «нагрузка» вкл/выкл.
  - `changed`: в `ViewChanged` — `TranslateTransform.Y` фото = `VerticalOffset·0.5`, `Opacity` = `1 − 0.4·min(1, offset/240)`.
  - `changing`: то же из `ViewChanging` по `e->NextView->VerticalOffset` (8.1 даёт следующий вид заранее — проверить, убирает ли это опоздание на кадр).
  - нагрузка: `DispatcherTimer` 16 мс, в тике занятость потока UI ~8 мс (цикл до `GetTickCount64() + 8`).
  - Строка состояния пробы: режим, нагрузка, сколько раз за секунду пришло событие.
- [ ] **Step 2: D2, пивот.** В `DesignProbePage` пивот «D2»: выбор `k` (1.0 / 1.4 / 1.8, по умолчанию 1.4) и кнопка «открыть» → `App::Seamless([k]{ frame->Navigate(DesignProbeSheetPage::typeid, k); })`.
- [ ] **Step 3: D2, выезд.** `DesignProbeSheetPage`: под содержимым — `Image` с `App::TakeBackdrop()` на `App::BackdropTop()` (прежняя страница остаётся на месте). В `Loaded` одна раскадровка, `ExponentialEase 6 EaseOut`:
  - карта: `TranslateY` 200 → 0 за 350 мс, `Opacity` 0 → 1 переключателем в начале (числа «слайда» спеки §5);
  - лист: `TranslateY` от своей высоты → 0 за `350·k` мс — уезжает из-под нижней кромки и доходит заметно позже карты;
  - строка состояния: `k` и фактическое время до последнего кадра (`Rendering`).
  - Back: лист и карта вниз одной раскадровкой 250 мс `EaseIn` (лист на свою высоту, карта на 200, `Opacity` карты в 0 в конце), затем `App::GoBackQuietly()`.
- [ ] **Step 4: D2, лист.** На той же странице: сетка-«карта» (`Canvas` 2000×2000 из линий через 100 и булавки в центре экрана) в верхней части, лист в `WaLayer2Style` снизу (ручка 35×4 `PhoneMidBrush` сверху по центру, две кнопки, 10 строк «рядом»); лист открыт на 65 % высоты, свёрнут на 35 % (пропорция 2.16, спека §6.7). `ManipulationMode` листа `TranslateY`; в `ManipulationDelta` лист `TranslateY += Δ`, карта `TranslateY += Δ·0.5` (в границах открыт/свёрнут). `ManipulationCompleted`: к ближайшему краю (или по скорости > 0.5 DIP/мс в её сторону) раскадровкой 350 мс, `ExponentialEase 6 EaseOut`, лист и карта одной раскадровкой.
- [ ] **Step 5:** сборка ARM Debug — 0 ошибок.
- [ ] **Step 6: Commit** — `feat(probe): D1 the info page's parallax (ViewChanged / ViewChanging, under load), D2 the location page coming in with its sheet slower than the map, the sheet dragging the map at half`.

### Task 4: D3 — свайп-ответ, D4 — рост панели ввода

**Files:** Modify: `Sup/Pages/DesignProbePage.xaml`, `.xaml.h`, `.xaml.cpp`

- [ ] **Step 1: D3.** Перевёрнутый `ListView` как в S1 (`ScaleY -1` у списка и у каждого контейнера в `ContainerContentChanging`, 200 пузырей). Пузырь: `ManipulationMode="TranslateX,TranslateRailsX,System"` (вертикаль остаётся прокрутке). `ManipulationDelta`: после 5 DIP по X пузырь `TranslateX = min(max(0, x), 90)`, значок ответа слева проявляется `Opacity = x/60`. `ManipulationCompleted`: при x ≥ 60 строка состояния пишет «reply #n», возврат к 0 за 300 мс (`ExponentialEase 6 EaseOut`). Строка состояния — сколько свайпов сработало, сколько раз список прокрутился, пока палец шёл вбок (это и есть провал D3).
- [ ] **Step 2: D4.** Внизу пивота: тот же список и панель ввода (`TextBox` + кнопка «цитата»). «Цитата» вкл: высота панели меняется сразу на +48 DIP (строка цитаты: линия акцента 3 DIP, имя, текст, крестик); затем панель `TranslateY` +48 → 0 и `Clip` строки цитаты от 0 до полной высоты за 250 мс, список поднимается тем же сдвигом. Крестик — обратный путь, текст поля остаётся. Высоту клавиатуры брать из `InputPane::GetForCurrentView()->OccludedRect` (как чат: `OccludedRect.Y`). Проверить при открытой клавиатуре.
- [ ] **Step 3:** сборка ARM Debug — 0 ошибок.
- [ ] **Step 4: Commit** — `feat(probe): D3 swipe-to-reply in the inverted list, D4 the input panel growing a quote over the keyboard`.

### Task 5: D5 — рост миниатюры

**Files:** Modify: `Sup/Pages/DesignProbePage.xaml`, `.xaml.h`, `.xaml.cpp`

- [ ] **Step 1: D5.** Сетка 3×4 миниатюр (`Image` из `Assets/Wa`-картинки, `DecodePixelWidth` 128). Касание: второй `Image` того же источника поверх всей страницы (`Canvas` в корневом `Grid` страницы), поставленный `RenderTransform` (`CompositeTransform`) на место миниатюры по `TransformToVisual`, растёт до экрана за 350 мс (`ExponentialEase 6 EaseOut`), фон чернеет `Opacity` 0→1; касание — обратно за 250 мс `EaseIn` и скрыть. Строка состояния — задержка от касания до первого кадра роста (`Rendering`).
- [ ] **Step 2:** сборка ARM Debug — 0 ошибок.
- [ ] **Step 3: Commit** — `feat(probe): D5 a thumbnail growing to the screen`.

### Task 6: Выбор темы

**Files:**
- Modify: `Sup/Services/Settings.h`, `Settings.cpp` (ключ `ui.theme`), `Sup/App.xaml.cpp` (`App::App`), `Sup/App.xaml` (снять `RequestedTheme="Dark"`, переписать комментарий), `Sup/Pages/SettingsPage.xaml`, `.xaml.cpp`, `.xaml.h`, `Sup/Strings/*/Resources.resw` (5 файлов)

**Interfaces:**
- Produces: `enum class UiTheme { System = 0, Dark = 1, Black = 2, Light = 3 };` в `Settings.h` (namespace `Sup::Services`); `UiTheme Settings::Theme() const` (по умолчанию `Dark` — нынешний вид не меняется без выбора), `void Settings::SetTheme(UiTheme t)`.
- Produces: строки `SupSettingsTheme` (заголовок «оформление»), `SupThemeSystem`, `SupThemeDark`, `SupThemeBlack`, `SupThemeLight`, `SupThemeRestart` («Изменение вступит в силу при следующем запуске Sup.»).

- [ ] **Step 1:** `Settings::Theme`/`SetTheme` по образцу `CallsSeenMs` (число в `LocalSettings`, неизвестное значение → `Dark`).
- [ ] **Step 2:** `App::App()`: до `InitializeComponent()` — `Services::Settings s;` (свой экземпляр, `AppHost` ещё нет), `Dark`/`Black` → `RequestedTheme = ApplicationTheme::Dark`, `Light` → `Light`, `System` — не трогать (система даёт тему телефона). После `InitializeComponent()` при `Black`: `safe_cast<SolidColorBrush^>(Resources->Lookup("WaChromeBrush"))->Color = Colors::Black` — один общий объект кисти, его видят и XAML, и код. Комментарий: почему при запуске (`Application::RequestedTheme` после конструктора бросает исключение; живое переключение требует пересоздать все страницы — не стоит того).
- [ ] **Step 3:** `SettingsPage`: под языком — заголовок `SupSettingsTheme` (`ControlHeaderTextBlockStyle`) и `ComboBox ThemeBox` (4 пункта в порядке enum, тексты из `Localizer`), заполняется в том же месте, что `LanguageBox`, под защитой `_filling`; выбор → `SetTheme` и показать под ним `SupCaptionTextStyle`-строку `SupThemeRestart`, если выбор отличается от темы, с которой запущено приложение.
- [ ] **Step 4:** строки в пяти `Resources.resw` (ru: «оформление», «как в телефоне», «тёмное», «чёрное», «светлое»; en: "theme", "same as phone", "dark", "black", "light"; de/es/tr — перевод). Проверка: `grep -c "SupTheme\|SupSettingsTheme" Sup/Strings/*/Resources.resw` — 6 в каждом.
- [ ] **Step 5:** сборка ARM Debug — 0 ошибок.
- [ ] **Step 6: Commit** — `feat(settings): the theme - same as phone, dark, black, light; taken at launch`.

### Task 7: Кисти по теме

**Files:**
- Modify: `Sup/Themes/Sup.xaml` (словарь `Light` с теми же 30 кистями акцента; комментарий «приложение всегда тёмное» → про две темы), `Sup/Themes/WhatsApp.xaml`, `Sup/Themes/Messages.xaml` (кисти ниже — в `ThemeDictionaries` `Default` и `Light`), `Sup/Pages/CallScreenPage.xaml.cpp:622`

**Interfaces:** Produces: те же ключи `Wa*` (имена не меняются — код ищет их по имени), новая `WaJumpBackdropBrush` для `WaJumpGridStyle.Background`.

Правило: кисть, которая рисуется на фоне страницы или хроме, получает светлое значение; кисть на акценте, на пузыре или на фото — одинаковая в обеих темах и остаётся вне `ThemeDictionaries`.

| Ключ | Default | Light |
|---|---|---|
| `WaSubtleBrush` | `#99FFFFFF` | `#73000000` |
| `WaChromeBrush` | `#FF1F1F1F` | `#FFDDDDDD` |
| `WaInactiveBrush` | `#FF666666` | `#FF999999` |
| `WaPhoneInactiveBrush` | `#33FFFFFF` | `#33000000` |
| `WaDividerBrush` | `#26FFFFFF` | `#26000000` |
| `WaDividerTextBrush` | `#FF999999` | `#FF666666` |
| `WaJumpBackdropBrush` | `#CC000000` | `#CCFFFFFF` |
| `WaMetadataBrush`, `WaWhiteBrush`, `WaPanelBrush`, `WaDark*Accent*` | не меняются (пузырь и акцент) | — |

`WaMetadataBrush` перед этим проверить `grep -rn WaMetadataBrush Sup --include=*.xaml --include=*.cpp`: если хоть одно использование на фоне страницы, а не на пузыре, — завести там `WaSubtleBrush`.

- [ ] **Step 1:** перенести кисти, словарь `Light` в `Sup.xaml`, `WaJumpBackdropBrush`. Внутри словаря темы только литералы (словарь темы ищется сам по себе — комментарий в `Sup.xaml` это уже говорит).
- [ ] **Step 2:** `CallScreenPage.xaml.cpp:622`: страница всегда тёмная, а `Lookup("PhoneChromeBrush")` отдаёт кисть темы приложения — взять фиксированную `#FF1F1F1F` (комментарий почему).
- [ ] **Step 3:** то же для остальных тёмных страниц: `grep -n "Resources->Lookup" Sup/Pages/{CallScreenPage,ChatMediaPage,CropPage,AboutPage,BackgroundPage,SetupPage}.xaml.cpp` — каждую кисть, зависящую от темы, заменить фиксированной.
- [ ] **Step 4:** сборка ARM Debug — 0 ошибок.
- [ ] **Step 5: Commit** — `feat(theme): Wa brushes per theme (dark and light); the always-dark pages keep their own`.

### Task 8: Жёсткие цвета на страницах

**Files:** Modify: `Sup/Pages/LocationPage.xaml`, `ChatInfoPage.xaml`, `ChatPage.xaml`, `Sup/Views/ChatInputPanel.xaml`, `InAppBanner.xaml`, `FavoriteList.xaml`, `AttachPanel.xaml`, `AllContactsList.xaml`, `Sup/Controls/WaInputBox.cpp:128`; что найдёт шаг 1.

- [ ] **Step 1:** список: `grep -rn 'Color="#\|="#[0-9A-Fa-f]\{6,8\}"\|"White"\|"Black"\|Colors::' Sup --include=*.xaml --include=*.cpp | grep -v "Generated Files\|Themes/Sup.xaml"`, минус тёмные страницы (Global Constraints) и цвета на акценте, пузыре, фото, карте.
- [ ] **Step 2:** каждый оставшийся — на `{ThemeResource PhoneForegroundBrush}` / `PhoneMidBrush` / `PhoneLowBrush` / `PhoneChromeBrush` / `PhoneBackgroundBrush` или `Wa*` из задачи 7 по смыслу (белый текст → `PhoneForegroundBrush`, `#99FFFFFF` → `PhoneMidBrush`, `#33FFFFFF` → `PhoneLowBrush`-подобная `WaPhoneInactiveBrush`). `WaInputBox.cpp:128`: фокус — `PhoneForegroundBrush`, без фокуса — `PhoneMidBrush` из `Resources->Lookup`.
- [ ] **Step 3:** повторить grep шага 1 — остались только оправданные (в коммите перечислить, почему).
- [ ] **Step 4:** сборка ARM Debug — 0 ошибок.
- [ ] **Step 5: Commit** — `fix(theme): the pages' fixed whites and blacks follow the theme`.

### Task 9: Документы и передача на телефон

**Files:** Modify: `docs/superpowers/specs/2026-11-13-modern-metro-design.md` (шапка: «Состояние: M0–M1 в коде, ждут телефона»), `CLAUDE.md` (абзац статуса: редизайн начат, `DesignProbePage`, тема при запуске, `Themes/Layers.xaml`)

- [ ] **Step 1:** правки документов; хост-тесты не затронуты, но прогнать `tests/build.cmd` и `ctest` — PASS (ничего в `Data/` не менялось, контроль).
- [ ] **Step 2:** сборка ARM Debug — 0 ошибок.
- [ ] **Step 3: Commit** — `docs: modern Metro M0-M1 - probes D1-D6, the layers, the theme`.
- [ ] **Step 4:** передать автору список проверок на телефоне:
  - D1: бросок и медленное ведение в `off`/`changed`/`changing`, с нагрузкой и без; дрожит ли граница фото и первой строки; кадры.
  - D2: выезд при `k` 1.0 / 1.4 / 1.8 — какой читается как «лист следом за картой», а не как запоздание; нет ли мигания прежней страницы; уход назад. Лист быстро и медленно, отпустить на полпути; расходятся ли булавка и кромка.
  - D3: сколько свайпов сработало, прокручивался ли список при свайпе вбок.
  - D4: при открытой клавиатуре — прыгает ли панель, закрывает ли клавиатура цитату.
  - D5: задержка до первого кадра, плавность роста.
  - D6: какая из двух трактовок `NineGrid` даёт ровную тень; видна ли на чёрном, сером, «фото».
  - Тема: каждая из четырёх после перезапуска; мастер, звонок, просмотр медиа, кадрирование — тёмные в светлой теме; главная, чат, сведения, место, настройки — без белого на белом.
