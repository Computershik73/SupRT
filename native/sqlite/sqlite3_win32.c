/*
 * SQLite 3.53 has no WinRT VFS any more (SQLITE_OS_WINRT is gone): the Win32
 * VFS is the only Windows one, and the SDK declares several of its calls
 * (CreateFileW, GetFileSize, CreateFileMappingW, MapViewOfFile, HeapValidate,
 * AreFileApisANSI) only in the desktop API partition. So this one translation
 * unit is compiled in that partition, replacing the build's
 * WINAPI_FAMILY=WINAPI_FAMILY_APP, as wp81/wp81_shims.c does. EchoHelper
 * (the WP8.1 port of Sup) does the same with the same amalgamation.
 *
 * The calls still link app-container clean:
 *   wp81  WindowsPhoneCore.lib has every one but AreFileApisANSI and
 *         LocalFree, which wp81/wp81_shims.c defines in each DLL;
 *   uwp   WindowsApp.lib (SDK 10.0.22621) has all of them.
 * native/tools/check_imports.py proves the wp81 DLLs against the phone.
 */
#undef WINAPI_FAMILY
#define WINAPI_FAMILY WINAPI_FAMILY_DESKTOP_APP
#include "sqlite3.c"
