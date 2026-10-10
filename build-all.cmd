@echo off
rem Builds everything: the native part for all five targets, LovitTls, and
rem the app packages (Windows Phone 8.1 and Windows 10).
rem
rem     build-all.cmd              Release
rem     build-all.cmd Debug
rem
rem Needs: VS2022 (C++ with ARM32 tools, UWP), VS2015 with the Windows Phone
rem 8.1 tools, VS2013 (the phone's compiler and C runtime: the WP8.1 app and
rem LovitTls), Windows SDK 10.0.22621, Windows Phone Kits 8.1, Qt 5.6.3
rem winphone_arm and Qt 5.9.9 winrt_{armv7,x86,x64}_msvc2017 (build\qt.props),
rem and vcpkg OpenSSL for UWP (see native\build-tls.cmd). Packages end up in
rem src\app\bin\<wp81|uwp>\<platform>\<config>\*\AppPackages.

setlocal
set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=Release"
set "HERE=%~dp0"
set "MSB14=C:\Program Files (x86)\MSBuild\14.0\Bin\MSBuild.exe"
set "VSWHERE=C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -version [17.0^,18.0^) -latest -find MSBuild\Current\Bin\MSBuild.exe`) do set "MSB17=%%i"

git -C "%HERE%." submodule update --init native/third_party/BaileysCPP native/third_party/protobuf native/third_party/zlib native/third_party/libwebp native/third_party/rlottie || goto :failed
git -C "%HERE%native\third_party\BaileysCPP" submodule update --init --depth 1 third_party/mbedtls third_party/yyjson third_party/monocypher third_party/qrcodegen third_party/stb third_party/opus || goto :failed
git -C "%HERE%native\third_party\BaileysCPP\third_party\mbedtls" submodule update --init --depth 1 || goto :failed

powershell -ExecutionPolicy Bypass -File "%HERE%native\tools\fetch-tools.ps1" || goto :failed

echo === native
call "%HERE%native\build.cmd" wp81 arm || goto :failed
call "%HERE%native\build.cmd" wp81 x86 || goto :failed
call "%HERE%native\build.cmd" uwp arm || goto :failed
call "%HERE%native\build.cmd" uwp x86 || goto :failed
call "%HERE%native\build.cmd" uwp x64 || goto :failed

echo === LovitTls
call "%HERE%native\build-tls.cmd" wp81 arm || goto :failed
rem Without vcpkg OpenSSL the UWP packages simply go without LovitTls and
rem the core encrypts with mbedTLS: worth a warning, not a stop.
call "%HERE%native\build-tls.cmd" uwp arm || echo WARNING: no LovitTls for uwp arm
call "%HERE%native\build-tls.cmd" uwp x86 || echo WARNING: no LovitTls for uwp x86
call "%HERE%native\build-tls.cmd" uwp x64 || echo WARNING: no LovitTls for uwp x64

rem The app is Qt (C++11) + QtXAML: src\app, docs\qt-architecture.md. The
rem phone has a Qt kit for ARM only (no x86 emulator build).
echo === Windows Phone 8.1 (Qt 5.6.3 winphone_arm, v120_wp81)
"%MSB14%" "%HERE%src\app\WhatsApp.Qt.vcxproj" /p:Configuration=%CONFIG% /p:Platform=ARM /m /v:minimal /nologo || goto :failed
rem What the phone's deployment tool checks and does on the PC before it
rem installs a package: the manifest, the signature (it refuses one this PC
rem trusts, so the package is unsigned), the dependencies, the optimization
rem step and the repack (exit code 2: no Windows Phone 8.1 SDK tools here,
rem nothing checked).
powershell -ExecutionPolicy Bypass -File "%HERE%tools\check-wp81-deploy.ps1"
if errorlevel 1 if not errorlevel 2 goto :failed

echo === Windows 10 (Qt 5.9.9 winrt, v143)
for %%p in (ARM Win32 x64) do (
  "%MSB17%" "%HERE%src\app\WhatsApp.Qt.Uwp.vcxproj" /p:Configuration=%CONFIG% /p:Platform=%%p /m /v:minimal /nologo || goto :failed
)

echo.
echo done: src\app\bin\^<wp81^|uwp^>\^<platform^>\%CONFIG%\*\AppPackages
exit /b 0

:failed
echo build failed
exit /b 1
