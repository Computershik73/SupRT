#include "pch.h"
#include "platform/toasts.h"

#include "log/log.h"
#include "session.h"

using namespace Platform;
using namespace Windows::Data::Xml::Dom;
using namespace Windows::UI::Notifications;

namespace WhatsApp { namespace Toasts {
namespace {

const int kMaxTag = 16;

// Тег - не длиннее 16 знаков (ограничение Windows Phone): хвост номера.
QString tagFor(const QString &chat)
{
    const QString user = chat.section(QLatin1Char('@'), 0, 0);
    return user.size() > kMaxTag ? user.right(kMaxTag) : user;
}

void show(const QString &chat, const QString &title, const QString &text)
{
    try {
        XmlDocument ^xml = ToastNotificationManager::GetTemplateContent(ToastTemplateType::ToastText02);
        XmlNodeList ^texts = xml->GetElementsByTagName(L"text");
        texts->Item(0)->AppendChild(xml->CreateTextNode(qx::str(title)));
        texts->Item(1)->AppendChild(xml->CreateTextNode(qx::str(text)));
        XmlElement ^toastNode = safe_cast<XmlElement ^>(xml->SelectSingleNode(L"/toast"));
        toastNode->SetAttribute(L"launch", qx::str(launchArgument(chat)));

        ToastNotification ^toast = ref new ToastNotification(xml);
        toast->Tag = qx::str(tagFor(chat));
        toast->Group = L"messages";
        ToastNotificationManager::CreateToastNotifier()->Show(toast);
        wa::Log::write(QStringLiteral("app"), QStringLiteral("уведомление о сообщении"));
    } catch (Exception ^e) {
        wa::Log::fail(QStringLiteral("app"), QStringLiteral("уведомление не показалось"),
                      QStringLiteral("0x") + QString::number(quint32(e->HResult), 16) + QLatin1Char(' ')
                      + qx::str(e->Message).simplified());
    }
}

QString describe(Exception ^e)
{
    return QStringLiteral("0x") + QString::number(quint32(e->HResult), 16) + QLatin1Char(' ')
         + qx::str(e->Message).simplified();
}

// Уведомление чата - прочь из центра уведомлений (тот же Tag и Group, что у
// show). ToastNotificationHistory есть и на 8.1, и на Windows 10.
void clear(const QString &chat)
{
    try {
        ToastNotificationManager::History->Remove(qx::str(tagFor(chat)), L"messages");
    } catch (Exception ^e) {
        wa::Log::fail(QStringLiteral("app"), QStringLiteral("уведомление не убралось"), describe(e));
    }
}

void clearAll()
{
    try {
        ToastNotificationManager::History->Clear();
        wa::Log::write(QStringLiteral("app"), QStringLiteral("уведомления убраны"));
    } catch (Exception ^e) {
        wa::Log::fail(QStringLiteral("app"), QStringLiteral("уведомления не убрались"), describe(e));
    }
}

} // namespace

void attach(wa::WaSession *session)
{
    QObject::connect(session, &wa::WaSession::notifyMessage, &show);
    // Прочитан здесь или на телефоне - его уведомление больше не нужно;
    // выход и отвязка - ни одно (Sup: notifier.clear / clearAll).
    QObject::connect(session, &wa::WaSession::notificationCleared, &clear);
    QObject::connect(session, &wa::WaSession::notificationsCleared, &clearAll);
}

QString launchArgument(const QString &chat)
{
    return QStringLiteral("chat=") + chat;
}

QString chatFromArgument(String ^argument)
{
    const QString args = qx::str(argument);
    const QString prefix = QStringLiteral("chat=");
    return args.startsWith(prefix) ? args.mid(prefix.size()) : QString();
}

}} // namespace WhatsApp::Toasts
