#pragma once

// Новый чат по номеру (Pages/NewChatPage.xaml.cs C#): DataContext
// NewChatPage, свой на каждое открытие (WaSession::createNewChatView).
//
// Сначала у сервера спрашивается, есть ли у номера WhatsApp (USync,
// wa_on_whatsapp): писать в пустоту бессмысленно, а сервер такому
// сообщению молча не обрадуется. Есть - сигнал found(jid), страница
// открывает переписку; нет - сказано текстом под кнопкой.
//
// Пока спрашиваем, кнопка выключена (canOpen) - второй запрос того же
// номера ничего не ускорит.

#include <QtCore/QObject>
#include <QtCore/QString>

namespace wa {

class WaSession;

class NewChatView : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString phone READ phone WRITE setPhone NOTIFY phoneChanged)
    Q_PROPERTY(QString result READ result NOTIFY resultChanged)
    Q_PROPERTY(bool canOpen READ canOpen NOTIFY canOpenChanged)

public:
    enum { kMinDigits = 8 };

    explicit NewChatView(WaSession *session, QObject *parent = nullptr);

    QString phone() const { return phone_; }
    void setPhone(const QString &value);
    QString result() const { return result_; }
    bool canOpen() const { return !busy_; }

    Q_INVOKABLE void open();

Q_SIGNALS:
    void phoneChanged();
    void resultChanged();
    void canOpenChanged();
    // У номера есть WhatsApp: открыть переписку.
    void found(const QString &jid);

private:
    void setResult(const QString &text);

    WaSession *session_;
    QString phone_;
    QString result_;
    bool busy_;
};

} // namespace wa
