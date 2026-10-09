@echo off
rem Builds LovitTls.dll - the TLS taken over from Lovit-WP (OpenSSL with the
rem roots compiled in), used by WaCore.dll instead of the system TLS.
rem
rem     native\build-tls.cmd wp81 arm      phone: VS2013 + OpenSSL 1.0.2l (vendor\)
rem     native\build-tls.cmd uwp x86       Windows 10: VS2022 + vcpkg OpenSSL
rem     native\build-tls.cmd uwp x64
rem     native\build-tls.cmd uwp arm       Windows 10 Mobile
rem     native\build-tls.cmd desktop x64   for native\out\desktop-x64\wa_cli.exe
rem
rem Why the phone build is VS2013 when WaCore.dll is VS2022: this DLL is
rem Lovit-WP's, built exactly as there, against the prebuilt OpenSSL 1.0.2l
rem for Windows Phone 8.1, which needs the phone's own msvcr120_app. Only a
rem C API crosses between the two DLLs, so their runtimes never meet.
rem
rem OpenSSL for the others comes from vcpkg, static with the shared CRT:
rem     C:\vcpkg\vcpkg.exe install openssl:x86-uwp-static-md
rem (x64-uwp-static-md, arm-uwp-static-md, x64-windows-static-md likewise).
rem
rem The roots are native\LovitTls\roots.h: native\tools\make-roots.ps1.

setlocal

set "PLAT=%~1"
set "ARCH=%~2"
if "%PLAT%"=="" goto :usage
if "%ARCH%"=="" goto :usage

set "HERE=%~dp0"
set "HERE=%HERE:~0,-1%"
set "SRC=%HERE%\LovitTls"
set "OUT=%HERE%\out\%PLAT%-%ARCH%"
set "OBJ=%HERE%\build\tls-%PLAT%-%ARCH%"
set "VSLANG=1033"
if not exist "%OUT%" mkdir "%OUT%"
if not exist "%OBJ%" mkdir "%OBJ%"

if /i "%PLAT%"=="wp81" goto :wp81
goto :modern

rem ---------------------------------------------------------------- phone
:wp81
if /i not "%ARCH%"=="arm" (
  echo there is no OpenSSL build for the x86 emulator: WaCore falls back to mbedTLS there
  exit /b 2
)
set "VS12=C:\Program Files (x86)\Microsoft Visual Studio 12.0\VC"
set "WPKIT=C:\Program Files (x86)\Windows Phone Kits\8.1"
set "SSLDIR=%HERE%\vendor\openssl-wp81-arm"
if not exist "%VS12%\vcvarsall.bat" goto :novs12
call "%VS12%\vcvarsall.bat" x86_arm > nul
if errorlevel 1 goto :envfailed

set "INCLUDE=%VS12%\include;%WPKIT%\Include;%WPKIT%\Include\minwin;%WPKIT%\Include\mincore;%WPKIT%\Include\abi;%WPKIT%\Include\wrl"
set "LIB=%VS12%\lib\store\arm;%WPKIT%\lib\ARM;%SSLDIR%\lib"

pushd "%OBJ%"
cl.exe /c /nologo /W3 /O2 /MD /GS /D_WIN32_WINNT=0x0603 /DWINAPI_FAMILY=WINAPI_FAMILY_PHONE_APP ^
  /D_CRT_SECURE_NO_WARNINGS /DUNICODE /D_UNICODE /I"%SSLDIR%\include" /I"%SRC%" "%SRC%\lovit_tls.c"
if errorlevel 1 (popd & goto :failed)
link.exe /nologo /DLL /APPCONTAINER /MACHINE:ARM /SUBSYSTEM:WINDOWS /DYNAMICBASE /NXCOMPAT /OPT:REF /OPT:ICF ^
  /NODEFAULTLIB:kernel32.lib /NODEFAULTLIB:ole32.lib /OUT:LovitTls.dll ^
  lovit_tls.obj ssleay32.lib libeay32.lib ws2_32.lib WindowsPhoneCore.lib RuntimeObject.lib PhoneAppModelHost.lib
