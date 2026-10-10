#pragma once

// Сведения о собеседнике или группе (Pages/ChatInfoPage.xaml.cs C#):
// DataContext ChatInfoPage, свой на каждое открытие
// (WaSession::createChatInfoView; страница отпускает его deleteLater).
//
// Что показывается и откуда:
//   * название, буквы и цветной квадрат - сразу, из списка чатов; потом -
//     из чата ядра (wa_get_chat);
//   * аватарка - большая (480 точек, wa_profile_picture full): поверх букв,
//     а не вместо - пока она грузится или если её нет, видны буквы;
//   * собеседник: номер, «сведения» - ~имя из профиля (если отличается),
//     «Бизнес: …», статус (wa_get_contact);
//   * группа: «группа, создана 5 мая 2025», описание, участники с номерами
//     и ролями (wa_get_group - с сервера, если состав устарел).
//
// Действия - звук (8 часов), архив, очистка, удаление - через
// wa_modify_chat. Ядро сразу правит своё хранилище и шлёт событие "chat",
// поэтому подписи кнопок следуют за этим событием, а не угадывают: удачный
// ответ лишь ставит ожидаемое состояние до него. Очистку и удаление страница
// подтверждает до вызова; удалённый чат - сигнал deleted, страница уходит в
// список.
//
// Цвет квадрата - из jid (Ui/Palette.cs C#): один и тот же от запуска к
// запуску. Это не привязка: кисть ставит код страницы по avatarColor().
//
// ===== ui1 (перенос из Sup: ChatInfoPage.qml, queries::groupInfo) =====
//   * пока большой картинки нет, показывается маленькая из списка чатов
//     (AvatarCache, Sup smallAvatar) - а не буквы; большая сменяет её;
//   * у чата LID номера нет - «номер скрыт», и цифры LID нигде как номер
//     не показываются (Sup phone(): «a @lid chat has no number to show»);
//   * участники: сначала мы («Вы»), потом владелец, админы, названные по
//     имени, и в конце - те, у кого только номер; внутри - по имени
//     (QString::localeAwareCompare). У строки - аватарка (Sup: fetchAvatar
//     участникам, которых нет среди чатов), роль справа цветом выделения,
//     нажатие открывает чат с участником (страница, по jid);
//   * «медиа, ссылки и документы» - строка, открывающая ChatMediaPage.
//   * чат LID слит в номер (WaClient::chatMerged) - сигнал reopenAs вместо
//     deleted: страница открывает сведения номера.

#include <QtCore/QJsonObject>
#include <QtCore/QJsonValue>
#include <QtCore/QObject>
#include <QtCore/QString>

#include <functional>

#include "membermodel.h"

namespace wa {

class WaSession;

class ChatInfoView : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString jid READ jid CONSTANT)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(QString initials READ initials NOTIFY titleChanged)
    Q_PROPERTY(QString avatar READ avatar NOTIFY avatarChanged)
    Q_PROPERTY(QString phoneText READ phoneText NOTIFY phoneTextChanged)
    Q_PROPERTY(bool hasAbout READ hasAbout NOTIFY aboutChanged)
    Q_PROPERTY(QString about READ about NOTIFY aboutChanged)
    Q_PROPERTY(QString muteText READ muteText NOTIFY chatStateChanged)
    Q_PROPERTY(QString archiveText READ archiveText NOTIFY chatStateChanged)
    Q_PROPERTY(QString membersHeader READ membersHeader NOTIFY membersHeaderChanged)
    Q_PROPERTY(MemberModel *members READ members CONSTANT)
    // ui1
    Q_PROPERTY(QString mediaText READ mediaText CONSTANT)

public:
    enum { kMuteHours = 8, kAvatarSide = 480 };

    ChatInfoView(WaSession *session, const QString &jid, QObject *parent = nullptr);

    QString jid() const { return jid_; }
    bool isGroup() const { return group_; }
    QString title() const { return title_; }
    QString initials() const;
    QString avatar() const { return avatar_; }
    QString phoneText() const { return phoneText_; }
    bool hasAbout() const { return hasAbout_; }
    QString about() const { return about_; }
    QString muteText() const;
    QString archiveText() const;
    QString membersHeader() const { return membersHeader_; }
    MemberModel *members() const { return members_; }
    // ARGB квадрата под буквами.
    quint32 avatarColor() const;

    Q_INVOKABLE void toggleMute();
    Q_INVOKABLE void toggleArchive();
    // Страница уже спросила подтверждения.
    void clearHistory();
    void deleteChat();

    // ===== ui1 =====
    QString mediaText() const { return QStringLiteral("медиа, ссылки и документы"); }
    // Показана большая картинка (а не маленькая из списка чатов).
    bool fullAvatar() const { return fullAvatar_; }
    // Строка участника нажата: чат с ним (пусто - это мы).
    QString memberChat(int row) const;
    // Участники в порядке страницы (Sup groupInfo): мы, владелец, админы,
    // названные, номера.
    static void sortMembers(QVector<MemberRow> *rows, const QString &me, const QString &meLid);
    // ===== /ui1 =====

Q_SIGNALS:
    void titleChanged();
    void avatarChanged();
    void phoneTextChanged();
    void aboutChanged();
    void chatStateChanged();
    void membersHeaderChanged();

    // Для страницы: показать сообщение (MessageDialog).
    void alert(const QString &title, const QString &text);
    // Чат удалён: в список чатов, назад некуда.
    void deleted();
    // ui1: чат LID слит в чат номера - сведения о нём.
    void reopenAs(const QString &jid);

private:
    void applyChat(const QJsonObject &chat);
    void onChat(const QJsonObject &chat);
    void loadContact();
    void loadGroup();
    void loadAvatar();
    void modify(const QString &key, const QJsonValue &value, const std::function<void ()> &done);
    void setTitle(const QString &value);
    void setAbout(bool header, const QString &text);
    void setPhoneText(const QString &value);
    void markDeleted();

    WaSession *session_;
    QString jid_;
    bool group_;
    QString title_;
    QString avatar_;
    QString phoneText_;
    bool hasAbout_;
    QString about_;
    qint64 mutedUntil_;
    bool archived_;
    QString membersHeader_;
    MemberModel *members_;
    bool gone_;         // deleted() уже сказан
    bool fullAvatar_;   // ui1: avatar_ - большая картинка (иначе маленькая из кэша)
};

} // namespace wa
