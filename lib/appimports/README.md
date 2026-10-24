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
| `GlobalAlloc`, `GlobalFree` | KERNELBASE.DLL | `Sup/Platform/Clipboard.cpp` — блок текста для буфера обмена (`GMEM_FIXED`: `GlobalLock` в KERNELBASE нет) |
| `OpenClipboard`, `EmptyClipboard`, `SetClipboardData`, `CloseClipboard` | USER32.dll | `Sup/Platform/Clipboard.cpp` — «копировать» в меню сообщения: в WinRT 8.1 на телефоне нет `Clipboard` |

Правила:

- символ должен быть в `lib/phone/exports_index.tsv` для этой DLL;
- новый символ — в оба `.def`: `<dll>_app.def` (ARM, как есть) и
  `<dll>_app_x86.def` (эмулятор, stdcall-имя с `@N` — размер аргументов в
  байтах); затем `tools\make_appimports.cmd` пересобирает
  `ARM\<dll>_app.lib` и `Win32\<dll>_app.lib`;
- строка в эту таблицу;
- проверка импортов `Sup.exe` после сборки (`tools/check_imports.py`)
  ловит символ, которого на телефоне нет.