if errorlevel 1 (popd & goto :failed)
popd
rem Every import checked against the phone's own exports (tools\check_imports.py).
set "PY="
where py > nul 2>&1 && set "PY=py -3"
if not defined PY where python > nul 2>&1 && set "PY=python"
if not defined PY goto :nopython
%PY% -c "import sys; assert sys.version_info[0] == 3" > nul 2>&1 || goto :nopython
%PY% "%HERE%\tools\check_imports.py" --arch arm "%OBJ%\LovitTls.dll" || goto :failed
goto :staged

rem --------------------------------------------------------- Windows 10 / PC
:modern
set "VCPKG=C:\vcpkg\installed"
if /i "%PLAT%"=="uwp" (set "TRIPLET=%ARCH%-uwp-static-md") else (set "TRIPLET=%ARCH%-windows-static-md")
rem vcpkg cannot build ARM32 static OpenSSL with the current SDKs: Windows 10
rem Mobile gets the DLL build (arm-uwp), and its two DLLs go into the package.
set "SSLDLLS="
if not exist "%VCPKG%\%TRIPLET%\lib\libssl.lib" if /i "%PLAT%"=="uwp" set "TRIPLET=%ARCH%-uwp" & set "SSLDLLS=1"
if not exist "%VCPKG%\%TRIPLET%\lib\libssl.lib" goto :nossl

set "VSWHERE=C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -version [17.0^,18.0^) -latest -property installationPath`) do set "VS=%%i"
if /i "%ARCH%"=="arm" set "VCARCH=x64_arm"
if /i "%ARCH%"=="x86" set "VCARCH=x64_x86"
if /i "%ARCH%"=="x64" set "VCARCH=x64"
set "VCEXTRA="
if /i "%PLAT%"=="uwp" set "VCEXTRA=uwp"
call "%VS%\VC\Auxiliary\Build\vcvarsall.bat" %VCARCH% %VCEXTRA% 10.0.22621.0 > nul
if errorlevel 1 goto :envfailed

set "DEFS=/D_WIN32_WINNT=0x0A00"
set "SYSLIBS=ws2_32.lib crypt32.lib bcrypt.lib advapi32.lib user32.lib"
set "LINKX="
if /i "%PLAT%"=="uwp" set "DEFS=/D_WIN32_WINNT=0x0A00 /DWINAPI_FAMILY=WINAPI_FAMILY_APP"
if /i "%PLAT%"=="uwp" set "SYSLIBS=WindowsApp.lib"
if /i "%PLAT%"=="uwp" set "LINKX=/APPCONTAINER"

pushd "%OBJ%"
cl.exe /c /nologo /W3 /O2 /MD /GS /utf-8 %DEFS% /D_CRT_SECURE_NO_WARNINGS /DUNICODE /D_UNICODE ^
  /I"%VCPKG%\%TRIPLET%\include" /I"%SRC%" "%SRC%\lovit_tls.c"
if errorlevel 1 (popd & goto :failed)
link.exe /nologo /DLL %LINKX% /SUBSYSTEM:WINDOWS /DYNAMICBASE /NXCOMPAT /OPT:REF /OPT:ICF /OUT:LovitTls.dll ^
  /LIBPATH:"%VCPKG%\%TRIPLET%\lib" lovit_tls.obj libssl.lib libcrypto.lib %SYSLIBS%
if errorlevel 1 (popd & goto :failed)
popd

:staged
copy /y "%OBJ%\LovitTls.dll" "%OUT%\LovitTls.dll" > nul
if defined SSLDLLS copy /y "%VCPKG%\%TRIPLET%\bin\lib*-3-%ARCH%.dll" "%OUT%\" > nul
echo LovitTls.dll (%PLAT% %ARCH%): %OUT%\LovitTls.dll
exit /b 0

:novs12
echo Visual Studio 2013 is required for the phone build (msvcr120_app)
exit /b 2

:nossl
echo no OpenSSL for %TRIPLET%: C:\vcpkg\vcpkg.exe install openssl:%TRIPLET%
exit /b 2

:envfailed
echo compiler environment setup failed
exit /b 1

:failed
echo build failed
exit /b 1

:nopython
echo Python 3 is required for the import check (native\tools\check_imports.py)
exit /b 2

:usage
echo usage: build-tls.cmd ^<wp81^|uwp^|desktop^> ^<arm^|x86^|x64^>
exit /b 2
