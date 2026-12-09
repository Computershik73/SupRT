# Интерфейс WhatsApp 2.16 на WinRT 8.1: перенос без Silverlight

Дата: 2026-10-23. Заменяет §8.1–8.6 спецификации
[2026-10-21-suprt-design.md](2026-10-21-suprt-design.md) в части
интерфейса WhatsApp (мастер и Zune остаются как есть). Остальная
спецификация (ядро, потоки, данные, локализация, сборка, правила кода)
действует без изменений.

## 0. Зачем

Этап 3b переносил главную страницу WhatsApp 2.18.370 «как была»: в его
единицах, внутри `WaZoomBox`, со своей строкой вкладок. Вышло две беды:

1. **Не тот интерфейс.** 2.18 — это уже поздний WhatsApp: вкладки
   Chats / Calls / Status с собственной шапкой-иконками вместо пивота,
   круглые аватары. Нужен интерфейс с эталонного снимка (WhatsApp для WP
   2015–2016 годов): «WHATSAPP» с бейджем, обычный пивот
   **chats calls favorites all**, квадратные аватары, пузыри цвета
   акцента с хвостиками, экран звонка с сеткой 3×2, плитки «ATTACH MEDIA».
   Это **WhatsApp 2.16.14** (`C:\Users\yarch\Downloads\whatsapp.xap`,
   `git-info` `v2.16.14-0-g072f0f8`), проверено по его XAML и коду.
2. **Наследие Silverlight в коде.** Перенос «один в один» тащит обходы,
   которые WhatsApp писал из-за ограничений Silverlight: `ZoomBox` и
   `ResolutionHelper` (Silverlight всегда видит экран шириной 480),
   самодельные `LongListMultiSelector`, `TextTrimmingControl`,
   `RichTextBlock : RichTextBox`, пулы панелей, `PopupManager`, подбор
   картинок по папкам `hd`/`wvga`. В WinRT 8.1 всё это есть в платформе.

Цель документа — описать, **как выглядит** интерфейс (2.16 точно) и **из
чего он собран** в WinRT (средства платформы, без слоя совместимости).

## 1. Цели, не-цели, анти-цели

**Цели**

- Вид, раскладка, тексты, значки, анимации — как в WhatsApp 2.16.14 на
  телефоне того же размера. Сознательные отличия: цвет (всегда тёмная
  тема и зелёный Sup, §3.2), эмодзи (шрифт, §6.8), плитки вложений (как
  в новом WhatsApp), нет звонков (§5.7).
- Собрано средствами WinRT 8.1: `Pivot`, `ListView`/`ItemsStackPanel`,
  `SemanticZoom`, `CommandBar`, `MenuFlyout`, `ContentDialog`,
  `ListPickerFlyout`, `BitmapIcon`, `RichTextBlock`, переходы и анимации
  библиотеки тем, MRT для картинок, `ThemeResource` для цветов.
- Масштабирование отдаётся системе: никакого своего зума.
- Быстрый список чатов и сообщений на слабых телефонах (Lumia 520,
  512 МБ): виртуализация, контейнеры без привязок, фазы
  `ContainerContentChanging`.

**Не-цели**

- Функции, которых нет у Sup (ядро) и которые не нужны связанному
  устройству: собственные звонки (VoIP), смена номера, удаление
  аккаунта, резервные копии, WhatsApp Web (QR-сканер), платежи,
  трансляции (broadcast) в v1, статусы-истории.
- Собственная камера, медиа-пикер, редактор фото WhatsApp — их заменяет
  система (`FileOpenPicker` с камерой, «…AndContinue»).
- Альбомная ориентация в v1 (WhatsApp её поддерживал; у нас — только
  портрет, раскладки пишутся так, чтобы её можно было добавить).
- Windows 10 Mobile как отдельная цель (приложение 8.1 там просто
  запускается).

**Анти-цели** (провал, даже если «работает»)

- Свой масштабирующий контейнер, своя система единиц, пересчёт размеров
  в рантайме.
- Перенос Silverlight-кода «как есть» с прослойками совместимости
  (`CompatibilityShims`, обёртки над `ApplicationBar` и т. п.).
- Пользовательские элементы (`UserControl`) и `{Binding}` внутри строк
  длинных списков; синхронный I/O на UI-потоке (правила §7.2 и §12
  основной спецификации).
- Смесь вида 2.16 и 2.18 на одном экране там, где 2.16 своё решение имеет.

## 2. Источники

| Источник | Что берём |
|---|---|
| XAP 2.16.14 (`whatsapp.xap`, расшифрован) | **эталон вида**: настоящий XAML из ресурсов `WhatsApp.dll` (125 файлов; извлекается скриптом, см. §11), PNG `Images/` (445 файлов), строки сателлитных сборок |
| Декомпиляция 2.16 (`..\WhatsAppDecompilated\216`) | поведение, числа, построенные в коде деревья (`ItemControlBase`, `ChatItemControl`, `MessageBubble*`, `MessageViewModel`, `MainPageTitlePanel`, `PageTitlePanel`, `ContactsPage`, `ChatPage`…) |
| Декомпиляция 2.18 (`..\WhatsAppDecompilated`) | только то, чего **нет в 2.16, но есть у Sup** (§7): цитаты, удалённые сообщения, стикеры, закреплённые чаты; и строки `AppResources.resx` (уже импортированы) |
| WhatsAppUWP | только вид мастера и Zune (без изменений) |
| SDK WP 8.1 (`Windows Phone Kits\8.1`) | `Windows.winmd` — наличие API; `Include\abi\Xaml\Design\themeresources.xaml`, `generic.xaml` — ключи и шаблоны темы |
| Microsoft: руководство по переносу WP Silverlight → WinRT 8 | правило ×0.8, таблицы соответствий, `SemanticZoom` вместо `LongListSelector` (ссылки в «Источниках») |

Правило споров: **вид — 2.16; устройство — WinRT; данные — Sup.**

## 3. Принципы переноса

### 3.1 Единицы: ×0.8 один раз, без зума

