@echo off
rem Host tests on this PC (desktop x64): BaileysCPP's own GoogleTest suite and
rem WaCore's tests, built with MSVC against the same dependencies as WaCore.dll
rem (native\tests\CMakeLists.txt, native\tests\README.md).
rem
rem     native\build-tests.cmd                    Release, all tests
rem     native\build-tests.cmd Debug              another configuration
rem     native\build-tests.cmd Release -R e2e     the rest goes to ctest
rem
rem The tree is native\build\tests-desktop-x64 (the configuration is cached in
rem it): nothing of build.cmd's (native\build\<plat>-<arch>-<config>,
rem native\out) is touched.

setlocal enabledelayedexpansion

set "CONFIG=%~1"
set "CTESTARGS="
if /i "%CONFIG%"=="Release" goto :configset
if /i "%CONFIG%"=="Debug" goto :configset
if /i "%CONFIG%"=="RelWithDebInfo" goto :configset
set "CONFIG=Release"
set "CTESTARGS=%*"
goto :argsdone
:configset
for /f "tokens=1,* delims= " %%a in ("%*") do set "CTESTARGS=%%b"
:argsdone

set "HERE=%~dp0"
set "HERE=%HERE:~0,-1%"
set "SDKVER=10.0.22621.0"
set "VSLANG=1033"

if not exist "%HERE%\.tools\protoc\bin\protoc.exe" (
  echo protoc is missing: powershell -ExecutionPolicy Bypass -File native\tools\fetch-tools.ps1
  exit /b 2
)
set "NINJA=%HERE%\.tools\ninja.exe"
if not exist "%NINJA%" (
  echo ninja is missing: powershell -ExecutionPolicy Bypass -File native\tools\fetch-tools.ps1
  exit /b 2
)

set "PY="
where py > nul 2>&1 && set "PY=py -3"
if not defined PY where python > nul 2>&1 && set "PY=python"
if not defined PY goto :nopython
%PY% -c "import sys; assert sys.version_info[0] == 3" > nul 2>&1 || goto :nopython

rem The same BaileysCPP as build.cmd's: its submodule commit + native\patches.
set "BAILEYS=%HERE%\third_party\BaileysCPP"
%PY% "%HERE%\tools\apply_patches.py" "%BAILEYS%" "%HERE%\patches" || goto :patchfailed

rem The test-only submodules of BaileysCPP (build.cmd does not need them).
if not exist "%BAILEYS%\third_party\googletest\CMakeLists.txt" goto :fetchsub
if not exist "%BAILEYS%\third_party\IXWebSocket\CMakeLists.txt" goto :fetchsub
goto :subready
:fetchsub
git -C "%BAILEYS%" submodule update --init --depth 1 third_party/googletest third_party/IXWebSocket || goto :subfailed
:subready

set "VSWHERE=C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -version [17.0^,18.0^) -latest -property installationPath`) do set "VS=%%i"
if not exist "%VS%\VC\Auxiliary\Build\vcvarsall.bat" (
  echo Visual Studio 2022 with the C++ tools is required
  exit /b 2
)
call "%VS%\VC\Auxiliary\Build\vcvarsall.bat" x64 %SDKVER% > nul
if errorlevel 1 (
  echo compiler environment setup failed
  exit /b 1
)

set "BUILD=%HERE%\build\tests-desktop-x64"
if not exist "%HERE%\build" mkdir "%HERE%\build"

cmake -G Ninja -S "%HERE%\tests" -B "%BUILD%" -DCMAKE_MAKE_PROGRAM="%NINJA%" ^
  -DCMAKE_BUILD_TYPE=%CONFIG% -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl > "%BUILD%.configure.log" 2>&1
if errorlevel 1 (
  type "%BUILD%.configure.log"
  echo configure failed
  exit /b 1
)

cmake --build "%BUILD%" || goto :buildfailed

ctest --test-dir "%BUILD%" --output-on-failure %CTESTARGS%
set "RC=%ERRORLEVEL%"
endlocal & exit /b %RC%

:buildfailed
echo build failed
exit /b 1

:patchfailed
echo a patch in native\patches does not apply to third_party\BaileysCPP
exit /b 1

:subfailed
echo cannot fetch BaileysCPP's googletest / IXWebSocket submodules
exit /b 1

:nopython
echo Python 3 is required for the patch series (native\tools\apply_patches.py)
exit /b 2
