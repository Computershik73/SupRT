#pragma once

// Выбор чата, куда переслать сообщение, - DataContext страницы ChatPickerPage
// (Pages/ChatPickerPage.xaml.cs C#-приложения).
//
// Список - свой, а не главный список чатов: в нём только чаты, куда писать
// можно (не каналы и не группы «пишут только админы»), а строка под
// названием - «группа» или номер, а не превью. Отбор по названию - запрос к
// ядру на каждую букву (wa_get_chats с search, как в C#); ответ на
// устаревший запрос (набрали ещё букву) отбрасывается по номеру поколения.
// Архив не предлагается - так было и в C#.
//
// Объект - на одно открытие страницы: её код создаёт его в OnNavigatedTo и
// отпускает (deleteLater) в OnNavigatedFrom. Переслали - сигнал done
// (страница уходит назад), не вышло - failed с текстом ядра.
//
// Тип свойства-модели записан без пространства имён (ForwardChatModel *):
// мост ищет тип по строке, которую moc записал как есть.

#include <QtCore/QAbstractListModel>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVector>

namespace wa {

class WaClient;

struct ForwardChatRow {
    QString jid;
    QString title;
    QString detail;     // «группа» или номер
};

class ForwardChatModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role { JidRole = Qt::UserRole + 1, TitleRole, DetailRole };

    explicit ForwardChatModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return rows_.size(); }
    QString jidAt(int row) const;
    void setRows(const QVector<ForwardChatRow> &rows);

Q_SIGNALS:
    void countChanged();

private:
    QVector<ForwardChatRow> rows_;
};

class ForwardView : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(ForwardChatModel *chats READ chats CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
public:
    ForwardView(WaClient *client, const QString &fromChat, const QStringList &ids, QObject *parent = nullptr);

    QString filter() const { return filter_; }
    void setFilter(const QString &value);
    ForwardChatModel *chats() const { return chats_; }
    bool busy() const { return busy_; }

    void load();
    // Переслать в чат строки row (qx::rowOf нажатой строки).
    void forwardTo(int row);

Q_SIGNALS:
    void filterChanged();
    void busyChanged();
    void done();
    void failed(const QString &title, const QString &text);

private:
    WaClient *client_;
    ForwardChatModel *chats_;
    QString fromChat_;
    QStringList ids_;
    QString filter_;
    bool busy_;
    int generation_;
};

} // namespace wa
