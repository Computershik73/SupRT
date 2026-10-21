#include "Data/utf.h"

#include <windows.h>

namespace sup { namespace data {

std::wstring utf16(const char *utf8, size_t n)
{
    if (n == 0)
        return std::wstring();
    const int len = MultiByteToWideChar(CP_UTF8, 0, utf8, static_cast<int>(n), nullptr, 0);
    std::wstring out(static_cast<size_t>(len), L'\0');
    if (len > 0)
        MultiByteToWideChar(CP_UTF8, 0, utf8, static_cast<int>(n), &out[0], len);
    return out;
}

std::string utf8(const wchar_t *utf16, size_t n)
{
    if (n == 0)
        return std::string();
    const int len = WideCharToMultiByte(CP_UTF8, 0, utf16, static_cast<int>(n), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(len), '\0');
    if (len > 0)
        WideCharToMultiByte(CP_UTF8, 0, utf16, static_cast<int>(n), &out[0], len, nullptr, nullptr);
    return out;
}

}} // namespace sup::data
