@echo off
rem Builds supd.exe for the phone: CMake + ninja + llvm-mingw, configured on
rem first use into out\<Platform>\<Config>\build, products in
rem out\<Platform>\<Config> (supd.exe with SupCore.dll, sqlite3.dll and
rem cacert.pem beside it - the folder that goes on the phone).
rem
rem   build.cmd <ARM|Win32> <Debug|Release> [clean]
rem
rem Needs SupCore built for the same platform and config (Sup.sln builds it
rem first). Win32 is skipped: the daemon is ARM only (CMakeLists.txt says why).
rem SupDaemon.vcxproj (a Makefile project) runs this for Build, Rebuild and
rem Clean. LLVM_MINGW, CMAKE and NINJA override the defaults.
setlocal
cd /d "%~dp0"
set PLATFORM=%~1
set CONFIG=%~2
if "%PLATFORM%"=="" set PLATFORM=ARM
if "%CONFIG%"=="" set CONFIG=Debug
if /i "%PLATFORM%"=="Win32" (
  echo SupDaemon: ARM only, nothing to build for Win32
  exit /b 0
)
if /i not "%PLATFORM%"=="ARM" (
  echo build.cmd: unknown platform %PLATFORM% - ARM or Win32
  exit /b 1
)
if /i "%CONFIG%"=="Release" (set BUILD_TYPE=Release) else (set BUILD_TYPE=RelWithDebInfo)
if not defined LLVM_MINGW set LLVM_MINGW=C:\tools\llvm-mingw-20261006-msvcrt-x86_64
if not defined CMAKE set CMAKE=C:\msys64\ucrt64\bin\cmake.exe
if not defined NINJA set NINJA=C:\msys64\ucrt64\bin\ninja.exe
set OUT=%~dp0out\%PLATFORM%\%CONFIG%
set CORE=%~dp0..\SupCore\out\%PLATFORM%\%CONFIG%
if /i "%~3"=="clean" (
  if exist "%OUT%" rmdir /s /q "%OUT%"
  exit /b 0
)
rem One build of a tree at a time (SupCore\locked.cmake says why).
if not exist "%OUT%" mkdir "%OUT%"
set LOCKED="%CMAKE%" -DLOCK="%OUT%.lock" -P "%~dp0..\SupCore\locked.cmake" --
if not exist "%OUT%\build\build.ninja" (
  %LOCKED% "%CMAKE%" -S . -B "%OUT%\build" -G Ninja -DCMAKE_MAKE_PROGRAM="%NINJA%" ^
    -DCMAKE_TOOLCHAIN_FILE="%~dp0..\build\toolchain\llvm-mingw-armv7.cmake" ^
    -DCMAKE_BUILD_TYPE=%BUILD_TYPE% -DSUP_OUT="%OUT%" -DSUPCORE_OUT="%CORE%" || exit /b 1
)
%LOCKED% "%CMAKE%" --build "%OUT%\build" || exit /b 1
echo SupDaemon: %OUT%
