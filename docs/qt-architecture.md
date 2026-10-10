# Приложение на Qt + QtXAML

Приложение переписывается с C#/XAML на Qt (C++11) с XAML-интерфейсом через
мост QtXAML — так, как устроен EchoHelper
(`C:\Users\User\Documents\GitHub\EchoHelper`: его `CLAUDE.md`,
`docs/architecture.md`, `docs/conventions.md` — обязательное чтение). Ядро
`WaCore.dll` остаётся как есть: приложение зовёт его C API
(`native/WaCore/include/wa_core.h`, JSON — `docs/core-api.md`).

C#-проекты (`src/WhatsApp`, `src/WhatsApp.Uwp`) живут, пока Qt-версия не
догонит их по возможностям; потом удаляются. Поведение, тексты и вид — те же
(перечень — в инвентаризации C#-приложения, см. «Справочные отчёты»).

## Слои

Зависимости только вниз: **`app → client → core → common`**; `bridge`
использует только `app`.

```
src/common/   без Qt: trace.h (WA_TRACE)
src/core/     обычный Qt (QtCore), без WinRT — запрещено сборкой (CompileAsWinRT=false):
  wa/           coreapi (таблица функций WaCore), corecall (рабочие потоки вызовов),
                eventpump (поток wa_next_event), waclient (состояние, события, вызовы),
                mediastream (вложение кусками для видео: источник, запас 512 КБ,
                свои потоки чтения и поток закрытий)
  json/         терпимое чтение QJsonObject (как Core/Json.cs)
  text/         formats (время, даты, телефоны, служебные строки), markup (разметка
                WhatsApp и ссылки), names
  log/          журнал (LocalState\whatsapp.log, формат как у C#)
  settings/     настройки (QSettings ini в LocalState) + разовый перенос из LocalSettings
  net/          proxyaddress (адрес прокси, вставленный целиком: схема, логин, [v6]:порт)
  media/        lovit (таблицы LovitWebP / LovitLottie), webp, stickeranim (кадры
                WebP-анимации и Lottie, время), unzip (zip и gzip на zlib из Qt), qrcode,
                outbox (имена в папке исходящих LocalState\wa\outbox), imagesize
                (размер по заголовку: в какой размер разбирать превью из сообщения)
src/client/   то, к чему привязывается XAML: QObject-фасады и модели
  session       WaSession — контекст "wa" (q:Q.Context="wa")
  chatlistmodel, contactmodel, messagemodel, chatsession (DataContext ChatPage),
  settingsview, chatinfoview, membermodel, newchatview, newgroupview, forwardview, logview,
  mediaview (PhotoPage, VideoPage)
src/bridge/   QtXAML из EchoHelper\src\bridge — дословно, не переформатировать
              (отступления — в «Правилах моста» ниже)
src/app/      C++/CX (/ZW): App, pages/, controls/ (MessageBubble, Pic), converters,
              media/ (imageloader, bitmap, stickerplayer, remotestream, voicerecorder),
              platform/ (filepicking, outboxfiles - копия выбранного в outbox и превью
              видео, toasts, systemtray, launcher, back, settings migration)
src/pch_qt.h  PCH для core/ и client/
build/        common.props, qt.props, qt.targets (moc), как в EchoHelper
tools/check_bindings.py   из EchoHelper: каждый {Binding} разрешается
```

Если классу из `core` нужно тело на WinRT — объявление в `core` (обычный C++,
pimpl), определение в `app` (пример EchoHelper: `core/net/socket.h` и
`app/streamsocket.cpp`).

## Сборка

| | WP8.1 | Windows 10 (UWP) |
|---|---|---|
| Проект | `src/app/WhatsApp.Qt.vcxproj` | `src/app/WhatsApp.Qt.Uwp.vcxproj` (те же файлы) |
| MSBuild / набор | MSBuild 14, `v120_wp81` (компилятор VS2013 — C++11) | MSBuild 17 (VS2022), `v143`, SDK 10.0.22621, мин. 10.0.10586 |
| Qt | `C:\Qt\Qt5.6.3\5.6.3\winphone_arm`, только QtCore | `C:\Qt\Qt5.9.9\5.9.9\winrt_{armv7,x86,x64}_msvc2017`, только QtCore |
| Платформы | ARM (набора Qt для x86-эмулятора нет) | ARM, x86, x64 |
| Ядро | `native/out/wp81-arm/WaCore.lib` + DLL в пакет | `native/out/uwp-<arch>/…` |

- MSBuild 12 здесь не годится (нет XAML-целей VS2013): MSBuild 14
  перенаправляет `v120_wp81` сам. Если цели XAML не находятся — свойство
  `_CppCommonExtensionTargets` на `WindowsXaml\v14.0\…Cpp.targets`.
- Элементы проекта — по маскам с метаданными по папкам: `core/**`, `client/**`
  — `CompileAsWinRT=false`, свой PCH `pch_qt.h`, пустые `ForcedUsingFiles`,
  заголовки — `<QtMoc>qt</QtMoc>`; `bridge/Watcher.h` — `<QtMoc>xaml</QtMoc>`;
  `app/**` — `/ZW` и `pch.h`. Новый файл не требует правки проекта.
- Имена файлов в `src/` уникальны (moc и obj кладутся в одну папку).
- В пакет: `Qt5Core.dll`, `WaCore.dll`, `LovitTls.dll`, `LovitWebP.dll`,
  `LovitLottie.dll` (+ `libssl/libcrypto` для uwp-arm), как в C#-проектах.
- Идентичность пакетов — **та же, что у C#-приложений**
  (`ru.computershik.whatsappwp` / PhoneProductId 7b3e6a12-…, и
  `ru.computershik.whatsappuwp`), версия выше: обновление на месте сохраняет
  `LocalState\wa` — вход и переписку. На телефоне 8.1 на месте обновляет
  только `AppDeployCmd /update` (`/updatelaunch`); установка — `/install`,
  `/installlaunch` и окно средства развёртывания, которое ничего другого не
  умеет, — сначала удаляет установленное приложение с тем же
  PhoneProductId, а с ним и `LocalState` (`DeployApplication` в
  `Microsoft.Phone.Tools.Deploy.dll`), и лишь потом ставит зависимости,
  прогоняет crossgen и ставит пакет: не удалось что-то из этого — на
  телефоне нет ни приложения, ни данных.
- Пакет для Windows 10 подписан `WhatsApp_TemporaryKey.pfx` (CN=Computershik),
  пакет для 8.1 — **нарочно не подписан** (как у EchoHelper и как по
  умолчанию для Windows Phone). Средство развёртывания 8.1 (окно AppDeploy и
  AppDeployCmd, оба — через `Microsoft.Phone.Tools.Deploy.dll`) первым
  делом, ещё до телефона, проверяет подпись пакета, если это не фреймворк:
  `WinVerifyTrust` с `WINTRUST_ACTION_GENERIC_VERIFY_V2` — и отказывает,
  если подпись на этом компьютере проходит, то есть её сертификату он
  доверяет: «A packaging error prevented this application from installing»
  (по-английски и в русском окне: у сборки нет перевода). CN=Computershik
  делают доверенным там, где ставят пакеты для Windows 10 (на машине сборки
  он в доверенных корневых): отсюда подписанный пакет 8.1 не ставился, а с
  компьютера без этого сертификата тот же файл ставился.
  Телефону подпись не доходит в любом случае: для телефона 8.1 и новее
  средство распаковывает пакет (`makeappx unpack`), прогоняет crossgen и
  ставит свою перепаковку (`makeappx pack`, без подписи). Ещё два его
  обычая: зависимость (VCLibs) — первый `*.appx` с её именем и версией не
  ниже, без оглядки на архитектуру: в папке пакета и её подпапках, потом во
  всём SDK `WindowsPhoneApp\v8.1`; не найденная нигде тихо выпадает
  (телефон потом отказывает); crossgen берёт настройки из
  `WindowsPhoneApp\v8.1\Tools\MDILXapCompile`.
  `tools\check-wp81-deploy.ps1` повторяет без телефона всё, что средство
  делает на компьютере: манифест, подпись тем же вызовом, зависимости,
  crossgen и перепаковку; `build-all.cmd` запускает его после сборки для 8.1.
- После сборки: `tools/check_bindings.py` (0 проблем) и
  `native/tools/check_imports.py --arch arm` по exe (DLL из пакета — по их
  собственным экспортам).
- `core/` и `client/` проверяются и на столе: `tests\qt\build-tests.cmd all`
  (настольный Qt, QtTest, поддельный WaCore.dll; наборы VS2022, VS2013 и
  clang `-std=c++11`) — `tests/qt/README.md`.

## Правила моста (из EchoHelper и чтения Proxies.cpp/Runtime.cpp)

- Qt живёт на UI-потоке XAML. Никаких `exec()`, `QEventLoop::exec()`,
  `delete qApp`, блокирующих ожиданий на UI-потоке. Выход — только
  `qx::quit()`. Всё, что видит XAML, живёт на UI-потоке.
- Каждый вызов WaCore может блокировать: только на рабочих потоках
  (`corecall`), результат — обратно на UI-поток (`QCoreApplication::postEvent`
  или queued-сигнал). `wa_next_event` — свой поток (`eventpump`), выход по
  `requestInterruption` (таймаут ожидания 1000 мс / 0 при пачке, пачки до 200 — как
  в C#). Исключения — `start()` (локальные файлы, до первой страницы) и
  `wa_client_reconnect_now`, `wa_client_network_up`, `wa_client_set_foreground`
  (только отметка под коротким замком ядра: будят цикл соединения или ставят
  «в сети» в очередь его сокета; в очереди действий «в сети» и «не в сети»,
  пришедшие подряд, переставили бы два её потока).
- Очереди FIFO разведены так, чтобы короткое не ждало долгого
  (`core/wa/waclient.h`): хранилище (1 поток), отправка — текст, вложение,
  стикер, «повторить» (1: с ядром этапа «действия» это только строка «ещё не
  ушло», и один поток держит порядок сообщений), действия — правка,
  «прочитано», присутствие, реакции, чаты (2), свой профиль и новая группа
  (2), вложения по нажатию — голосовое, документ, просмотр, поток видео,
  кодирование (2), то, что качается само, — фото и стикеры ленты (2;
  не начатое после закрытия чата в ядро не идёт, отозванное «✕» альбома —
  тоже: `JobTicket`), аватарки (2), «✕» передачи (1: не ждёт запросов к
  серверу, а на потоке окна ждал бы замка хранилища ядра); у видео —
  чтения (2) и закрытия (1). Закрытие потока видео не ждёт идущего чтения.
- Разрешение имени в `{Binding x}`: `Q_PROPERTY` → слот/`Q_INVOKABLE` с 0–1
  аргументом (как ICommand) → динамическое свойство → роль модели → `row`.
- `Command="{Binding fn}"` выключается булевым свойством **`canFn`** (ровно
  `can` + имя с заглавной, тип ровно `bool`), иначе кнопка всегда включена.
- Свойство без NOTIFY читается один раз. Тип в `Q_PROPERTY` — как объявлен
  (`ChatListModel *`, без `wa::`).
- Модели — плоские `QAbstractListModel`. `rowsMoved`/`layoutChanged`/вставка
  ≥ 24 строк — полный сброс списка (теряется прокрутка): **перемещение — это
  удаление + вставка**, старые сообщения — пачками < 24 строк.
- `{Binding row}` не обновляется при вставках выше — параметр команды из
  строки только по устойчивому ключу (`jid`, id сообщения); клики — через
  `ItemClick` + `qx::rowOf`.
- `SelectedItem` TwoWay не работает — `SelectedIndex` или событие.
- Конвертеры значений (свои `IValueConverter` в `app`, подключённые в
  `pch.h` и `App.xaml`) есть: `BoolToVisibility`, `StringToVisibility`
  (непустая строка), `Not`, кисти по bool. Привязка к `Run.Text` — нет
  (собирать строку целиком или отдельные TextBlock).
- Картинки: в моделях — пути (строки), в XAML — свойство `app:Pic.Path`
  (загрузчик `app/media/imageloader`: кэш, WebP через LovitWebP на рабочем
  потоке). Движущиеся стикеры — `app/media/stickerplayer` (один таймер
  33 мс, кадры — из `core/media/stickeranim`), видео потоком —
  `app/media/remotestream` (IRandomAccessStream над `core/wa/mediastream`;
  чтения — в своей очереди потоков, проигрыватель ждёт их не на потоке
  окна). LovitWebP и LovitLottie грузятся при первой надобности
  (`LoadPackagedLibrary`): нет библиотеки — стикеры остаются превью. URI
  `ms-appdata:///local/…` тоже работает для `Image.Source`.
- Страница с собственным объектом (чат, сведения) получает
  `DataContext = qx::wrap(obj)` в `OnNavigatedTo` и отпускает его
  (`deleteLater`) в `OnNavigatedFrom`; `registerType/registerFactory` для
  этого не годятся. Чат отпускается `release()`: начатые отправки доходят и
  без страницы, а их неудача после её ухода — диалогом приложения
  (`WaSession::failed`), как статический `Say()` в C#.
- Мост — копия `EchoHelper\src\bridge` дословно, с тремя отступлениями
  (каждое помечено в коде): в `Proxies.cpp` таблица `TypeName` создаётся
  value-initialised (`new TypeName[SlotCount]()`: `String^` внутри должен
  начинаться с null), а в `Runtime.cpp` память последнего `qx::wrap()` отдаёт
  прежний proxy, только если его цель всё ещё этот объект
  (`qx::unwrap(s_lastProxy) == object`): иначе вид страницы, удалённый
  `deleteLater`, и вид следующей такой же страницы по тому же адресу давали
  мёртвый proxy — пустую страницу (настройки → назад → настройки).
  Третье — пространство имён `Q` (`Q.h`): `WhatsApp::QtXaml::Q`, в разметке
  `xmlns:q="using:WhatsApp.QtXaml"`. Открытый тип WinRT обязан лежать в
  пространстве имён, по которому назван его `.winmd` (у нас `WhatsApp.winmd`;
  у EchoHelper корень — `QtXaml`): с `QtXaml.Q` приложение работало, но
  средство развёртывания Windows Phone 8.1 пакет не ставило («Deployment
  optimization failed due to an assembly that's not valid») — его crossgen
  не находил тип. Проверка без телефона: `tools\check-wp81-deploy.ps1`.

## Код

- C++11 и пересечение Qt 5.6 / 5.9: нет `constexpr`, `noexcept`,
  `thread_local`, `namespace a::b`, `qAsConst`, `qOverload`,
  `QDeadlineTimer`, `QStringView`, `QRandomGenerator`, функторного
  `invokeMethod`; статические переменные функций не потокобезопасны (VS2013).
- `QT_NO_KEYWORDS`: `Q_SIGNALS` / `Q_SLOTS` / `Q_EMIT`.
- Русский текст в C++ — только в файлах UTF-8 **с BOM** и только через
  `QStringLiteral` (без BOM VS2013 портит `L"…"`, с BOM — портит узкие
  строки). Где можно — тексты в XAML.
- Комментарии — по-русски, как во всём репозитории; у каждого заголовка
  вводный блок «зачем он так устроен».
- Поведение — как у C#-приложения: константы (пачки, таймеры, размеры
  пузырей, кэш 24 МБ, …) — из инвентаризации.
- Строку внутри `QStringLiteral` не склеивать из кусков (`"a" "b"`) — VS2013
  отвечает C2308; кириллицы в узких строках (и в JSON из `QByteArray("…")`)
  нет — VS2013 пишет её в Windows-1251. Это ловят тесты `tests/qt` набором
  `vs2013`.
- Всё, что пришло от собеседника (превью, размеры картинок, имена файлов,
  mimetype), — чужие данные: размер проверяется до разбора
  (`core/media/imagesize`, `webp`), имена файлов составляет и проверяет ядро.

## Подводные камни (найдены при переносе)

- `TextBox` с `AcceptsReturn` забирает Enter себе: `KeyDown` страницы его не
  видит. Enter «отправить» на столе — через `AcceleratorKeyActivated` окна.
- Сравнение `FocusManager::GetFocusedElement()` с полем ввода не срабатывает
  даже через `Object::ReferenceEquals`: фокус поля — по его
  `GotFocus`/`LostFocus`.
- `WeakReference::Resolve<Border>()` возвращала null там, где ссылка на
  `Image` работала: опору для меню брать из `sender` события.
- `XamlTypeInfo.g.cpp` с десятком страниц упирается в предел секций
  объектного файла (C1128, Debug x64) — в проекте Windows 10 `/bigobj`.
- После неудачной пошаговой сборки UWP каждая следующая падала с C1083
  `XamlTypeInfo.Impl.g.cpp` и MSB4181: лечится удалением
  `obj\uwp\<платформа>\<сборка>\Generated Files` и `XamlSaveStateFile.xml`.
- Первый запуск сразу после `Add-AppxPackage -Register` иногда не стартует
  («The app didn't start», COM ActivateExtension) — второй запуск работает.
- Свёрнутое приложение на столе засыпает за полсекунды: проверять ветки
  «приложение не на экране» на свёрнутом окне не выйдет.
- `MessageDialog` второй, пока открыт первый, бросает AccessDenied — ловить.

## Перенос интерфейса из Sup (ui1)

Новое на вызовах C API, что уже есть (`wa_search_messages`,
`wa_get_chat_media`, `wa_get_receipts`, `wa_get_messages` с `aroundId` и
`afterTs`; события `chat_delete` с `mergedInto` и `storage`):

```
src/core/text/  emoji (группы панели смайлов из Sup emojidata.h, недавние;
                что из смайлов нет в шрифтах WP8.1 - needsEmojiFont/withEmojiFont)
src/client/   searchview (MessageSearchPage: SearchModel, пауза 300 мс, недавние),
              chatmediamodel (медиа чата одного вида страницами по 60),
              chatmediaview (ChatMediaPage: медиа | документы | ссылки | аудио),
              messageinfoview (MessageInfoPage: прочитано / доставлено),
              attachmentmodel (полоса выбранных файлов в ChatPage)
src/app/      pages/MessageSearchPage, ChatMediaPage, MessageInfoPage;
              controls/mediacell (плитка галереи); Assets/Fonts/NotoEmoji.ttf
              (подмножество Noto Emoji из Sup, OFL; только в пакете WP8.1)
```

- **Окно переписки** (`ChatSession`) больше не всегда «последние 40»:
  `jumpTo(id)` / `openAt(id)` читают окно вокруг сообщения (20 старше, 40
  новее); пока новее не дочитано (`hasNewer`, кнопка «↓»), живые сообщения в
  окно не вставляются (между ними дыра), новее - страницами снизу
  (`scrolledNearEnd`), своя отправка возвращает к последним. Ответ любого
  чтения сверяется с поколением окна. Старшие из хранилища - за экран до верха
  (`scrolledNearTop(intermediate, veryTop)`), у телефона - только у самого
  верха и когда палец отпущен.
- **Порядок строк** - как в хранилище: `ts`, при равном - по приходу (`seq`
  ядра - rowid строки; Sup: `ORDER BY m.ts, m.id` с целым id), а не по
  случайному id WhatsApp (`messageBefore`; строка без `seq` - после соседей
  своей секунды). Так же галерея (`chatmediamodel`). Альбом (`albumIds`)
  рисует первая строка, остальные - пустые строки списка (`albumFollower`),
  чтобы мост не двигал строки; переход к ведомой - к первой (`leadOf`).
- **Роли без перестройки пузыря** (`failed`, `flash`, `voicePos`,
  `voiceTime`, `avatar`) меняют только свою часть: `version` у них не
  растёт.
- **Чат LID**: номер (`text::shownNumber`) пуст - «номер скрыт», в шапке
  его нет (ui3: там, как у любого человека, «не в сети» / «был(а) …»);
  цифры LID остаются только запасным названием. Слияние LID в номер
  (`WaClient::chatMerged`) - `reopenAs(jid)` у чата и сведений: страница
  открывается заново под номером, старая уходит из стека «назад». Слит в
  открытый номер - последняя страница перечитывается по правилу
  `historyReload_`: сразу (и вниз) - только у нижнего края, пока старшие не
  грузятся; иначе - сливается на месте, без прокрутки и не сбрасывая
  загрузку старших или переход к цитате (больше страницы новее показанного -
  окно отстало, новее - страницами снизу).
- Выбор нескольких файлов: 8.1 - `PickMultipleFilesAsync`, а где его нет -
  `PickMultipleFilesAndContinue`; «сохранить» фото - `PickSaveFileAndContinue`
  (`platform/filepicking`).

Найдено при этом переносе:

- В классе-наследнике `ContentControl` имя `FontFamily` - свойство, а не тип:
  `ref new FontFamily(...)` - C2061; писать
  `Windows::UI::Xaml::Media::FontFamily`.
- `StackPanel.Padding` на WP8.1 нет - отступы через `Border`.
- `QStringList ==` в коде, который собирает VS2022 для UWP (Qt 5.9 +
  `std::equal`), даёт C4996 про `stdext::checked_array_iterator` -
  сравнивать вручную.
- Метод `public` у `ref class` не может принимать `QString` - `internal`.
- Параметр `const QString &` может оказаться ссылкой на поле, которое функция
  сама чистит (`sendAttachments(text, replyToId_)`, `sendEdit(editingId_, …)`
  и `closeReply()`): брать копию в начале.

## Ревью ui1 и отправка с ядром этапа «действия»

- **Отправка.** `wa_send_text` / `wa_send_media` / `wa_send_sticker` отвечают
  сразу строкой «ещё не ушло» (часы), а выгружает и отправляет ядро само.
  Своё сообщение появляется сразу (ответ и событие `message` - одна строка по
  id); строка ввода свободна сразу (текст не выключает «отправить»: порядок
  держит очередь отправки WaClient - один поток, а ядро шлёт по порядку
  прихода). Ответ с ошибкой - только то, что ядро не взяло: диалог и текст
  обратно в строку ввода, если она свободна. Неудача потом - `message_update`
  со `status` 0 и `sendError`: пузырь «не отправлено (463)» / «файла больше
  нет» / «отправка отменена» (`text::sendFailedText`; `"error"` ядра -
  просто «не отправлено»), в меню сообщения - «повторить отправку»
  (`ChatSession::resend` -> `WaClient::resend`), только когда ядро может
  (`resendable` в JSON сообщения, `MessageRow::canResend`): у отказов
  прежнего ядра, своих из истории с ошибкой и «файла больше нет» пункта нет;
  отказ `wa_resend` - по-русски (`text::resendFailedText`).
  Пункты меню решает чат (`ChatSession::menuActions`), тексты - страница.
- **Правка** уходит на сервер в самом вызове и строку ввода не держит;
  неудачная возвращается в строку ввода правкой того же сообщения. При правке
  «отправить» - это правка, файлы полосы ждут следующего «отправить».
- **Полоса вложений** отдаёт файлы ядру все сразу: очередь отправки - один
  поток, строки лягут (и уйдут) по порядку; голосовое между ними встаёт своим
  местом. `release()` ждёт только того, чтобы ядро взяло начатое (и перекладки
  WAV в Ogg у голосового); неудача потом видна в чате, а не диалогом.
- **Ширина пузыря**: `MessageModel::maxBubbleWidth(ширина окна)`; чужой
  пузырь группы - за колонкой аватарки и на `kAvatarIndent` (44) уже
  (`bubbleWidth`), вместе с фото, видео и альбомом.
- **Прочитано**: пока окно отстало (`hasNewer`), «прочитано» не уходит - ни
  при переходе, ни за живое, не вставленное в окно; дошли до последних
  (страницами снизу, «↓», своя отправка) - уходит.
- **Слияние LID в номер**: `WaSession::chatFor` - сессия помнит слияния;
  чат, сведения, медиа чата, просмотр и сведения о сообщении, открытые с LID
  (записи «назад» под страницей, поверх которой слилось), открывают номер.
  Открыт сам номер - последняя страница перечитывается и сливается.
- **Навигация**: `WaSession::setActiveChat` получает параметр страницы чата
  как есть («jid\nid») и берёт из него чат; «назад» к чату, открытому у
  сообщения, - последние (`ChatSession::pageTarget`); «смотреть» в просмотре
  переписывает запись PhotoPage в «назад» на то, что на экране
  (`MediaView::backParameter`).
- **Голосовое из «аудио»** медиа чата - WAV ядра (`wa_voice_wav`): Ogg/Opus
  система не играет. **Стикер без файла** - нажатие качает его с просьбой к
  телефону выложить заново (само качающееся её не делает), не скачался - ⟳.
- **Имена**: цифры не имя, только если это цифры самого jid (так ядро
  называет человека без имени); контакт «112» и группа «2024» - имена.
- **Аватарки участников**: список на странице сведений не виртуальный - роль
  avatar спрашивает только первых `MemberModel::kAvatarRows` (60), ушла
  страница - не начатые запросы её участников отменяются
  (`AvatarCache::dropQueued`).

## Перенос интерфейса из Sup, часть 2 (ui2)

Интерфейс к возможностям ядра этапа «действия» (`docs/core-api.md`,
«Действия»); ядро не менялось.

```
src/client/   profileview (ProfilePage: имя, сведения, фото, номер),
              stickermodel (стикеры панели смайлов, wa_get_stickers)
src/app/      pages/ProfilePage; platform/calls (звонок по номеру);
              platform/filepicking pickStill (фото профиля: JPEG/PNG)
```

- **Свой профиль** (`ProfileView`, Sup `MyProfilePage`): из меню главной
  («профиль») и из блока «учётная запись» настроек. Фото - сразу
  сохранённое (`cachedProfilePicture`), потом свежее; ядро держит его в
  одном файле - перекачанное выбрасывается из кэша загрузчика и ставится
  заново (`AvatarCache::showFull`, ниже). Имя и «сведения» - поля-
  черновики и «сохранить» (`canSave`); уходит только изменённое, каждое
  своим `updateProfile`, имя ≤ 25, «сведения» ≤ 139 («осталось N»);
  нетронутое поле следует за свежими данными (событие `me`, `getAbout`).
  Изменено - черновик не равен показанному в поле как есть: заданное на
  телефоне с пробелами по краям или длиннее предела «сохранить» не
  включает, не уходит вместе с другим полем и не режется; тронутое
  уходит без пробелов по краям, лишнее режется по границе знака (смайл -
  суррогатная пара - не рвётся).
  Фото - меню по нажатию: «изменить фото» (`pickStill` → копия в outbox →
  `setPhoto`, копия удаляется после ответа; BaileysCPP режет по центру до
  640×640 - своей обрезки нет), «посмотреть» (PhotoPage `file\n…`),
  «удалить фото» (подтверждение). **Само ничего не меняет**: только по
  действию человека; пока изменение в пути - `busy`.
- **Сведения о человеке** (`ChatInfoView`): «сведения» - сразу из карточки,
  потом `getAbout` с датой («изменено 12 марта 2026»), без связи - когда она
  появится; пустой свежий ответ - сведений нет или они скрыты. Большая
  картинка - сразу сохранённая (уже открывается на весь экран), потом свежая
  (тот же файл - правило выше); свежий ответ «нет картинки» (убрана или
  скрыта от нас, ядро стёрло файл) - сохранённая прочь, снова маленькая
  или буквы, ошибка (нет сети) - сохранённая остаётся. Номер - звонок
  (`callNumber`, `callable` = `setCanCall` страницы): 8.1 -
  `PhoneCallManager::ShowPhoneCallUI`,
  Windows 10 Mobile - `Launcher` `tel:`, стол - просто текст. Общие группы
  (`getContact` `groups`) - `MemberModel` со значком группы, нажатие - чат.
- **Стикеры** - вкладка панели смайлов («смайлы | стикеры», как заголовки
  пивота): `StickerModel` из `getStickers` (60) при открытии вкладки и
  панели, снова по `stickersChanged`, пока вкладка открыта; нажатие -
  `ChatSession::sendSticker` (`wa_send_sticker`, очередь отправки, цитата -
  у стикера), панель остаётся. Пусто - подсказка (поверх сетки:
  `stickersStateChanged` при каждой её смене). Отправка - только `Tapped`
  плитки, у сетки нет `ItemClick`: открытая панель держит фокус клавиатуры
  (прячет экранную), и Enter или пробел не отправляют стикер.
- **Ход передачи вложения**: событие `progress` → роль `progress` строки
  (без смены `version`, `MessageModel::setProgress`; у альбома - в первой
  строке, всех его передач); пузырь - полоса, «42 %» и «✕»
  (`ChatSession::cancelTransfer` → `cancelTransfer` ядра, своя очередь).
  Остановленная загрузка (499) - «повторить» в пузыре без диалога (и
  голосовое для проигрывателя, `prepareVoice`), остановленная выгрузка -
  «отправка отменена» и «повторить отправку». «✕» альбома - и его фото,
  что ещё ждут очереди само качающегося (ядро о них не знает): задание
  отзывается (`withdrawJob`), в ядро не идёт, в пузыре - «повторить».
  Ответ сервера на своё (`status` не 1) и скачанный файл снимают полосу и
  без события конца.
- **Большие картинки и кэш загрузчика**: ядро держит большую аватарку в
  одном файле и перекачивает в тот же, а `ImageLoader` помнит разобранную
  по пути. `AvatarCache::showFull` запоминает путь и время записи
  показанной: файл переписан с прошлого показа (и между открытиями
  страницы) - прежняя картинка выбрасывается, путь ставится заново; смена
  аватарки (`avatar`, `forget`) выбрасывает и большую, даже когда
  маленькой в кэше нет (свой jid).
- **«N в сети» группы**: `groupOnlineChanged` → «12 участников, 3 в сети»
  (`ChatSession::onlineCount`); «печатает…» главнее; без связи - снова
  только участники.
- **Уже было**: своя строка «ещё не ушло» с часами сразу, «не отправлено» и
  «повторить отправку» (ревью этапа 2), плашка хранилища на главной (ui1).

## Перенос интерфейса из Sup, часть 3 (ui3): последние пробелы

```
src/app/      platform/emojifont (шрифт со смайлами Noto - кадру и пузырю);
              themes/PhoneTheme.xaml (семейства Segoe WP со списком запасных,
              SymbolFontFamily); platform/systemtray setViewerShown
```

- **Noto Emoji во всём тексте телефона** (Sup `main.cpp`:
  `QFont::insertSubstitution` для всех семейств интерфейса). Не нарезкой
  строк (привязанный `Run.Text` мост не держит), а списком запасных
  шрифтов, который `FontFamily` 8.1 понимает: в словаре телефона
  заведены заново `PhoneFontFamilyNormal`, `…Light`, `…SemiLight`,
  `…SemiBold` и `ContentControlThemeFontFamily` - те же Segoe WP, затем
  «Segoe UI Emoji» (цветные смайлы, что телефон знает), затем
  `ms-appx:///Assets/Fonts/NotoEmoji.ttf#Noto Emoji` (новее Unicode 6.1).
  Порядок важен: Noto раньше Segoe UI Emoji сделал бы все смайлы
  одноцветными. Их берут шаблоны системы (TextBox, ListViewItem), наши
  начертания (`ListTitleStyle`, `PageTitleStyle`; `ListSubtitleStyle` и
  `HintStyle` - явным сеттером) и `EmojiFont::apply` - кадру (текст страниц
  без своего шрифта: шапка чата, строка ответа, сведения, просмотр) и пузырю
  (имя автора, цитата, подписи: не от ListViewItem). Буквы-заглушки
  аватарок - `{StaticResource SymbolFontFamily}` (телефон: Segoe UI Symbol,
  затем те же запасные; стол: просто Segoe UI Symbol). Нарезка абзацев
  пузыря (`withEmojiFont`) осталась. Windows 10 не меняется (Segoe UI
  Emoji там свежий). Тосты рисует система - туда шрифт не поставить.
  На телефоне не проверено (его здесь нет): что 8.1 берёт запасные по
  знаку и URI в списке - по документации SDK 8.1 к `TextBlock.FontFamily`.
- **«не в сети» в шапке человека** (Sup `ConversationPage.qml` subtitle,
  0.0.25/0.0.26): пока связь есть и человек не «в сети» и не печатает -
  «был(а) …», если время известно, иначе «не в сети»: и когда от него ещё
  ничего не слышно, и когда время скрыто (`unavailable` без `lastSeen`).
  Время помнится, пока чат открыт (и через разрыв): присутствие без него
  прежнего не стирает (Sup: `if (lastSeen > 0) page.lastSeen = lastSeen`).
  Номер из шапки ушёл (он - в сведениях), у LID - не пусто. Человек - jid
  `@s.whatsapp.net` или `@lid`; группа, канал и рассылка - как были.
- **Просмотр без системной строки** (Sup: «Status bar hidden while it is on
  top»): PhotoPage и VideoPage прячут её в `OnNavigatedTo`
  (`StatusBar::HideAsync`), уход - показывает, кроме перехода между ними
  (видео из просмотра, «назад» к нему). 8.1 - всегда; Windows 10 - только
  где есть тип `Windows.UI.ViewManagement.StatusBar` (Windows 10 Mobile,
  `ApiInformation::IsTypePresent`; метаданные - из ссылки на Windows Mobile Extensions for the UWP в
  WhatsApp.Qt.Uwp.vcxproj: только описания типов, манифест не меняется), на
  столе - ничего.

## Справочные отчёты

Подготовлены при разборе (в папке сессии, вне репозитория):
`…\scratchpad\qtmap\bridge.md` (мост: API, привязки, модели, пределы),
`build.md` (сборка, наборы Qt, проверенные заготовки `…\scratchpad\wqt` и
`…\scratchpad\hello`), `inventory.md` (всё C#-приложение и карта переноса),
`sup-ui.md` (модели и фасады по образцу клиента Sup).
