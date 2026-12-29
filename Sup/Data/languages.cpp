#include "Data/languages.h"

#include <ctype.h>

namespace sup { namespace data {

const LanguageInfo kLanguages[kLanguageCount] = {
    { "ru-RU", "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9" },  // Русский
    { "en-US", "English" },
    { "de-DE", "Deutsch" },
    { "es-ES", "Espa\xC3\xB1ol" },
    { "tr-TR", "T\xC3\xBCrk\xC3\xA7" "e" },
    { "cs-CZ", "\xC4\x8C" "e\xC5\xA1tina" },  // Čeština
};

namespace {

std::string primary(const std::string &tag)
{
    std::string out;
    for (size_t i = 0; i < tag.size() && tag[i] != '-' && tag[i] != '_'; ++i)
        out += static_cast<char>(tolower(static_cast<unsigned char>(tag[i])));
    return out;
}

} // namespace

std::string defaultLanguage(const std::string &systemTag)
{
    const std::string want = primary(systemTag);
    for (int i = 0; i < kLanguageCount; ++i)
        if (!want.empty() && primary(kLanguages[i].tag) == want)
            return kLanguages[i].tag;
    return "en-US";
}

int languageIndex(const std::string &tag)
{
    for (int i = 0; i < kLanguageCount; ++i)
        if (tag == kLanguages[i].tag)
            return i;
    return -1;
}

}} // namespace sup::data
