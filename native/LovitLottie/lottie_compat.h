// Forced into rlottie for the app builds (see CMakeLists.txt): shlwapi.h
// declares PathCanonicalizeW only for desktop apps. lottie_shims.cpp defines it.
#pragma once
#include <windows.h>
#ifdef __cplusplus
extern "C"
#endif
BOOL WINAPI PathCanonicalizeW(LPWSTR out, LPCWSTR in);
