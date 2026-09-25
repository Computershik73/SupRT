@echo off
rem Builds the native part: WaCore.dll, LovitWebP.dll, LovitLottie.dll.
rem
rem     native\build.cmd wp81 arm        Windows Phone 8.1, phone
rem     native\build.cmd wp81 x86        Windows Phone 8.1, emulator
rem     native\build.cmd uwp arm         Windows 10 Mobile
rem     native\build.cmd uwp x86         Windows 10/11 desktop
rem     native\build.cmd uwp x64         Windows 10/11 desktop
rem     native\build.cmd desktop x64     test tools for this PC (native\tools)
rem
rem An optional third argument is the configuration (Release by default).
rem LovitTls.dll (OpenSSL) is built separately: native\build-tls.cmd.
rem
rem The compiler is always VS2022 with Windows SDK 10.0.22621 (the last one
rem with ARM32 libraries). For wp81 the CRT/STL are linked in statically and
rem every import comes from the phone's API sets (Windows Phone Kits 8.1):
rem see native\CMakeLists.txt.

setlocal enabledelayedexpansion

set "PLAT=%~1"
set "ARCH=%~2"
set "CONFIG=%~3"
if "%PLAT%"=="" goto :usage
if "%ARCH%"=="" goto :usage
if "%CONFIG%"=="" set "CONFIG=Release"

set "HERE=%~dp0"
set "HERE=%HERE:~0,-1%"
set "SDKVER=10.0.22621.0"
set "WPKIT=C:\Program Files (x86)\Windows Phone Kits\8.1"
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

rem Windows fixes for BaileysCPP (native\patches): applied once. A patch that
rem applies in reverse is already there and is skipped.
set "BAILEYS=%HERE%\third_party\BaileysCPP"
for %%p in ("%HERE%\patches\BaileysCPP-*.patch") do (
  git -C "%BAILEYS%" apply --reverse --check "%%~p" > nul 2>&1 || git -C "%BAILEYS%" apply "%%~p" || goto :patchfailed
)

set "VSWHERE=C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -version [17.0^,18.0^) -latest -property installationPath`) do set "VS=%%i"
if not exist "%VS%\VC\Auxiliary\Build\vcvarsall.bat" (
  echo Visual Studio 2022 with the C++ tools is required
  exit /b 2
)

if /i "%ARCH%"=="arm" (set "VCARCH=x64_arm" & set "LIBARCH=arm" & set "WPARCH=ARM")
if /i "%ARCH%"=="x86" (set "VCARCH=x64_x86" & set "LIBARCH=x86" & set "WPARCH=x86")
if /i "%ARCH%"=="x64" (set "VCARCH=x64" & set "LIBARCH=x64" & set "WPARCH=")
if not defined VCARCH goto :usage

set "VCEXTRA="
if /i "%PLAT%"=="uwp" set "VCEXTRA=uwp"

call "%VS%\VC\Auxiliary\Build\vcvarsall.bat" %VCARCH% %VCEXTRA% %SDKVER% > nul
if errorlevel 1 (
  echo compiler environment setup failed
  exit /b 1
)

rem No parenthesised blocks around paths below: "(x86)" in them would close
rem the block early.
if /i not "%PLAT%"=="wp81" goto :envready
if "%WPARCH%"=="" goto :nox64
if not exist "%WPKIT%\lib\%WPARCH%\WindowsPhoneCore.lib" goto :nokit
rem Static CRT/STL from VS2022 and UCRT, imports from the phone's API sets only.
set "LIB=%VCToolsInstallDir%lib\%LIBARCH%;%WindowsSdkDir%Lib\%SDKVER%\ucrt\%LIBARCH%;%WPKIT%\lib\%WPARCH%"
:envready

set "BUILD=%HERE%\build\%PLAT%-%ARCH%-%CONFIG%"
set "OUT=%HERE%\out\%PLAT%-%ARCH%"
if not exist "%HERE%\build" mkdir "%HERE%\build"

cmake -G Ninja -S "%HERE%" -B "%BUILD%" -DCMAKE_MAKE_PROGRAM="%NINJA%" ^
  -DCMAKE_BUILD_TYPE=%CONFIG% -DWA_PLATFORM=%PLAT% -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY ^
  -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl > "%BUILD%.configure.log" 2>&1
if errorlevel 1 (
  type "%BUILD%.configure.log"
  echo configure failed
  exit /b 1
)

cmake --build "%BUILD%" || goto :buildfailed

if not exist "%OUT%" mkdir "%OUT%"
for %%f in (WaCore LovitWebP LovitLottie) do (
  if exist "%BUILD%\%%f.dll" copy /y "%BUILD%\%%f.dll" "%OUT%\" > nul
  if exist "%BUILD%\%%f.pdb" copy /y "%BUILD%\%%f.pdb" "%OUT%\" > nul
)
if /i "%PLAT%"=="desktop" (
  for %%f in ("%BUILD%\*.exe") do copy /y "%%f" "%OUT%\" > nul
)

echo.
echo done: %OUT%
dir /b "%OUT%"
endlocal
exit /b 0

:buildfailed
echo build failed
exit /b 1

:patchfailed
echo a patch in native\patches does not apply to third_party\BaileysCPP
exit /b 1

:nox64
echo Windows Phone 8.1 has no x64
exit /b 2

:nokit
echo Windows Phone Kits 8.1 are required
exit /b 2

:usage
echo usage: build.cmd ^<wp81^|uwp^|desktop^> ^<arm^|x86^|x64^> [Release^|Debug]
exit /b 2
