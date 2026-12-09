@echo off
rem Makes lib\appimports\{ARM,Win32}\<dll>_app.lib from the .def files beside
rem them (lib\appimports\README.md says what goes in and why). x86 needs the
rem stdcall-decorated names in <dll>_app_x86.def and -k to import them
rem undecorated, as the phone exports them.
setlocal
if not defined LLVM_MINGW set LLVM_MINGW=C:\tools\llvm-mingw-20261006-msvcrt-x86_64
set DLLTOOL=%LLVM_MINGW%\bin\llvm-dlltool.exe
cd /d "%~dp0..\lib\appimports"
for %%d in (kernelbase ws2_32 mmdevapi) do (
  "%DLLTOOL%" -m arm -d %%d_app.def -l ARM\%%d_app.lib || exit /b 1
  "%DLLTOOL%" -m i386 -k -d %%d_app_x86.def -l Win32\%%d_app.lib || exit /b 1
)
echo appimports: lib\appimports\ARM, lib\appimports\Win32
