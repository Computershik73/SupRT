@echo off
rem Builds SupCore for the phone or the emulator: CMake + ninja + llvm-mingw,
rem configured on first use into out\<Platform>\<Config>\build, products in
rem out\<Platform>\<Config> (SupCore.dll/.lib, sqlite3.dll/.lib, cacert.pem),
rem where Sup.vcxproj links and packages them from.
rem
rem   build.cmd <ARM|Win32> <Debug|Release> [clean]
rem
rem SupCore.vcxproj (a Makefile project) runs this for Build, Rebuild and Clean.
rem LLVM_MINGW, CMAKE and NINJA override the defaults.
setlocal
cd /d "%~dp0"
set PLATFORM=%~1
set CONFIG=%~2
if "%PLATFORM%"=="" set PLATFORM=ARM
if "%CONFIG%"=="" set CONFIG=Debug
if /i "%PLATFORM%"=="ARM" (set TOOLCHAIN=llvm-mingw-armv7.cmake) else if /i "%PLATFORM%"=="Win32" (set TOOLCHAIN=llvm-mingw-i686.cmake) else (
  echo build.cmd: unknown platform %PLATFORM% - ARM or Win32
  exit /b 1
)
if /i "%CONFIG%"=="Release" (set BUILD_TYPE=Release) else (set BUILD_TYPE=RelWithDebInfo)
if not defined LLVM_MINGW set LLVM_MINGW=C:\tools\llvm-mingw-20261006-msvcrt-x86_64
if not defined CMAKE set CMAKE=C:\msys64\ucrt64\bin\cmake.exe
if not defined NINJA set NINJA=C:\msys64\ucrt64\bin\ninja.exe
if not exist "%LLVM_MINGW%\bin\llvm-dlltool.exe" (
  echo build.cmd: llvm-mingw not found at %LLVM_MINGW% - set LLVM_MINGW
  exit /b 1
)
set OUT=%~dp0out\%PLATFORM%\%CONFIG%
if /i "%~3"=="clean" (
  if exist "%OUT%" rmdir /s /q "%OUT%"
  exit /b 0
)
rem One build of a tree at a time (locked.cmake says why); the lock is beside
rem the tree, so clean does not pull it from under a running build.
if not exist "%OUT%" mkdir "%OUT%"
set LOCKED="%CMAKE%" -DLOCK="%OUT%.lock" -P "%~dp0locked.cmake" --
if not exist "%OUT%\build\build.ninja" (
  %LOCKED% "%CMAKE%" -S . -B "%OUT%\build" -G Ninja -DCMAKE_MAKE_PROGRAM="%NINJA%" ^
    -DCMAKE_TOOLCHAIN_FILE="%~dp0..\build\toolchain\%TOOLCHAIN%" ^
    -DCMAKE_BUILD_TYPE=%BUILD_TYPE% -DSUP_OUT="%OUT%" || exit /b 1
)
%LOCKED% "%CMAKE%" --build "%OUT%\build" || exit /b 1
echo SupCore: %OUT%
