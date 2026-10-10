#pragma once

// Участники группы на странице сведений (Members в ChatInfoPage C#): имя,
// ниже номер и «владелец» / «админ».
//
// Модель, а не QVariantList словарей: список через мост - это новый вектор
// при каждом чтении и полная замена при каждом изменении, а модель отдаётся
// ItemsControl как наблюдаемая коллекция. Состав приходит одним ответом
// ядра (wa_get_group) - поэтому замена целиком, сбросом.
//
// ui1 (Sup ChatInfoPage, участники с аватарками): у строки аватарка (роль
// avatar - через AvatarCache: чтение роли и есть запрос, смена - dataChanged
// этой роли) и значок-заглушка под ней. Та же модель - строки людей на
// странице сведений о сообщении (кто получил, кто прочитал).
//
// Список участников на странице сведений не виртуальный (ListView внутри
// StackPanel внутри ScrollViewer): XAML читает роль avatar у всех строк
// сразу. Поэтому спрашиваются только первые kAvatarRows (их и видно), у
// остальных - только уже известные; ушла страница (модель удалена) - ещё не
// начатые запросы её участников отменяются: группа на тысячу человек не
// шлёт тысячу запросов аватарок с учётной записи человека.
//
// ui2: та же модель - общие группы на странице сведений о человеке (строка -
// группа: её название и аватарка, значок-заглушка - группа, setPlaceholder).

#include <QtCore/QAbstractListModel>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtCore/QVector>

namespace wa {

class AvatarCache;

struct MemberRow {
    QString jid;
    QString name;
    QString detail;     // «+7 900 123-45-67 · админ»
    QString role;       // ui1: «админ» / «владелец» - цветом выделения справа
};

class MemberModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role {
        JidRole = Qt::UserRole + 1,
        NameRole,
        DetailRole,
        // ui1
        AvatarRole,
        PlaceholderRole,
        RoleTextRole
    };

    enum { kAvatarRows = 60 };

    explicit MemberModel(QObject *parent = nullptr);
    // ui1: с аватарками.
    MemberModel(AvatarCache *avatars, QObject *parent);
    ~MemberModel();

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return rows_.size(); }
    QString jidAt(int row) const;
    const MemberRow &at(int row) const { return rows_.at(row); }
    void setRows(const QVector<MemberRow> &rows);
    // ui2: значок-заглушка под аватаркой (Segoe UI Symbol): человек (по
    // умолчанию) или группа - для списка общих групп.
    void setPlaceholder(ushort glyph) { placeholder_ = glyph; }

Q_SIGNALS:
    void countChanged();

private:
    void onAvatar(const QString &jid);      // ui1

    QVector<MemberRow> rows_;
    QPointer<AvatarCache> avatars_;         // ui1: может не быть (и уйти раньше)
    mutable QSet<QString> asked_;           // ui1: кого спросила эта модель первой
    ushort placeholder_;                    // ui2: значок под аватаркой
};

} // namespace wa