Silverlight на телефоне всегда видит экран шириной 480 единиц. WhatsApp
на больших экранах дополнительно сжимал страницу своим `ZoomBox`
(`ResolutionHelper.ZoomMultiplier`: 0.93 от диагонали² > 19.5,
0.78 от > 29.5), чтобы туда помещалось больше. WinRT 8.1 делает это сам:
ширина экрана в эффективных пикселях зависит от телефона (384…~600; 400
у 4–5", 450 у Lumia 1520), и элемент фиксированного размера имеет
примерно постоянный физический размер. Microsoft прямо даёт правило
переноса: **все размеры из разметки Silverlight умножаются на 0.8**
(480 → 384, наименьшая ширина WinRT).

Поэтому:

- `WaZoomBox`, `Data/wazoom`, `ResolutionHelper`, `ZoomMultiplier`,
  `PageTitlePanel.Modes` — **удаляются**. Множитель зума WhatsApp
  считается равным 1.
- Каждое число WhatsApp (размер, поле, кегль, точки полигона) переносится
  **один раз** умноженным на 0.8, без округления (так делает Microsoft:
  9.6, 19.2, 54.4).
- Если у темы WinRT есть ключ с тем же значением — берётся ключ темы, а
  не число. Тема WinRT 8.1 для телефона — это и есть тема Silverlight 8.0
  ×0.8 (сверено по `themeresources.xaml` обоих SDK):

| Silverlight 8.0 | ×0.8 | WinRT 8.1 |
|---|---|---|
| `PhoneFontSizeSmall` 18.667 | 14.93 | — (`WaFontSizeSmall`) |
| `PhoneFontSizeNormal` 20 | 16 | `TextStyleMediumFontSize` 16 |
| `PhoneFontSizeMedium` 22.667 | 18.13 | `TextStyleLargeFontSize` 18.14 |
| `PhoneFontSizeMediumLarge` 25.333 | 20.27 | `ContentControlFontSize` 20.26 |
| `PhoneFontSizeLarge` 32 | 25.6 | `TextStyleExtraLargeFontSize` 25.5 |
| `PhoneFontSizeExtraLarge` 42.667 | 34.13 | `TextStyleExtraExtraLargeFontSize` 34.14 |
| `PhoneFontSizeExtraExtraLarge` 72 | 57.6 | `PivotHeaderItemFontSize` 57 |
| поле страницы 24 | 19.2 | `PivotItemMargin` 19 (слева) |
| `PhoneMargin` 12 | 9.6 | — |
| `PhoneBorderThickness` 3 | 2.4 | `PhoneBorderThickness` 2.5 |

- Числа живут в XAML (`Themes/WhatsApp.xaml`: стили, шаблоны и
  именованные `x:Double`/`Thickness` там, где число повторяется). В C++
  размеров нет: код заполняет части шаблонов, а не задаёт им размеры.
- Ширины «доля экрана» (пузырь — 0.75 ширины, плитки вложений) — через
  `Grid` со звёздочками, а не константой от 480.

### 3.2 Цвета и тема

**Решено (В1): тема всегда тёмная, акцент — зелёный Sup `#086458`**, как
на этапе 2 (основная спец. §8.2): `Application.RequestedTheme="Dark"`,
кисти SDK, построенные из `SystemColorControlAccentColor`, переопределены
поимённо в `Themes/Sup.xaml` (уже так). WhatsApp 2.16 брал акцент и тему
телефона — это единственное сознательное отличие от него по цвету.

- Цвета — `ThemeResource` тёмной темы: `PhoneAccentBrush` (переопределён
  на зелёный Sup), `PhoneForegroundBrush`, `PhoneBackgroundBrush`,
  `PhoneChromeBrush` (#1F1F1F), `PhoneMidBrush` (#99FFFFFF =
  `PhoneSubtleBrush` Silverlight), `PhoneDisabledBrush`.
- Производные цвета WhatsApp (`UIUtils`) при постоянном акценте —
  постоянные, `SolidColorBrush` в `Themes/WhatsApp.xaml` (по формулам
  WhatsApp, каналы с отбрасыванием дробной части, как его `(byte)`):

| Ключ | Формула WhatsApp | Значение | Где |
|---|---|---|---|
| `WaDarkAccentBrush` | акцент × 0.65 | `#054139` | исходящий пузырь |
| `WaDarkerAccentBrush` | акцент × 0.3 | `#021E1A` | найденное сообщение (поиск) |
| `WaDarkAccentMetadataBrush` | `WaDarkAccent`, альфа 165 | `#A5054139` | подвал «в цвет акцента» |
| `WaMetadataBrush` | белый, альфа 153 | `#99FFFFFF` | время, автор в пузыре |
| `WaInactiveBrush` | 102,102,102 | `#FF666666` | неактивное (`UIUtils.InactiveBrush`) |
| `WaPhoneInactiveBrush` | `PhoneInactiveBrush` тёмной темы | `#33FFFFFF` | полоса категорий эмодзи (§6.5) — это другая кисть, не `UIUtils.InactiveBrush` |

  Комментарий над ними называет формулу: при смене акцента Sup они
  пересчитываются вручную.

### 3.3 Картинки: MRT вместо `AssetStore`

WhatsApp выбирал картинку сам: папка `hd` или `wvga` по разрешению и
`dark`/`light`/`notheme` по теме (`AssetStore.LoadAsset`), белые значки
перекрашивал в рантайме (`IconUtils.CreateColorIcon`). В WinRT:

- **Масштаб — квалификаторы MRT.** Файл кладётся как
  `Assets/Wa/<путь>/<имя>.scale-240.png` (из `hd`); в XAML пишется
  `ms-appx:///Assets/Wa/<путь>/<имя>.png`. MRT берёт файл масштаба
  ресурсов устройства или ближайший больший. `wvga` не берётся: масштаба
  100 у телефонов 8.1 нет (WVGA — 120, проба S3, §12.1), и `scale-100`
  был бы только лишним весом пакета (решено 2026-10-24). Размер элемента
  в XAML — размер WhatsApp ×0.8; картинка масштабируется в него.
- **Значки панели приложения.** PNG панели Silverlight — 48×48 с
  рисунком ~26×26 посередине и без круга (круг рисовала система). В
  `AppBarButton` 8.1 значок занимает поле внутри круга 38.5; PNG
  WhatsApp кладётся туда через `BitmapIcon` так, чтобы рисунок был того
  же размера, что у системных значков, — если поля PNG мешают, скрипт
  импорта обрезает их (проверяется на U1 рядом с `SymbolIcon`).
- **Перекраска — `BitmapIcon`**: рисует альфу PNG цветом `Foreground`
  (так Microsoft советует переносить `OpacityMask`/перекрашенные
  значки). Поэтому `dark`/`light`-варианты белых значков не нужны: один
  файл, цвет из темы. Цветные картинки (синие галочки, зелёный и синий
  микрофон, аватары по умолчанию) — `Image` как есть.
- **Тема у картинок** не нужна: тема всегда тёмная (В1), импортируются
  только `dark` и `notheme`.
- Значки панели приложения — `AppBarButton` с `BitmapIcon` из тех же
  PNG WhatsApp (не `SymbolIcon`): вид как в 2.16.
- Импорт — скрипт `tools/import-wa-assets.py`: из XAP 2.16 берёт только
  файлы из своего списка, раскладывает с квалификаторами, пишет таблицу
  «путь WhatsApp → путь SupRT». Текущие 29 PNG из 2.18 заменяются.
- Фото (аватары, превью) — `BitmapImage` с `DecodePixelWidth` под размер
  на экране (в физических пикселях: размер DIP × `RawPixelsPerViewPixel`),
  декодирование не на UI-потоке (`SetSourceAsync`).

### 3.4 Контролы, построенные в коде

WhatsApp строил строки списков и пузыри кодом (`new Grid`, `new TextBlock`…)
и заполнял их из модели. Это не наследие, а правильная идея для длинных
списков, и она остаётся, но в форме WinRT (как уже сделан
`ChatItemControl`):

- **Шаблонный `Control`** (`ref class sealed : Control`) + неявный стиль
  с шаблоном в `Themes/WhatsApp.xaml` (шаблон из `Generic.xaml` не видит
  ресурсов приложения). Числа и раскладка — в шаблоне, код находит
  именованные части в `OnApplyTemplate` и заполняет их.
- Элемент модели поднимает один `PropertyChanged("")`; контрол
  перерисовывает все части за один проход. Внутри строк списков нет
  `{Binding}` и нет `UserControl`.
- Части, нужные редко (метка «архив», «без звука», заголовок группы в
  пузыре), создаются шаблоном свёрнутыми (`Visibility="Collapsed"`) — не
  кодом по требованию: в WinRT свёрнутый элемент почти бесплатен, а
  шаблон остаётся читаемым.
- `CacheMode="BitmapCache"` не ставится по умолчанию (WhatsApp ставил его
  везде ради Silverlight); только элементам, которые анимируются
  трансформацией дольше кадра, и только если профилировщик это подтвердит.

### 3.5 Движение

Анимации WhatsApp делятся на две группы:

- **Есть в библиотеке тем WinRT** — берётся библиотека: переходы страниц
  (`NavigationThemeTransition` с `ContinuumNavigationTransitionInfo` —
  заголовок чата «влетает» из строки списка, `CommonNavigationTransitionInfo`
  с `IsStaggeringEnabled` — «турникет», `SlideNavigationTransitionInfo`
  — страницы сведений «снизу»), наклон по нажатию (в шаблонах 8.1),
  появление элементов (`EntranceThemeTransition`,
  `AddDeleteThemeTransition`), всплывающие (`PopupThemeTransition`).
  Таблица `PageTransitionAnimation` 2.16 → §4.
- **Свои у WhatsApp** (запись голосового: панель уезжает, мигающий
  микрофон; разворот фото профиля; баннер уведомления в приложении;
  смена подзаголовка строки при «печатает…») — раскадровки в XAML
  шаблонов, только по `RenderTransform`/`Opacity`/`Projection`
  (независимые анимации, идут вне UI-потока). Длительности и кривые —
  WhatsApp, расстояния ×0.8.

### 3.6 Потоки и модели

WhatsApp ходил в свою базу с UI (`MessagesContext.Run`), подписывался
через Rx (`ObserveOnDispatcher`) и держал `AppState.Worker`. В SupRT
это уже решено основной спецификацией (§7.2, §7.3): `Reader` на своём
потоке, данные на UI по значению, модели `ChatListModel`/`MessageModel`,
`ControlClient` — только UI. Логика вида, которая у WhatsApp жила в
`*ViewModel` (кто показывает хвост, отступы группировки, какой значок
статуса, текст превью), переносится **чистыми функциями в `Data/`**
с хост-тестами на примерах из 2.16, а не классами-моделями WhatsApp.

## 4. Наследие Silverlight → WinRT

| WhatsApp 2.16 | Почему было | SupRT |
|---|---|---|
| `ZoomBox`, `ResolutionHelper`, `PageTitlePanel.Mode`, `ZoomedPivotHeaderMargin` | экран Silverlight всегда 480 | удаляется; ×0.8 (§3.1) |
| `AssetStore`, `WaIcons`, `IconUtils.CreateColorIcon` | подбор `hd`/`wvga`, перекраска | MRT + `BitmapIcon` (§3.3) |
| `UIUtils` (кисти, шрифты) | ресурсы темы из кода | `ThemeResource` + постоянные кисти `Wa*` (§3.2) |
| `LongListSelector` + `CompatibilityShims/*` | WP7/WP8 совместимость | `ListView` + `ItemsStackPanel` |
| `LongListSelector` с группами, `JumpListHeader`, плитки-буквы | jump list | `SemanticZoom` + `ListView` + `CollectionViewSource`(`IsSourceGrouped`), `JumpListItemBackgroundConverter`/`ForegroundConverter` (в 8.1 они есть) |
| `LongListMultiSelector`, `LongListMultiSelectorItem` (613 + 322 строки) | нет мультивыбора в SL | `ListView.SelectionMode="Multiple"`: у телефона 8.1 флажки с выездом встроены в шаблон `ListViewItem` |
| `InvertedLongListMultiSelector`, `ApplyInversionWorkaround` | прилипание к низу | перевёрнутый `ListView` (§6.1), проба S1 |
| `MessageViewPanel.Get/Save` (пул панелей по типам) | один шаблон у LLS | один шаблон пузыря + вид типа внутри (§6.2) |
| `RichTextBlock : RichTextBox`, `HyperTextBlock` | в SL нет `RichTextBlock` | WinRT `RichTextBlock` + `Run`/`Bold`/`Italic`/`Hyperlink` (у `Hyperlink` 8.1 есть `Click`) |
| `TextTrimmingControl`, `WATextTrimming` | в SL WP нет `CharacterEllipsis` | `TextTrimming="CharacterEllipsis"` |
| `AdaptiveTextBlock` (уменьшает кегль, пока не влезет) | нет авторазмера | `Viewbox StretchDirection="DownOnly"` |
| `ToCapsConverter`, `ToLowerConverter`, `PivotHeaderConverter` (пробел для zh) | привязки к строкам | регистр — при выдаче строки (`Localizer::GetUpper/GetLower`); пробел для китайского не нужен (языков zh нет) |
| `shell:ApplicationBar`, `AppBarWrapper`, `LocalizableAppBarMenuItem` | панель не привязывается | `CommandBar` в `Page.BottomAppBar`; свои наборы кнопок — несколько `CommandBar` в ресурсах страницы, меняются присваиванием; подписи — `Loc.Key` |
| `toolkit:ContextMenu`, `ConversationToContextMenuConverter`, `MessageMenu` | — | `MenuFlyout` по `Holding` (`ShowAt(element)`), пункты строятся кодом при открытии |
| `toolkit:ListPicker`, `ListPickerPage`, `ClearChatHistoryPicker` | — | `ListPickerFlyout` (полноэкранный выбор телефона 8.1) |
| `MessageBoxControl`, `MessageBox.Show` | — | `ContentDialog` (вид приложения) или `MessageDialog` (системный) |
| `PopupManager` (+ подписка на «назад») | попапы над страницей | `Flyout`/`ContentDialog`; редкий свой `Popup` — с `PopupThemeTransition`, «назад» через общий маршрутизатор |
| `BackKeyBroker`, `OnBackKeyPress` | — | один маршрутизатор `HardwareButtons::BackPressed` в `NavigationHelper`: открытая панель → закрыть, иначе назад (с U3, где появляются панели ввода; до него страницы подписываются сами, как `SettingsPage`, а главная закрывает алфавит favorites/all) |
| `SysTrayHelper`, `GlobalProgressIndicator` | `SystemTray` | `StatusBar` + `StatusBarProgressIndicator` (основная спец. §7.5) |
| `toolkit:TiltEffect` | — | встроено в шаблоны 8.1 (`PointerDownThemeAnimation`); своим контролам — те же состояния |
| `toolkit:TransitionService`, `PageTransitionAnimation` (14 видов), `WaAnimations` | — | `Turnstile*` → `CommonNavigationTransitionInfo`; `Continuum*` → `ContinuumNavigationTransitionInfo` (`IsEntranceElement`/`ExitElement`); `SlideUpFadeIn`/`SlideDownFadeOut` → `SlideNavigationTransitionInfo`; `Fade*` → `ContentThemeTransition`; `Swivel*` (только диалоги) → `PopupThemeTransition` |
| `PageWrapper`, `NavUtils`, URI-навигация с параметрами | — | `Frame::Navigate(TypeName, String^ jid)` (основная спец. §7.4) |
| `Localizable`, `AppResources` | — | `Loc.Key`, `Localizer` (без изменений) |
| `ZoomableImageFrame` (659 строк), `ImageViewControl` | нет масштабирования | `ScrollViewer ZoomMode="Enabled"` вокруг `Image` |
| `ImageSlideViewControl`, `PivotWithPreview` | листание | `FlipView` |
| `CameraPage`, `VideoRecorderPage`, `MediaPickerPage`, `MediaMultiSelector`, `ImageEditPage` | своя камера и галерея | `FileOpenPicker.PickSingleFileAndContinue` / `PickMultipleFilesAndContinue` (системный выбор фото с камерой) |
| `MapControl`/`Wp7Map`/`Wp8Map` | — | `Windows.UI.Xaml.Controls.Maps.MapControl` (позже) |
| `Emoji` спрайты + `InlineUIContainer` на каждый символ | в SL нет цветного шрифта | цветной шрифт COLR в пакете (§6.8, В2) |
| `TextOptions.DisplayColorEmoji` | — | `IsColorFontEnabled` |
| `DataTemplateSelector` своего | — | не нужен (§6.2) |

## 5. Экраны

Для каждого: источник (2.16, если не сказано иное), как собран в WinRT,
этап (§11). Все страницы — `Page`, `StatusBar` виден (кроме мастера и
Zune), фон — `PhoneBackgroundBrush`.

### 5.1 Заголовки страниц (`PageTitlePanel`)

WhatsApp: маленький заголовок (`SmallTitle`, заглавными, 23, Medium,
отступ −12) и под ним большой (`LargeTitle`, строчными, SemiLight 54,
поля −2,−7,0,28) или подзаголовок (22, `PhoneTextSubtleStyle`); поля
24,12,0,0.

SupRT: контрол **`WaPageTitle`** (шаблонный, без режимов зума):
`SmallTitle` 18.4 Medium, `LargeTitle` SemiLight 43.2, подзаголовок
17.6 `PhoneMidBrush`, поля 19.2,9.6,0,0. На страницах с пивотом
маленький заголовок кладётся в `Pivot.Title` через `Pivot.TitleTemplate`
(WinRT-пивот сам ставит его над вкладками), заголовки вкладок —
`Pivot.HeaderTemplate`: `TextBlock` SemiLight **43.2** (WhatsApp заменял
шаблон заголовка пивота на 54, `App.xaml`).

### 5.2 Главная, вид Metro (`ContactsPage`)

- `Pivot`, заголовок — **`MainPageTitlePanel`**: «WHATSAPP» + значок
  `title-msg.png` (20×20 → 16, цвет акцента) + число непрочитанных чатов
  (SemiBold 20 → 16, акцент). Число — из `ChatListModel` (событие
  изменения), не своим запросом к базе, как делал WhatsApp. Значок
  `title-phone.png` с числом пропущенных звонков (поле 12 → 9.6, гаснет
  за 0.35 с при открытии calls) — только когда появятся звонки (В3).
- Вкладки по порядку: **chats**, **favorites**, **all**. Строчными, как в
  2.16. Пивот **не** поднимается: −15 в `contactspage.xaml` возмещал то,
  что заголовок WhatsApp стоял вне пивота над системным; пивот WinRT
  держит заголовок сам, с системным расстоянием до вкладок (как мастер
  Metro и приложения телефона) — поднятый на −12, он прижимал вкладки к
  «WHATSAPP». **calls** скрыта (В3): у WhatsApp
  2.16 её тоже не было при выключенных звонках
  (`UpdateForVoipCapability` вставляет её вторым пунктом, только если
  `Settings.VoipEnabled`) — так же она появится у SupRT, когда ядро
  начнёт хранить звонки.
- **chats** — `ChatListPanel` (общий с Zune): `ListView` +
  `ItemsStackPanel`, строка — `ChatItemControl` (§5.3), поля строки
  0,0,24,24 → 0,0,19.2,19.2 (слева поле даёт `PivotItem`); подвала
  нет: «bottom buffer» 24,24,24,88 WhatsApp держал последнюю строку над
  полупрозрачной панелью Silverlight, лежавшей поверх страницы, а
  `CommandBar` WinRT сам отнимает своё место у страницы — буфер был
  пустой полосой в конце списка (то же у подвалов favorites и all);
  пустой список — подсказка
  WhatsApp (`StartNewChatHelpText`). Множественный выбор —
  `SelectionMode="Multiple"`, вход по пункту меню/удержанию, панель
  «архив / удалить» (`SelectedChatsMenu`) — **ждёт команд ядра**: в
  `Shared/wire/protocol.h` нет `Archive`, `DeleteChat`, `Mute`, `Pin`,
  `MarkUnread`; до них из меню строки работает только «прочитано»
  (`MarkRead`), остальные пункты видны и выключены; страница архива —
  тогда же.
- **calls** (когда появится) — `CallHistoryList`: `ListView`, строка
  `CallLogItemControl` (2.16), меню «удалить». В v1 не делается.
- **favorites** — `FavoriteList`: контакты WhatsApp (таблица `contacts`
  Sup); меньше 30 — плоский список (`FavoriteList.cs`), иначе группы по
  первой букве системной `CharacterGroupings` (WhatsApp брал их у системы
  же, `CharGroupingFromSystem`; имя без группы — «🌐»), `SemanticZoom`: развёрнутый вид —
  `ListView` с `GroupStyle` (плитка-буква: квадрат 68 → 54.4 цвета
  акцента, буква SemiLight 48 → 38.4 белым), строка — `UserItemControl`
  (§5.3); свёрнутый — алфавит **как системный jump list телефона**
  (список приложений «Пуска», «Люди»): 4 плитки в ряд на всю ширину, поля
  19.2, промежуток 9.6, буква Segoe WP 38.4 внизу слева, пустые буквы на
  `#1F1F1F` (`JumpListItem*Converter` и их кисти `JumpListDefault*`),
  «🌐» без цвета — стиль `WaJumpGridStyle`, размер плитки от ширины
  экрана — `Views/JumpGrid` (у `ItemsWrapGrid` ширина элемента только
  числом). Плитки 54.4 у левого края (как было) — это LongListSelector
  Silverlight, который размерял jump list сам. Подвал: «пригласить друзей» (выключено) и число контактов
  (`NumOfFavsPlural`, `PhoneTextGroupHeaderStyle`: SemiLight 32 → 25.5,
  subtle).
- **all** — адресная книга телефона: `ContactManager::RequestStoreAsync`
  → `FindContactsAsync` (возможность `contacts` в манифесте), тот же
  `SemanticZoom`, плитка-буква 62 → 49.6, строка: фото 62 → 49.6 и имя
  SemiLight `PhoneFontSizeLarge` → 25.6. Касание — карточка контакта
  (если есть в WhatsApp — чат). Пустая книга — текст
  `SupMainNoPhoneContacts` (у WhatsApp вкладка оставалась пустой и
  читалась как «ещё грузится»; книга эмулятора пуста). favorites — это
  контакты WhatsApp, all — вся книга телефона: так в 2.16.
- Панели приложения по вкладкам (из `contactspage.xaml` и
  `ContactsPage.cs`) — **наборы команд одной `CommandBar` страницы**, а
  не свои панели: WP8.1 перестаёт показывать панель совсем, если
  `Page.BottomAppBar` дважды подряд получает новую `CommandBar`, пока
  страница выходит на экран (проверено на эмуляторе; так делала главная
  из `OnNavigatedTo` и `Loaded`). Способ Silverlight — менять
  `ApplicationBar` целиком, как `ContactsPage` 2.16, — не переносится.
  chats — поиск, новый чат, новая группа + меню
  (рассылки*, архив, настройки); выбор чатов — архив, удалить;
  favorites — поиск + обновить, настройки; all — добавить контакт, поиск + настройки.
  (* — неактивны, пока нет функции.) Значки — PNG WhatsApp (`search.png`,
  `add.png`, `newgroup.png`…).
- **Вход.** Из мастера и при возврате с других страниц — турникет
  фрейма (`CommonNavigationTransitionInfo`, `IsStaggeringEnabled`), строки
  chats/favorites/all помечены `IsStaggerElement` и поворачиваются по
  очереди. При запуске приложения турникет фрейма не виден (первая
  страница появляется без перехода, а что бы ни началось при запуске,
  идёт под заставкой, которая держится ещё 0.3–0.5 с после готовой
  страницы), поэтому вход свой, по `SplashScreen.Dismissed`
  (`App::WhenSplashGone`): «перо» турникета телефона —
  `Motion::AddTurnstileIn`, поворот вокруг левого края экрана
  (`PlaneProjection.RotationY` −80 → 0 за 0.35 с, `ExponentialEase` 6):
  пивот целиком, затем строки на экране (или подсказка пустого списка)
  через 0.04 с каждая, когда ядро отдаст чаты; проекции снимаются по
  окончании. Проекция на панели заголовков пивота (часть `Header`)
  ломает раскладку заголовков — только пивот целиком. Zune — свой
  влёт справа (WP7-панорама), тоже после заставки.
- Меню строки чата (`ConversationToContextMenuConverter`): прочитано /
  не прочитано, архив / из архива, удалить, сведения о группе / о
  контакте, выйти из группы, создать контакт / добавить к существующему
  (последние два — `ContactManager`/`ContactPicker`, позже).

### 5.3 Строки списков

**`ChatItemControl`** (переделывается из нынешнего; 2.16 `ItemControlBase` +
`ChatItemControl` + `ChatItemViewModel`), все числа ×0.8:

- аватар **квадратный** 68 → 54.4 на `PhoneChromeBrush`, справа поле
  18 → 14.4; фото — `Stretch="UniformToFill"`; у рассылки — 48 → 38.4
  на акценте;
- имя — SemiLight `PhoneFontSizeLarge` → 25.6, без переноса, многоточие;
  поля −12,−6 (у WhatsApp −12 компенсирует внутренний отступ его
  `RichTextBox`; у `TextBlock` его нет → 0,−4.8);
- время — `PhoneFontSizeSmall` → 14.93, поля 18,0,0,4 → 14.4,0,0,3.2,
  справа внизу строки имени;
- второй ряд (высота ≤ 28 → 22.4): автор «Имя: » (20 → 16) или значок
  статуса (25×18 → 20×14.4: часы / галочка / две / синие / ошибка),
  значок медиа (24 → 19.2 в высоту), превью (`PhoneFontSizeNormal` → 16),
  «без звука» (24 → 19.2, поле слева 12 → 9.6), метка «АРХИВ» (рамка 2,
  SemiBold 14 → 11.2), число непрочитанных (20 → 16, акцент, поле 18 → 14.4);
- **подсветка** (`ShouldHighlight`: чат не прочитан или кто-то
  «печатает…»): превью, автор, значки — акцент, иначе `PhoneMidBrush`;
  «печатает…» — SemiBold, смена подзаголовка — затухание 200 мс и
  появление 200 мс;
- «закреплён» (нет в 2.16, есть у Sup) — значок 2.18 в том же ряду,
  что «без звука» (§7);
- недоступный чат (группа, где мы не участник, при выборе получателей) —
  прозрачность 0.65.

**`UserItemControl`** (избранное, участники группы): тот же каркас — фото
54.4, имя 25.6, ниже статус (`PhoneMidBrush`, 16).

**`CallLogItemControl`** (журнал, когда появятся звонки): фото, имя,
значок направления, время — по `CallLogItemControl.cs`/`CallLogItemTitleBlock.cs` 2.16.

### 5.4 Главная, вид Zune

> Убран 2026-11-10 (§16): главная одна — Metro. Ниже — как было.

Без изменений по виду (WhatsAppUWP: `SupTitle`, пивот «чаты»/«контакты»).
Списки — те же `ChatListPanel`/`ChatItemControl`, теперь без
`WaZoomBox`: строки одинаковы в обоих видах.

### 5.5 Чат (`ChatPage`)

Страница — `NavigationCacheMode::Required`, один экземпляр на все чаты
(основная спец. §7.4). Строка состояния прозрачная поверх обоев
(у WhatsApp `SystemTray.Opacity="0.0"`; в WinRT —
`StatusBar::BackgroundOpacity = 0` в `Loaded` страницы, как требует
основная спец. §7.5). Сверху вниз (`chatpage.xaml`):

- **обои** (`WallpaperPanel`) на всю страницу с затемнением сверху
  (150 → 120, #99000000 → 0) и снизу (200 → 160); без обоев — фон темы.
  Обои — позже (настройка чата);
- **заголовок** (`TopBanner`, ≤ 60 → 48): имя чата Medium
  `PhoneFontSizeMedium` → 18.13 (поля −12,4 → 0,3.2) и подзаголовок
  (20 → 16: «в сети», «был(а)…», «печатает…», участники группы). Касание —
  сведения о чате. Появление — континуум: в WinRT заголовок помечается
  `ContinuumNavigationTransitionInfo.IsEntranceElement`, а строка списка
  чатов — `ExitElement` (вместо своей раскадровки `ChatTitleContinuumIn`);
- **список сообщений** (§6);
- **поле ввода** (`ChatInputPanel`, §6.4) или полоса «только чтение»
  (акцент, мин. 92 → 73.6, текст 24 → 19.2, поля 24,12,24,24 → ×0.8);
- **панель приложения**: отправить (неактивна, пока поле пусто),
  вложение ↔ клавиатура, эмодзи ↔ клавиатура (значки `sendmsg.png`,
  `sendmsg_disabled.png`, `attachment.png`, `emoji.png`, `keyboard.png`);
  в меню — сведения, медиа, поиск, очистить, отправить по почте* и т. д.
  по `ChatPage.cs`; при выборе сообщений — переслать, копировать, удалить.

### 5.6 Сведения о контакте и группе

Подробно (для этапа U4) — [2026-10-24-u4-info-design.md](2026-10-24-u4-info-design.md);
ниже — набросок.

- **`ContactInfoPage`**: маленький заголовок — имя заглавными; пивот
  **профиль / медиа** (третья вкладка 2.16, «звонки», — с появлением
  звонков, В3). Профиль
  (`ContactInfoTabView`): фото 200 → 160 (касание — фото на всю ширину с
  анимацией масштаба 0.41666 → 1 за 0.3 с, `ExponentialEase` 6),
  номера WhatsApp (36 → 28.8, кнопка «написать» — круглая кнопка 42 →
  33.6), статус, затем `ChatInfoTabHeader`: избранные сообщения, общие
  группы, свои уведомления*, без звука, сохранять медиа*, шифрование —
  каждый пункт: заголовок `PhoneTextExtraLargeStyle` и состояние
  `PhoneTextLargeStyle` `PhoneMidBrush`; ниже — действия адресной книги.
  Переход: `SlideNavigationTransitionInfo`.
- **`GroupInfoPage`**: пивот **сведения / медиа**: фото группы, тема,
  `ChatInfoTabHeader`, участники (`UserItemControl`), «добавить
  участника», «создана …», выйти / удалить.
- **Медиа** (`MediaTabView`, `ChatMediaPage`): сетка превью
  (`GridView` + `ItemsWrapGrid`), касание — просмотр.
- **Просмотр фото** (`ViewPicturePage`): `FlipView` по медиа чата,
  каждое фото — `ScrollViewer` с `ZoomMode`.

### 5.7 Экран звонка (`CallScreenPage`) — не в v1

**Не делается, пока ядро не принимает события звонков (В3).** Вид
записан здесь, чтобы не искать его заново. Вид — `callscreenpage.xaml` 2.16: фото контакта на всю верхнюю часть
(строка 555 → 444) с градиентом снизу; слева сверху значок WhatsApp и
«WHATSAPP CALL» SemiBold; внизу фото — состояние и длительность
(`PhoneFontSizeMediumLarge` → 20.26, SemiBold, акцент), имя
`PhoneTextTitle1Style` 88 → 70.4 с переносом (≤ 240 → 192), номер; под
фото — сетка кнопок с промежутком 6 → 4.8: ряд 94 → 75.2 —
**speaker / mute / bluetooth**, ряд 94 → 75.2 — **end call** (на две
колонки, акцент) / **message**; у входящего — сетка 84 → 67.2:
ответить / отклонить, ответить сообщением. Значки — `speaker.png`,
`mute.png`, `bluetooth.png`… Связанному устройству без VoIP-движка
подойдёт только вариант входящего: «отклонить» и «ответить сообщением».

### 5.8 Остальные страницы

| Страница 2.16 | Что | Этап |
|---|---|---|
| `SettingsPage` + `pages/settings/*` | заголовок «WHATSAPP / настройки», список пунктов «заголовок 25.6 + описание `PhoneMidBrush`»: профиль, учётная запись (только «выйти»), чаты (без звонков — `ChatSettingsTitleLowerCase`, а не `ChatsAndCallsSettingsTitle`), уведомления, контакты, о программе (с атрибуцией Twemoji); плюс свои пункты Sup (язык, вид главной) | U5 |
| `ProfilePage` | своё фото, имя, статус | U5 |
| `ChatSearchPage` | поиск по чатам и сообщениям: строки `ChatItemControl` с подсветкой найденного (`InlineFormatting.Accent` → `Run` цвета акцента) | U5 |
| `ArchivedChatsPage` | тот же `ChatListPanel` по архиву | U2 |
| `StarredMessagesPage` | пузыри в режиме «избранное» (`IsForStarredMessagesView`: все слева, автор и дата сверху) | U5 |
| `MessageDetailPage` | пузырь + «доставлено / прочитано» по участникам | U5 |
| `JidItemPickerPage`, `PhoneContactPickerPage` | выбор получателя (новый чат, пересылка) | U3 |
| `GroupCreationPage`, `EditParticipantsPage`, `ChangeSubjectPage` | группы | позже |
| `InAppNotificationPanel` / `InAppToast` | баннер о сообщении в другом чате, пока приложение открыто: сверху, поворот `RotationX` −75 → 0 за 0.5 с, уход по таймеру или смахиванием; в WinRT — `Popup` над `Frame` с той же раскадровкой | U3 |

## 6. Чат: список сообщений и пузыри

### 6.1 Список

WhatsApp 2.16 держал сообщения в **перевёрнутом** списке:
`LongListSelector` с `ScaleY=-1` и каждый элемент с `ScaleY=-1`,
новые — в начале коллекции. Так «низ» чата — это начало списка: новое
сообщение не сдвигает видимое, старые подгружаются у «конца».

В WinRT 8.1 нет `KeepLastItemInView` (это Windows 10 1607), поэтому тот
же приём — основной вариант SupRT:

- `ListView` с `RenderTransform` `ScaleY=-1`, `ItemContainerStyle` с
  `ScaleY=-1` у контейнера; модель — новые первыми (`MessageModel`
  отдаёт окно Sup в обратном порядке);
- `ItemsStackPanel.ItemsUpdatingScrollMode`: пока пользователь у низа
  (смещение ≈ 0) — `KeepScrollOffset` (новое сообщение сразу видно),
  отъехал — `KeepItemsInView` (чтение не дёргается); переключение в
  `ScrollViewer::ViewChanged`;
- подгрузка старых — у конца списка (визуальный верх) по `ViewChanged`
  → `MessageModel::LoadOlder()`; индикатор загрузки — `ListView.Footer`;
- переходы контейнеров (`ItemContainerTransitions`) — свои или пустые:
  `AddDeleteThemeTransition` под переворотом едет не туда;
- «к непрочитанным»/«к сообщению» — `ScrollIntoView(item, Leading)`.

**Проба S1** (§12) до основной работы: переключение режима учитывается,
`MenuFlyout` встаёт у нужного пузыря, флажки `SelectionMode="Multiple"`
выезжают правильно, полоса прокрутки ведёт себя ожидаемо, нет мерцания
при вставке. Если проба провалится — запасной вариант из основной
спецификации §8.6: обычный порядок, `KeepItemsInView` и
`ChangeView(null, ScrollableHeight)` после вставки у нижнего края.

### 6.2 Пузырь

Один шаблон элемента — **`MessageBubble`** (шаблонный `Control`),
раскладка `MessageBubbleContainer` + `MessageBubble` 2.16:

- колонки: [19.2] [0.25*] [0.5*] [0.25*] [19.2] — поля страницы и три
  доли ширины; входящий — колонки 1–2 (левые 75 %), исходящий — 2–3,
  системное — 1–3, разделитель «непрочитанные» — все пять. В режиме
  выбора флажок ставит шаблон `ListViewItem` телефона (он сдвигает
  содержимое сам); у WhatsApp первая колонка была 0 в выбираемом списке
  именно потому, что флажок рисовал его контейнер;
- строки: [хвост входящего] [заголовок автора] [содержимое + подвал]
  [хвост исходящего]; фон — `Rectangle` на строки 1–2;
- хвост — `Polygon` (0,0 0,9.6 14.4,9.6; поля 9.6 по бокам): у
  входящего сверху слева, у исходящего снизу справа, повёрнут на 180°;
- цвета: входящий — `PhoneAccentBrush`, исходящий — `WaDarkAccentBrush`,
  найденный поиском — `WaDarkerAccentBrush`; текст белый;
- автор (входящее в группе, первое в серии): 18.667 → 14.93,
  `WaMetadataBrush`, поля 0,3.2,0,3.2 (с поправкой −12 у WhatsApp,
  которая у `TextBlock` не нужна); у голосового — во второй строке;
- поля содержимого — 9.6 (сверху 0, если есть автор); подвал — поля
  0,0,4.8,4.8;
- **группировка** (`MessageViewModel`: `GroupedPosition`,
  `MergedPosition`, `BubbleMargin`, `ShouldShowTail`,
  `ShouldShowHeader`, `ShouldShowFooter`) — чистая функция
  `Data/bubblelayout` (вход: соседние сообщения — автор, время, тип;
  выход: отступы ×0.8, хвост, автор, подвал); хост-тесты на примерах.

Содержимое по типу — **вид типа** в части `PART_Content` пузыря:
`Controls/Messages/<Kind>View` (шаблонные контролы). Пузырь держит
созданный вид и меняет его, только если тип сообщения другой; небольшой
общий пул на тип (≤ 10, как `MessageViewPanel.Save`) — внутри
`MessageBubble`, а не селектор шаблонов: в 8.1 нет
`ChoosingItemContainer`, и как `ItemTemplateSelector` переиспользует
контейнеры, не управляется.

| Вид | Источник | Основное (×0.8) |
|---|---|---|
| `TextMessageView` | `TextMessageViewPanel` | `RichTextBlock` из `Data/RichText`; кегль — настройка «размер шрифта» (`FontSizeSettingsPage`, по умолчанию `PhoneFontSizeMedium` → 18.13); место под подвал в конце последней строки (§6.3) |
| `LargeEmojiMessageView` | `LargeEmojiMessageViewPanel` | 1–3 эмодзи 128 → 102.4, без пузыря |
| `ImageMessageView` (фото, видео) | `ImageMessageViewPanel` | превью по пропорции, длительность видео 56 → 44.8, круглая кнопка загрузки / воспроизведения, подпись под превью; превью — фаза 2 (§6.5) |
| `AudioMessageView` (голосовое, аудио) | `AudioMessageViewPanel` | аватар/микрофон, кнопка, ползунок (`Slider` в своём шаблоне), длительность; микрофон серый / зелёный / синий (прослушано) |
| `DocumentMessageView` | `DocumentMessageViewPanel` | значок типа 27×32 → 21.6×25.6, имя 24 → 19.2, размер, кнопка |
| `ContactMessageView` | `ContactMessageViewPanel` | фото 48 → 38.4, имя 28 → 22.4 |
| `LocationMessageView` | `LocationMessageViewPanel` | карта-превью, название 26 → 20.8, адрес 22 → 17.6 |
| `SystemMessageView` | `SystemMessageViewPanel` | по центру, без пузыря, `Data/SystemText` |
| `UnreadDividerView` | `UnreadDividerViewPanel` | на всю ширину, текст 24 → 19.2, стрелка 26.4×16 → 21.1×12.8 |
| `UnsupportedMessageView` | `UnsupportedMessageViewPanel` | 28 → 22.4 |
| `QuotedMessageView`, `RevokedMessageView`, `StickerMessageView` | **2.18** (§7) | в мерках 2.16 |

Разделителей по дням в 2.16 нет: дата пишется в подвале
(`DateTimeUtils.FormatCompact(…, TimeDisplay.Always)`). SupRT делает так
же; разделители 2.18 не берутся.

### 6.3 Подвал и место под него

Подвал (`MessageFooterPanel`): «изм.»* , звезда, время
(`PhoneFontSizeSmall` → 14.93, `WaMetadataBrush`; на фото — белым с
подложкой), значок статуса 25×18 → 20×14.4 (часы, галочка, две, синие,
ошибка). Лежит в правом нижнем углу содержимого.

WhatsApp резервировал место под подвал пробелами в конце текста
(`FooterSpaceHolder`: длина времени × 1.5 + 8…12 пробелов). В WinRT
резерв задаётся точнее: в конец последнего абзаца `RichTextBlock`
добавляется `InlineUIContainer` с пустым `Border` ширины подвала (ширина
подвала известна до раскладки — время и значки фиксированных размеров).
*Сделано (U3):* ширина меряется на каждый `Show` (XAML держит замер до
раскладки — цена переносится, а не удваивается), высота резерва —
min(высота подвала, 0.7 em): резерв в 1 DIP длинное слово выталкивало на
строку в 1 px, и подвал налезал на текст (§11.1). Если проба
S4 покажет, что `InlineUIContainer` в сотнях пузырей заметно дороже —
возвращается приём WhatsApp (пробелы, `Run`).

### 6.4 Ввод

`ChatInputPanel` 2.16:

- поле — **`WaInputBox`** (вид `EmojiTextBox`): рамка цвета
  `TextBoxBorderBrush` толщиной 3 → 2.4 вокруг белого поля, хвостик
  справа снизу (два `Polygon`: 0,−1 16,−1 16,11 и 1,−4 13,−4 13,5 → ×0.8,
  поля справа 12 и 15 → 9.6 и 12), `TextBox` без рамки, `AcceptsReturn`,
  `MaxHeight` 190 → 152, `InputScope` `Chat`, `IsColorFontEnabled`;
  счётчик длины под полем — только у длинных текстов;
- **голосовое** (2.16): кнопка-микрофон 48 → 38.4 справа; удержание —
  запись: поле уезжает вправо (0.2 с), панель записи въезжает (0.35 с),
  красный микрофон мигает (0.3 с туда-обратно), длительность 40 → 32
  моноширинным, «сдвиньте для отмены» (`Viewbox DownOnly` вместо
  `AdaptiveTextBlock`) с бегущей маской; сдвиг влево — отмена.
  Жест — `ManipulationMode="TranslateX"` и события
  `ManipulationStarted/Delta/Completed` (так же, как у WhatsApp).
  Запись — `MediaCapture` (этап голосовых);
- **режимы ввода** (`ChatPage.InputMode`): текст / вложение / эмодзи.
  Вложение и эмодзи **заменяют клавиатуру**: панель высотой последней
  клавиатуры (`InputPane::Showing` → `OccludedRect`; до первого показа —
  доля экрана), клавиатура прячется `InputPane::TryHide()`, кнопка на
  панели приложения становится «клавиатурой» (`TryShow()` + фокус в
  поле с `PreventKeyboardDisplayOnProgrammaticFocus=false`).
  *Сделано (U3):* `TryShow`/`TryHide` — Windows 10, в 8.1 их нет:
  клавиатура уходит с фокусом на страницу и приходит с фокусом в поле;
  страница сама поднимается над клавиатурой (`OccludedRect`,
  `EnsuredFocusedElementInView`); до первой клавиатуры панель — 0.4
  страницы, но не ниже своих двух рядов плиток.

### 6.5 Вложения и эмодзи

- **Вложения** — `AttachPanel`: заголовок «ATTACH MEDIA»
  (`PhoneTextNormalStyle`, поле снизу 16 → 12.8), плитки 136 → 108.8 в
  `WrapGrid` с шагом 148 → 118.4 (по три в ряд), фон — акцент; значок
  54 → 43.2 по центру второй строки (доли 0.225/0.525/0.25), подпись
  белым `PhoneTextNormalStyle` слева снизу (поле 12 → 9.6). **Набор —
  как в новом WhatsApp** (2.16 с документами = 2.18): **камера,
  альбом, документ / контакт, аудио, место**. Значки —
  `attach-camera`, `attach-picture`, `attach-doc`, `attach-contact`,
  `attach-audio`, `attach-location`. Действия — системные: камера и
  альбом — `FileOpenPicker` (`PicturesLibrary`, камера в выборе
  телефона), документ — `FileOpenPicker` с типами, контакт —
  `ContactPicker`, аудио — `FileOpenPicker` (`MusicLibrary`), место —
  `Geolocator` + карта (позже).
  *Сделано (U3):* значки — набор `notheme` 2.18 (hd; в 2.16 hd есть
  только у `attach-doc`, остальные — wvga); контакт и место выключены
  (ядру нечем их отправить). Выбор — `PickSingleFileAndContinue`: чат и
  вид вложения едут в `ContinuationData`, `App::OnActivated`
  (`PickFileContinuation`) копирует файл в `LocalFolder\sup\outbox` и
  шлёт `SendMedia`; после холодного старта — сначала чат поверх главной.
  Выбор с фильтром `*` у 8.1 открывается на фотографиях, папки телефона —
  в его меню «выберите место».
- **Эмодзи** — `EmojiKeyboard`/`EmojiPicker`: полоса категорий (высота
  60…85 → 48…68, `WaPhoneInactiveBrush`, кружки 40 → 32 с картинкой 34 →
  27.2) над листаемыми страницами категорий; ряд — 10 эмодзи, высота 70
  → 56; «недавние» первыми; удержание — выбор оттенка кожи (если шрифт
  их собирает, проба S2). В WinRT — `FlipView` по категориям, в каждой
  `GridView` + `ItemsWrapGrid` (виртуализация), ячейка — `TextBlock`
  шрифтом эмодзи (§6.8), а не картинка. Наборы — `Data/emojidata` (список
  Sup по Unicode, отфильтрованный по тому, что есть в шрифте, §6.8).

### 6.6 Меню и выбор сообщений

- `MenuFlyout` по удержанию пузыря (`MessageMenu`): копировать,
  переслать, удалить (подтверждение `ContentDialog`), избранное /
  убрать, сведения, написать отправителю, добавить в контакты; плюс
  «ответить» (§7).
- Множественный выбор — `SelectionMode="Multiple"`: колонка выбора 19.2
  слева у пузыря (как `IsSelectable`), панель «переслать / копировать /
  удалить».

### 6.7 Производительность списков

- `ItemsStackPanel` (виртуализация и `ContainerContentChanging` есть
  только у `ItemsStackPanel`/`ItemsWrapGrid`).
- `ContainerContentChanging`, `args->Handled = true`, не больше трёх
  фаз: 0 — тип, текст, размеры, фон, хвост, время; 1 — значки статуса,
  автор, звезда; 2 — картинки (превью, аватары) асинхронно с
  `DecodePixelWidth`. В очереди переработки (`InRecycleQueue`) контрол
  отпускает элемент модели и картинку.
- `ShowsScrollingPlaceholders` — по умолчанию (включено).
- Тексты (превью, время, системные строки) готовятся заранее: при
  превращении строки базы в элемент модели на UI (основная спец. §7.3),
  не в `ContainerContentChanging`.

### 6.8 Эмодзи: цветной шрифт в пакете

**Решено (В2): цветной шрифт COLR в пакете**, после пробы S2; откат —
системный Segoe UI Emoji.

- Почему не спрайты WhatsApp: каждый эмодзи у WhatsApp — отдельный
  `InlineUIContainer` с `ImageBrush` по листу спрайтов (`RichTextBlock.CreateEmojiContainer`),
  в длинных списках это дорого, а набор кончается на ~2016. Почему не
  только системный шрифт: Segoe UI Emoji в 8.1 — без оттенков кожи
  (DirectWrite умеет их с Windows 10) и без эмодзи новее ~2014.
- DirectWrite 8.1 рисует цветные шрифты формата **COLR/CPAL v0** (так
  устроен сам Segoe UI Emoji 8.1), XAML 8.1 — при `IsColorFontEnabled`
  (по умолчанию включено). COLR v1 и растровые CBDT (Noto Color Emoji) 8.1
  не рисует. Кандидат — **Twemoji Mozilla** (`TwemojiMozilla.ttf`,
  COLR v0, ~1.5 МБ; рисунки Twemoji — CC-BY 4.0, нужна атрибуция в «О
  программе»). Последовательности ZWJ и оттенки кожи в таком шрифте —
  лигатуры OpenType; собирает ли их DirectWrite 8.1 — главный вопрос S2.
- Шрифт в пакете — **дополненный** Twemoji Mozilla 0.7.0
  (`tools/patch-emoji-font.py`, решено 2026-10-24 по S2): пустые глифы
  U+0020/U+00A0 шириной пробела Segoe (без них после каждого эмодзи с
  пробелом рисовался ▯) и у каждой лигатуры с U+FE0F — близнец без FE0F
  (DirectWrite 8.1 не применяет лигатуры с FE0F среди компонентов:
  флаг 🏳️‍🌈, клавиши 1️⃣, все 🤦‍♂️-люди распадались — проверено на
  эмуляторе, §12.1).
- **Эмодзи в пузыре — отдельными `Run` только нашим шрифтом**: при
  списке «Segoe WP, наш шрифт» знак последовательности, который есть в
  Segoe WP («1» у 1️⃣), берётся из Segoe WP и рвёт лигатуру. `Data/emoji`
  режет текст на отрезки «текст / эмодзи» (UTS #51), `TextMessageView`
  даёт эмодзи-отрезкам `FontFamily` одного шрифта. Тексты без своих
  `Inlines` (строки списков, `TextBox`) — со списком шрифтов: там рвутся
  только клавиши.
- Подключение: файл в `Sup/Assets/Fonts/`, во всех текстах с
  пользовательским содержимым — `FontFamily` со списком
  «Segoe WP, ms-appx:///Assets/Fonts/TwemojiMozilla.ttf#Twemoji Mozilla»
  (свой ресурс `WaTextFontFamily`/`WaTextFontFamilySemiLight`): буквы —
  системным шрифтом, эмодзи — нашим, раньше системного запасного Segoe
  UI Emoji. То же — в `TextBox` ввода. Проба S2 проверяет порядок
  запасных шрифтов в `TextBlock`, `RichTextBlock` и `TextBox`.
- «Крупные эмодзи» (1–3 эмодзи без текста, `LargeEmojiMessageView`) —
  тем же шрифтом, кегль 102.4 (128 × 0.8).
- `Data/emojidata` фильтруется по шрифту на этапе генерации
  (`tools/gen-emojidata.py`: `emoji-test.txt` × cmap и GSUB шрифта), чтобы
  клавиатура не предлагала того, что шрифт не нарисует.

## 7. Возможности Sup, которых нет в 2.16

Порядок: есть в 2.16 → как в 2.16; нет в 2.16, есть в 2.18 → вид 2.18 в
мерках и цветах 2.16; нет нигде → своё в том же языке (белый текст на
пузыре акцента, `WaMetadataBrush` для служебного, значки PNG WhatsApp
или `BitmapIcon` из `Segoe UI Symbol`).

| Возможность Sup | Источник вида |
|---|---|
| ответ / цитата | 2.18 `QuotedMessageViewPanel`: полоса слева, автор акцентом, одна строка текста; пункт «ответить» в меню и смахивание вправо (2.18) |
| удалённое сообщение | 2.18 `RevokedMessageViewPanel` (курсив, значок) |
| стикеры | 2.18 `StickerMessageViewPanel` (без пузыря, 190 → 152); выбор стикеров — вкладка в `EmojiKeyboard` (как `StickerPicker` 2.18) |
| закреплённые чаты | 2.18: значок булавки во втором ряду строки, сверху списка |
| реакции | своё: строка эмодзи под пузырём (`WaMetadataBrush` подложка), по образцу Sup MeeGo |
| изменённое | своё: «изм.» в подвале перед временем |
| опросы | своё: вопрос, варианты с долями; пока — «неподдерживаемое» (как сейчас) |

## 8. Что не переносится

- VoIP-движок, `WaAudioRouting`, `InAppRinger`, `InAppVoipBanner`,
  `CallRatingPage`, `GroupCallInfoPage` — звонков нет; журнал и экран
  входящего — когда ядро начнёт принимать события звонков (В3).
- Регистрация и проверка номера (`verify/*`, `PhoneNumberEntry`,
  `ChangeNumber*`, `DeleteAccountPage`), `HistoryRestore`, бэкапы,
  `QrScanner`, `WebSessionsPage`, `ContactSupport*`, `TosUpdate*`,
  `ClockSkewPage`, `LoginBanned/Expired/Invalid`, `LowSpaceWarning`,
  `UpdateVersion`, рассылки (`BroadcastList*`) — либо не нужны
  связанному устройству, либо есть у мастера Sup.
- Своя камера, видеозапись, галерея, редактор фото, `WallpaperGallery`
  (обои — позже, системным выбором фото).
- `CompatibilityShims`, `ParallaxLongListSelector`, `Wp7*`, `Xna*`,
  `CharGroupingsLegacy`.

## 9. Что меняется в нынешнем коде

| Сейчас (этап 3b) | Станет |
|---|---|
| `Controls/WaZoomBox.*`, `Data/wazoom.*` (+ их тесты в `tests/tst_data.cpp`, строка в `tests/CMakeLists.txt`, `Sup.vcxproj(.filters)`, `pch.h`, упоминания в `ChatItemControl.h`, `ChatListPanel.xaml.h`) | удаляются |
| `Views/TabHeader.*` (строка вкладок 2.18) | удаляется; `Pivot` с `TitleTemplate` (`MainPageTitlePanel`) |
| `Views/MetroMainView.xaml` (Chats / Calls / Status 2.18) | `ContactsPage` 2.16: chats / favorites / all (§5.2) |
| `Themes/WhatsApp.xaml` (`Wa*` в единицах 2.18, `WaFontSizeSmall` 18 — неверно, в SL 18.667) | словарь ×0.8 (§3.1): ключи WinRT, где есть, свои — ×0.8; производные кисти — постоянные (§3.2) |
| `ChatItemControl` (круглый аватар, числа 2.18) | §5.3: квадратный, числа 2.16 ×0.8; логика подсветки та же |
| `Assets/Images/…` (29 PNG из 2.18) | `Assets/Wa/…` из 2.16 с квалификаторами MRT (§3.3) |
| `Services/Settings` | + размер шрифта сообщений |
| спецификация §8.1–8.6, §17 («эмодзи — системный шрифт») | ссылка на этот документ; эмодзи — шрифт COLR в пакете (§6.8) |
| — | `Sup/Assets/Fonts/TwemojiMozilla.ttf` (после S2), атрибуция в «О программе» |
| `CLAUDE.md`, таблица источников | эталон вида — XAP 2.16.14 и `..\WhatsAppDecompilated\216`; 2.18 — только §7 |

Остаются без изменений: мастер, Zune (`ZuneMainView`, `SupTitle`),
`ChatListModel`/`chatlistmerge`, `Loc.Key`/`Localizer`, `Data/preview`,
`Data/chattime`, `FlowButton`, `NoiseBackground`.

## 10. Структура в проекте

```
Sup/
  Themes/WhatsApp.xaml        стили, шаблоны и кисти вида WhatsApp (×0.8), неявные стили
  Controls/                   WaPageTitle, MainPageTitlePanel, ChatItemControl,
                              UserItemControl, WaInputBox, MessageBubble, MessageFooter,
                              AttachPanel, EmojiKeyboard
  Controls/Messages/          <Kind>View (§6.2)
  Views/                      ChatListPanel, MetroMainView (ContactsPage), ZuneMainView,
                              FavoriteList, AllContactsList,
                              MessageListView (перевёрнутый список), ChatInputPanel
  Pages/                      MainPage, ChatPage, ContactInfoPage, GroupInfoPage,
                              ChatMediaPage, ViewPicturePage, SettingsPage (+ подстраницы),
                              ChatSearchPage, ArchivedChatsPage, StarredMessagesPage,
                              MessageDetailPage, RecipientPickerPage
  Data/                       bubblelayout, plurals, emojidata (+ хост-тесты)
  ViewModels/                 ContactGroups (системная CharacterGroupings, как
                              CharGroupingFromSystem 2.16), PhoneContacts
  Assets/Wa/                  PNG WhatsApp 2.16 (dark, notheme) с квалификаторами масштаба
  Assets/Fonts/               шрифт эмодзи COLR (§6.8)
tools/
  extract-xap-xaml.py         XAML из ресурсов WhatsApp.dll (для сверки; результат не в репозиторий)
  import-wa-assets.py         PNG из XAP → Assets/Wa
  gen-emojidata.py            наборы клавиатуры эмодзи по шрифту
```

Каждый заголовочный файл открывается комментарием «почему так» (правило
`CLAUDE.md`); у перенесённых — откуда (файл 2.16) и что изменено против
WhatsApp и почему.

## 11. Этапы

Номера — этапы интерфейса; ядро и данные (основная спец. §15) идут
своим ходом, интерфейс показывает то, что ядро уже даёт, и прячет
остальное. U1–U2 заменяют сделанное на этапе 3b; U3 — это этап 4
основной спецификации (чат), U4–U5 — следующие.

Состояние (2026-10-24): U1 и U2 сделаны (план
`plans/2026-10-23-ui216-foundation-main.md`), кроме мультивыбора и
архива (ждут команд ядра, §5.2); пробы U0 прогнаны на эмуляторах WVGA
4", 720p и 1080p 6" (2026-10-24, §12.1), телефон — впереди; предложения
§12.1 приняты: шрифт эмодзи дополнен, `scale-100` не импортируется,
перевёрнутый список и своё удержание — в плане U3. **U3 сделан** (план
`plans/2026-10-24-u3-chat.md`, задачи 1–16): чат проверен на эмуляторе
WVGA 4" по задачам; что сделано иначе, чем в §5.5–§6, — §11.1; замер
прокрутки и проверка на Lumia 520 — за человеком.

### 11.1 U3: что сделано иначе и почему (2026-10-24)

Решения исполнителя плана U3 (подробности — в сообщениях коммитов плана);
источник вида — 2.16, где план разошёлся с ним.

- **Заголовок** (§5.5): без `MaxHeight 48` — строки WinRT выше, и при 48
  подзаголовок обрезался.
- **Удержание** (§12.1 п.1): своё (`Controls/HoldGesture`) и `Holding`
  платформы вместе, кто первый. На эмуляторе XDE придерживает синтезированное
  нажатие до отпускания (у нажатия и отпускания одно время), поэтому
  удержание в списке проверяется только рукой человека; рукой — меню встаёт
  у пузыря и не перевёрнуто.
- **Касания частей пузыря** — кнопки без оформления (`WaBareButtonStyle`):
  `Tapped` до элементов перевёрнутого списка на эмуляторе не доходил, `Click`
  доходит.
- **Превью** — JPEG в памяти у элемента, расшифровка в пузыре: 500
  расшифрованных превью не помещаются в 512 МБ телефона. Скачанное открывается
  приложением телефона (`Launcher::LaunchFileAsync`), фото читается в память
  до расшифровки — `BitmapImage` по URI файла держал его, и «Фотографии»
  падали с нарушением доступа.
- **Моноширинный** — Courier New (Consolas на телефоне нет); **зачёркнутый** —
  `WaMetadataBrush` (в 8.1 нет `TextDecorations`).
- **Цитата** — до трёх строк, как 2.18 (`MaxHeight` 1.5 превью), а не одна.
- **Место** — `location_wp.png` вместо карты (у Sup название и адрес, без
  координат), касание — `bingmaps:?q=<название>`; **контакт** — без кнопок
  действий (U4); **документ** — без миниатюры и числа страниц (ядро их не
  хранит); **стикер** — слово `MediaSticker` WhatsApp, не своё.
- **Меню**: «удалить» — `ContentDialog` («у меня» / «у всех» или «отмена»:
  `MessageDialog` 8.1 берёт две команды); «копировать» — буфер телефона
  через `CommsAppsShared!CopyStringToClipboard` (`HRESULT __stdcall (PCWSTR)`,
  `Platform/Clipboard`, DLL загружается при первом копировании): в WinRT 8.1
  на телефоне нет `Clipboard`, а классический буфер USER32 до вставки
  клавиатуры не доходит. В режиме выбора пузыри без боковых колонок 19.2 и
  с 40.5 справа (`ListViewItem` телефона сдвигает содержимое, не сужая).
- **Ввод**: свой шаблон `TextBox` внутри `WaInputBox` (без состояния фокуса
  телефона), его `Margin 0,9.5` и `MinHeight` сняты — высота поля 43, как у
  2.16; поле в режиме выбора не выключается; клавиатура закрывается после
  отправки (касание панели приложения).
- **Вложения** — §6.5.
- **Выбор получателя** (§5.8) — `JidItemPickerPage` 2.16: маленький
  заголовок, поиск (часть названия без учёта регистра), вкладки «недавние /
  группы / контакты» для пересылки (списков рассылки у Sup нет, каналы не
  предлагаются), одни контакты без пивота — для нового чата («+» главной).
  Пересылка — как `ForwardMessages_Click`: одно сообщение, которое нельзя
  отправить (не скачано, место, контакт, удалённое), останавливает все с
  `BadForward`; «переслать …?» да / нет; голосовое уходит как аудио (у Sup
  `SendMedia` голосовых не шлёт); затем чат получателя поверх главной
  (`App::ShowChat` = `NavigateToChat` с очисткой стека до главной). Чат без
  строки в списке берёт имя из адресной книги.
- **Баннер** (§5.8) — настоящий `InAppNotificationPanel` 2.16: акцент,
  значок WhatsApp и одна белая строка («Имя: текст», «Имя @ Группа: текст»,
  📷 🎥 📄 📍 как `NotificationString`), уход за 5 с, смахивание **вправо**
  (зона 0.33, бросок 300 DIP/с), касание — чат поверх главной. Строка — из
  строки списка чатов (предложения `PushResources` в ресурсах приложения
  нет). Встаёт **под** строкой состояния: 2.16 прятал её, а в WinRT это
  меняет видимую область и сдвигает каждую страницу; `Popup` 8.1 ставится
  от верха окна вместе с полосой строки состояния, поэтому сдвинут на
  `VisibleBounds.Top`. Не показывается на всей главной (у Sup её первая
  вкладка — всегда чаты), в каналах, архиве и заглушённых.
- **Время на эмуляторе**: часы XDE на ~11 ч впереди UTC (местное время хоста
  в образе с тихоокеанским поясом), поэтому только что отправленное
  показывает дату и время ~11 ч назад — это эмулятор, не код.
- **Баннер и приостановка**: однажды на эмуляторе баннер (показанный
  временным крючком проверки) остался на экране навсегда и не отвечал на
  касания — после минут простоя и перезапуска; за семь попыток не повторился
  (таймаут, касание, смахивание, «назад» в три момента, приостановка,
  перезапуск). Закрыты пути, которые могли его осиротить: новый баннер всегда
  закрывает прежний, `OnSuspending` убирает показанный сразу.

**Проверка U3 (2026-10-24, эмуляторы 8.1, Debug x86).** Чата на 1000+
сообщений в сохранённых данных нет (самый длинный — 182), поэтому замер
плана заменён быстрой прокруткой этого чата на WVGA 4": десять бросков до
начала с подгрузкой страниц по 50 — в каждом кадре серии содержимое, пустых
заглушек и рывков не видно; кадры/с на эмуляторе без отладчика не
считаются. На 720p и 1080p 6" чат открывается и рисуется так же
(`tools/emu.py` находит у этих окон только область 480×800 — снимки
неполные). Критерий U3 — без пропусков кадров на Lumia 520 на чате в
1000+ сообщений — за человеком.

| Этап | Что | Проверка |
|---|---|---|
| **U0. Пробы** | S1–S4 (§12) на эмуляторе 8.1 (WVGA, 720p, 1080p 6") и телефоне | по пробе — вывод в этот документ |
| **U1. Основа** | удалить `WaZoomBox`/`wazoom`/`TabHeader`; `Themes/WhatsApp.xaml` ×0.8 с постоянными кистями; импорт PNG 2.16; шрифт эмодзи (по S2); `WaPageTitle`; переходы страниц; маршрутизатор «назад»; обёртки диалогов | сборка, хост-тесты, вид заголовка на трёх эмуляторах |
| **U2. Главная** | Metro 2.16: заголовок с бейджем, chats / favorites / all, панели по вкладкам, меню строки, мультивыбор, архив; `ChatItemControl`, `UserItemControl`; Zune на тех же строках | сравнение со снимком и с 2.16 на эмуляторе WVGA 4" рядом |
| **U3. Чат** | страница, заголовок с континуумом, перевёрнутый список, пузырь и виды типов, подвал, ввод, вложения (системные выборы), меню, выбор, выбор получателя, баннер в приложении | открыть чат на 1000 сообщений: прокрутка без пропусков кадров на Lumia 520 |
| **U4. Сведения** | контакт, группа, медиа, просмотр фото | — |
| **U5. Прочее** | настройки и подстраницы, профиль, поиск, избранное, сведения о сообщении, эмодзи-клавиатура | — |
| позже | звонки: вкладка calls, журнал, экран входящего — после поддержки в ядре (В3) | — |

Подробный план задач — отдельным документом
(`docs/superpowers/plans/`), после одобрения этого.

## 12. Пробы и риски

| Проба | Вопрос | Если нет |
|---|---|---|
| **S1** перевёрнутый `ListView` | переключение `ItemsUpdatingScrollMode` на лету; `MenuFlyout`, мультивыбор, полоса прокрутки, вставка без мерцания | обычный порядок + `ChangeView` (основная спец. §8.6) |
| **S2** эмодзи | Twemoji Mozilla из пакета рисуется цветом в `TextBlock`, `RichTextBlock`, `TextBox`; список «Segoe WP, наш шрифт» ставит наш раньше системного запасного; ZWJ-последовательности и оттенки кожи собираются; цена в прокрутке 500 пузырей | только одиночные эмодзи шрифтом (последовательности — как придётся) или системный Segoe UI Emoji |
| **S3** MRT | какой масштаб ресурсов (100 / 140 / 240) получают WVGA 4", 720p и 1080p 6"; `scale-100`/`scale-240` выбираются как ожидается; размер значков `AppBarButton` | выбор кодом (`ResourceContext`) |
| **S4** подвал в тексте | `InlineUIContainer` в 500 пузырях не замедляет прокрутку | пробелы, как WhatsApp |

### 12.1 Результаты (2026-10-24, эмуляторы 8.1; телефон — впереди)

Прогон на Emulator 8.1 WVGA 4", 720P 4.7" и 1080P 6" (сборка Debug x86,
страница проб из настроек). Жесты — настоящими касаниями
(`InjectTouchInput`), кадры/с — счётчик страницы
(`CompositionTarget::Rendering` за секунду). Эмулятор на быстром ПК не
говорит ничего о скорости Lumia 520: кадры/с здесь — только «нет ли
провала», решения о скорости (S2, S4) подтверждаются на телефоне.

**S3 — масштаб ресурсов**

| Устройство | `RawPixelsPerViewPixel` | MRT `Scale` | `LogicalDpi` | ширина, DIP | выбран |
|---|---|---|---|---|---|
| WVGA 4" (480×800) | 1.2 | 120 | 115.2 | 400 | `scale-140` |
| 720P 4.7" | 1.8 | 180 | 172.8 | 400 | `scale-240` |
| 1080P 6" | 2.2 | 220 | 211.2 | 490.9 | `scale-240` |

- Масштаб 100 у телефонов 8.1 не встречается: WVGA — 120, и MRT берёт
  ближайший **больший** из имеющихся. Картинки `Assets/Wa` есть только в
  `scale-100` и `scale-240` → **на всех трёх идут `hd`-картинки**
  (`scale-240`), `wvga` (`scale-100`) не используется нигде. Вид от
  этого не страдает (уменьшение 240 → 120 чистое), но `scale-100` в
  пакете — лишний вес (resource pack для 100).
- Значок панели: `BitmapIcon` с `search.png` WhatsApp и `SymbolIcon Find`
  на всех трёх **одного размера** (круг и рисунок совпадают) — обрезка
  полей PNG не нужна.

**S1 — перевёрнутый список**

| Проверка | Итог |
|---|---|
| (а) у низа «новое» видно сразу | да: на первом кадре через ~26 мс, без пустых и мигающих кадров |
| (б) отъехав, «новое» не сдвигает видимое | да: режим сам стал `KeepItemsInView`, смещение выросло ровно на высоту пузыря |
| (в) у верха «старые ×20» не сдвигают видимое | да |
| (г) меню у удержанного пузыря | **нет**: `Holding` и `RightTapped` до пузыря **не доходят** (касанием и мышью; `PointerPressed` доходит). В обычном списке (главная) удержание работает |
| (д) флажки «выбор» | да: въезжают слева, у верха пузыря. Пузыри справа уезжают за край — в пробе `MaxWidth` без сжатия, в настоящем пузыре (колонки со звёздочками, §6.2) не будет |
| (е) полоса прокрутки | да: индикатор справа, у старых — вверху (для перевёрнутого — верно) |
| (ж) мерцание при вставке | нет |
| кадры/с при быстрой прокрутке | 55–65 (просадки до 55 на резких фликах) |
| начальный режим | **ошибка пробы**: до первой прокрутки режим `KeepItemsInView` при смещении 0 — режим надо ставить при загрузке, не только в `ViewChanged` |

**S2 — эмодзи** (одинаково на трёх экранах)

| | 😀 🥰 🫠 | 👍🏽 | 👨‍👩‍👧 | 🇷🇺 | 1️⃣ | ❤ ❤️ | 🏳️‍🌈 | после эмодзи пробел |
|---|---|---|---|---|---|---|---|---|
| `TextBlock` + шрифт | цвет | цвет, один знак | цвет, один знак | цвет | рамка с «1» | цвет | 🏳 + ▯ + 🌈 (не собран) | **▯** |
| `RichTextBlock` + шрифт | как у `TextBlock` | как у `TextBlock` | как у `TextBlock` | как у `TextBlock` | как у `TextBlock` | как у `TextBlock` | как у `TextBlock` | **▯** |
| `TextBox` + шрифт | цвет | цвет, один знак | **разобран** на трёх людей | цвет | рамка | цвет | 🏳 + 🌈 | норм. |
| системный шрифт | 😀 старый, 🥰 🫠 — ▯ | 👍 + ▯ | разобран, старые | «RU» | рамка | цвет | ▯ + 🌦 | норм. |

- Шрифт в пакете ставится раньше системного запасного и рисует цветом —
  COLR v0 работает в `TextBlock`, `RichTextBlock` и `TextBox`, оттенки
  кожи и ZWJ-семьи в `TextBlock`/`RichTextBlock` собираются.
- **Пустой прямоугольник после каждого эмодзи, за которым пробел**: в
  `TwemojiMozilla.ttf` нет глифа пробела (U+0020 и U+00A0 в `cmap` нет;
  ZWJ, FE0F, keycap, тона — есть), а XAML оставляет пробел после эмодзи в
  его прогоне. В `TextBox` этого нет.
- 🏳️‍🌈 не собирается нигде (в шрифте последовательность есть — 🏳 и 🌈
  рисуются, — но после 🏳 стоит ▯ на месте FE0F/ZWJ).
- `TextBox` не собирает ZWJ-семью.
- Прокрутка 500 строк с эмодзи — 65 кадров/с.

**S2, повтор (2026-10-24, WVGA 4") с дополненным шрифтом**: ▯ после
эмодзи нет нигде; 🏳️‍🌈 и 🤦‍♂️ собираются в `TextBlock`, `RichTextBlock`
и `TextBox` (и прогоном одного нашего шрифта — значит, причина была в
лигатурах с FE0F, а не в запасном шрифте); 1️⃣ собирается только в
`Run` одного нашего шрифта («1» иначе из Segoe WP); `TextBox` по-прежнему
разбирает ZWJ-семью.

**S4 — место под время**: `InlineUIContainer` 63–65 кадров/с, пробелы —
65; разницы на эмуляторе нет.

**Решения (2026-10-24, с вами)** — все четыре предложения приняты;
1–2 и 4 входят в план U3, 3 сделано. Страница проб остаётся (только
Debug) до прогона на телефоне.

Предложения, как были записаны:

1. §6.1: перевёрнутый список **оставить** — всё, кроме меню, работает
   как нужно, а меню по удержанию делается своим распознаванием
   удержания (`PointerPressed` → таймер 0.8 с, отмена по сдвигу > 9.6
   DIP, `PointerReleased`, `PointerCaptureLost`, `PointerCanceled`) с
   `MenuFlyout::ShowAt` пузыря — проверить, что меню встаёт у пузыря и не
   перевёрнутым. Запасной вариант (обычный порядок, §8.6 основной спец.)
   — если своё удержание не встанет. Начальный режим —
   `KeepScrollOffset` при загрузке.
2. §6.8: шрифт в пакете **оставить**, но **дополнить** его при генерации
   (`tools/gen-emojidata.py`, fontTools): пустые глифы U+0020 и U+00A0
   с шириной пробела Segoe WP — это убирает ▯; разобраться, почему не
   собирается 🏳️‍🌈 (вероятно, цепочка FE0F+ZWJ в GSUB). Атрибуция
   CC-BY Twemoji — в «О программе».
3. §3.3: `scale-100` из импорта убрать (на телефонах 8.1 масштаба 100 нет,
   берётся ближайший больший), оставить `scale-240`; при желании добавить
   `scale-140` для WVGA (сейчас 240 → 120 уменьшается на устройстве).
4. §6.3: `InlineUIContainer` — после замера на телефоне (эмулятор разницы
   не показывает).

Другие риски: ×0.8 даёт на 4.5" 720p (масштаб 1.8, ширина 400) чуть
другой физический размер, чем `ZoomBox` WhatsApp (0.93) — допустимо,
сверяется на U2; `ContactManager` требует разрешения пользователя —
вкладка all показывает объяснение при отказе.

## 13. Решено с вами (2026-10-23)

- **Эталон вида** — WhatsApp 2.16.14; плитки вложений — как в новом
  WhatsApp (камера, альбом, документ / контакт, аудио, место).
- **В1. Цвет и тема** — всегда тёмная тема, акцент — зелёный Sup
  `#086458` (а не акцент и тема телефона, как у 2.16).
- **В2. Эмодзи** — цветной шрифт COLR в пакете после пробы S2, откат —
  системный Segoe UI Emoji (не спрайты WhatsApp).
- **В3. Звонки** — вкладка calls, журнал и экран звонка скрыты, пока ядро
  не научится принимать события звонков.

## 14. Решения, принятые мной

- Портрет только (альбомная — позже).
- Вкладка **all** — адресная книга телефона через `ContactManager`
  (на снимке она есть).
- Разделителей по дням нет (как 2.16).
- Один шаблон пузыря + вид типа внутри, а не `ItemTemplateSelector`.
- Подписи вкладок и пунктов — строчными, как 2.16; регистр — при выдаче
  строки (`Localizer`), не конвертерами.
- Камера, галерея, документы, контакты — системные выборы.
- Значки панели приложения — PNG WhatsApp через `BitmapIcon`.
- Список сообщений — перевёрнутый, как у WhatsApp, с переключением
  режима прокрутки; после пробы S1.
- Место под время в конце текста — `InlineUIContainer` точной ширины
  вместо пробелов WhatsApp; после пробы S4.
- Кандидат шрифта эмодзи — Twemoji Mozilla (COLR v0).

## 15. Оставлено исполнителю

- Числа, не названные здесь: берутся из XAML 2.16 (извлечённого) и
  `*.cs` декомпиляции 2.16, ×0.8; в комментарии шаблона — файл-источник.
- Разбиение `Themes/WhatsApp.xaml` на несколько словарей, если он
  разрастётся.
- Мелкие анимации, не названные здесь, — по 2.16, если их можно сделать
  на `RenderTransform`/`Opacity`; иначе — без анимации.

## 16. Полировка перед бетой (2026-11-10)

Цель — чтобы ни один переход не резал: экран не сменяется, а продолжается.
Что изменилось против написанного выше (и в основной спецификации §8.3, §8.4):

- **Один вид главной — Metro.** `ZuneMainView`, `ContactListPanel`,
  `SupTitle`, `Data/titlefit`, шаг «стиль» мастера, выбор стиля в настройках
  и `Settings::MainStyle` удалены. Шаги мастера: язык → уведомления
  (→ установка supd) → вход → QR / номер.
- **Мастер → главная без шва.** Заголовок мастера — тот же
  `MainPageTitlePanel` в таком же системном пивоте, что и на главной. Мастер
  без строки состояния, главная с ней, но места под неё пивоту не нужно:
  системный пивот сам держит заголовок в 38 от верха экрана и со строкой, и
  без. В конце шаг и его заголовок
  гаснут, фон закрывается кругом в ту же точку, из которой открылся
  (`NoiseBackground::Conceal`, `concealRadius` — раскрытие задом наперёд),
  строка состояния возвращается ещё при мастере, и главная приходит без перехода фрейма: заголовок стоит
  на месте, заголовки вкладок проявляются, чаты въезжают справа как ещё один
  шаг мастера (`MetroMainView::IntroFromSetup`).
- **«WhatsApp» → «Sup»** там, где так названо само приложение: заголовок
  главной «SUP», экран звонка «SUP CALL» (`SupCallHeader`, без логотипа
  WhatsApp). Строки, где WhatsApp — это сервис или приложение на телефоне
  («откройте WhatsApp на телефоне», шифрование), не тронуты.
- **Состояние соединения** — в строке заголовка главной после счётчиков:
  кольцо мастера и строчка «подключение…», «ожидание сети…», «синхронизация
  чатов…», проявляются и гаснут за 0,2 с. Когда соединение есть — ничего:
  чистый заголовок и значит «всё в порядке». Решение — `Data/mainstatus`
  (`mainStatus`, под хост-тестами).
- **Первая синхронизация.** Ядро не сообщает, когда она кончилась (в
  протоколе нет такого кадра), поэтому приложение судит по кадрам `Changed`:
  после входа через мастер (`Settings::FirstSync`) строка «синхронизация
  чатов…» держится, пока они идут, и снимается через 8 с тишины (30 с, если
  не пришло ни одного) — `SyncWatch`. Пока она идёт, пустой список чатов не
  показывает подсказку «начните чат». Процентов нет: для них нужен кадр ядра.
- **Открытие чата.** Системный continuum заменён своим: имя из строки
  становится заголовком страницы. С момента нажатия оно летит на место
  заголовка (0,4 с, в `Popup` — переживает навигацию и не замирает, пока
  поток UI создаёт страницу), по пути превращаясь из шрифта строки в шрифт
  заголовка (две копии на одной траектории, одна гаснет, другая проявляется);
  главная гаснет под ним, фрейм переходит без своей анимации
  (`App::FadeTo`), страница проявляется вокруг со скрытым собственным
  заголовком, и настоящий заголовок незаметно встаёт на место прилетевшей
  копии — она набрана им же, буква в букву. Назад на главную — то же в
  обратную сторону: заголовок летит в имя своей строки, как только главная
  вернулась и строку можно измерить (она могла переехать, пока чат был
  открыт). Место имени в строке берётся в покое, в обход наклона строки под
  пальцем (`NameFlight::RestSpot`). Всё это — `Views/NameFlight`.
  Назад — тем же затуханием. У `MainPage` и `ChatPage` своих
  `Page.Transitions` больше нет; из журнала звонков чат открывается так же,
  без полёта имени.
- **Пузырь** не уже 128 (кроме стикеров и больших эмодзи): короткие
  сообщения подряд кончаются на одной линии.
- **Панель приложения** не тронута. Заливку нажатой кнопки в акцент Sup
  сделать нельзя: панель рисует сама система (шаблон `AppBarButton` из
  generic.xaml в ней не участвует - по нему нажатая кнопка была бы белой), и
  от приложения она берёт только фон, цвет и прозрачность. Путь к своему
  цвету - своя панель на странице вместо `CommandBar`.
- **Журнал звонков:** область нажатия «трубки» — квадрат 72 (19,2 + 33,6 +
  19,2), до правого края строки.
- **Панель вложений:** плитки — настоящие кнопки (наклон под пальцем и
  «утапливание», `PointerDownThemeAnimation`) и занимают всё место панели:
  три столбца и две строки звёздами, 19,2 от краёв, 9,6 между, вместо
  квадратов 108,8 у левого края.
- **Сетка букв** (`WaJumpGridStyle`): контейнер плитки — только содержимое и
  наклон при нажатии, без переходов контейнеров: системный шаблон
  `GridViewItem` и входная анимация каждой из сорока плиток при каждом
  показе накладывались на анимацию самого `SemanticZoom`.

Не проверено на устройстве: всё перечисленное собрано (ARM Debug) и покрыто
хост-тестами там, где это данные; глазами — на телефоне.

## 17. Функции после беты (2026-11-11)

Сделано (приложение и ядро; проверено хост-тестами и сборкой ARM, на
телефоне — ещё нет):

- **Группы — «только чтение» по ошибке.** `State.me` — JID нашего
  устройства (`…:29@s.whatsapp.net`), участники в `sup.db` — без устройства;
  сравнение не совпадало никогда. `Data/phonematch` `bareJid`.
- **Цифры пропадали** на части языков: у Twemoji пустые глифы `0-9 # *`, а
  составной `Segoe WP` по языку `PrimaryLanguageOverride` иногда цифр не
  покрывает. Эти символы убраны из cmap шрифта, keycap-эмодзи рисуются
  через PUA `U+E100 + индекс` (`tools/patch-emoji-font.py`, `Data/emoji`
  `emojiFontText`).
- **Звонок в списке чатов**: если он новее последнего сообщения, строка
  сортируется по нему и показывает слово журнала звонков (`Data/preview`).
- **Свой профиль** (`ProfilePage`, §5.8): фото (пикер или удалить), имя,
  статус. Отличие от 2.16: без страницы выбора и ручной квадратной
  обрезки — центр вырезает baileys (640×640).
- **Голосовые**: проигрывание в пузыре (`Services/VoicePlayer`, Opus → WAV
  в ядре, кэш `sup\voicecache`), запись — микрофон 2.16 слева от поля:
  держать, отпустить — отправить, увести вправо — отмена
  (`Services/VoiceRecorder`, `ChatInputPanel`).
- **Эмодзи-клавиатура 2.16** (`Views/EmojiPanel`): список
  `emoji_picker_model.json` из XAP, «недавние», удаление целым символом; и
  вкладка **стикеров** (избранные с телефона и стикеры чатов, PNG через
  ядро, касание отправляет WebP как есть). Пузырь стикера рисует его.
- **Сведения о человеке и группе** (`ChatInfoPage` — одна страница вместо
  двух из U4, общий каркас): фото, номер и статус / тема, описание,
  участники, «создано», медиа; общие группы — меню. Группой, где мы есть,
  можно управлять: добавить, тема, выйти; админ — назначить/снять, удалить.
- **Новая группа** (`NewGroupPage`), **поиск** (`SearchPage`, FTS5 ядра),
  **статусы** (`StatusPage`, за сутки; текстовый свой), **вложения**
  «место» (`Geolocator`, без карты 2.16) и «контакт» (vCard с `waid`).

**Редизайн (2026-11-11, по просьбе пользователя; отступление от 2.16):**
шапка чата как в мессенджерах (аватар 51.2, имя, «в сети» / «был(а)», у
группы «N участников, M в сети»); входящие в группе — хвостик снизу у
аватара автора, линия под именем; время и галочки фото/видео — полосой под
картинкой; микрофон — вибрация вместо звуков, касание сужает поле и открывает
подсказку, запись убирает поле, слайд вправо тянет микрофон, вверх —
блокировка («отправить» / «отмена»); страница сведений — верх как у экрана
звонка (полное фото во всю ширину), прилетает из шапки чата; аудио на
вкладке медиа открывает чат и подсвечивает сообщение; экран звонка —
половины падают с отскоком и разъезжаются при уходе; «профиль» в меню чатов.
Без «двери» (`App::Seamless`): текущая страница снимается в
`RenderTargetBitmap`, следующая приходит без перехода фрейма и рисует снимок
под собой — сведения вылетают из шапки чата (и назад так же), экран звонка
падает на отъезжающий и темнеющий чат (два отскока 16 и 5), при завершении —
обратно; обе половины чёрные под своим содержимым — чат сквозь них не виден.
Полёт сведений настоящий: аватар и имя шапки чата в снимок не попадают
(скрыты перед ним) и летят на свои места — фото к центру будущего большого,
вырастая по пути (положение опережает размер), назад так же. Под фото —
пивот «профиль» / «медиа». У страницы свой прокрутчик над фото и пивотом:
сначала складывается фото (его заменяет компактная шапка — аватар, имя,
статус из шапки чата), списки вкладок до этого выключены; потом листаются
только они, а фото возвращается лишь жестом вниз от начала списка
(цепочка прокрутки платформы; передача — со следующего жеста). Запись голосового: блокировка — капсула с замком над микрофоном,
отмена только свайпом (и в блокировке, от «отправить»).

**Просмотр медиа (2026-11-13, `ChatMediaPage`, U4 §4.5; собрано для ARM, на
телефоне не проверено):** фото и видео чата по одному, от старых к новым, из
вкладки медиа и по касанию фото/видео в пузыре; увеличение до 4×; поверх —
«N ИЗ M», название группы, подпись, «кто, когда» и меню (сохранить,
переслать, поделиться, удалить), касание прячет. Видео — превью и кнопка:
играет приложение телефона. Иначе, чем в плане: страницы — `FlipViewItem`,
созданные в коде (у `FlipView` нет `ContainerContentChanging`), полная
картинка только у текущей; затенения — градиенты вместо PNG 2.16; подпись —
простой текст с эмодзи, без разметки; сообщение старше последних 150 медиа
чата открывается на самом новом; об удачном сохранении ничего не говорится
(строки для этого нет).

**Остальное из списка (2026-11-13; собрано для ARM, хост-тесты проходят, на
телефоне не проверено):**

- **Подвал адресной книги** (`Services/BookFooter`) на странице человека:
  его другие номера (касание — звонок телефоном), почта, адреса (карта),
  сайты. Человек ищется по номеру (`Data/phonematch`) во всей книге. Без
  дня рождения и заметок; меню «позвонить / SMS» нет — сразу звонок.
- **Журнал звонков человека** там же: последние 10 строкой «слово, время»
  (вместо `ContactCallLogView` 2.16 со значками).
- **Обрезка** (`Pages/CropPage`): квадрат во всю ширину, картинка двигается и
  увеличивается до 4×; «готово» снимает квадрат как нарисован
  (`RenderTargetBitmap`), без арифметики по пикселям файла. Фото профиля —
  JPEG шириной экрана; **свой стикер** («+» на вкладке стикеров) — PNG
  512×512 → WebP ядром (`sup_image_png_to_webp`), весь квадрат, фон не
  вырезается.
- **Статусы**: фото или видео своим статусом (кнопка на `StatusPage` →
  пикер → `SendMedia` в `status@broadcast`, список получателей как у
  текстового); касание фото статуса открывает `ChatMediaPage` по чату
  статусов (по одному; видны и статусы старше суток, пока они в `sup.db`;
  без имени автора в подписи).
- **Звонки**: «удалить журнал звонков» (`ClearCalls`, протокол 19); «назад»
  с экрана идущего звонка возвращает страницу под ним, звонок продолжается,
  сверху остаётся баннер «вернуться к звонку» (`InAppBanner::UpdateCall`,
  ключ `SupReturnToCall`).

- **Вложения** (по проверке на телефоне): каждая плитка открывает своё
  (вид — в `Tag` плитки), плитки — квадраты от ширины панели. **Место** —
  страница с картой (`Pages/LocationPage`), как в
  Telegram для Android: булавка стоит в центре, карта двигается под ней;
  «отправить своё место» с точностью, пока булавка на положении телефона,
  иначе «отправить это место» с координатами; круглая кнопка возвращает к
  себе. Карта — тайлы OpenStreetMap, разложенные самой страницей
  (`Data/tilemath`, хост-тест): `MapControl` телефона без токена магазина
  был чёрным, грузился секунды, а после ухода со страницы приложение
  падало с `RPC_E_WRONG_THREAD` (Lumia 930). Масштаб — целыми уровнями
  (щипок, двойное касание). Без списка мест рядом и поиска.

Не сделано: приглашения и страница сведений для людей без WhatsApp
(`book:`), разметка в подписи просмотра. Эмулятор пакет больше не принимает
(зарезервированные capability звонков) — проверка только на телефоне.

## Источники

- Эталон: `C:\Users\yarch\Downloads\whatsapp.xap` (2.16.14), декомпиляция
  `..\WhatsAppDecompilated\216`; снимок `WhatsApp-Windows-Phone-1024x616.jpg`.
- SDK: `Windows Phone Kits\8.1\References\CommonConfiguration\Neutral\Windows.winmd`,
  `Windows Phone Kits\8.1\Include\abi\Xaml\Design\themeresources.xaml`;
  `Microsoft SDKs\Windows Phone\v8.0\Design\…\ThemeResources.xaml` (тема Silverlight).
- [Porting Windows Phone Silverlight XAML and UI to Windows Runtime 8](https://learn.microsoft.com/en-us/previous-versions/windows/apps/dn762319(v=win.10))
  — ×0.8, ширины 384…600, `BitmapIcon` вместо `OpacityMask`,
  `CommandBar`/`AppBarButton`, наклон в шаблонах, `Pivot`, `SemanticZoom`.
- [Case study: Bookstore1](https://learn.microsoft.com/en-us/previous-versions/windows/apps/dn763908(v=win.10))
  и [Bookstore2](https://learn.microsoft.com/en-us/previous-versions/windows/apps/dn919898(v=win.10))
  — таблица стилей текста, `SemanticZoom` + `JumpListItem*Converter`.
- [Incremental loading / ContainerContentChanging (8.1)](https://learn.microsoft.com/id-id/previous-versions/windows/apps/dn535964(v=win.10))
  — фазы, `InRecycleQueue`, не больше трёх фаз.
- [How to name resources using qualifiers](https://msdn.microsoft.com/en-us/windows/apps/hh965324)
  — `scale-100/140/240`, выбор «свой или ближайший больший».
- [Inverted lists](https://learn.microsoft.com/en-us/windows/apps/develop/ui/controls/inverted-lists)
  — `KeepLastItemInView` только с Windows 10 1607.
- [Color fonts (Murray Sargent)](https://learn.microsoft.com/en-us/archive/blogs/murrays/color-fonts)
  — COLR/CPAL в 8.1, оттенки кожи в DirectWrite — с Windows 10.
