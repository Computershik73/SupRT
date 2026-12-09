@echo off
rem Compiles Sup\Controls\Noise.hlsl into the committed headers NoiseVs.h and
rem NoisePs.h (feature level 9_3: the phones of WP8.1). Run after changing the
rem shader; the app build only includes the headers, it never runs fxc.
rem
rem No "if ( ... )" block holds the fxc path: "(x86)" in it ends the block early.

setlocal
set FXC=%ProgramFiles(x86)%\Windows Kits\8.1\bin\x86\fxc.exe
if not exist "%FXC%" goto nofxc
set SRC=%~dp0..\Sup\Controls\Noise.hlsl
set OUT=%~dp0..\Sup\Controls

"%FXC%" /nologo /T vs_4_0_level_9_3 /E vs_main /O3 /Vn g_noiseVs /Fh "%OUT%\NoiseVs.h" "%SRC%" || goto fail
"%FXC%" /nologo /T ps_4_0_level_9_3 /E ps_main /O3 /Vn g_noisePs /Fh "%OUT%\NoisePs.h" "%SRC%" || goto fail
echo shaders: ok
exit /b 0

:nofxc
echo shaders: fxc not found at %FXC%
exit /b 1

:fail
echo shaders: FAILED
exit /b 1
