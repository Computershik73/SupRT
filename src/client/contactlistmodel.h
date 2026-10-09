#pragma once

// Контакты - вторая вкладка главной страницы (Models/ContactItem.cs и
// LoadContactsAsync C#-приложения): имя, ниже статус или номер.
//
// Читается лениво - когда вкладку впервые открыли - и целиком: список
// приходит с телефона вместе с историей, событий по одному контакту у ядра
// нет. Поэтому замена - сбросом (setRows), а после пачки истории список
// помечается устаревшим и перечитывается при следующем открытии вкладки.
//
// Аватарки - так же, как в списке чатов: чтение роли avatar и есть запрос.

#include <QtCore/QAbstractListModel>
#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtCore/QVector>

namespace wa {

class AvatarCache;

struct ContactRow {
    QString jid;
    QString title;
    QString phone;
    QString subtitle;       // статус, а без него - номер

    static ContactRow fromJson(const QJsonObject &o);
};

class ContactListModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role {
        JidRole = Qt::UserRole + 1,
        TitleRole,
        SubtitleRole,
        PhoneRole,
        AvatarRole
    };

    ContactListModel(AvatarCache *avatars, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return rows_.size(); }
    QString jidAt(int row) const;
    void setRows(const QVector<ContactRow> &rows);

Q_SIGNALS:
    void countChanged();

private:
    void onAvatar(const QString &jid);

    AvatarCache *avatars_;
    QVector<ContactRow> rows_;
};

} // namespace wa
