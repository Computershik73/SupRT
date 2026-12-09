# Страницы и переходы в WinRT XAML (WP8.1 и W10M): исследование

2026-12-08. Зачем: в Sup при переходах страница прыгает, сжимается и съезжает (About над главной,
просмотрщик фото и звонок над чатом, «вырастание» фото из айтема). Здесь собрано, как платформа
на самом деле ведёт страницы и переходы, — по первоисточникам, а не по документации. Что из этого
следует для нашего кода — в плане [`2026-12-08-page-transitions.md`](../plans/2026-12-08-page-transitions.md).

## 0. Коротко

1. **Системный переход анимирует не `RenderTransform` и не `Opacity` страницы, а отдельное
   свойство `UIElement.TransitionTarget`** (`Opacity`, `CompositeTransform`, `TransformOrigin`,
   `Clip`). Исключения: turnstile и Continuum ставят **свой `PlaneProjection`** на целевые элементы
   («clobber») и оставляют его после перехода.
2. **«Тишину» дают только два способа**: (а) нигде нет `NavigationThemeTransition` (NTT),
   (б) у навигации есть override-`NavigationTransitionInfo`, который не делает storyboard'ов.
   `App::Quietly` держится на (а): снимает NTT, а через 0.5 с после `Loaded` ставит обратно.
   Обе системы его подводят, каждая по-своему:
   - **8.1** (телефон автора): подстановки нет ([IDA 8.1]), но коллекции читаются, когда новая
     страница впервые раскладывается, — позже `Loaded`. Возврат NTT по таймеру — гонка, и автор
     подтверждает, что turnstile иногда всё же проигрывается.
   - **W10M**: ядро само подставляет NTT любой `Page` без своих `Transitions` ([src]). Способ (а)
     там не работает в принципе.

   Способ (б) одинаков на обеих системах.
3. **Override переживает навигацию**: `Frame.Navigate(type, param, info)` кладёт info в запись
   стека, и **Back по этой записи проигрывает тот же info**. Если info не передан, NTT записывает в
   текущую запись свой `DefaultNavigationTransitionInfo`. Отдельный «GoBackQuietly» не нужен.
4. **`RenderTargetBitmap.RenderAsync(element)` снимает не layout-прямоугольник элемента, а его
   inner bounds** — объединение всего, что нарисовали потомки, включая вылезающее за края. Снимок
   бывает больше страницы, и его (0,0) не совпадает с (0,0) страницы. Об этом API не говорит. Мы
   кладём снимок в начало страницы и `Stretch=Uniform` подгоняем под её ширину — отсюда «всё чуть
   меньше» и «всё выше». Это главный кандидат в корневую причину дефектов 1–3. Правило
   inner bounds взято из [src] (W10M); для 8.1 его подтверждает или опровергает журнал A1 плана.
