# M5: экран звонка на живом фоне — план

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `CallScreenPage` на шуме Перлина мастера: палитра по состоянию звонка (изумруд / из фото / красная), имя с квадратом фото, плитки модерн-Metro; видеозвонок — видео собеседника во весь экран, строка из четырёх значков, своё окно камеры, которое всегда притягивается к стороне.

**Architecture:** правила - чистые функции в `Sup/Data` с хост-тестами: палитра из пикселей фото (`callpalette`), что показывать по `CallState` (`callview`: оттенок, видеорежим, «камера выключена»), где стоит своё окно (`selfwindow`). `NoiseBackground` учится брать любую палитру и не рисовать, пока закрыт видео. `CallScreenPage` перестраивается на месте: одно дерево поверх шума вместо частей 2.16 и полос 2.18; поведение звонка (`CallService`, `CallVideo`, «назад», баннер, ответ сообщением, звонок и вибрация) не меняется.

**Tech Stack:** C++/CX + XAML (MSVC 2013, `v120_wp81`), Direct3D 9_3 (`NoiseRenderer`), `Windows.Graphics.Imaging`, googletest (`tests/build.cmd`).

**Spec:** `docs/superpowers/specs/2026-11-17-m5-call-screen-design.md` (макет: https://claude.ai/artifact/AZqrhr286Qt9zV2pTV9cvh, версия 12).

## Global Constraints

- MSVC 2013: без `noexcept`, `constexpr`, неявных move, потокобезопасных локальных static; `Sup/Data` - C++11 без WinRT (`-Werror=c++14-extensions`).
- UI-поток не ждёт: декодирование фото и расчёт палитры - в продолжениях задач, на UI только `SetPalette`.
- Числа - макета ×1.6: поля 19.2; строка состояния Semibold 14.4 заглавными, белый 85 %; имя `Segoe WP L` 57.6; номер 17.6 белый 62 %; квадрат фото 92.8, зазор 16; плитки - зазор 6.4, высота = ширина / 1.76, фон белый 14 %, включённая белая с чёрным, значок 24 сверху слева, слово 17.6 снизу слева, отступ 6.4; «завершить» #e51400, высота 64, значок 25.6, слово 20.8; входящий: «ответить» #1a8f3a, «отклонить» #e51400, «ответить сообщением» белый 14 %, все 64 высотой, слово 20.8.
- Видеозвонок: строка из 4 одинаковых плиток высотой 60.8, значок 28.8 по центру, слов нет (`AutomationProperties.Name`); не включённые - белый 14 % на шуме, чёрный 38 % поверх видео; имя одной строкой `Segoe WP L` 38.4; затемнения: сверху 192 (чёрный 55 % → 0), снизу 304 (0 → чёрный 60 %); управление прячется через 3 с.
- Своё окно 89.6 × 150.4, притяжение 70.4, поля 19.2, зазор над управлением 12.8; доезд ≈ 0.28 с, `ExponentialEase` EaseOut.
- Тень плиток и своего окна - `Assets/Shadow/layer1.png` (`NineGrid="9.167"`), сдвинутая на 3.2 вниз: `Margin="-4.583,-1.383,-4.583,-7.783"` (как `WaLayer1Style`, только 3.2 вместо 1).
- Шрифты по URI (`ms-appx:///Assets/Fonts/SegoeWP.ttc#Segoe WP L` и т. д.), никогда голое «Segoe WP ...».
- Отклик плиток - наклон (`PointerDownThemeAnimation` / `PointerUpThemeAnimation`, как `WaTiltButtonStyle`).
- Анимации только `Opacity`, `RenderTransform`, `Projection`; конечные значения ставить до `Begin` (память: на телефоне запись в конце доски не видна); `Motion::Enabled` уважать.
- Строки - ключи WhatsApp или `Sup*` во всех пяти `Sup/Strings/<lang>/Resources.resw`.
- Комментарии в коде английские, документы русские; у каждого нового заголовка - комментарий «почему так».
- Проверка: хост-тесты зелёные, `Sup.sln` ARM Debug собирается; на телефоне проверяет автор. Коммиты - в main.

## Review Focus

1. Фото собеседника приходит после того, как звонок закончился или страница ушла: палитра не применяется к следующему звонку (задача 5: сравнение `jid` и `_ended` перед `SetPalette`; проверка на телефоне).
2. Своё окно прижато к нижней стороне, управление прячется и показывается: окно ездит вместе со строкой, а не остаётся в воздухе и не наезжает (тест `SelfWindow.FollowsControls` в задаче 3).
3. Перетаскивание своего окна не прячет управление и не считается касанием видео (задача 6: `Tapped` у окна помечается обработанным, перетаскивание продлевает 3 с).
4. Голосовой звонок становится видео и обратно (апгрейд, собеседник выключил камеру): строка управления не прыгает между видами, шум снова рисуется (тесты `CallView.VideoCall*` в задаче 2; проверка на телефоне).
5. Серое фото или заглушка: изумрудный фон, а не серый (тест `CallPalette.GreyHasNone` в задаче 1).

---

### Task 1: Палитра из фото (`Sup/Data/callpalette`)

**Files:**
- Create: `Sup/Data/callpalette.h`, `Sup/Data/callpalette.cpp` (в `app_data` в `tests/CMakeLists.txt`, в `Sup.vcxproj` + `.filters` с `CompileAsWinRT=false`, как соседи).
- Test: `tests/tst_data.cpp`

**Interfaces:**
- Produces: `bool sup::data::callPalette(const uint8_t *bgra, int width, int height, uint32_t out[4]);` - пиксели `Bgra8` с прямой альфой, `width*height*4` байт; `true` и четыре `0xRRGGBB` от тёмного к светлому, или `false` - «чистого цвета нет».

Правило (решение плана; автор проверит на телефоне):
- Пиксель голосует, если альфа ≥ 128, HSL-насыщенность ≥ 0.25 и светлота в [0.12, 0.88]. Голосующих < 8 % непрозрачных пикселей → `false`.
- Гистограмма оттенка: 36 корзин по 10°, вес пикселя = его насыщенность. Побеждает корзина с наибольшей суммой вместе с двумя соседями; оттенок = взвешенное среднее по этим трём корзинам (по кругу).
- Выход в HSL: насыщенность 0.85 у всех четырёх, светлота {0.16, 0.22, 0.30, 0.48} (полоса `kSupPalette`).
- Против бурого: у двух тёмных тонов оттенок из [20°, 60°) заменяется на 12° (глубокий красно-оранжевый; тёмный жёлтый и оранжевый при малой светлоте - это бурый и оливковый).

- [ ] **Step 1: тесты** (`tst_data.cpp`, хелпер `fill(r, g, b)` → 16×16 картинка одного цвета, хелпер `hsl(uint32_t)` → h, s, l):
  - `CallPalette.GreyHasNone`: `fill(128,128,128)` → `false`; чёрная, белая → `false`.
  - `CallPalette.SmallPatchHasNone`: серая 16×16 с 16 красными пикселями (6 %) → `false`.
  - `CallPalette.TransparentIgnored`: красные пиксели с альфой 0 и серые непрозрачные → `false`.
  - `CallPalette.HueKept`: `fill(220,30,30)` → оттенок `out[2]` в пределах 10° от 0°; `fill(30,80,220)` → ±10° от 223°; `fill(40,180,90)` → ±10° от 142°.
  - `CallPalette.CleanTones`: для каждого из трёх выше все `s(out[i]) ≥ 0.8`, `|l(out[i]) - {0.16,0.22,0.30,0.48}[i]| ≤ 0.02`, светлота строго растёт.
  - `CallPalette.BrownNotBrown`: `fill(107,68,35)` (бурый) → `true`, у `out[0]`, `out[1]` оттенок вне [20°, 60°), у `out[2]`, `out[3]` - в [20°, 40°] и `s ≥ 0.8`.
  - `CallPalette.MajorityWins`: 60 % синих, 40 % красных пикселей → оттенок ±10° от синего.
- [ ] **Step 2:** `tests/build.cmd` → не собирается (`callPalette` нет).
- [ ] **Step 3:** реализовать по правилу выше.
- [ ] **Step 4:** `tests/build.cmd`, затем `ctest` в `tests/out` → всё зелёное.
- [ ] **Step 5:** commit `feat(data): the call's palette from the peer's picture - one clean hue, never muddy`.

### Task 2: Что показывает экран (`Sup/Data/callview`)

**Files:**
- Modify: `Sup/Data/callview.h`, `Sup/Data/callview.cpp`
- Test: `tests/tst_chat.cpp` (рядом с `TEST(CallView, ...)`, хелпер `callIn`)

**Interfaces:**
- Produces в `CallView`:
  - `enum class CallTint { Sup, Photo, Error, Keep };` и поле `CallTint tint;`
  - `bool videoCall;` - `s.video || s.sendingVideo || s.peerVideo`, пока не `Ended`; после `Ended` - как было (`s.video || ...` по тем же полям).
  - `bool peerCameraOff;` - `videoCall && phase == Active && !s.peerVideo`.
- Правила `tint`: `Active` → `Photo`; `Ended` с «плохой» причиной → `Error`, иначе `Keep`; всё остальное (`Calling`, `Ringing`, `Connecting`, входящий) → `Sup`. Плохая причина: `rejected`, `timeout`, `busy`, `send_failed`, начинается с `relay_`, `media_`, `server:` (как `unanswered` в `SupCore/call/callbook.cpp`, плюс `rejected` и `timeout` для обеих сторон).
- `labelKey` входящего видеозвонка (`incoming && video`, `Ringing`) - `SupCallLabelIncomingVideo` (строку добавляет задача 5).

- [ ] **Step 1: тесты:** `CallView.TintRinging` (исходящий `Calling`, `Ringing`; входящий `Ringing` → `Sup`); `CallView.TintActive` (`Active` → `Photo`); `CallView.TintEnded` (`reason` `"rejected"`, `"timeout"`, `"relay_timeout"`, `"server:500"`, `"send_failed"` → `Error`; `"hangup"`, `""` → `Keep`); `CallView.VideoCall` (`video` → true; `sendingVideo` без `video` → true; ничего → false); `CallView.VideoCallKeepsRowWhenPeerStops` (`video`, `Active`, `peerVideo=false` → `videoCall` и `peerCameraOff`); `CallView.PeerCameraOffOnlyActive` (`video`, `Ringing` → `peerCameraOff` false); `CallView.IncomingVideoLabel`.
- [ ] **Step 2:** сборка тестов падает.
- [ ] **Step 3:** реализовать.
- [ ] **Step 4:** `tests/build.cmd`, `ctest` зелёные (старые `CallView.*` тоже).
- [ ] **Step 5:** commit `feat(data): the call screen's tint, video mode and the peer's camera off`.

### Task 3: Где стоит своё окно (`Sup/Data/selfwindow`)

**Files:**
- Create: `Sup/Data/selfwindow.h`, `Sup/Data/selfwindow.cpp` (в `app_data`, `Sup.vcxproj` + `.filters`).
- Test: `tests/tst_data.cpp`

**Interfaces:**
- Produces:
  - `struct SelfRoom { double left, top, right, bottom; };` - допустимые места левого верхнего угла окна.
  - `SelfRoom selfRoom(double pageW, double pageH, double winW, double winH, double margin, double top, double controlsTop, double gap);` - `left = margin`, `top = top`, `right = pageW - margin - winW`, `bottom = (controlsTop < 0 ? pageH - margin : controlsTop - gap) - winH`; `controlsTop < 0` - управление спрятано.
  - `struct SelfStick { int x; int y; };` - по оси: `0` к ближней стороне (левой / верхней), `1` к дальней (правой / нижней), `-1` свободно.
  - `SelfStick selfStick(double x, double y, const SelfRoom &r, double magnet);` - отпущенное окно: ближайшая из четырёх сторон тянет всегда, другая ось - только ближе `magnet` (тогда угол):
    ```
    ex = min(x - r.left, r.right - x); ey = min(y - r.top, r.bottom - y)
    nearX = (x - r.left <= r.right - x) ? 0 : 1; nearY = (y - r.top <= r.bottom - y) ? 0 : 1
    stick.x = (ex <= ey || ex < magnet) ? nearX : -1
    stick.y = (ey <  ex || ey < magnet) ? nearY : -1
    ```
  - `void selfPlace(const SelfStick &s, double x, double y, const SelfRoom &r, double *outX, double *outY);` - прижатая ось → её сторона `r`, свободная → `x`/`y`, зажатые в `r`.
  - `SelfStick selfStart();` → `{1, 1}` (правый нижний угол).

- [ ] **Step 1: тесты** (комната `{19.2, 40, 291.2, 500}`, магнит 70.4):
  - `SelfWindow.MiddleGoesToNearestSide`: `(150, 300)` → ровно одна ось прижата; `(30, 300)` → `{0, -1}`; `(280, 200)` → `{1, -1}`; `(150, 495)` → `{-1, 1}`.
  - `SelfWindow.NearTwoSidesIsCorner`: `(280, 480)` → `{1, 1}`; `(25, 50)` → `{0, 0}`.
  - `SelfWindow.PlaceKeepsFreeAxis`: `{0, -1}` в `(60, 300)` → `(19.2, 300)`.
  - `SelfWindow.FollowsControls`: `selfRoom(400, 666, 89.6, 150.4, 19.2, 40, 560, 12.8)` → `bottom` = 396.8; без управления (`controlsTop = -1`) → 496.4; `{1, 1}` ставится в `bottom` обеих комнат; свободная ось с `y = 450` в комнате с управлением зажимается до 396.8.
- [ ] **Step 2:** сборка тестов падает.
- [ ] **Step 3:** реализовать.
- [ ] **Step 4:** `tests/build.cmd`, `ctest` зелёные.
- [ ] **Step 5:** commit `feat(data): the own camera window's place - always on a side, a corner near two`.

### Task 4: `NoiseBackground` - любая палитра и пауза под видео

**Files:**
- Modify: `Sup/Controls/NoiseBackground.h/.cpp`, `Sup/Controls/NoiseRenderer.h/.cpp`, `Sup/Pages/SetupPage.xaml.cpp` (4 вызова: 219, 231, 443, 449), `Sup/Pages/AboutPage.xaml.cpp` (если зовёт `SetPalette`).

**Interfaces:**
- Produces:
  - `void NoiseBackground::SetPalette(const uint32_t rgb[4], bool animate);` (вместо `SetPalette(bool, bool)`; мастер передаёт `sup::data::kSupPalette` / `kErrorPalette`). Рендерер хранит копии: `uint32_t from[4], to[4]` в `Params` под `_lock`; одинаковая с текущей целью палитра - ничего не делает (как сейчас по указателю).
  - `void NoiseBackground::SetCovered(bool covered);` - `true`: поток рисования останавливается (как при `Unloaded`), `false`: запускается снова, если панель в дереве и приложение не приостановлено. `Suspending` / `Resuming` и `Loaded` / `Unloaded` учитывают `_covered`.
- Заливка без Direct3D (`_fill`) берёт средний цвет новой палитры (`ApplyFill`).

- [ ] **Step 1:** реализовать; шапки `NoiseBackground.h` и `NoiseRenderer.h` - сказать про любую палитру и `SetCovered` (зачем: видео поверх на 520-м).
- [ ] **Step 2:** `tests/build.cmd` + `ctest` (`noisemath` не меняется - зелёные), `MSBuild Sup.sln -p:Configuration=Debug -p:Platform=ARM` → 0 ошибок.
- [ ] **Step 3:** commit `feat(noise): any four-colour palette, and no drawing while covered`.

### Task 5: Голосовой экран

**Files:**
- Modify: `Sup/Pages/CallScreenPage.xaml`, `Sup/Pages/CallScreenPage.xaml.h`, `Sup/Pages/CallScreenPage.xaml.cpp`
- Modify: `Sup/Strings/{en-US,ru-RU,de-DE,es-ES,tr-TR}/Resources.resw` - `SupCallLabelIncomingVideo` («INCOMING VIDEO CALL» / «ВХОДЯЩИЙ ВИДЕОЗВОНОК» / «EINGEHENDER VIDEOANRUF» / «VIDEOLLAMADA ENTRANTE» / «GELEN GÖRÜNTÜLÜ ARAMA»), `SupCallUpgradeAccept` (turn on / включить / einschalten / activar / aç), `SupCallUpgradeDecline` (not now / не сейчас / nicht jetzt / ahora no / şimdi değil).

**Interfaces:**
- Consumes: `callView` (`tint`, `videoCall`, `peerCameraOff` - задача 2), `callPalette` (задача 1), `NoiseBackground::SetPalette(const uint32_t[4], bool)` (задача 4).
- Produces (для задачи 6): поля страницы `Noise`, `Content` (сетка поверх шума с полями 19.2), `StateBlock`, `HeadPanel` (имя `NameBlock`, номер `NumberBlock`, квадрат `AvatarImage`), `VoiceTiles`, `IncomingTiles`, `UpgradeTiles`, стиль страницы `CallTileStyle`; метод `void ApplyTint(sup::data::CallTint tint, bool animate);` и поле `bool _hasPhotoPalette; uint32_t _photoPalette[4];`.

Дерево (вместо `Top` / `Bottom` / `Stage` и картинки 2.16; `Backdrop` и `Dim` для прихода и ухода остаются):
- `c:NoiseBackground x:Name="Noise"` во весь экран, `ShowAll` при приходе; страница сама держит верх (`BarRoom`'s `ownTop`), строка состояния системы видна поверх шума.
- `Content`: сверху `StateBlock`, под ним `HeadPanel` (слева имя и номер одним блоком, `VerticalAlignment="Center"` относительно квадрата 92.8 справа, зазор 16, квадрат с тенью); снизу один из рядов плиток.
- `CallTileStyle` (ресурс страницы, `TargetType="Button"`): тень (Global Constraints), `Border` с `Background`, наклон; содержимое - `Grid` из значка (`SymbolIcon` в `Viewbox` 24, сверху слева) и слова 17.6 (снизу слева), отступ 6.4. Высота плиток в `VoiceTiles` ставится из `SizeChanged` ряда: `(ширина - 2 * 6.4) / 3 / 1.76`.
- `VoiceTiles`: динамик (`Volume`), микрофон (`Microphone`), видео (`Video`), под ними «завершить» (`Phone`) на три колонки. Включённая (динамик - `_speaker`, микрофон - `_muted`, видео - `sendingVideo`) - белый фон, чёрные значок и слово.
- `IncomingTiles`: «ответить» и «отклонить» рядом, «ответить сообщением» под ними (`OnAnswer`, `OnIgnore`, `OnTextReply` как сейчас). `UpgradeTiles`: `SupCallUpgradeAccept` (зелёная, `OnUpgradeConfirm`) и `SupCallUpgradeDecline` (белый 14 %, `OnUpgradeDeny`); строка состояния - `CallPeerRequestedUpgrade`, как сейчас.
- `Ended`: ряд плиток - `Opacity` 0.5 и `IsEnabled=false`, остальное как сейчас (2 с, тон, возврат).
- Палитра: `ApplyTint` в `Update`: `Sup` → `kSupPalette`; `Photo` → `_photoPalette`, если есть, иначе `kSupPalette`; `Error` → `kErrorPalette`; `Keep` → ничего. Первый вызов на странице - без перетекания, остальные с ним.
- Фото → палитра: и для маленького (`avatarPath` из `readChatHeader`), и для полного (`Profile.photo`) - `StorageFile::GetFileFromPathAsync` → `OpenReadAsync` → `BitmapDecoder::CreateAsync` → `GetPixelDataAsync(Bgra8, Straight, BitmapTransform{48×48, Fant}, IgnoreExifOrientation, DoNotColorManage)` → `callPalette` в продолжении (`use_arbitrary`) → на UI: если `jid` тот же и звонок не закончен - запомнить и `ApplyTint(текущий, true)`. Ошибка декодирования - палитры из фото нет.
- Приход: `Noise->ShowAll()`, `HeadPanel` и текущий ряд плиток входят доской (`Motion::AddBoardIn`, задержки 0 / 0.05 / 0.1). Входящий → разговор: новый ряд плиток входит доской. Уход - как сейчас по смыслу (уходит с экрана на снимок страницы), движется `Content`.

- [ ] **Step 1:** строки в пяти языках.
- [ ] **Step 2:** XAML и код по описанию выше; всё видео 2.18 (`Stage`, `TopBar`, `BottomBar`, `Bar*`) пока не трогать - задача 6 его заменит; голосовой вид должен работать сам.
- [ ] **Step 3:** шапки `CallScreenPage.xaml.h` и комментарий вверху `CallScreenPage.xaml` - новый облик и почему (спека M5).
- [ ] **Step 4:** `tests/build.cmd` + `ctest`; `MSBuild Sup.sln ... -p:Platform=ARM` → 0 ошибок.
- [ ] **Step 5:** commit `feat(call): the call screen on the living background - tint by state, the photo's palette, Metro tiles`.

### Task 6: Видеозвонок

**Files:**
- Modify: `Sup/Pages/CallScreenPage.xaml`, `.xaml.h`, `.xaml.cpp`

**Interfaces:**
- Consumes: всё из задачи 5; `selfRoom`, `selfStick`, `selfPlace`, `selfStart` (задача 3); `NoiseBackground::SetCovered` (задача 4).

Что меняется:
- Убрать `Stage` с `StagePhoto`, `TopBar`, `BottomBar`, кнопки `Bar*`, `SetVideoMode`'s раздвигание частей. `RemoteHost` (с `RemoteVideo` и его поворотом - код `UpdateVideo` про повороты и размер сохраняется) лежит над шумом во весь экран, под `Content`.
- Видео собеседника видно (`showRemote`, как сейчас) → `Noise->SetCovered(true)`, `HeadPanel` скрыт, вместо него `VideoName` (одна строка, `Segoe WP L` 38.4, `CharacterEllipsis`), затемнения `ScrimTop` / `ScrimBottom` видны; не видно → `SetCovered(false)`, голосовой вид.
- `videoCall` → вместо `VoiceTiles` ряд `VideoTiles`: камера (`RotateCamera`, `OnSwitchCamera`; видна, только пока мы шлём видео, иначе плитка неактивна), микрофон, видео, завершить - стиль `CallMiniTileStyle` (на основе `CallTileStyle`: высота 60.8, `Viewbox` 28.8 по центру, `AutomationProperties.Name` - нынешние слова кнопок). Поверх видео не включённые - чёрный 38 %, на шуме - белый 14 %.
- `peerCameraOff` → над `VideoTiles` строка `CallScreenPeerVideoPaused` с именем (19.2, белый, лёгкая тень); управление не прячется.
- Прятанье (только пока видео собеседника видно): `_barsTimer` 3 с (было 4); прячется `StateBlock`, `VideoName`, затемнения (`Opacity` → 0) и `VideoTiles` (уезжает вниз на свою высоту + 19.2 и гаснет, ≈ 0.3 с, `ExponentialEase` EaseOut); касание видео (`TapLayer`) при спрятанном - показать и завести 3 с, при видимом - спрятать сразу.
- Своё окно: `Preview` в `SelfHost` (`Grid` 89.6 × 150.4 с тенью, `TranslateTransform SelfMove`, `HorizontalAlignment=Left`, `VerticalAlignment=Top`), над `Content`. `ManipulationMode="TranslateX,TranslateY"`; `ManipulationStarted` → показать управление и продлить 3 с; `ManipulationDelta` → сдвиг, зажатый в `selfRoom`; `ManipulationCompleted` → `selfStick` с магнитом 70.4, доезд `selfPlace` (≈ 0.28 с). `Tapped` у `SelfHost` - `Handled`. Комната: ширина и высота страницы, `top` = высота строки состояния + 19.2, `controlsTop` = верх `VideoTiles` (с надписью «камера выключена», если видна) или `-1`, когда управление спрятано; при каждом показе / прятанье / смене размера окно переезжает по своему `SelfStick` (≈ 0.28 с). Начало - `selfStart()`; `SelfStick` помнится до конца звонка (поле страницы, сброс в `OnNavigatedTo` нового звонка). Окно видно, пока мы шлём видео; зеркало для передней камеры - как сейчас.

- [ ] **Step 1:** XAML и код по описанию; шапки `CallScreenPage.xaml.h` / `.xaml` - про видео, своё окно и паузу шума.
- [ ] **Step 2:** `tests/build.cmd` + `ctest`; `MSBuild Sup.sln ... -p:Platform=ARM` → 0 ошибок.
- [ ] **Step 3:** commit `feat(call): video on the living background - icon row, own camera window pulled to a side`.

### Task 7: Документы

**Files:**
- Modify: `CLAUDE.md` (абзац M5 после «Bubble parts»: что сделано и что ждёт телефона), `docs/superpowers/specs/2026-11-13-modern-metro-design.md` (шапка «Состояние»: M5 в коде, ждёт телефона), `docs/superpowers/specs/2026-11-17-m5-call-screen-design.md` (строка «Состояние»).

- [ ] **Step 1:** обновить три документа (решения плана, которых нет в спеке, - правило палитры задачи 1 и тень `layer1.png` со сдвигом 3.2 - дописать в спеку M5 как решения плана).
- [ ] **Step 2:** commit `docs(m5): the call screen built, waiting for the phone`.
