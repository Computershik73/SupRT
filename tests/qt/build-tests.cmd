@echo off
rem Host tests of the Qt layers (src\core, src\client) on this PC: desktop Qt,
rem QtTest, a fake WaCore.dll; no WinRT, no bridge, no phone, no network
rem (tests\qt\CMakeLists.txt, tests\qt\README.md).
rem
rem     tests\qt\build-tests.cmd                      msvc, Release, every test
rem     tests\qt\build-tests.cmd vs2013               the VS2013 compiler (as v120_wp81)
rem     tests\qt\build-tests.cmd clang                clang-cl, strict -std=c++11
rem     tests\qt\build-tests.cmd all                  the three in turn
rem     tests\qt\build-tests.cmd msvc Debug -R log    a configuration, then ctest arguments
rem
rem Toolsets:
rem     msvc    VS2022 (vswhere) + C:\Qt\Qt5.9.9\5.9.9\msvc2015_64
rem     vs2013  VS 12.0 VC (cl 18.00) + C:\Qt\Qt5.9.9\5.9.9\msvc2013_64
rem     clang   clang-cl (C:\Program Files\LLVM) on the VS2013 headers and
rem             libraries + msvc2013_64: the STL of VS2015 and later is C++14
rem             itself (deduced return types) and stops a -std=c++11 build
rem A missing toolset is skipped by "all" and an error when asked for by name.
rem Trees: tests\qt\out\<toolset>-<config> (ignored by git). WA_QT_DIR overrides the kit.

setlocal enabledelayedexpansion

rem %0 too moves with shift: keep the script path first.
set "SELF=%~f0"
set "HERE=%~dp0"
set "HERE=%HERE:~0,-1%"
set "TOOLSET=msvc"
set "CONFIG=Release"
set "CTESTARGS="

if /i "%~1"=="msvc" (set "TOOLSET=msvc" & shift)
if /i "%~1"=="vs2013" (set "TOOLSET=vs2013" & shift)
if /i "%~1"=="clang" (set "TOOLSET=clang" & shift)
if /i "%~1"=="all" (set "TOOLSET=all" & shift)
if /i "%~1"=="Release" (set "CONFIG=Release" & shift)
if /i "%~1"=="Debug" (set "CONFIG=Debug" & shift)
if /i "%~1"=="RelWithDebInfo" (set "CONFIG=RelWithDebInfo" & shift)
:collect
if "%~1"=="" goto :argsdone
set "CTESTARGS=!CTESTARGS! %1"
shift
goto :collect
:argsdone

if /i "%TOOLSET%"=="all" goto :all

set "VSWHERE=C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
set "VS2022="
if exist "%VSWHERE%" (
  for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -version [17.0^,18.0^) -latest -property installationPath`) do set "VS2022=%%i"
)
set "VS2013VC=C:\Program Files (x86)\Microsoft Visual Studio 12.0\VC"
set "CLANGCL=C:\Program Files\LLVM\bin\clang-cl.exe"

set "QT="
if defined WA_QT_DIR set "QT=%WA_QT_DIR%"

if /i "%TOOLSET%"=="msvc" (
  if not exist "!VS2022!\VC\Auxiliary\Build\vcvarsall.bat" goto :novs2022
  call "!VS2022!\VC\Auxiliary\Build\vcvarsall.bat" x64 > nul || goto :envfailed
  set "CXX=cl"
  if not defined QT set "QT=C:\Qt\Qt5.9.9\5.9.9\msvc2015_64"
) else if /i "%TOOLSET%"=="vs2013" (
  if not exist "!VS2013VC!\bin\amd64\cl.exe" goto :novs2013
  call "!VS2013VC!\vcvarsall.bat" amd64 > nul || goto :envfailed
  set "CXX=cl"
  if not defined QT set "QT=C:\Qt\Qt5.9.9\5.9.9\msvc2013_64"
) else if /i "%TOOLSET%"=="clang" (
  if not exist "!VS2013VC!\bin\amd64\cl.exe" goto :novs2013
  if not exist "!CLANGCL!" goto :noclang
  call "!VS2013VC!\vcvarsall.bat" amd64 > nul || goto :envfailed
  set "CXX=!CLANGCL!"
  if not defined QT set "QT=C:\Qt\Qt5.9.9\5.9.9\msvc2013_64"
) else (
  echo unknown toolset: %TOOLSET% ^(msvc, vs2013, clang, all^)
  exit /b 2
)

if not exist "%QT%\lib\cmake\Qt5Test\Qt5TestConfig.cmake" (
  echo Qt kit with QtTest not found: %QT%
  exit /b 2
)

set "NINJA="
if exist "%HERE%\..\..\native\.tools\ninja.exe" set "NINJA=%HERE%\..\..\native\.tools\ninja.exe"
if not defined NINJA for /f "delims=" %%i in ('where ninja 2^>nul') do if not defined NINJA set "NINJA=%%i"
if not defined NINJA (
  echo ninja is missing: powershell -ExecutionPolicy Bypass -File native\tools\fetch-tools.ps1
  exit /b 2
)

set "OUT=%HERE%\out"
set "BUILD=%OUT%\%TOOLSET%-%CONFIG%"
if not exist "%OUT%" mkdir "%OUT%"

echo === %TOOLSET% %CONFIG%: %QT%
cmake -G Ninja -S "%HERE%" -B "%BUILD%" -DCMAKE_MAKE_PROGRAM="%NINJA%" -DCMAKE_BUILD_TYPE=%CONFIG% ^
  -DCMAKE_CXX_COMPILER="%CXX%" -DWA_TOOLSET=%TOOLSET% -DWA_QT_DIR="%QT%" > "%BUILD%.configure.log" 2>&1
if errorlevel 1 (
  type "%BUILD%.configure.log"
  echo configure failed
  exit /b 1
)

cmake --build "%BUILD%" || goto :buildfailed

ctest --test-dir "%BUILD%" --output-on-failure %CTESTARGS%
set "STATUS=%ERRORLEVEL%"
endlocal & exit /b %STATUS%

:all
rem Not RC: CMake takes an RC variable for the resource compiler.
set "STATUS=0"
for %%t in (msvc vs2013 clang) do (
  cmd /c ""%SELF%" %%t %CONFIG% %CTESTARGS%"
  set "ONE=!ERRORLEVEL!"
  if "!ONE!"=="3" (
    echo === %%t: toolset not installed, skipped
  ) else if not "!ONE!"=="0" (
    echo === %%t: FAILED ^(!ONE!^)
    set "STATUS=1"
  ) else (
    echo === %%t: passed
  )
)
endlocal & exit /b %STATUS%

:buildfailed
echo build failed
exit /b 1

:envfailed
echo compiler environment setup failed
exit /b 1

:novs2022
echo Visual Studio 2022 with the C++ tools is required for %TOOLSET%
exit /b 3

:novs2013
echo the VS2013 C++ tools are required for %TOOLSET%: %VS2013VC%\bin\amd64\cl.exe
exit /b 3

:noclang
echo clang-cl is required: %CLANGCL%
exit /b 3
