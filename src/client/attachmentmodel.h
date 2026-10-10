#pragma once

// Выбранные к отправке файлы - полоса над строкой ввода (перенос из Sup:
// ConversationPage.qml, ListModel `pending` и его полоса превью).
//
// Файлов можно набрать сколько угодно, за один выбор или за несколько; уйдут
// они по «отправить», каждый своим сообщением, текст из строки ввода - подписью
// к первому (ChatSession::send). Строка - один файл: как он назывался у
// человека, вид (фото, видео, документ - как ChatSession::attachmentKind), и,
// когда страница скопировала его в папку исходящих, - путь копии и картинка
// плитки (само фото, превью видео; у документа - значок с расширением).
// Пока копия не готова (ready - нет), на плитке кольцо, а «отправить»
// выключено.
//
// Ключ строки (key) - устойчивый: «убрать» на плитке передаёт его, а не номер
// строки (номер устаревает, если выше убрали другую). Модель плоская,
// изменения - вставка в конец, удаление и правка на месте: мост не
// сбрасывает полосу.

#include <QtCore/QAbstractListModel>
#include <QtCore/QString>
#include <QtCore/QVector>

namespace wa {

struct AttachmentRow {
    QString key;
    QString name;       // как файл назывался у человека
    QString kind;       // image | video | document
    QString mime;
    QString path;       // копия в папке исходящих; пусто - ещё копируется
    QString thumb;      // картинка плитки: само фото или превью видео; пусто - значок
    qint64 seconds;     // видео: длина
    int width;
    int height;

    AttachmentRow() : seconds(0), width(0), height(0) {}
    bool ready() const { return !path.isEmpty(); }
};

class AttachmentModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role {
        KeyRole = Qt::UserRole + 1,
        NameRole,
        KindRole,
        ThumbRole,          // путь к картинке плитки
        GlyphRole,          // без картинки: «PDF», «▶» … - что на плитке
        BusyRole,           // ещё копируется
        DetailRole          // видео: длина
    };

    explicit AttachmentModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return rows_.size(); }
    bool isEmpty() const { return rows_.isEmpty(); }
    const AttachmentRow &at(int row) const { return rows_.at(row); }
    const AttachmentRow *find(const QString &key) const;
    QVector<AttachmentRow> rows() const { return rows_; }
    // Все ли скопированы.
    bool allReady() const;

    void append(const AttachmentRow &row);
    // Копия готова (или превью видео пришло): строка на месте.
    bool update(const AttachmentRow &row);
    bool remove(const QString &key);
    // Ушли в отправку (или чат закрыт): всё прочь.
    void clear();

Q_SIGNALS:
    void countChanged();

private:
    int indexOf(const QString &key) const;

    QVector<AttachmentRow> rows_;
};

} // namespace wa
