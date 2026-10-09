/*
 * Win32 calls the VS2022 static CRT/STL import but Windows Phone 8.1 does not
 * have: there is no console, no process environment block to speak of, no
 * current directory worth using and no CopyFileW in the phone's API sets.
 *
 * The native DLLs of the WP8.1 build link the CRT statically (the phone only
 * has the VS2013 runtime) and import from WindowsPhoneCore.lib alone. Linking
 * showed exactly these seventeen functions missing; each gets the behaviour an
 * app without a console or environment would see on the desktop. The CRT
 * references them as __imp_X, and the linker binds those to the definitions
 * below (LNK4217 is expected and silenced in CMakeLists.txt).
 *
 * A few more come from code that is linked but never runs here: IXWebSocket's
 * reading of the Windows certificate store (we always hand it PEM roots),
 * the narrow-character rename and fstat on pipes.
 *
 * Nothing here is reached by the app's own logic: paths are always absolute,
 * logs go to our sink, nothing reads the environment.
 *
 * These are compiled into each DLL rather than a static library: the linker
 * binds __imp_X to a local X only when X comes from an object it links anyway.
 */

/* Desktop declarations without dllimport: we define these functions here. */
#undef WINAPI_FAMILY
#define WINAPI_FAMILY WINAPI_FAMILY_DESKTOP_APP
#define _KERNEL32_
#define _CRYPT32_
#include <windows.h>
#include <wincrypt.h>
#include <wchar.h>

/* ---------------------------------------------------------------- files */

/* Also called by SQLite's Win32 VFS (3.53 has no WinRT one); with
 * SQLITE_WIN32_NO_ANSI its file names are wide either way. */
BOOL WINAPI AreFileApisANSI(void)
{
    return TRUE;
}

BOOL WINAPI CopyFileW(LPCWSTR existing, LPCWSTR target, BOOL failIfExists)
{
    COPYFILE2_EXTENDED_PARAMETERS params;
    ZeroMemory(&params, sizeof(params));
    params.dwSize = sizeof(params);
    params.dwCopyFlags = failIfExists ? COPY_FILE_FAIL_IF_EXISTS : 0;
    return SUCCEEDED(CopyFile2(existing, target, &params));
}

/* The current directory is only remembered: the phone gives an app no
 * current directory, and nothing here uses relative paths. */
static WCHAR g_cwd[MAX_PATH];

DWORD WINAPI GetCurrentDirectoryW(DWORD size, LPWSTR buffer)
{
    DWORD length = (DWORD)wcslen(g_cwd);
    if (length == 0) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return 0;
    }
    if (buffer == NULL || size <= length) return length + 1;
    CopyMemory(buffer, g_cwd, (length + 1) * sizeof(WCHAR));
    return length;
}

BOOL WINAPI SetCurrentDirectoryW(LPCWSTR path)
{
    int length = path ? (int)wcslen(path) : 0;
    if (length <= 0 || length >= MAX_PATH) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    CopyMemory(g_cwd, path, (length + 1) * sizeof(WCHAR));
    return TRUE;
}

/* ---------------------------------------------------------------- memory */

/* The STL frees FormatMessage buffers with LocalFree. LMEM_FIXED memory has
 * come from the process heap since Windows 8, so HeapFree releases it. */
HLOCAL WINAPI LocalFree(HLOCAL memory)
{
    if (memory == NULL) return NULL;
    return HeapFree(GetProcessHeap(), 0, memory) ? NULL : memory;
}

/* ----------------------------------------------------------- environment */

static WCHAR g_emptyEnvironment[2] = { 0, 0 };

LPWCH WINAPI GetEnvironmentStringsW(void)
{
    return g_emptyEnvironment;
}

BOOL WINAPI FreeEnvironmentStringsW(LPWCH block)
{
    (void)block;
    return TRUE;
}

BOOL WINAPI SetEnvironmentVariableW(LPCWSTR name, LPCWSTR value)
{
    (void)name;
    (void)value;
    return TRUE;
}

LPSTR WINAPI GetCommandLineA(void)
{
    static char empty[1] = { 0 };
    return empty;
}

LPWSTR WINAPI GetCommandLineW(void)
{
    static WCHAR empty[1] = { 0 };
    return empty;
}

/* ---------------------------------------------------------------- console */

HANDLE WINAPI GetStdHandle(DWORD which)
{
    (void)which;
    return NULL; /* "no console attached": the CRT treats stdio as closed */
}

BOOL WINAPI SetStdHandle(DWORD which, HANDLE handle)
{
    (void)which;
    (void)handle;
    return TRUE;
}

