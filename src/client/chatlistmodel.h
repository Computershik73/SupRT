#pragma once

// Список чатов главной страницы - «чаты» или «архив» (два экземпляра).
// Отражение списка ядра (SQLite): при открытии читается целиком, дальше
// правится по событиям "chat", не перечитываясь (Pages/MainPage.xaml.cs и
// Models/ChatItem.cs C#-приложения).
//
// Роли - готовые для показа, а не смысловые: {Binding} в WP8.1 без
// преобразователей не сделает из числа текст, а привязка к Run.Text не
// работает. Поэтому превью - одна строка целиком (галочки, «Иван: » и текст -
// в C# это были три Run), «непрочитано» - отдельная роль для цвета
// (AccentWhenTrue в app/), значки закрепления и звука - текстом, пустым,
// когда значка нет.
//
// Порядок - как у ядра: закреплённые сверху, дальше свежие. Чат, сменивший
// место, - это удаление и вставка, никогда не beginMoveRows: мост XAML
// превращает перемещение в полный сброс списка (теряется прокрутка). По той
// же причине перечитанный список сливается со старым по jid - строки, что не
// сдвинулись, остаются на месте и не мигают. Если правок набирается 24 и
// больше, мост сам сбросил бы список на первой же пачке, - тогда честный
// сброс сразу (первое заполнение, поиск).
//
// «Печатает…» - поверх превью, пока собеседник пишет (setTyping), и
// переживает обновление строки.
//
// Аватарки - через AvatarCache: чтение роли avatar и есть запрос.

#include <QtCore/QAbstractListModel>
#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtCore/QVector>

namespace wa {

class AvatarCache;

struct ChatRow {
    QString jid;
    QString title;
    QString preview;        // уже по правилам вида и одной строкой
    QString lastSender;
    QString lastKind;
    QString lastId;         // id последнего сообщения (уведомления: ответили ли после)
    QString typing;         // «печатает…» или пусто
    bool group;
    bool pinned;
    bool archived;
    bool lastFromMe;
    bool readOnly;
    int unread;             // -1 - помечен непрочитанным без числа
    int lastStatus;
    qint64 ts;
    qint64 mutedUntil;      // мс; -1 - навсегда

    ChatRow();
    static ChatRow fromJson(const QJsonObject &o);
    bool muted() const;
};

class ChatListModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role {
        JidRole = Qt::UserRole + 1,
        TitleRole,
        TitleOpacityRole,
        TimeRole,
        PreviewTextRole,
        PreviewUnreadRole,
        PreviewOpacityRole,
        UnreadTextRole,
        PinnedGlyphRole,
        MutedGlyphRole,
        PlaceholderRole,
        AvatarRole,
        UnreadOpacityRole       // ui1: счётчик чата без звука - приглушённым (Sup chatlistview: 0,5)
    };
    enum { kBulkChangeThreshold = 24 };

    ChatListModel(AvatarCache *avatars, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return rows_.size(); }
    int indexOf(const QString &jid) const;
    bool contains(const QString &jid) const { return indexOf(jid) >= 0; }
    const ChatRow *find(const QString &jid) const;
    QString jidAt(int row) const;
    // Чаты, ждущие ответа: непрочитанные и со звуком.
    int unreadUnmuted() const;

    // Перечитанный список (ядро уже упорядочило) - слить со старым.
    void merge(const QVector<ChatRow> &fresh);
    // Чат изменился: на своё место.
    void upsert(const ChatRow &row);
    void remove(const QString &jid);
    // «печатает…» поверх превью; пусто - убрать.
    void setTyping(const QString &jid, const QString &text);
    // Сразу, не дожидаясь события ядра (прочитали из меню).
    void setUnread(const QString &jid, int unread);

    static bool before(const ChatRow &a, const ChatRow &b);

Q_SIGNALS:
    void countChanged();

private:
    void onAvatar(const QString &jid);
    void insertAt(int row, const ChatRow &value);
    void removeAt(int row);
    void updateAt(int row, const ChatRow &value);
    static QString previewText(const ChatRow &r);

    AvatarCache *avatars_;
    QVector<ChatRow> rows_;
};

} // namespace wa
