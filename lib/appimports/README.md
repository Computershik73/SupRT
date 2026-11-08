# Импорты приложения из DLL телефона вне SDK

Заголовки и import-библиотеки SDK Windows Phone 8.1 заканчиваются на разделе
API приложений, а DLL телефона экспортируют больше. То, что приложению нужно
сверх SDK, импортируется отсюда — поштучно, и только кодом из `Sup/Platform/`
(spec §7.6, §12.1). Целиком `lib/phone/kernelbase.lib` в приложение не
линкуется: KERNELBASE телефона экспортирует и `atexit`, который сталкивается
с CRT приложения.

| Символ | DLL | Кто использует |
|---|---|---|
| `GetTokenInformation` | KERNELBASE.DLL | `Sup/Platform/AppContainer.cpp` — запущено ли приложение в AppContainer (самопроверка этапа 0) |
| `CreateNamedPipeW`, `ConnectNamedPipe`, `DisconnectNamedPipe` | KERNELBASE.DLL | `Sup/Platform/NamedPipe.cpp` — канал, который приложение обслуживает для фонового демона `supd.exe` (в SDK 8.1 именованных каналов нет) |
| `InitializeAcl`, `AddAccessAllowedAce`, `InitializeSecurityDescriptor`, `SetSecurityDescriptorDacl`, `GetLengthSid`, `CreateWellKnownSid` | KERNELBASE.DLL | `Sup/Platform/NamedPipe.cpp` — DACL канала: SYSTEM + пользователь и пакет приложения (без SDDL: не нужны SECHOST и `LocalFree`) |
| `LoadLibraryExW` | KERNELBASE.DLL | `Sup/Platform/Clipboard.cpp` — `CommsAppsShared.dll` телефона по требованию (его `CopyStringToClipboard` — «копировать» в меню сообщения: в WinRT 8.1 на телефоне нет `Clipboard`, а буфер USER32 до клавиатуры не доходит) |
| `ActivateAudioInterfaceAsync` | MMDEVAPI.DLL | `Sup/Services/CallAudio.cpp` — микрофон и динамик звонка (WASAPI, план звонков V2). Функция есть в SDK, но его `mmdevapi.lib` импортирует её по ординалу 17, а `check_imports.py` проверяет имена |
| `WSAStartup`, `WSACleanup`, `WSAGetLastError`, `socket`, `connect`, `select`, `closesocket`, `ioctlsocket`, `getsockopt`, `htons`, `htonl`, `__WSAFDIsSet` | WS2_32.DLL | `Sup/Services/SelfTest.cpp` — достаёт ли песочница до telnet CMD Injector на `127.0.0.1` и своих IP. Winsock есть в SDK, но его `ws2_32.lib` импортирует по ординалам, а `check_imports.py` проверяет имена |

Правила:

- символ должен быть в `lib/phone/exports_index.tsv` для этой DLL;
- новый символ — в оба `.def`: `<dll>_app.def` (ARM, как есть) и
  `<dll>_app_x86.def` (эмулятор, stdcall-имя с `@N` — размер аргументов в
  байтах); затем `tools\make_appimports.cmd` пересобирает
  `ARM\<dll>_app.lib` и `Win32\<dll>_app.lib`;
- строка в эту таблицу;
- проверка импортов `Sup.exe` после сборки (`tools/check_imports.py`)
  ловит символ, которого на телефоне нет.
