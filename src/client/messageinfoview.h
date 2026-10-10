#pragma once

// Сведения о своём сообщении в группе: кто его получил и кто прочитал -
// DataContext MessageInfoPage, свой на каждое открытие
// (WaSession::createMessageInfoView; страница отпускает deleteLater).
//
// Перенос «Info» меню сообщения Sup (ConversationPage.qml: пункт для своих
// сообщений в группе; MessageModel::requestReceipts -> queries::receipts:
// {jid, name, status} по убыванию статуса). У нас - ядро
// (wa_get_receipts: [{jid, name, status, ts}], status 3 - доставлено, 4 -
// прочитано, 5 - прослушано, ts - мс), а вместо диалога «Имя: read» -
// страница в виде официального клиента WP: само сообщение, ниже
// «прочитано» и «доставлено», в каждом - люди с аватарками и временем.
// Прослушавшие голосовое - среди прочитавших, с «прослушано».
//
// Только группы: квитанции один на один ядро не хранит (их время
// теряется - Client::onUpdate поднимает только статус), и страница там
// показывала бы пустоту; пункт меню страница даёт только в группах.
//
// Квитанции приходят и пока страница открыта: каждая поднимает статус
// сообщения (событие message_update) - тогда список перечитывается (не
// чаще kReloadMs).

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QTimer>

#include "membermodel.h"

namespace wa {

class WaSession;

class MessageInfoView : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString preview READ preview NOTIFY messageChanged)
    Q_PROPERTY(QString sentText READ sentText NOTIFY messageChanged)
    Q_PROPERTY(QString readHeader READ readHeader NOTIFY receiptsChanged)
    Q_PROPERTY(QString deliveredHeader READ deliveredHeader NOTIFY receiptsChanged)
    Q_PROPERTY(bool readShown READ readShown NOTIFY receiptsChanged)
    Q_PROPERTY(bool deliveredShown READ deliveredShown NOTIFY receiptsChanged)
    Q_PROPERTY(QString emptyText READ emptyText NOTIFY receiptsChanged)
    Q_PROPERTY(MemberModel *readers READ readers CONSTANT)
    Q_PROPERTY(MemberModel *receivers READ receivers CONSTANT)

public:
    enum { kReloadMs = 500 };

    MessageInfoView(WaSession *session, const QString &chat, const QString &id, QObject *parent = nullptr);

    QString preview() const { return preview_; }
    QString sentText() const { return sentText_; }
    QString readHeader() const;
    QString deliveredHeader() const;
    bool readShown() const { return readers_->count() > 0; }
    bool deliveredShown() const { return receivers_->count() > 0; }
    QString emptyText() const { return emptyText_; }
    MemberModel *readers() const { return readers_; }
    MemberModel *receivers() const { return receivers_; }

    // Время квитанции: «сегодня, 14:05», «вчера, 14:05», «12.03.26, 14:05».
    static QString receiptTime(qint64 ms);

Q_SIGNALS:
    void messageChanged();
    void receiptsChanged();

private:
    void loadMessage();
    void loadReceipts();

    WaSession *session_;
    QString chat_;
    QString id_;
    QString preview_;
    QString sentText_;
    QString emptyText_;
    MemberModel *readers_;
    MemberModel *receivers_;
    QTimer reload_;
    bool loaded_;
};

} // namespace wa
