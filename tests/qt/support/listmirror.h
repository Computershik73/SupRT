#pragma once

// Зеркало списка - то, что видит XAML через мост (src/bridge, QModelProxy),
// но на столе: копия строк модели, которая меняется ТОЛЬКО по сигналам
// модели, как список ListView.
//
// Зачем. Мост переводит сигналы модели в VectorChanged, и у него свои
// пределы (docs/qt-architecture.md, «Правила моста»): rowsMoved и
// layoutChanged - полный сброс списка, вставка или удаление 24 строк и больше
// одним сигналом - тоже сброс; сброс теряет прокрутку. dataChanged доходит до
// XAML только по названным ролям. Модель может показывать в data() верные
// значения и при этом забыть сигнал - тогда экран останется старым, а тест,
// читающий data(), ничего не заметит. Зеркало заметит: после каждого шага
// verify() сравнивает его со свежим чтением модели по всем ролям из
// roleNames() - расхождение значит «XAML показал бы не то».
//
// Заодно зеркало считает, что пришлось бы сделать мосту (вставки, удаления,
// сбросы, перемещения, самый большой блок), и помнит, какая строка
// вставлялась когда (serial): строка, удалённая и вставленная заново,
// мигнула бы на экране, хотя её место среди соседей не менялось.

#include <QtCore/QAbstractItemModel>
#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVariant>
#include <QtCore/QVector>

class ListMirror : public QObject
{
    Q_OBJECT
public:
    enum { kBulkChangeThreshold = 24 };   // как в src/bridge/Proxies.cpp

    struct Stats {
        int inserts;        // сигналов rowsInserted
        int removes;        // сигналов rowsRemoved
        int insertedRows;
        int removedRows;
        int resets;         // modelReset
        int moves;          // rowsMoved - для моста это сброс
        int layouts;        // layoutChanged - тоже сброс
        int bulk;           // вставок или удалений >= 24 строк разом - тоже сброс
        int maxBlock;       // самая большая вставка или удаление
        int dataChanges;

        Stats();
        // Сколько раз мост сбросил бы список целиком.
        int bridgeResets() const { return resets + moves + layouts + bulk; }
    };

    // keyRole - роль с устойчивым ключом строки (jid).
    ListMirror(QAbstractItemModel *model, int keyRole, QObject *parent = nullptr);

    const Stats &stats() const { return stats_; }
    void clearStats() { stats_ = Stats(); }

    // Ключи строк, как их видит зеркало / модель.
    QStringList keys() const;
    QStringList modelKeys() const;
    QVariant value(int row, const QByteArray &roleName) const;

    // Пусто - зеркало совпадает с моделью; иначе - что не так.
    QString verify() const;

    // Номер вставки каждой строки по ключу.
    QHash<QString, int> serials() const;
    // Ключи, которые были до и есть сейчас, но строка вставлена заново.
    QStringList reinsertedSince(const QHash<QString, int> &before) const;

private Q_SLOTS:
    void onInserted(const QModelIndex &parent, int first, int last);
    void onRemoved(const QModelIndex &parent, int first, int last);
    void onMoved();
    void onLayout();
    void onReset();
    void onData(const QModelIndex &topLeft, const QModelIndex &bottomRight, const QVector<int> &roles);

private:
    struct Row {
        QHash<int, QVariant> values;
        int serial;
    };

    Row read(int row);
    void reloadAll();

    QAbstractItemModel *model_;
    int keyRole_;
    QHash<int, QByteArray> roles_;
    QVector<Row> rows_;
    int nextSerial_;
    Stats stats_;
};
