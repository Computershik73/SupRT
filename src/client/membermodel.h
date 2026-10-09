#pragma once

// Участники группы на странице сведений (Members в ChatInfoPage C#): имя,
// ниже номер и «владелец» / «админ».
//
// Модель, а не QVariantList словарей: список через мост - это новый вектор
// при каждом чтении и полная замена при каждом изменении, а модель отдаётся
// ItemsControl как наблюдаемая коллекция. Состав приходит одним ответом
// ядра (wa_get_group) - поэтому замена целиком, сбросом.

#include <QtCore/QAbstractListModel>
#include <QtCore/QString>
#include <QtCore/QVector>

namespace wa {

struct MemberRow {
    QString jid;
    QString name;
    QString detail;     // «+7 900 123-45-67 · админ»
};

class MemberModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role {
        JidRole = Qt::UserRole + 1,
        NameRole,
        DetailRole
    };

    explicit MemberModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return rows_.size(); }
    QString jidAt(int row) const;
    void setRows(const QVector<MemberRow> &rows);

Q_SIGNALS:
    void countChanged();

private:
    QVector<MemberRow> rows_;
};

} // namespace wa
