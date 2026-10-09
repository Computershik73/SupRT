#pragma once

// Разовый перенос настроек C#-приложения в настройки Qt-сборки.
//
// Пакет у Qt-сборки тот же, что у C#-приложения, и обновление на месте
// сохраняет и LocalState, и ApplicationData.LocalSettings. Но Qt-сборка
// хранит настройки в ini-файле (core/settings - обычный Qt, без WinRT), а
// C#-сборка - в LocalSettings. Без переноса пропал бы прокси, а без него в
// России WhatsApp недоступен: приложение «сломалось бы» обновлением.
//
// Переносятся только ключи, которые есть в LocalSettings (их пишет только
// страница настроек C#), с их типами (строка, int, bool); один раз - потом
// в ini стоит отметка migrated, и LocalSettings больше не читаются (и не
// стираются: на случай отката на C#-сборку).

namespace wa {
class Settings;
}

namespace WhatsApp {

void migrateLocalSettings(wa::Settings *settings);

} // namespace WhatsApp
