@echo off
rem Builds and runs the host tests (spec §13): CMake + ninja + llvm-mingw
rem x86_64, configured on first use into tests\out, then ctest.
rem
rem   build.cmd [clean]
rem
rem LLVM_MINGW, CMAKE, NINJA and CTEST override the defaults, as in
rem SupCore\build.cmd.
setlocal
cd /d "%~dp0"
if not defined LLVM_MINGW set LLVM_MINGW=C:\tools\llvm-mingw-20261006-msvcrt-x86_64
if not defined CMAKE set CMAKE=C:\msys64\ucrt64\bin\cmake.exe
if not defined NINJA set NINJA=C:\msys64\ucrt64\bin\ninja.exe
if not defined CTEST set CTEST=C:\msys64\ucrt64\bin\ctest.exe
set OUT=%~dp0out
if /i "%~1"=="clean" (
  if exist "%OUT%" rmdir /s /q "%OUT%"
  exit /b 0
)
rem One build of the tree at a time (SupCore\locked.cmake says why).
set LOCKED="%CMAKE%" -DLOCK="%OUT%.lock" -P "%~dp0..\SupCore\locked.cmake" --
if not exist "%OUT%\build.ninja" (
  %LOCKED% "%CMAKE%" -S . -B "%OUT%" -G Ninja -DCMAKE_MAKE_PROGRAM="%NINJA%" ^
    -DCMAKE_TOOLCHAIN_FILE="%~dp0..\build\toolchain\llvm-mingw-x86_64.cmake" ^
    -DCMAKE_BUILD_TYPE=Debug || exit /b 1
)
%LOCKED% "%CMAKE%" --build "%OUT%" || exit /b 1
"%CTEST%" --test-dir "%OUT%" --output-on-failure || exit /b 1