BOOL WINAPI GetConsoleMode(HANDLE console, LPDWORD mode)
{
    (void)console;
    if (mode) *mode = 0;
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

UINT WINAPI GetConsoleOutputCP(void)
{
    return CP_UTF8;
}

BOOL WINAPI ReadConsoleW(HANDLE console, LPVOID buffer, DWORD toRead, LPDWORD read, PCONSOLE_READCONSOLE_CONTROL control)
{
    (void)console;
    (void)buffer;
    (void)toRead;
    (void)control;
    if (read) *read = 0;
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

BOOL WINAPI WriteConsoleW(HANDLE console, const VOID *buffer, DWORD toWrite, LPDWORD written, LPVOID reserved)
{
    (void)console;
    (void)buffer;
    (void)reserved;
    if (written) *written = toWrite;
    return TRUE;
}

BOOL WINAPI SetConsoleCtrlHandler(PHANDLER_ROUTINE handler, BOOL add)
{
    (void)handler;
    (void)add;
    return TRUE;
}

/* ------------------------------------------------------ never reached here */

BOOL WINAPI MoveFileExA(LPCSTR existing, LPCSTR target, DWORD flags)
{
    WCHAR from[MAX_PATH], to[MAX_PATH];
    if (!MultiByteToWideChar(CP_ACP, 0, existing, -1, from, MAX_PATH)) return FALSE;
    if (target && !MultiByteToWideChar(CP_ACP, 0, target, -1, to, MAX_PATH)) return FALSE;
    return MoveFileExW(from, target ? to : NULL, flags);
}

BOOL WINAPI PeekNamedPipe(HANDLE pipe, LPVOID buffer, DWORD size, LPDWORD read, LPDWORD available, LPDWORD left)
{
    (void)pipe; (void)buffer; (void)size;
    if (read) *read = 0;
    if (available) *available = 0;
    if (left) *left = 0;
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

HCERTSTORE WINAPI CertOpenStore(LPCSTR provider, DWORD encoding, HCRYPTPROV_LEGACY prov, DWORD flags, const void *para)
{
    (void)provider; (void)encoding; (void)prov; (void)flags; (void)para;
    SetLastError(ERROR_NOT_SUPPORTED);
    return NULL;
}

PCCERT_CONTEXT WINAPI CertEnumCertificatesInStore(HCERTSTORE store, PCCERT_CONTEXT previous)
{
    (void)store; (void)previous;
    return NULL;
}

BOOL WINAPI CertCloseStore(HCERTSTORE store, DWORD flags)
{
    (void)store; (void)flags;
    return TRUE;
}

BOOL WINAPI CertFreeCertificateContext(PCCERT_CONTEXT context)
{
    (void)context;
    return TRUE;
}

/* ---------------------------------------------- x86 emulator: thread pool */

#if defined(_M_IX86)
/* The x86 static STL imports these directly (on ARM it looks them up at run
 * time); the emulator's API sets do not have them. The STL only uses them to
 * back optional features and copes with a NULL pool object. */
PTP_TIMER WINAPI CreateThreadpoolTimer(PTP_TIMER_CALLBACK callback, PVOID context, PTP_CALLBACK_ENVIRON environ)
{
    (void)callback; (void)context; (void)environ;
    SetLastError(ERROR_NOT_SUPPORTED);
    return NULL;
}

VOID WINAPI SetThreadpoolTimer(PTP_TIMER timer, PFILETIME due, DWORD period, DWORD window)
{
    (void)timer; (void)due; (void)period; (void)window;
}

VOID WINAPI WaitForThreadpoolTimerCallbacks(PTP_TIMER timer, BOOL cancel)
{
    (void)timer; (void)cancel;
}

VOID WINAPI CloseThreadpoolTimer(PTP_TIMER timer)
{
    (void)timer;
}

PTP_WAIT WINAPI CreateThreadpoolWait(PTP_WAIT_CALLBACK callback, PVOID context, PTP_CALLBACK_ENVIRON environ)
{
    (void)callback; (void)context; (void)environ;
    SetLastError(ERROR_NOT_SUPPORTED);
    return NULL;
}

VOID WINAPI SetThreadpoolWait(PTP_WAIT wait, HANDLE handle, PFILETIME timeout)
{
    (void)wait; (void)handle; (void)timeout;
}

VOID WINAPI CloseThreadpoolWait(PTP_WAIT wait)
{
    (void)wait;
}

VOID WINAPI FreeLibraryWhenCallbackReturns(PTP_CALLBACK_INSTANCE instance, HMODULE module)
{
    (void)instance; (void)module;
}
#endif
