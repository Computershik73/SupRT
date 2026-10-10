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
//
// ui3 (Sup: строка состояния спрятана, пока поверх просмотр медиа):
// PhotoPage и VideoPage прячут всю строку (StatusBar::HideAsync), уход с
// них - показывает (ShowAsync), кроме перехода между ними самими (видео из
// просмотра и «назад» к нему): строка мигнула бы. На 8.1 - всегда; на
// Windows 10 - только где тип StatusBar есть (Windows 10 Mobile:
// ApiInformation::IsTypePresent), на столе - ничего.

namespace wa {
class WaSession;
}

namespace WhatsApp { namespace SystemTray {

void attach(wa::WaSession *session);

// ui3: просмотр медиа на экране (true) или ушёл не на просмотр (false).
void setViewerShown(bool shown);

}} // namespace WhatsApp::SystemTray
