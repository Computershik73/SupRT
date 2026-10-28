#include "toastinfo.h"

#include <windows.h>

#include <cstdint>

namespace sup {
namespace supd {

namespace {

std::wstring utf16(const std::string &s)
{
    if (s.empty()) return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), NULL, 0);
    std::wstring w(n > 0 ? n : 0, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::wstring escaped(const std::string &utf8)
{
    const std::wstring s = utf16(utf8);
    std::wstring out;
    out.reserve(s.size());
    for (wchar_t c : s) {
        switch (c) {
        case L'<': out += L"&lt;"; break;
        case L'>': out += L"&gt;"; break;
        case L'&': out += L"&amp;"; break;
        case L'"': out += L"&quot;"; break;
        case L'\'': out += L"&apos;"; break;
        default: out += c; break;
        }
    }
    return out;
}

} // namespace

std::wstring aumidFromDataDir(const std::wstring &dataDir)
{
    std::wstring lower(dataDir);
    for (wchar_t &c : lower) c = (wchar_t)towlower(c);
    const std::wstring key = L"\\packages\\";
    const size_t at = lower.find(key);
    if (at == std::wstring::npos) return std::wstring();
    const size_t b = at + key.size();
    const size_t e = dataDir.find(L'\\', b);
    const std::wstring pfn = dataDir.substr(b, e == std::wstring::npos ? std::wstring::npos : e - b);
    return pfn.empty() ? std::wstring() : pfn + L"!App";
}

std::wstring toastTag(const std::string &jid)
{
    uint64_t h = 14695981039346656037ull;
    for (unsigned char c : jid) {
        h ^= c;
        h *= 1099511628211ull;
    }
    static const wchar_t hex[] = L"0123456789abcdef";
    std::wstring tag(16, L'0');
    for (int i = 15; i >= 0; --i, h >>= 4) tag[i] = hex[h & 15];
    return tag;
}

std::wstring toastXml(const std::string &title, const std::string &body, const std::string &launch)
{
    return L"<toast launch=\"" + escaped(launch) + L"\"><visual><binding template=\"ToastText02\">"
           L"<text id=\"1\">" + escaped(title) + L"</text><text id=\"2\">" + escaped(body) +
           L"</text></binding></visual></toast>";
}

} // namespace supd
} // namespace sup
