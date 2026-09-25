// rlottie resolves the paths of external image assets with shlwapi's
// PathCanonicalizeW, which neither an app container nor Windows Phone 8.1
// has. Stickers carry their images inside the JSON (base64), so external
// files are never needed: refusing every path keeps them out altogether.
#include <windows.h>

extern "C" BOOL WINAPI PathCanonicalizeW(LPWSTR out, LPCWSTR in) {
  (void)in;
  if (out) out[0] = 0;
  return FALSE;
}
