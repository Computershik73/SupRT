#pragma once

// Системная строка телефона (StatusBar): «соединение…» и загрузка истории
// видны в ней бегущими точками, как у официального WhatsApp для Windows
// Phone, а не плашкой поверх списка (Ui/SystemTray.cs C#-приложения).
// Тексты и ход считает WaSession (trayText / trayProgress) для всего
// приложения, а не для одной страницы - иначе надпись залипает, стоит уйти
// в чат. Здесь - только показ.
//
// На Windows 10 системной строки нет (она только у телефонов 8.1): там
// главная страница показывает то же плашкой, attach() ничего не делает.

namespace wa {
class WaSession;
}

namespace WhatsApp { namespace SystemTray {

void attach(wa::WaSession *session);

}} // namespace WhatsApp::SystemTray
