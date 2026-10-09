#pragma once

// Уведомления о новых сообщениях (App.OnMessageReceived C#-приложения).
//
// Пока приложение не выгружено, соединение живо, и уведомление - единственный
// способ узнать о сообщении, не глядя в список. Решает, говорить ли, сессия
// (WaSession::notifyMessage: живое входящее, не без звука и не в архиве, не
// чат перед глазами, пока приложение впереди); здесь - только показ и уборка:
// чат прочитали здесь или на телефоне (notificationCleared) - его уведомление
// уходит из центра уведомлений, выход и отвязка (notificationsCleared) -
// все (ToastNotificationHistory, есть и на 8.1, и на Windows 10).
//
// Вид - ToastText02: жирная строка - чат, ниже - текст («Иван: текст» в
// группах, «Фото» без подписи). Нажатие открывает приложение с аргументом
// «chat=<jid>» - App сразу переходит в чат (на Windows 10 нажатие приходит
// активацией ToastNotification, на 8.1 - запуском с аргументами).
//
// Tag - последние 16 знаков номера (у Windows Phone длиннее нельзя), Group
// - "messages": новое уведомление из того же чата заменяет прежнее в центре
// уведомлений, а не копится стопкой.

#include <QtCore/QString>

namespace wa {
class WaSession;
}

namespace WhatsApp { namespace Toasts {

// Показывать уведомления сессии - один раз, когда ядро запущено.
void attach(wa::WaSession *session);

// «chat=<jid>» - аргумент запуска из уведомления.
QString launchArgument(const QString &chat);
// Обратно: jid или пусто, если аргумент не про чат.
QString chatFromArgument(Platform::String ^argument);

}} // namespace WhatsApp::Toasts
