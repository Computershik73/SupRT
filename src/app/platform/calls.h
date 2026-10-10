#pragma once

// Звонок по номеру (ui2, перенос из Sup ChatInfoPage: строка «Phone» -
// Qt.openUrlExternally("tel:…")): нажатие на номер в сведениях о человеке.
//
// У систем это разное:
//   * Windows Phone 8.1 - PhoneCallManager::ShowPhoneCallUI(номер, имя):
//     системный экран звонка с номером и именем, звонит человек сам (кнопка
//     «позвонить» на нём). Возможностей в манифесте не требует;
//   * Windows 10 Mobile - Launcher tel: (PhoneCallManager там - в
//     расширении для телефонов, которого проект UWP не подключает);
//   * Windows 10 на столе - звонить нечем: номер просто текст (available()
//     false, страница не делает его ссылкой).
// Семейство устройства на Windows 10 - AnalyticsInfo::VersionInfo->DeviceFamily
// ("Windows.Mobile").

#include <QtCore/QString>

namespace WhatsApp { namespace Calls {

// Можно ли звонить с этого устройства.
bool available();
// Показать звонок на number («+79001234567»); name - кому (8.1 показывает его).
void call(const QString &number, const QString &name);

}} // namespace WhatsApp::Calls
