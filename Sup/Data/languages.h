#pragma once

// The five interface languages of v1 (spec §9) and the one a first run starts
// with. Tags are the Strings\<tag> folders and what Settings stores; the
// wizard lists each language under its own name, untranslated, so a person
// who cannot read the current one still finds theirs.
//
// Plain C++11, no WinRT: the phone's language list comes in as a string
// (ApplicationLanguages::Languages, read by the caller).

#include <string>

namespace sup { namespace data {

struct LanguageInfo
{
    const char *tag;         // "ru-RU"
    const char *nativeName;  // UTF-8, in the language itself
};

const int kLanguageCount = 5;
extern const LanguageInfo kLanguages[kLanguageCount];

// By the primary subtag, case-insensitively ("de-AT" -> "de-DE"); a language
// not in the list, or none, -> "en-US".
std::string defaultLanguage(const std::string &systemTag);

// The index in kLanguages, -1 if not there.
int languageIndex(const std::string &tag);

}} // namespace sup::data
