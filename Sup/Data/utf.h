#pragma once

// UTF-8 <-> UTF-16 at the app's one border between them: the core, SQLite and
// the wire speak UTF-8, WinRT speaks UTF-16 (spec §12.3: no Platform::String^
// in plain C++; conversion happens here and nowhere else).
//
// Plain C++11, no WinRT (Data/ compiles with CompileAsWinRT=false). Invalid
// input is replaced (U+FFFD), never thrown on: text comes from other people's
// phones.

#include <stddef.h>

#include <string>

namespace sup { namespace data {

std::wstring utf16(const char *utf8, size_t n);
inline std::wstring utf16(const std::string &utf8) { return utf16(utf8.data(), utf8.size()); }

std::string utf8(const wchar_t *utf16, size_t n);
inline std::string utf8(const std::wstring &s) { return utf8(s.data(), s.size()); }

}} // namespace sup::data
