<p align="center"><img src="Sup/Assets/Logo.scale-240.png" width="120" alt="Sup"></p>

# Sup для Windows Phone

Клиент WhatsApp для **Windows Phone 8.1** (и Windows 10 Mobile) — привязанное
устройство, как WhatsApp Web: телефон с WhatsApp остаётся главным, Sup входит
по QR-коду или коду из восьми символов. Написан на чистом **C++/CX + XAML**
(WinRT), без Qt и без C#. Логика перенесена из
Sup для MeeGo Harmattan, протокол —
[baileys-cpp](https://github.com/IarChep/baileys-cpp), порт
[Baileys](https://github.com/WhiskeySockets/Baileys) на C++.

> Sup — неофициальный клиент, никак не связанный с WhatsApp и Meta.

## Что умеет

- **Переписка**: текст с эмодзи и форматированием, ответы (свайпом по
  сообщению), пересылка, избранные, удаление, поиск по чату, переход к дню
  через список месяцев, статусы доставки и прочтения.
- **Вложения**: фото, видео, документы, голосовые (запись и воспроизведение),
  стикеры (свои — из любой картинки), контакт, место на карте.
- **Группы**: создание, участники, администраторы.
- **Звонки** один на один: голосовые и видео, экран гаснет у уха.
- **Статусы**: просмотр и свои — фото и видео.
- **Профиль**, информация о контакте и группе, медиа чата, полноэкранный
  просмотр с масштабированием.
- **Живая плитка** и значок на экране блокировки, закрепление чата на рабочем
  столе.
- **Фоновая работа**: служба `supd` держит соединение и показывает уведомления,
  когда приложение закрыто.
- **Темы** — как в системе, тёмная, чёрная, светлая; язык — английский,
  русский, немецкий, испанский, турецкий, переключается на лету.

Внешний вид — «modern Metro»: WhatsApp 2.16 для Windows Phone, доведённый до
современного Metro (`docs/superpowers/specs/2026-11-13-modern-metro-design.md`).

## Установка

Пакет — `Sup_<версия>_arm.appxbundle`, подписанный самоподписанным
сертификатом `CN=IarChep`; ставится на телефон, разблокированный для
разработчика (Windows Phone Application Deployment из SDK 8.1 или аналог).

Звонкам нужны зарезервированные возможности (`ID_CAP_BUILTIN_SHUTDOWN`,
`ID_CAP_AUDIO_INTERNAL`, файл `Sup/WindowsPhoneReservedAppInfo.xml`), поэтому
пакет ставится только на телефон с **разблокировкой возможностей**
(capability unlock); стоковый телефон и эмулятор его отклоняют.

## Сборка

Нужны:

- Visual Studio 2013 с Windows Phone 8.1 SDK (MSBuild 12);
- [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) (msvcrt, x86_64-хост) —
  по умолчанию `C:\tools\llvm-mingw-20261006-msvcrt-x86_64`, иначе переменная
  `LLVM_MINGW`;
- CMake и Ninja (по умолчанию из `C:\msys64\ucrt64\bin`);
- Python 3.

```sh
git clone --recursive https://github.com/Computershik73/SupRT.git
# или в уже склонированном:
git submodule update --init --recursive --depth 1

MSBUILD="C:/Program Files (x86)/MSBuild/12.0/Bin/MSBuild.exe"
"$MSBUILD" Sup.sln -p:Configuration=Release -p:Platform=ARM   # телефон
"$MSBUILD" Sup.sln -p:Configuration=Debug -p:Platform=Win32   # эмулятор

tests/build.cmd   # тесты ядра и Data/ на ПК (googletest)
```

Первая сборка компилирует protobuf, zlib, mbedTLS, libwebp и baileys-cpp —
это минуты. Пакет подписывается ключом `Sup/Sup_SigningKey.pfx`, если он
есть (в git его нет), или любым другим: `-p:SupSigningKey=<pfx>`.

## Устройство

| Часть | Что это |
|---|---|
| `Sup/` | приложение: MSVC 2013, C++/CX + XAML — страницы, модели, службы платформы. `Sup/Data/` — чистый C++11 без WinRT, тестируется на ПК |
| `SupCore/` | ядро (`SupCore.dll`): llvm-mingw, C++23 — baileys-cpp, хранилище `sup.db` (SQLite), сообщения, медиа, звонки, плитки |
| `SupDaemon/` | `supd.exe` — фоновая служба NT с тем же ядром, связь с приложением по именованному каналу |
| `Shared/` | протокол между приложением и ядром (кадры поверх крошечного C ABI) |
| `tests/` | тесты на ПК |
| `tools/` | генераторы ресурсов (шрифты, иконки, тени, таблицы эмодзи), управление эмулятором |
| `docs/` | спецификации и планы (на русском) |

Подробно — [docs/superpowers/specs/2026-10-21-suprt-design.md](docs/superpowers/specs/2026-10-21-suprt-design.md)
и [CLAUDE.md](CLAUDE.md).