5. В 8.1 **нет** ConnectedAnimation, `SuppressNavigationTransitionInfo`, `DrillIn`,
   `GoBack(info)`, переопределения `CreateStoryboardsCore`, Composition API. **Есть**
   `Frame.Navigate(type, param, info)`, наследуемый `NavigationTransitionInfo` (без своих
   storyboard'ов), `PageStackEntry.NavigationTransitionInfo` и присоединённые свойства Continuum и
   turnstile.
6. Ядро 8.1 и линия Win10 (WinUI 3) совпадают в том, что проверено в IDA: числа Continuum, логика
   выбора info. Расходятся в двух местах: подстановка NTT по умолчанию (п. 2) и info по умолчанию
   (8.1 — `Common`, Win10 — `Entrance`).
7. **То, что у нас сделано «страницей поверх страницы» (About, просмотрщик, звонок, карта), на
   платформе лучше делать не навигацией, а слоем над живой страницей** (§11). Снимок, тихая
   навигация и подгонка снимка тогда не нужны вовсе: под слоем настоящая страница, а не её
   картинка.
8. **Каталог всех рычагов** с состоянием у нас — §12. Из нового: «перо» turnstile уже размечено на
   строках главной, но выключено; `ExitElementContainer` в линии Win10 не работает; независимость
   анимации `Clip.Transform` подтверждена исходником (W10M; 8.1 — проба П4).
9. **Платформы.** Телефон автора — WP8.1, но Sup должен быть безупречен и на W10M. У каждого
   вывода указано, на какой системе он проверен:
   - [IDA 8.1] — бинарник 8.1;
   - [src] — WinUI, то есть линия W10M.

   Решения выбираются такие, что одинаково работают на обеих: слои (§11), override-info (§5),
   явный `ExitElement`, свои раскадровки только на независимых свойствах.
10. **Ревью всего движения Sup против системы и лучшие механизмы** — §14.

## 1. Источники и степень уверенности

| Метка | Источник | Что это |
|---|---|---|
| **[IDA 8.1]** | `Windows.UI.Xaml.dll` и `Windows.UI.Xaml.Phone.dll` из `Emulation\Images\flash.vhd` SDK 8.1 (x86, сборка 2014-04-18; раздел MainOS по LBA 88193), IDA 9.2 + Hex-Rays | бинарник, который исполняет эмулятор 8.1; символов нет, функции найдены по строкам и константам |
| **[src]** (= W10M) | [microsoft/microsoft-ui-xaml](https://github.com/microsoft/microsoft-ui-xaml) (MIT): `dxaml/phone/lib/ThemeTransitions.cpp`, `NavigateTransitionHelper.cpp`, `dxaml/xcp/dxaml/lib/Frame_Partial.cpp`, `dxaml/xcp/core/core/elements/{RenderTargetElement,LayoutTransition,ContentPresenter}.cpp` | исходник WinUI 3 — прямой потомок XAML Win10, которую исполняет W10M (целевая система, не телефон автора); потомок `Windows.UI.Xaml.Phone.dll` 8.1. Для 8.1 — подсказка, пока IDA или проба не подтвердили |
| **[IDL]** | `Windows Phone Kits\8.1\Include\abi\windows.ui.xaml.*.idl` | что доступно приложению 8.1 |
| **[мера]** | `experiments/bounds-probe`, заметки в памяти проекта | измерено на эмуляторе 8.1 |
| **[гипотеза]** | — | вывод, который ещё надо подтвердить кадрами (план, шаг A) |

Код ниже — из [src]. Где [IDA 8.1] показал отличие, оно оговорено.

## 2. Как `Frame` меняет страницу

`Frame` — это `ContentControl`. Стиль по умолчанию (`generic.xaml` SDK 8.1, стр. 5559): фон
`SystemColorWindowBrush`, `ContentTransitions = { NavigationThemeTransition }` — **turnstile
включён у любого фрейма с рождения**. Шаблон — `Border` (фон, рамка), в нём `ContentPresenter` с
`ContentTransitions="{TemplateBinding ContentTransitions}"`. Страница — `Content` этого
`ContentPresenter`.

**Синхронная часть `Navigate` / `GoBack`** ([src] `Frame_Partial.cpp`, всё в одном вызове на
UI-потоке):

1. `NavigationHistory` готовит pending-запись (тип, параметр, info).
2. `Navigating`, `Page.OnNavigatingFrom` у старой страницы — тут навигацию ещё можно отменить.
3. Страница берётся из кеша (`NavigationCacheMode`, `Frame.CacheSize`) или создаётся.
4. `ChangeContent`:
   - **если это Back** — override := `NavigationTransitionInfo` **текущей** записи (той, с которой
     уходим), `m_isLastNavigationBack = TRUE`;
   - `put_Content(new)` — старая страница выходит из дерева, новая входит;
   - `CommitNavigation` (стек обновлён);
   - событие `Navigated` → `OldPage.OnNavigatedFrom` → `NewPage.OnNavigatedTo`.

Ни измерения, ни отрисовки внутри `Navigate` нет. **Поэтому всё, что ставится в `Navigated` или
`OnNavigatedTo`** (наши `BarRoom`-поля, свойства для анимаций), **успевает до первого кадра новой
страницы.**

**Асинхронная часть — ближайший проход layout** ([src] `LayoutTransition.cpp`):

- Для уходящей страницы (`ProcessUnloadTrigger`) и входящей (Load) ядро собирает применимые
  переходы: `UIElement.Transitions` самого элемента плюс переходы для детей у родителя — у
  `ContentPresenter` это его `ContentTransitions` (`GetTransitionsForChildElementNoAddRef`).
- **Win10 (и W10M):** если у `Page` нет ни одного применимого перехода, ядро **подставляет NTT по
  умолчанию** (`AppendAllTransitionsNoAddRefs`). Это сделано даже для первой страницы при выгрузке.
  **[IDA 8.1]: в ядре 8.1 строки `NavigationThemeTransition` нет вовсе — подстановки нет.**
- Для каждого применимого перехода вызывается `Transition::CreateStoryboard(element, trigger, ...)`,
  и storyboard'ы запускаются. **Старая страница остаётся в дереве как «выгружаемый» ребёнок
  `ContentPresenter`, пока не кончатся её storyboard'ы**, и только потом удаляется
  (`RemoveUnloadedElement`). Если storyboard'ов нет, она исчезает в тот же проход.
- Анимируется `(UIElement.TransitionTarget).*`. Это отдельный слой поверх `RenderTransform` и
  `Opacity` элемента: наши локальные значения переход не трогает, а его значения пропадают вместе с
  его storyboard'ами.

## 3. `NavigationThemeTransition` — кто решает, какой переход играть

`NavigationThemeTransition.CreateStoryboard` работает только для `Load` и `Unload` и только когда
элемент — `Page` в `Frame`.

**8.1, [IDA 8.1]** — `Windows.UI.Xaml.Phone.dll`, функция `0x10081627`:

1. `frame.GetNavigationTransitionInfoOverride(&info, &isBack)`. Если override есть — берём его.
2. Иначе ищем NTT в `Transitions` **текущей страницы фрейма** (она уже новая), а если его там
   нет — в `Frame.ContentTransitions`. Коллекция просматривается с начала; первый найденный
   непустой `DefaultNavigationTransitionInfo` **записывается в текущую запись стека**
   (`SetNavigationTransitionInfoOverride`).
3. Ничего не нашлось — `CommonNavigationTransitionInfo` (turnstile).
4. `info.CreateStoryboards(element, trigger)`, где trigger =
   `Unload ? (isBack ? BackNavigatingAway : NavigatingAway) : (isBack ? BackNavigatingTo : NavigatingTo)`.
5. Глобальные списки stagger-, exit- и entrance-элементов очищаются.

**Win10 / W10M, [src]** — то же, но:
- коллекция просматривается с конца;
- если override нет, анимация не играет только при первой навигации вперёд (`isInitialPage`);
- по умолчанию берётся `EntranceNavigationTransitionInfo` (въезд на 140 DIP и проявление), а не
  turnstile;
- плюс подстановка NTT ядром (§2).

Следствия:
- **Info выбирается по новой странице, а играют его обе стороны.** Уходящая страница анимируется
  тем же info, что и входящая (у info четыре ветки).
- **Back повторяет info записи**, с которой уходим: в 8.1 и Win10 это либо override, переданный в
  `Navigate`, либо `DefaultNavigationTransitionInfo`, записанный туда NTT.
- **Чтобы на W10M шаг прошёл без анимации, override обязателен.** Снять коллекции недостаточно:
  ядро подставит NTT, а тот возьмёт `Entrance`.

## 4. Системные переходы 8.1 с числами

Числа из [src]. Для Continuum они совпадают с [IDA 8.1] (`0x10088e59`: фон 0.9 с 267 мс, цель 1.5).

| Info | Вперёд, уходящая | Вперёд, входящая | Назад |
|---|---|---|---|
| `CommonNavigationTransitionInfo` (turnstile) | `PlaneProjection.RotationY` 0 → 50° за 128 мс (ось X −0.1, Z −100), затем скрыта | невидима до 128 мс, затем −80° → 0 к 556 мс (ExponentialEase 6) | зеркально; элементы `IsStaggerElement` поворачиваются «пером» со сдвигом 33 мс |
| `ContinuumNavigationTransitionInfo` | фон (страница) — opacity 1 → 0 к 250 мс; `ExitElement` улетает: RotationX 0 → 80, TranslateY 0 → 200, Scale 1 → 1.5, исчезает к 120 мс | **страница: Scale 0.9 → 1 с 267 до 617 мс (CircleEase)**, невидима до 267 мс; элемент `IsEntranceElement`: из Scale 1.5, TranslateY 200 → −40 → 0, RotationX −50 → 0 | уходящая: TranslateY 0 → 200 и исчезает к 250 мс; входящая: невидима до 267 мс, затем проявление к 617; exit-элемент: RotationX −90 → 0 и TranslateY −20 → 0 |
| `SlideNavigationTransitionInfo` | видна 250 мс, затем скачком скрыта | TranslateY 200 → 0 с 250 до 600 мс (ExponentialEase 6), видна с 250 мс | уходящая: съезжает вниз и скрыта на 250 мс; входящая: появляется на 250 мс |
| базовый `NavigationTransitionInfo` | storyboard'ов нет | нет | нет |

turnstile, Slide и Continuum на время анимации делают страницу `IsHitTestVisible=False`
(ключевой кадр на 0 мс).

Присоединённые свойства (Phone DLL):
- `CommonNavigationTransitionInfo.IsStaggerElement` — элемент участвует в «пере» turnstile.
- `ContinuumNavigationTransitionInfo.IsEntranceElement`, `IsExitElement`, `ExitElementContainer`
  (на `ListView`: exit-элементом становится нажатый айтем) и `ExitElement` у экземпляра info.
- Списки этих элементов **глобальные и общие для процесса**, их чистит каждый запуск NTT.
- Continuum **затирает `Projection`** у entrance- и exit-элементов своим `PlaneProjection` и
  оставляет его там после перехода. turnstile поступает так же со stagger-элементами. Элемент с
  `PlaneProjection` рисуется через 3D-путь (наш `Motion::BeginTurnstile` снимает свои проекции
  именно поэтому).

## 5. Где можно встроиться на 8.1

| Нужно | На 8.1 | Как |
|---|---|---|
| Свой переход на одну навигацию | частично | `Frame.Navigate(type, param, info)` (`IFrame2`, [IDL]) — любой из системных info с настройками (`ExitElement`, `IsStaggeringEnabled`); запоминается для Back |
| Навигация без анимации | да | override = **наш наследник `NavigationTransitionInfo`**: он переопределяет только `Get/SetNavigationStateCore`, а `CreateStoryboards` достаётся от базы — пусто ([IDA 8.1], см. ниже; [src] `NavigationTransitionInfo_Partial.h` для W10M) |
| Свои storyboard'ы внутри системного перехода | **нет** | у `INavigationTransitionInfoOverrides` 8.1 только `Get/SetNavigationStateCore` ([IDL]); `CreateStoryboards` приватен |
| Переход по умолчанию для страницы | да | `<Page.Transitions><NavigationThemeTransition DefaultNavigationTransitionInfo=…/>` |
| Переход по умолчанию для приложения | да | `Frame.ContentTransitions = { NavigationThemeTransition }` |
| Back с другим переходом | косвенно | `BackStack[i].NavigationTransitionInfo` можно читать; запись создаётся `PageStackEntry(type, param, info)` ([IDL] `IPageStackEntryFactory`) — стек правится вручную |
| Своя анимация между страницами | да, вне системы | override без анимации плюс собственные storyboard'ы новой страницы **после её первого layout'а** (`Loaded` или `LayoutUpdated`); ушедшая страница к этому моменту уже вне дерева, видно её только снимком |
| ConnectedAnimation, Composition, `SuppressNavigationTransitionInfo`, `DrillIn`, `GoBack(info)` | нет | только Win10; `Suppress` и `DrillIn` на W10M существуют в бинарнике, но в metadata 8.1 их нет |

**Почему наследник «тихий» — по бинарнику 8.1** ([IDA 8.1], `Windows.UI.Xaml.dll`):
- NTT получает storyboard'ы через приватный `INavigationTransitionInfoPrivate`
  (IID `1AB93E41-46D2-4A19-B20A-E8D042FE5740`; в публичном IDL его нет). Его вызов —
  `vtbl+24` в `Windows.UI.Xaml.Phone.dll` `0x10081627`, после QI в `0x1008DA82`.
- Системные info из Phone DLL реализуют этот интерфейс сами. Наш наследник на C++/CX его не
  знает, и QI уходит во внутренний объект — базовый `NavigationTransitionInfo` ядра.
- QI базы (`0x107E7BE1`) отдаёт на этот IID собственный интерфейс (vtable `0x107E73C4`).
- Его единственный метод `0x107E7919` — `CreateStoryboards(element, trigger, storyboards)`:
  проверяет `"element"` и `"storyboards"` на null, поток, и зовёт виртуальный слот +32 объекта
  (vtable `0x107E73FC`, заполняется конструктором `0x107E724E`).
- В этом слоте `0x100AC965` — `return S_OK` без единого storyboard'а.

## 6. `RenderTargetBitmap`: что именно попадает на снимок

[src] `RenderTargetElement.cpp`, `CRenderTargetElementData::UpdateMetrics`:

```cpp
if (!CUIElement::IsInTransform3DSubtree(m_pRenderElement, NULL))
    m_pRenderElement->GetInnerBounds(&elementBounds);      // всё, что нарисовали потомки
else
    elementBounds = {0, 0, NWComputeElementSize()};        // только layout-размер
...
if (elementBounds.left != 0 || elementBounds.top != 0)
    translate(-elementBounds.left, -elementBounds.top);    // начало снимка = левый верх inner bounds
```

- Снимок покрывает **inner bounds**: прямоугольник содержимого элемента плюс внешние границы всех
  потомков (их `RenderTransform`, сдвиги за пределы, отрицательные поля). **Собственный `Clip`
  элемента не учитывается** (он входит в outer bounds), а `Clip` потомков учитывается.
- Поэтому `PixelWidth / RawPixelsPerViewPixel` может быть **больше `ActualWidth`**, а пиксель
  (0,0) снимка может лежать **левее и выше** (0,0) элемента. `RenderTargetBitmap` не сообщает ни то,
  ни другое.
- Если элемент или его предок под `Projection` (3D-поддерево) — снимок ровно layout-размера, а
  вылезающее обрезается.
- `RenderAsync(null)` снимает **корень всего окна** (`GetMainRootVisual`).
- Лимит текстуры — `min(MaxTextureSize, 4096)`: телефону хватает.
- Кандидаты на «вылезание» у нас: тени слоёв (`WaLayer*Style`, NineGrid за краями), панели,
  отодвинутые `RenderTransform`'ом (`TopMove.Y = -200` и т.п.), заголовки пивота шире экрана,
  панели эмодзи и вложений под экраном.

Это **[гипотеза]** для дефектов 1–3: проверяется логом `PixelWidth/PixelHeight` против
`ActualWidth/ActualHeight × RawPixelsPerViewPixel` (план, шаг A). Механизм же — [src]. Ту же ошибку
дважды «лечили» подгонкой полей (`CallScreenPage::Arrive`, 2026-11-18: «stretched over this page
(Fill) it came back taller and shifted up»).

**Как получить снимок, совпадающий с экраном:** снимать элемент, у которого inner bounds заведомо
равны его прямоугольнику. Подходит сам `Frame`: корень его шаблона в SDK 8.1 — `Border` с
непрозрачным `Background` (фон даёт содержимое ровно размера фрейма). Если дать этому `Border`
`Clip` по его прямоугольнику, `Clip` ребёнка обрежет его outer bounds, а значит и inner bounds
фрейма. Тогда `RenderAsync(frame)` — это окно пиксель в пиксель, с началом в (0,0) окна
(`UseCoreWindow`), и снимок кладётся в координатах окна без всякого `Stretch`.

## 7. Окно и системные полосы

Измерено ранее ([мера], `experiments/bounds-probe`, `Controls/BarRoom.h`): в
`ApplicationViewBoundsMode::UseCoreWindow` окно занимает весь экран при любых барах, а
`VisibleBounds` исключает статус-бар, app bar и панель навигации. `StatusBar.HideAsync/ShowAsync`
асинхронны: бар появляется на несколько кадров позже, чем вернулась страница. Для переходов
важно одно: **при `UseCoreWindow` размер окна и фрейма не меняется ни от одного бара**, поэтому
снимок в координатах окна остаётся верным, какие бы бары ни показывала страница-получатель.

## 8. Чем WP8.1 отличается от W10M

Телефон автора — WP8.1 (как и эмулятор). W10M — вторая целевая система.

| | WP8.1 (телефон, эмулятор) | W10M |
|---|---|---|
| NTT, если у `Page` нет `Transitions` | нет ([IDA 8.1]: строки нет в ядре) | **подставляется ядром** ([src]) |
| Info по умолчанию в NTT | `Common` (turnstile) | `Entrance` (140 DIP вверх и проявление) |
| Анимация первой страницы | играет (8.1 не проверяет `isInitialPage`; приложение глушит её само) | не играет вперёд |
| Наследник `NavigationTransitionInfo` как «тишина» | база возвращает `S_OK` без storyboard'ов ([IDA 8.1], §5) | так же ([src]) |
| `App::Quietly` | гонка: коллекции читаются при первом layout новой страницы, после `Loaded`; NTT возвращается по таймеру 0.5 с, и turnstile иногда играет (наблюдение автора) | не работает: подстановка |
| `RenderTargetBitmap` | inner bounds — вероятно, проверить журналом A1 | inner bounds ([src]) |
| `ExitElementContainer` + `IsExitElement` | работает ([IDA 8.1] `0x1008B91F`) | не читается ([src]) |
| Перо turnstile (`IsStaggeringEnabled`) | те же числа ([IDA 8.1]: 33, −0.1, −100, −80, 50, 64, 278, Exp 6) | так же ([src]) |
| Пивот: смена вкладки | своя анимация (констант W10 в бинарнике нет); числа — проба П5 | `PivotAnimator` ([src]): уход 83 мс / 7 px, вход 767 мс / 20 px |
| Независимые анимации, `Clip.Transform` | проба П4 | да ([src]) |

## 9. Наше самописное и что есть в системе

| У нас | Зачем | Системная замена | Остаётся своим |
|---|---|---|---|
| `App::Quietly` (снять `ContentTransitions` и `Page.Transitions`, вернуть через 0.5 с после `Loaded`) | шаг без анимации | override-info без storyboard'ов в `Navigate`; Back проигрывает его сам | — |
| `App::GoBackQuietly` | тихий Back | обычный `GoBack()`: запись уже хранит тихий info | — |
| `App::RootFrame_FirstNavigated` (без turnstile для первой страницы) | первая страница без анимации | тот же тихий override для первой `Navigate` | — |
| `App::Seamless` + `TakeBackdrop`/`BackdropTop` + пять ручных `Image` | страница «над» предыдущей | ConnectedAnimation нет; снимок остаётся | снимок окна в координатах окна (§6), один общий элемент вместо пяти |
| `ChatMediaPage::Morph` (вырастание из айтема) | Continuum вырастания не умеет | нет | своя анимация; кроп айтема — анимацией `Clip` |
| Continuum имени чата и заголовка, `Slide`, `Common` | — | уже системные (`ChatPage::Open`, `Page.Transitions`) | — |
| `Motion::AddTurnstileIn` (вход первой страницы под сплешем) | turnstile первой страницы не виден | системный идёт под сплешем | остаётся |

## 10. Что вообще есть для движения в 8.1

Полный список из [IDL] `windows.ui.xaml.media.animation.idl` и что из него годится нам.

**Независимые анимации** (идут в потоке композиции и не замирают, когда занят UI-поток). По
документации MSDN «Storyboarded animations» независимы анимации:
- `Opacity`;
- подсвойств `RenderTransform`, `Projection`, **`Clip`** (его `Transform`);
- `Canvas.Left`/`Top`;
- цвета `SolidColorBrush`;
- `ObjectAnimationUsingKeyFrames` и анимации нулевой длительности.

Остальное (`Width`, `Height`, `Margin`, `Rect` клипа) — зависимые: они идут через layout на
UI-потоке и рвутся при любой нагрузке. Всё наше движение должно оставаться в этом наборе. Для
`Clip.Transform` это проверка П4 плана: сказано в документации, но в исходнике список целей
независимых анимаций я не нашёл.

**Переходы (`Transition`)** — система сама запускает их, когда элемент входит в дерево, выходит
из него или сдвигается в layout. **Уходящий элемент остаётся на экране, пока идёт его анимация** (§2).
- `EntranceThemeTransition` (`FromHorizontalOffset`, `FromVerticalOffset`, `IsStaggeringEnabled`) —
  вход детей панели и содержимого; «перо» по порядку.
- `ContentThemeTransition` — смена `Content` у `ContentControl`/`ContentPresenter`: старое уходит,
  новое входит. Подходит для смены вида внутри страницы (части листа на карте, день и месяц в
  `DayPicker`).
- `AddDeleteThemeTransition`, `ReorderThemeTransition`, `RepositionThemeTransition` — появление,
  удаление и перестановка элементов списка (`ItemContainerTransitions`). Первым уже пользуются звонки.
- `PaneThemeTransition` (`Edge`), `EdgeUIThemeTransition` — панель, въезжающая от края.
- `PopupThemeTransition` — для `Popup.ChildTransitions`.
- `NavigationThemeTransition` с тремя info (§3–§4) — только для страниц во `Frame`.

**Тем-анимации** — готовые storyboard'ы, которые запускает приложение:
- `FadeIn/FadeOut`;
- `PopIn/PopOut`;
- `PointerDown/PointerUp` (наклон при нажатии);
- `Reposition`;
- `SplitOpen/SplitClose`;
- `SwipeHint/SwipeBack`;
- `DragItem/DragOver/DropTargetItem`.

Числа у них из словаря движения Windows 8, а не Metro телефона. Для модерн-Метро (§5 его спеки)
`Motion` с числами макета остаётся правильным выбором.

**Чего нет и не будет:**
- Composition API, `ConnectedAnimationService`, `ElementCompositionPreview` — Win10. На телефоне с
  W10M до них можно дотянуться по имени через `RoGetActivationFactory`, но это второй путь кода,
  которого нет ни у одного телефона на 8.1 и нет в эмуляторе. Не берём.
- Свой `Transition` или свой info со своими storyboard'ами — у `Transition` нет публичного
  конструктора, у info нет переопределения `CreateStoryboards` (§5).

## 11. Слой над живой страницей вместо навигации

`App::Seamless` придумали, потому что «новая страница поверх старой» навигацией не делается:
`Frame` после навигации держит в дереве одну страницу, а старую — только на время её перехода (§2).
Отсюда снимок и всё, что с ним случилось (§6). Но About, просмотрщик, звонок и карта по сути не
страницы, а **слои**: они лежат над страницей, из которой открыты, и уходят обратно в неё. В
платформе для этого есть прямой путь — свой элемент в визуальном дереве над `ContentPresenter`
фрейма.

- **Где.** Шаблон `Frame` (`generic.xaml`, стр. 5559) заменяется своим, где рядом с
  `ContentPresenter` страниц стоит `Grid` слоёв. `Window.Content` остаётся `Frame` — 26 мест вида
  `dynamic_cast<Frame^>(Window::Current->Content)` не меняются. Переходы страниц идут как прежде:
  они живут в `ContentPresenter` (`ContentTransitions` — через `TemplateBinding`).
- **Что получаем.**
  - Под слоем — живая страница в том месте, где она стоит. Подгонять нечего, снимать нечего.
  - Фото вылетает из настоящего айтема и садится в него же, с его настоящим положением на
    момент возврата: чат мог прокрутиться, пришло сообщение — значения не устаревают.
  - «Отъезд» страницы под звонком — `RenderTransform` самого `ContentPresenter` (независимая
    анимация живой страницы), а не картинки.
  - Нет ни тихой навигации, ни записи в стеке, ни `CallScreenPage`, вычищаемого из `BackStack`.
- **Чего это стоит.**
  - **Back.** Каждая наша страница подписывается на `HardwareButtons.BackPressed` в
    `OnNavigatedTo` и отписывается в `OnNavigatedFrom`. Ни один обработчик не смотрит на
    `args->Handled`. Под слоем страница не уходит и остаётся подписанной, а её обработчик стоит в
    списке раньше слоя: Back закрыл бы чат вместо просмотрщика. Поэтому в каждый обработчик
    страницы нужна первая строка «слой открыт — не моё» (около 20 файлов), а Back закрывает
    верхний слой из стопки.
  - **App bar.** `Page` можно держать в дереве и без `Frame`. Свои бары `Page` регистрирует при
    входе в живое дерево где угодно ([src] `UserControl_Partial.cpp` `RegisterAppBarsCallback` →
    `Page::RegisterAppBars`), так что `Page.BottomAppBar` просмотрщика, вероятно, переживёт
    перенос в слой. Какой бар телефон покажет, когда их зарегистрировано два (страницы под и
    слоя), неизвестно — это проверка О2 плана. Запасной путь: слой на время ставит свой бар
    странице под ним (`Page.BottomAppBar`) или прячет её бар и возвращает при закрытии.
    `BarRoom` при этом страницу не двигает (`BarRoom.h`: бар, показанный или спрятанный на
    остающейся странице, лежит поверх неё).
  - **Отрисовка.** Пока слой непрозрачен и стоит, страница под ним продолжает рисоваться
    (у XAML нет отсечения перекрытого). Тогда `ContentPresenter` получает `Opacity=0` и
    `IsHitTestVisible=False` (не `Collapsed`: от него список пересоберёт контейнеры и может
    потерять прокрутку). Проверка О1 — на Lumia 520.
  - **Приостановка.** Слой не входит в стек и после завершения процесса не восстанавливается:
    Sup вернётся на страницу под ним. Для просмотрщика, About и карты это правильно. Звонок
    поднимает `CallService`, пока звонок идёт.
  - **Переход на другую страницу из слоя** («в чат» со звонка, «переслать» из просмотрщика):
    слой закрывается, а фрейм навигирует под ним обычным системным переходом.
- **Что из навигации остаётся.** Тихий override (§5) нужен только первой странице и входу с
  мастера на главную. Всё остальное — системные `Common`, `Slide`, `Continuum`.

## 12. Всё, чем можно сгладить переходы: каталог рычагов

Источники этого раздела:
- **[src]** — `dxaml/phone/lib/ThemeTransitions.cpp` WinUI. Это исходник самих `Common`,
  `Continuum` и `Slide`, прямой потомок `Windows.UI.Xaml.Phone.dll` 8.1.
- **[src]** — `dxaml/xcp/core/animation/*.cpp` — правила независимых анимаций.
- **[IDA 8.1]** — там, где 8.1 расходится с исходником или где расхождение надо было исключить.
- **[IDL]** — `Windows Phone Kits\8.1\Include\abi`.

Столбец «у нас» — состояние в коде на 2026-12-08.

### 12.1 Системные переходы страниц

| # | Рычаг | Как работает | У нас | Что сделать |
|---|---|---|---|---|
| Н1 | info на одну навигацию: `Frame.Navigate(type, param, info)` | Перекрывает info страницы; запись стека хранит его, и Back проигрывает его же (§3) | `ChatPage::Open` (Continuum с `ExitElement`) | Слои (§11), `QuietTransitionInfo` для первой страницы |
| Н2 | **`ContinuumNavigationTransitionInfo.ExitElement`** — явный вылетающий элемент | И в 8.1, и в линии Win10 берётся первым ([src] `GetLogicalExitElement`; [IDA 8.1] `0x1008B91F`: сначала свойство info) | Да, в `ChatPage::Open` | Так и оставить: только этот путь работает на обеих линиях |
| Н3 | `ExitElementContainer="True"` на списке + `IsExitElement="True"` в шаблоне строки | [IDA 8.1] `0x1008B91F`: если `ExitElement` не задан, контейнеры обходятся с конца. Каждый QI'ится в `IListViewBase` и в приватный интерфейс `43D320F9-544B-4012-8217-6F0990D4B379` (в SDK его нет), который отдаёт контейнер строки. В нём `0x1008C09B` ищет потомка с `IsExitElement`. Какую строку отдаёт список — по MSDN нажатую, по бинарнику не проверено. **В линии Win10 ([src]) контейнеры только собираются в список, а читается один `ExitElement`** | Нет | не применять: на 8.1 работает, на W10M нет; явный `ExitElement` работает на обеих. D3 плана |
| Н4 | `IsEntranceElement` — что прилетает на новой странице | [src] `GetLogicalEntranceElement`: из глобального списка всех помеченных берётся первый, лежащий внутри анимируемой страницы | Заголовки `ChatPage`, `ChatInfoPage` | На странице — ровно один, иначе выигрывает тот, кто раньше зарегистрирован |
| Н5 | **«Перо» turnstile**: `CommonNavigationTransitionInfo IsStaggeringEnabled="True"` + `IsStaggerElement="True"` на строках | [src] стр. 557–760: берутся помеченные элементы, лежащие внутри страницы и пересекающие её прямоугольник. Каждый поворачивается сам, с шагом 33 мс (`TURNSTILE_FEATHER_OFFSET`). Без таких элементов — обычный turnstile всей страницы. `IsStaggeringEnabled` по умолчанию `FALSE` | Строки `ChatListPanel` и `PeopleList` помечены, но **ни один info не включает `IsStaggeringEnabled`**. Пометки сейчас ничего не делают | `IsStaggeringEnabled="True"` у info `SettingsPage`: тогда строки главной разлетаются пером при уходе в настройки и собираются при Back — нативный жест WP. Пометить и строки настроек |
| Н6 | `Pivot.SlideInAnimationGroup` (`GroupOne/Two/Three`) | Системный пивот при смене вкладки вводит элементы со сдвигом по группам | Шаблон строки в `WhatsApp.xaml:415,421` | Проверить, что так помечены строки всех четырёх вкладок главной |
| Н7 | `SlideNavigationTransitionInfo` | В 8.1 без параметров (`Effect` — только Win10) | Восемь страниц | — |
| Н8 | Окно «страница невидима» | Новая страница скрыта до 128 мс (Common), 250 мс (Slide), 267 мс (Continuum) (§4). Storyboard'ы ставятся на следующем проходе layout после `Navigate` (§2) | — | Работа в `OnNavigatedTo` задерживает **начало** перехода: нажатие → пауза. Тяжёлое — фазами списка (С1) и после первого кадра (П2) |
| Н9 | `NavigationCacheMode.Required`, `Frame.CacheSize` | Страница из кэша не строится заново: Back без перестройки дерева | Главная, чат, инфо, новая группа; `CacheSize = 1` | Достаточно |
| Н10 | `PageStackEntry` (`IPageStackEntryFactory`) в `Frame.BackStack` | Запись со своим info: какой анимацией уйдёт Back на эту страницу | `CallScreenPage` вычищается из стека | После слоёв не нужно |
| Н11 | `NavigationEventArgs2/NavigatingCancelEventArgs2.NavigationTransitionInfo` | Какой info выбран для этой навигации | — | Журнал A1 плана |

### 12.2 Анимации

| # | Рычаг | Как работает | У нас | Что сделать |
|---|---|---|---|---|
| А1 | **Точный список независимых анимаций** ([src] `CDoubleAnimation::FindIndependentAnimationTargetsRecursive`) | Независимо идут: `UIElement.Opacity`; `Canvas.Left/Top` — **только если родитель `Canvas`**; любое подсвойство `Rotate/Scale/Skew/Translate/CompositeTransform` в `RenderTransform`; **те же подсвойства у `RectangleGeometry.Transform` в `Clip`** (`ElementClip`); все свойства `PlaneProjection`; `TransitionTarget`. Цвет — только `SolidColorBrush.Color`, и не внутри `TextBoxView` ([src] `ColorAnimation.cpp`). Всё остальное — UI-поток | — | П4 плана подтверждена исходником. На эмуляторе 8.1 её всё равно прогнать |
| А2 | Зависимые анимации у нас | `Width`/`Height`/`Margin`/`Rect` перекладывают layout каждый кадр | `ChatInputPanel::Animate(..., dependent)` — `Width`; `Sup.xaml:176` — `Height` линии фокуса (длительность 0, безвредно) | `Width` поля ввода заменить на `ScaleX` или клип — проверить, где он играет |
| А3 | `Timeline.AllowDependentAnimations = false` | Глобально: зависимые анимации не проигрываются вовсе | — | В Debug — чтобы увидеть, что ещё зависимо: оно перестанет двигаться |
| А4 | `Storyboard.SkipToFill`, `Seek`, `SeekAlignedToLastTick` | Мгновенно в конечное или промежуточное состояние | Правило «конец до `Begin`» (память, спека M §8.3) | Прерывание анимации (Back посреди морфа) — `SkipToFill` вместо ручных значений |
| А5 | Easing системы | `ExponentialEase` (2/4/6/8, In/Out), `CircleEase`, `PowerEase` — те, что в переходах (§4) | `Motion` — Exp 6 | Морф и слои — на тех же кривых, что Continuum, чтобы стыковались |
| А6 | `CompositionTarget.Rendering` | Вызов на каждом кадре, на UI-потоке. Пока подписан, XAML рисует кадры без остановки | Карта, пробы | Только для следования за пальцем. Отписываться сразу, как движение кончилось |
| А7 | Тем-переходы внутри страницы | `ContentThemeTransition`, `EntranceThemeTransition`, `AddDelete`, `Reposition`, `Popup`, `Pane` (§10) | `AddDelete` у звонков | Где числа макета не заданы |

### 12.3 Отрисовка

| # | Рычаг | Как работает | У нас | Что сделать |
|---|---|---|---|---|
| О1 | `CacheMode="BitmapCache"` | Поддерево растрируется один раз; дальше его `Opacity`/трансформы стоят как одна картинка. Изменение внутри — перерисовка кэша. Увеличение мылит. Анимация внутри кэша независимость **теряет** ([src]: «only independent if hooked up to a non-HW cached UIElement») | Тайлы карты, проба D2 | Кандидаты — тяжёлые неподвижные слои под движением: подложка листа карты, сетка статусов при вылете фото. Никогда — над тем, что анимируется внутри |
| О2 | `UseLayoutRounding` | Положения округляются до пикселя экрана (при 2.4 — шаг 1/2.4 DIP) | 3 места | Конечные точки морфа и слоя — в пикселях экрана, иначе последний кадр отличается от layout на 1 px |
| О3 | `PlaneProjection`, оставленный переходом | Turnstile и Continuum ставят проекцию и не снимают (§4). Поддерево остаётся в 3D-режиме: снимок по layout-размеру (§6), другой путь отрисовки текста | — | Не снимок — не важно. Учесть при сравнении кадров |
| О4 | `Opacity=0` + `IsHitTestVisible=False` вместо `Collapsed` | Скрытое остаётся в layout, ничего не пересобирается | Слои (§11) | — |
| О5 | `DebugSettings`: `EnableFrameRateCounter`, `EnableRedrawRegions`, `IsOverdrawHeatMapEnabled` | Счётчик кадров потоков UI и композиции; перерисовываемые области; перерисовка | Только счётчик (`App.xaml.cpp:216`) | Переключатели в Debug-настройках: видно, что перерисовывается во время перехода |

### 12.4 Списки и картинки

| # | Рычаг | Как работает | У нас | Что сделать |
|---|---|---|---|---|
| С1 | `ContainerContentChanging` с фазами (`RegisterUpdateCallback`, `Phase`) | Строка заполняется по частям, кадр за кадром | 16 файлов | — |
| С2 | `ListViewBase.SetDesiredContainerUpdateDuration` | Бюджет одного кадра на фазы | Нет | Под переход — уменьшить: строки чата не съедают кадры Continuum |
| С3 | `ShowsScrollingPlaceholders` | Заглушки при быстрой прокрутке | Нет (по умолчанию) | — |
| С4 | `ItemsStackPanel.CacheLength` | Сколько экранов строк держать готовыми (буфер вне экрана) | Нет | Меньше на время открытия: первый layout короче, переход начнётся раньше |
| С5 | `ItemsStackPanel.ItemsUpdatingScrollMode` (`KeepItemsInView`, `KeepScrollOffset`) | Куда смотрит список при вставке | `ProbePage` | — |
| С6 | `BitmapImage.DecodePixelWidth/Height`, `DecodePixelType` (`BitmapImage2`), `ImageOpened` | Декод в нужный размер; событие, что картинка готова | `DecodePixelWidth` — 12 файлов | Передача морфа — по `ImageOpened` (план §2.3) |

### 12.5 Поток и время

| # | Рычаг | Как работает | У нас | Что сделать |
|---|---|---|---|---|
| П1 | `Frame.Navigate` синхронен | Конструктор, `OnNavigatedFrom/To` — до первого кадра перехода | — | Н8 |
| П2 | `CoreDispatcher.RunIdleAsync`, приоритет `Low` | Работа после того, как кадры и ввод обслужены | Нет | Отложенное после навигации: подкачка, «просмотрено», пересчёты |
| П3 | Слой над живой страницей | §11 | — | План |

## 13. Турникет: системный против нашего

**Системный** — `CommonNavigationTransitionInfo` в режиме «пера» ([src] `ThemeTransitions.cpp`
стр. 557–1125, константы стр. 8–12 и `NavigateTransitionHelper.h`). Ось и шаг сверены с бинарником
8.1 ([IDA 8.1], §4), коэффициент 0.5 — только по исходнику. Для элемента номер `k` (по порядку
регистрации `IsStaggerElement`, только видимые: внутри страницы и пересекающие её прямоугольник):

| | Вход (`NavigatingTo`) | Уход (`NavigatingAway`) | Back: вход | Back: уход |
|---|---|---|---|---|
| Проекция | новая `PlaneProjection`, `CenterOfRotationX = −0.1` (доля **ширины самого элемента**: ось на 10 % его ширины левее его края), `CenterOfRotationZ = −100` (ось за экраном — элемент идёт дугой в глубину) | так же | так же | так же |
| `RotationY` | −80 до `64 + 33k` мс, к 0 к `278 + 33k` мс, ExpEase 6 Out | 0 с `33k` мс к **+50** к `64 + 33k`, ExpEase 6 In | **+50** до `64 + 33k`, к 0 к `278 + 33k`, Exp 6 Out | 0 с `33k` к **−80** к `64 + 33k`, Exp 6 In |
| Прозрачность элемента | `TransitionTarget.Opacity`: 0 → 1 скачком в `64 + 33k` | 1 → 0 скачком в `64 + 33k` | как вход | как уход |
| Прозрачность страницы | 0 до 128 мс, затем 1 | 1 до 128 мс, затем 0 | как вход | как уход |
| Остальное на странице | не движется: появляется целиком в 128 мс | исчезает в 128 мс | | |

Числа: `TURNSTILE_MID_TIME = 128`, `END_TIME = 128 + 428 = 556`, `FEATHER_SCALE = 0.5`
(полвремени), `FEATHER_OFFSET = 33`, `OFFSET_IN = 80`, `OFFSET_OUT = 50`. Поворот одного элемента
длится **214 мс**. Вход первых строк начинается до показа страницы (64 мс < 128), так что первая
строка появляется уже почти повёрнутой. Направления: вперёд — уход по часовой (+50), вход против
(−80 → 0); Back — зеркально. Проекции система оставляет на элементах (§4, О3).

**Наш** — `Motion::AddTurnstileIn`. Он играет только при запуске (`MetroMainView::Intro`:
`Tabs` одним блоком, затем строки `ChatListPanel::RunIntro`). Возврат на главную из настроек —
системный turnstile **без пера**, потому что `IsStaggeringEnabled` нигде не включён (§12, Н5).

| | Системный | Наш | Что видно |
|---|---|---|---|
| Поворот одного элемента | 214 мс | **350 мс** | Наш в 1.6 раза медленнее, «вязкий» |
| Шаг между строками | 33 мс | **40 мс** | Перо растянуто |
| Ось X | −0.1 ширины **элемента** | левый край **панели списка** (`hinge`), для строки ≈ −0.04 | Другой радиус поворота |
| Ось Z | **−100** | **0** | Главное отличие на глаз: у системы строка выходит из глубины по дуге, у нас поворачивается плоско на месте, сильно сужаясь |
| Прозрачность | `TransitionTarget.Opacity` | `UIElement.Opacity` (стоп доски возвращает своё) | Не видно |
| Ворота страницы | до 128 мс ничего | нет: с 0 мс | У системы первые строки появляются почти развернутыми |
| Что крутится | только помеченные; остальное появляется целиком | `Tabs` (весь пивот с заголовком и вкладками) — как первый элемент | Заголовок и вкладки у нас поворачиваются вместе со списком как одна плита |
| Проекции после | остаются | снимаются (`BeginTurnstile`) | Наше лучше: без 3D-пути текст чётче (комментарий `Motion.h`) |
| Back из настроек на главную | перо, если включено | страница одним блоком | Сейчас нет пера вовсе |

`AddBoardIn` (вкладки звонка, плитки вложений, месяцы `DayPicker`) — не турникет, а «табло»
модерн-Метро (спека M §5), числа заданы макетом. Его это не касается.

**Вывод.** Турникет главной сделан вручную и отличается от системного числами (время, шаг, ось,
глубина) и составом (пивот вращается одной плитой). Системный путь есть и уже наполовину
размечен: строки `ChatListPanel` и `PeopleList` помечены `IsStaggerElement`. Не хватает только
`IsStaggeringEnabled="True"` у info настроек. Ручной нужен лишь при запуске: на 8.1 системный
turnstile первой страницы проигрывается под заставкой, поэтому `Intro` ждёт `WhenSplashGone`. Его
числа можно сделать системными: тогда запуск и Back из настроек будут одним и тем же движением.

## 14. Ревью: всё движение Sup против системы

Прошёл по всем местам, где Sup что-то двигает:
- 22 файла кода с раскадровками;
- 20 XAML с раскадровками и переходами;
- все обработчики `ManipulationDelta` и `PointerMoved`;
- оба `CompositionTarget.Rendering` вне проб.

Для каждого — что делает система (8.1 и W10M) и вердикт:
- **так и есть** — уже системное или верное;
- **числа** — механизм верный, числа не системные;
- **механизм** — есть путь лучше;
- **дизайн** — своё движение модерн-Метро по макету, системного аналога нет, менять не надо.

Числа модерн-Метро (ExpEase 6, «табло», `Roll`) — решение автора (спека M §5, память
«modern Metro = artifact numbers»). Их ревью не трогает: меняется только то, что подражает
системе и делает это неточно, или идёт по UI-потоку там, где может идти мимо него.

### 14.1 Навигация

| Место | Сейчас | Система | Вердикт |
|---|---|---|---|
| About, просмотрщик, звонок, карта, проба D2 | `App::Seamless`: снимок + `Quietly` | — | **механизм** → слои (§11). На обеих системах |
| Первая страница, мастер → главная | `Quietly`, снятие NTT | override-info (§5) | **механизм** → `QuietTransitionInfo`. На обеих |
| Чат, инфо | Continuum, явный `ExitElement` | то же | **так и есть**. Явный — единственный путь, который работает и на W10M |
| Настройки | `Common` без пера | `Common` с `IsStaggeringEnabled` | **числа** → D1 |
| Восемь страниц со `Slide` | `Slide` | то же | **так и есть** |
| Запуск: турникет главной | `Motion::AddTurnstileIn`: 350 мс, шаг 40, ось Z 0, пивот одной плитой | 214 мс, шаг 33, Z −100, ворота 128 мс, только строки ([IDA 8.1] = [src]) | **числа** → D2, плиты нет (решение автора 2026-12-08) |
| Шаги мастера (`SetupPage`) и новой группы (`NewGroupPage`) | Подражают пивоту. Уход 120 мс / 40 px, Exp 6 In + исчезание; вход 350 мс / 60 px, Exp 6 Out, проявление за половину | Пивот W10M ([src] `PivotAnimator`): уход 83 мс / 7 px линейно, прозрачность 67 мс; вход 767 мс / 20 px, сплайн (0.1, 0.9)(0.2, 1), прозрачность 333 мс. Пивот 8.1 — другая реализация, констант W10 в бинарнике нет | **механизм**: шаги — настоящие `PivotItem` залоченного пивота (`IsLocked`), смена — `SelectedIndex`. Тогда движение на каждой системе своё родное, подражать нечему. `NewGroupPage` уже стоит на системном пивоте с одной залоченной вкладкой. Проба П5: анимирует ли залоченный пивот смену из кода и что показывает в заголовке |
| Главная после мастера (`IntroFromSetup`) | строки: 60 px за 0.5 с + проявление | как «следующий шаг мастера» | следует за решением по шагам: тот же механизм или те же числа |

### 14.2 Внутри страницы

| Место | Сейчас | Система | Вердикт |
|---|---|---|---|
| Наклон при нажатии (пузыри, плитки, кнопки) | `PointerDown/UpThemeAnimation` | то же | **так и есть** |
| Затемнение 0.6 (`WaBareButtonStyle`) | мгновенно | — | **дизайн** |
| «Табло» (`AddBoardIn`): плитки звонка, вложения, месяцы `DayPicker` | `Projection`, Exp 6 | — | **дизайн**. Независимо |
| `Roll`: группа звонков, дни `DayPicker` | клип `ScaleY` | `AddDelete` — автор отверг 2026-11-17 | **дизайн**. Независимо на W10M; на 8.1 — П4 |
| Панели: строка ответа, вложения, поиск чата, «вниз», возврат списка, `TabsShift` | `TranslateTransform`, Exp 6, 250–350 мс | `PaneThemeTransition` и подобные — числа Windows 8 | **дизайн**. Независимо |
| Ширина поля ввода (`ChatInputPanel.xaml.cpp:490,509`) | `Width`, зависимая анимация | — | **механизм** → D5 |
| Пришло сообщение (`MessageListView` `OnArrived`) | новое поднимается на 64 px; остальные **прыгают** вверх на его высоту в один кадр (`ItemContainerTransitions` пуст) | `RepositionThemeTransition` двигает остальные к новым местам сам | **механизм** (кандидат): `RepositionThemeTransition` в `ItemContainerTransitions` — остальные едут, новое поднимается как сейчас. Проба П6 (перевёрнутый список, 500 строк, Lumia 520) |
| Клавиатура (`ChatPage::OnKeyboard`) | `Margin` скачком + `Input->Shift` за 250 мс, Exp 6 | Без `EnsuredFocusedElementInView` система сдвигает корень синхронно с клавиатурой — её кривая нам не дана | **числа**: снять burst выезда клавиатуры на 8.1 и W10M, подобрать время и кривую сдвига под неё. Проба П7 |
| Полоса под вкладкой эмодзи | сдвиг 250 мс | — | **дизайн** |
| `ProfilePhoto`: фото над страницей | масштаб 0.3 с, Exp 6, страница гаснет | — | уже слой (`SetZoomHost`). Тот же рецепт морфа, что у просмотрщика (ниже), — для единообразия |
| Глиссада окна своей камеры (`selfGlide`) | ключевые кадры, посчитанные заранее, — после отпускания идёт мимо UI-потока | инерция `ManipulationInertiaStarting` + `TranslationBehavior.DesiredDisplacement` | **так и есть**: наше точнее (пружина к углу) и уже независимо |

### 14.3 Жесты — главный класс находок

Пальцем у нас двигают через `ManipulationDelta` и `CompositionTarget.Rendering`, то есть **по
UI-потоку**: стоит потоку занять кадр, элемент отстаёт от пальца. В WinRT (8.1 и W10M) есть
движок, который ведёт касание **в композиторе**: DirectManipulation внутри `ScrollViewer`.
`ScrollViewer` — это не только список. Это общий механизм «тяни, отпускай, инерция, защёлкнись
в точке»:
- снап-пойнты: `HorizontalSnapPointsType`/`VerticalSnapPointsType`, `AreScrollSnapPointsRegular`,
  своя панель с `IScrollSnapPointsInfo`;
- `ViewChanging` — где окажется вид и идёт ли инерция (`IsInertial`);
- `ChangeView` — сдвиг из кода, с анимацией или без.

Всё это есть в IDL 8.1. Палец ведёт система, приложение только читает положение.

| Жест | Сейчас | Лучше | Проба |
|---|---|---|---|
| Баннер: смахнуть в сторону | `ManipulationDelta` X/Y, свой порог (треть, 300 DIP/с) | `ScrollViewer` по X: [пусто \| баннер \| пусто], снап по центру и краям. Отпущен у края — снят. Смахивание вверх — второй, вертикальный | П8 |
| Лист карты: тянуть вверх и вниз | `ManipulationDelta` Y + `Rendering` | `ScrollViewer` по Y над картой, снапы «закрыт / покой / открыт». Пустой верх контента без фона пропускает касания к карте | П9 |
| Карта: двигать и масштабировать | `ManipulationDelta` с `TranslateInertia` и `Scale`, раскладка плиток на каждом шаге | `ScrollViewer` с `ZoomMode="Enabled"` и большим полем: сдвиг, щипок и инерция в композиторе; плитки — по `ViewChanging`. Работа большая: мир шире любого поля, нужна перецентровка | П10, после П9 |
| Просмотрщик: потянуть, чтобы закрыть | `ManipulationDelta` Y на картинке, возврат 300 мс | При масштабе 1 тот же `ScrollViewer` фото даёт вертикальный ход: поле выше окна, снап по центру; `ViewChanging` гасит фон, отпуск дальше порога закрывает | П11 |
| Свайп пузыря для ответа | `ManipulationDelta` X | `ScrollViewer` на каждой строке из 500 — дорого | **оставить** |
| Микрофон: удержание, сдвиг, замок | `PointerMoved` | — | **оставить**: короткий ход, нужна точная граница |
| Окно своей камеры: перетаскивание | `ManipulationDelta` | 2D-`ScrollViewer` со снапами в углах | **оставить**: глиссада уже независима |

### 14.4 Морф фото — системный рецепт

Ближайший системный аналог нашего «вырастания» — `ConnectedAnimation` Win10 ([src]
`components/animation/ConnectedAnimation.cpp`, `ConnectedAnimationService.cpp`,
`DirectConnectedAnimationConfiguration_partial.cpp`). В 8.1 её нет, но рецепт переносится на
обычные раскадровки 8.1 и даёт одно и то же на обеих системах:
1. **Масштаб по осям отдельно**, по полным (необрезанным) прямоугольникам источника и цели:
   `scale.X = dest.W / src.W`, `scale.Y = dest.H / src.H`. Никакого «cover»-максимума — это наш П-3.
2. **Кроп — анимированный клип со вставками**: от вставок кропа источника (`clipped − unclipped`)
   к вставкам цели, делённым на масштаб. В 8.1 это `Clip.Transform` (§12 А1, П4).
3. **Перекрёстное проявление** снимка источника в цель на всё время полёта; цель скрыта, пока
   полёт не кончился.
4. **Время и кривая**: вперёд 300 мс, кубическая Безье (0.8, 0)(0.2, 1); обратно («Direct») 200 мс,
   (0.1, 0.9)(0.2, 1). В XAML 8.1 это `SplineDoubleKeyFrame` с `KeySpline` — та же кубическая
   Безье. Сейчас у нас 350 мс вперёд, 300 мс назад, Exp 6.

С живым источником (слои, §11) этого достаточно для точного морфа туда и обратно.

### 14.5 Итог ревью

- **Неродное, и есть родной путь:**
  - снимок и тихая навигация → слои и override-info;
  - турникет запуска → системные числа без плиты;
  - перо настроек выключено;
  - шаги мастера и группы подражают пивоту → настоящий пивот;
  - морф фото → рецепт `ConnectedAnimation`.
- **По UI-потоку, хотя может идти мимо:**
  - ширина поля ввода;
  - жесты баннера, листа карты, карты, закрытия просмотрщика → `ScrollViewer` и DirectManipulation.
- **Нужно сверить с системой замером:** сдвиг под клавиатуру; движение остальных строк при
  новом сообщении.
- **Своё и верное** (дизайн модерн-Метро): табло, `Roll`, панели, наклон, глиссада окна камеры.
